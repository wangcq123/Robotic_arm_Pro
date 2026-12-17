/**
 * @file kuka_noncontact_qualification.cpp
 * @brief V1.21 非接触联调与验收记录实现（纯离线；不发送真实指令）。
 */
#include "sanding_ui/kuka_noncontact_qualification.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>

namespace sanding_ui {
namespace {
QVariantMap issue(const QString &code, const QString &field, const QString &message)
{
    return QVariantMap{{"code", code}, {"field", field}, {"message", message}};
}
QString digestOf(const QVariantMap &m)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(m).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
}

bool IntegrationDossier::validate(QVariantList *issues) const
{
    QVariantList local;
    if (robotModel.trimmed().isEmpty()) local.push_back(issue("DOSSIER_ROBOT_MISSING", "robotModel", QStringLiteral("缺少机器人型号")));
    const QStringList required{"control_cabinet", "options", "project_backup", "restore_evidence", "protocol_adaptation"};
    for (const QString &key : required) {
        bool found = false;
        for (const auto &item : items) {
            if (item.key != key) continue;
            found = true;
            if (!item.present || item.version.trimmed().isEmpty() || !item.reviewed || !item.passed)
                local.push_back(issue("DOSSIER_ITEM_INCOMPLETE", key, QStringLiteral("联调资料项 %1 缺失/版本缺失/未评审或未通过").arg(key)));
        }
        if (!found) local.push_back(issue("DOSSIER_ITEM_MISSING", key, QStringLiteral("缺少必需联调资料项：%1").arg(key)));
    }
    if (simulatedOnly) local.push_back(issue("DOSSIER_SIMULATED_ONLY", "simulatedOnly", QStringLiteral("模拟资料仅可用于离线演练，不能升级现场试验阶段")));
    if (!local.isEmpty()) { if (issues) issues->append(local); return false; }
    return true;
}
QVariantMap IntegrationDossier::toVariant() const
{
    QVariantList its;
    for (const auto &i : items) its.push_back(QVariantMap{{"key", i.key}, {"version", i.version}, {"present", i.present},
        {"reviewed", i.reviewed}, {"passed", i.passed}, {"reviewNote", i.reviewNote}});
    return QVariantMap{{"robotModel", robotModel}, {"simulatedOnly", simulatedOnly}, {"items", its}};
}
DossierValidationResult validateIntegrationDossier(const IntegrationDossier &dossier)
{
    DossierValidationResult r;
    dossier.validate(&r.issues);
    for (const QVariant &iv : r.issues) r.missingKeys << iv.toMap().value("field").toString();
    r.missingKeys.removeDuplicates();
    r.ok = r.issues.isEmpty();
    r.stageAdvanceAllowed = r.ok;
    return r;
}
QVariantMap DossierValidationResult::toVariant() const
{
    return QVariantMap{{"ok", ok}, {"stageAdvanceAllowed", stageAdvanceAllowed}, {"missingKeys", missingKeys}, {"issues", issues}};
}

ReadOnlyFeedbackResult verifyReadOnlyFeedback(const ReadOnlyFeedbackRequest &req)
{
    ReadOnlyFeedbackResult r;
    if (!req.readOnlyAuthorizationValid) r.issues.push_back(issue("READONLY_AUTH_MISSING", "authorization", QStringLiteral("缺少现场只读联调单独授权")));
    if (req.motionCommandAttempted) {
        r.motionCommandsSent = 0;
        r.issues.push_back(issue("READONLY_MOTION_FORBIDDEN", "motionCommand", QStringLiteral("只读联调期间禁止任何运动命令下发")));
    }
    const auto compare = [&](const QString &field, const QString &expected, const QString &actual) {
        if (expected != actual) {
            r.deviations << field;
            r.issues.push_back(issue("READONLY_DEVIATION", field, QStringLiteral("%1 偏差：期望 %2，实际 %3").arg(field, expected, actual)));
        }
    };
    compare("axisOrder", req.expectedAxisOrder, req.actualAxisOrder);
    compare("unit", req.expectedUnit, req.actualUnit);
    compare("coordinateFrame", req.expectedCoordinateFrame, req.actualCoordinateFrame);
    compare("flangeSource", req.expectedFlangeSource, req.actualFlangeSource);
    if (req.feedbackAgeMs < 0 || req.maxFeedbackAgeMs <= 0) r.issues.push_back(issue("READONLY_AGE_INVALID", "feedbackAgeMs", QStringLiteral("反馈年龄/上限非法")));
    else if (req.feedbackAgeMs > req.maxFeedbackAgeMs) {
        r.stale = true; r.staleBehaviorRecorded = true;
        r.issues.push_back(issue("READONLY_FEEDBACK_STALE", "feedbackAgeMs", QStringLiteral("反馈过期：年龄 %1 ms 超过 %2 ms，记录过期行为且不作为有效实时反馈").arg(req.feedbackAgeMs).arg(req.maxFeedbackAgeMs)));
    }
    r.feedbackUsable = r.stale == false && r.deviations.isEmpty() && !req.motionCommandAttempted;
    r.ok = r.issues.isEmpty() && r.feedbackUsable && req.readOnlyAuthorizationValid;
    return r;
}
QVariantMap ReadOnlyFeedbackResult::toVariant() const
{
    return QVariantMap{{"ok", ok}, {"feedbackUsable", feedbackUsable}, {"stale", stale},
        {"staleBehaviorRecorded", staleBehaviorRecorded}, {"motionCommandsSent", motionCommandsSent},
        {"deviations", deviations}, {"issues", issues}};
}

OwnershipStopResult verifyOwnershipStopEvidence(const OwnershipStopRequest &request)
{
    OwnershipStopResult r;
    if (request.scenarioId.trimmed().isEmpty() || request.events.empty()) {
        r.issues.push_back(issue("OWNERSHIP_EVIDENCE_MISSING", "events", QStringLiteral("缺少互斥/停止时序证据")));
        r.evidenceDigest = digestOf(QVariantMap{{"scenarioId", request.scenarioId}});
        return r;
    }
    if (!request.approvedStopMapKnown) r.issues.push_back(issue("STOP_MAP_UNKNOWN", "approvedStopMapKnown", QStringLiteral("停止确认映射未批准，保持锁定")));
    std::vector<OwnershipEvent> ev = request.events;
    std::stable_sort(ev.begin(), ev.end(), [](const OwnershipEvent &a, const OwnershipEvent &b) { return a.timeSec < b.timeSec; });
    QVariantList evList;
    double lastT = -1e18;
    bool stopPending = false, revokedSeen = false, resumeSeen = false, reconnectSeen = false, triggerSeen = false;
    for (const auto &e : ev) {
        if (!std::isfinite(e.timeSec) || e.timeSec < lastT - 1e-9) { r.issues.push_back(issue("OWNERSHIP_TIME_INVALID", "timeSec", QStringLiteral("时序证据时间非单调"))); break; }
        lastT = e.timeSec;
        evList.push_back(QVariantMap{{"timeSec", e.timeSec}, {"type", e.type}, {"channel", e.channel}});
        if (e.type == "revoke") { revokedSeen = true; r.permitRevoked = true; stopPending = true; }
        else if (e.type == "stop_request") { r.stopRequested = true; }
        else if (e.type == "stop_confirmed") { r.stopConfirmed = true; stopPending = false; }
        else if (e.type == "disconnect" || e.type == "focus_loss" || e.type == "exit" || e.type == "permit_expired" || e.type == "dual_channel_contention") {
            triggerSeen = true;
            if (e.type == "dual_channel_contention") r.dualContentionRejected = false;
        } else if (e.type == "conflict_rejected") {
            r.dualContentionRejected = true;
        } else if (e.type == "reconnect") { reconnectSeen = true; }
        else if (e.type == "resume_attempt" || e.type == "motion_command") {
            ++r.motionCommandsAfterRevoke;
            resumeSeen = true;
            r.issues.push_back(issue("OWNERSHIP_RESUME_FORBIDDEN", e.type, QStringLiteral("许可撤销/重连后不得自动续跑或发送运动命令")));
        } else if (e.type == "permit_granted") {
            // 新许可必须有显式授权事件；仅记录。
        } else if (!e.type.isEmpty()) {
            r.issues.push_back(issue("OWNERSHIP_EVENT_UNKNOWN", "type", QStringLiteral("未知时序事件：%1").arg(e.type)));
        }
    }
    if (!triggerSeen && !revokedSeen) r.issues.push_back(issue("OWNERSHIP_TRIGGER_MISSING", "events", QStringLiteral("缺少故障/失焦/退出/过期/竞争触发事件")));
    if (triggerSeen && !revokedSeen) r.issues.push_back(issue("OWNERSHIP_PERMIT_NOT_REVOKED", "revoke", QStringLiteral("触发后未撤销真实运动许可")));
    if (revokedSeen && !r.stopRequested) r.issues.push_back(issue("OWNERSHIP_STOP_NOT_REQUESTED", "stop_request", QStringLiteral("撤销许可后未请求停止")));
    // 检测双通道竞争是否被拒绝（存在 dual_channel_contention 或 conflict_rejected 时必须出现拒绝且无排队/运动）。
    bool contention = false;
    for (const auto &e : ev) if (e.type == "dual_channel_contention") contention = true;
    if (contention && !r.dualContentionRejected) r.issues.push_back(issue("OWNERSHIP_CONFLICT_NOT_REJECTED", "dual_channel_contention", QStringLiteral("双通道竞争未拒绝/被排队")));
    if (r.dualContentionRejected && r.motionCommandsAfterRevoke == 0) r.dualContentionRejected = true;
    r.locked = stopPending || !r.stopConfirmed || !request.approvedStopMapKnown;
    if (stopPending || !r.stopConfirmed) r.issues.push_back(issue("STOP_UNCONFIRMED_LOCKED", "stop_confirmed", QStringLiteral("停止未确认，保持锁定且不报告已停止")));
    r.reconnectNoResume = !reconnectSeen || !resumeSeen;
    r.ok = r.issues.isEmpty() && r.permitRevoked && r.stopRequested && r.stopConfirmed && !r.locked && r.reconnectNoResume;
    r.evidenceDigest = digestOf(QVariantMap{{"scenarioId", request.scenarioId}, {"events", evList}});
    return r;
}
QVariantMap OwnershipStopResult::toVariant() const
{
    return QVariantMap{{"ok", ok}, {"permitRevoked", permitRevoked}, {"stopRequested", stopRequested},
        {"stopConfirmed", stopConfirmed}, {"locked", locked}, {"reconnectNoResume", reconnectNoResume},
        {"dualContentionRejected", dualContentionRejected}, {"motionCommandsAfterRevoke", motionCommandsAfterRevoke},
        {"evidenceDigest", evidenceDigest}, {"issues", issues}};
}

CyclePerformanceResult evaluateCyclePerformance(const CyclePerformanceInput &in)
{
    CyclePerformanceResult r;
    if (in.profileId.trimmed().isEmpty() || !std::isfinite(in.approvedDurationSec) || in.approvedDurationSec <= 0.0 ||
        !std::isfinite(in.testedDurationSec) || in.testedDurationSec < in.approvedDurationSec - 1e-9) {
        r.reason = QStringLiteral("压力测试覆盖时长不足或档案缺失，缺数据不通过");
        return r;
    }
    if (in.sentCount <= 0 || in.latenciesMs.empty() || in.latenciesMs.size() > size_t(in.sentCount) + size_t(in.dropCount) ||
        in.lateCount < 0 || in.dropCount < 0 || in.lateCount + in.dropCount > in.sentCount) {
        r.reason = QStringLiteral("周期性能数据缺失或计数不一致，不通过");
        return r;
    }
    std::vector<double> lats;
    for (double v : in.latenciesMs) if (std::isfinite(v) && v >= 0.0) lats.push_back(v);
    if (lats.empty()) { r.reason = QStringLiteral("缺少有效回复时延样本，不通过"); return r; }
    std::sort(lats.begin(), lats.end());
    const auto quantile = [&](double q) {
        const size_t idx = std::min(lats.size() - 1, size_t(std::ceil(q * double(lats.size()))) - 1);
        return lats[idx];
    };
    r.sampleCount = int(lats.size()); r.dataSufficient = true;
    r.p95Ms = quantile(0.95); r.p99Ms = quantile(0.99); r.maximumMs = lats.back();
    r.lateRatio = double(in.lateCount) / double(in.sentCount);
    r.dropRatio = double(in.dropCount) / double(in.sentCount);
    const auto thresholdOk = [&](const QString &name, double value, double maxValue) {
        if (!std::isfinite(maxValue) || maxValue <= 0.0) { r.exceeded << name + QStringLiteral(":threshold_missing"); return false; }
        if (value > maxValue + 1e-12) { r.exceeded << QStringLiteral("%1:%2>%3").arg(name).arg(value, 0, 'f', 3).arg(maxValue, 0, 'f', 3); return false; }
        return true;
    };
    bool ok = true;
    ok = thresholdOk("p95", r.p95Ms, in.maxP95Ms) && ok;
    ok = thresholdOk("p99", r.p99Ms, in.maxP99Ms) && ok;
    ok = thresholdOk("max", r.maximumMs, in.maxLatencyMs) && ok;
    ok = thresholdOk("lateRatio", r.lateRatio, in.maxLateRatio) && ok;
    ok = thresholdOk("dropRatio", r.dropRatio, in.maxDropRatio) && ok;
    if (!ok) r.reason = QStringLiteral("周期性能指标缺阈值或超标：") + r.exceeded.join(QStringLiteral("; "));
    else r.reason = QStringLiteral("周期性能满足冻结阈值（压力测试时长 %1/%2 s）").arg(in.testedDurationSec).arg(in.approvedDurationSec);
    r.ok = ok;
    return r;
}
QVariantMap CyclePerformanceResult::toVariant() const
{
    return QVariantMap{{"ok", ok}, {"dataSufficient", dataSufficient}, {"sampleCount", sampleCount},
        {"p95Ms", p95Ms}, {"p99Ms", p99Ms}, {"maximumMs", maximumMs}, {"lateRatio", lateRatio},
        {"dropRatio", dropRatio}, {"exceeded", exceeded}, {"reason", reason}};
}

FieldTrialDecision restrictFieldTrial(const FieldTrialRequest &req)
{
    FieldTrialDecision d;
    if (req.trialId.trimmed().isEmpty()) d.missingReasons << QStringLiteral("缺少试验编号");
    if (!req.currentAuthorizationValid || req.authorizationId.trimmed().isEmpty())
        d.missingReasons << QStringLiteral("缺少当次有效现场试验授权");
    if (!req.spindleOffEvidencePresent || req.spindleOffEvidenceId.trimmed().isEmpty())
        d.missingReasons << QStringLiteral("缺少主轴关闭证据");
    if (!req.dedicatedNoncontactPreflightPassed || req.preflightDigest.trimmed().isEmpty())
        d.missingReasons << QStringLiteral("缺少专用无接触预检通过证据");
    if (req.preflightContainsContactSegments)
        d.missingReasons << QStringLiteral("预检包含接触段，不能用于专用无接触试验");
    if (!req.safetyPermitReady)
        d.missingReasons << QStringLiteral("真实安全许可/联锁未就绪");
    d.dispatchAllowed = d.missingReasons.isEmpty();
    d.hardwareValidated = false;
    for (const QString &m : d.missingReasons) d.issues.push_back(issue("FIELD_TRIAL_BLOCKED", "prerequisite", m));
    return d;
}
QVariantMap FieldTrialDecision::toVariant() const
{
    return QVariantMap{{"dispatchAllowed", dispatchAllowed}, {"missingReasons", missingReasons},
        {"issues", issues}, {"hardwareValidated", false}};
}

NoncontactQualificationRecord signNoncontactConclusion(const NoncontactConclusionRequest &req)
{
    NoncontactQualificationRecord r;
    r.qualificationId = req.qualificationId; r.operatorName = req.operatorName; r.date = req.date;
    r.scope = req.scope; r.conclusion = req.conclusionText; r.hardwareValidated = false;
    r.contactMachiningApproved = false; r.productionReleaseApproved = false;
    if (req.qualificationId.trimmed().isEmpty()) r.missingPrerequisites << QStringLiteral("缺少验收记录编号");
    if (req.robotModel.trimmed().isEmpty()) r.missingPrerequisites << QStringLiteral("缺少机器人型号");
    if (!req.dossierValid || req.dossierDigest.trimmed().isEmpty()) r.missingPrerequisites << QStringLiteral("联调资料未冻结或评审未通过");
    if (!req.readOnlyCheckPassed) r.missingPrerequisites << QStringLiteral("只读反馈核对未通过");
    if (!req.ownershipStopVerified) r.missingPrerequisites << QStringLiteral("互斥/停止时序证据未验证");
    if (!req.cyclePerformancePassed) r.missingPrerequisites << QStringLiteral("周期性能评估未通过");
    if (!req.fieldTrialRecordPresent || req.fieldTrialDigest.trimmed().isEmpty()) r.missingPrerequisites << QStringLiteral("缺少实际现场非接触试验记录");
    if (!req.fieldTrialPassed) r.missingPrerequisites << QStringLiteral("现场非接触试验未通过");
    if (req.operatorName.trimmed().isEmpty()) r.missingPrerequisites << QStringLiteral("缺少签署人员");
    if (req.date.trimmed().isEmpty()) r.missingPrerequisites << QStringLiteral("缺少签署日期");
    if (req.scope.trimmed().isEmpty()) r.missingPrerequisites << QStringLiteral("缺少试验范围");
    if (req.conclusionText.trimmed().isEmpty()) r.missingPrerequisites << QStringLiteral("缺少非接触结论说明");
    if (req.contactMachiningRequested) r.missingPrerequisites << QStringLiteral("非接触结论不能批准接触加工/主轴运行");
    r.signedOk = r.missingPrerequisites.isEmpty();
    if (r.signedOk) {
        r.recordDigest = digestOf(QVariantMap{{"qualificationId", req.qualificationId}, {"robotModel", req.robotModel},
            {"dossierDigest", req.dossierDigest}, {"fieldTrialDigest", req.fieldTrialDigest},
            {"operatorName", req.operatorName}, {"date", req.date}, {"scope", req.scope},
            {"conclusion", req.conclusionText}, {"hardwareValidated", false}, {"contactMachiningApproved", false}});
        r.productionReleaseApproved = false;
    }
    return r;
}
QVariantMap NoncontactQualificationRecord::toVariant() const
{
    return QVariantMap{{"signedOk", signedOk}, {"hardwareValidated", false}, {"contactMachiningApproved", false},
        {"productionReleaseApproved", false}, {"qualificationId", qualificationId}, {"operatorName", operatorName},
        {"date", date}, {"scope", scope}, {"conclusion", conclusion}, {"missingPrerequisites", missingPrerequisites},
        {"recordDigest", recordDigest}};
}

} // namespace sanding_ui
