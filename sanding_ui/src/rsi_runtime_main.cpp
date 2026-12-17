/**
 * @file rsi_runtime_main.cpp
 * @brief 独立 sanding_rsi_runtime 进程：IPC 命令管理 + RSI 周期采样执行。
 *
 * 周期处理只使用不可变、已验证的轨迹内存数据；不访问 QML/UI、不加载文件、
 * 不做 IK、不等待磁盘或 UI 锁。周期由所属线程的 UDP 会话驱动。
 */
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <memory>

#include "sanding_ui/joint_trajectory.h"
#include "sanding_ui/rsi_config_loader.h"
#include "sanding_ui/rsi_ipc.h"
#include "sanding_ui/rsi_protocol.h"
#include "sanding_ui/rsi_session.h"
#include "sanding_ui/rsi_simulator.h"

using namespace sanding_ui;

namespace
{
    enum class RuntimeState
    {
        Idle,
        Monitoring,
        Loaded,
        Prepared,
        Running,
        PendingStop,
        Paused,
        Stopped,
        Completed,
        Fault
    };

    enum class PendingStop
    {
        None,
        Pause,
        Stop,
        Complete
    };

    struct MotionPermit
    {
        QString source;
        quint64 sessionId = 0;
        qint64 expiresAtMs = 0;
        QString profileHash;
        bool valid = false;
    };

    QString stateName(RuntimeState state)
    {
        switch (state)
        {
        case RuntimeState::Idle:
            return QStringLiteral("IDLE");
        case RuntimeState::Monitoring:
            return QStringLiteral("MONITOR");
        case RuntimeState::Loaded:
            return QStringLiteral("LOADED");
        case RuntimeState::Prepared:
            return QStringLiteral("PREPARED");
        case RuntimeState::Running:
            return QStringLiteral("RUNNING");
        case RuntimeState::PendingStop:
            return QStringLiteral("PENDING_STOP");
        case RuntimeState::Paused:
            return QStringLiteral("PAUSED");
        case RuntimeState::Stopped:
            return QStringLiteral("STOPPED");
        case RuntimeState::Completed:
            return QStringLiteral("COMPLETED");
        case RuntimeState::Fault:
            return QStringLiteral("FAULT");
        }
        return QStringLiteral("IDLE");
    }

    QJsonArray vectorToJson(const JointVector &v)
    {
        QJsonArray array;
        for (double x : v)
            array.append(x);
        return array;
    }

    bool jsonToVector(const QJsonValue &value, JointVector &out)
    {
        if (!value.isArray())
            return false;
        const QJsonArray array = value.toArray();
        if (array.size() != kJointCount)
            return false;
        for (int i = 0; i < kJointCount; ++i)
        {
            if (!array.at(i).isDouble())
                return false;
            out[static_cast<std::size_t>(i)] = array.at(i).toDouble();
        }
        return true;
    }

    class RsiRuntime : public QObject
    {
        Q_OBJECT

    public:
        explicit RsiRuntime(QObject *parent = nullptr) : QObject(parent)
        {
            m_clock.start();
            connect(&m_server, &QLocalServer::newConnection, this, &RsiRuntime::onNewConnection);
            connect(&m_session, &RsiSession::cycleReceived, this, &RsiRuntime::onCycle);
            connect(&m_session, &RsiSession::feedbackReceived, this, &RsiRuntime::onFeedback);
            connect(&m_session, &RsiSession::stateChanged, this, [this] { pushStatus(); });
            connect(&m_session, &RsiSession::faultRaised, this, &RsiRuntime::onSessionFault);
            connect(&m_simulator, &RsiSimulator::stopConfirmedChanged, this, &RsiRuntime::onStopConfirmed);
            connect(&m_statusTimer, &QTimer::timeout, this, &RsiRuntime::onStatusTick);
            m_statusTimer.setInterval(100);
        }

