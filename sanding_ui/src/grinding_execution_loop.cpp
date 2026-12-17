/**
 * @file grinding_execution_loop.cpp
 * @brief V1.22 力控、主轴与任务执行纯离线逻辑实现。
 */
#include "sanding_ui/grinding_execution_loop.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <limits>

namespace sanding_ui {
namespace {
bool finiteN(double v) { return std::isfinite(v); }
QVariantList wrenchList(const std::array<double, 6> &w)
{
    QVariantList l; for (double v : w) l.push_back(finiteN(v) ? QVariant(v) : QVariant()); return l;
}
QString digestOf(const QVariantMap &m)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(m).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
std::array<double, 6> nanWrench()
{
    std::array<double, 6> w; for (double &v : w) v = std::numeric_limits<double>::quiet_NaN(); return w;
}
}

QVariantMap ForceProcessResult::toVariant() const
{
    QVariantMap m{{"valid", valid}, {"rawReported", rawReported}, {"compensatedValid", compensatedValid},
        {"code", code}, {"reason", reason}, {"unit", unit}, {"ageMs", QVariant::fromValue<qlonglong>(ageMs)}};
    if (rawReported) m.insert("raw", wrenchList(raw));
    if (compensatedValid) m.insert("compensated", wrenchList(compensated));
    return m;
}

ForceProcessResult processForceFrame(const ForceSensorFrame &frame, const ForceCalibration &cal, qint64 nowMs, qint64 maxAgeMs)
{
    ForceProcessResult r; r.unit = frame.unit;
    auto fail = [&](const QString &code, const QString &reason) {
        r.valid = false; r.compensatedValid = false; r.code = code; r.reason = reason;
        r.compensated = nanWrench(); // 失效数据绝不以零力替代
        return r;
    };
    if (!frame.connected) return fail("FORCE_DISCONNECTED", QStringLiteral("力传感器断线，无有效六维载荷"));
    if (!frame.valid) return fail("FORCE_BAD_FRAME", QStringLiteral("力传感器坏帧/非法数据"));
    for (double v : frame.wrench) if (!finiteN(v)) { r.raw = frame.wrench; r.rawReported = true; return fail("FORCE_BAD_FRAME", QStringLiteral("六维载荷包含非有限值")); }
    r.raw = frame.wrench; r.rawReported = true;
    if (frame.unit != cal.unit || frame.unit.isEmpty()) return fail("FORCE_UNIT_INVALID", QStringLiteral("力传感器单位缺失或与补偿校准不匹配"));
    if (nowMs < frame.timestampMs || maxAgeMs <= 0) return fail("FORCE_TIME_INVALID", QStringLiteral("力反馈时间戳/时效上限非法"));
    r.ageMs = nowMs - frame.timestampMs;
    if (r.ageMs > maxAgeMs) return fail("FORCE_STALE", QStringLiteral("力反馈过期：年龄 %1 ms 超过 %2 ms").arg(r.ageMs).arg(maxAgeMs));
    for (int i = 0; i < 9; ++i) if (!finiteN(cal.toolToBaseRotation[size_t(i)])) return fail("FORCE_CALIBRATION_INVALID", QStringLiteral("补偿旋转非法"));
    std::array<double, 3> tcpForce{{frame.wrench[0]-cal.zero[0], frame.wrench[1]-cal.zero[1], frame.wrench[2]-cal.zero[2]}};
    std::array<double, 3> tcpTorque{{frame.wrench[3]-cal.zero[3], frame.wrench[4]-cal.zero[4], frame.wrench[5]-cal.zero[5]}};
    const auto rotate = [&](const std::array<double, 3> &v) {
        std::array<double, 3> out{{0,0,0}};
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) out[size_t(i)] += cal.toolToBaseRotation[size_t(i*3+j)] * v[size_t(j)];
        return out;
    };
    const auto fb = rotate(tcpForce), tb = rotate(tcpTorque);
    for (int i = 0; i < 3; ++i) { r.compensated[size_t(i)] = fb[size_t(i)] - cal.gravityBase[size_t(i)]; r.compensated[size_t(i)+3] = tb[size_t(i)] - cal.gravityBase[size_t(i)+3]; }
    for (double v : r.compensated) if (!finiteN(v)) return fail("FORCE_CALIBRATION_INVALID", QStringLiteral("力补偿结果非有限"));
    r.compensatedValid = true; r.valid = true; r.code = "FORCE_OK"; r.reason = QStringLiteral("六维载荷有效并完成零点/重力/坐标补偿");
    return r;
}

