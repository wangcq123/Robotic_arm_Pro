#include "sanding_ui/engineering_support.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <cmath>
#include <limits>

namespace sanding_ui {
namespace {
bool finiteN(double v){return std::isfinite(v);} 
QVariantMap issueMap(const QString &field,const QString &code,const QString &msg){return QVariantMap{{"field",field},{"code",code},{"message",msg}};}
QString digestOf(const QVariantMap &m){return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(m).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());}
}

QVariantMap EngineeringProfile::toVariant() const
{
    return QVariantMap{{"robotModel",robotModel},{"controlCabinetVersion",controlCabinetVersion},{"authorizationId",authorizationId},
        {"backupDigest",backupDigest},{"restoreEvidenceDigest",restoreEvidenceDigest},{"externalAxesConfig",externalAxesConfig},
        {"protocolProfileId",protocolProfileId},{"optionList",optionList},{"restoreVerified",restoreVerified},{"simulatedOnly",simulatedOnly}};
}
EngineeringHandoffResult validateEngineeringProfile(const EngineeringProfile &p)
{
    EngineeringHandoffResult r;
    const std::pair<const char *,const QString *> fields[]={{"robotModel",&p.robotModel},{"controlCabinetVersion",&p.controlCabinetVersion},
        {"authorizationId",&p.authorizationId},{"backupDigest",&p.backupDigest},{"restoreEvidenceDigest",&p.restoreEvidenceDigest},
        {"externalAxesConfig",&p.externalAxesConfig},{"protocolProfileId",&p.protocolProfileId},{"optionList",&p.optionList}};
    for(const auto &f:fields) if(f.second->trimmed().isEmpty()){
        r.issues<<issueMap(QString::fromLatin1(f.first),"ENGINEERING_FIELD_MISSING",QStringLiteral("缺少工程适配资料：%1").arg(QString::fromLatin1(f.first)));
        r.missingFields<<QString::fromLatin1(f.first);
    }
    if(!p.restoreVerified){ r.issues<<issueMap("restoreVerified","ENGINEERING_RESTORE_UNVERIFIED",QStringLiteral("工程备份恢复未验证")); r.missingFields<<"restoreVerified"; }
    if(p.simulatedOnly){ r.simulatedRejected=true; r.issues<<issueMap("simulatedOnly","ENGINEERING_SIMULATED_NOT_ALLOWED",QStringLiteral("模拟档案不得替代真实现场适配档案")); r.missingFields<<"simulatedOnly"; }
    r.ok=r.issues.isEmpty();
    return r;
}
QVariantMap EngineeringHandoffResult::toVariant() const
{
    return QVariantMap{{"ok",ok},{"simulatedRejected",simulatedRejected},{"issues",issues},{"missingFields",missingFields}};
}
ReadOnlyCompareResult compareProtocolFeedback(const ReadOnlyProtocolCompare &in)
{
    ReadOnlyCompareResult r; r.authorized=in.authorized;
    if(!in.authorized) r.issues<<issueMap("authorization","READONLY_AUTH_MISSING",QStringLiteral("缺少单独只读联调授权"));
    if(in.motionCommandAttempted){ r.issues<<issueMap("motion","READONLY_MOTION_FORBIDDEN",QStringLiteral("只读核对期间禁止下发运动命令")); }
    const auto cmp=[&](const QString &field,const QString &a,const QString &b){ if(a!=b){ r.deviations<<field; r.issues<<issueMap(field,"READONLY_DEVIATION",QStringLiteral("%1 差异：%2 vs %3").arg(field,a,b)); } };
    cmp("unit",in.unitA,in.unitB); cmp("direction",in.directionA,in.directionB); cmp("source",in.sourceA,in.sourceB);
    if(!finiteN(in.maxAgeMs)||in.maxAgeMs<=0||in.ageMsA<0||in.ageMsB<0) r.issues<<issueMap("ageMs","READONLY_AGE_INVALID",QStringLiteral("反馈年龄/阈值非法"));
    else {
        if(in.ageMsA>in.maxAgeMs){ r.deviations<<"ageA"; r.issues<<issueMap("ageMsA","READONLY_FEEDBACK_STALE",QStringLiteral("协议A反馈过期：%1 ms").arg(in.ageMsA)); }
        if(in.ageMsB>in.maxAgeMs){ r.deviations<<"ageB"; r.issues<<issueMap("ageMsB","READONLY_FEEDBACK_STALE",QStringLiteral("协议B反馈过期：%1 ms").arg(in.ageMsB)); }
    }
    r.motionCommandsSent=0;
    r.ok=in.authorized && !in.motionCommandAttempted && r.deviations.isEmpty() && r.issues.isEmpty();
    return r;
}
QVariantMap ReadOnlyCompareResult::toVariant() const
{
    return QVariantMap{{"ok",ok},{"authorized",authorized},{"motionCommandsSent",motionCommandsSent},{"deviations",deviations},{"issues",issues}};
}
ToolTransactionGateResult evaluateToolTransactionGate(const ToolTransactionGate &s)
{
    ToolTransactionGateResult r;
    r.toolUnknown = s.writeAccepted && !s.readbackMatched;
    if(r.toolUnknown){
        r.motionPrepAllowed=false; r.code="TOOL_STATE_UNKNOWN";
        r.reason=QStringLiteral("已接受工具写入但读回不一致，工具保持未知，禁止运动准备");
        return r;
    }
    if(s.motionPrepRequested && !(s.writeAccepted ? (s.readbackMatched && s.explicitRecovery && s.rePrepared) : true)){
        r.motionPrepAllowed=false; r.code="TOOL_REPREPARATION_REQUIRED";
        r.reason=QStringLiteral("需显式恢复读回并重新准备后才可评估运动准备"); return r;
    }
    if(s.writeAccepted && s.readbackMatched && s.explicitRecovery && s.rePrepared && s.motionPrepRequested){
        r.motionPrepAllowed=true; r.code="TOOL_REVERIFIED"; r.reason=QStringLiteral("工具已显式读回恢复并重新准备，可重新评估"); return r;
    }
    r.toolUnknown=false; r.motionPrepAllowed=false; r.code="TOOL_AWAITING_REQUEST";
    r.reason=QStringLiteral("工具状态已知，等待运动准备请求或恢复步骤"); return r;
}
QVariantMap ToolTransactionGateResult::toVariant() const
{
    return QVariantMap{{"toolUnknown",toolUnknown},{"motionPrepAllowed",motionPrepAllowed},{"code",code},{"reason",reason}};
}

