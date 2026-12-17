/**
 * @file tst_timed_preview.cpp
 * @brief V1.20 轨迹定时与三维预检离线回归。
 */
#include "sanding_ui/timed_grinding_preview.h"
#include <QTest>
#include <cmath>

using namespace sanding_ui;

namespace {
MotionLimits limits()
{
    MotionLimits m;
    for (int i = 0; i < kJointCount; ++i) {
        auto &a = m.axis[size_t(i)];
        a.minPosition = -200.0; a.maxPosition = 200.0; a.maxVelocity = 1000.0;
        a.maxAcceleration = 1e9; a.maxJerk = 1e12; a.valid = true;
    }
    return m;
}
Kr210ModelProfile profile()
{
    Kr210ModelProfile p;
    p.profileId = "timed-fixture"; p.robotModel = "KR210-R2700-2"; p.externalAxesConfig = "none";
    p.simulated = false; p.links = {{Kr210Link{100,400,90,0}, Kr210Link{400,0,0,0}, Kr210Link{50,0,90,0},
        Kr210Link{0,420,-90,0}, Kr210Link{0,0,90,0}, Kr210Link{0,100,0,0}}};
    p.minDeg = {{-180,-120,-150,-180,-120,-180}}; p.maxDeg = {{180,120,150,180,120,180}};
    p.softLimitMarginDeg = 1.0; p.maxJointStepDeg = 320.0; p.positionToleranceMm = 0.5; p.rotationToleranceDeg = 0.5;
    p.maxSolutionsPerPoint = 1; p.maxSeedAttempts = 4; p.maxIterations = 60;
    return p;
}
CollisionScene sceneFar()
{
    CollisionScene s; s.sceneId = "timed-scene"; s.units = "mm"; s.frame = "base"; s.geometryVersion = "env-v1";
    s.linkRadiiMm = {{8,8,7,7,6,6}}; s.baseRadiusMm = 20; s.toolRadiusMm = 10; s.toolEffectiveLengthMm = 20;
    s.spindleRadiusMm = 8; s.spindleStartFraction = 0; s.spindleEndFraction = 0.5;
    CollisionObject fix; fix.id = "fixture-1"; fix.category = "fixture"; fix.shape = CollisionShapeType::Box;
    fix.pose = RigidPose::fromTaylorAngles(0,0,900,0,0,0,"fixture-1","base"); fix.halfExtents = {{300,300,20}};
    CollisionObject wp; wp.id = "wp-1"; wp.category = "workpiece"; wp.shape = CollisionShapeType::Box;
    wp.pose = RigidPose::fromTaylorAngles(0,0,900,0,0,0,"wp-1","base"); wp.halfExtents = {{100,100,10}};
    s.objects = {fix, wp}; return s;
}
TimedMotionPoint point(const KrJointVector &q, const QString &type, int seg, double length = 0.0, double speed = 0.0)
{
    TimedMotionPoint p; p.joints = q; p.segmentType = type; p.segmentIndex = seg;
    p.targetId = type == "contact" ? "wp-1" : ""; p.workObjectId = type == "contact" ? "wp-1" : "";
    p.pathLengthMm = length; p.hasPathLength = length > 0.0; p.processSpeedTargetMmS = speed; return p;
}
TimedTrajectoryRequest timedRequest()
{
    TimedTrajectoryRequest req;
    req.jobId = "job-1"; req.pathDigest = QString(64, 'a'); req.toolDigest = QString(64, 'b'); req.limitsProfile = "kr210-test";
    req.cycleTimeSec = 0.01; req.limits = limits(); req.hasProcessSpeed = true; req.processSpeedTargetMmS = 80.0;
    req.maxProcessSpeedDeviationRatio = 0.2; req.maxDurationSec = 100.0;
    req.waypoints = {point({{10,20,25,0,40,10}}, "contact", 0, 80.0), point({{11,20,25,0,40,10}}, "transition", 0),
                     point({{15,22,25,0,40,10}}, "transition", 1)};
    return req;
}
}

