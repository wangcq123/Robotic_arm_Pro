#include "sanding_ui/kuka_noncontact_qualification.h"
#include <QTest>
using namespace sanding_ui;
namespace {
IntegrationDossier dossier() {
    IntegrationDossier d; d.robotModel="KR210-R2700-2"; d.simulatedOnly=false;
    for (const char *k : {"control_cabinet","options","project_backup","restore_evidence","protocol_adaptation"})
        d.items.push_back(QualificationDossierItem{QString::fromLatin1(k), "v1.0", true, true, true, "reviewed"});
    return d;
}
OwnershipStopRequest ownershipReq(bool confirmed=true, bool contention=false) {
    OwnershipStopRequest r; r.scenarioId="scenario-1"; r.approvedStopMapKnown=true;
    r.events.push_back({0.0,"permit_granted","rsa"});
    r.events.push_back({1.0,"disconnect","rsa"});
    r.events.push_back({1.1,"revoke","rsa"});
    r.events.push_back({1.2,"stop_request","rsa"});
    if (confirmed) r.events.push_back({1.5,"stop_confirmed","rsa"});
    r.events.push_back({2.0,"reconnect","rsa"});
    if (contention) { r.events.push_back({1.0,"dual_channel_contention","eki"}); r.events.push_back({1.05,"conflict_rejected","eki"}); }
    return r;
}
NoncontactConclusionRequest conclusionReq() {
    NoncontactConclusionRequest r; r.qualificationId="q-1"; r.robotModel="KR210-R2700-2";
    r.dossierValid=true; r.dossierDigest=QString(64,'a'); r.readOnlyCheckPassed=true; r.ownershipStopVerified=true;
    r.cyclePerformancePassed=true; r.fieldTrialRecordPresent=true; r.fieldTrialDigest=QString(64,'b');
    r.fieldTrialPassed=true; r.operatorName="reviewer"; r.date="2026-12-17"; r.scope="noncontact-only";
    r.conclusionText="noncontact qualified"; r.contactMachiningRequested=false; return r;
}
}
class TestKukaQualification : public QObject {
    Q_OBJECT
private slots:
    void dossierFreezeAndMissing()
    {
        const IntegrationDossier d = dossier(); QVariantList issues;
        QVERIFY2(d.validate(&issues), issues.isEmpty()?"":qPrintable(issues.first().toMap().value("message").toString()));
        const DossierValidationResult r = validateIntegrationDossier(d);
        QVERIFY(r.ok && r.stageAdvanceAllowed); QVERIFY(r.missingKeys.isEmpty());
        IntegrationDossier missing = d; missing.robotModel.clear(); missing.items.erase(missing.items.begin()+1);
        missing.items[0].reviewed=false; missing.simulatedOnly=true;
        const DossierValidationResult mr = validateIntegrationDossier(missing);
        QVERIFY(!mr.ok && !mr.stageAdvanceAllowed);
        QVERIFY(mr.missingKeys.contains("robotModel"));
        QVERIFY(mr.missingKeys.contains("options"));
        QVERIFY(mr.missingKeys.contains("simulatedOnly"));
        bool reviewFail=false; for(const QVariant &iv:mr.issues) if(iv.toMap().value("field").toString()=="control_cabinet"||iv.toMap().value("field").toString()=="restore_evidence") reviewFail=true;
        QVERIFY(reviewFail);
        QVERIFY(!mr.toVariant().value("stageAdvanceAllowed").toBool());
    }
    void readOnlyFeedbackNoMotion()
    {
        ReadOnlyFeedbackRequest req; req.readOnlyAuthorizationValid=true; req.motionCommandAttempted=false;
        req.expectedAxisOrder="A1,A2,A3,A4,A5,A6"; req.actualAxisOrder=req.expectedAxisOrder;
        req.expectedUnit="deg"; req.actualUnit="deg"; req.expectedCoordinateFrame="base"; req.actualCoordinateFrame="base";
        req.expectedFlangeSource="eki"; req.actualFlangeSource="eki"; req.feedbackAgeMs=20; req.maxFeedbackAgeMs=100;
        const ReadOnlyFeedbackResult ok = verifyReadOnlyFeedback(req);
        QVERIFY(ok.ok && ok.feedbackUsable && !ok.stale && ok.motionCommandsSent==0);
        ReadOnlyFeedbackRequest dev = req; dev.actualAxisOrder="A2,A1,A3,A4,A5,A6"; dev.actualFlangeSource="joint";
        const ReadOnlyFeedbackResult dr = verifyReadOnlyFeedback(dev);
        QVERIFY(!dr.ok && !dr.feedbackUsable && dr.motionCommandsSent==0);
        QVERIFY(dr.deviations.contains("axisOrder") && dr.deviations.contains("flangeSource"));
        ReadOnlyFeedbackRequest stale = req; stale.feedbackAgeMs=200;
        const ReadOnlyFeedbackResult sr = verifyReadOnlyFeedback(stale);
        QVERIFY(!sr.ok && sr.stale && sr.staleBehaviorRecorded && !sr.feedbackUsable);
        QVERIFY(sr.issues.first().toMap().value("code").toString()=="READONLY_FEEDBACK_STALE");
        ReadOnlyFeedbackRequest unauthorized = req; unauthorized.readOnlyAuthorizationValid=false;
        QVERIFY(!verifyReadOnlyFeedback(unauthorized).ok);
        ReadOnlyFeedbackRequest motion = req; motion.motionCommandAttempted=true;
        const ReadOnlyFeedbackResult mr = verifyReadOnlyFeedback(motion);
        QVERIFY(!mr.ok && mr.motionCommandsSent==0);
    }
    void ownershipStopAndContention()
    {
        const OwnershipStopResult ok = verifyOwnershipStopEvidence(ownershipReq(true,false));
        QVERIFY2(ok.ok, ok.issues.isEmpty()?"":qPrintable(ok.issues.first().toMap().value("message").toString()));
        QVERIFY(ok.permitRevoked && ok.stopRequested && ok.stopConfirmed && !ok.locked && ok.reconnectNoResume);
        QCOMPARE(ok.motionCommandsAfterRevoke,0); QVERIFY(!ok.evidenceDigest.isEmpty());
        // 停止未确认：保持锁定、不报告已停止。
        OwnershipStopRequest unconfirmed = ownershipReq(false,false);
        const OwnershipStopResult ur = verifyOwnershipStopEvidence(unconfirmed);
        QVERIFY(!ur.ok && ur.locked && !ur.stopConfirmed && ur.stopRequested);
        bool stopIssue=false; for(const QVariant &iv:ur.issues) if(iv.toMap().value("code").toString()=="STOP_UNCONFIRMED_LOCKED") stopIssue=true;
        QVERIFY(stopIssue);
        // 重连后自动续跑/运动命令：拒绝并记录。
        OwnershipStopRequest resume = ownershipReq(true,false); resume.events.push_back({2.1,"resume_attempt","rsa"});
        const OwnershipStopResult rr = verifyOwnershipStopEvidence(resume);
        QVERIFY(!rr.ok && !rr.reconnectNoResume);
        QVERIFY(rr.motionCommandsAfterRevoke>=1);
        // 双通道竞争：需拒绝且不排队。
        OwnershipStopRequest contention = ownershipReq(true,true);
        const OwnershipStopResult cr = verifyOwnershipStopEvidence(contention);
        QVERIFY2(cr.ok, cr.issues.isEmpty()?"":qPrintable(cr.issues.first().toMap().value("message").toString()));
        QVERIFY(cr.dualContentionRejected && cr.motionCommandsAfterRevoke==0);
        OwnershipStopRequest notRejected = ownershipReq(true,true); notRejected.events.pop_back();
        const OwnershipStopResult nr = verifyOwnershipStopEvidence(notRejected);
        QVERIFY(!nr.ok && !nr.dualContentionRejected);
        OwnershipStopRequest noRevoke = ownershipReq(true,false); noRevoke.events.erase(noRevoke.events.begin()+2);
        noRevoke.events.erase(noRevoke.events.begin()+2); noRevoke.events.erase(noRevoke.events.begin()+2);
        QVERIFY(!verifyOwnershipStopEvidence(noRevoke).ok);
        OwnershipStopRequest empty; empty.scenarioId="x";
        QVERIFY(!verifyOwnershipStopEvidence(empty).ok);
    }
    void cyclePerformanceAndFieldTrialGate()
    {
        CyclePerformanceInput in; in.profileId="cycle-v1"; in.approvedDurationSec=60; in.testedDurationSec=60;
        in.sentCount=100; in.lateCount=2; in.dropCount=1; in.latenciesMs.resize(100);
        for(int i=0;i<100;++i) in.latenciesMs[size_t(i)]=1.0+i*0.1;
        in.maxP95Ms=15; in.maxP99Ms=15; in.maxLatencyMs=20; in.maxLateRatio=0.1; in.maxDropRatio=0.1;
        const CyclePerformanceResult ok = evaluateCyclePerformance(in);
        QVERIFY2(ok.ok, qPrintable(ok.reason)); QVERIFY(ok.dataSufficient && ok.sampleCount==100);
        QVERIFY(ok.p95Ms<ok.p99Ms && ok.p99Ms<ok.maximumMs);
        CyclePerformanceInput shortDur=in; shortDur.testedDurationSec=30;
        QVERIFY(!evaluateCyclePerformance(shortDur).ok);
        CyclePerformanceInput noThreshold=in; noThreshold.maxP95Ms=0;
        const CyclePerformanceResult nt=evaluateCyclePerformance(noThreshold); QVERIFY(!nt.ok);
        QVERIFY(!nt.exceeded.isEmpty());
        CyclePerformanceInput exceed=in; exceed.maxLatencyMs=5;
        QVERIFY(!evaluateCyclePerformance(exceed).ok);
        CyclePerformanceInput late=in; late.lateCount=20;
        QVERIFY(!evaluateCyclePerformance(late).ok);
        CyclePerformanceInput noData=in; noData.latenciesMs.clear();
        QVERIFY(!evaluateCyclePerformance(noData).ok);

        FieldTrialRequest fr; fr.trialId="trial-1"; fr.currentAuthorizationValid=true; fr.authorizationId="auth-1";
        fr.spindleOffEvidencePresent=true; fr.spindleOffEvidenceId="spindle-off-1";
        fr.dedicatedNoncontactPreflightPassed=true; fr.preflightDigest=QString(64,'c');
        fr.preflightContainsContactSegments=false; fr.safetyPermitReady=true;
        const FieldTrialDecision okTrial=restrictFieldTrial(fr);
        QVERIFY2(okTrial.dispatchAllowed, okTrial.missingReasons.join(",").toUtf8().constData());
        QVERIFY(!okTrial.hardwareValidated);
        FieldTrialRequest noAuth=fr; noAuth.currentAuthorizationValid=false;
        const FieldTrialDecision na=restrictFieldTrial(noAuth);
        QVERIFY(!na.dispatchAllowed && na.missingReasons.join(" ").contains("授权"));
        FieldTrialRequest noSpindle=fr; noSpindle.spindleOffEvidencePresent=false;
        QVERIFY(!restrictFieldTrial(noSpindle).dispatchAllowed && restrictFieldTrial(noSpindle).missingReasons.join(" ").contains("主轴"));
        FieldTrialRequest contact=fr; contact.preflightContainsContactSegments=true;
        QVERIFY(!restrictFieldTrial(contact).dispatchAllowed && restrictFieldTrial(contact).missingReasons.join(" ").contains("接触"));
        FieldTrialRequest noPreflight=fr; noPreflight.dedicatedNoncontactPreflightPassed=false;
        QVERIFY(!restrictFieldTrial(noPreflight).dispatchAllowed);
        FieldTrialRequest noSafety=fr; noSafety.safetyPermitReady=false;
        QVERIFY(!restrictFieldTrial(noSafety).dispatchAllowed);
    }
    void signConclusionCannotApproveContact()
    {
        const NoncontactConclusionRequest req=conclusionReq();
        const NoncontactQualificationRecord rec=signNoncontactConclusion(req);
        QVERIFY(rec.signedOk); QVERIFY(!rec.hardwareValidated);
        QVERIFY(!rec.contactMachiningApproved && !rec.productionReleaseApproved);
        QVERIFY(!rec.recordDigest.isEmpty());
        QCOMPARE(rec.toVariant().value("contactMachiningApproved").toBool(), false);
        NoncontactConclusionRequest contact=req; contact.contactMachiningRequested=true;
        const NoncontactQualificationRecord cr=signNoncontactConclusion(contact);
        QVERIFY(!cr.signedOk && !cr.contactMachiningApproved);
        NoncontactConclusionRequest missing=req; missing.dossierValid=false; missing.readOnlyCheckPassed=false;
        missing.operatorName.clear(); missing.date.clear(); missing.scope.clear();
        const NoncontactQualificationRecord mr=signNoncontactConclusion(missing);
        QVERIFY(!mr.signedOk && mr.recordDigest.isEmpty());
        QVERIFY(mr.missingPrerequisites.join(" ").contains("联调资料"));
        QVERIFY(mr.missingPrerequisites.join(" ").contains("只读"));
        QVERIFY(mr.missingPrerequisites.join(" ").contains("签署人员"));
        NoncontactConclusionRequest noField=req; noField.fieldTrialRecordPresent=false;
        QVERIFY(!signNoncontactConclusion(noField).signedOk);
    }
};
QTEST_MAIN(TestKukaQualification)
#include "tst_kuka_qualification.moc"
