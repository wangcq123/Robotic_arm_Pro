/**
 * @file safety_controller.cpp
 * @brief 安全控制器 — 报警确认实现
 */
#include "sanding_ui/safety_controller.h"

namespace sanding_ui {

SafetyController::SafetyController(QObject *parent) : QObject(parent) {
    connect(&m_monitorTimer, &QTimer::timeout, this, [this]() {});
    m_monitorTimer.start(500);
}

/** @brief 查询安全门状态 */
bool    SafetyController::isSafetyDoorClosed() const { return m_safetyDoorClosed; }
/** @brief 查询急停状态 */
bool    SafetyController::isEstopReleased() const    { return m_estopReleased; }
/** @brief 查询示教模式 */
bool    SafetyController::isTeachModeActive() const  { return m_teachModeActive; }
/** @brief 获取安全等级 */
QString SafetyController::safetyLevel() const        { return m_safetyLevel; }
/** @brief 获取活动报警列表 */
QStringList SafetyController::activeAlarms() const   { return m_activeAlarms; }

/** @brief 确认指定报警，从活动列表中移除
 *  @param alarmCode 报警代码 */
/** @brief 确认报警 */
void SafetyController::acknowledgeAlarm(const QString &alarmCode) {
    m_activeAlarms.removeAll(alarmCode); emit activeAlarmsChanged();
    if (m_activeAlarms.isEmpty()) { m_safetyLevel = "NORMAL"; emit safetyLevelChanged(); }
}

/** @brief 复位所有报警，恢复 NORMAL 安全等级 */
void SafetyController::resetAlarms() {
    m_activeAlarms.clear(); emit activeAlarmsChanged();
    m_safetyLevel = "NORMAL"; emit safetyLevelChanged();
}

} // namespace sanding_ui