class TestTimedPreview : public QObject {
    Q_OBJECT
private slots:
    void timelineGenerationAndRejects()
    {
        const TimedTrajectoryRequest req = timedRequest();
        const TimedTrajectoryResult r = planTimedTrajectory(req);
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(r.handoffAllowed && !r.hardwareValidated);
        QVERIFY(r.totalDurationSec > 0.0);
        QVERIFY(r.samples.size() == 3);
        QVERIFY(r.samples[0].timeSec == 0.0);
        QVERIFY(r.samples[1].timeSec > r.samples[0].timeSec);
        QVERIFY(r.samples[2].timeSec > r.samples[1].timeSec);
        QVERIFY(std::abs(r.samples[1].timeSec - 1.0) < 1e-6); // 80mm / 80mm/s 整周期
        QVERIFY(r.maxProcessSpeedDeviationRatio <= req.maxProcessSpeedDeviationRatio + 1e-9);
        QVERIFY(r.metrics.value("timeKnown").toBool());
        QVERIFY(r.metrics.value("estimatedTimeSec").toDouble() > 0.0);
        QString error; QVERIFY2(r.validate(error, true), qPrintable(error));
        TimedTrajectoryResult parsed;
        QVERIFY2(TimedTrajectoryResult::fromVariant(r.toVariant(), parsed, error), qPrintable(error));
        QCOMPARE(parsed.samples.size(), r.samples.size());

        // 无法满足约束：总工时上限、非法周期、工艺速度偏差超限。
        TimedTrajectoryRequest tooShort = req; tooShort.maxDurationSec = 0.5;
        const TimedTrajectoryResult tr = planTimedTrajectory(tooShort);
        QVERIFY(!tr.ok && !tr.handoffAllowed);
        QCOMPARE(tr.status, QStringLiteral("BLOCKED"));
        QCOMPARE(tr.issues.first().toMap().value("code").toString(), QStringLiteral("TIMELINE_DURATION_EXCEEDED"));
        TimedTrajectoryRequest badCycle = req; badCycle.cycleTimeSec = 0.0;
        QVERIFY(!planTimedTrajectory(badCycle).ok);
        TimedTrajectoryRequest speedBad = req;
        speedBad.cycleTimeSec = 0.1; speedBad.waypoints[0].pathLengthMm = 0.5; speedBad.waypoints[0].hasPathLength = true;
        speedBad.processSpeedTargetMmS = 100.0; speedBad.maxProcessSpeedDeviationRatio = 0.1;
        const TimedTrajectoryResult sb = planTimedTrajectory(speedBad);
        QVERIFY(!sb.ok);
        QCOMPARE(sb.issues.first().toMap().value("code").toString(), QStringLiteral("TIMELINE_SPEED_DEVIATION"));
        QVERIFY(sb.issues.first().toMap().value("constraint").toString() == "processSpeed");
    }

    void preflightMidInterpolationViolation()
    {
        const TimedTrajectoryRequest base = timedRequest();
        TimedTrajectoryResult timed = planTimedTrajectory(base);
        QVERIFY(timed.ok);
        TimedPreflightRequest pre;
        pre.timed = timed; pre.limits = limits(); pre.scene = sceneFar(); pre.profile = profile();
        pre.sceneDigestExpected = collisionSceneDigest(pre.scene);
        pre.interpolationCheckSamples = 4; pre.collisionSampleStepDeg = 1.0;
        const TimedPreflightResult passed = runTimedPreflight(pre);
        QVERIFY2(passed.preflightPassed, qPrintable(passed.error));
        QVERIFY(passed.exportAllowed && passed.handoffAllowed && passed.discretePassed && passed.interpolationPassed && passed.collisionFree);
        QString error;
        QVERIFY2(passed.validate(error, true), qPrintable(error));

        // 离散点合格但插补中途速度越限：轴、时间区间、约束被列出，禁止导出通过。
        TimedTrajectoryResult mutated = timed;
        mutated.samples[1].timeSec = 0.0001; // 离散点位置仍在限位内，但时间过短导致插值速度超限
        mutated.totalDurationSec = mutated.samples[2].timeSec;
        TimedPreflightRequest velReq = pre; velReq.timed = mutated;
        velReq.limits = limits();
        for (int i = 0; i < kJointCount; ++i) velReq.limits.axis[size_t(i)].maxVelocity = 2.0;
        const TimedPreflightResult vel = runTimedPreflight(velReq);
        QVERIFY(!vel.preflightPassed && !vel.exportAllowed && !vel.handoffAllowed);
        QVERIFY(vel.discretePassed);
        QVERIFY(!vel.interpolationPassed);
        QVERIFY(!vel.issues.isEmpty());
        bool axisIssue = false;
        for (const QVariant &iv : vel.issues) {
            const QVariantMap m = iv.toMap();
            if (m.value("constraint").toString() == "velocity" && !m.value("axis").toString().isEmpty() &&
                m.value("timeEndSec").toDouble() > m.value("timeStartSec").toDouble()) axisIssue = true;
        }
        QVERIFY(axisIssue);
        QVERIFY(!vel.validate(error, true));

        // 离散点合格但插补中途碰撞：列出对象对与时间区间，禁止导出通过。
        KrJointVector qA = {{10,20,25,0,40,10}}, qB = qA; qB[1] += 10.0; qB[0] += 4.0;
        TimedTrajectoryResult colTimed;
        TimedTrajectoryRequest colReq = base; colReq.hasProcessSpeed = false;
        colReq.waypoints = {point(qA, "transition", 0), point(qB, "transition", 1)};
        colTimed = planTimedTrajectory(colReq); QVERIFY2(colTimed.ok, qPrintable(colTimed.error));
        KrJointVector qMid; for (int j = 0; j < 6; ++j) qMid[size_t(j)] = (qA[size_t(j)] + qB[size_t(j)]) * 0.5;
        const auto fkMid = forwardKinematics(profile(), qMid, nullptr);
        CollisionScene obs = sceneFar();
        CollisionObject s; s.id = "support-1"; s.category = "support"; s.shape = CollisionShapeType::Sphere;
        s.pose = RigidPose::fromTaylorAngles(fkMid.linkPoses[2].translation[0], fkMid.linkPoses[2].translation[1],
                                             fkMid.linkPoses[2].translation[2], 0,0,0,"support-1","base");
        s.radius = 25.0; obs.objects.push_back(s);
        TimedPreflightRequest colPre = pre; colPre.timed = colTimed; colPre.scene = obs;
        colPre.sceneDigestExpected = collisionSceneDigest(obs);
        const TimedPreflightResult col = runTimedPreflight(colPre);
        QVERIFY(!col.preflightPassed && !col.exportAllowed && !col.handoffAllowed);
        QVERIFY(col.discretePassed);
        QVERIFY(!col.collisionFree);
        bool objectIssue = false;
        for (const QVariant &iv : col.issues) {
            const QVariantMap m = iv.toMap();
            if (m.value("constraint").toString() == "collision" && !m.value("objectA").toString().isEmpty() &&
                !m.value("objectB").toString().isEmpty()) objectIssue = true;
        }
        QVERIFY(objectIssue);
        // 场景不完整/环境变化/硬件验收伪造均不通过。
        TimedPreflightRequest incomplete = pre; incomplete.scene.objects.clear();
        incomplete.sceneDigestExpected.clear();
        const TimedPreflightResult inc = runTimedPreflight(incomplete);
        QVERIFY(!inc.preflightPassed && !inc.sceneComplete && !inc.exportAllowed);
        TimedPreflightRequest env = pre; env.sceneDigestExpected = QString(64, 'z');
        QVERIFY(!runTimedPreflight(env).preflightPassed);
        TimedPreflightResult forged = passed; forged.hardwareValidated = true;
        QVERIFY(!forged.validate(error, false));
    }