void ForceDriverSession::beginSession(const QString &id,const QString &sourceName,const QString &unitName,bool connectedFlag)
{
    sessionId=id; source=sourceName; unit=unitName; connected=connectedFlag; lastTimestampMs=-1;
    compensationApplied=false; acceptedSamples=0; lastCode.clear(); lastReason.clear(); lastAvailable=false; lastPermitRevoked=true;
    expectedCompensated.clear(); lastResiduals={{0,0,0,0,0,0}};
}
QVariantMap ForceDriverSession::ingest(const ForceSensorFrame &frame,const ForceCalibration &cal,qint64 nowMs,const QString &sessionIdTag,bool applyCompensation)
{
    auto fail=[&](const QString &code,const QString &reason,bool revoke){
        lastCode=code; lastReason=reason; lastAvailable=false; lastPermitRevoked=revoke;
        return QVariantMap{{"accepted",false},{"available",false},{"code",code},{"reason",reason},{"permitRevoked",revoke}};
    };
    if(sessionIdTag!=sessionId) return fail("FORCE_STALE_SESSION",QStringLiteral("旧会话/迟到样本不进入当前会话"),false);
    if(!connected) return fail("FORCE_DISCONNECTED",QStringLiteral("力传感器断开，状态不可用"),true);
    if(!frame.connected||!frame.valid) return fail("FORCE_FAKE_CONNECTION",QStringLiteral("连接失败/坏帧，不可产生有效零力"),true);
    if(!finiteN(nowMs)||frame.timestampMs<=lastTimestampMs||frame.timestampMs>nowMs)
        return fail("FORCE_NON_MONOTONIC",QStringLiteral("反馈时间戳非单调/来自旧样本，拒绝"),true);
    if(calibrationAgeMs>maxCalibrationAgeMs||calibrationAgeMs<0)
        return fail("FORCE_CALIBRATION_STALE",QStringLiteral("力标定已过期，拒绝补偿"),true);
    if(applyCompensation && compensationApplied)
        return fail("FORCE_DOUBLE_COMPENSATION",QStringLiteral("已补偿数据禁止重复补偿"),true);
    const auto p=processForceFrame(frame,cal,nowMs,maxAgeMs);
    if(!p.valid){ return fail(p.code,p.reason,true); }
    lastTimestampMs=frame.timestampMs; ++acceptedSamples;
    for(int i=0;i<6;++i) lastResiduals[size_t(i)]=0.0;
    if(!expectedCompensated.empty()){
        if(int(expectedCompensated.size())!=6) return fail("FORCE_EXPECTED_INVALID",QStringLiteral("期望补偿向量长度非法"),true);
        for(int i=0;i<6;++i){ lastResiduals[size_t(i)]=p.compensated[size_t(i)]-expectedCompensated[size_t(i)]; if(std::abs(lastResiduals[size_t(i)])>residualTolerance) return fail("FORCE_RESIDUAL_EXCEEDED",QStringLiteral("力补偿残差超过容差（分量 %1）").arg(i),true); }
    }
    if(applyCompensation) compensationApplied=true;
    lastCode="FORCE_OK"; lastReason=QStringLiteral("有效六维力反馈已补偿"); lastAvailable=true; lastPermitRevoked=false;
    return QVariantMap{{"accepted",true},{"available",true},{"code",lastCode},{"reason",lastReason},{"permitRevoked",false},
        {"raw",QVariantList{p.raw[0],p.raw[1],p.raw[2],p.raw[3],p.raw[4],p.raw[5]}},
        {"compensated",QVariantList{p.compensated[0],p.compensated[1],p.compensated[2],p.compensated[3],p.compensated[4],p.compensated[5]}},
        {"ageMs",QVariant::fromValue<qlonglong>(p.ageMs)},
        {"residuals",QVariantList{lastResiduals[0],lastResiduals[1],lastResiduals[2],lastResiduals[3],lastResiduals[4],lastResiduals[5]}}};
}
QVariantMap ForceDriverSession::disconnect()
{
    connected=false; lastAvailable=false; lastPermitRevoked=true; lastCode="FORCE_DISCONNECTED"; lastReason=QStringLiteral("设备已断开，不自动重启");
    return QVariantMap{{"connected",false},{"available",false},{"autoRestarted",false},{"permitRevoked",true},{"code",lastCode},{"reason",lastReason}};
}

