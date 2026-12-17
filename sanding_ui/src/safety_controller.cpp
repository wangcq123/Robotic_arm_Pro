#include "sanding_ui/safety_controller.h"
#include "sanding_ui/config_loader.h"

#include <QDateTime>
#include <QDebug>
#include <QSettings>

#include <cmath>

namespace sanding_ui {
namespace {
const QStringList kDefaultAlarmLevels = {
    QStringLiteral("INFO"), QStringLiteral("HINT"), QStringLiteral("WARNING"),
    QStringLiteral("SEVERE"), QStringLiteral("EMERGENCY")};
constexpr qint64 kMonitorIntervalMs = 500;
} // namespace

SafetyController::SafetyController(QObject *parent) : QObject(parent) {
    m_clock.start();
    m_permitTimer.setSingleShot(true);
    connect(&m_permitTimer, &QTimer::timeout, this, [this] {
        clearPermit(QStringLiteral("PERMIT_EXPIRED"), QStringLiteral("真实运动许可已过期"), true);
    });
    m_monitorTimer.setTimerType(Qt::CoarseTimer);
    connect(&m_monitorTimer, &QTimer::timeout, this, [this] {
        if (!m_realInputsFresh || m_realInputsReceivedAtMs < 0)
            return;
        if (m_inputTimeoutMs > 0
            && m_clock.elapsed() - m_realInputsReceivedAtMs > m_inputTimeoutMs) {
            m_realInputsFresh = false;
            m_realInputsReceivedAtMs = -1;
            emit realInputsChanged();
            if (m_permitValid)
                clearPermit(QStringLiteral("REAL_INPUT_STALE"),
                            QStringLiteral("真实安全输入已过期"), true);
            else
                emit realPermitChanged();
            qWarning().noquote() << "[safety] 真实安全输入超时，已撤销真实运动许可";
        }
    });
    loadConfiguration();
}

void SafetyController::loadConfiguration(const QString &path) {
    ConfigDocument document;
    if (path.isEmpty()) {
        document = ConfigLoader::load(QStringLiteral("device.yaml"));
    } else {
        QString error;
        if (!document.loadFile(path, &error))
            qWarning().noquote() << "[config] device.yaml:" << error;
    }

    if (document.isLoaded()) {
        const QSettings settings;
        m_inputTimeoutMs = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_SAFETY_INPUT_TIMEOUT_MS"), settings,
            QStringLiteral("device/safety/inputTimeoutMs"), document,
            QStringLiteral("safety.input_timeout_ms"), 1000, 100, 60000);
        const int monitorMs = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_SAFETY_MONITOR_INTERVAL_MS"), settings,
            QStringLiteral("device/safety/monitorIntervalMs"), document,
            QStringLiteral("safety.monitor_interval_ms"), static_cast<int>(kMonitorIntervalMs),
            50, 10000);
        m_commAlarmCode = ConfigLoader::resolveString(
            QStringLiteral("SANDING_SAFETY_COMM_ALARM_CODE"), settings,
            QStringLiteral("device/safety/communicationAlarmCode"), document,
            QStringLiteral("safety.communication_alarm_code"), QStringLiteral("E-ROBOT-001"));
        m_forceAlarmCode = ConfigLoader::resolveString(
            QStringLiteral("SANDING_SAFETY_FORCE_ALARM_CODE"), settings,
            QStringLiteral("device/safety/forceAlarmCode"), document,
            QStringLiteral("safety.force_alarm_code"), QStringLiteral("E-FORCE-003"));
        m_estopAlarmCode = ConfigLoader::resolveString(
            QStringLiteral("SANDING_SAFETY_ESTOP_ALARM_CODE"), settings,
            QStringLiteral("device/safety/estopAlarmCode"), document,
            QStringLiteral("safety.estop_alarm_code"), QStringLiteral("E-ESTOP-001"));
        m_permitMaxTtlMs = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_SAFETY_PERMIT_MAX_MS"), settings,
            QStringLiteral("device/safety/permitMaxMs"), document,
            QStringLiteral("safety.permit_max_ms"), m_permitMaxTtlMs, 100, 600000);
        m_monitorTimer.start(monitorMs);
    } else {
        m_monitorTimer.start(static_cast<int>(kMonitorIntervalMs));
    }

    loadAlarmDefinitions();
    if (m_permitValid)
        clearPermit(QStringLiteral("CONFIG_CHANGED"),
                    QStringLiteral("安全配置已更新，请重新申请真实运动许可"), true);
    refreshState();
}

