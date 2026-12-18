#include "sanding_ui/planning_ui_support.h"
#include <QJsonDocument>
#include <QCryptographicHash>
#include <QTest>
using namespace sanding_ui;
namespace {
PlanningParameterSnapshot snap(const QString &id, double x=0.0, const QString &src="file")
{
    PlanningParameterSnapshot s; s.snapshotId=id; s.source=src; s.unit="mm_deg";
    s.values={{ "baseToWorkpiece", QVariantMap{{"translation",QVariantList{x,0,0}}}},
        {"tcpToFlange",QVariantMap{{"translation",QVariantList{0,0,50}}}},
        {"tool",QVariantMap{{"wearVersion","wear-1"}}},
        {"profile",QVariantMap{{"profileId","p1"}}},
        {"startJoints",QVariantList{10,25,30,5,40,20}},
        {"cycleTimeSec",0.01},
        {"limits",QVariantList{QVariantMap{{"minPosition",-180},{"maxPosition",180},{"maxVelocity",10},{"maxAcceleration",10000},{"maxJerk",1e8}},
            QVariantMap{{"minPosition",-180},{"maxPosition",180},{"maxVelocity",10},{"maxAcceleration",10000},{"maxJerk",1e8}},
            QVariantMap{{"minPosition",-180},{"maxPosition",180},{"maxVelocity",10},{"maxAcceleration",10000},{"maxJerk",1e8}},
            QVariantMap{{"minPosition",-180},{"maxPosition",180},{"maxVelocity",10},{"maxAcceleration",10000},{"maxJerk",1e8}},
            QVariantMap{{"minPosition",-180},{"maxPosition",180},{"maxVelocity",10},{"maxAcceleration",10000},{"maxJerk",1e8}},
            QVariantMap{{"minPosition",-180},{"maxPosition",180},{"maxVelocity",10},{"maxAcceleration",10000},{"maxJerk",1e8}}}},
        {"scene",QVariantMap{{"sceneId","s1"}}}};
    s.digest.clear(); return s;
}
}
class TestPlanningUiSupport : public QObject {
    Q_OBJECT
private slots:
    void parameterSnapshotAndSources()
    {
        const PlanningSourceReview r=reviewPlanningSources(false,false);
        const QVariantMap rm=r.toVariant(); QVERIFY(!rm.value("ok").toBool());
        QVERIFY(rm.value("missing").toList().contains("handEyeTime"));
        QVERIFY(rm.value("missing").toList().contains("tcpOrientation"));
        QStringList reasonText; for (const QVariant &rv : rm.value("reasons").toList()) reasonText << rv.toString();
        QVERIFY(reasonText.join(" ").contains("零旋转"));
        const PlanningSourceReview ok=reviewPlanningSources(true,true,"hand-eye-1","tool-1");
        QVERIFY(ok.toVariant().value("ok").toBool());
        PlanningParameterSnapshot current=snap("s0"); QVariantList issues;
        QVERIFY(current.validate(&issues));
        // 文件超限、缺轴、单位不符：保留原快照，不混用部分参数。
        const QByteArray good=QJsonDocument::fromVariant(snap("s1").toVariant()).toJson();
        const ParameterFileResult tooBig=importPlanningParameterFile(good,16,current);
        QVERIFY(!tooBig.ok && tooBig.code=="PARAM_FILE_TOO_LARGE" && tooBig.preservedOriginal && tooBig.snapshot.snapshotId=="s0");
        QVariantMap badMap=snap("s2").toVariant(); badMap["unit"]="m";
        const ParameterFileResult badUnit=importPlanningParameterFile(QJsonDocument::fromVariant(badMap).toJson(),8192,current);
        QVERIFY(!badUnit.ok && badUnit.preservedOriginal && badUnit.snapshot.snapshotId=="s0");
        QVERIFY(!badUnit.issues.isEmpty());
        badMap=snap("s2").toVariant(); auto vals=badMap.value("values").toMap(); vals["startJoints"]=QVariantList{1,2,3}; badMap["values"]=vals;
        const ParameterFileResult badAxis=importPlanningParameterFile(QJsonDocument::fromVariant(badMap).toJson(),8192,current);
        QVERIFY(!badAxis.ok && badAxis.issues.first().toMap().value("code").toString()=="PARAM_AXIS_MISSING");
        const ParameterFileResult imported=importPlanningParameterFile(good,8192,current);
        QVERIFY(imported.ok && imported.snapshot.snapshotId=="s1" && !imported.preservedOriginal);
        // 应用差异并撤销下游报告；取消保留原快照；恢复不带确认/许可。
        PlanningParameterSnapshot draft=imported.snapshot; draft.values["tool"]=QVariantMap{{"wearVersion","wear-2"}};
        const ParameterApplyResult applied=applyPlanningParameterSnapshot(current,draft,"report-1",false);
        QVERIFY(applied.ok && applied.reportInvalidated && !applied.confirmationCarried && !applied.permissionCarried);
        QVERIFY(!applied.differences.isEmpty());
        QVERIFY(!applied.applied.confirmed && !applied.applied.permissionGranted);
        const ParameterApplyResult cancelled=applyPlanningParameterSnapshot(current,imported.snapshot,"report-1",true);
        QVERIFY(cancelled.ok && cancelled.applied.snapshotId=="s0" && cancelled.differences.isEmpty());
        QVERIFY(!applyPlanningParameterSnapshot(current,PlanningParameterSnapshot{},"r",false).ok);
    }
    void modelViewBindingHierarchyAndLateLoad()
    {
        Kr210ModelProfile p; p.profileId="p"; p.robotModel="KR210-R2700-2"; p.externalAxesConfig="none"; p.simulated=false;
        p.links={{Kr210Link{100,400,90,0},Kr210Link{400,0,0,0},Kr210Link{50,0,90,0},Kr210Link{0,420,-90,0},Kr210Link{0,0,90,0},Kr210Link{0,100,0,0}}};
        p.minDeg={{-180,-120,-150,-180,-120,-180}}; p.maxDeg={{180,120,150,180,120,180}};
        ModelViewBinding b; b.profile=p; b.tcpToFlange=RigidPose::fromTaylorAngles(0,0,100,0,0,0,"tcp","flange"); b.zeroConvention="DH-theta0";
        QVariantList issues; QVERIFY(b.validate(&issues));
        const KrJointVector q{{10,25,30,5,40,20}};
        const ModelViewFrame f=sampleModelViewFrame(b,q,1.25);
        QVERIFY(f.valid && f.timeSec==1.25 && f.linkPoses.size()==6 && f.baseFrame=="base" && f.workpieceFrame=="workpiece");
        const auto expected=forwardKinematics(p,q,&b.tcpToFlange);
        QVERIFY(std::abs(f.baseToTcp.translation[0]-expected.baseToTcp.translation[0])<1e-6);
        for(int j=0;j<6;++j){ const ModelHierarchyCheck h=checkModelJointHierarchy(b,q,j,5.0);
            QVERIFY2(h.ok,qPrintable(h.error)); QVERIFY(h.upstreamMaxErrorMm<1e-6);
            QVERIFY(h.downstreamMaxErrorMm>1e-3);
        }
        ModelViewBinding missing=b; missing.zeroConvention.clear(); missing.profile.externalAxesConfig.clear(); missing.profile.links[1].aMm=std::numeric_limits<double>::quiet_NaN();
        QVERIFY(!missing.validate(&issues)); QVERIFY(issues.size()>=2);
        // 迟到模型隔离与失败重试。
        ModelLoadGate gate; const auto t1=gate.begin("model-A"); const auto t2=gate.begin("model-B");
        QVERIFY(!gate.accepts(t1) && gate.accepts(t2));
        QVERIFY(!gate.finish(t1,"model-A",true));
        QVERIFY(gate.finish(t2,"model-B",false) && gate.canRetry() && !gate.loading());
        const auto t3=gate.begin("model-B"); QVERIFY(gate.accepts(t3) && gate.finish(t3,"model-B",true));
    }
    void collisionSceneViolationAuthorizationAndAvoidance()
    {
        CollisionScene s; s.sceneId="scene"; s.units="mm"; s.frame="base"; s.geometryVersion="g1";
        s.linkRadiiMm={{8,8,7,7,6,6}}; s.baseRadiusMm=20; s.toolRadiusMm=10; s.toolEffectiveLengthMm=20;
        s.spindleRadiusMm=8; s.spindleStartFraction=0; s.spindleEndFraction=0.5;
        const CollisionSceneAudit bad=auditCollisionScene(s);
        QVERIFY(!bad.ok && bad.unknownSpace && !bad.missingObjects.isEmpty());
        QVERIFY(bad.toVariant().value("unknownSpace").toBool());
        s.objects.push_back(CollisionObject{"fixture-1","fixture",CollisionShapeType::Box,RigidPose::fromTaylorAngles(0,0,900,0,0,0,"fixture-1","base"),{{100,100,10}},0,0,{},{}});
        s.objects.push_back(CollisionObject{"wp-1","workpiece",CollisionShapeType::Box,RigidPose::fromTaylorAngles(0,0,900,0,0,0,"wp-1","base"),{{50,50,10}},0,0,{},{}});
        const CollisionSceneAudit good=auditCollisionScene(s); QVERIFY(good.ok && !good.unknownSpace);
        CollisionCheckResult cr; cr.ok=true; cr.sceneComplete=true; cr.collisionFree=false;
        CollisionViolation v; v.objectA="tool_effective"; v.objectB="wp-1"; v.code="UNAUTHORIZED_TOOL_CONTACT"; v.segmentIndex=3; v.pathIndexStart=10; v.pathIndexEnd=20; v.minimumClearanceMm=-1.2; v.message="越过授权"; cr.violations.push_back(v);
        std::vector<CollisionMotionWaypoint> wps; CollisionMotionWaypoint w; w.pathIndex=15; w.joints={{1,2,3,4,5,6}}; w.segmentIndex=3; w.segmentType="transition"; wps.push_back(w);
        const ViolationSelection sel=selectCollisionViolation(cr,wps,0);
        QVERIFY(sel.ok && sel.hasPose && sel.segmentIndex==3 && sel.pathIndexStart==10 && sel.pathIndexEnd==20 && sel.minimumClearanceMm==-1.2);
        QCOMPARE(sel.toVariant().value("poseJoints").toList().first().toInt(),1);
        QVERIFY(!selectCollisionViolation(cr,wps,5).ok);
        const ContactAuthorizationAudit audit=auditContactAuthorization(cr,{});
        QVERIFY(!audit.ok && !audit.unauthorized.isEmpty());
        QVERIFY(!audit.toVariant().value("authorizationDiff").toMap().value("unauthorized").toList().isEmpty());
        CollisionAvoidanceResult ar; ar.ok=true; ar.handoffAllowed=true; ar.contactPreserved=true; ar.collisionFree=true; ar.kinematicsRevalidated=true; ar.addedViaCount=1;
        ar.preCheck.minimumClearanceMm=-1.0; ar.postCheck.minimumClearanceMm=5.0; ar.postCheck.collisionFree=true;
        CollisionMotionWaypoint via; via.isVia=true; via.joints={{2,2,3,4,5,6}}; via.segmentIndex=1; via.segmentType="transition"; ar.waypoints={w,via};
        const AvoidanceComparison cmp=compareAvoidance({w},ar);
        QVERIFY(cmp.ok && cmp.canAdopt && cmp.changed && cmp.addedViaCount==1 && cmp.contactPreserved && cmp.collisionFreeAfter);
        QVERIFY(cmp.minimumClearanceAfterMm>cmp.minimumClearanceBeforeMm);
        QVERIFY(!cmp.addedViaPoints.isEmpty());
        bool adoptOk=false; QString reason; const auto adopted=adoptAvoidanceWaypoints(ar,adoptOk,reason);
        QVERIFY(adoptOk && adopted.size()==2);
        CollisionAvoidanceResult noPath; noPath.ok=false; noPath.error="绕行空间不足，禁止直连端点回退";
        const AvoidanceComparison nc=compareAvoidance({w},noPath); QVERIFY(!nc.ok && !nc.canAdopt && nc.reason.contains("禁止直连"));
        const auto none=adoptAvoidanceWaypoints(noPath,adoptOk,reason); QVERIFY(!adoptOk && none.empty());
    }
    void timedSimulationConsoleStagesIssuesAndReport()
    {
        TimedTrajectoryResult timed; timed.ok=true; timed.status="PLANNED"; timed.cycleTimeSec=0.01; timed.totalDurationSec=1.0;
        TimedTrajectorySample s0; s0.timeSec=0; s0.joints={{10,20,30,0,40,10}}; s0.segmentType="approach"; s0.segmentIndex=0;
        TimedTrajectorySample s1; s1.timeSec=0.5; s1.joints={{11,20,30,0,40,10}}; s1.segmentType="contact"; s1.segmentIndex=1;
        TimedTrajectorySample s2; s2.timeSec=1.0; s2.joints={{12,20,30,0,40,10}}; s2.segmentType="transition"; s2.segmentIndex=2;
        timed.samples={s0,s1,s2}; timed.maxProcessSpeedDeviationRatio=0;
        TimedPreflightResult pre; pre.ok=true; pre.preflightPassed=false; pre.exportAllowed=false; pre.totalDurationSec=1.0;
        pre.issues.push_back(QVariantMap{{"code","INTERP_VELOCITY_LIMIT"},{"axis","J1"},{"constraint","velocity"},{"timeStartSec",0.5},{"timeEndSec",0.6},{"message","速度超限"}});
        TimedSimulationConsole con;
        QVERIFY(con.load(timed,pre,nullptr,nullptr));
        QVERIFY(con.loaded && !con.confirmAllowed && con.stages.size()==3);
        QCOMPARE(con.stages[0].colorToken,QStringLiteral("yellow"));
        QCOMPARE(con.stages[1].colorToken,QStringLiteral("green"));
        QCOMPARE(con.stages[2].colorToken,QStringLiteral("purple"));
        QCOMPARE(con.stages[1].label,QStringLiteral("接触"));
        const QString digest=con.trajectoryDigest;
        con.player.play(); con.player.advance(0.25); con.player.setRate(2.0); con.player.advance(0.1);
        QVERIFY(std::abs(con.player.currentTimeSec()-0.45)<1e-9);
        con.player.pause(); con.player.step(0.05); QVERIFY(std::abs(con.player.currentTimeSec()-0.5)<1e-9);
        QCOMPARE(con.trajectoryDigest,digest);
        const auto frame=con.currentFrame(); QCOMPARE(frame.value("segmentType").toString(),QStringLiteral("contact"));
        const auto sel=con.seekToIssue(0);
        QVERIFY(sel.value("ok").toBool() && std::abs(sel.value("timeSec").toDouble()-0.5)<1e-9);
        QCOMPARE(sel.value("axis").toString(),QStringLiteral("J1")); QCOMPARE(sel.value("constraint").toString(),QStringLiteral("velocity"));
        QVERIFY(!sel.value("confirmAllowed").toBool() && !con.confirmAllowed);
        QVERIFY(std::abs(con.player.currentTimeSec()-0.5)<1e-9);
        TimedPreflightReport report; report.reportId="r1"; report.jobId="j1"; report.createdAt="now"; report.passed=true; report.exportAllowed=true; report.mode="offline"; report.conclusion="OFFLINE"; report.bindings={{"trajectory","t1"},{"tool","tool1"},{"scene","s1"},{"limits","l1"},{"algorithm","a1"}};
        QVariantMap core{{"reportId",report.reportId},{"jobId",report.jobId},{"passed",report.passed},{"mode",report.mode},{"bindings",report.bindings}};
        report.reportDigest=QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(core).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
        TimedPreflightContext ctx{"t1","tool1","s1","l1","a1",false};
        QVERIFY(con.validateReport(report,ctx).value("valid").toBool());
        QVERIFY(!con.validateReport(report,ctx).value("usableForRealMachine").toBool());
        TimedPreflightContext changed=ctx; changed.toolDigest="tool2";
        const auto stale=con.validateReport(report,changed); QVERIFY(!stale.value("valid").toBool()); QVERIFY(stale.value("code").toString()=="REPORT_STALE");
        QVERIFY(!stale.value("differences").toList().isEmpty());
        QVERIFY(con.closePage() && !con.loaded && con.status.contains("关闭"));
    }
};
QTEST_MAIN(TestPlanningUiSupport)
#include "tst_planning_ui_support.moc"
