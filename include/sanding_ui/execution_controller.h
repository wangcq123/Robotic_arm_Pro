#ifndef EXECUTION_CONTROLLER_H
#define EXECUTION_CONTROLLER_H

/**
 * @file execution_controller.h
 * @brief 执行控制器 — 打磨状态机、进度跟踪、安全操作
 */
#include <QObject>
#include <QString>
#include <QPointer>
#include "sanding_ui/safety_controller.h"

namespace sanding_ui {

/**
 * @brief 执行控制器类
 *
 * 管理打磨作业的执行状态机，包括：
 * - 执行状态流转（空闲 → 运行 → 暂停 → 退刀 → 完成）
 * - 进度跟踪和耗时计算
 * - 速度倍率调节
 * - 安全退刀和紧急停止
 */
class ExecutionController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString executionMode READ executionMode CONSTANT)
    Q_PROPERTY(QString executionState   READ executionState   NOTIFY executionStateChanged)
    Q_PROPERTY(int     progressPercent  READ progressPercent  NOTIFY progressPercentChanged)
    Q_PROPERTY(double  elapsedTimeSec   READ elapsedTimeSec   NOTIFY elapsedTimeSecChanged)
    Q_PROPERTY(double  remainingTimeSec READ remainingTimeSec NOTIFY remainingTimeSecChanged)
    Q_PROPERTY(double  currentSpeed     READ currentSpeed     NOTIFY currentSpeedChanged)
    Q_PROPERTY(double  speedScale       READ speedScale       WRITE setSpeedScale NOTIFY speedScaleChanged)
    Q_PROPERTY(QString currentStep      READ currentStep      NOTIFY currentStepChanged)

public:
    explicit ExecutionController(QObject *parent = nullptr);
    QString executionMode() const { return QStringLiteral("demo"); }
    void setSafetyController(SafetyController *safety);
    void setDemoPrepared(bool prepared);
    void resetEmergencyStop();

/** @brief 获取执行状态 */
    QString executionState() const;
/** @brief 获取进度百分比 */
    int progressPercent() const;
/** @brief 获取已运行时间 */
    double elapsedTimeSec() const;
/** @brief 获取剩余时间 */
    double remainingTimeSec() const;
/** @brief 获取当前速度 */
    double currentSpeed() const;
/** @brief 获取速度倍率 */
    double speedScale() const;
/** @brief 获取当前步骤 */
    QString currentStep() const;

/** @brief 设置速度倍率 */
    void setSpeedScale(double s);

public slots:
/** @brief 启动打磨执行 */
    void startExecution();
    // 仅结束界面演示，不能作为真实机器人完成反馈。
    void finishDemoExecution();
/** @brief 暂停打磨 */
    void pauseExecution();
/** @brief 继续打磨 */
    void resumeExecution();
/** @brief 安全退刀，退回安全位置 */
    void safeRetract();
/** @brief 停止打磨 */
    void stopExecution();
/** @brief 紧急停止 */
    void emergencyStop();

signals:
    void executionStateChanged();
    void progressPercentChanged();
    void elapsedTimeSecChanged();
    void remainingTimeSecChanged();
    void currentSpeedChanged();
    void speedScaleChanged();
    void currentStepChanged();
    void executionCompleted();
    void executionError(const QString &code, const QString &message);

private:
    QPointer<SafetyController> m_safety;
    bool m_demoPrepared = false;
    bool m_safetyDrivenStop = false;
    bool checkExecutionAllowed();
    QString m_executionState   = "IDLE";
    int     m_progressPercent  = 0;
    double  m_elapsedTimeSec   = 0.0;
    double  m_remainingTimeSec = 0.0;
    double  m_currentSpeed     = 0.0;
    double  m_speedScale       = 1.0;
    QString m_currentStep      = "";
};

} // namespace sanding_ui

#endif // EXECUTION_CONTROLLER_H
