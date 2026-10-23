/**
 * @file execution_controller.cpp
 * @brief 执行控制器 — 状态机实现
 */
#include "sanding_ui/execution_controller.h"
#include <cmath>

namespace sanding_ui {

ExecutionController::ExecutionController(QObject *parent) : QObject(parent) {}

void ExecutionController::setSafetyController(SafetyController *safety) {
    if (m_safety) disconnect(m_safety, nullptr, this, nullptr);
    if (m_executionState == "RUNNING" || m_executionState == "PAUSED") {
        m_safetyDrivenStop = true;
        emergencyStop();
        m_safetyDrivenStop = false;
    }
    m_safety = safety;
    m_demoPrepared = false;
    if (!safety) { emergencyStop(); return; }
    connect(safety, &SafetyController::interlockChanged, this, [this] {
        if (!m_safety || !m_safety->executionAllowed()) {
            m_demoPrepared = false;
            if (m_executionState == "RUNNING" || m_executionState == "PAUSED") {
                // 安全联锁已给出停止原因，不再反向锁存急停输入。
                m_safetyDrivenStop = true;
                emergencyStop();
                m_safetyDrivenStop = false;
            }
        }
    });
    connect(safety, &QObject::destroyed, this, [this] {
        m_safety = nullptr;
        m_demoPrepared = false;
        m_safetyDrivenStop = true;
        emergencyStop();
        m_safetyDrivenStop = false;
    });
}

void ExecutionController::setDemoPrepared(bool prepared) {
    m_demoPrepared = prepared && m_safety && m_safety->executionAllowed();
    if (!m_demoPrepared && (m_executionState == "RUNNING" || m_executionState == "PAUSED")) stopExecution();
}

bool ExecutionController::checkExecutionAllowed() {
    if (m_safety && m_safety->executionAllowed() && m_demoPrepared) return true;
    emit executionError("EXECUTION_BLOCKED", "演示预检或安全联锁未就绪，禁止执行");
    return false;
}

void ExecutionController::resetEmergencyStop() {
    if (m_executionState != "ESTOP" || !m_safety || !m_safety->executionAllowed()) return;
    m_demoPrepared = false;
    m_executionState = "IDLE";
    emit executionStateChanged();
}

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
    if (!std::isfinite(s) || s <= 0.0) return;
    if (m_speedScale != s) { m_speedScale = s; emit speedScaleChanged(); }
}

/** @brief 启动打磨执行，进入运行状态 */
void ExecutionController::startExecution() {
    if (m_executionState != "IDLE" && m_executionState != "COMPLETED") return;
    if (!checkExecutionAllowed()) return;
    m_executionState = "RUNNING"; m_progressPercent = 0;
    m_currentStep = "MOVING_TO_SAFE";
    emit executionStateChanged(); emit progressPercentChanged(); emit currentStepChanged();
}

void ExecutionController::finishDemoExecution() {
    if (m_executionState != "RUNNING" && m_executionState != "PAUSED") return;
    if (!checkExecutionAllowed()) return;
    m_executionState = "COMPLETED";
    m_progressPercent = 100;
    m_currentStep = "DEMO_COMPLETED";
    emit executionStateChanged(); emit progressPercentChanged(); emit currentStepChanged();
    emit executionCompleted();
}

/** @brief 暂停当前打磨任务 */
/** @brief 暂停打磨 */
void ExecutionController::pauseExecution() {
    if (m_executionState != "RUNNING") return;
    m_executionState = "PAUSED"; emit executionStateChanged();
}

/** @brief 继续打磨 */
void ExecutionController::resumeExecution() {
    if (m_executionState != "PAUSED" || !checkExecutionAllowed()) return;
    m_executionState = "RUNNING"; emit executionStateChanged();
}

/** @brief 执行安全退刀，机械臂退回安全位置 */
/** @brief 安全退刀，退回安全位置 */
void ExecutionController::safeRetract() {
    if ((m_executionState != "RUNNING" && m_executionState != "PAUSED") || !checkExecutionAllowed()) return;
    m_executionState = "RETRACTING"; emit executionStateChanged();
    m_executionState = "IDLE"; emit executionStateChanged();
}

/** @brief 停止打磨 */
void ExecutionController::stopExecution() {
    if (m_executionState == "ESTOP") return;
    m_executionState = "IDLE"; m_progressPercent = 0;
    emit executionStateChanged(); emit progressPercentChanged();
}

/** @brief 紧急停止，触发急停状态并通知安全控制器 */
void ExecutionController::emergencyStop() {
    m_demoPrepared = false;
    if (m_executionState == "ESTOP") return;
    m_executionState = "ESTOP"; emit executionStateChanged();
    // 执行层主动急停同样进入安全通道，需恢复安全输入并显式复位后才能继续。
    if (m_safety && !m_safetyDrivenStop)
        m_safety->reportEmergencyStop(QStringLiteral("execution"));
}

} // namespace sanding_ui