void SafetyController::loadAlarmDefinitions(const QString &path) {
    m_alarmDefinitions.clear();
    m_alarmLevels.clear();
    m_alarmConfigLoaded = false;
    m_alarmConfigError.clear();

    QString error;
    ConfigDocument document;
    if (path.isEmpty())
        document = ConfigLoader::load(QStringLiteral("alarm.yaml"), &error);
    else if (!document.loadFile(path, &error))
        m_alarmConfigError = error;

    if (!document.isLoaded()) {
        if (m_alarmConfigError.isEmpty())
            m_alarmConfigError = error;
        qWarning().noquote() << "[safety] 未加载 alarm.yaml，未知报警按 SEVERE 处理";
        emit alarmConfigChanged();
        return;
    }

    const int levelCount = document.sequenceSize(QStringLiteral("levels"));
    for (int i = 0; i < levelCount; ++i) {
        const QString level = document.sequenceItem(QStringLiteral("levels"), i)
                                  .stringValue(QString(), QString()).trimmed().toUpper();
        if (!level.isEmpty() && levelRank(level) >= 0 && !m_alarmLevels.contains(level))
            m_alarmLevels.append(level);
    }
    if (m_alarmLevels.isEmpty())
        m_alarmLevels = kDefaultAlarmLevels;

    const int alarmCount = document.sequenceSize(QStringLiteral("alarms"));
    for (int i = 0; i < alarmCount; ++i) {
        const ConfigDocument item = document.sequenceItem(QStringLiteral("alarms"), i);
        AlarmDefinition definition;
        definition.code = item.stringValue(QStringLiteral("code"), QString()).trimmed();
        definition.level = item.stringValue(QStringLiteral("level"), QString()).trimmed().toUpper();
        definition.title = item.stringValue(QStringLiteral("title"), QString()).trimmed();
        definition.detail = item.stringValue(QStringLiteral("detail"), QString()).trimmed();
        definition.suggestion = item.stringValue(QStringLiteral("suggestion"), QString()).trimmed();

        if (definition.code.isEmpty()) {
            qWarning().noquote() << "[safety] alarm.yaml 存在缺少 code 的报警定义，已跳过";
            continue;
        }
        if (!m_alarmLevels.contains(definition.level)) {
            qWarning().noquote() << "[safety] 报警" << definition.code << "等级非法，已跳过";
            continue;
        }
        if (m_alarmDefinitions.contains(definition.code)) {
            qWarning().noquote() << "[safety] 报警" << definition.code << "重复定义，已跳过";
            continue;
        }
        if (definition.title.isEmpty())
            definition.title = definition.code;
        if (definition.suggestion.isEmpty())
            definition.suggestion = QStringLiteral("排查后显式复位");
        m_alarmDefinitions.insert(definition.code, definition);
    }

    if (m_alarmDefinitions.isEmpty()) {
        m_alarmConfigError = QStringLiteral("alarm.yaml 未提供有效报警定义");
        qWarning().noquote() << "[safety]" << m_alarmConfigError;
    } else {
        m_alarmConfigLoaded = true;
    }
    emit alarmConfigChanged();
}

bool SafetyController::executionAllowed() const {
    return m_demoMode && m_safetyDoorClosed && m_estopReleased && !m_teachModeActive
        && m_communicationOk && m_forceWithinLimit && !hasBlockingAlarm();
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
    m_forceValue = 0.0;
    m_maxForceValue = enabled ? 1.0 : 0.0;
    refreshState();
}