QVariantMap ForceControlDecision::toVariant() const
{
    return QVariantMap{{"ok", ok}, {"stopTriggered", stopTriggered}, {"locked", locked}, {"code", code},
        {"reason", reason}, {"trackingErrorN", trackingErrorN}};
}
ForceControlDecision evaluateForceControl(const ForceControlState &s, const ForceControlEnvelope &e)
{
    ForceControlDecision d;
    if (!finiteN(s.measuredForceN) || !finiteN(s.compensation)) {
        d.code = "FORCE_CONTROL_FEEDBACK_INVALID"; d.reason = QStringLiteral("力控反馈/补偿量非有限，触发停止并锁定"); d.stopTriggered = true; d.locked = true; return d;
    }
    d.trackingErrorN = s.measuredForceN - e.targetForceN;
    QString code, reason;
    bool stop = false;
    if (!s.feedbackValid) { code = "FORCE_FEEDBACK_INVALID"; reason = QStringLiteral("力反馈无效，不能保持力控"); stop = true; }
    else if (!s.contactDetected) { code = "LOSS_OF_CONTACT"; reason = QStringLiteral("失触：未检测到有效接触"); stop = true; }
    else if (s.measuredForceN > e.maxForceN + 1e-9) { code = "OVERFORCE"; reason = QStringLiteral("超力：%1 N 超过最大 %2 N").arg(s.measuredForceN, 0, 'f', 2).arg(e.maxForceN, 0, 'f', 2); stop = true; }
    else if (s.measuredForceN < e.minContactForceN - 1e-9) { code = "LOSS_OF_CONTACT"; reason = QStringLiteral("接触力低于最小有效值 %1 N").arg(e.minContactForceN, 0, 'f', 2); stop = true; }
    else if (s.compensationUnit != e.compensationUnit) { code = "COMPENSATION_UNIT_INVALID"; reason = QStringLiteral("补偿单位与已验证包络不一致"); stop = true; }
    else if (s.compensation < e.minCompensation - 1e-9 || s.compensation > e.maxCompensation + 1e-9) { code = "COMPENSATION_OUT_OF_RANGE"; reason = QStringLiteral("补偿量 %1 超出已验证包络 [%2,%3]").arg(s.compensation, 0, 'f', 3).arg(e.minCompensation, 0, 'f', 3).arg(e.maxCompensation, 0, 'f', 3); stop = true; }
    else if (std::abs(d.trackingErrorN) > e.maxTrackingErrorN + 1e-9) { code = "TRACKING_ERROR"; reason = QStringLiteral("力跟踪偏差 %1 N 超过容差 %2 N").arg(d.trackingErrorN, 0, 'f', 2).arg(e.maxTrackingErrorN, 0, 'f', 2); stop = true; }
    if (!stop && !e.approvedStopStrategy) {
        d.ok = false; d.locked = true; d.code = "STOP_STRATEGY_UNAPPROVED";
        d.reason = QStringLiteral("缺少已批准停止策略，不能放行力控包络"); return d;
    }
    if (stop) {
        d.ok = false; d.locked = true; d.stopTriggered = true;
        if (!e.approvedStopStrategy) { d.code = "STOP_STRATEGY_UNAPPROVED"; d.reason = reason + QStringLiteral("；且停止策略未批准，保持锁定"); }
        else { d.code = code; d.reason = reason + QStringLiteral("；触发批准停止策略 ") + e.stopStrategyId; }
        return d;
    }
    if (!e.approvedStopStrategy) {
        d.ok = false; d.locked = true; d.code = "STOP_STRATEGY_UNAPPROVED"; d.reason = QStringLiteral("停止策略未批准，不能运行力控"); return d;
    }
    d.ok = true; d.code = "FORCE_CONTROL_OK"; d.reason = QStringLiteral("接触有效，跟踪偏差与补偿在已验证包络内");
    return d;
}