void SpindleDriverSession::beginSession(const QString &id,const QString &sourceName)
{
    sessionId=id; source=sourceName; connected=true; commandAccepted=false; requestedRpm=0.0; actualRpm=0.0;
    faultCode.clear(); faultReason.clear(); contactBlocked=true; lastTimestampMs=-1;
}
QVariantMap SpindleDriverSession::requestSpeed(double rpm,const QString &sessionIdTag)
{
    if(sessionIdTag!=sessionId||!connected) return QVariantMap{{"ok",false},{"accepted",false},{"contactBlocked",true},{"reason",QStringLiteral("主轴会话无效或未连接")}};
    if(!finiteN(rpm)||rpm<0.0||rpm>60000.0) return QVariantMap{{"ok",false},{"accepted",false},{"contactBlocked",true},{"reason",QStringLiteral("转速命令非法")}};
    requestedRpm=rpm; commandAccepted=true; actualRpm=0.0; contactBlocked=true; faultCode.clear(); faultReason.clear();
    return QVariantMap{{"ok",true},{"accepted",true},{"requestedRpm",requestedRpm},{"actualRpm",actualRpm},{"contactBlocked",true}};
}
QVariantMap SpindleDriverSession::ingestFeedback(const SpindleFeedback &f,const QString &sessionIdTag,double toleranceRpm)
{
    if(sessionIdTag!=sessionId) return QVariantMap{{"accepted",false},{"contactBlocked",true},{"code","SPINDLE_STALE_SESSION"},{"reason",QStringLiteral("旧主轴会话反馈不进入当前会话")}};
    if(!connected) return QVariantMap{{"accepted",false},{"contactBlocked",true},{"code","SPINDLE_DISCONNECTED"},{"reason",QStringLiteral("主轴驱动断开")}};
    if(f.timestampMs<=lastTimestampMs) return QVariantMap{{"accepted",false},{"contactBlocked",true},{"code","SPINDLE_NON_MONOTONIC"},{"reason",QStringLiteral("主轴反馈时间戳非单调")}};
    lastTimestampMs=f.timestampMs; actualRpm=f.actualRpm;
    SpindleFeedback check=f; check.requestedRpm=requestedRpm; check.unit=f.unit;
    const SpindleCheckResult r=checkSpindleForContact(check,toleranceRpm);
    contactBlocked=!r.contactEntryAllowed;
    if(!r.contactEntryAllowed){ faultCode=r.code; faultReason=r.reason; }
    else { faultCode.clear(); faultReason.clear(); }
    return QVariantMap{{"accepted",true},{"contactBlocked",contactBlocked},{"contactEntryAllowed",r.contactEntryAllowed},
        {"requestedRpm",requestedRpm},{"actualRpm",actualRpm},{"differenceRpm",r.differenceRpm},{"code",r.code},{"reason",r.reason}};
}
QVariantMap SpindleDriverSession::disconnect()
{
    connected=false; commandAccepted=false; contactBlocked=true; faultCode="SPINDLE_DISCONNECTED"; faultReason=QStringLiteral("主轴驱动断开，不自动重启");
    return QVariantMap{{"connected",false},{"autoRestarted",false},{"contactBlocked",true},{"faultCode",faultCode},{"faultReason",faultReason}};
}