void SafetyController::updateInputs(bool door, bool estop, bool teach, bool communication,
                                   double force, double maxForce) {
    m_safetyDoorClosed = door;
    m_estopReleased = estop;
    m_teachModeActive = teach;
    m_communicationOk = communication;
    m_forceValue = force;
    m_maxForceValue = maxForce;
    m_forceWithinLimit = std::isfinite(force) && std::isfinite(maxForce)
        && maxForce > 0.0 && std::abs(force) <= maxForce;

    if (!communication)
        appendAlarm(communicationAlarmCode());
    if (!m_forceWithinLimit)
        appendAlarm(forceAlarmCode());
    refreshState();
}

void SafetyController::setSafetyDoorClosed(bool closed) {
    if (m_safetyDoorClosed == closed) return;
    m_safetyDoorClosed = closed;
    refreshState();
}

void SafetyController::setEstopReleased(bool released) {
    if (m_estopReleased == released) return;
    m_estopReleased = released;
    refreshState();
}

void SafetyController::setTeachModeActive(bool active) {
    if (m_teachModeActive == active) return;
    m_teachModeActive = active;
    refreshState();
}

void SafetyController::setCommunicationOk(bool ok) {
    if (m_communicationOk == ok) {
        if (!ok) appendAlarm(communicationAlarmCode());
        return;
    }
    m_communicationOk = ok;
    if (!ok) appendAlarm(communicationAlarmCode());
    refreshState();
}

void SafetyController::setForceInput(double force, double maxForce) {
    m_forceValue = force;
    m_maxForceValue = maxForce;
    const bool within = std::isfinite(force) && std::isfinite(maxForce)
        && maxForce > 0.0 && std::abs(force) <= maxForce;
    const bool changed = m_forceWithinLimit != within;
    m_forceWithinLimit = within;
    if (!within)
        appendAlarm(forceAlarmCode());
    if (changed)
        refreshState();
}

void SafetyController::raiseAlarm(const QString &code) {
    const QString alarm = code.trimmed().isEmpty() ? QStringLiteral("UNKNOWN") : code.trimmed();
    appendAlarm(alarm);
}

void SafetyController::appendAlarm(const QString &code) {
    for (const ActiveAlarm &active : m_activeAlarmList) {
        if (active.code == code)
            return;
    }

    ActiveAlarm alarm;
    alarm.code = code;
    const auto it = m_alarmDefinitions.constFind(code);
    if (it != m_alarmDefinitions.constEnd()) {
        alarm.level = it->level;
        alarm.title = it->title;
        alarm.detail = it->detail;
        alarm.suggestion = it->suggestion;
    } else {
        // 未知报警不得静默忽略：按 SEVERE 处理并使用安全默认建议。
        alarm.level = QStringLiteral("SEVERE");
        alarm.title = QStringLiteral("未定义报警");
        alarm.detail = QStringLiteral("报警代码 %1 未在 alarm.yaml 中定义").arg(code);
        alarm.suggestion = QStringLiteral("检查报警配置或联系维护人员，排查后显式复位");
        qWarning().noquote() << "[safety] 未定义报警代码" << code << "按 SEVERE 处理";
    }

    m_activeAlarmList.append(alarm);
    emit activeAlarmsChanged();
    refreshState();
    emit newAlarm(alarm.level, alarm.code, alarm.title, alarm.detail, alarm.suggestion);
    if (m_permitValid)
        clearPermit(QStringLiteral("ALARM"), QStringLiteral("报警撤销真实运动许可"), true);
}

void SafetyController::reportEmergencyStop(const QString &source) {
    Q_UNUSED(source);
    if (m_estopReleased) {
        m_estopReleased = false;
        emit estopReleasedChanged();
    }
    appendAlarm(estopAlarmCode());
    refreshState();
}