QVariantMap SpindleCheckResult::toVariant() const
{
    return QVariantMap{{"contactEntryAllowed", contactEntryAllowed}, {"feedbackFresh", feedbackFresh},
        {"alarm", alarm}, {"differenceRpm", differenceRpm}, {"code", code}, {"reason", reason}};
}
SpindleCheckResult checkSpindleForContact(const SpindleFeedback &f, double toleranceRpm)
{
    SpindleCheckResult r;
    if (!finiteN(toleranceRpm) || toleranceRpm < 0.0) { r.code = "SPINDLE_TOLERANCE_INVALID"; r.reason = QStringLiteral("主轴转速容差非法"); return r; }
    if (f.unit != "rpm") { r.code = "SPINDLE_UNIT_INVALID"; r.reason = QStringLiteral("主轴反馈单位必须为 rpm"); return r; }
    if (!f.valid) { r.code = "SPINDLE_FEEDBACK_INVALID"; r.reason = QStringLiteral("主轴反馈无效，禁止进入接触段"); return r; }
    if (!finiteN(f.requestedRpm) || f.requestedRpm <= 0.0 || !finiteN(f.actualRpm) || !finiteN(f.timestampMs) || !finiteN(f.nowMs)) {
        r.code = "SPINDLE_SPEED_INVALID"; r.reason = QStringLiteral("主轴目标/实际转速非法，禁止进入接触段"); return r;
    }
    r.differenceRpm = f.actualRpm - f.requestedRpm;
    r.feedbackFresh = f.maxAgeMs > 0 && f.nowMs >= f.timestampMs && (f.nowMs - f.timestampMs) <= f.maxAgeMs;
    r.alarm = f.driveAlarm;
    if (f.driveAlarm) { r.code = "SPINDLE_DRIVE_ALARM"; r.reason = QStringLiteral("主轴驱动报警，禁止进入接触段"); return r; }
    if (!r.feedbackFresh) { r.code = "SPINDLE_FEEDBACK_STALE"; r.reason = QStringLiteral("主轴反馈过期/时间非法，禁止进入接触段"); return r; }
    if (std::abs(r.differenceRpm) > toleranceRpm + 1e-9) {
        r.code = "SPINDLE_SPEED_NOT_REACHED";
        r.reason = QStringLiteral("实际转速 %1 rpm 未达到目标 %2 rpm（差值 %3 rpm，容差 %4）").arg(f.actualRpm, 0, 'f', 1).arg(f.requestedRpm, 0, 'f', 1).arg(r.differenceRpm, 0, 'f', 1).arg(toleranceRpm, 0, 'f', 1);
        return r;
    }
    r.contactEntryAllowed = true; r.code = "SPINDLE_OK";
    r.reason = QStringLiteral("主轴反馈新鲜且达到目标转速"); return r;
}

bool requestRealStart(const RealPermitInputs &inputs, RealPermitState &state, QStringList *reasons)
{
    QStringList missing;
    const std::pair<const char *, const SafetyInput *> items[] = {
        {"estop", &inputs.estop}, {"door", &inputs.door}, {"clamp", &inputs.clamp}, {"comm", &inputs.comm},
        {"force", &inputs.force}, {"tool", &inputs.tool}, {"spindle", &inputs.spindle}
    };
    for (const auto &it : items) {
        if (!it.second->known) missing << QString::fromLatin1(it.first) + QStringLiteral(":unknown");
        else if (!it.second->ok) missing << QString::fromLatin1(it.first) + QStringLiteral(":not_ready");
    }
    if (!inputs.preflightPassed) missing << QStringLiteral("preflight:not_passed");
    if (!missing.isEmpty() || state.fault) {
        if (state.fault) missing << QStringLiteral("fault_requires_reset");
        state.permitActive = false; state.running = false;
        if (reasons) *reasons = missing;
        return false;
    }
    state.permitActive = true; state.running = true; state.stopRequired = false;
    if (reasons) reasons->clear();
    return true;
}
bool validateRealRunning(const RealPermitInputs &inputs, RealPermitState &state, QStringList *reasons)
{
    if (!state.running) { if (reasons) *reasons = QStringList{QStringLiteral("not_running")}; return false; }
    QStringList missing;
    const std::pair<const char *, const SafetyInput *> items[] = {
        {"estop", &inputs.estop}, {"door", &inputs.door}, {"clamp", &inputs.clamp}, {"comm", &inputs.comm},
        {"force", &inputs.force}, {"tool", &inputs.tool}, {"spindle", &inputs.spindle}
    };
    for (const auto &it : items) {
        if (!it.second->known) missing << QString::fromLatin1(it.first) + QStringLiteral(":unknown");
        else if (!it.second->ok) missing << QString::fromLatin1(it.first) + QStringLiteral(":not_ready");
    }
    if (!inputs.preflightPassed) missing << QStringLiteral("preflight:not_passed");
    if (!missing.isEmpty()) {
        state.permitActive = false; state.fault = true; state.stopRequired = true; state.running = false;
        state.faultReason = QStringLiteral("运行中必需条件失效/未知：") + missing.join(QStringLiteral("、"));
        if (reasons) *reasons = missing;
        return false;
    }
    if (reasons) reasons->clear();
    return true;
}
void resetRealPermit(RealPermitState &state)
{
    state.fault = false; state.stopRequired = false; state.permitActive = false; state.running = false; state.faultReason.clear();
}

