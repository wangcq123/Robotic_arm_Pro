/**
 * @file rsi_trajectory_controller.cpp
 * @brief HMI 侧 RSI 连续轨迹协调器实现。
 */
#include "sanding_ui/rsi_trajectory_controller.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUrl>

#include "sanding_ui/machine_controller.h"
#include "sanding_ui/rsi_config_loader.h"
#include "sanding_ui/safety_controller.h"

namespace sanding_ui
{
    RsiTrajectoryController::RsiTrajectoryController(MachineController *machine,
                                                     SafetyController *safety, QObject *parent)
        : QObject(parent), m_machine(machine), m_safety(safety)
    {
        m_serverName = QStringLiteral("sanding_rsi_%1").arg(QCoreApplication::applicationPid());
        m_client = new RsiRuntimeClient(this);
        connect(m_client, &RsiRuntimeClient::connected, this, &RsiTrajectoryController::onClientConnected);
        connect(m_client, &RsiRuntimeClient::disconnected, this, &RsiTrajectoryController::onClientDisconnected);
        connect(m_client, &RsiRuntimeClient::responseReceived, this, &RsiTrajectoryController::onResponse);
        connect(m_client, &RsiRuntimeClient::eventReceived, this, &RsiTrajectoryController::onEvent);
        connect(m_client, &RsiRuntimeClient::clientError, this, &RsiTrajectoryController::onClientError);
        m_permitRenewTimer.setSingleShot(false);
        connect(&m_permitRenewTimer, &QTimer::timeout, this, &RsiTrajectoryController::onPermitRenewTick);
        if (m_safety)
        {
            connect(m_safety, &SafetyController::realPermitChanged,
                    this, &RsiTrajectoryController::onSafetyPermitChanged);
            connect(m_safety, &SafetyController::realInputsChanged,
                    this, &RsiTrajectoryController::onSafetyPermitChanged);
        }

        const QString path = RsiConfigLoader::defaultDeviceConfigPath();
        if (!path.isEmpty())
        {
            QString error;
            loadConfiguration(path, error);
        }
        else
        {
            m_validationMessage = QStringLiteral("未找到 device.yaml，RSI 不可用");
        }
    }

    RsiTrajectoryController::~RsiTrajectoryController()
    {
        m_permitRenewTimer.stop();
        if (m_runtimeState == QStringLiteral("RUNNING")
            || m_runtimeState == QStringLiteral("PENDING_STOP"))
        {
            // 退出前请求停止；机器人端需以停止确认/看门狗处理，不能仅以进程退出冒充已停止。
            sendCommand(QStringLiteral("stop"));
        }
        if (m_safety)
        {
            m_safety->revokeRealMotionPermit(QStringLiteral("RSI 控制器退出"));
            releaseMotionOwnership(QStringLiteral("RSI 控制器退出"));
        }
        if (m_client)
            m_client->stopServer();
    }

    bool RsiTrajectoryController::loadConfiguration(const QString &path, QString &error)
    {
        RsiConfig config;
        MotionLimits limits;
        TrajectoryConfig trajConfig;
        if (!RsiConfigLoader::load(path, config, limits, trajConfig, error))
        {
            m_available = false;
            emit configChanged();
            return false;
        }
        m_config = config;
        m_limits = limits;
        m_trajConfig = trajConfig;
        m_configPath = path;
        m_available = true;
        m_validationMessage = m_config.enabled
            ? QStringLiteral("RSI 档案：%1").arg(m_config.profileName)
            : QStringLiteral("RSI 档案未启用");
        emit configChanged();
        return true;
    }

    bool RsiTrajectoryController::permitActive() const
    {
        return m_safety && m_safety->realMotionAllowed();
    }

