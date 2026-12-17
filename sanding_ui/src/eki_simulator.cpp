/**
 * @file eki_simulator.cpp
 * @brief loopback EKI 模拟器实现。
 */
#include "sanding_ui/eki_simulator.h"

#include <QDateTime>
#include <QDebug>
#include <QHostAddress>
#include <cmath>

namespace sanding_ui
{
    EkiSimulator::EkiSimulator(QObject *parent) : QObject(parent)
    {
        m_config.protocolVersion = QStringLiteral("1");
        m_config.maxMessageBytes = 65536;
        m_protocol = EkiProtocol(m_config);

        m_feedback.version = QStringLiteral("1");
        m_feedback.hasJoints = true;
        m_feedback.joints = {0.0, -90.0, 90.0, 0.0, 90.0, 0.0};
        m_feedback.flange.valid = true;
        m_feedback.capabilities = {
            {QStringLiteral("step"), true}, {QStringLiteral("enable"), true},
            {QStringLiteral("disable"), true}, {QStringLiteral("reset"), true},
            {QStringLiteral("tool"), true}};

        m_feedbackTimer.setInterval(20);
        connect(&m_feedbackTimer, &QTimer::timeout, this, &EkiSimulator::onFeedbackTick);
        connect(&m_server, &QTcpServer::newConnection, this, &EkiSimulator::onNewConnection);
    }

    bool EkiSimulator::listen(quint16 port, QString &error)
    {
        error.clear();
        if (m_server.isListening())
            m_server.close();
        if (!m_server.listen(QHostAddress::LocalHost, port))
        {
            error = m_server.errorString();
            return false;
        }
        return true;
    }

    void EkiSimulator::close()
    {
        m_feedbackTimer.stop();
        if (m_client)
        {
            m_client->disconnect(this);
            m_client->abort();
            m_client->deleteLater();
            m_client = nullptr;
        }
        m_server.close();
    }

    quint16 EkiSimulator::port() const
    {
        return m_server.serverPort();
    }

    void EkiSimulator::setSessionId(quint64 sessionId)
    {
        m_sessionId = sessionId == 0 ? 1 : sessionId;
    }

    void EkiSimulator::setFeedbackIntervalMs(int ms)
    {
        m_feedbackTimer.setInterval(qBound(5, ms, 60000));
        if (m_feedbackTimer.isActive())
            m_feedbackTimer.start();
    }

    void EkiSimulator::setCompleteAfterTicks(int ticks)
    {
        m_completeAfterTicks = qMax(0, ticks);
    }

    void EkiSimulator::setRejectCommands(bool reject, const QString &code,
                                         const QString &message)
    {
        m_rejectCommands = reject;
        m_rejectCode = code;
        m_rejectMessage = message;
    }

    void EkiSimulator::pauseFeedback(bool paused)
    {
        if (paused)
            m_feedbackTimer.stop();
        else if (m_client)
        {
            m_feedbackTimer.start();
            sendState();
        }
    }

    void EkiSimulator::setJoints(const JointVector &joints)
    {
        m_feedback.joints = joints;
        m_feedback.hasJoints = true;
    }

    void EkiSimulator::setFlange(const EkiFlange &flange)
    {
        m_feedback.flange = flange;
    }

    void EkiSimulator::setCapabilities(const QMap<QString, bool> &capabilities)
    {
        m_feedback.capabilities = capabilities;
    }

    void EkiSimulator::sendRaw(const QByteArray &bytes)
    {
        if (m_client && m_client->state() == QAbstractSocket::ConnectedState)
            m_client->write(bytes);
    }

    void EkiSimulator::sendOperationState(const QString &id, const QString &state,
                                          const QString &code, const QString &message)
    {
        m_operationId = id;
        m_operationState = state;
        m_feedback.operationCode = code;
        m_feedback.operationMessage = message;
        sendState();
    }

    int EkiSimulator::commandCount(const QString &id) const
    {
        return m_executionCounts.value(id, 0);
    }

    int EkiSimulator::totalCommandCount() const
    {
        return m_totalCommands;
    }

    void EkiSimulator::onNewConnection()
    {
        while (m_server.hasPendingConnections())
        {
            QTcpSocket *socket = m_server.nextPendingConnection();
            if (!socket)
                continue;
            if (m_client)
            {
                // 单客户端模拟器：新连接替换旧连接。
                m_client->disconnect(this);
                m_client->abort();
                m_client->deleteLater();
            }
            m_client = socket;
            m_framer.clear();
            connect(m_client, &QTcpSocket::readyRead, this, &EkiSimulator::onReadyRead);
            connect(m_client, &QTcpSocket::disconnected, this, &EkiSimulator::onDisconnected);
            emit clientConnected();
            m_feedbackTimer.start();
            sendState();
        }
    }

    void EkiSimulator::onDisconnected()
    {
        m_feedbackTimer.stop();
        if (m_client)
        {
            m_client->deleteLater();
            m_client = nullptr;
        }
    }

