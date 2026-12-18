#include "sanding_ui/engineering_support.h"
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
using namespace sanding_ui;
namespace {
RealPermitInputs goodPermit(){
    RealPermitInputs i; for(SafetyInput *s:{&i.estop,&i.door,&i.clamp,&i.comm,&i.force,&i.tool,&i.spindle}){s->known=true;s->ok=true;} i.preflightPassed=true; return i;
}
SupervisedStartRequest goodSupervised(){
    SupervisedStartRequest r; r.jobId="job-1"; r.taskId="task-1"; r.preflightDigest=QString(64,'p'); r.noncontactRecordDigest=QString(64,'n');
    r.preflightValid=true; r.noncontactRecordValid=true; r.contactAuthorizationValid=true; r.contactAuthorizationId="contact-auth-1";
    r.forceFresh=true; r.spindleReady=true; r.demoMode=false; r.permitInputs=goodPermit(); return r;
}
ProductionEvidenceRecord evidence(const QString &id,const QString &wp,const QString &date){
    ProductionEvidenceRecord r; r.evidenceId=id; r.createdAt=date+"T00:00:00Z"; r.taskId="task-"+id; r.workpieceId=wp;
    r.recipeId="recipe-1"; r.recipeVersion="v1"; r.toolVersion="tool-1"; r.calibrationVersion="cal-1";
    r.trajectoryDigest=QString(64,'a'); r.alarmLogDigest=QString(64,'b'); r.actualDurationSec=12.0; r.inspectionConclusion="within_tolerance"; return r;
}
}
class TestEngineeringSupport : public QObject {
    Q_OBJECT
private slots:
    void engineeringProfileFeedbackAndToolGate()
    {
        EngineeringProfile p; p.robotModel="KR210-R2700-2"; p.controlCabinetVersion="KSS8.7"; p.authorizationId="auth-1";
        p.backupDigest=QString(64,'a'); p.restoreEvidenceDigest=QString(64,'b'); p.externalAxesConfig="none";
        p.protocolProfileId="rsi-v1"; p.optionList="RSI,EKI"; p.restoreVerified=true; p.simulatedOnly=false;
        const EngineeringHandoffResult ok=validateEngineeringProfile(p);
        QVERIFY2(ok.ok, qPrintable(ok.issues.value(0).toMap().value("message").toString()));
        EngineeringProfile missing=p; missing.controlCabinetVersion.clear(); missing.authorizationId.clear(); missing.restoreVerified=false; missing.externalAxesConfig.clear(); missing.simulatedOnly=true;
        const EngineeringHandoffResult mr=validateEngineeringProfile(missing);
        QVERIFY(!mr.ok && mr.simulatedRejected);
        for(const char *f:{"controlCabinetVersion","authorizationId","externalAxesConfig","simulatedOnly"})
            QVERIFY(mr.missingFields.contains(QString::fromLatin1(f)));
        QVERIFY(!mr.toVariant().value("ok").toBool());
        ReadOnlyProtocolCompare c; c.authorized=true; c.unitA="mm"; c.unitB="mm"; c.directionA="base"; c.directionB="base"; c.sourceA="eki"; c.sourceB="eki";
        c.ageMsA=20; c.ageMsB=30; c.maxAgeMs=100; c.motionCommandAttempted=false;
        const ReadOnlyCompareResult okC=compareProtocolFeedback(c);
        QVERIFY2(okC.ok, qPrintable(okC.issues.value(0).toMap().value("message").toString()));
        QCOMPARE(okC.motionCommandsSent,0);
        ReadOnlyProtocolCompare dev=c; dev.unitB="deg"; dev.directionB="flange"; dev.sourceB="rsi"; dev.ageMsB=200;
        const ReadOnlyCompareResult dr=compareProtocolFeedback(dev);
        QVERIFY(!dr.ok && dr.deviations.contains("unit") && dr.deviations.contains("direction") && dr.deviations.contains("source") && dr.deviations.contains("ageB"));
        QCOMPARE(dr.motionCommandsSent,0);
        ReadOnlyProtocolCompare noAuth=c; noAuth.authorized=false; QVERIFY(!compareProtocolFeedback(noAuth).ok);
        ReadOnlyProtocolCompare motion=c; motion.motionCommandAttempted=true; const auto mres=compareProtocolFeedback(motion); QVERIFY(!mres.ok && mres.motionCommandsSent==0);
        // 工具事务：接受但读回不一致 -> 未知，禁止运动准备；显式恢复且重新准备后才可重新评估。
        ToolTransactionGate t; t.writeAccepted=true; t.readbackMatched=false; t.motionPrepRequested=true;
        const ToolTransactionGateResult tr=evaluateToolTransactionGate(t);
        QVERIFY(tr.toolUnknown && !tr.motionPrepAllowed && tr.code=="TOOL_STATE_UNKNOWN");
        t.explicitRecovery=true; t.motionPrepRequested=true; const auto tr2=evaluateToolTransactionGate(t);
        QVERIFY(tr2.toolUnknown && !tr2.motionPrepAllowed);
        t.readbackMatched=true; t.rePrepared=true; const auto tr3=evaluateToolTransactionGate(t);
        QVERIFY(!tr3.toolUnknown && tr3.motionPrepAllowed && tr3.code=="TOOL_REVERIFIED");
    }
    void forceSpindleSessionsAndLifecycle()
    {
        ForceCalibration cal; cal.zero={{1,0,0,0,0,0}}; cal.gravityBase={{5,0,0,0,0,0}};
        ForceSensorFrame f; f.connected=true; f.valid=true; f.timestampMs=1000; f.unit="N/Nm"; f.wrench={{16,2,3,1,1,1}};
        ForceDriverSession fs; fs.beginSession("sess-1","sensor-a","N/Nm",true); fs.calibrationAgeMs=50; fs.maxCalibrationAgeMs=1000;
        fs.expectedCompensated={10,2,3,1,1,1}; fs.residualTolerance=1e-6;
        const auto ok=fs.ingest(f,cal,1050,"sess-1",true);
        QVERIFY2(ok.value("accepted").toBool(), qPrintable(ok.value("reason").toString()));
        QVERIFY(ok.value("available").toBool() && !ok.value("permitRevoked").toBool());
        QVERIFY(std::abs(ok.value("residuals").toList().first().toDouble())<1e-9);
        // 重复补偿拒绝。
        ForceSensorFrame f2=f; f2.timestampMs=1060; f2.wrench={{17,2,3,1,1,1}};
        const auto dup=fs.ingest(f2,cal,1070,"sess-1",true);
        QVERIFY(!dup.value("accepted").toBool() && dup.value("code").toString()=="FORCE_DOUBLE_COMPENSATION" && dup.value("permitRevoked").toBool());
        // 过期标定拒绝。
        ForceDriverSession fs2; fs2.beginSession("sess-2","sensor-a","N/Nm",true); fs2.calibrationAgeMs=2000; fs2.maxCalibrationAgeMs=1000;
        const auto staleCal=fs2.ingest(f,cal,1050,"sess-2",true);
        QVERIFY(!staleCal.value("accepted").toBool() && staleCal.value("code").toString()=="FORCE_CALIBRATION_STALE");
        // 伪连接/坏帧/过期/旧会话均不可用并撤销许可，不产生有效零力。
        ForceSensorFrame bad=f; bad.connected=false;
        const auto fake=fs2.ingest(bad,cal,1050,"sess-2",false);
        QVERIFY(!fake.value("accepted").toBool() && fake.value("code").toString()=="FORCE_FAKE_CONNECTION" && fake.value("permitRevoked").toBool());
        QVERIFY(!fake.contains("compensated"));
        ForceDriverSession fs3; fs3.beginSession("sess-3","sensor-b","N/Nm",true); fs3.calibrationAgeMs=0;
        const auto old=fs3.ingest(f,cal,1050,"sess-old",true);
        QVERIFY(!old.value("accepted").toBool() && old.value("code").toString()=="FORCE_STALE_SESSION");
        const auto disc=fs3.disconnect(); QVERIFY(!disc.value("connected").toBool() && disc.value("permitRevoked").toBool() && !disc.value("autoRestarted").toBool());
        // 主轴：设定与实测分离；未达/过期/报警阻断并记录故障；旧会话隔离。
        SpindleDriverSession ss; ss.beginSession("sp-1","spindle-a");
        const auto cmd=ss.requestSpeed(6000,"sp-1"); QVERIFY(cmd.value("accepted").toBool() && cmd.value("contactBlocked").toBool());
        SpindleFeedback fb; fb.valid=true; fb.unit="rpm"; fb.actualRpm=5980; fb.timestampMs=1000; fb.nowMs=1020; fb.maxAgeMs=100;
        const auto good=ss.ingestFeedback(fb,"sp-1",50); QVERIFY(good.value("contactEntryAllowed").toBool() && !good.value("contactBlocked").toBool());
        fb.actualRpm=4000; fb.timestampMs=1030; fb.nowMs=1040; const auto low=ss.ingestFeedback(fb,"sp-1",50);
        QVERIFY(!low.value("contactEntryAllowed").toBool() && low.value("contactBlocked").toBool() && low.value("code").toString()=="SPINDLE_SPEED_NOT_REACHED");
        fb.actualRpm=6000; fb.timestampMs=1050; fb.nowMs=1300; const auto stale=ss.ingestFeedback(fb,"sp-1",50);
        QVERIFY(stale.value("contactBlocked").toBool() && stale.value("code").toString()=="SPINDLE_FEEDBACK_STALE");
        fb.timestampMs=1060; fb.nowMs=1070; fb.driveAlarm=true; const auto alarm=ss.ingestFeedback(fb,"sp-1",50);
        QVERIFY(alarm.value("contactBlocked").toBool() && alarm.value("code").toString()=="SPINDLE_DRIVE_ALARM");
        fb.driveAlarm=false; const auto oldSess=ss.ingestFeedback(fb,"sp-old",50);
        QVERIFY(!oldSess.value("accepted").toBool() && oldSess.value("contactBlocked").toBool());
        QVERIFY(!ss.disconnect().value("autoRestarted").toBool());
    }
    void supervisedExecutionStartProgressAnomalyRecovery()
    {
        const SupervisedStartRequest base=goodSupervised(); SupervisedExecutionState state;
        const auto ok=startSupervisedExecution(base,state);
        QVERIFY2(ok.ok, qPrintable(ok.reasons.join(",")));
        QVERIFY(state.running && state.permitActive && !state.locked);
        // 启动条件缺失逐项拒绝。
        SupervisedStartRequest demo=base; demo.demoMode=true; SupervisedExecutionState s2;
        const auto dr=startSupervisedExecution(demo,s2); QVERIFY(!dr.ok && dr.reasons.join(" ").contains("演示"));
        SupervisedStartRequest noAuth=base; noAuth.contactAuthorizationValid=false; noAuth.contactAuthorizationId.clear();
        const auto ar=startSupervisedExecution(noAuth,s2); QVERIFY(!ar.ok && ar.reasons.join(" ").contains("独立当次接触授权"));
        SupervisedStartRequest unknown=base; unknown.permitInputs.door.known=false;
        const auto ur=startSupervisedExecution(unknown,s2); QVERIFY(!ur.ok && ur.reasons.join(" ").contains("door:unknown"));
        SupervisedStartRequest noPre=base; noPre.preflightValid=false;
        QVERIFY(!startSupervisedExecution(noPre,s2).ok);
        // 多目标反馈：初始化两个操作，接受/重复/错序/完成仅匹配当前操作推进一次。
        state.progress=initializeJobProgress("job-1",{{"op-1",0},{"op-2",5}});
        JobOperationFeedback accept{"job-1","op-1",0,"accept",false,""}; auto fr=applySupervisedFeedback(state,accept);
        QVERIFY(fr.accepted && !fr.advanced);
        auto dup=applySupervisedFeedback(state,accept); QVERIFY(dup.ignored && dup.code=="REPEAT_ACCEPT" && state.progress.currentIndex==0);
        JobOperationFeedback wrong{"job-1","op-2",5,"complete",true,"f2"}; auto wr=applySupervisedFeedback(state,wrong);
        QVERIFY(wr.ignored && wr.code=="OUT_OF_ORDER" && state.progress.currentIndex==0);
        JobOperationFeedback comp{"job-1","op-1",0,"complete",true,"f1=12"}; auto cr=applySupervisedFeedback(state,comp);
        QVERIFY(cr.advanced && state.progress.currentIndex==1 && state.checkpoint.lastConfirmedSegmentIndex==0);
        QCOMPARE(state.checkpoint.lastConfirmedOperationId,QStringLiteral("op-1"));
        auto cr2=applySupervisedFeedback(state,comp); QVERIFY(cr2.ignored && state.progress.currentIndex==1);
        // 工艺异常：许可撤销、停止处理、锁定且不自动重发；确认停止后不自动续跑。
        ForceControlDecision fd; fd.ok=false; fd.stopTriggered=true; fd.locked=true; fd.code="OVERFORCE"; fd.reason="超力停止";
        SpindleCheckResult sp; sp.contactEntryAllowed=false; sp.code="SPINDLE_OK";
        const auto anomaly=handleSupervisedAnomaly(state,"overforce",fd,sp);
        QVERIFY(anomaly.ok && anomaly.locked && anomaly.stopRequested && !anomaly.autoResent && !state.permitActive && !state.running);
        QCOMPARE(anomaly.code,QStringLiteral("OVERFORCE"));
        const auto confirmed=confirmSupervisedStop(state);
        QVERIFY(confirmed.ok && !confirmed.locked && !state.running && !state.autoResent);
        // 中断快照保存/加载：篡改拒绝，恢复显示差异且需核对/重检/授权。
        QTemporaryDir dir; QVERIFY(dir.isValid()); const QString path=dir.filePath("snapshot.json"); QString err;
        QVERIFY2(saveSupervisedSnapshot(path,state,err),qPrintable(err));
        SupervisedExecutionState loaded; QVERIFY2(loadSupervisedSnapshot(path,loaded,err),qPrintable(err));
        QVERIFY(!loaded.running && loaded.locked && loaded.checkpoint.lastConfirmedSegmentIndex==0);
        QFile f(path); QVERIFY(f.open(QIODevice::ReadOnly)); QByteArray data=f.readAll(); f.close();
        data.replace("op-1","op-X"); const QString tampered=dir.filePath("tampered.json"); f.setFileName(tampered);
        QVERIFY(f.open(QIODevice::WriteOnly)); f.write(data); f.close();
        SupervisedExecutionState keep; QVERIFY(!loadSupervisedSnapshot(tampered,keep,err));
        DeviceRestartReport rr; rr.deviceReportedSegmentIndex=2; rr.deviceState="STOPPED"; rr.actualStateChecked=false; rr.workpieceVerified=false;
        rr.rePreflightPassed=false; rr.newAuthorizationValid=false;
        const RecoveryDecision rec=recoverSupervisedExecution(loaded,rr);
        QVERIFY(!rec.canContinue && !rec.autoResumed && !rec.differences.isEmpty() && rec.reason.contains("重新预检"));
        rr.actualStateChecked=true; rr.workpieceVerified=true; rr.rePreflightPassed=true; rr.rePreflightDigest=loaded.preflightDigest; rr.newAuthorizationValid=true;
        loaded.stopConfirmed=true; loaded.checkpoint.stopConfirmed=true;
        const RecoveryDecision recOk=recoverSupervisedExecution(loaded,rr);
        QVERIFY(recOk.canContinue && !recOk.autoResumed);
    }
    void qualityConsoleHistoryDeviationAndRework()
    {
        RescanMatchRequest m; m.preWorkpieceId="wp-1"; m.postWorkpieceId="wp-1"; m.baselineRegistrationResidualMm=0.1; m.maxBaselineResidualMm=0.5; m.coordinateVersion="v1";
        DeviationMapRequest dm; dm.width=2; dm.height=2; dm.cellMm=1; dm.referenceHeightMm=10; dm.toleranceMm=0.2; dm.unit="mm"; dm.normalDirection="+Z";
        dm.postHeightMm={10.5,10.0,8.0,std::numeric_limits<double>::quiet_NaN()}; dm.validMask={1,1,1,0};
        const DeviationMapResult map=buildDeviationMap(dm);
        QualityConsoleState con;
        const auto assoc=con.associateRescan(m,map);
        QVERIFY(con.rescanQualificationAllowed());
        const auto devDisp=buildDeviationDisplay(map);
        QVERIFY(devDisp.ok && !devDisp.qualified && devDisp.unknownSeparate && devDisp.legendUnit=="mm" && !devDisp.positiveLabel.isEmpty() && !devDisp.negativeLabel.isEmpty());
        QVERIFY(devDisp.unknownLabel.contains("缺测"));
        QVERIFY(!assoc.value("qualified").toBool());
        // 复扫失配拒绝合格。
        RescanMatchRequest bad=m; bad.postWorkpieceId="wp-2"; const auto badAssoc=con.associateRescan(bad,map);
        QVERIFY(!con.rescanQualificationAllowed() && !badAssoc.value("qualified").toBool());
        // 多批任务按工件/日期查询与重开报告，损坏报告明确报错。
        QTemporaryDir dir; QVERIFY(dir.isValid()); QString err;
        auto e1=evidence("ev-1","wp-1","2026-12-17"), e2=evidence("ev-2","wp-2","2026-12-18");
        const QString p1=dir.filePath("r1.json"), p2=dir.filePath("r2.json");
        QVERIFY(saveProductionEvidenceFile(p1,e1,err) && saveProductionEvidenceFile(p2,e2,err));
        InspectionReportEntry entry;
        QVERIFY(con.reopenReport(p1,entry)); con.history.push_back(entry);
        QVERIFY(con.reopenReport(p2,entry)); con.history.push_back(entry);
        InspectionHistoryQuery q; q.workpieceId="wp-1"; const auto qr=con.queryHistory(q);
        QCOMPARE(qr.value("count").toInt(),1);
        q.workpieceId.clear(); q.dateFrom="2026-12-18"; q.dateTo="2026-12-18";
        QCOMPARE(con.queryHistory(q).value("count").toInt(),1);
        const QVariantMap reopened=con.lastQuery.first().toMap();
        QCOMPARE(reopened.value("toolVersion").toString(),"tool-1"); QCOMPARE(reopened.value("recipeVersion").toString(),"v1");
        QCOMPARE(reopened.value("calibrationVersion").toString(),"cal-1");
        QVERIFY(!reopened.value("trajectoryDigest").toString().isEmpty() && !reopened.value("alarmLogDigest").toString().isEmpty());
        const QString corrupt=dir.filePath("corrupt.json"); QFile f(corrupt); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("{bad"); f.close();
        QVERIFY(!con.reopenReport(corrupt,entry) && con.lastReopenError.contains("损坏"));
        // 返修草稿：保留原报告/关联编号，要求重新确认与预检，不自动执行。
        ReworkSuggestion rs; rs.suggestionId="sug-1"; rs.sourceTaskId="task-1"; rs.sourceReportDigest=QString(64,'r'); rs.remainingMarginMm=0.3; rs.minMarginMm=0.1; rs.maxMarginMm=0.5; rs.reviewEligible=true;
        const auto draft=con.createReworkDraft(rs,"operator-1",QString(64,'r'));
        QVERIFY(draft.value("ok").toBool() && draft.value("originalReportPreserved").toBool() && draft.value("requiresTargetConfirmation").toBool() && draft.value("requiresPreflight").toBool());
        QVERIFY(!draft.value("autoExecuted").toBool() && draft.value("parentTaskId").toString()=="task-1");
        QVERIFY(con.createReworkDraft(rs,"",QString(64,'r')).value("ok").isValid());
        QVERIFY(!con.createReworkDraft(rs,"",QString(64,'r')).value("ok").toBool());
    }
    void integratedAcceptanceSamplesPerformanceStagesAndRelease()
    {
        FeatureLineAcceptanceMetrics fm; fm.featureType="parting_line"; fm.labelsComplete=true; fm.overlapsTuningBatch=false;
        fm.truePositive=8; fm.falsePositive=1; fm.falseNegative=1; fm.meanDistanceMm=0.4; fm.continuity=0.9; fm.meanCorrectionMm=0.2;
        const auto ok=eval1(fm); QVERIFY(ok.acceptable && ok.status=="ACCEPTABLE");
        FeatureLineAcceptanceMetrics overlap=fm; overlap.overlapsTuningBatch=true;
        const auto ov=eval1(overlap); QVERIFY(!ov.acceptable && ov.blockers.contains("SAMPLE_OVERLAPS_TUNING"));
        FeatureLineAcceptanceMetrics unlabeled=fm; unlabeled.labelsComplete=false;
        QVERIFY(!eval1(unlabeled).acceptable && eval1(unlabeled).blockers.contains("LABELS_INCOMPLETE"));
        // 目标机性能逐项对照，缺项/超标不通过。
        TargetPerformanceInput tp; tp.frozenPointCount=1358000; tp.loadProfile="load-approved"; tp.measurementDurationSec=120; tp.approvedDurationSec=120;
        tp.measuredPeakMemoryMb=512; tp.maxPeakMemoryMb=1024; tp.measuredUiLatencyMs=40; tp.maxUiLatencyMs=100;
        tp.replyP95Ms=8; tp.maxReplyP95Ms=10; tp.replyP99Ms=12; tp.maxReplyP99Ms=15; tp.replyMaxMs=20; tp.maxReplyMaxMs=25; tp.dropRatio=0.001; tp.maxDropRatio=0.01;
        const auto perf=evaluateTargetPerformance(tp); QVERIFY2(perf.passed, qPrintable(perf.blockers.join(",")));
        TargetPerformanceInput missing=tp; missing.maxUiLatencyMs=0; QVERIFY(!evaluateTargetPerformance(missing).passed);
        TargetPerformanceInput exceed=tp; exceed.replyP99Ms=30; QVERIFY(!evaluateTargetPerformance(exceed).passed && evaluateTargetPerformance(exceed).blockers.join(" ").contains("replyP99Ms"));
        TargetPerformanceInput shortDur=tp; shortDur.measurementDurationSec=60; QVERIFY(!evaluateTargetPerformance(shortDur).passed);
        // 分级验收：只有软件/非接触保留接触/质量独立未验收；接触需当次授权。
        StagedAcceptanceEvidence ev; ev.softwarePassed=true; ev.readOnlyRecordPresent=true; ev.noncontactRecordPresent=true;
        const auto stage=evaluateStagedAcceptance(ev);
        QVERIFY(!stage.contactVerified && !stage.qualityVerified && stage.fieldTrialRequiresAuthorization);
        QVERIFY(stage.blockers.join(" ").contains("接触"));
        ev.contactRecordPresent=true; ev.contactCurrentAuthorization=false;
        QVERIFY(!evaluateStagedAcceptance(ev).contactVerified);
        ev.contactCurrentAuthorization=true; ev.metrologyRecordPresent=true; ev.metrologySampleIndependent=false;
        QVERIFY(!evaluateStagedAcceptance(ev).qualityVerified);
        ev.metrologySampleIndependent=true; const auto full=evaluateStagedAcceptance(ev);
        QVERIFY(full.contactVerified && full.qualityVerified);
        // 发布范围：版本变更使签署记录失效并阻断能力，列出复验清单。
        ReleaseScopeVersions cur; cur.engineeringVersion="eng-v2"; cur.deviceVersion="dev-v1"; cur.toolVersion="tool-v1";
        SignedReleaseRecord rec; rec.recordId="rel-1"; rec.versions.engineeringVersion="eng-v1"; rec.versions.deviceVersion="dev-v1"; rec.versions.toolVersion="tool-v1";
        rec.capabilities=QStringList{"offline_planning","noncontact"};
        const std::vector<SignedReleaseRecord> recs{rec};
        const auto review=reviewReleaseScope(cur,recs,QStringList{"offline_planning","noncontact","contact"});
        QVERIFY(!review.publishAllowed && !review.invalidatedItems.isEmpty() && !review.revalidationChecklist.isEmpty());
        QVERIFY(review.blockedCapabilities.contains("offline_planning") && review.blockedCapabilities.contains("contact"));
        QVERIFY(review.invalidatedItems.first().contains("engineeringVersion"));
        SignedReleaseRecord recOk=rec; recOk.versions=cur;
        const std::vector<SignedReleaseRecord> recsOk{recOk};
        const auto reviewOk=reviewReleaseScope(cur,recsOk,QStringList{"offline_planning","noncontact"});
        QVERIFY(reviewOk.publishAllowed && reviewOk.blockedCapabilities.isEmpty());
    }
private:
    static FeatureLineAcceptanceResult eval1(const FeatureLineAcceptanceMetrics &m){ return evaluateFeatureLineAcceptance(m); }
};
QTEST_MAIN(TestEngineeringSupport)
#include "tst_engineering_support.moc"
