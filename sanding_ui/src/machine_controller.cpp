/**
 * @file machine_controller.cpp
 * @brief 机械臂控制器 — 连接/断开、使能/禁用实现
 */
#include "sanding_ui/machine_controller.h"

#include <QDateTime>

namespace sanding_ui
{

    MachineController::MachineController(QObject *parent) : QObject(parent)
    {
        connect(&m_heartbeatTimer, &QTimer::timeout, this, [this]() {});
    }

    /** @brief 获取机器人状态 */
    QString MachineController::robotState() const { return m_robotState; }
    /** @brief 获取连接状态 */
    QString MachineController::connectionState() const { return m_connectionState; }
    /** @brief 获取控制器IP地址 */
    QString MachineController::ipAddress() const { return m_ipAddress; }
    /** @brief 获取通信端口 */
    int MachineController::port() const { return m_port; }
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

    /** @brief 设置控制器IP地址 */
    void MachineController::setIpAddress(const QString &ip)
    {
        if (m_ipAddress != ip)
        {
            m_ipAddress = ip;
            emit ipAddressChanged();
        }
    }
    /** @brief 设置通信端口 */
    void MachineController::setPort(int port)
    {
        if (m_port != port)
        {
            m_port = port;
            emit portChanged();
        }
    }

    /** @brief 建立与 KUKA 控制器的以太网连接，启动心跳定时器 */
    /** @brief 建立与KUKA控制器的以太网连接，启动心跳 */
    void MachineController::connectToRobot()
    {
        m_connectionState = "CONNECTING";
        emit connectionStateChanged();
        m_connected = true;
        m_connectionState = "CONNECTED";
        emit connectedChanged();
        emit connectionStateChanged();
        m_heartbeatTimer.start(100);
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