    void EkiSimulator::onReadyRead()
    {
        if (!m_client)
            return;
        m_framer.append(m_client->readAll());
        while (true)
        {
            QByteArray payload;
            QString error;
            if (!m_framer.next(payload, error))
            {
                if (!error.isEmpty())
                    qWarning().noquote() << "[eki-simulator] 帧错误:" << error;
                return;
            }
            processCommand(payload);
        }
    }

    void EkiSimulator::processCommand(const QByteArray &payload)
    {
        EkiCommand command;
        const EkiParseResult result = m_protocol.parseCommand(payload, command);
        if (!result.valid)
        {
            qWarning().noquote() << "[eki-simulator] 命令非法:" << result.message;
            return;
        }

        if (command.sessionId != m_sessionId)
        {
            sendOperationState(command.id, QStringLiteral("REJECTED"),
                               QStringLiteral("EKI_SESSION"),
                               QStringLiteral("会话不匹配"));
            return;
        }
        if (m_seenIds.contains(command.id))
        {
            sendOperationState(command.id, QStringLiteral("REJECTED"),
                               QStringLiteral("EKI_DUPLICATE"),
                               QStringLiteral("重复操作 ID，未再次执行"));
            return;
        }
        m_seenIds.insert(command.id);

        if (m_rejectCommands)
        {
            sendOperationState(command.id, QStringLiteral("REJECTED"),
                               m_rejectCode.isEmpty() ? QStringLiteral("EKI_REJECTED")
                                                      : m_rejectCode,
                               m_rejectMessage);
            return;
        }

        m_executionCounts[command.id] += 1;
        ++m_totalCommands;
        m_operationId = command.id;
        m_currentOp = command.op;
        if (command.op == QStringLiteral("SET_TOOL"))
            m_toolParams = command.params;
        m_operationState = QStringLiteral("ACCEPTED");
        m_operationTicks = 0;
        m_feedback.operationCode.clear();
        m_feedback.operationMessage.clear();
        emit commandReceived(command.id, command.op);
        sendState();
    }

    void EkiSimulator::onFeedbackTick()
    {
        if (!m_client)
            return;

        if (!m_operationId.isEmpty())
        {
            if (m_operationState == QStringLiteral("COMPLETED")
                || m_operationState == QStringLiteral("STOPPED")
                || m_operationState == QStringLiteral("REJECTED")
                || m_operationState == QStringLiteral("FAULT"))
            {
                // 终态只保留一个反馈周期，随后清空，避免重复终态干扰新操作。
                m_operationId.clear();
                m_operationState.clear();
                m_currentOp.clear();
            }
            else if (m_operationState == QStringLiteral("ACCEPTED"))
            {
                m_operationState = QStringLiteral("RUNNING");
                m_operationTicks = 0;
            }
            else if (m_operationState == QStringLiteral("RUNNING"))
            {
                ++m_operationTicks;
                if (m_operationTicks >= m_completeAfterTicks)
                {
                    m_operationState = m_currentOp == QStringLiteral("STOP")
                                           ? QStringLiteral("STOPPED")
                                           : QStringLiteral("COMPLETED");
                    if (m_currentOp == QStringLiteral("SET_TOOL") && m_toolAutoApply)
                    {
                        auto parseParam = [this](const QString &key, double &out) {
                            bool ok = false;
                            const double value = m_toolParams.value(key).toDouble(&ok);
                            if (!ok || !std::isfinite(value)) return false;
                            out = value;
                            return true;
                        };
                        EkiToolState state;
                        const bool ok = parseParam(QStringLiteral("x"), state.x)
                            && parseParam(QStringLiteral("y"), state.y)
                            && parseParam(QStringLiteral("z"), state.z)
                            && parseParam(QStringLiteral("a"), state.a)
                            && parseParam(QStringLiteral("b"), state.b)
                            && parseParam(QStringLiteral("c"), state.c)
                            && parseParam(QStringLiteral("mass"), state.mass)
                            && parseParam(QStringLiteral("cog_x"), state.cogX)
                            && parseParam(QStringLiteral("cog_y"), state.cogY)
                            && parseParam(QStringLiteral("cog_z"), state.cogZ);
                        if (ok)
                        {
                            state.valid = true;
                            state.version = QStringLiteral("tool-rev-%1").arg(++m_toolRevision);
                            m_feedback.tool = state;
                        }
                    }
                }
            }
        }
        sendState();
    }

    void EkiSimulator::sendState()
    {
        if (!m_client || m_client->state() != QAbstractSocket::ConnectedState)
            return;

        m_feedback.version = m_config.protocolVersion;
        m_feedback.sessionId = m_sessionId;
        m_feedback.seq = ++m_seq;
        m_feedback.timestampMs = QDateTime::currentMSecsSinceEpoch();
        m_feedback.operationId = m_operationId;
        m_feedback.operationState = m_operationState;

        const QByteArray payload = m_protocol.buildState(m_feedback);
        m_client->write(EkiFramer::frame(payload));
    }

} // namespace sanding_ui