        bool start(const QString &serverName, const QString &configPath, bool simulator,
                   QString &error)
        {
            if (!RsiConfigLoader::load(configPath, m_config, m_limits, m_trajConfig, error))
                return false;
            m_simulatorEnabled = simulator;
            if (m_simulatorEnabled)
            {
                // 离线模拟强制 loopback 对端，不读取现场地址。
                m_config.bindAddress = QStringLiteral("127.0.0.1");
                if (m_config.bindPort == 0)
                    m_config.bindPort = 56800;
                m_config.peerAddress = QStringLiteral("127.0.0.1");
                m_config.peerPort = 0;
                m_config.enabled = true;
            }
            m_session.configure(m_config);
            QLocalServer::removeServer(serverName);
            if (!m_server.listen(serverName))
            {
                error = QStringLiteral("无法监听 IPC 端口：%1").arg(m_server.errorString());
                return false;
            }
            error.clear();
            return true;
        }

    private slots:
        void onNewConnection()
        {
            while (m_server.hasPendingConnections())
            {
                QLocalSocket *socket = m_server.nextPendingConnection();
                if (m_client)
                    m_client->deleteLater();
                m_client = socket;
                m_framer.clear();
                connect(m_client, &QLocalSocket::readyRead, this, &RsiRuntime::onClientReadyRead);
                connect(m_client, &QLocalSocket::disconnected, this, &RsiRuntime::onClientDisconnected);
                pushStatus();
            }
        }

        void onClientDisconnected()
        {
            // 上位机断开/IPC 中断：不得继续按旧许可运行；请求停止并等待机器人确认，
            // 未确认前状态保持 PendingStop，不宣称已停止。
            if (m_state == RuntimeState::Running)
            {
                m_permit.valid = false;
                m_pendingStop = PendingStop::Stop;
                m_stopRequestMs = m_clock.elapsed();
                m_session.sendResponse(m_lastCorrections, true, QStringLiteral("Stop"));
                setState(RuntimeState::PendingStop);
            }
            else if (m_state == RuntimeState::Prepared)
            {
                m_permit.valid = false;
                setState(RuntimeState::Loaded);
            }
            if (m_client)
                m_client->deleteLater();
            m_client = nullptr;
        }

        void onClientReadyRead()
        {
            if (!m_client)
                return;
            m_framer.append(m_client->readAll());
            for (;;)
            {
                QJsonObject object;
                QString frameError;
                if (!m_framer.next(object, frameError))
                {
                    if (!frameError.isEmpty())
                        sendResponse(QString(), QStringLiteral("error"),
                                     QStringLiteral("IPC_FRAME"), {{QStringLiteral("message"), frameError}});
                    return;
                }
                handleRequest(object.value(QStringLiteral("command")).toString(),
                              object.value(QStringLiteral("args")).toObject());
            }
        }

        void onCycle(quint64 ipoc)
        {
            if (m_state == RuntimeState::Running)
            {
                if (!permitValid())
                {
                    enterFault(QStringLiteral("PERMIT_EXPIRED"), QStringLiteral("运动许可已过期"));
                    return;
                }
                sampleAndRespond(ipoc);
            }
            else if (m_state == RuntimeState::PendingStop)
            {
                // 停止/暂停期间继续回复停止请求，等待机器人确认。
                m_session.sendResponse(m_lastCorrections, true, QStringLiteral("Stop"));
            }
        }

        void onFeedback(const RsiFrame &frame)
        {
            if (frame.hasActualPosition)
                m_lastActual = frame.actualPosition;
            m_haveActual = frame.hasActualPosition;
            pushStatus();
        }

        void onSessionFault(const QString &code, const QString &message)
        {
            if (m_state == RuntimeState::Running || m_state == RuntimeState::PendingStop
                || m_state == RuntimeState::Prepared)
            {
                m_session.sendResponse(m_lastCorrections, true, QStringLiteral("Stop"));
                enterFault(code, message);
            }
        }

        void onStopConfirmed()
        {
            if (m_state != RuntimeState::PendingStop)
                return;
            const PendingStop pending = m_pendingStop;
            m_pendingStop = PendingStop::None;
            if (pending == PendingStop::Complete)
            {
                m_permit.valid = false;
                m_simulator.stop();
                setState(RuntimeState::Completed);
                pushEvent(QStringLiteral("completed"),
                          {{QStringLiteral("durationSec"), m_trajectory.duration()},
                           {QStringLiteral("samples"), static_cast<double>(m_samples)},
                           {QStringLiteral("maxFollowError"), m_maxFollowError}});
                return;
            }
            m_simulator.stop();
            m_permit.valid = false;
            setState(pending == PendingStop::Pause ? RuntimeState::Paused : RuntimeState::Stopped);
        }