    QString RsiTrajectoryController::runtimeExecutable() const
    {
        return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("sanding_rsi_runtime"));
    }

    void RsiTrajectoryController::startRuntime()
    {
        if (m_runtimeStarted || !m_available)
            return;
        QString configPath = m_configPath;
        if (configPath.isEmpty())
            configPath = RsiConfigLoader::defaultDeviceConfigPath();
        QStringList arguments{QStringLiteral("--server"), m_serverName,
                              QStringLiteral("--config"), configPath};
        if (m_simulator)
            arguments.append(QStringLiteral("--simulator"));
        QString error;
        if (!m_client->startServer(m_serverName, runtimeExecutable(), arguments, error))
        {
            setError(QStringLiteral("RSI_RUNTIME_START"), error);
            return;
        }
        m_runtimeStarted = true;
    }

    void RsiTrajectoryController::stopRuntime()
    {
        if (!m_client)
            return;
        m_permitRenewTimer.stop();
        releaseMotionOwnership(QStringLiteral("RSI 运行进程停止"));
        m_client->stopServer();
        m_runtimeStarted = false;
        m_runtimeState = QStringLiteral("IDLE");
        m_sessionState = QStringLiteral("IDLE");
        m_prepared = false;
        m_stopConfirmed = false;
        m_progressPercent = 0.0;
        if (m_machine)
            m_machine->setRsiSessionState(QStringLiteral("DISCONNECTED"));
        emit statusChanged();
    }

    void RsiTrajectoryController::setMode(const QString &mode)
    {
        if (mode != QStringLiteral("demo") && mode != QStringLiteral("monitor")
            && mode != QStringLiteral("rsi_trajectory"))
            return;
        if (mode == m_mode)
            return;
        if (mode == QStringLiteral("rsi_trajectory"))
        {
            if (!m_available)
            {
                reject(QStringLiteral("NOT_AVAILABLE"), QStringLiteral("RSI 未配置"));
                return;
            }
            if (!m_simulator && !m_config.enabled)
            {
                reject(QStringLiteral("PROFILE_DISABLED"), QStringLiteral("现场设备档案未启用"));
                return;
            }
            QString reason;
            if (!m_simulator && RsiProtocol::hasRealExecutionBlockers(m_config, reason))
            {
                reject(QStringLiteral("PROFILE_INCOMPLETE"), reason);
                return;
            }
        }
        m_mode = mode;
        if (mode == QStringLiteral("demo"))
            stopRuntime();
        else
            startRuntime();
        if (m_safety)
            m_safety->revokeRealMotionPermit(QStringLiteral("模式切换"));
        emit modeChanged();
    }

    void RsiTrajectoryController::setSimulatorEnabled(bool enabled)
    {
        if (m_simulator == enabled)
            return;
        m_simulator = enabled;
        emit simulatorEnabledChanged();
        if (m_mode != QStringLiteral("demo"))
        {
            stopRuntime();
            startRuntime();
        }
    }

    void RsiTrajectoryController::loadTrajectory(const QString &fileUrl)
    {
        if (m_mode != QStringLiteral("rsi_trajectory"))
        {
            reject(QStringLiteral("MODE"), QStringLiteral("请先切换到真实轨迹模式"));
            return;
        }
        if (!m_client || !m_client->isConnected())
        {
            reject(QStringLiteral("NO_RUNTIME"), QStringLiteral("RSI 运行进程未连接"));
            return;
        }
        const QUrl url(fileUrl);
        if (!url.isLocalFile() || url.toLocalFile().isEmpty())
        {
            reject(QStringLiteral("PATH"), QStringLiteral("请选择本地轨迹文件"));
            return;
        }
        JointTrajectory trajectory;
        QString error;
        if (!JointTrajectoryCodec::loadFile(url.toLocalFile(), trajectory, error, 8 * 1024 * 1024, m_trajConfig))
        {
            m_trajectoryLoaded = false;
            m_validationMessage = error;
            reject(QStringLiteral("TRAJECTORY_PARSE"), error);
            emit trajectoryChanged();
            return;
        }
        if (!m_config.robotModel.isEmpty() && trajectory.robotModel != m_config.robotModel)
        {
            m_trajectoryLoaded = false;
            m_validationMessage = QStringLiteral("轨迹模型与设备档案不匹配");
            reject(QStringLiteral("MODEL_MISMATCH"), m_validationMessage);
            emit trajectoryChanged();
            return;
        }
        const TrajectoryValidationResult validation =
            TrajectoryValidator::validate(trajectory, m_limits, m_trajConfig);
        if (!validation.valid)
        {
            m_trajectoryLoaded = false;
            m_validationMessage = validation.message;
            reject(validation.code, validation.message);
            emit trajectoryChanged();
            return;
        }
        m_trajectory = trajectory;
        m_trajectoryName = QFileInfo(url.toLocalFile()).fileName();
        m_trajectoryLoaded = true;
        m_prepared = false;
        m_validationMessage = QStringLiteral("轨迹校验通过：%1 点 / %2 s")
                                  .arg(trajectory.points.size())
                                  .arg(trajectory.duration(), 0, 'f', 2);
        const QJsonObject args{
            {QStringLiteral("name"), m_trajectoryName},
            {QStringLiteral("trajectory"), QString::fromUtf8(JointTrajectoryCodec::toJson(trajectory))}};
        sendCommand(QStringLiteral("load"), args);
        emit trajectoryChanged();
    }

    void RsiTrajectoryController::prepareTrajectory()
    {
        if (!m_trajectoryLoaded)
        {
            reject(QStringLiteral("NOT_LOADED"), QStringLiteral("请先加载轨迹"));
            return;
        }
        if (!m_client || !m_client->isConnected())
        {
            reject(QStringLiteral("NO_RUNTIME"), QStringLiteral("RSI 运行进程未连接"));
            return;
        }
        if (m_safety && !m_safety->motionOwner().isEmpty()
            && !m_safety->motionOwnershipHeldBy(QStringLiteral("rsi")))
        {
            reject(QStringLiteral("MOTION_OWNERSHIP"),
                   QStringLiteral("运动操作所有权由 %1（%2）持有；冲突请求不排队")
                       .arg(m_safety->motionOwner(), m_safety->motionOperation()));
            return;
        }
        if (m_machine && m_machine->feedbackValid()
            && m_machine->feedbackSource() != QStringLiteral("rsi-simulator"))
        {
            const QVariantMap feedback = m_machine->jointFeedback();
            if (feedback.contains(QStringLiteral("valid")) && feedback.value(QStringLiteral("valid")).toBool())
            {
                JointVector start{};
                bool ok = true;
                for (int i = 0; i < kJointCount; ++i)
                {
                    const QVariant value = feedback.value(QStringLiteral("a%1").arg(i + 1));
                    if (!value.isValid())
                    {
                        ok = false;
                        break;
                    }
                    start[static_cast<std::size_t>(i)] = value.toDouble();
                }
                if (ok)
                {
                    QJsonArray startArray;
                    for (double x : start)
                        startArray.append(x);
                    sendCommand(QStringLiteral("prepare"),
                                QJsonObject{{QStringLiteral("start_position"), startArray}});
                    return;
                }
            }
        }
        sendCommand(QStringLiteral("prepare"));
    }

    void RsiTrajectoryController::startTrajectory()
    {
        if (!m_prepared)
        {
            reject(QStringLiteral("NOT_PREPARED"), QStringLiteral("轨迹尚未准备完成"));
            return;
        }
        if (!m_client || !m_client->isConnected())
        {
            reject(QStringLiteral("NO_RUNTIME"), QStringLiteral("RSI 运行进程未连接"));
            return;
        }
        if (!m_safety)
        {
            reject(QStringLiteral("NO_SAFETY"), QStringLiteral("缺少安全联锁"));
            return;
        }
        if (!m_safety->motionOwnershipHeldBy(QStringLiteral("rsi")))
        {
            if (!m_safety->acquireMotionOwnership(QStringLiteral("rsi"),
                                                  QStringLiteral("trajectory")))
            {
                reject(QStringLiteral("MOTION_OWNERSHIP"),
                       QStringLiteral("运动操作所有权由 %1（%2）持有；冲突请求不排队")
                           .arg(m_safety->motionOwner(), m_safety->motionOperation()));
                return;
            }
        }
        if (!m_safety->realMotionAllowed())
        {
            const bool granted = m_safety->grantRealMotionPermit(
                m_permitSource, m_config.sessionId, m_config.profileHash, permitTtlMs());
            if (!granted)
            {
                releaseMotionOwnership(QStringLiteral("真实运动许可未通过"));
                reject(QStringLiteral("PERMIT_DENIED"), QStringLiteral("真实运动许可未通过"));
                return;
            }
        }
        // 标记本控制器已发起真实运动授权；仅从此状态响应许可撤销（避免准备阶段被误撤销）。
        m_motionAuthorized = true;
        const QJsonObject permit{
            {QStringLiteral("source"), m_permitSource},
            {QStringLiteral("session_id"), static_cast<double>(m_config.sessionId)},
            {QStringLiteral("expires_in_ms"), permitTtlMs()},
            {QStringLiteral("profile_hash"), m_config.profileHash}};
        if (!sendCommand(QStringLiteral("start"), QJsonObject{{QStringLiteral("permit"), permit}}))
        {
            m_permitRenewTimer.stop();
            m_safety->revokeRealMotionPermit(QStringLiteral("启动 IPC 发送失败"));
            releaseMotionOwnership(QStringLiteral("启动 IPC 发送失败"));
            return;
        }
    }

    int RsiTrajectoryController::permitTtlMs() const
    {
        // 短期操作许可：不得以轨迹时长替代新鲜许可续期；运行中由续期定时器按新鲜输入续期。
        const int configured = m_config.permitTimeoutMs;
        const int maxTtl = m_safety ? m_safety->maxRealPermitTtlMs() : configured;
        return qBound(50, configured, qMax(100, maxTtl));
    }

    void RsiTrajectoryController::releaseMotionOwnership(const QString &reason)
    {
        m_motionAuthorized = false;
        if (m_safety && m_safety->motionOwnershipHeldBy(QStringLiteral("rsi")))
            m_safety->releaseMotionOwnership(QStringLiteral("rsi"), reason);
    }

    void RsiTrajectoryController::onSafetyPermitChanged()
    {
        if (!m_safety || !m_motionAuthorized) return;
        if (m_runtimeState != QStringLiteral("RUNNING")
            && m_runtimeState != QStringLiteral("PENDING_STOP")
            && m_runtimeState != QStringLiteral("PREPARED"))
            return;
        if (m_safety->realMotionAllowed()) return;
        // 许可撤销/真实输入过期/报警立即跨进程撤销：请求运行进程停止，不在此处声称已停止。
        m_permitRenewTimer.stop();
        sendCommand(QStringLiteral("revoke"),
                    QJsonObject{{QStringLiteral("reason"), QStringLiteral("真实运动许可已撤销或真实输入失效")}});
        m_errorMessage = QStringLiteral("真实运动许可已撤销或失效，已请求停止；需等待机器人停止确认");
        emit statusChanged();
    }

    void RsiTrajectoryController::onPermitRenewTick()
    {
        if (!m_safety)
        {
            m_permitRenewTimer.stop();
            return;
        }
        if (m_runtimeState != QStringLiteral("RUNNING")
            && m_runtimeState != QStringLiteral("PENDING_STOP"))
        {
            m_permitRenewTimer.stop();
            return;
        }
        const int ttl = permitTtlMs();
        if (!m_safety->renewRealMotionPermit(m_permitSource, m_config.sessionId,
                                             m_config.profileHash, ttl))
        {
            m_permitRenewTimer.stop();
            sendCommand(QStringLiteral("revoke"),
                        QJsonObject{{QStringLiteral("reason"), QStringLiteral("许可续期失败")}});
            m_errorMessage = QStringLiteral("真实运动许可续期失败，已请求停止");
            emit statusChanged();
            return;
        }
        const QJsonObject renew{
            {QStringLiteral("source"), m_permitSource},
            {QStringLiteral("session_id"), static_cast<double>(m_config.sessionId)},
            {QStringLiteral("profile_hash"), m_config.profileHash},
            {QStringLiteral("expires_in_ms"), ttl}};
        if (!sendCommand(QStringLiteral("permit_renew"), renew))
        {
            m_permitRenewTimer.stop();
            m_safety->revokeRealMotionPermit(QStringLiteral("许可续期 IPC 发送失败"));
        }
    }

    void RsiTrajectoryController::pauseTrajectory()
    {
        if (m_runtimeState == QStringLiteral("RUNNING"))
            sendCommand(QStringLiteral("pause"));
    }

    void RsiTrajectoryController::stopTrajectory()
    {
        // 停止请求优先，不经运动所有权拒绝；PendingStop 时允许重复请求（幂等）。
        if (m_runtimeState == QStringLiteral("RUNNING")
            || m_runtimeState == QStringLiteral("PENDING_STOP"))
            sendCommand(QStringLiteral("stop"));
    }

    void RsiTrajectoryController::resetFault()
    {
        m_permitRenewTimer.stop();
        if (m_safety)
        {
            m_safety->revokeRealMotionPermit(QStringLiteral("故障复位"));
            releaseMotionOwnership(QStringLiteral("故障复位"));
        }
        m_errorMessage.clear();
        sendCommand(QStringLiteral("reset"));
        emit statusChanged();
    }

    bool RsiTrajectoryController::sendCommand(const QString &command, const QJsonObject &args)
    {
        if (!m_client)
            return false;
        QString error;
        if (!m_client->sendCommand(command, args, error))
        {
            setError(QStringLiteral("IPC_SEND"), error);
            return false;
        }
        return true;
    }

    void RsiTrajectoryController::onClientConnected()
    {
        if (m_mode != QStringLiteral("demo"))
            sendCommand(QStringLiteral("monitor"));
    }

    void RsiTrajectoryController::onClientDisconnected()
    {
        m_permitRenewTimer.stop();
        releaseMotionOwnership(QStringLiteral("运行进程连接断开"));
        m_runtimeState = QStringLiteral("DISCONNECTED");
        m_sessionState = QStringLiteral("IDLE");
        m_prepared = false;
        if (m_machine)
            m_machine->setRsiSessionState(QStringLiteral("DISCONNECTED"));
        if (m_safety)
            m_safety->revokeRealMotionPermit(QStringLiteral("运行进程连接断开"));
        emit statusChanged();
    }

    void RsiTrajectoryController::onClientError(const QString &code, const QString &message)
    {
        setError(code, message);
    }

    void RsiTrajectoryController::onResponse(const QString &command, const QString &status,
                                             const QString &code, const QJsonObject &data)
    {
        if (status != QStringLiteral("ok"))
        {
            if (command == QStringLiteral("start") || command == QStringLiteral("prepare"))
                m_prepared = false;
            if (command == QStringLiteral("start"))
            {
                m_permitRenewTimer.stop();
                if (m_safety)
                    m_safety->revokeRealMotionPermit(QStringLiteral("启动被拒绝"));
                releaseMotionOwnership(QStringLiteral("启动被拒绝"));
            }
            reject(code, data.value(QStringLiteral("message")).toString(QStringLiteral("命令被拒绝")));
            return;
        }
        if (command == QStringLiteral("load"))
        {
            m_validationMessage = QStringLiteral("运行进程已加载轨迹");
        }
        else if (command == QStringLiteral("prepare"))
        {
            m_prepared = true;
        }
        else if (command == QStringLiteral("start"))
        {
            m_prepared = true;
            m_errorMessage.clear();
            m_permitRenewTimer.start(qMax(50, permitTtlMs() / 2));
        }
        else if (command == QStringLiteral("pause") || command == QStringLiteral("stop"))
        {
            m_prepared = true;
        }
        else if (command == QStringLiteral("reset"))
        {
            m_errorMessage.clear();
            m_permitRenewTimer.stop();
            if (m_safety)
            {
                m_safety->revokeRealMotionPermit(QStringLiteral("故障复位"));
                releaseMotionOwnership(QStringLiteral("故障复位"));
            }
        }
        if (data.contains(QStringLiteral("state")))
            applyStatus(data);
        else
            emit statusChanged();
    }

    void RsiTrajectoryController::onEvent(const QString &event, const QJsonObject &data)
    {
        if (event == QStringLiteral("status"))
        {
            applyStatus(data);
            return;
        }
        if (event == QStringLiteral("fault"))
        {
            const QString code = data.value(QStringLiteral("code")).toString();
            const QString message = data.value(QStringLiteral("message")).toString();
            m_permitRenewTimer.stop();
            if (m_safety)
            {
                m_safety->revokeRealMotionPermit(message);
                releaseMotionOwnership(QStringLiteral("RSI 故障"));
            }
            if (m_machine)
                m_machine->invalidateJointFeedback(message);
            setError(code, message);
            return;
        }
        if (event == QStringLiteral("completed"))
        {
            m_progressPercent = 100.0;
            m_runtimeState = QStringLiteral("COMPLETED");
            m_prepared = false;
            m_permitRenewTimer.stop();
            if (m_safety)
            {
                m_safety->revokeRealMotionPermit(QStringLiteral("轨迹完成"));
                releaseMotionOwnership(QStringLiteral("轨迹完成"));
            }
            QVariantMap result;
            result.insert(QStringLiteral("mode"), m_simulator ? QStringLiteral("simulator")
                                                             : QStringLiteral("rsi_trajectory"));
            result.insert(QStringLiteral("hardwareValidated"), !m_simulator);
            result.insert(QStringLiteral("trajectory"), m_trajectoryName);
            result.insert(QStringLiteral("profile"), m_config.profileName);
            result.insert(QStringLiteral("durationSec"), data.value(QStringLiteral("durationSec")).toDouble());
            result.insert(QStringLiteral("samples"), data.value(QStringLiteral("samples")).toDouble());
            result.insert(QStringLiteral("maxFollowError"), data.value(QStringLiteral("maxFollowError")).toDouble());
            emit trajectoryCompleted(result);
            emit statusChanged();
            return;
        }
    }

    void RsiTrajectoryController::applyStatus(const QJsonObject &data)
    {
        m_runtimeState = data.value(QStringLiteral("state")).toString(m_runtimeState);
        const QString session = data.value(QStringLiteral("session_state")).toString(m_sessionState);
        m_sessionState = session;
        m_prepared = data.value(QStringLiteral("prepared")).toBool(m_prepared);
        m_progressPercent = data.value(QStringLiteral("progress")).toDouble(m_progressPercent);
        m_stopConfirmed = data.value(QStringLiteral("stop_confirmed")).toBool(m_stopConfirmed);
        const bool terminal = m_runtimeState == QStringLiteral("STOPPED")
            || m_runtimeState == QStringLiteral("PAUSED")
            || m_runtimeState == QStringLiteral("COMPLETED")
            || m_runtimeState == QStringLiteral("FAULT");
        if (terminal)
        {
            m_permitRenewTimer.stop();
            if (m_safety)
            {
                m_safety->revokeRealMotionPermit(QStringLiteral("RSI 状态：") + m_runtimeState);
                releaseMotionOwnership(QStringLiteral("RSI 状态：") + m_runtimeState);
            }
        }
        else if (m_runtimeState == QStringLiteral("IDLE")
                 || m_runtimeState == QStringLiteral("LOADED")
                 || m_runtimeState == QStringLiteral("MONITOR")
                 || m_runtimeState == QStringLiteral("DISCONNECTED"))
        {
            // 非运行中间态：若仍持有所有权则释放；不把 PREPARED 视为已停止，避免启动握手竞态。
            m_permitRenewTimer.stop();
            releaseMotionOwnership(QStringLiteral("RSI 状态：") + m_runtimeState);
        }
        if (m_config.profileName.isEmpty())
            m_config.profileName = data.value(QStringLiteral("profile")).toString();

        if (m_machine)
        {
            m_machine->setRsiSessionState(session);
            if (data.contains(QStringLiteral("actual")))
            {
                const QJsonArray actual = data.value(QStringLiteral("actual")).toArray();
                if (actual.size() == kJointCount)
                {
                    JointVector position{};
                    for (int i = 0; i < kJointCount; ++i)
                        position[static_cast<std::size_t>(i)] = actual.at(i).toDouble();
                    const quint64 ipoc = static_cast<quint64>(data.value(QStringLiteral("ipoc")).toDouble());
                    m_machine->updateJointFeedback(
                        position, ipoc,
                        m_simulator ? QStringLiteral("rsi-simulator") : QStringLiteral("rsi"), true);
                }
            }
            if (session == QStringLiteral("FAULT"))
                m_machine->invalidateJointFeedback(QStringLiteral("RSI 会话故障"));
        }
        emit statusChanged();
    }

    void RsiTrajectoryController::notifyControlContextLost(const QString &reason)
    {
        if (m_runtimeState != QStringLiteral("RUNNING")
            && m_runtimeState != QStringLiteral("PENDING_STOP")
            && m_runtimeState != QStringLiteral("PREPARED"))
            return;
        m_permitRenewTimer.stop();
        const QString detail = reason.trimmed().isEmpty() ? QStringLiteral("控制上下文失去")
                                                          : reason.trimmed();
        if (m_safety)
            m_safety->revokeRealMotionPermit(detail);
        if (m_client && m_client->isConnected())
            sendCommand(QStringLiteral("revoke"),
                        QJsonObject{{QStringLiteral("reason"), detail}});
        m_errorMessage = QStringLiteral("离开控制区域或窗口失焦（%1）：已撤销许可并请求停止，"
                                        "等待机器人停止确认").arg(detail);
        emit statusChanged();
    }

    void RsiTrajectoryController::setError(const QString &code, const QString &message)
    {
        m_errorMessage = message.isEmpty() ? code : message;
        emit rsiError(code, m_errorMessage);
        emit statusChanged();
    }

    void RsiTrajectoryController::reject(const QString &code, const QString &message)
    {
        m_errorMessage = message;
        emit commandRejected(code, message);
        emit statusChanged();
    }

} // namespace sanding_ui