QVariantMap SupervisedExecutionState::toVariant() const
{
    return QVariantMap{{"jobId",jobId},{"taskId",taskId},{"preflightDigest",preflightDigest},{"running",running},{"permitActive",permitActive},
        {"locked",locked},{"stopRequested",stopRequested},{"stopConfirmed",stopConfirmed},{"autoResent",false},{"lastAnomaly",lastAnomaly},
        {"currentIndex",int(progress.currentIndex)},{"completedCount",int(progress.completed.size())},
        {"lastConfirmedSegmentIndex",checkpoint.lastConfirmedSegmentIndex},{"lastConfirmedOperationId",checkpoint.lastConfirmedOperationId}};
}
QVariantMap SupervisedStartResult::toVariant() const { return QVariantMap{{"ok",ok},{"reasons",reasons}}; }
SupervisedStartResult startSupervisedExecution(const SupervisedStartRequest &req,SupervisedExecutionState &state)
{
    SupervisedStartResult r;
    if(req.demoMode) r.reasons<<QStringLiteral("演示模式不能批准接触执行");
    if(!req.preflightValid||req.preflightDigest.trimmed().isEmpty()) r.reasons<<QStringLiteral("缺少同版有效离线预检包");
    if(!req.noncontactRecordValid||req.noncontactRecordDigest.trimmed().isEmpty()) r.reasons<<QStringLiteral("缺少有效非接触验收记录");
    if(!req.contactAuthorizationValid||req.contactAuthorizationId.trimmed().isEmpty()) r.reasons<<QStringLiteral("非接触记录不能批准接触，缺少独立当次接触授权");
    if(!req.forceFresh) r.reasons<<QStringLiteral("力反馈不新鲜");
    if(!req.spindleReady) r.reasons<<QStringLiteral("主轴未就绪");
    RealPermitState permit; QStringList permitReasons;
    if(!requestRealStart(req.permitInputs,permit,&permitReasons)) for(const QString &x:permitReasons) r.reasons<<x;
    if(!r.reasons.isEmpty()){
        r.ok=false; state=SupervisedExecutionState{}; state.jobId=req.jobId; state.taskId=req.taskId; state.preflightDigest=req.preflightDigest;
        state.locked=true; state.running=false; state.permitActive=false; return r;
    }
    r.ok=true; state=SupervisedExecutionState{}; state.jobId=req.jobId; state.taskId=req.taskId; state.preflightDigest=req.preflightDigest;
    state.running=true; state.permitActive=true; state.locked=false; state.stopRequested=false; state.stopConfirmed=false; state.autoResent=false;
    state.checkpoint.jobId=req.jobId; state.checkpoint.taskId=req.taskId; state.checkpoint.preflightDigest=req.preflightDigest;
    state.progress=initializeJobProgress(req.jobId,{}); return r;
}
QVariantMap SupervisedFeedbackResult::toVariant() const { return QVariantMap{{"accepted",accepted},{"advanced",advanced},{"ignored",ignored},{"code",code},{"reason",reason}}; }
SupervisedFeedbackResult applySupervisedFeedback(SupervisedExecutionState &state,const JobOperationFeedback &fb)
{
    SupervisedFeedbackResult r;
    if(!state.running||state.locked){ r.ignored=true; r.code="EXECUTION_LOCKED"; r.reason=QStringLiteral("执行未运行或已锁定，反馈不推进"); return r; }
    if(state.progress.operations.empty()){ state.progress.operations.push_back(JobOperation{fb.operationId,fb.segmentIndex}); }
    const auto up=applyJobFeedback(state.progress,fb); state.progress=up.state;
    r.accepted=up.accepted; r.advanced=up.advanced; r.ignored=up.ignored; r.code=up.code; r.reason=up.reason;
    if(up.advanced && !state.progress.completed.empty()){
        const auto &last=state.progress.completed.back();
        state.checkpoint.lastConfirmedOperationId=last.value("operationId").toString();
        state.checkpoint.lastConfirmedSegmentIndex=last.value("segmentIndex").toInt();
    }
    return r;
}
QVariantMap SupervisedAnomalyResult::toVariant() const { return QVariantMap{{"ok",ok},{"locked",locked},{"stopRequested",stopRequested},{"autoResent",false},{"code",code},{"reason",reason}}; }
SupervisedAnomalyResult handleSupervisedAnomaly(SupervisedExecutionState &state,const QString &anomaly,const ForceControlDecision &forceDecision,const SpindleCheckResult &spindle)
{
    SupervisedAnomalyResult r; state.lastAnomaly=anomaly; state.permitActive=false; state.running=false; state.stopRequested=true;
    state.stopConfirmed=false; state.locked=true; state.autoResent=false;
    if(!forceDecision.ok && forceDecision.stopTriggered && forceDecision.locked){ r.code=forceDecision.code; r.reason=forceDecision.reason; }
    else if(!spindle.contactEntryAllowed){ r.code=spindle.code; r.reason=spindle.reason; }
    else if(anomaly=="communication_lost"){ r.code="COMMUNICATION_LOST"; r.reason=QStringLiteral("通信中断，许可撤销并进入评审过的停止处理，未确认前持续锁定"); }
    else { r.code="ANOMALY_STOP"; r.reason=QStringLiteral("工艺异常 %1：撤销许可并进入停止处理，未确认前锁定").arg(anomaly); }
    r.ok=true; r.locked=true; r.stopRequested=true; r.autoResent=false;
    return r;
}
SupervisedAnomalyResult confirmSupervisedStop(SupervisedExecutionState &state)
{
    SupervisedAnomalyResult r; state.stopConfirmed=true; state.stopRequested=false; state.locked=false; state.running=false; state.permitActive=false; state.autoResent=false;
    r.ok=true; r.locked=false; r.stopRequested=false; r.autoResent=false; r.code="STOP_CONFIRMED";
    r.reason=QStringLiteral("停止已确认，保持非运行状态，需重新核对/预检/授权，不自动续跑"); return r;
}
bool saveSupervisedSnapshot(const QString &path,const SupervisedExecutionState &state,QString &error)
{
    if(path.trimmed().isEmpty()){ error=QStringLiteral("快照路径为空"); return false; }
    QVariantMap m=state.toVariant(); m["schemaVersion"]=1; m["recordDigest"]=digestOf(m);
    const QByteArray data=QJsonDocument::fromVariant(m).toJson(QJsonDocument::Indented);
    if(data.size()>4*1024*1024){ error=QStringLiteral("快照超过大小上限"); return false; }
    QSaveFile f(path); if(!f.open(QIODevice::WriteOnly)||f.write(data)!=data.size()||!f.commit()){ error=QStringLiteral("中断快照原子写入失败"); return false; }
    return true;
}
bool loadSupervisedSnapshot(const QString &path,SupervisedExecutionState &state,QString &error)
{
    QFile f(path); if(!f.open(QIODevice::ReadOnly)||f.size()<=0||f.size()>4*1024*1024){ error=QStringLiteral("快照无法读取或超过上限"); return false; }
    const QByteArray data=f.read(4*1024*1024+1);
    QJsonParseError pe{}; const QJsonDocument doc=QJsonDocument::fromJson(data,&pe);
    if(pe.error!=QJsonParseError::NoError||!doc.isObject()){ error=QStringLiteral("快照 JSON 损坏"); return false; }
    QVariantMap m=doc.object().toVariantMap(); const QString dig=m.value("recordDigest").toString(); m.remove("recordDigest");
    if(dig.isEmpty()||dig!=digestOf(m)){ error=QStringLiteral("快照摘要不匹配"); return false; }
    SupervisedExecutionState s; s.jobId=m.value("jobId").toString(); s.taskId=m.value("taskId").toString(); s.preflightDigest=m.value("preflightDigest").toString();
    s.running=false; s.permitActive=false; s.locked=true; s.stopRequested=true; s.stopConfirmed=m.value("stopConfirmed").toBool(); s.autoResent=false;
    s.checkpoint.lastConfirmedSegmentIndex=m.value("lastConfirmedSegmentIndex",-1).toInt(); s.checkpoint.lastConfirmedOperationId=m.value("lastConfirmedOperationId").toString();
    s.checkpoint.jobId=s.jobId; s.checkpoint.taskId=s.taskId; s.checkpoint.preflightDigest=s.preflightDigest; s.checkpoint.stopConfirmed=s.stopConfirmed;
    state=s; return true;
}
RecoveryDecision recoverSupervisedExecution(const SupervisedExecutionState &state,const DeviceRestartReport &report)
{
    ExecutionCheckpoint cp=state.checkpoint; cp.stopConfirmed=state.stopConfirmed;
    return recoverExecutionAfterInterruption(cp,report);
}