        void onStatusTick()
        {
            if (m_state == RuntimeState::PendingStop)
            {
                if (m_clock.elapsed() - m_stopRequestMs > m_config.stopConfirmTimeoutMs)
                {
                    enterFault(QStringLiteral("STOP_UNCONFIRMED"), QStringLiteral("停止未获机器人确认"));
                    return;
                }
            }
            if (m_state == RuntimeState::Running && !permitValid())
                enterFault(QStringLiteral("PERMIT_EXPIRED"), QStringLiteral("运动许可已过期"));
            pushStatus();
        }

    private:
        void handleRequest(const QString &command, const QJsonObject &args)
        {
            if (command == QStringLiteral("hello"))
            {
                sendResponse(command, QStringLiteral("ok"), QString(),
                             {{QStringLiteral("profile"), m_config.profileName},
                              {QStringLiteral("state"), stateName(m_state)}});
                return;
            }
            if (command == QStringLiteral("status"))
            {
                sendResponse(command, QStringLiteral("ok"), QString(), statusJson());
                return;
            }
            if (command == QStringLiteral("monitor"))
            {
                handleMonitor(command);
                return;
            }
            if (command == QStringLiteral("load"))
            {
                handleLoad(command, args);
                return;
            }            if (command == QStringLiteral("prepare"))
            {
                handlePrepare(command, args);
                return;
            }
            if (command == QStringLiteral("start"))
            {
                handleStart(command, args);
                return;
            }
            if (command == QStringLiteral("permit_renew"))
            {
                handlePermitRenew(command, args);
                return;
            }
            if (command == QStringLiteral("revoke"))
            {
                handleRevoke(command);
                return;
            }
            if (command == QStringLiteral("pause") || command == QStringLiteral("stop"))
            {
                handleStopRequest(command, command == QStringLiteral("pause"));
                return;
            }
            if (command == QStringLiteral("reset"))
            {
                handleReset(command);
                return;
            }
            if (command == QStringLiteral("sim_set_auto_stop_confirm"))
            {
                handleSimAutoStop(command, args);
                return;
            }
            if (command == QStringLiteral("sim_confirm_stop"))
            {
                handleSimConfirmStop(command);
                return;
            }
            sendResponse(command, QStringLiteral("error"), QStringLiteral("UNKNOWN_COMMAND"),
                         {{QStringLiteral("message"), QStringLiteral("未知命令")}});
        }