void SafetyController::acknowledgeAlarm(const QString &alarmCode) {
    for (ActiveAlarm &alarm : m_activeAlarmList) {
        if (alarm.code != alarmCode || alarm.acknowledged)
            continue;
        alarm.acknowledged = true;
        emit activeAlarmsChanged();
        emit alarmAcknowledged(alarm.code);
        return;
    }
}

void SafetyController::resetAlarms() {
    if (!m_safetyDoorClosed || !m_estopReleased || m_teachModeActive
        || !m_communicationOk || !m_forceWithinLimit) {
        qWarning().noquote() << "[safety] 安全输入未恢复，拒绝复位报警";
        return;
    }
    if (m_activeAlarmList.isEmpty())
        return;
    m_activeAlarmList.clear();
    emit activeAlarmsChanged();
    refreshState();
}

bool SafetyController::hasAnyAlarm() const {
    return !m_activeAlarmList.isEmpty();
}

bool SafetyController::hasBlockingAlarm() const {
    for (const ActiveAlarm &alarm : m_activeAlarmList) {
        if (levelRank(alarm.level) >= levelRank(QStringLiteral("SEVERE")))
            return true;
    }
    return false;
}

QString SafetyController::highestAlarmLevel() const {
    QString highest = QStringLiteral("INFO");
    int highestRank = -1;
    for (const ActiveAlarm &alarm : m_activeAlarmList) {
        const int rank = levelRank(alarm.level);
        if (rank > highestRank) {
            highestRank = rank;
            highest = alarm.level;
        }
    }
    return highest;
}

int SafetyController::levelRank(const QString &level) {
    if (level == QStringLiteral("INFO")) return 0;
    if (level == QStringLiteral("HINT")) return 1;
    if (level == QStringLiteral("WARNING")) return 2;
    if (level == QStringLiteral("SEVERE")) return 3;
    if (level == QStringLiteral("EMERGENCY")) return 4;
    return -1;
}

QString SafetyController::safetyLevelLabel() const {
    if (m_safetyLevel == QStringLiteral("DEMO")) return QStringLiteral("演示");
    if (m_safetyLevel == QStringLiteral("BLOCKED")) return QStringLiteral("阻断");
    if (m_safetyLevel == QStringLiteral("INFO")) return QStringLiteral("信息");
    if (m_safetyLevel == QStringLiteral("HINT")) return QStringLiteral("提示");
    if (m_safetyLevel == QStringLiteral("WARNING")) return QStringLiteral("警告");
    if (m_safetyLevel == QStringLiteral("SEVERE")) return QStringLiteral("严重");
    if (m_safetyLevel == QStringLiteral("EMERGENCY")) return QStringLiteral("紧急");
    return QStringLiteral("未知");
}

QStringList SafetyController::activeAlarms() const {
    QStringList codes;
    codes.reserve(m_activeAlarmList.size());
    for (const ActiveAlarm &alarm : m_activeAlarmList)
        codes.append(alarm.code);
    return codes;
}

QVariantList SafetyController::activeAlarmDetails() const {
    QVariantList result;
    result.reserve(m_activeAlarmList.size());
    for (const ActiveAlarm &alarm : m_activeAlarmList) {
        result.append(QVariantMap{
            {QStringLiteral("code"), alarm.code},
            {QStringLiteral("level"), alarm.level},
            {QStringLiteral("title"), alarm.title},
            {QStringLiteral("detail"), alarm.detail},
            {QStringLiteral("suggestion"), alarm.suggestion},
            {QStringLiteral("acknowledged"), alarm.acknowledged}});
    }
    return result;
}