QVariantList queryInspectionReports(const std::vector<InspectionReportEntry> &entries,const InspectionHistoryQuery &q)
{
    QVariantList out;
    for(const auto &e:entries){
        if(!q.workpieceId.trimmed().isEmpty() && e.workpieceId!=q.workpieceId) continue;
        const QString date=e.date.trimmed().isEmpty()?e.record.createdAt.left(10):e.date;
        if(date.isEmpty()){ if(!q.includeUnknownDate) continue; }
        else { if(!q.dateFrom.isEmpty() && date<q.dateFrom) continue; if(!q.dateTo.isEmpty() && date>q.dateTo) continue; }
        out<<e.record.toVariant();
    }
    return out;
}
DeviationDisplayModel buildDeviationDisplay(const DeviationMapResult &map)
{
    DeviationDisplayModel d; d.ok=map.ok; d.legendUnit=map.unit.isEmpty()?QStringLiteral("mm"):map.unit;
    d.positiveLabel=map.positiveDirection; d.negativeLabel=map.negativeDirection;
    d.unknownLabel=QStringLiteral("缺测/遮挡（单列，不计作合格）"); d.unknownSeparate=true; d.qualified=map.qualified;
    d.stats=map.toVariant(); return d;
}
QVariantMap DeviationDisplayModel::toVariant() const
{
    return QVariantMap{{"ok",ok},{"legendUnit",legendUnit},{"positiveLabel",positiveLabel},{"negativeLabel",negativeLabel},
        {"unknownLabel",unknownLabel},{"unknownSeparate",unknownSeparate},{"qualified",qualified},{"stats",stats}};
}
bool QualityConsoleState::reopenReport(const QString &path,InspectionReportEntry &entry)
{
    ProductionEvidenceRecord rec; QString error;
    if(!loadProductionEvidenceFile(path,rec,error)){ lastReopenError=error; return false; }
    entry.record=rec; entry.workpieceId=rec.workpieceId; entry.taskId=rec.taskId; entry.date=rec.createdAt.left(10);
    lastReopenError.clear(); return true;
}
QVariantMap QualityConsoleState::associateRescan(const RescanMatchRequest &req,const DeviationMapResult &map)
{
    const RescanMatchResult m=matchRescanPair(req); rescanMatched=m.qualificationAllowed; mismatchReasons=m.reasons;
    deviation=buildDeviationDisplay(map);
    return QVariantMap{{"rescan",m.toVariant()},{"deviation",deviation.toVariant()},
        {"qualified",m.qualificationAllowed&&map.ok&&map.qualified}};
}
QVariantMap QualityConsoleState::queryHistory(const InspectionHistoryQuery &query) const
{
    lastQuery=queryInspectionReports(history,query);
    return QVariantMap{{"count",int(lastQuery.size())},{"reports",lastQuery}};
}
QVariantMap QualityConsoleState::createReworkDraft(const ReworkSuggestion &s,const QString &operatorName,const QString &originalReportDigest)
{
    reworkDraft=acceptReworkSuggestion(s,operatorName,originalReportDigest);
    return reworkDraft.toVariant();
}