    void playerLinkedAndReadOnly()
    {
        const TimedTrajectoryResult plan = planTimedTrajectory(timedRequest());
        QVERIFY(plan.ok);
        TimedTrajectoryPlayer player;
        const Kr210ModelProfile p = profile();
        const RigidPose tcp = RigidPose::fromTaylorAngles(1,2,100,0,0,0,"tcp","flange");
        QString error;
        QVERIFY2(player.load(plan, &p, &tcp, &error), qPrintable(error));
        const QString source = player.sourceDigest();
        QVERIFY(!source.isEmpty());
        const TimedPlayerFrame mid = player.sampleAt(0.5);
        QCOMPARE(mid.timeSec, 0.5);
        QVERIFY(mid.hasToolPose);
        const auto fk = forwardKinematics(p, mid.joints, nullptr);
        QVERIFY(std::abs(fk.baseToFlange.translation[0] - mid.baseToFlange.translation[0]) < 1e-6);
        const auto tcpExpected = forwardKinematics(p, mid.joints, &tcp);
        QVERIFY(std::abs(tcpExpected.baseToTcp.translation[0] - mid.baseToTcp.translation[0]) < 1e-6);

        player.play(); player.advance(0.25);
        QVERIFY(std::abs(player.currentTimeSec() - 0.25) < 1e-9);
        player.setRate(2.0); player.advance(0.25);
        QVERIFY(std::abs(player.currentTimeSec() - 0.75) < 1e-9);
        player.pause(); player.advance(1.0);
        QVERIFY(std::abs(player.currentTimeSec() - 0.75) < 1e-9);
        player.seek(0.4); player.step(0.1);
        QVERIFY(std::abs(player.currentTimeSec() - 0.5) < 1e-9);
        player.setRate(-1.0); // 非法倍率忽略
        QCOMPARE(player.rate(), 2.0);
        player.seek(1000.0);
        QVERIFY(std::abs(player.currentTimeSec() - player.durationSec()) < 1e-9);
        player.seek(0.5);
        QCOMPARE(player.current().joints, mid.joints);
        QCOMPARE(player.sourceDigest(), source); // 播放/暂停/拖动/单步/倍率不改原始摘要
        QCOMPARE(player.sampleAt(0.5).timeSec, 0.5);
    }

