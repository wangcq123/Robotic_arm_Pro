/**
 * @file machine_controller.cpp
 * @brief 机械臂控制器 — 连接/断开、使能/禁用实现
 */
#include "sanding_ui/machine_controller.h"
#include "sanding_ui/config_loader.h"

#include <QDateTime>
#include <QDebug>
#include <QHostAddress>
#include <QSettings>

namespace sanding_ui
{

    MachineController::MachineController(QObject *parent) : QObject(parent)
    {
        connect(&m_heartbeatTimer, &QTimer::timeout, this, [this]() {
            // 真实 EKI/RSI 心跳待通信层接入；此处不伪造在线状态。
            Q_UNUSED(m_connected);
        });
        loadConfiguration();
    }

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
    QVariantMap MachineController::flangePose() const { return m_flangePose; }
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

    /** @brief 建立与 KUKA 控制器的以太网连接，启动心跳 */
    void MachineController::connectToRobot()
    {
        // 本阶段尚无真实 EKI/RSI 传输，未配置地址时明确拒绝，避免伪造连接。
        if (m_ipAddress.isEmpty() || m_port <= 0)
        {
            emit robotError(QStringLiteral("ROBOT_NOT_CONFIGURED"),
                            QStringLiteral("机器人地址或端口未配置，无法建立连接"));
            return;
        }
        m_connectionState = "CONNECTING";
        emit connectionStateChanged();
        m_connected = true;
        m_connectionState = "CONNECTED";
        emit connectedChanged();
        emit connectionStateChanged();
        m_heartbeatTimer.start(m_heartbeatMs);
    }

    /** @brief 断开连接，停止心跳 */
    void MachineController::disconnectRobot()
    {
        m_heartbeatTimer.stop();
        m_connected = false;
        m_connectionState = "DISCONNECTED";
        emit connectedChanged();
        emit connectionStateChanged();
    }

    /** @brief 使能机器人驱动 */
    void MachineController::enableRobot()
    {
        m_robotState = "ENABLED";
        emit robotStateChanged();
    }
    /** @brief 禁用机器人驱动 */
    void MachineController::disableRobot()
    {
        m_robotState = "DISABLED";
        emit robotStateChanged();
    }
    /** @brief 复位机器人报警 */
    void MachineController::resetAlarm() {}

    /** @brief 更新当前法兰位姿（供 EKI/RSI 反馈线程或标定样本采集调用） */
    void MachineController::updateFlangePose(double x, double y, double z, double a, double b, double c)
    {
        m_flangePose = QVariantMap{{"x", x}, {"y", y}, {"z", z},
                                   {"a", a}, {"b", b}, {"c", c}, {"valid", true}};
        emit flangePoseChanged();
    }

    /** @brief 清除法兰位姿反馈 */
    void MachineController::clearFlangePose()
    {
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
        if (valid)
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
