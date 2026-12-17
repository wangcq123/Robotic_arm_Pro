#include "sanding_ui/grinding_execution_loop.h"
#include <QTest>
#include <cmath>
using namespace sanding_ui;
namespace {
RealPermitInputs goodInputs() {
    RealPermitInputs i; for (SafetyInput *s : {&i.estop,&i.door,&i.clamp,&i.comm,&i.force,&i.tool,&i.spindle}) { s->known=true; s->ok=true; }
    i.preflightPassed=true; return i;
}
ContactAcceptanceRequest goodAcceptance() {
    ContactAcceptanceRequest r; r.noncontactRecordValid=true; r.noncontactRecordDigest=QString(64,'a');
    r.currentAuthorizationValid=true; r.authorizationId="auth-contact-1"; r.contactTrialEvidencePresent=true; r.contactTrialDigest=QString(64,'b');
    r.trackingErrorMm=0.2; r.maxTrackingErrorMm=0.5; r.abnormalStopEvidencePresent=true;
    r.reviewer="reviewer"; r.date="2026-12-17"; r.scope="fixture-1/tool-1/batch-1"; return r;
}
}
class TestExecutionLoop : public QObject {
    Q_OBJECT
private slots:
    void forceSensorProcessing()
    {
        ForceCalibration cal; cal.zero={{1,2,3,0,0,0}}; cal.gravityBase={{10,0,0,0,0,0}};
        ForceSensorFrame f; f.connected=true; f.valid=true; f.timestampMs=1000; f.unit="N/Nm";
        f.wrench={{21,5,8,1,2,3}}; // 去掉零点 (20,3,5,1,2,3) 再减重力 -> (10,3,5,1,2,3)
        const ForceProcessResult ok=processForceFrame(f,cal,1050,100);
        QVERIFY(ok.valid && ok.rawReported && ok.compensatedValid);
        QCOMPARE(ok.ageMs, qint64(50)); QCOMPARE(ok.unit, QStringLiteral("N/Nm"));
        QCOMPARE(ok.raw[0], 21.0); QVERIFY(std::abs(ok.compensated[0]-10.0)<1e-9);
        QVERIFY(std::abs(ok.compensated[2]-5.0)<1e-9);
        QVERIFY(ok.toVariant().contains("raw") && ok.toVariant().contains("compensated"));
        // 断线、坏帧、过期、单位错误：失效数据不作为零力。
        ForceSensorFrame disc=f; disc.connected=false;
        const ForceProcessResult dr=processForceFrame(disc,cal,1050,100);
        QVERIFY(!dr.valid && !dr.compensatedValid && dr.code=="FORCE_DISCONNECTED");
        QVERIFY(std::isnan(dr.compensated[0])); QVERIFY(!dr.toVariant().contains("compensated"));
        ForceSensorFrame bad=f; bad.valid=false;
        QVERIFY(!processForceFrame(bad,cal,1050,100).valid && processForceFrame(bad,cal,1050,100).code=="FORCE_BAD_FRAME");
        ForceSensorFrame nan=f; nan.wrench[2]=std::numeric_limits<double>::quiet_NaN();
        QVERIFY(!processForceFrame(nan,cal,1050,100).valid && processForceFrame(nan,cal,1050,100).code=="FORCE_BAD_FRAME");
        const ForceProcessResult stale=processForceFrame(f,cal,1300,100);
        QVERIFY(!stale.valid && stale.code=="FORCE_STALE" && std::isnan(stale.compensated[0]));
        ForceSensorFrame unit=f; unit.unit="kg";
        QVERIFY(!processForceFrame(unit,cal,1050,100).valid);
    }
    void forceControlEnvelopeStopsAndLocks()
    {
        ForceControlEnvelope env;
        ForceControlState s; s.feedbackValid=true; s.contactDetected=true; s.measuredForceN=22; s.compensation=1.0;
        const ForceControlDecision ok=evaluateForceControl(s,env);
        QVERIFY(ok.ok && !ok.stopTriggered && !ok.locked); QVERIFY(std::abs(ok.trackingErrorN-2.0)<1e-9);
        ForceControlState loss=s; loss.contactDetected=false;
        const ForceControlDecision lr=evaluateForceControl(loss,env);
        QVERIFY(!lr.ok && lr.stopTriggered && lr.locked && lr.code=="LOSS_OF_CONTACT");
        ForceControlState over=s; over.measuredForceN=100;
        const ForceControlDecision orr=evaluateForceControl(over,env);
        QVERIFY(!orr.ok && orr.stopTriggered && orr.locked && orr.code=="OVERFORCE");
        ForceControlState comp=s; comp.compensation=9.0;
        const ForceControlDecision cr=evaluateForceControl(comp,env);
        QVERIFY(!cr.ok && cr.stopTriggered && cr.locked && cr.code=="COMPENSATION_OUT_OF_RANGE");
        ForceControlState track=s; track.measuredForceN=35; // tracking 15 >10 but < max force
        const ForceControlDecision tr=evaluateForceControl(track,env);
        QVERIFY(!tr.ok && tr.stopTriggered && tr.code=="TRACKING_ERROR" && std::abs(tr.trackingErrorN-15.0)<1e-9);
        ForceControlEnvelope unapproved=env; unapproved.approvedStopStrategy=false;
        const ForceControlDecision ur=evaluateForceControl(over,unapproved);
        QVERIFY(!ur.ok && ur.locked && ur.code=="STOP_STRATEGY_UNAPPROVED" && ur.reason.contains("未批准"));
        // 失触等触发批准停止策略并锁定，不会恢复为正常。
        ForceControlState invalid=s; invalid.feedbackValid=false;
        QVERIFY(!evaluateForceControl(invalid,env).ok && evaluateForceControl(invalid,env).locked);
    }
    void spindleFeedbackGatesContact()
    {
        SpindleFeedback f; f.valid=true; f.requestedRpm=6000; f.actualRpm=5980; f.timestampMs=1000; f.nowMs=1050; f.maxAgeMs=100;
        const SpindleCheckResult ok=checkSpindleForContact(f,50);
        QVERIFY(ok.contactEntryAllowed && ok.feedbackFresh && !ok.alarm && std::abs(ok.differenceRpm+20)<1e-9);
        SpindleFeedback low=f; low.actualRpm=4000;
        const SpindleCheckResult lr=checkSpindleForContact(low,50);
        QVERIFY(!lr.contactEntryAllowed && lr.code=="SPINDLE_SPEED_NOT_REACHED" && lr.reason.contains("差值"));
        QVERIFY(std::abs(lr.differenceRpm+2000)<1e-9);
        SpindleFeedback stale=f; stale.nowMs=2500;
        const SpindleCheckResult sr=checkSpindleForContact(stale,50);
        QVERIFY(!sr.contactEntryAllowed && !sr.feedbackFresh && sr.code=="SPINDLE_FEEDBACK_STALE");
        SpindleFeedback alarm=f; alarm.driveAlarm=true;
        const SpindleCheckResult ar=checkSpindleForContact(alarm,50);
        QVERIFY(!ar.contactEntryAllowed && ar.alarm && ar.code=="SPINDLE_DRIVE_ALARM");
        SpindleFeedback bad=f; bad.unit="deg/s";
        QVERIFY(!checkSpindleForContact(bad,50).contactEntryAllowed);
    }
    void realPermitReviewAndFault()
    {
        const RealPermitInputs inputs=goodInputs(); RealPermitState st; QStringList reasons;
        QVERIFY2(requestRealStart(inputs,st,&reasons), reasons.join(",").toUtf8().constData());
        QVERIFY(st.running && st.permitActive && !st.fault);
        // 申请启动时任一条件未知/不满足 -> 拒绝并列出。
        for (int idx=0; idx<7; ++idx) {
            RealPermitInputs bad=inputs;
            SafetyInput *arr[7]={&bad.estop,&bad.door,&bad.clamp,&bad.comm,&bad.force,&bad.tool,&bad.spindle};
            arr[idx]->known=false; RealPermitState s2; QStringList rs;
            QVERIFY(!requestRealStart(bad,s2,&rs)); QVERIFY(!s2.running);
            QVERIFY(rs.join(" ").contains("unknown"));
            RealPermitInputs bad2=inputs; arr[idx]=&bad2.estop; (void)arr;
        }
        RealPermitInputs noPf=inputs; noPf.preflightPassed=false; RealPermitState s3;
        QVERIFY(!requestRealStart(noPf,s3));
        // 运行中条件失效/未知：撤销许可、进入故障并停止处理；复位不自动启动。
        RealPermitInputs lost=inputs; lost.door.known=false; bool valid=validateRealRunning(lost,st,&reasons);
        QVERIFY(!valid && !st.permitActive && st.fault && st.stopRequired && !st.running);
        QVERIFY(st.faultReason.contains("door:unknown"));
        QVERIFY(!requestRealStart(inputs,st)); // 故障未复位不能直接重新启动
        resetRealPermit(st);
        QVERIFY(!st.fault && !st.stopRequired && !st.permitActive && !st.running);
        QVERIFY(!st.running); // 复位不自动启动
        resetRealPermit(st);
        QVERIFY(requestRealStart(inputs,st)); // 复位后显式重新申请才允许
    }
    void jobProgressMatchingFeedback()
    {
        JobProgressState st=initializeJobProgress("job-1", {{"op-1",0},{"op-2",5},{"op-3",9}});
        JobOperationFeedback accept{"job-1","op-1",0,"accept",false,""}; auto u=applyJobFeedback(st,accept);
        QVERIFY(u.accepted && !u.advanced && u.state.currentIndex==0 && u.state.currentAccepted); st=u.state;
        JobOperationFeedback repeatAccept{"job-1","op-1",0,"accept",false,""}; u=applyJobFeedback(st,repeatAccept);
        QVERIFY(u.ignored && !u.accepted && u.code=="REPEAT_ACCEPT" && u.state.currentIndex==0);
        JobOperationFeedback wrongJob{"job-2","op-1",0,"complete",true,"f1=10"}; u=applyJobFeedback(st,wrongJob);
        QVERIFY(u.ignored && u.code=="WRONG_JOB" && u.state.completed.empty());
        JobOperationFeedback outOfOrder{"job-1","op-2",5,"complete",true,"f2=20"}; u=applyJobFeedback(st,outOfOrder);
        QVERIFY(u.ignored && u.code=="OUT_OF_ORDER" && u.state.currentIndex==0);
        JobOperationFeedback noEvidence{"job-1","op-1",0,"complete",false,""}; u=applyJobFeedback(st,noEvidence);
        QVERIFY(u.ignored && u.code=="COMPLETION_EVIDENCE_MISSING" && !u.advanced);
        JobOperationFeedback complete{"job-1","op-1",0,"complete",true,"f1=12.5"}; u=applyJobFeedback(st,complete);
        QVERIFY(u.accepted && u.advanced && u.state.currentIndex==1 && u.state.completed.size()==1);
        QCOMPARE(u.state.completed[0].value("segmentIndex").toInt(), 0);
        QCOMPARE(u.state.completed[0].value("processData").toString(), QStringLiteral("f1=12.5"));
        st=u.state;
        // 段号不匹配（同操作名错段）不推进。
        JobOperationFeedback wrongSeg{"job-1","op-2",7,"complete",true,"x"}; u=applyJobFeedback(st,wrongSeg);
        QVERIFY(u.ignored && u.code=="OUT_OF_ORDER" && u.state.currentIndex==1);
        JobOperationFeedback reject{"job-1","op-2",5,"reject",false,""}; u=applyJobFeedback(st,reject);
        QVERIFY(u.ignored && u.code=="OPERATION_REJECTED" && u.state.currentIndex==1);
        JobOperationFeedback complete2{"job-1","op-2",5,"complete",true,"f2=15"};
        u=applyJobFeedback(st,complete2); QVERIFY(u.advanced && u.state.completed.size()==2); st=u.state;
        JobOperationFeedback complete3{"job-1","op-3",9,"complete",true,"f3=20"}; u=applyJobFeedback(st,complete3);
        QVERIFY(u.advanced && u.state.completed.size()==3 && u.state.currentIndex==3);
        u=applyJobFeedback(u.state,complete3); QVERIFY(u.ignored && u.code=="JOB_ALREADY_COMPLETE");
    }
    void interruptionRecoveryNotAutoResume()
    {
        ExecutionCheckpoint cp; cp.jobId="job-1"; cp.taskId="task-1"; cp.lastConfirmedOperationId="op-2";
        cp.lastConfirmedSegmentIndex=5; cp.preflightDigest=QString(64,'a'); cp.stopConfirmed=true;
        DeviceRestartReport r; r.deviceReportedSegmentIndex=5; r.deviceState="STOPPED"; r.actualStateChecked=true;
        r.workpieceVerified=true; r.rePreflightPassed=true; r.rePreflightDigest=QString(64,'a'); r.newAuthorizationValid=true;
        const RecoveryDecision ok=recoverExecutionAfterInterruption(cp,r);
        QVERIFY(ok.canContinue && !ok.autoResumed); QVERIFY(ok.differences.isEmpty());
        ExecutionCheckpoint unconfirmed=cp; unconfirmed.stopConfirmed=false;
        const RecoveryDecision ur=recoverExecutionAfterInterruption(unconfirmed,r);
        QVERIFY(!ur.canContinue && ur.reason.contains("停止未确认"));
        DeviceRestartReport noCheck=r; noCheck.workpieceVerified=false;
        const RecoveryDecision nc=recoverExecutionAfterInterruption(cp,noCheck);
        QVERIFY(!nc.canContinue && nc.requiresWorkpieceCheck && nc.reason.contains("工件"));
        DeviceRestartReport noPre=r; noPre.rePreflightPassed=false;
        const RecoveryDecision np=recoverExecutionAfterInterruption(cp,noPre);
        QVERIFY(!np.canContinue && np.requiresRePreflight && np.reason.contains("重新预检"));
        DeviceRestartReport oldPre=r; oldPre.rePreflightDigest=QString(64,'b');
        QVERIFY(!recoverExecutionAfterInterruption(cp,oldPre).canContinue);
        DeviceRestartReport noAuth=r; noAuth.newAuthorizationValid=false;
        const RecoveryDecision na=recoverExecutionAfterInterruption(cp,noAuth);
        QVERIFY(!na.canContinue && !na.autoResumed && na.reason.contains("授权"));
        DeviceRestartReport diff=r; diff.deviceReportedSegmentIndex=7;
        const RecoveryDecision dr=recoverExecutionAfterInterruption(cp,diff);
        QVERIFY(dr.canContinue && !dr.autoResumed && !dr.differences.isEmpty());
        QVERIFY(dr.differences.join(" ").contains("最后确认段 5"));
    }
    void contactAcceptanceIndependentRecord()
    {
        const ContactAcceptanceRequest req=goodAcceptance();
        const ContactAcceptanceRecord ok=signContactAcceptance(req);
        QVERIFY(ok.signedOk && ok.passed && ok.productionReady && !ok.hardwareValidated);
        QVERIFY(!ok.recordDigest.isEmpty());
        ContactAcceptanceRequest over=req; over.trackingErrorMm=0.9;
        const ContactAcceptanceRecord ov=signContactAcceptance(over);
        QVERIFY(ov.signedOk && !ov.passed && !ov.productionReady && ov.failureReason.contains("跟踪误差"));
        ContactAcceptanceRequest abnormal=req; abnormal.abnormalStopEvents=QStringList{"overforce", "estop"};
        const ContactAcceptanceRecord ab=signContactAcceptance(abnormal);
        QVERIFY(ab.signedOk && !ab.passed && !ab.productionReady && ab.failureReason.contains("异常停止"));
        ContactAcceptanceRequest noEvidence=req; noEvidence.contactTrialEvidencePresent=false; noEvidence.noncontactRecordDigest.clear();
        const ContactAcceptanceRecord ne=signContactAcceptance(noEvidence);
        QVERIFY(!ne.signedOk && !ne.productionReady);
        QVERIFY(!ne.missingEvidence.isEmpty());
        QVERIFY(ne.failureReason.contains("不能标为生产可用"));
        ContactAcceptanceRequest noAuth=req; noAuth.currentAuthorizationValid=false;
        QVERIFY(!signContactAcceptance(noAuth).signedOk);
        ContactAcceptanceRequest badTime=req; badTime.maxTrackingErrorMm=0.0;
        QVERIFY(!signContactAcceptance(badTime).signedOk);
    }
};
QTEST_MAIN(TestExecutionLoop)
#include "tst_grinding_execution_loop.moc"
