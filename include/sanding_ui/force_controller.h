#ifndef FORCE_CONTROLLER_H
#define FORCE_CONTROLLER_H

/**
 * @file force_controller.h
 * @brief 力控控制器 — 力传感器通信、力控状态、零点校准
 */
#include <QObject>
#include <QString>

namespace sanding_ui {

/**
 * @brief 力控控制器类
 *
 * 管理与力传感器的通信和力控状态，包括：
 * - 传感器连接/断开
 * - 三轴力数据实时读取
 * - 力传感器零点校准
 * - 目标力和最大力限制配置
 * - 力控启停控制
 */
class ForceController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString forceState    READ forceState    NOTIFY forceStateChanged)
    Q_PROPERTY(bool    connected     READ isConnected   NOTIFY connectedChanged)
    Q_PROPERTY(double  currentForceX READ currentForceX NOTIFY currentForceChanged)
    Q_PROPERTY(double  currentForceY READ currentForceY NOTIFY currentForceChanged)
    Q_PROPERTY(double  currentForceZ READ currentForceZ NOTIFY currentForceChanged)
    Q_PROPERTY(double  targetForce   READ targetForce   WRITE setTargetForce NOTIFY targetForceChanged)
    Q_PROPERTY(double  maxForce      READ maxForce      WRITE setMaxForce    NOTIFY maxForceChanged)
    Q_PROPERTY(bool    zeroed        READ isZeroed      NOTIFY zeroedChanged)

public:
    explicit ForceController(QObject *parent = nullptr);

/** @brief 获取力控状态 */
    QString forceState() const;
/** @brief 查询传感器是否连接 */
    bool isConnected() const;
/** @brief 获取X轴力值 */
    double currentForceX() const;
/** @brief 获取Y轴力值 */
    double currentForceY() const;
/** @brief 获取Z轴力值 */
    double currentForceZ() const;
/** @brief 获取目标力 */
    double targetForce() const;
/** @brief 获取最大力 */
    double maxForce() const;
/** @brief 查询是否已清零 */
    bool isZeroed() const;

/** @brief 设置目标力 */
    void setTargetForce(double f);
/** @brief 设置最大力 */
    void setMaxForce(double f);

public slots:
/** @brief 零点校准，清零三轴力值 */
    void zeroSensor();
/** @brief 启动力控 */
    void startForceControl();
/** @brief 停止力控 */
    void stopForceControl();
/** @brief 连接力传感器 */
    void connectSensor();
/** @brief 断开传感器 */
    void disconnectSensor();

signals:
    void forceStateChanged();
    void connectedChanged();
    void currentForceChanged();
    void targetForceChanged();
    void maxForceChanged();
    void zeroedChanged();
    void forceLimitExceeded(double current, double limit);
    void forceError(const QString &code, const QString &message);

private:
    QString m_forceState   = "IDLE";
    bool    m_connected    = false;
    double  m_currentForceX = 0.0;
    double  m_currentForceY = 0.0;
    double  m_currentForceZ = 0.0;
    double  m_targetForce  = 30.0;
    double  m_maxForce     = 80.0;
    bool    m_zeroed       = false;
};

} // namespace sanding_ui

#endif // FORCE_CONTROLLER_H