void SafetyController::updateSafetyBlockReason() {
    m_safetyBlockReason.clear();
    if (!m_safetyDoorClosed) {
        m_safetyBlockReason = QStringLiteral("安全门未关闭");
        return;
    }
    if (!m_estopReleased) {
        m_safetyBlockReason = QStringLiteral("急停未释放");
        return;
    }
    if (m_teachModeActive) {
        m_safetyBlockReason = QStringLiteral("示教模式激活");
        return;
    }
    if (!m_communicationOk) {
        m_safetyBlockReason = QStringLiteral("机械臂通信中断");
        return;
    }
    if (!m_forceWithinLimit) {
        m_safetyBlockReason = QStringLiteral("力值超限或无效");
        return;
    }
    QStringList blocking;
    for (const ActiveAlarm &alarm : m_activeAlarmList) {
        if (levelRank(alarm.level) >= levelRank(QStringLiteral("SEVERE")))
            blocking.append(alarm.code);
    }
    if (!blocking.isEmpty()) {
        m_safetyBlockReason = QStringLiteral("存在未复位严重报警：%1").arg(blocking.join(QStringLiteral("、")));
        return;
    }
    if (!m_demoMode)
        m_safetyBlockReason = QStringLiteral("非演示模式禁止执行");
}

void SafetyController::refreshState() {
    updateSafetyBlockReason();
    QString level = QStringLiteral("BLOCKED");
    if (hasAnyAlarm())
        level = highestAlarmLevel();
    else if (executionAllowed())
        level = m_demoMode ? QStringLiteral("DEMO") : QStringLiteral("READY");

    if (m_safetyLevel != level) {
        m_safetyLevel = level;
    }
    // 先通知执行层锁定，再通知界面/工作流，避免工作流停止抹掉急停状态。
    emit interlockChanged();
    emit safetyLevelChanged();
    emit safetyDoorClosedChanged();
    emit estopReleasedChanged();
    emit teachModeActiveChanged();
}

bool SafetyController::hasFreshRealInputs() const {
    if (!m_realInputsFresh || m_realInputsReceivedAtMs < 0)
        return false;
    if (m_inputTimeoutMs > 0
        && m_clock.elapsed() - m_realInputsReceivedAtMs > m_inputTimeoutMs)
        return false;
    return m_realDoorClosed && m_realEstopReleased && !m_realTeachModeActive
        && m_realCommunicationOk && m_realForceWithinLimit && !hasAnyAlarm();
}

bool SafetyController::realInputsUnsafe(QString &reason) const {
    if (!m_realInputsFresh || m_realInputsReceivedAtMs < 0) {
        reason = QStringLiteral("真实安全输入来源不可用或过期");
        return true;
    }
    if (m_inputTimeoutMs > 0
        && m_clock.elapsed() - m_realInputsReceivedAtMs > m_inputTimeoutMs) {
        reason = QStringLiteral("真实安全输入已过期");
        return true;
    }
    if (!m_realDoorClosed) { reason = QStringLiteral("安全门未关闭"); return true; }
    if (!m_realEstopReleased) { reason = QStringLiteral("急停未释放"); return true; }
    if (m_realTeachModeActive) { reason = QStringLiteral("示教模式激活"); return true; }
    if (!m_realCommunicationOk) { reason = QStringLiteral("真实通信状态无效"); return true; }
    if (!m_realForceWithinLimit) { reason = QStringLiteral("力反馈超限或无效"); return true; }
    if (hasAnyAlarm()) { reason = QStringLiteral("存在未复位报警"); return true; }
    reason.clear();
    return false;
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
    m_realInputsReceivedAtMs = sourceFresh ? m_clock.elapsed() : -1;
    emit realInputsChanged();
    if (m_permitValid && !hasFreshRealInputs()) {
        QString reason;
        realInputsUnsafe(reason);
        clearPermit(QStringLiteral("REAL_INPUT_UNSAFE"), reason, true);
    } else {
        emit realPermitChanged();
    }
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
    if (ttlMs > m_permitMaxTtlMs) {
        emit realPermitRejected(QStringLiteral("PERMIT_TTL_TOO_LONG"),
                                QStringLiteral("许可期限超过短期上限 %1 ms").arg(m_permitMaxTtlMs));
        return false;
    }
    m_permitValid = true;
    m_permitSource = source;
    m_permitSessionId = sessionId;
    m_permitProfileHash = profileHash;
    m_permitGrantedAtMs = m_clock.elapsed();
    m_permitExpiresAtMs = m_permitGrantedAtMs + ttlMs;
    m_permitTimer.start(ttlMs);
    emit realPermitChanged();
    return true;
}

