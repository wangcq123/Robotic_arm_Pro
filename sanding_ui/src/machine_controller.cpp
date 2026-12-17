/**
 * @file machine_controller.cpp
 * @brief 机械臂控制器 — 连接/断开、使能/禁用实现
 */
#include "sanding_ui/machine_controller.h"
#include "sanding_ui/safety_controller.h"
#include "sanding_ui/config_loader.h"
#include "sanding_ui/eki_session.h"

#include <QDateTime>
#include <QDebug>
#include <cmath>
#include <QHostAddress>
#include <QSettings>

namespace sanding_ui
{

    MachineController::MachineController(QObject *parent) : QObject(parent)
    {
        m_clock.start();
        connect(&m_heartbeatTimer, &QTimer::timeout, this, [this]() {
            // 真实 EKI/RSI 心跳待通信层接入；此处不伪造在线状态。
            Q_UNUSED(m_connected);
        });
        loadConfiguration();
    }

    MachineController::~MachineController() = default;

    void MachineController::loadConfiguration(const QString &path)
    {
        ConfigDocument document;
        if (path.isEmpty())
        {
            document = ConfigLoader::load(QStringLiteral("device.yaml"), nullptr, &m_configPath);
        }
        else
        {
            m_configPath = path;
            QString error;
            if (!document.loadFile(path, &error))
                qWarning().noquote() << "[config] device.yaml:" << error;
        }

        if (!document.isLoaded())
        {
            qWarning().noquote() << "[config] 未读取 device.yaml 的 robot 段，机器人连接保持未配置";
            emit robotError(QStringLiteral("ROBOT_CONFIG_MISSING"),
                            QStringLiteral("未找到设备配置，机器人地址与端口保持未配置"));
            return;
        }

        const QSettings settings;
        const QString ip = ConfigLoader::resolveString(
            QStringLiteral("SANDING_ROBOT_IP"), settings, QStringLiteral("device/robot/ip"),
            document, QStringLiteral("robot.ip"), QString());
        const int port = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_ROBOT_PORT"), settings, QStringLiteral("device/robot/port"),
            document, QStringLiteral("robot.port"), 0, 1, 65535);
        QString protocol = ConfigLoader::resolveString(
            QStringLiteral("SANDING_ROBOT_PROTOCOL"), settings,
            QStringLiteral("device/robot/protocol"), document, QStringLiteral("robot.protocol"),
            QStringLiteral("eki"));
        protocol = protocol.trimmed().toLower();
        if (protocol != QStringLiteral("eki") && protocol != QStringLiteral("rsi"))
        {
            qWarning().noquote() << "[config] robot.protocol 非 eki/rsi，采用 eki";
            protocol = QStringLiteral("eki");
        }
        const int heartbeat = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_ROBOT_HEARTBEAT_MS"), settings,
            QStringLiteral("device/robot/heartbeat_ms"), document,
            QStringLiteral("robot.heartbeat_ms"), 100, 10, 60000);

        setIpAddress(ip);
        if (port > 0)
            setPort(port);
        if (m_protocol != protocol)
        {
            m_protocol = protocol;
            emit protocolChanged();
        }
        m_heartbeatMs = heartbeat;

        // ── EKI 档案（默认关闭；现场地址/限值只放本地配置）──
        m_ekiConfig.enabled = ConfigLoader::resolveBool(
            QStringLiteral("SANDING_EKI_ENABLED"), settings,
            QStringLiteral("device/robot/eki/enabled"), document,
            QStringLiteral("robot.eki.enabled"), false);
        m_ekiConfig.profileName = ConfigLoader::resolveOptionalString(
            QStringLiteral("SANDING_EKI_PROFILE"), settings,
            QStringLiteral("device/robot/eki/profile"), document,
            QStringLiteral("robot.eki.profile_name"));
        m_ekiConfig.protocolVersion = ConfigLoader::resolveString(
            QStringLiteral("SANDING_EKI_PROTOCOL_VERSION"), settings,
            QStringLiteral("device/robot/eki/protocolVersion"), document,
            QStringLiteral("robot.eki.protocol_version"), QStringLiteral("1"));
        m_ekiConfig.host = ConfigLoader::resolveOptionalString(
            QStringLiteral("SANDING_EKI_HOST"), settings,
            QStringLiteral("device/robot/eki/host"), document,
            QStringLiteral("robot.eki.host"));
        m_ekiConfig.port = static_cast<quint16>(ConfigLoader::resolveInt(
            QStringLiteral("SANDING_EKI_PORT"), settings,
            QStringLiteral("device/robot/eki/port"), document,
            QStringLiteral("robot.eki.port"), 0, 0, 65535));
        m_ekiConfig.connectTimeoutMs = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_EKI_CONNECT_TIMEOUT_MS"), settings,
            QStringLiteral("device/robot/eki/connectTimeoutMs"), document,
            QStringLiteral("robot.eki.connect_timeout_ms"), 3000, 100, 60000);
        m_ekiConfig.feedbackTimeoutMs = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_EKI_FEEDBACK_TIMEOUT_MS"), settings,
            QStringLiteral("device/robot/eki/feedbackTimeoutMs"), document,
            QStringLiteral("robot.eki.feedback_timeout_ms"), 500, 50, 60000);
        m_ekiConfig.commandTimeoutMs = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_EKI_COMMAND_TIMEOUT_MS"), settings,
            QStringLiteral("device/robot/eki/commandTimeoutMs"), document,
            QStringLiteral("robot.eki.command_timeout_ms"), 2000, 50, 60000);
        m_ekiConfig.maxMessageBytes = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_EKI_MAX_MESSAGE_BYTES"), settings,
            QStringLiteral("device/robot/eki/maxMessageBytes"), document,
            QStringLiteral("robot.eki.max_message_bytes"), 65536, 1024, 262144);
        m_ekiConfig.sessionId = static_cast<quint64>(ConfigLoader::resolveInt(
            QStringLiteral("SANDING_EKI_SESSION_ID"), settings,
            QStringLiteral("device/robot/eki/sessionId"), document,
            QStringLiteral("robot.eki.session_id"), 0, 0, 2147483647));
        m_ekiConfig.robotModel = ConfigLoader::resolveOptionalString(
            QStringLiteral("SANDING_EKI_ROBOT_MODEL"), settings,
            QStringLiteral("device/robot/eki/robotModel"), document,
            QStringLiteral("robot.eki.robot_model"));
        m_ekiConfig.profileHash = ConfigLoader::resolveOptionalString(
            QStringLiteral("SANDING_EKI_PROFILE_HASH"), settings,
            QStringLiteral("device/robot/eki/profileHash"), document,
            QStringLiteral("robot.eki.profile_hash"));

        // 手动单轴步进参数（与 RSI 读取同一 robot.manual_control 段）。
        m_manualStepDeg = ConfigLoader::resolveDouble(
            QStringLiteral("SANDING_MANUAL_STEP_DEG"), settings,
            QStringLiteral("device/robot/manualControl/stepDeg"), document,
            QStringLiteral("robot.manual_control.step_deg"), m_manualStepDeg, 0.01, 30.0);
        m_manualStepDurationMs = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_MANUAL_STEP_DURATION_MS"), settings,
            QStringLiteral("device/robot/manualControl/stepDurationMs"), document,
            QStringLiteral("robot.manual_control.step_duration_ms"), m_manualStepDurationMs,
            100, 10000);
        m_manualStepMaxVelocityDegS = ConfigLoader::resolveDouble(
            QStringLiteral("SANDING_MANUAL_STEP_MAX_VELOCITY_DEG_S"), settings,
            QStringLiteral("device/robot/manualControl/maxVelocityDegS"), document,
            QStringLiteral("robot.manual_control.max_velocity_deg_s"),
            m_manualStepMaxVelocityDegS, 0.001, 1000.0);
        m_manualStepMaxAccelerationDegS2 = ConfigLoader::resolveDouble(
            QStringLiteral("SANDING_MANUAL_STEP_MAX_ACCELERATION_DEG_S2"), settings,
            QStringLiteral("device/robot/manualControl/maxAccelerationDegS2"), document,
            QStringLiteral("robot.manual_control.max_acceleration_deg_s2"),
            m_manualStepMaxAccelerationDegS2, 0.001, 5000.0);
    }

    /** @brief 获取机器人状态 */
    QString MachineController::robotState() const { return m_robotState; }
    /** @brief 获取连接状态 */
    QString MachineController::connectionState() const { return m_connectionState; }
    /** @brief 获取控制器IP地址 */
    QString MachineController::ipAddress() const { return m_ipAddress; }
    /** @brief 获取通信端口 */
    int MachineController::port() const { return m_port; }
    /** @brief 获取通信协议 */
    QString MachineController::protocol() const { return m_protocol; }
    /** @brief 查询是否已连接 */
    bool MachineController::isConnected() const { return m_connected; }
    /** @brief 当前法兰位姿 */
    QVariantMap MachineController::flangePose() const
    {
        QVariantMap pose = m_flangePose;
        if (m_flangePose.value(QStringLiteral("valid")).toBool())
        {
            pose.insert(QStringLiteral("source"), m_flangeSource);
            pose.insert(QStringLiteral("sessionId"),
                        QVariant::fromValue<qulonglong>(m_flangeSessionId));
            pose.insert(QStringLiteral("ageMs"), flangeAgeMs());
        }
        return pose;
    }

    qint64 MachineController::flangeAgeMs() const
    {
        if (!m_flangePose.value(QStringLiteral("valid")).toBool() || m_flangeReceivedAtMs < 0)
            return -1;
        return m_clock.elapsed() - m_flangeReceivedAtMs;
    }

    bool MachineController::flangeFresh(qint64 maxAgeMs) const
    {
        if (maxAgeMs < 0) return false;
        const qint64 age = flangeAgeMs();
        return age >= 0 && age <= maxAgeMs;
    }
    /** @brief 已应用的工具坐标系 */
    QVariantMap MachineController::toolFrame() const { return m_toolFrame; }
    /** @brief 已应用的工具负载 */
    QVariantMap MachineController::toolLoad() const { return m_toolLoad; }
    /** @brief 最近一次真实六轴反馈 */
    QVariantMap MachineController::jointFeedback() const { return m_jointFeedback; }
    /** @brief 反馈是否新鲜有效 */
    bool MachineController::feedbackValid() const { return m_feedbackValid; }
    /** @brief 反馈年龄（毫秒） */
    qint64 MachineController::feedbackAgeMs() const
    {
        if (!m_feedbackValid || m_feedbackReceivedAtMs < 0)
            return -1;
        return QDateTime::currentMSecsSinceEpoch() - m_feedbackReceivedAtMs;
    }
    /** @brief 反馈来源标识 */
    QString MachineController::feedbackSource() const { return m_feedbackSource; }

    /** @brief 设置控制器IP地址（校验 IPv4/IPv6，非法值拒绝） */
    void MachineController::setIpAddress(const QString &ip)
    {
        const QString normalized = ip.trimmed();
        if (normalized.isEmpty())
        {
            if (m_ipAddress.isEmpty())
                return;
            m_ipAddress.clear();
            emit ipAddressChanged();
            return;
        }
        QHostAddress address;
        if (!address.setAddress(normalized))
        {
            qWarning().noquote() << "[config] 机器人地址非法，保留原值";
            emit robotError(QStringLiteral("INVALID_ROBOT_IP"),
                            QStringLiteral("机器人地址不是有效的 IPv4/IPv6 地址"));
            return;
        }
        if (m_ipAddress != normalized)
        {
            m_ipAddress = normalized;
            emit ipAddressChanged();
        }
    }
    /** @brief 设置通信端口（1..65535，非法值拒绝） */
    void MachineController::setPort(int port)
    {
        if (port < 1 || port > 65535)
        {
            qWarning().noquote() << "[config] 机器人端口超出范围，保留原值";
            emit robotError(QStringLiteral("INVALID_ROBOT_PORT"),
                            QStringLiteral("机器人端口必须在 1-65535 之间"));
            return;
        }
        if (m_port != port)
        {
            m_port = port;
            emit portChanged();
        }
    }

    /** @brief 建立与 KUKA 控制器的 EKI 连接；连接成功只表示会话同步 */
    void MachineController::connectToRobot()
    {
        if (m_protocol != QStringLiteral("eki"))
        {
            emit robotError(QStringLiteral("ROBOT_PROTOCOL_UNSUPPORTED"),
                            QStringLiteral("当前协议不是 EKI；RSI 通道由 RsiTrajectoryController 管理"));
            return;
        }

        QString error;
        if (!EkiConfig::validate(m_ekiConfig, true, error))
        {
            emit robotError(QStringLiteral("EKI_CONFIG_INVALID"), error);
            return;
        }
        if (!m_eki)
        {
            m_eki = std::make_unique<EkiSession>();
            setupEkiConnections();
        }
        m_eki->configure(m_ekiConfig);
        m_ekiError.clear();
        if (!m_eki->start(error))
        {
            emit robotError(QStringLiteral("EKI_START_FAILED"), error);
            return;
        }
        m_connectionState = QStringLiteral("CONNECTING");
        emit connectionStateChanged();
    }

    /** @brief 断开连接，停止心跳并清除反馈 */
    void MachineController::disconnectRobot()
    {
        m_heartbeatTimer.stop();
        if (m_eki)
            m_eki->stop();
        m_ekiState = QStringLiteral("DISCONNECTED");
        m_ekiPendingOps.clear();
        m_connected = false;
        m_connectionState = QStringLiteral("DISCONNECTED");
        invalidateJointFeedback(QStringLiteral("EKI 连接已断开"));
        emit ekiStateChanged();
        emit connectedChanged();
        emit connectionStateChanged();
    }

    /** @brief 使能机器人驱动（发送 EKI 请求，等待机器人确认） */
    void MachineController::enableRobot()
    {
        if (!ekiSupports(QStringLiteral("enable")))
        {
            emit robotError(QStringLiteral("EKI_CAPABILITY_MISSING"),
                            QStringLiteral("当前 EKI 档案/机器人端未声明使能能力，按钮禁用"));
            return;
        }
        if (!isEkiConnected())
        {
            emit robotError(QStringLiteral("EKI_NOT_CONNECTED"),
                            QStringLiteral("EKI 未同步，禁止使能请求"));
            return;
        }
        if (!m_ekiPendingOps.isEmpty())
        {
            emit robotError(QStringLiteral("EKI_BUSY"), QStringLiteral("已有 EKI 命令等待确认，不排队"));
            return;
        }
        EkiCommand command;
        command.id = nextEkiOperationId();
        command.op = QStringLiteral("ENABLE");
        command.deadlineMs = m_ekiConfig.commandTimeoutMs;
        QString error;
        if (!m_eki->sendCommand(command, error))
        {
            emit robotError(QStringLiteral("EKI_SEND_FAILED"), error);
            return;
        }
        m_ekiPendingOps.insert(command.id, QStringLiteral("ENABLE"));
        emit ekiOperationChanged();
    }
    /** @brief 禁用机器人驱动（发送 EKI 请求，等待机器人确认） */
    void MachineController::disableRobot()
    {
        if (!ekiSupports(QStringLiteral("disable")))
        {
            emit robotError(QStringLiteral("EKI_CAPABILITY_MISSING"),
                            QStringLiteral("当前 EKI 档案/机器人端未声明禁用能力，按钮禁用"));
            return;
        }
        if (!isEkiConnected())
        {
            emit robotError(QStringLiteral("EKI_NOT_CONNECTED"),
                            QStringLiteral("EKI 未同步，禁止禁用请求"));
            return;
        }
        if (!m_ekiPendingOps.isEmpty())
        {
            emit robotError(QStringLiteral("EKI_BUSY"), QStringLiteral("已有 EKI 命令等待确认，不排队"));
            return;
        }
        EkiCommand command;
        command.id = nextEkiOperationId();
        command.op = QStringLiteral("DISABLE");
        command.deadlineMs = m_ekiConfig.commandTimeoutMs;
        QString error;
        if (!m_eki->sendCommand(command, error))
        {
            emit robotError(QStringLiteral("EKI_SEND_FAILED"), error);
            return;
        }
        m_ekiPendingOps.insert(command.id, QStringLiteral("DISABLE"));
        emit ekiOperationChanged();
    }
    /** @brief 复位机器人报警（发送 EKI 请求） */
    void MachineController::resetAlarm()
    {
        if (!ekiSupports(QStringLiteral("reset")))
        {
            emit robotError(QStringLiteral("EKI_CAPABILITY_MISSING"),
                            QStringLiteral("当前 EKI 档案/机器人端未声明复位能力，按钮禁用"));
            return;
        }
        if (!isEkiConnected())
        {
            emit robotError(QStringLiteral("EKI_NOT_CONNECTED"),
                            QStringLiteral("EKI 未同步，禁止复位请求"));
            return;
        }
        if (!m_ekiPendingOps.isEmpty())
        {
            emit robotError(QStringLiteral("EKI_BUSY"), QStringLiteral("已有 EKI 命令等待确认，不排队"));
            return;
        }
        EkiCommand command;
        command.id = nextEkiOperationId();
        command.op = QStringLiteral("RESET");
        command.deadlineMs = m_ekiConfig.commandTimeoutMs;
        QString error;
        if (!m_eki->sendCommand(command, error))
        {
            emit robotError(QStringLiteral("EKI_SEND_FAILED"), error);
            return;
        }
        m_ekiPendingOps.insert(command.id, QStringLiteral("RESET"));
        emit ekiOperationChanged();
    }

    bool MachineController::ekiSupports(const QString &capability) const
    {
        return m_ekiCapabilities.value(capability.trimmed()).toBool();
    }

    bool MachineController::ekiMotionBusy() const
    {
        for (auto it = m_ekiPendingOps.constBegin(); it != m_ekiPendingOps.constEnd(); ++it)
        {
            const QString &op = it.value();
            if (op == QStringLiteral("STEP") || op == QStringLiteral("SET_TOOL")
                || op == QStringLiteral("SAFETY_STOP"))
                return true;
        }
        return false;
    }

    bool MachineController::requestEkiStop()
    {
        if (!isEkiConnected())
        {
            emit robotError(QStringLiteral("EKI_NOT_CONNECTED"),
                            QStringLiteral("EKI 未同步，无法请求停止"));
            return false;
        }
        if (m_ekiSafetyStopPending)
        {
            // 停止请求幂等：仍在等待机器人确认时只说明状态，不重复下发。
            emit ekiStateChanged();
            return true;
        }
        EkiCommand stop;
        stop.id = nextEkiOperationId();
        stop.op = QStringLiteral("STOP");
        stop.deadlineMs = m_ekiConfig.commandTimeoutMs;
        QString error;
        m_ekiSafetyStopPending = true;
        m_ekiPendingOps.insert(stop.id, QStringLiteral("SAFETY_STOP"));
        if (!m_eki->sendCommand(stop, error))
        {
            m_ekiSafetyStopPending = false;
            m_ekiPendingOps.remove(stop.id);
            m_ekiError = QStringLiteral("EKI 停止请求发送失败：") + error;
            emit ekiStateChanged();
            emit robotError(QStringLiteral("EKI_STOP_SEND"), m_ekiError);
            if (m_safety && m_safety->motionOwnershipHeldBy(QStringLiteral("eki")))
                m_safety->releaseMotionOwnership(QStringLiteral("eki"), QStringLiteral("EKI 停止发送失败"));
            emit ekiOperationChanged();
            return false;
        }
        if (m_safety && m_safety->motionOwnershipHeldBy(QStringLiteral("eki")))
            m_safety->revokeRealMotionPermit(QStringLiteral("EKI 手动停止"));
        m_ekiError = QStringLiteral("已发送 EKI 停止请求，等待机器人确认");
        emit ekiStateChanged();
        emit ekiOperationChanged();
        return true;
    }

    bool MachineController::requestEkiStep(int axisIndex, int direction)
    {
        if (axisIndex < 0 || axisIndex >= kJointCount)
        {
            emit robotError(QStringLiteral("EKI_STEP_INVALID"),
                            QStringLiteral("步进关节序号必须在 A1–A6"));
            return false;
        }
        if (direction != 1 && direction != -1)
        {
            emit robotError(QStringLiteral("EKI_STEP_INVALID"),
                            QStringLiteral("步进方向必须为正或负"));
            return false;
        }
        if (!ekiSupports(QStringLiteral("step")))
        {
            emit robotError(QStringLiteral("EKI_CAPABILITY_MISSING"),
                            QStringLiteral("当前 EKI 档案/机器人端未声明步进能力，按钮禁用"));
            return false;
        }
        if (toolStateUnknown())
        {
            emit robotError(QStringLiteral("EKI_TOOL_UNKNOWN"),
                            QStringLiteral("工具状态未知，禁止运动准备；请先恢复有效工具读回"));
            return false;
        }
        if (!m_ekiPendingOps.isEmpty())
        {
            emit robotError(QStringLiteral("EKI_BUSY"),
                            QStringLiteral("已有运动/状态请求等待确认，单次只接受一个操作，不排队"));
            return false;
        }
        EkiCommand command;
        command.id = nextEkiOperationId();
        command.op = QStringLiteral("STEP");
        command.deadlineMs = m_ekiConfig.commandTimeoutMs;
        command.params.insert(QStringLiteral("joint"), QStringLiteral("A%1").arg(axisIndex + 1));
        command.params.insert(QStringLiteral("delta_deg"),
                              QString::number(double(direction) * m_manualStepDeg, 'f', 3));
        command.params.insert(QStringLiteral("max_velocity_deg_s"),
                              QString::number(m_manualStepMaxVelocityDegS, 'f', 3));
        command.params.insert(QStringLiteral("max_acceleration_deg_s2"),
                              QString::number(m_manualStepMaxAccelerationDegS2, 'f', 3));
        QString error;
        if (!sendEkiCommand(command, error))
        {
            emit robotError(QStringLiteral("EKI_STEP_REJECTED"), error);
            return false;
        }
        emit ekiOperationChanged();
        return true;
    }

    bool MachineController::requestToolTransaction(double x, double y, double z, double a,
                                                   double b, double c, double massKg,
                                                   double cogX, double cogY, double cogZ)
    {
        const auto finiteRange = [](double value, double limit) {
            return std::isfinite(value) && std::abs(value) <= limit;
        };
        if (!finiteRange(x, 100000.0) || !finiteRange(y, 100000.0) || !finiteRange(z, 100000.0)
            || !finiteRange(a, 100000.0) || !finiteRange(b, 100000.0) || !finiteRange(c, 100000.0)
            || !std::isfinite(massKg) || massKg < 0.0 || massKg > 1000.0
            || !finiteRange(cogX, 10000.0) || !finiteRange(cogY, 10000.0)
            || !finiteRange(cogZ, 10000.0))
        {
            emit robotError(QStringLiteral("EKI_TOOL_INVALID"),
                            QStringLiteral("工具/负载数值非法或超出允许范围"));
            return false;
        }
        if (!isEkiConnected())
        {
            emit robotError(QStringLiteral("EKI_NOT_CONNECTED"),
                            QStringLiteral("EKI 未同步，禁止工具/负载写入"));
            return false;
        }
        if (!ekiSupports(QStringLiteral("tool")))
        {
            emit robotError(QStringLiteral("EKI_CAPABILITY_MISSING"),
                            QStringLiteral("当前 EKI 档案/机器人端未声明工具写入能力，按钮禁用"));
            return false;
        }
        if (toolStateUnknown())
        {
            emit robotError(QStringLiteral("EKI_TOOL_UNKNOWN"),
                            QStringLiteral("工具状态未知，禁止新写入；请先查询/恢复读回"));
            return false;
        }
        if (!m_ekiPendingOps.isEmpty())
        {
            emit robotError(QStringLiteral("EKI_BUSY"),
                            QStringLiteral("已有运动/状态请求等待确认，工具写入不排队"));
            return false;
        }
        EkiCommand command;
        command.id = nextEkiOperationId();
        command.op = QStringLiteral("SET_TOOL");
        command.deadlineMs = m_ekiConfig.commandTimeoutMs;
        command.params = {
            {QStringLiteral("x"), QString::number(x, 'f', 4)},
            {QStringLiteral("y"), QString::number(y, 'f', 4)},
            {QStringLiteral("z"), QString::number(z, 'f', 4)},
            {QStringLiteral("a"), QString::number(a, 'f', 4)},
            {QStringLiteral("b"), QString::number(b, 'f', 4)},
            {QStringLiteral("c"), QString::number(c, 'f', 4)},
            {QStringLiteral("mass"), QString::number(massKg, 'f', 4)},
            {QStringLiteral("cog_x"), QString::number(cogX, 'f', 4)},
            {QStringLiteral("cog_y"), QString::number(cogY, 'f', 4)},
            {QStringLiteral("cog_z"), QString::number(cogZ, 'f', 4)}};
        QString error;
        if (!sendEkiCommand(command, error))
        {
            emit robotError(QStringLiteral("EKI_TOOL_REJECTED"), error);
            return false;
        }
        m_toolTxRequest.valid = true;
        m_toolTxRequest.x = x;
        m_toolTxRequest.y = y;
        m_toolTxRequest.z = z;
        m_toolTxRequest.a = a;
        m_toolTxRequest.b = b;
        m_toolTxRequest.c = c;
        m_toolTxRequest.mass = massKg;
        m_toolTxRequest.cogX = cogX;
        m_toolTxRequest.cogY = cogY;
        m_toolTxRequest.cogZ = cogZ;
        m_toolTxId = command.id;
        m_toolTxState = QStringLiteral("WAIT_CONFIRM");
        m_ekiError = QStringLiteral("EKI 工具/负载写入已发送，等待机器人确认与读回一致");
        emit toolTransactionChanged();
        emit ekiStateChanged();
        return true;
    }

    bool MachineController::readbackMatchesTransaction() const
    {
        if (!m_ekiToolReadback.valid || !m_toolTxRequest.valid) return false;
        const auto close = [](double a, double b) { return std::abs(a - b) <= 1e-3; };
        return close(m_ekiToolReadback.x, m_toolTxRequest.x)
            && close(m_ekiToolReadback.y, m_toolTxRequest.y)
            && close(m_ekiToolReadback.z, m_toolTxRequest.z)
            && close(m_ekiToolReadback.a, m_toolTxRequest.a)
            && close(m_ekiToolReadback.b, m_toolTxRequest.b)
            && close(m_ekiToolReadback.c, m_toolTxRequest.c)
            && close(m_ekiToolReadback.mass, m_toolTxRequest.mass)
            && close(m_ekiToolReadback.cogX, m_toolTxRequest.cogX)
            && close(m_ekiToolReadback.cogY, m_toolTxRequest.cogY)
            && close(m_ekiToolReadback.cogZ, m_toolTxRequest.cogZ);
    }

    void MachineController::markToolUnknown(const QString &reason)
    {
        m_toolTxState = QStringLiteral("UNKNOWN");
        m_toolTxId.clear();
        m_toolTxRequest = EkiToolState{};
        m_ekiError = reason;
        emit toolTransactionChanged();
        emit ekiStateChanged();
    }

    void MachineController::finishToolTransaction(const QString &state)
    {
        if (state != QStringLiteral("COMPLETED"))
        {
            markToolUnknown(QStringLiteral("EKI 工具写入未确认（%1），工具状态未知；需查询/恢复")
                                .arg(state));
            return;
        }
        if (!readbackMatchesTransaction())
        {
            markToolUnknown(QStringLiteral("EKI 工具写入已确认但读回不一致或缺失，工具状态未知；"
                                           "需查询/恢复"));
            return;
        }
        m_toolFrame = QVariantMap{{QStringLiteral("x"), m_ekiToolReadback.x},
                                  {QStringLiteral("y"), m_ekiToolReadback.y},
                                  {QStringLiteral("z"), m_ekiToolReadback.z},
                                  {QStringLiteral("a"), m_ekiToolReadback.a},
                                  {QStringLiteral("b"), m_ekiToolReadback.b},
                                  {QStringLiteral("c"), m_ekiToolReadback.c}};
        m_toolLoad = QVariantMap{{QStringLiteral("massKg"), m_ekiToolReadback.mass},
                                 {QStringLiteral("cogX"), m_ekiToolReadback.cogX},
                                 {QStringLiteral("cogY"), m_ekiToolReadback.cogY},
                                 {QStringLiteral("cogZ"), m_ekiToolReadback.cogZ}};
        m_toolVersion = m_ekiToolReadback.version;
        m_toolTxState = QStringLiteral("VERIFIED");
        m_toolTxId.clear();
        m_toolTxRequest = EkiToolState{};
        m_ekiError.clear();
        emit toolFrameChanged();
        emit toolFrameApplied();
        emit toolLoadChanged();
        emit toolLoadApplied();
        emit toolTransactionChanged();
        emit ekiStateChanged();
    }

    bool MachineController::acknowledgeToolReadback()
    {
        if (!isEkiConnected())
        {
            emit robotError(QStringLiteral("EKI_NOT_CONNECTED"),
                            QStringLiteral("EKI 未同步，无法确认工具读回"));
            return false;
        }
        if (!m_ekiToolReadback.valid)
        {
            emit robotError(QStringLiteral("EKI_TOOL_READBACK_MISSING"),
                            QStringLiteral("尚无有效工具读回，无法恢复工具状态"));
            return false;
        }
        m_toolFrame = QVariantMap{{QStringLiteral("x"), m_ekiToolReadback.x},
                                  {QStringLiteral("y"), m_ekiToolReadback.y},
                                  {QStringLiteral("z"), m_ekiToolReadback.z},
                                  {QStringLiteral("a"), m_ekiToolReadback.a},
                                  {QStringLiteral("b"), m_ekiToolReadback.b},
                                  {QStringLiteral("c"), m_ekiToolReadback.c}};
        m_toolLoad = QVariantMap{{QStringLiteral("massKg"), m_ekiToolReadback.mass},
                                 {QStringLiteral("cogX"), m_ekiToolReadback.cogX},
                                 {QStringLiteral("cogY"), m_ekiToolReadback.cogY},
                                 {QStringLiteral("cogZ"), m_ekiToolReadback.cogZ}};
        m_toolVersion = m_ekiToolReadback.version;
        m_toolTxState = QStringLiteral("VERIFIED");
        m_toolTxId.clear();
        m_toolTxRequest = EkiToolState{};
        m_ekiError.clear();
        emit toolFrameChanged();
        emit toolFrameApplied();
        emit toolLoadChanged();
        emit toolLoadApplied();
        emit toolTransactionChanged();
        emit ekiStateChanged();
        return true;
    }

    void MachineController::setSafetyController(SafetyController *safety)
    {
        if (m_safety)
            QObject::disconnect(m_safety, nullptr, this, nullptr);
        m_safety = safety;
        if (!m_safety)
            return;
        // 许可撤销/真实输入失效传播到 EKI：运行中的运动/工具操作请求停止，不自动续跑。
        connect(m_safety, &SafetyController::realPermitChanged,
                this, [this] { requestEkiSafetyStop(QStringLiteral("真实运动许可变化")); });
        connect(m_safety, &SafetyController::realInputsChanged,
                this, [this] { requestEkiSafetyStop(QStringLiteral("真实安全输入变化")); });
    }

    void MachineController::requestEkiSafetyStop(const QString &reason)
    {
        if (!m_safety || !m_eki || !isEkiConnected())
            return;
        if (!m_safety->motionOwnershipHeldBy(QStringLiteral("eki")))
            return;
        if (m_safety->realMotionAllowed())
            return;
        if (m_ekiSafetyStopPending)
            return;
        EkiCommand stop;
        stop.version = m_ekiConfig.protocolVersion;
        stop.sessionId = m_ekiConfig.sessionId;
        stop.id = nextEkiOperationId();
        stop.op = QStringLiteral("STOP");
        stop.deadlineMs = m_ekiConfig.commandTimeoutMs;
        QString error;
        m_ekiSafetyStopPending = true;
        m_ekiPendingOps.insert(stop.id, QStringLiteral("SAFETY_STOP"));
        if (!m_eki->sendCommand(stop, error))
        {
            m_ekiSafetyStopPending = false;
            m_ekiPendingOps.remove(stop.id);
            m_ekiError = QStringLiteral("许可撤销后 EKI 停止发送失败：") + error;
            emit ekiStateChanged();
            emit robotError(QStringLiteral("EKI_STOP_SEND"), m_ekiError);
            m_safety->releaseMotionOwnership(QStringLiteral("eki"), QStringLiteral("EKI 停止发送失败"));
            return;
        }
        m_ekiError = QStringLiteral("真实运动许可已撤销（%1），已请求 EKI 停止，等待机器人确认").arg(reason);
        emit ekiStateChanged();
    }

    bool MachineController::sendEkiCommand(const EkiCommand &command, QString &error)
    {
        if (!m_eki || !isEkiConnected())
        {
            error = QStringLiteral("EKI 未同步，禁止发送命令");
            return false;
        }
        const bool motionOp = command.op == QStringLiteral("STEP");
        const bool toolOp = command.op == QStringLiteral("SET_TOOL");
        if (motionOp && toolStateUnknown())
        {
            error = QStringLiteral("工具状态未知，禁止运动准备；请先恢复有效工具读回");
            return false;
        }
        if (toolOp && toolStateUnknown())
        {
            error = QStringLiteral("工具状态未知，禁止新写入；请先恢复有效工具读回");
            return false;
        }
        if ((motionOp || toolOp) && m_safety)
        {
            // 双协议/任务/工具写入唯一所有权：冲突直接拒绝且不排队；STOP 不经过此路径。
            if (!m_safety->realMotionAllowed())
            {
                QString reason;
                m_safety->realInputsUnsafe(reason);
                error = QStringLiteral("真实运动许可未通过：")
                    + (reason.isEmpty() ? QStringLiteral("缺少新鲜真实输入或许可") : reason);
                return false;
            }
            if (!m_safety->motionOwnershipHeldBy(QStringLiteral("eki")))
            {
                if (!m_safety->acquireMotionOwnership(QStringLiteral("eki"), command.op))
                {
                    error = QStringLiteral("运动操作所有权由 %1（%2）持有；冲突请求不排队")
                                .arg(m_safety->motionOwner(), m_safety->motionOperation());
                    return false;
                }
            }
        }
        if (!m_eki->sendCommand(command, error))
        {
            if ((motionOp || toolOp) && m_safety
                && m_safety->motionOwnershipHeldBy(QStringLiteral("eki")))
                m_safety->releaseMotionOwnership(QStringLiteral("eki"),
                                                 QStringLiteral("EKI 命令发送失败"));
            return false;
        }
        if ((motionOp || toolOp) && m_safety)
        {
            m_ekiSafetyStopPending = false;
            m_ekiPendingOps.insert(command.id, command.op);
            emit ekiOperationChanged();
        }
        return true;
    }

    void MachineController::setupEkiConnections()
    {
        if (!m_eki)
            return;
        connect(m_eki.get(), &EkiSession::stateChanged, this,
                [this](const QString &state) { updateEkiState(state); });
        connect(m_eki.get(), &EkiSession::feedbackReceived, this,
                [this](const sanding_ui::EkiFeedback &feedback) {
            if (feedback.hasJoints)
                updateJointFeedback(feedback.joints, feedback.seq,
                                    QStringLiteral("eki"), true);
            if (feedback.flange.valid)
                updateFlangePose(feedback.flange.x, feedback.flange.y, feedback.flange.z,
                                 feedback.flange.a, feedback.flange.b, feedback.flange.c,
                                 QStringLiteral("eki"), feedback.sessionId);
            m_ekiToolReadback = feedback.tool;
            if (!feedback.capabilities.isEmpty())
            {
                QVariantMap capabilities;
                for (auto it = feedback.capabilities.constBegin();
                     it != feedback.capabilities.constEnd(); ++it)
                    capabilities.insert(it.key(), it.value());
                if (capabilities != m_ekiCapabilities)
                {
                    m_ekiCapabilities = capabilities;
                    emit ekiCapabilitiesChanged();
                }
            }
        });
        connect(m_eki.get(), &EkiSession::operationUpdated, this,
                [this](const QString &id, const QString &state,
                       const QString &code, const QString &message) {
            m_ekiOperationState = state;
            emit ekiOperationChanged();
            const QString op = m_ekiPendingOps.value(id);
            if (op.isEmpty())
                return;
            const bool terminal = state == QStringLiteral("COMPLETED")
                || state == QStringLiteral("STOPPED")
                || state == QStringLiteral("REJECTED")
                || state == QStringLiteral("FAULT")
                || state == QStringLiteral("UNKNOWN");
            if (!terminal)
                return;
            m_ekiPendingOps.remove(id);
            if (op == QStringLiteral("SET_TOOL") && id == m_toolTxId)
                finishToolTransaction(state);
            if (op == QStringLiteral("SAFETY_STOP"))
            {
                m_ekiSafetyStopPending = false;
                if (m_safety)
                    m_safety->releaseMotionOwnership(QStringLiteral("eki"),
                                                     QStringLiteral("EKI 停止确认：") + state);
                if (m_safety && state == QStringLiteral("STOPPED"))
                    m_safety->revokeRealMotionPermit(QStringLiteral("EKI 停止已确认"));
                m_ekiError = state == QStringLiteral("STOPPED")
                    ? QStringLiteral("EKI 已按停止请求停止")
                    : QStringLiteral("EKI 停止未被确认（%1），状态未知").arg(state);
                emit ekiStateChanged();
                if (state != QStringLiteral("STOPPED"))
                    emit robotError(QStringLiteral("EKI_STOP_UNCONFIRMED"), m_ekiError);
                return;
            }
            if (op == QStringLiteral("STEP") || op == QStringLiteral("SET_TOOL"))
            {
                if (m_safety)
                {
                    m_safety->releaseMotionOwnership(
                        QStringLiteral("eki"),
                        QStringLiteral("EKI %1 %2").arg(op, state));
                    if (state != QStringLiteral("COMPLETED"))
                        m_safety->revokeRealMotionPermit(
                            QStringLiteral("EKI %1 %2").arg(op, state));
                }
            }
            if (state == QStringLiteral("COMPLETED"))
            {
                if (op == QStringLiteral("ENABLE"))
                    m_robotState = QStringLiteral("ENABLED");
                else if (op == QStringLiteral("DISABLE"))
                    m_robotState = QStringLiteral("DISABLED");
                else
                    return;
                emit robotStateChanged();
            }
            else
            {
                m_ekiError = code.isEmpty()
                    ? QStringLiteral("%1 未完成：%2").arg(op, state)
                    : QStringLiteral("%1：%2").arg(code, message);
                emit ekiStateChanged();
                emit robotError(code.isEmpty() ? QStringLiteral("EKI_OPERATION_FAILED") : code,
                                m_ekiError);
            }
        });
        connect(m_eki.get(), &EkiSession::errorRaised, this,
                [this](const QString &code, const QString &message) {
            m_ekiError = QStringLiteral("%1：%2").arg(code, message);
            emit ekiStateChanged();
        });
        connect(m_eki.get(), &EkiSession::commandRejected, this,
                [this](const QString &id, const QString &code, const QString &message) {
            const QString rejectedOp = m_ekiPendingOps.take(id);
            if (rejectedOp == QStringLiteral("SAFETY_STOP"))
            {
                m_ekiSafetyStopPending = false;
                if (m_safety)
                    m_safety->releaseMotionOwnership(QStringLiteral("eki"),
                                                     QStringLiteral("EKI 安全停止被拒绝"));
            }
            if (rejectedOp == QStringLiteral("SET_TOOL") && id == m_toolTxId)
                finishToolTransaction(QStringLiteral("REJECTED"));
            if ((rejectedOp == QStringLiteral("STEP") || rejectedOp == QStringLiteral("SET_TOOL"))
                && m_safety)
            {
                m_safety->releaseMotionOwnership(QStringLiteral("eki"),
                                                 QStringLiteral("EKI 命令被拒绝"));
                m_safety->revokeRealMotionPermit(QStringLiteral("EKI 命令被拒绝"));
            }
            m_ekiError = QStringLiteral("%1：%2").arg(code, message);
            emit ekiStateChanged();
            emit robotError(code, message);
        });
    }

    void MachineController::updateEkiState(const QString &state)
    {
        if (m_ekiState == state)
            return;
        m_ekiState = state;

        if (state == QStringLiteral("SYNCHRONIZED"))
        {
            m_connected = true;
            m_connectionState = QStringLiteral("CONNECTED");
            m_ekiError.clear();
        }
        else if (state == QStringLiteral("CONNECTING")
                 || state == QStringLiteral("WAITING_PEER"))
        {
            m_connected = false;
            m_connectionState = QStringLiteral("CONNECTING");
        }
        else if (state == QStringLiteral("STALE"))
        {
            m_connected = false;
            m_connectionState = QStringLiteral("STALE");
            invalidateJointFeedback(QStringLiteral("EKI 反馈过期"));
        }
        else if (state == QStringLiteral("FAULT"))
        {
            m_connected = false;
            m_connectionState = QStringLiteral("FAULT");
            m_ekiPendingOps.clear();
            invalidateJointFeedback(QStringLiteral("EKI 会话故障"));
        }
        else
        {
            m_connected = false;
            m_connectionState = QStringLiteral("DISCONNECTED");
            invalidateJointFeedback(QStringLiteral("EKI 会话已断开"));
        }

        if (!m_connected)
        {
            m_ekiSafetyStopPending = false;
            if (m_toolTxState != QStringLiteral("IDLE"))
                markToolUnknown(QStringLiteral("EKI 会话断开或故障，工具状态未知；需重连后确认读回"));
            if (m_safety && m_safety->motionOwnershipHeldBy(QStringLiteral("eki")))
            {
                m_safety->revokeRealMotionPermit(QStringLiteral("EKI 会话断开或故障"));
                m_safety->releaseMotionOwnership(QStringLiteral("eki"),
                                                 QStringLiteral("EKI 会话断开或故障"));
            }
        }
        if (!m_connected && m_robotState != QStringLiteral("UNKNOWN"))
        {
            m_robotState = QStringLiteral("UNKNOWN");
            emit robotStateChanged();
        }
        emit ekiStateChanged();
        emit connectedChanged();
        emit connectionStateChanged();
    }

    QString MachineController::nextEkiOperationId()
    {
        return QStringLiteral("hmi-%1").arg(++m_ekiOperationSeq);
    }

    /** @brief 更新当前法兰位姿（供 EKI/RSI 反馈线程或标定样本采集调用） */
    void MachineController::updateFlangePose(double x, double y, double z, double a, double b,
                                             double c, const QString &source, quint64 sessionId)
    {
        m_flangePose = QVariantMap{{"x", x}, {"y", y}, {"z", z},
                                   {"a", a}, {"b", b}, {"c", c}, {"valid", true}};
        m_flangeSource = source.trimmed().isEmpty() ? QStringLiteral("external") : source.trimmed();
        m_flangeSessionId = sessionId;
        m_flangeReceivedAtMs = m_clock.elapsed();
        emit flangePoseChanged();
    }

    /** @brief 清除法兰位姿反馈 */
    void MachineController::clearFlangePose()
    {
        m_flangeSource.clear();
        m_flangeSessionId = 0;
        m_flangeReceivedAtMs = -1;
        if (!m_flangePose.value("valid").toBool())
            return;
        m_flangePose = QVariantMap{{"valid", false}};
        emit flangePoseChanged();
    }

    /** @brief 应用工具坐标系 $TOOL（骨架：真实系统应经 EKI 下发到控制器） */
    void MachineController::applyToolFrame(double x, double y, double z, double a, double b, double c)
    {
        m_toolFrame = QVariantMap{{"x", x}, {"y", y}, {"z", z},
                                  {"a", a}, {"b", b}, {"c", c}};
        emit toolFrameChanged();
        emit toolFrameApplied();
    }

    /** @brief 应用工具负载 $LOAD（骨架：真实系统应经 EKI 下发到控制器） */
    void MachineController::applyToolLoad(double massKg, double cogX, double cogY, double cogZ)
    {
        m_toolLoad = QVariantMap{{"massKg", massKg}, {"cogX", cogX}, {"cogY", cogY}, {"cogZ", cogZ}};
        emit toolLoadChanged();
        emit toolLoadApplied();
    }

    /** @brief 更新真实六轴关节反馈 */
    void MachineController::updateJointFeedback(const JointVector &position, quint64 ipoc,
                                                const QString &source, bool valid)
    {
        m_feedbackValid = valid;
        m_feedbackSource = valid ? source : QString();
        m_feedbackReceivedAtMs = valid ? QDateTime::currentMSecsSinceEpoch() : -1;
        QVariantMap feedback{{"valid", valid}, {"ipoc", QVariant::fromValue<qulonglong>(ipoc)},
                             {"source", source}};
        for (int i = 0; i < kJointCount; ++i)
            feedback.insert(QStringLiteral("a%1").arg(i + 1), position[static_cast<std::size_t>(i)]);
        m_jointFeedback = feedback;
        if (valid && source.startsWith(QStringLiteral("rsi")))
            setRsiSessionState(QStringLiteral("SYNCHRONIZED"));
        emit jointFeedbackChanged();
    }

    /** @brief 使旧反馈失效（断开/超时/配置或工具变化） */
    void MachineController::invalidateJointFeedback(const QString &reason)
    {
        if (!m_feedbackValid && m_jointFeedback.value("valid").toBool() == false)
        {
            clearFlangePose();
            return;
        }
        m_feedbackValid = false;
        m_feedbackSource.clear();
        m_feedbackReceivedAtMs = -1;
        m_jointFeedback = QVariantMap{{"valid", false}, {"reason", reason}};
        clearFlangePose();
        emit jointFeedbackChanged();
    }

    /** @brief 更新 RSI 会话连接状态；仅成功绑定不代表机器人已连接 */
    void MachineController::setRsiSessionState(const QString &state)
    {
        QString mapped = state;
        bool connected = m_connected;
        if (state == QStringLiteral("LISTENING") || state == QStringLiteral("WAITING_ROBOT"))
        {
            mapped = QStringLiteral("WAITING_ROBOT");
            connected = false;
        }
        else if (state == QStringLiteral("SYNCHRONIZED"))
        {
            mapped = QStringLiteral("CONNECTED");
            connected = true;
        }
        else if (state == QStringLiteral("FAULT"))
        {
            mapped = QStringLiteral("FAULT");
            connected = false;
        }
        else if (state == QStringLiteral("DISCONNECTED") || state == QStringLiteral("IDLE"))
        {
            mapped = QStringLiteral("DISCONNECTED");
            connected = false;
        }
        if (m_connectionState != mapped)
        {
            m_connectionState = mapped;
            emit connectionStateChanged();
        }
        if (m_connected != connected)
        {
            m_connected = connected;
            emit connectedChanged();
        }
    }

} // namespace sanding_ui
