#ifndef MACHINE_CONTROLLER_H
#define MACHINE_CONTROLLER_H

/**
 * @file machine_controller.h
 * @brief 机械臂控制器 — KUKA通信、状态管理、使能控制
 */
#include <QObject>
#include <QString>
#include <QTimer>

namespace sanding_ui {

/**
 * @brief 机械臂控制器类
 *
 * 管理与 KUKA KR210-R2700-2 + KR C5 的通信和状态监控，包括：
 * - EKI/RSI 以太网通信连接的建立与断开
 * - 机器人使能/禁用控制
 * - UDP 心跳包维护
 * - 报警复位
 */
class MachineController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString robotState     READ robotState    NOTIFY robotStateChanged)
    Q_PROPERTY(QString connectionState READ connectionState NOTIFY connectionStateChanged)
    Q_PROPERTY(QString ipAddress      READ ipAddress     WRITE setIpAddress NOTIFY ipAddressChanged)
    Q_PROPERTY(int     port           READ port          WRITE setPort      NOTIFY portChanged)
    Q_PROPERTY(bool    connected      READ isConnected   NOTIFY connectedChanged)

public:
    explicit MachineController(QObject *parent = nullptr);

/** @brief 获取机器人状态 */
    QString robotState() const;
/** @brief 获取连接状态 */
    QString connectionState() const;
/** @brief 获取控制器IP地址 */
    QString ipAddress() const;
/** @brief 获取通信端口 */
    int port() const;
/** @brief 查询是否已连接 */
    bool isConnected() const;

/** @brief 设置控制器IP地址 */
    void setIpAddress(const QString &ip);
/** @brief 设置通信端口 */
    void setPort(int port);

public slots:
/** @brief 建立与KUKA控制器的以太网连接，启动心跳 */
    void connectToRobot();
/** @brief 断开连接，停止心跳 */
    void disconnectRobot();
/** @brief 使能机器人驱动 */
    void enableRobot();
/** @brief 禁用机器人驱动 */
    void disableRobot();
/** @brief 复位机器人报警 */
    void resetAlarm();

signals:
    void robotStateChanged();
    void connectionStateChanged();
    void ipAddressChanged();
    void portChanged();
    void connectedChanged();
    void robotError(const QString &code, const QString &message);

private:
    QString m_robotState     = "DISABLED";
    QString m_connectionState = "DISCONNECTED";
    QString m_ipAddress      = "192.168.1.100";
    int     m_port           = 54600;
    bool    m_connected      = false;
    QTimer  m_heartbeatTimer;
};

} // namespace sanding_ui

#endif // MACHINE_CONTROLLER_H