QVariantMap FeatureLineAcceptanceResult::toVariant() const
{
    return QVariantMap{{"acceptable",acceptable},{"status",status},{"blockers",blockers},{"metrics",metrics}};
}
FeatureLineAcceptanceResult evaluateFeatureLineAcceptance(const FeatureLineAcceptanceMetrics &m)
{
    FeatureLineAcceptanceResult r;
    const int total=m.truePositive+m.falsePositive+m.falseNegative;
    r.metrics=QVariantMap{{"featureType",m.featureType},{"detectionRate",total>0?double(m.truePositive)/double(m.truePositive+m.falseNegative):-1.0},
        {"falsePositiveRate",total>0?double(m.falsePositive)/double(m.truePositive+m.falsePositive):-1.0},
        {"meanDistanceMm",m.meanDistanceMm},{"continuity",m.continuity},{"meanCorrectionMm",m.meanCorrectionMm},
        {"labelsComplete",m.labelsComplete},{"overlapsTuningBatch",m.overlapsTuningBatch}};
    if(m.featureType!="parting_line"&&m.featureType!="burr_line") r.blockers<<"FEATURE_TYPE_INVALID";
    if(!m.labelsComplete) r.blockers<<"LABELS_INCOMPLETE";
    if(m.overlapsTuningBatch) r.blockers<<"SAMPLE_OVERLAPS_TUNING";
    if(m.truePositive+m.falseNegative<=0) r.blockers<<"NO_POSITIVE_SAMPLES";
    if(m.truePositive+m.falsePositive<=0) r.blockers<<"NO_DETECTIONS";
    if(!finiteN(m.meanDistanceMm)||m.meanDistanceMm<0||!finiteN(m.continuity)||!finiteN(m.meanCorrectionMm)) r.blockers<<"METRICS_INVALID";
    r.acceptable=r.blockers.isEmpty();
    r.status=r.acceptable?"ACCEPTABLE":"NOT_ACCEPTABLE";
    return r;
}
QVariantMap TargetPerformanceResult::toVariant() const
{
    return QVariantMap{{"passed",passed},{"comparisons",comparisons},{"blockers",blockers}};
}
TargetPerformanceResult evaluateTargetPerformance(const TargetPerformanceInput &in)
{
    TargetPerformanceResult r;
    auto check=[&](const QString &metric,double measured,double threshold,bool missing){
        QVariantMap c{{"metric",metric},{"measured",measured},{"threshold",threshold},{"ok",false},{"missing",missing}};
        if(missing||!finiteN(measured)||!finiteN(threshold)||threshold<=0.0){ c["ok"]=false; r.blockers<<(metric+QStringLiteral(":missing_or_threshold")); }
        else if(measured>threshold+1e-12){ c["ok"]=false; r.blockers<<QStringLiteral("%1:%2>%3").arg(metric).arg(measured,0,'f',3).arg(threshold,0,'f',3); }
        else c["ok"]=true;
        r.comparisons<<c;
    };
    if(in.frozenPointCount<=0||in.loadProfile.trimmed().isEmpty()) r.blockers<<"FROZEN_INPUT_MISSING";
    if(!finiteN(in.measurementDurationSec)||in.measurementDurationSec<=0||!finiteN(in.approvedDurationSec)||in.approvedDurationSec<=0||in.measurementDurationSec<in.approvedDurationSec-1e-9)
        r.blockers<<"MEASUREMENT_DURATION_INSUFFICIENT";
    check("peakMemoryMb",in.measuredPeakMemoryMb,in.maxPeakMemoryMb,in.maxPeakMemoryMb<=0);
    check("uiLatencyMs",in.measuredUiLatencyMs,in.maxUiLatencyMs,in.maxUiLatencyMs<=0);
    check("replyP95Ms",in.replyP95Ms,in.maxReplyP95Ms,in.maxReplyP95Ms<=0);
    check("replyP99Ms",in.replyP99Ms,in.maxReplyP99Ms,in.maxReplyP99Ms<=0);
    check("replyMaxMs",in.replyMaxMs,in.maxReplyMaxMs,in.maxReplyMaxMs<=0);
    check("dropRatio",in.dropRatio,in.maxDropRatio,in.maxDropRatio<=0);
    r.passed=r.blockers.isEmpty();
    return r;
}
QVariantMap StagedAcceptanceResult::toVariant() const
{
    return QVariantMap{{"stages",stages},{"contactVerified",contactVerified},{"qualityVerified",qualityVerified},
        {"fieldTrialRequiresAuthorization",true},{"blockers",blockers}};
}
StagedAcceptanceResult evaluateStagedAcceptance(const StagedAcceptanceEvidence &e)
{
    StagedAcceptanceResult r;
    auto stage=[&](const QString &name,bool verified,const QString &reason){ r.stages[name]=QVariantMap{{"verified",verified},{"state",verified?"verified":"unverified"},{"reason",reason}}; };
    stage("software",e.softwarePassed,e.softwarePassed?QStringLiteral("软件回归通过"):QStringLiteral("缺少软件测试证据"));
    stage("read_only",e.readOnlyRecordPresent,e.readOnlyRecordPresent?QStringLiteral("已有只读记录"):QStringLiteral("未执行只读联调"));
    stage("noncontact",e.noncontactRecordPresent,e.noncontactRecordPresent?QStringLiteral("已有非接触记录"):QStringLiteral("未执行非接触验收"));
    r.contactVerified=e.contactRecordPresent&&e.contactCurrentAuthorization;
    if(!r.contactVerified) r.blockers<<(e.contactRecordPresent?QStringLiteral("接触验收缺少当次有效授权"):QStringLiteral("仅软件/非接触记录不能代替接触验收"));
    stage("contact",r.contactVerified,r.contactVerified?QStringLiteral("接触验收通过"):QStringLiteral("独立未验收/需当次授权"));
    r.qualityVerified=e.metrologyRecordPresent&&e.metrologySampleIndependent;
    if(!r.qualityVerified) r.blockers<<(e.metrologyRecordPresent?QStringLiteral("计量样件与调参批次重叠/不独立"):QStringLiteral("缺少独立计量样件质量验收"));
    stage("metrology",r.qualityVerified,r.qualityVerified?QStringLiteral("独立样件计量通过"):QStringLiteral("独立未验收"));
    r.fieldTrialRequiresAuthorization=true;
    return r;
}
QVariantMap ReleaseScopeReview::toVariant() const
{
    return QVariantMap{{"publishAllowed",publishAllowed},{"invalidatedItems",invalidatedItems},
        {"revalidationChecklist",revalidationChecklist},{"blockedCapabilities",blockedCapabilities}};
}
ReleaseScopeReview reviewReleaseScope(const ReleaseScopeVersions &current,const std::vector<SignedReleaseRecord> &signedRecords,const QStringList &requestedCapabilities)
{
    ReleaseScopeReview r;
    QSet<QString> covered;
    for(const auto &rec:signedRecords){
        QStringList invalid;
        if(rec.versions.engineeringVersion!=current.engineeringVersion) invalid<<"engineeringVersion";
        if(rec.versions.deviceVersion!=current.deviceVersion) invalid<<"deviceVersion";
        if(rec.versions.toolVersion!=current.toolVersion) invalid<<"toolVersion";
        if(!invalid.isEmpty()){
            r.invalidatedItems<<QStringLiteral("签署记录 %1 失效：%2").arg(rec.recordId,invalid.join(","));
            for(const QString &item:invalid){
                const QString re=QStringLiteral("%1 变更后需复验").arg(item);
                if(!r.revalidationChecklist.contains(re)) r.revalidationChecklist<<re;
            }
            continue;
        }
        for(const QString &cap:rec.capabilities) covered.insert(cap);
    }
    for(const QString &cap:requestedCapabilities){
        if(!covered.contains(cap)){ r.blockedCapabilities<<cap; if(!r.revalidationChecklist.contains(QStringLiteral("%1 缺少有效签署").arg(cap))) r.revalidationChecklist<<QStringLiteral("%1 缺少有效签署").arg(cap); }
    }
    r.publishAllowed=r.blockedCapabilities.isEmpty();
    if(!r.publishAllowed) r.revalidationChecklist<<QStringLiteral("存在失效条目或未解除阻断，禁止发布对应能力");
    return r;
}

} // namespace sanding_ui