JobProgressState initializeJobProgress(const QString &jobId, const std::vector<JobOperation> &operations)
{
    JobProgressState s; s.jobId = jobId; s.operations = operations; s.currentIndex = 0; s.currentAccepted = false; return s;
}
JobProgressUpdate applyJobFeedback(const JobProgressState &state, const JobOperationFeedback &fb)
{
    JobProgressUpdate up; up.state = state;
    auto ignore = [&](const QString &code, const QString &reason) { up.accepted = false; up.advanced = false; up.ignored = true; up.code = code; up.reason = reason; up.state.ignored << code; return up; };
    if (fb.jobId != state.jobId) return ignore("WRONG_JOB", QStringLiteral("反馈任务号与当前任务不匹配"));
    if (state.currentIndex >= state.operations.size()) return ignore("JOB_ALREADY_COMPLETE", QStringLiteral("任务已完成，无当前操作"));
    const auto &cur = state.operations[state.currentIndex];
    if (fb.operationId != cur.operationId || fb.segmentIndex != cur.segmentIndex)
        return ignore("OUT_OF_ORDER", QStringLiteral("反馈操作/段号与当前待执行操作不匹配：期望 %1/%2").arg(cur.operationId).arg(cur.segmentIndex));
    if (fb.type == "accept") {
        if (up.state.currentAccepted) return ignore("REPEAT_ACCEPT", QStringLiteral("重复接受反馈不推进"));
        up.state.currentAccepted = true; up.accepted = true; up.code = "ACCEPTED"; up.reason = QStringLiteral("当前操作已接受"); return up;
    }
    if (fb.type == "repeat") return ignore("REPEAT_FEEDBACK", QStringLiteral("重复反馈忽略"));
    if (fb.type == "out_of_order") return ignore("OUT_OF_ORDER", QStringLiteral("错序反馈不推进当前操作"));
    if (fb.type == "reject") return ignore("OPERATION_REJECTED", QStringLiteral("机器人拒绝当前操作，不推进"));
    if (fb.type == "complete") {
        if (!fb.hasCompletionEvidence) return ignore("COMPLETION_EVIDENCE_MISSING", QStringLiteral("缺少当前操作完成证据，不推进"));
        QVariantMap done{{"operationId", fb.operationId}, {"segmentIndex", fb.segmentIndex}, {"processData", fb.processData}};
        up.state.completed.push_back(done);
        up.state.currentIndex += 1; up.state.currentAccepted = false;
        up.accepted = true; up.advanced = true; up.code = "ADVANCED";
        up.reason = QStringLiteral("匹配当前操作完成证据，已推进并记录实际段号 %1").arg(fb.segmentIndex);
        return up;
    }
    return ignore("FEEDBACK_TYPE_UNKNOWN", QStringLiteral("未知反馈类型"));
}
QVariantMap JobProgressUpdate::toVariant() const
{
    return QVariantMap{{"accepted", accepted}, {"advanced", advanced}, {"ignored", ignored}, {"code", code},
        {"reason", reason}, {"jobId", state.jobId}, {"currentIndex", int(state.currentIndex)},
        {"completedCount", int(state.completed.size())}, {"completed", QVariantList(state.completed.begin(), state.completed.end())}};
}

QVariantMap RecoveryDecision::toVariant() const
{
    return QVariantMap{{"canContinue", canContinue}, {"autoResumed", autoResumed}, {"requiresWorkpieceCheck", requiresWorkpieceCheck},
        {"requiresRePreflight", requiresRePreflight}, {"requiresNewAuthorization", requiresNewAuthorization},
        {"differences", differences}, {"code", code}, {"reason", reason}};
}
RecoveryDecision recoverExecutionAfterInterruption(const ExecutionCheckpoint &cp, const DeviceRestartReport &r)
{
    RecoveryDecision d; d.autoResumed = false;
    if (r.deviceReportedSegmentIndex != cp.lastConfirmedSegmentIndex ||
        (r.deviceState != QStringLiteral("RUNNING") && r.deviceState != QStringLiteral("STOPPED")))
        d.differences << QStringLiteral("最后确认段 %1 vs 设备报告段 %2（状态 %3）").arg(cp.lastConfirmedSegmentIndex).arg(r.deviceReportedSegmentIndex).arg(r.deviceState);
    QStringList missing;
    if (!cp.stopConfirmed) missing << QStringLiteral("停止未确认（保持锁定，需人工核对）");
    if (!r.actualStateChecked) missing << QStringLiteral("未核对设备实际状态");
    if (!r.workpieceVerified) missing << QStringLiteral("未核对工件状态");
    if (!r.rePreflightPassed || r.rePreflightDigest.isEmpty() || r.rePreflightDigest != cp.preflightDigest)
        missing << QStringLiteral("未重新预检或预检版本不一致");
    if (!r.newAuthorizationValid) missing << QStringLiteral("缺少新的当次授权");
    if (!missing.isEmpty()) {
        d.canContinue = false; d.code = "RECOVERY_BLOCKED"; d.reason = QStringLiteral("中断恢复阻断：") + missing.join(QStringLiteral("、"));
        return d;
    }
    d.canContinue = true; d.code = "RECOVERY_REQUIRES_EXPLICIT_RESUME";
    d.reason = QStringLiteral("前置核对/重新预检/授权齐备，需人工显式确认继续；不自动续跑");
    return d;
}