        void handleMonitor(const QString &command)
        {
            if (m_state == RuntimeState::Running || m_state == RuntimeState::PendingStop)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("BUSY"),
                             {{QStringLiteral("message"), QStringLiteral("执行中禁止切换监视")}});
                return;
            }
            QString bindError;
            if (!m_session.bind(bindError))
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("RSI_BIND_FAILED"),
                             {{QStringLiteral("message"), bindError}});
                return;
            }
            m_statusTimer.start();
            setState(RuntimeState::Monitoring);
            sendResponse(command, QStringLiteral("ok"), QString(), statusJson());
        }

        void handleLoad(const QString &command, const QJsonObject &args)
        {
            if (m_state == RuntimeState::Running || m_state == RuntimeState::PendingStop)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("BUSY"),
                             {{QStringLiteral("message"), QStringLiteral("执行中禁止重载轨迹")}});
                return;
            }
            const QJsonValue trajectoryValue = args.value(QStringLiteral("trajectory"));
            QByteArray trajectoryJson;
            if (trajectoryValue.isString())
                trajectoryJson = trajectoryValue.toString().toUtf8();
            else if (trajectoryValue.isObject())
                trajectoryJson = QJsonDocument(trajectoryValue.toObject()).toJson(QJsonDocument::Compact);
            else
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("NO_TRAJECTORY"),
                             {{QStringLiteral("message"), QStringLiteral("缺少轨迹数据")}});
                return;
            }

            JointTrajectory trajectory;
            QString parseError;
            if (!JointTrajectoryCodec::fromJson(trajectoryJson, trajectory, parseError, m_trajConfig))
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("TRAJECTORY_PARSE"),
                             {{QStringLiteral("message"), parseError}});
                return;
            }
            if (!m_config.robotModel.isEmpty() && trajectory.robotModel != m_config.robotModel)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("MODEL_MISMATCH"),
                             {{QStringLiteral("message"), QStringLiteral("轨迹模型与设备档案不匹配")}});
                return;
            }
            const TrajectoryValidationResult validation =
                TrajectoryValidator::validate(trajectory, m_limits, m_trajConfig);
            if (!validation.valid)
            {
                sendResponse(command, QStringLiteral("error"), validation.code,
                             {{QStringLiteral("message"), validation.message}});
                return;
            }
            m_trajectory = trajectory;
            m_sampler = std::make_unique<TrajectorySampler>(m_trajectory);
            m_trajectoryName = args.value(QStringLiteral("name")).toString();
            m_permit.valid = false;
            setState(RuntimeState::Loaded);
            sendResponse(command, QStringLiteral("ok"), QString(),
                         {{QStringLiteral("points"), m_trajectory.points.size()},
                          {QStringLiteral("durationSec"), m_trajectory.duration()}});
        }

        void handlePrepare(const QString &command, const QJsonObject &args)
        {
            if (!m_sampler || (m_state != RuntimeState::Loaded && m_state != RuntimeState::Stopped
                               && m_state != RuntimeState::Paused))
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("NOT_LOADED"),
                             {{QStringLiteral("message"), QStringLiteral("尚未加载有效轨迹")}});
                return;
            }
            QString blockReason;
            if (!m_simulatorEnabled && !m_config.enabled)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("PROFILE_DISABLED"),
                             {{QStringLiteral("message"), QStringLiteral("现场设备档案未启用，禁止真实轨迹")}});
                return;
            }
            if (!m_simulatorEnabled && RsiProtocol::hasRealExecutionBlockers(m_config, blockReason))
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("PROFILE_INCOMPLETE"),
                             {{QStringLiteral("message"), blockReason}});
                return;
            }
            JointVector startPosition = m_lastActual;
            if (!m_haveActual && jsonToVector(args.value(QStringLiteral("start_position")), startPosition))
                m_haveActual = true;
            if (m_haveActual)
            {
                const TrajectoryValidationResult validation =
                    TrajectoryValidator::validate(m_trajectory, m_limits, m_trajConfig, &startPosition);
                if (!validation.valid)
                {
                    sendResponse(command, QStringLiteral("error"), validation.code,
                                 {{QStringLiteral("message"), validation.message}});
                    return;
                }
            }
            // 每次准备都使旧许可失效：切换通道/重新准备后必须由上位机重新授予新短期许可。
            m_permit.valid = false;
            setState(RuntimeState::Prepared);
            sendResponse(command, QStringLiteral("ok"), QString(), statusJson());
        }

        void handleStart(const QString &command, const QJsonObject &args)
        {
            if (m_state != RuntimeState::Prepared)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("NOT_PREPARED"),
                             {{QStringLiteral("message"), QStringLiteral("轨迹未通过准备校验")}});
                return;
            }
            MotionPermit permit;
            const QJsonObject permitJson = args.value(QStringLiteral("permit")).toObject();
            permit.source = permitJson.value(QStringLiteral("source")).toString();
            permit.sessionId = static_cast<quint64>(permitJson.value(QStringLiteral("session_id")).toDouble());
            const qint64 expiresInMs = static_cast<qint64>(permitJson.value(QStringLiteral("expires_in_ms")).toDouble());
            permit.profileHash = permitJson.value(QStringLiteral("profile_hash")).toString();
            if (permit.source.isEmpty() || permit.source == QStringLiteral("demo") || expiresInMs <= 0)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("PERMIT_INVALID"),
                             {{QStringLiteral("message"), QStringLiteral("缺少有效真实运动许可")}});
                return;
            }
            if (!m_simulatorEnabled)
            {
                if (permit.sessionId != m_config.sessionId
                    || permit.profileHash != m_config.profileHash)
                {
                    sendResponse(command, QStringLiteral("error"), QStringLiteral("PERMIT_MISMATCH"),
                                 {{QStringLiteral("message"), QStringLiteral("许可与当前设备档案/会话不匹配")}});
                    return;
                }
            }
            permit.expiresAtMs = m_clock.elapsed() + expiresInMs;
            permit.valid = true;
            m_permit = permit;

            QString bindError;
            if (!m_session.bind(bindError))
            {
                enterFault(QStringLiteral("RSI_BIND_FAILED"), bindError);
                sendResponse(command, QStringLiteral("error"), QStringLiteral("RSI_BIND_FAILED"),
                             {{QStringLiteral("message"), bindError}});
                return;
            }
            m_lastCorrections = m_trajectory.points.first().position;
            m_maxFollowError = 0.0;
            m_samples = 0;
            m_cycleCount = 0;
            m_runStartMs = m_clock.elapsed();
            m_haveActual = m_haveActual; // 保留最近反馈
            setState(RuntimeState::Running);
            if (m_simulatorEnabled)
            {
                QString simulatorError;
                if (m_simulator.start(QStringLiteral("127.0.0.1"), m_config.bindPort,
                                      m_config.cycleMs, simulatorError))
                {
                    m_simulator.setActualPosition(m_trajectory.points.first().position);
                }
            }
            sendResponse(command, QStringLiteral("ok"), QString(), statusJson());
        }

        void handleStopRequest(const QString &command, bool pause)
        {
            if (m_state == RuntimeState::PendingStop)
            {
                // 停止请求优先且幂等：重复请求不报错，不产生新运动请求。
                sendResponse(command, QStringLiteral("ok"), QString(), statusJson());
                return;
            }
            if (m_state != RuntimeState::Running)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("NOT_RUNNING"),
                             {{QStringLiteral("message"), QStringLiteral("当前未在运行")}});
                return;
            }
            m_pendingStop = pause ? PendingStop::Pause : PendingStop::Stop;
            m_stopRequestMs = m_clock.elapsed();
            m_session.sendResponse(m_lastCorrections, true, QStringLiteral("Stop"));
            setState(RuntimeState::PendingStop);
            sendResponse(command, QStringLiteral("ok"), QString(), statusJson());
        }

        void handlePermitRenew(const QString &command, const QJsonObject &args)
        {
            const QString source = args.value(QStringLiteral("source")).toString();
            const quint64 sessionId = static_cast<quint64>(args.value(QStringLiteral("session_id")).toDouble());
            const QString profileHash = args.value(QStringLiteral("profile_hash")).toString();
            const qint64 expiresInMs = static_cast<qint64>(args.value(QStringLiteral("expires_in_ms")).toDouble());
            if (!m_permit.valid || m_clock.elapsed() >= m_permit.expiresAtMs)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("PERMIT_EXPIRED"),
                             {{QStringLiteral("message"), QStringLiteral("许可已失效，不能续期")}});
                return;
            }
            if (source != m_permit.source || sessionId != m_permit.sessionId
                || profileHash != m_permit.profileHash)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("PERMIT_MISMATCH"),
                             {{QStringLiteral("message"), QStringLiteral("续期未绑定同一来源、会话与档案")}});
                return;
            }
            if (expiresInMs <= 0 || expiresInMs > 600000)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("PERMIT_INVALID"),
                             {{QStringLiteral("message"), QStringLiteral("续期期限非法")}});
                return;
            }
            m_permit.expiresAtMs = m_clock.elapsed() + expiresInMs;
            sendResponse(command, QStringLiteral("ok"), QString(), statusJson());
        }

        void handleSimAutoStop(const QString &command, const QJsonObject &args)
        {
            if (!m_simulatorEnabled)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("NOT_SIMULATOR"),
                             {{QStringLiteral("message"), QStringLiteral("仅模拟器模式支持")}});
                return;
            }
            const bool enabled = args.value(QStringLiteral("enabled")).toBool(true);
            m_simulator.setAutoConfirmStop(enabled);
            sendResponse(command, QStringLiteral("ok"), QString(), statusJson());
        }

        void handleSimConfirmStop(const QString &command)
        {
            if (!m_simulatorEnabled)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("NOT_SIMULATOR"),
                             {{QStringLiteral("message"), QStringLiteral("仅模拟器模式支持")}});
                return;
            }
            m_simulator.confirmStop();
            sendResponse(command, QStringLiteral("ok"), QString(), statusJson());
        }

        void handleRevoke(const QString &command)
        {
            // 跨进程撤销：立即失效许可；运行中请求停止并等待机器人确认，不自动续跑。
            m_permit.valid = false;
            if (m_state == RuntimeState::Running)
            {
                m_pendingStop = PendingStop::Stop;
                m_stopRequestMs = m_clock.elapsed();
                m_session.sendResponse(m_lastCorrections, true, QStringLiteral("Stop"));
                setState(RuntimeState::PendingStop);
            }
            else if (m_state == RuntimeState::Prepared)
            {
                setState(RuntimeState::Loaded);
            }
            sendResponse(command, QStringLiteral("ok"), QString(), statusJson());
        }

        void handleReset(const QString &command)
        {
            if (m_state == RuntimeState::Running || m_state == RuntimeState::PendingStop)
            {
                sendResponse(command, QStringLiteral("error"), QStringLiteral("BUSY"),
                             {{QStringLiteral("message"), QStringLiteral("执行中禁止复位")}});
                return;
            }
            m_permit.valid = false;
            m_simulator.stop();
            m_session.close();
            m_faultCode.clear();
            m_faultMessage.clear();
            setState(m_sampler ? RuntimeState::Loaded : RuntimeState::Idle);
            sendResponse(command, QStringLiteral("ok"), QString(), statusJson());
        }

        void sampleAndRespond(quint64 ipoc)
        {
            if (!m_sampler || !m_sampler->isValid())
                return;
            // 每个有效周期最多推进一次采样，不按挂钟时间突跳追赶丢失周期。
            const double t = m_trajectory.startTime()
                           + static_cast<double>(m_cycleCount) * m_config.cycleMs / 1000.0;
            ++m_cycleCount;
            const double end = m_trajectory.endTime();
            const double clamped = std::clamp(t, m_trajectory.startTime(), end);
            const JointTrajectoryPoint point = m_sampler->sample(clamped);
            JointVector correction = point.position;
            if (m_config.correctionMode == RsiCorrectionMode::Relative)
            {
                if (!m_haveActual)
                {
                    enterFault(QStringLiteral("NO_ACTUAL_POSITION"),
                               QStringLiteral("相对修正缺少机器人实际位置反馈"));
                    return;
                }
                for (int i = 0; i < kJointCount; ++i)
                {
                    const auto a = static_cast<std::size_t>(i);
                    correction[a] = point.position[a] - m_lastActual[a];
                }
            }
            m_lastCorrections = correction;
            m_session.sendResponse(correction, false, QStringLiteral("Run"));
            ++m_samples;
            if (m_haveActual)
            {
                for (int i = 0; i < kJointCount; ++i)
                {
                    const auto a = static_cast<std::size_t>(i);
                    m_maxFollowError = std::max(m_maxFollowError,
                                                std::abs(m_lastActual[a] - point.position[a]));
                }
                m_simulator.setActualPosition(point.position);
            }
            if (t >= end)
            {
                m_pendingStop = PendingStop::Complete;
                m_stopRequestMs = m_clock.elapsed();
                m_session.sendResponse(correction, true, QStringLiteral("Stop"));
                setState(RuntimeState::PendingStop);
            }
        }

        bool permitValid() const
        {
            return m_permit.valid && m_clock.elapsed() < m_permit.expiresAtMs;
        }

        void setState(RuntimeState state)
        {
            if (m_state == state)
            {
                pushStatus();
                return;
            }
            m_state = state;
            if (state == RuntimeState::Running || state == RuntimeState::PendingStop
                || state == RuntimeState::Monitoring)
                m_statusTimer.start();
            else
                m_statusTimer.stop();
            pushStatus();
        }

        void enterFault(const QString &code, const QString &message)
        {
            m_faultCode = code;
            m_faultMessage = message;
            m_permit.valid = false;
            m_session.sendResponse(m_lastCorrections, true, QStringLiteral("Stop"));
            setState(RuntimeState::Fault);
            pushEvent(QStringLiteral("fault"),
                      {{QStringLiteral("code"), code}, {QStringLiteral("message"), message}});
        }

        QJsonObject statusJson() const
        {
            QJsonObject data;
            data.insert(QStringLiteral("state"), stateName(m_state));
            data.insert(QStringLiteral("profile"), m_config.profileName);
            data.insert(QStringLiteral("ipoc"), static_cast<double>(m_session.lastIpoc()));
            data.insert(QStringLiteral("session_state"), m_session.stateName());
            data.insert(QStringLiteral("trajectory"), m_trajectoryName);
            data.insert(QStringLiteral("fault_code"), m_faultCode);
            data.insert(QStringLiteral("fault_message"), m_faultMessage);
            data.insert(QStringLiteral("stop_confirmed"), m_simulator.stopConfirmed());
            data.insert(QStringLiteral("running"), m_state == RuntimeState::Running);
            data.insert(QStringLiteral("prepared"),
                        m_state == RuntimeState::Prepared || m_state == RuntimeState::Running
                            || m_state == RuntimeState::PendingStop);
            double progress = 0.0;
            if (m_sampler && m_sampler->isValid() && m_trajectory.duration() > 0.0
                && (m_state == RuntimeState::Running || m_state == RuntimeState::PendingStop
                    || m_state == RuntimeState::Completed))
            {
                const double advanced = static_cast<double>(m_cycleCount) * m_config.cycleMs / 1000.0;
                progress = std::clamp(advanced / m_trajectory.duration() * 100.0, 0.0, 100.0);
                if (m_state == RuntimeState::Completed)
                    progress = 100.0;
            }
            data.insert(QStringLiteral("progress"), progress);
            if (m_haveActual)
                data.insert(QStringLiteral("actual"), vectorToJson(m_lastActual));
            return data;
        }

        void pushStatus()
        {
            if (!m_client || m_client->state() != QLocalSocket::ConnectedState)
                return;
            m_client->write(rsiipc::encode(rsiipc::event(QStringLiteral("status"), statusJson())));
            m_client->flush();
        }

        void pushEvent(const QString &name, const QJsonObject &data)
        {
            if (!m_client || m_client->state() != QLocalSocket::ConnectedState)
                return;
            m_client->write(rsiipc::encode(rsiipc::event(name, data)));
            m_client->flush();
        }

        void sendResponse(const QString &command, const QString &status, const QString &code,
                          const QJsonObject &data)
        {
            if (!m_client || m_client->state() != QLocalSocket::ConnectedState)
                return;
            m_client->write(rsiipc::encode(rsiipc::response(command, status, code, data)));
            m_client->flush();
        }

        RsiConfig m_config;
        MotionLimits m_limits;
        TrajectoryConfig m_trajConfig;
        JointTrajectory m_trajectory;
        std::unique_ptr<TrajectorySampler> m_sampler;
        QString m_trajectoryName;
        RsiSession m_session;
        RsiSimulator m_simulator;
        QElapsedTimer m_clock;
        QLocalServer m_server;
        QLocalSocket *m_client = nullptr;
        rsiipc::Framer m_framer;
        QTimer m_statusTimer;
        RuntimeState m_state = RuntimeState::Idle;
        PendingStop m_pendingStop = PendingStop::None;
        MotionPermit m_permit;
        JointVector m_lastActual{};
        JointVector m_lastCorrections{};
        bool m_haveActual = false;
        bool m_simulatorEnabled = false;
        qint64 m_runStartMs = 0;
        qint64 m_stopRequestMs = 0;
        quint64 m_samples = 0;
        quint64 m_cycleCount = 0;
        double m_maxFollowError = 0.0;
        QString m_faultCode;
        QString m_faultMessage;
    };
} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("sanding_rsi_runtime"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("KUKA RSI 连续轨迹运行进程"));
    parser.addHelpOption();
    QCommandLineOption serverOption(QStringLiteral("server"), QStringLiteral("本地 IPC 服务名"), QStringLiteral("name"));
    QCommandLineOption configOption(QStringLiteral("config"), QStringLiteral("device.yaml 路径"), QStringLiteral("path"));
    QCommandLineOption simulatorOption(QStringLiteral("simulator"), QStringLiteral("启用 loopback 模拟器"));
    parser.addOption(serverOption);
    parser.addOption(configOption);
    parser.addOption(simulatorOption);
    parser.process(app);

    const QString serverName = parser.value(serverOption);
    QString configPath = parser.value(configOption);
    if (configPath.isEmpty())
        configPath = RsiConfigLoader::defaultDeviceConfigPath();
    if (serverName.isEmpty() || configPath.isEmpty())
    {
        qCritical().noquote() << "缺少 --server 或 device.yaml 配置路径";
        return 2;
    }

    RsiRuntime runtime;
    QString error;
    if (!runtime.start(serverName, configPath, parser.isSet(simulatorOption), error))
    {
        qCritical().noquote() << "RSI 运行进程启动失败：" << error;
        return 2;
    }
    return app.exec();
}

#include "rsi_runtime_main.moc"
