#include "sanding_ui/safety_controller.h"
#include <QDateTime>
#include <cmath>

namespace sanding_ui {
SafetyController::SafetyController(QObject *parent) : QObject(parent) {
    m_permitTimer.setSingleShot(true);
    connect(&m_permitTimer, &QTimer::timeout, this, [this] {
        clearPermit(QStringLiteral("PERMIT_EXPIRED"), QStringLiteral("真实运动许可已过期"), true);
    });
}

bool SafetyController::isSafetyDoorClosed() const { return m_safetyDoorClosed; }
bool SafetyController::isEstopReleased() const { return m_estopReleased; }
bool SafetyController::isTeachModeActive() const { return m_teachModeActive; }
QString SafetyController::safetyLevel() const { return m_safetyLevel; }
QStringList SafetyController::activeAlarms() const { return m_activeAlarms; }

bool SafetyController::executionAllowed() const {
    return m_demoMode && m_safetyDoorClosed && m_estopReleased && !m_teachModeActive
        && m_communicationOk && m_forceWithinLimit && m_activeAlarms.isEmpty();
}

void SafetyController::refreshState() {
    m_safetyLevel = executionAllowed() ? "DEMO" : "BLOCKED";
    // 先通知执行层锁定，再通知界面/工作流，避免工作流停止抹掉急停状态。
    emit interlockChanged();
    emit safetyLevelChanged();
    emit safetyDoorClosedChanged();
    emit estopReleasedChanged();
    emit teachModeActiveChanged();
}

void SafetyController::setDemoMode(bool enabled) {
    if (m_demoMode == enabled) return;
    m_demoMode = enabled;
    // 演示输入显式初始化，不能作为真实 PLC/通信/力传感器反馈。
    m_safetyDoorClosed = enabled;
    m_estopReleased = enabled;
    m_teachModeActive = false;
    m_communicationOk = enabled;
    m_forceWithinLimit = enabled;
    refreshState();
}

void SafetyController::updateInputs(bool door, bool estop, bool teach, bool communication,
                                   double force, double maxForce) {
    m_safetyDoorClosed = door;
    m_estopReleased = estop;
    m_teachModeActive = teach;
    m_communicationOk = communication;
    m_forceWithinLimit = std::isfinite(force) && std::isfinite(maxForce)
        && maxForce > 0.0 && std::abs(force) <= maxForce;
    refreshState();
}

void SafetyController::raiseAlarm(const QString &code) {
    const QString alarm = code.trimmed().isEmpty() ? QStringLiteral("UNKNOWN") : code;
    if (!m_activeAlarms.contains(alarm)) {
        m_activeAlarms.append(alarm);
        emit activeAlarmsChanged();
        refreshState();
        emit newAlarm("SEVERE", alarm, "执行联锁报警", "需排查报警原因", "排查后显式复位");
    }
    if (m_permitValid)
        clearPermit(QStringLiteral("ALARM"), QStringLiteral("报警撤销真实运动许可"), true);
}

void SafetyController::updateRealInputs(bool door, bool estop, bool teach, bool communication,
                                        double force, double maxForce, bool sourceFresh) {
    m_realDoorClosed = door;
    m_realEstopReleased = estop;
    m_realTeachModeActive = teach;
    m_realCommunicationOk = communication;
    m_realForceWithinLimit = std::isfinite(force) && std::isfinite(maxForce)
        && maxForce > 0.0 && std::abs(force) <= maxForce;
    m_realInputsFresh = sourceFresh;
    emit realInputsChanged();
    if (m_permitValid && !hasFreshRealInputs()) {
        QString reason;
        realInputsUnsafe(reason);
        clearPermit(QStringLiteral("REAL_INPUT_UNSAFE"), reason, true);
    } else {
        emit realPermitChanged();
    }
}

bool SafetyController::hasFreshRealInputs() const {
    return m_realInputsFresh && m_realDoorClosed && m_realEstopReleased
        && !m_realTeachModeActive && m_realCommunicationOk && m_realForceWithinLimit
        && m_activeAlarms.isEmpty();
}

bool SafetyController::realInputsUnsafe(QString &reason) const {
    if (!m_realInputsFresh) { reason = QStringLiteral("真实安全输入来源不可用或过期"); return true; }
    if (!m_realDoorClosed) { reason = QStringLiteral("安全门未关闭"); return true; }
    if (!m_realEstopReleased) { reason = QStringLiteral("急停未释放"); return true; }
    if (m_realTeachModeActive) { reason = QStringLiteral("示教模式激活"); return true; }
    if (!m_realCommunicationOk) { reason = QStringLiteral("真实通信状态无效"); return true; }
    if (!m_realForceWithinLimit) { reason = QStringLiteral("力反馈超限或无效"); return true; }
    if (!m_activeAlarms.isEmpty()) { reason = QStringLiteral("存在未复位报警"); return true; }
    reason.clear();
    return false;
}

bool SafetyController::grantRealMotionPermit(const QString &source, quint64 sessionId,
                                             const QString &profileHash, int ttlMs) {
    QString reason;
    if (realInputsUnsafe(reason)) {
        emit realPermitRejected(QStringLiteral("REAL_INPUT_UNSAFE"), reason);
        return false;
    }
    if (source.trimmed().isEmpty() || source == QStringLiteral("demo") || ttlMs <= 0) {
        emit realPermitRejected(QStringLiteral("PERMIT_INVALID"), QStringLiteral("许可来源无效"));
        return false;
    }
    if (sessionId == 0 || profileHash.trimmed().isEmpty()) {
        emit realPermitRejected(QStringLiteral("PERMIT_INVALID"), QStringLiteral("许可未绑定会话或档案"));
        return false;
    }
    m_permitValid = true;
    m_permitSource = source;
    m_permitSessionId = sessionId;
    m_permitProfileHash = profileHash;
    m_permitGrantedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_permitExpiresAtMs = m_permitGrantedAtMs + ttlMs;
    m_permitTimer.start(ttlMs);
    emit realPermitChanged();
    return true;
}

void SafetyController::revokeRealMotionPermit(const QString &reason) {
    if (!m_permitValid) return;
    clearPermit(QStringLiteral("REVOKED"), reason, false);
}

bool SafetyController::realMotionAllowed() const {
    return m_permitValid && QDateTime::currentMSecsSinceEpoch() < m_permitExpiresAtMs
        && hasFreshRealInputs();
}

int SafetyController::permitRemainingMs() const {
    if (!m_permitValid) return 0;
    const qint64 remaining = m_permitExpiresAtMs - QDateTime::currentMSecsSinceEpoch();
    return remaining > 0 ? static_cast<int>(remaining) : 0;
}

void SafetyController::clearPermit(const QString &code, const QString &message, bool notifyRejected) {
    m_permitTimer.stop();
    const bool wasValid = m_permitValid;
    m_permitValid = false;
    m_permitSource.clear();
    m_permitSessionId = 0;
    m_permitProfileHash.clear();
    m_permitExpiresAtMs = 0;
    if (wasValid || notifyRejected)
        emit realPermitChanged();
    if (notifyRejected)
        emit realPermitRejected(code, message);
}

void SafetyController::acknowledgeAlarm(const QString &) {
    // 确认仅表示已读；不能清除仍影响联锁的报警或恢复执行。
}

void SafetyController::resetAlarms() {
    if (!m_safetyDoorClosed || !m_estopReleased || m_teachModeActive
        || !m_communicationOk || !m_forceWithinLimit) return;
    m_activeAlarms.clear();
    emit activeAlarmsChanged();
    refreshState();
}
} // namespace sanding_ui