    void reportInvalidationAndDemoIsolation()
    {
        TimedPreflightRequest pre;
        pre.timed = planTimedTrajectory(timedRequest());
        pre.limits = limits(); pre.scene = sceneFar(); pre.profile = profile();
        pre.sceneDigestExpected = collisionSceneDigest(pre.scene);
        const TimedPreflightResult result = runTimedPreflight(pre);
        QVERIFY(result.preflightPassed);
        TimedPreflightContext ctx{QString(64,'1'), QString(64,'2'), collisionSceneDigest(pre.scene), "kr210-test",
            QStringLiteral("timed-preflight-v1"), false};
        const TimedPreflightReport report = createTimedPreflightReport(result, ctx);
        QVERIFY(report.passed && report.exportAllowed && !report.hardwareValidated);
        QCOMPARE(report.mode, QStringLiteral("offline"));
        PreflightReportValidation check = validateTimedPreflightReport(report, ctx);
        QVERIFY(check.valid);
        QVERIFY(!check.usableForRealMachine);
        QVERIFY(check.code == "OFFLINE_PREFLIGHT_NOT_FOR_REAL");
        QVERIFY(check.reason.contains("不能用于实机"));
        // 修改工具或替换轨迹文件 -> 旧报告失效并展示新旧摘要差异。
        TimedPreflightContext toolChanged = ctx; toolChanged.toolDigest = QString(64, '9');
        PreflightReportValidation stale = validateTimedPreflightReport(report, toolChanged);
        QVERIFY(!stale.valid && !stale.usableForRealMachine);
        QCOMPARE(stale.code, QStringLiteral("REPORT_STALE"));
        QVERIFY(!stale.differences.isEmpty());
        bool toolDiff = false;
        for (const QVariant &d : stale.differences) {
            const QVariantMap m = d.toMap();
            if (m.value("field").toString() == "tool" && m.value("oldDigest").toString() == QString(64, '2') &&
                m.value("newDigest").toString() == QString(64, '9')) toolDiff = true;
        }
        QVERIFY(toolDiff);
        TimedPreflightContext trajChanged = ctx; trajChanged.trajectoryDigest = QString(64, '8');
        const PreflightReportValidation staleT = validateTimedPreflightReport(report, trajChanged);
        QVERIFY(!staleT.valid && staleT.code == "REPORT_STALE");
        // 演示预检不能用于实机。
        TimedPreflightContext demo = ctx; demo.demoMode = true;
        const TimedPreflightReport demoReport = createTimedPreflightReport(result, demo);
        QCOMPARE(demoReport.mode, QStringLiteral("demo"));
        const PreflightReportValidation demoCheck = validateTimedPreflightReport(demoReport, demo);
        QVERIFY(demoCheck.valid && !demoCheck.usableForRealMachine);
        QCOMPARE(demoCheck.code, QStringLiteral("DEMO_PREFLIGHT_NOT_FOR_REAL"));
        // 报告摘要篡改/反序列化拒绝。
        QVariantMap map = report.toVariant(); map.insert("passed", false);
        TimedPreflightReport parsed; QString error;
        QVERIFY(!TimedPreflightReport::fromVariant(map, parsed, error));
        QVERIFY(TimedPreflightReport::fromVariant(report.toVariant(), parsed, error));
    }

    void cancelAndLateResultIsolation()
    {
        TimedPreviewRequestGate gate;
        const TimedPreviewToken t1 = gate.begin("task-A");
        QVERIFY(!t1.cancel->load());
        // 切换任务取消旧请求；旧结果不得刷新新任务。
        gate.switchTask("task-B");
        QVERIFY(t1.cancel->load());
        const TimedPreviewToken t2 = gate.begin("task-B");
        QVERIFY(!t2.cancel->load());
        QVERIFY(!gate.accepts(t1));
        QVERIFY(!gate.recordIfAccepted(t1)); // 迟到旧任务结果被丢弃
        QCOMPARE(gate.acceptedCount(), 0);
        QVERIFY(gate.recordIfAccepted(t2));
        QCOMPARE(gate.acceptedCount(), 1);
        // 关闭页面取消未完成请求，迟到结果不再接受。
        const TimedPreviewToken t3 = gate.begin("task-B");
        QVERIFY(gate.accepts(t3));
        gate.closePage();
        QVERIFY(t3.cancel->load());
        QVERIFY(!gate.accepts(t3));
        QVERIFY(!gate.recordIfAccepted(t3));
        QCOMPARE(gate.acceptedCount(), 1);
        // 同任务新请求使旧请求失效。
        const TimedPreviewToken a = gate.begin("task-C");
        const TimedPreviewToken b = gate.begin("task-C");
        QVERIFY(!gate.accepts(a));
        QVERIFY(gate.accepts(b));
    }
};

QTEST_MAIN(TestTimedPreview)
#include "tst_timed_preview.moc"
