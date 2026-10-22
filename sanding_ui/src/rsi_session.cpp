/**
 * @file rsi_session.cpp
 * @brief RSI UDP 会话状态机实现。
 */
#include "sanding_ui/rsi_session.h"

#include <QHostAddress>
#include <QNetworkDatagram>

namespace sanding_ui
{
    RsiSession::RsiSession(QObject *parent) : QObject(parent)
    {
        m_clock.start();
        connect(&m_socket, &QUdpSocket::readyRead, this, &RsiSession::onReadyRead);
        connect(&m_watchdog, &QTimer::timeout, this, &RsiSession::onWatchdog);
    }

    void RsiSession::configure(const RsiConfig &config)
    {
        m_protocol.setConfig(config);
        const int interval = qMax(1, config.feedbackTimeoutMs / 2);
        m_watchdog.setInterval(interval);
    }

    const RsiConfig &RsiSession::config() const { return m_protocol.config(); }

    QString RsiSession::stateName() const
    {
        switch (m_state)
        {
        case State::Idle:
            return QStringLiteral("IDLE");
        case State::Listening:
            return QStringLiteral("LISTENING");
        case State::Synchronized:
            return QStringLiteral("SYNCHRONIZED");
        case State::Fault:
            return QStringLiteral("FAULT");
        }
        return QStringLiteral("IDLE");
    }

    bool RsiSession::bind(QString &error)
    {
        if (m_socket.state() == QAbstractSocket::BoundState)
            return true;
        const RsiConfig &config = m_protocol.config();
        const QHostAddress address(config.bindAddress);
        if (!m_socket.bind(address, config.bindPort, QUdpSocket::ShareAddress))
        {
            error = m_socket.errorString();
            raiseFault(QStringLiteral("RSI_BIND_FAILED"), error);
            return false;
        }
        m_metrics = Metrics();
        m_haveIpoc = false;
        m_lastIpoc = 0;
        m_lastReceiveMs = m_clock.elapsed();
        setState(State::Listening);
        m_watchdog.start();
        return true;
    }

    void RsiSession::close()
    {
        m_watchdog.stop();
        m_socket.close();
        m_haveIpoc = false;
        setState(State::Idle);
    }

    void RsiSession::setState(State state)
    {
        if (m_state == state)
            return;
        m_state = state;
        emit stateChanged();
    }

    void RsiSession::raiseFault(const QString &code, const QString &message)
    {
        m_state = State::Fault;
        emit stateChanged();
        emit faultRaised(code, message);
    }

    bool RsiSession::sourceAllowed(const QHostAddress &address, quint16 port) const
    {
        const RsiConfig &config = m_protocol.config();
        if (config.peerAddress.trimmed().isEmpty())
            return true; // 监视模式允许任意来源；真实执行配置要求已约束对端。
        if (QHostAddress(config.peerAddress) != address)
            return false;
        if (config.peerPort != 0 && config.peerPort != port)
            return false;
        return true;
    }

    void RsiSession::onReadyRead()
    {
        const int maxBytes = m_protocol.config().maxMessageBytes;
        while (m_socket.hasPendingDatagrams())
        {
            const QNetworkDatagram datagram = m_socket.receiveDatagram(maxBytes + 1);
            if (!datagram.isValid())
                break;
            const QByteArray payload = datagram.data();
            if (payload.size() > maxBytes)
            {
                ++m_metrics.dropped;
                emit metricsChanged();
                continue;
            }
            if (!sourceAllowed(datagram.senderAddress(), static_cast<quint16>(datagram.senderPort())))
            {
                ++m_metrics.dropped;
                emit metricsChanged();
                continue;
            }
            RsiFrame frame;
            const RsiParseResult parsed = m_protocol.parse(payload, frame);
            if (!parsed.valid)
            {
                ++m_metrics.parseErrors;
                emit metricsChanged();
                if (m_state == State::Synchronized)
                    raiseFault(QStringLiteral("RSI_PARSE"), parsed.message);
                continue;
            }

            if (m_haveIpoc)
            {
                if (frame.ipoc == m_lastIpoc)
                {
                    ++m_metrics.duplicate;
                    emit metricsChanged();
                    raiseFault(QStringLiteral("RSI_DUPLICATE_IPOC"),
                               QStringLiteral("收到重复周期标识"));
                    continue;
                }
                if (frame.ipoc < m_lastIpoc)
                {
                    ++m_metrics.outOfOrder;
                    emit metricsChanged();
                    raiseFault(QStringLiteral("RSI_IPOC_ROLLBACK"),
                               QStringLiteral("周期标识回退或控制器重启"));
                    continue;
                }
            }

            m_haveIpoc = true;
            m_lastIpoc = frame.ipoc;
            frame.sourceAddress = datagram.senderAddress().toString();
            frame.sourcePort = static_cast<quint16>(datagram.senderPort());
            frame.receiveMonotonicMs = m_clock.elapsed();
            m_lastReceiveMs = frame.receiveMonotonicMs;
            m_lastFrame = frame;
            ++m_metrics.received;

            if (m_state == State::Listening || m_state == State::Fault)
                setState(State::Synchronized);
            emit feedbackReceived(frame);
            emit cycleReceived(frame.ipoc);
            emit metricsChanged();
        }
    }

    void RsiSession::onWatchdog()
    {
        if (m_state != State::Synchronized)
            return;
        const qint64 age = m_clock.elapsed() - m_lastReceiveMs;
        if (age > m_protocol.config().feedbackTimeoutMs)
        {
            ++m_metrics.timeouts;
            emit metricsChanged();
            raiseFault(QStringLiteral("RSI_TIMEOUT"), QStringLiteral("RSI 反馈超时"));
        }
    }

    void RsiSession::sendResponse(const JointVector &corrections, bool stopRequest,
                                  const QString &status)
    {
        if (m_socket.state() != QAbstractSocket::BoundState || !m_haveIpoc)
            return;
        const QByteArray payload = m_protocol.buildResponse(corrections, m_lastIpoc, stopRequest, status);
        const RsiConfig &config = m_protocol.config();
        QHostAddress target;
        quint16 port = 0;
        if (!config.peerAddress.trimmed().isEmpty() && config.peerPort != 0)
        {
            target = QHostAddress(config.peerAddress);
            port = config.peerPort;
        }
        else
        {
            target = QHostAddress(m_lastFrame.sourceAddress);
            port = m_lastFrame.sourcePort;
        }
        if (target.isNull() || port == 0)
            return;
        m_socket.writeDatagram(payload, target, port);
    }

} // namespace sanding_ui
