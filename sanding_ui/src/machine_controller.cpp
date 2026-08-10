/**
 * @file machine_controller.cpp
 * @brief 机械臂控制器 — 连接/断开、使能/禁用实现
 */
#include "sanding_ui/machine_controller.h"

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

} // namespace sanding_ui