bool SafetyController::renewRealMotionPermit(const QString &source, quint64 sessionId,
                                             const QString &profileHash, int ttlMs) {
    QString reason;
    // 真实输入失效/过期时不能续期；必须先让许可失效，禁止静默延长。
    if (realInputsUnsafe(reason)) {
        emit realPermitRejected(QStringLiteral("REAL_INPUT_UNSAFE"), reason);
        return false;
    }
    if (!m_permitValid || m_clock.elapsed() >= m_permitExpiresAtMs) {
        emit realPermitRejected(QStringLiteral("PERMIT_EXPIRED"), QStringLiteral("真实运动许可已过期"));
        return false;
    }
    if (source != m_permitSource || sessionId != m_permitSessionId || profileHash != m_permitProfileHash) {
        emit realPermitRejected(QStringLiteral("PERMIT_MISMATCH"),
                                QStringLiteral("许可续期未绑定同一来源、会话与档案"));
        return false;
    }
    if (ttlMs <= 0 || ttlMs > m_permitMaxTtlMs) {
        emit realPermitRejected(QStringLiteral("PERMIT_INVALID"), QStringLiteral("许可续期期限非法"));
        return false;
    }
    m_permitExpiresAtMs = m_clock.elapsed() + ttlMs;
    m_permitTimer.start(ttlMs);
    emit realPermitChanged();
    return true;
}

void SafetyController::revokeRealMotionPermit(const QString &reason) {
    if (!m_permitValid) return;
    clearPermit(QStringLiteral("REVOKED"), reason, false);
}

bool SafetyController::realMotionAllowed() const {
    return m_permitValid && m_clock.elapsed() < m_permitExpiresAtMs
        && hasFreshRealInputs();
}

int SafetyController::permitRemainingMs() const {
    if (!m_permitValid) return 0;
    const qint64 remaining = m_permitExpiresAtMs - m_clock.elapsed();
    return remaining > 0 ? static_cast<int>(remaining) : 0;
}

bool SafetyController::acquireMotionOwnership(const QString &owner, const QString &operation) {
    const QString o = owner.trimmed();
    const QString op = operation.trimmed();
    if (o.isEmpty() || op.isEmpty() || o == QStringLiteral("demo")) {
        emit motionOwnershipRejected(QStringLiteral("OWNERSHIP_INVALID"),
                                     QStringLiteral("运动所有权缺少有效所有者或操作"));
        return false;
    }
    if (!m_motionOwner.isEmpty()) {
        emit motionOwnershipRejected(QStringLiteral("OWNERSHIP_BUSY"),
                                     QStringLiteral("运动操作所有权由 %1（%2）持有；冲突请求不排队，停止请求优先")
                                         .arg(m_motionOwner, m_motionOperation));
        return false;
    }
    m_motionOwner = o;
    m_motionOperation = op;
    emit motionOwnershipChanged();
    return true;
}

void SafetyController::releaseMotionOwnership(const QString &owner, const QString &reason) {
    Q_UNUSED(reason);
    const QString o = owner.trimmed();
    if (m_motionOwner.isEmpty() || m_motionOwner != o) return;
    m_motionOwner.clear();
    m_motionOperation.clear();
    emit motionOwnershipChanged();
}

bool SafetyController::motionOwnershipHeldBy(const QString &owner) const {
    return !m_motionOwner.isEmpty() && m_motionOwner == owner.trimmed();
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

QString SafetyController::communicationAlarmCode() const { return m_commAlarmCode; }
QString SafetyController::forceAlarmCode() const { return m_forceAlarmCode; }
QString SafetyController::estopAlarmCode() const { return m_estopAlarmCode; }

} // namespace sanding_ui
