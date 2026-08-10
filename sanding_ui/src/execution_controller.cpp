/**
 * @file execution_controller.cpp
 * @brief 执行控制器 — 状态机实现
 */
#include "sanding_ui/execution_controller.h"

namespace sanding_ui {

ExecutionController::ExecutionController(QObject *parent) : QObject(parent) {}

/** @brief 获取执行状态 */
QString ExecutionController::executionState() const   { return m_executionState; }
/** @brief 获取进度百分比 */
int     ExecutionController::progressPercent() const  { return m_progressPercent; }
/** @brief 获取已运行时间 */
double  ExecutionController::elapsedTimeSec() const   { return m_elapsedTimeSec; }
/** @brief 获取剩余时间 */
double  ExecutionController::remainingTimeSec() const { return m_remainingTimeSec; }
/** @brief 获取当前速度 */
double  ExecutionController::currentSpeed() const     { return m_currentSpeed; }
/** @brief 获取速度倍率 */
double  ExecutionController::speedScale() const       { return m_speedScale; }
/** @brief 获取当前步骤 */
QString ExecutionController::currentStep() const      { return m_currentStep; }

/** @brief 设置速度倍率 */
void ExecutionController::setSpeedScale(double s) {
    if (m_speedScale != s) { m_speedScale = s; emit speedScaleChanged(); }
}

/** @brief 启动打磨执行，进入运行状态 */
void ExecutionController::startExecution() {
    m_executionState = "RUNNING"; m_progressPercent = 0;
    m_currentStep = "MOVING_TO_SAFE";
    emit executionStateChanged(); emit progressPercentChanged(); emit currentStepChanged();
}

/** @brief 暂停当前打磨任务 */
/** @brief 暂停打磨 */
void ExecutionController::pauseExecution() {
    m_executionState = "PAUSED"; emit executionStateChanged();
}

/** @brief 继续打磨 */
void ExecutionController::resumeExecution() {
    m_executionState = "RUNNING"; emit executionStateChanged();
}

/** @brief 执行安全退刀，机械臂退回安全位置 */
/** @brief 安全退刀，退回安全位置 */
void ExecutionController::safeRetract() {
    m_executionState = "RETRACTING"; emit executionStateChanged();
    m_executionState = "IDLE"; emit executionStateChanged();
}

/** @brief 停止打磨 */
void ExecutionController::stopExecution() {
    m_executionState = "IDLE"; m_progressPercent = 0;
    emit executionStateChanged(); emit progressPercentChanged();
}

/** @brief 紧急停止，触发急停状态 */
void ExecutionController::emergencyStop() {
    m_executionState = "ESTOP"; emit executionStateChanged();
}

} // namespace sanding_ui