QVariantMap ContactAcceptanceRecord::toVariant() const
{
    return QVariantMap{{"signedOk", signedOk}, {"passed", passed}, {"productionReady", productionReady},
        {"hardwareValidated", hardwareValidated}, {"scope", scope}, {"failureReason", failureReason},
        {"missingEvidence", missingEvidence}, {"recordDigest", recordDigest}};
}
ContactAcceptanceRecord signContactAcceptance(const ContactAcceptanceRequest &req)
{
    ContactAcceptanceRecord r; r.scope = req.scope; r.hardwareValidated = false;
    if (!req.noncontactRecordValid || req.noncontactRecordDigest.trimmed().isEmpty())
        r.missingEvidence << QStringLiteral("缺少有效非接触验收记录");
    if (!req.currentAuthorizationValid || req.authorizationId.trimmed().isEmpty())
        r.missingEvidence << QStringLiteral("缺少当次有效接触试验授权");
    if (!req.contactTrialEvidencePresent || req.contactTrialDigest.trimmed().isEmpty())
        r.missingEvidence << QStringLiteral("缺少接触试验证据");
    if (!req.abnormalStopEvidencePresent)
        r.missingEvidence << QStringLiteral("缺少异常停止证据记录");
    if (req.reviewer.trimmed().isEmpty()) r.missingEvidence << QStringLiteral("缺少验收人员");
    if (req.date.trimmed().isEmpty()) r.missingEvidence << QStringLiteral("缺少验收日期");
    if (req.scope.trimmed().isEmpty()) r.missingEvidence << QStringLiteral("缺少通过范围/适用边界");
    if (!finiteN(req.trackingErrorMm) || !finiteN(req.maxTrackingErrorMm) || req.maxTrackingErrorMm <= 0.0)
        r.missingEvidence << QStringLiteral("跟踪误差数据或阈值缺失/非法");
    if (!r.missingEvidence.isEmpty()) {
        r.signedOk = false; r.passed = false; r.productionReady = false;
        r.failureReason = QStringLiteral("证据不完整，不能标为生产可用：") + r.missingEvidence.join(QStringLiteral("、"));
        return r;
    }
    r.signedOk = true;
    if (req.trackingErrorMm > req.maxTrackingErrorMm + 1e-9) {
        r.passed = false; r.productionReady = false;
        r.failureReason = QStringLiteral("跟踪误差 %1 mm 超过阈值 %2 mm，独立记录为未通过").arg(req.trackingErrorMm, 0, 'f', 3).arg(req.maxTrackingErrorMm, 0, 'f', 3);
    } else if (!req.abnormalStopEvents.isEmpty()) {
        r.passed = false; r.productionReady = false;
        r.failureReason = QStringLiteral("存在异常停止事件：") + req.abnormalStopEvents.join(QStringLiteral("、"));
    } else {
        r.passed = true; r.productionReady = true; r.failureReason.clear();
    }
    r.recordDigest = digestOf(QVariantMap{{"noncontactRecordDigest", req.noncontactRecordDigest},
        {"authorizationId", req.authorizationId}, {"contactTrialDigest", req.contactTrialDigest},
        {"trackingErrorMm", req.trackingErrorMm}, {"maxTrackingErrorMm", req.maxTrackingErrorMm},
        {"reviewer", req.reviewer}, {"date", req.date}, {"scope", req.scope},
        {"passed", r.passed}, {"productionReady", r.productionReady}, {"hardwareValidated", false}});
    return r;
}

} // namespace sanding_ui
