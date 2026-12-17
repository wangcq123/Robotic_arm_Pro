/**
 * @file tst_grinding_collision.cpp
 * @brief V1.19 碰撞检测与空行程避障离线回归。
 */
#include "sanding_ui/grinding_collision_check.h"
#include <QTest>
#include <atomic>
#include <cmath>

using namespace sanding_ui;

namespace {
Kr210ModelProfile profile()
{
    Kr210ModelProfile p;
    p.profileId = "kr210-collision-fixture"; p.robotModel = "KR210-R2700-2";
    p.externalAxesConfig = "none"; p.units = "mm_deg"; p.simulated = false;
    p.links = {{Kr210Link{100,400,90,0}, Kr210Link{400,0,0,0}, Kr210Link{50,0,90,0},
                Kr210Link{0,420,-90,0}, Kr210Link{0,0,90,0}, Kr210Link{0,100,0,0}}};
    p.jointSign = {{1,1,1,1,1,1}};
    p.minDeg = {{-180,-120,-150,-180,-120,-180}};
    p.maxDeg = {{180,120,150,180,120,180}};
    p.softLimitMarginDeg = 1.0; p.maxJointStepDeg = 40.0;
    p.positionToleranceMm = 0.5; p.rotationToleranceDeg = 0.5;
    p.maxSolutionsPerPoint = 2; p.maxSeedAttempts = 8; p.maxIterations = 60;
    return p;
}
RigidPose objectPose(const QString &id, double x, double y, double z)
{
    return RigidPose::fromTaylorAngles(x, y, z, 0, 0, 0, id, "base");
}
CollisionObject box(const QString &id, const QString &category, double x, double y, double z,
                    double hx, double hy, double hz)
{
    CollisionObject o; o.id = id; o.category = category; o.shape = CollisionShapeType::Box;
    o.pose = objectPose(id, x, y, z); o.halfExtents = {{hx, hy, hz}}; return o;
}
CollisionObject sphere(const QString &id, const QString &category, const std::array<double,3> &center, double radius)
{
    CollisionObject o; o.id = id; o.category = category; o.shape = CollisionShapeType::Sphere;
    o.pose = objectPose(id, center[0], center[1], center[2]); o.radius = radius; return o;
}
CollisionScene sceneBase()
{
    CollisionScene s;
    s.sceneId = "collision-fixture"; s.units = "mm"; s.frame = "base"; s.geometryVersion = "env-v1";
    s.linkRadiiMm = {{8, 8, 7, 7, 6, 6}};
    s.baseRadiusMm = 20.0; s.toolRadiusMm = 10.0; s.toolEffectiveLengthMm = 20.0;
    s.spindleRadiusMm = 8.0; s.spindleStartFraction = 0.0; s.spindleEndFraction = 0.5;
    s.checkSelfCollision = true;
    s.objects.push_back(box("fixture-1", "fixture", 0, 0, 900, 300, 300, 20));
    s.objects.push_back(box("wp-1", "workpiece", 0, 0, 900, 100, 100, 10));
    return s;
}
KrJointVector joints(double q0 = 10, double q1 = 25, double q2 = 30, double q3 = 5, double q4 = 40, double q5 = 20)
{
    return {{q0, q1, q2, q3, q4, q5}};
}
std::array<double,3> toolPoint(const Kr210ModelProfile &p, const KrJointVector &q, const RigidPose &tcpToFlange)
{
    const auto fk = forwardKinematics(p, q, nullptr);
    return fk.baseToFlange.mapPoint(tcpToFlange.translation);
}
RigidPose tcpOffset(double z = 100.0)
{
    return RigidPose::fromTaylorAngles(0, 0, z, 0, 0, 0, "tcp", "flange");
}
CollisionMotionWaypoint wp(const KrJointVector &q, int pathIndex, int segmentIndex, const QString &type,
                           const QString &target = "wp-1", bool hasFlangeTarget = false, RigidPose targetPose = RigidPose{})
{
    CollisionMotionWaypoint w; w.joints = q; w.pathIndex = pathIndex; w.segmentIndex = segmentIndex;
    w.segmentType = type; w.targetId = target; w.workObjectId = target;
    w.hasFlangeTarget = hasFlangeTarget; w.flangeTarget = targetPose;
    return w;
}
}

class TestGrindingCollision : public QObject {
    Q_OBJECT
private slots:
    void sceneCompletenessAndUnknownSpace()
    {
        const Kr210ModelProfile p = profile();
        CollisionScene s = sceneBase();
        QVariantList issues;
        QVERIFY2(s.validate(&issues), issues.isEmpty() ? "" : qPrintable(issues.first().toMap().value("message").toString()));
        const QString digest = collisionSceneDigest(s);
        QCOMPARE(digest.size(), 64);
        QCOMPARE(collisionSceneDigest(s), digest);
        CollisionScene round;
        QVariantList parseIssues;
        QVERIFY2(CollisionScene::fromVariant(s.toVariant(), round, &parseIssues), parseIssues.isEmpty() ? "" : qPrintable(parseIssues.first().toMap().value("message").toString()));
        QCOMPARE(collisionSceneDigest(round), digest);

        // 缺夹具、缺工件、单位不明、网格损坏 -> 逐项列出且未知空间不得标记通过。
        CollisionScene missing = s;
        missing.objects.clear();
        missing.objects.push_back(box("wp-1", "workpiece", 0, 0, 900, 10, 10, 10));
        issues.clear();
        QVERIFY(!missing.validate(&issues));
        QStringList codes;
        for (const QVariant &iv : issues) codes << iv.toMap().value("code").toString();
        QVERIFY(codes.contains("SCENE_FIXTURE_MISSING"));
        CollisionScene badUnit = s; badUnit.units = "m"; issues.clear();
        QVERIFY(!badUnit.validate(&issues));
        codes.clear(); for (const QVariant &iv : issues) codes << iv.toMap().value("code").toString();
        QVERIFY(codes.contains("SCENE_UNITS_INVALID"));
        CollisionScene badMesh = s;
        CollisionObject mesh; mesh.id = "env-mesh"; mesh.category = "environment"; mesh.shape = CollisionShapeType::Mesh;
        mesh.pose = objectPose("env-mesh", 0, 0, 900);
        mesh.vertices = {0,0,0, 10,0,0, 0,10,0};
        mesh.triangles = {0,1,5}; // 索引越界
        badMesh.objects.push_back(mesh); issues.clear();
        QVERIFY(!badMesh.validate(&issues));
        bool meshIssue = false; for (const QVariant &iv : issues) if (iv.toMap().value("field").toString().contains("objects")) meshIssue = true;
        QVERIFY(meshIssue);

        CollisionCheckRequest req;
        req.scene = missing; req.profile = p; req.waypoints = {wp(joints(), 0, 0, "transition")};
        CollisionCheckResult r = checkMotionCollisions(req);
        QVERIFY(!r.ok && !r.sceneComplete && !r.collisionFree && !r.preflightPassed && !r.handoffAllowed);
        QVERIFY(!r.missingObjects.isEmpty());
        QVERIFY(r.status == "SCENE_INCOMPLETE");
        QString error;
        QVERIFY(!r.validate(error, true));

        // 环境版本变化：拒绝旧结果并禁止直连端点回退。
        CollisionCheckRequest changed = req; changed.scene = s; changed.sceneDigestExpected = QString(64, 'x');
        const CollisionCheckResult cr = checkMotionCollisions(changed);
        QVERIFY(!cr.ok && !cr.preflightPassed && !cr.handoffAllowed);
        QCOMPARE(cr.status, QStringLiteral("SCENE_CHANGED"));
    }

    void middleCollisionEvidence()
    {
        const Kr210ModelProfile p = profile();
        const RigidPose tcp = tcpOffset();
        const KrJointVector qA = joints(5, 20, 25, 0, 40, 10);
        KrJointVector qB = qA; qB[0] += 40.0; qB[1] += 10.0;
        KrJointVector qMid; for (int j = 0; j < 6; ++j) qMid[size_t(j)] = (qA[size_t(j)] + qB[size_t(j)]) * 0.5;
        const auto fkMid = forwardKinematics(p, qMid, nullptr);
        const auto fkA = forwardKinematics(p, qA, nullptr);
        const auto fkB = forwardKinematics(p, qB, nullptr);
        // 障碍球放在中段某连杆原点，端点应与它分离。
        int pickLink = 2;
        std::array<double,3> midPos = fkMid.linkPoses[size_t(pickLink)].translation;
        CollisionScene s = sceneBase();
        s.objects.push_back(sphere("support-1", "support", midPos, 25.0));
        CollisionCheckRequest req;
        req.scene = s; req.profile = p; req.tcpToFlange = tcp; req.hasTcpToFlange = true;
        req.waypoints = {wp(qA, 0, 0, "transition"), wp(qB, 1, 0, "transition")};
        req.sampleStepDeg = 1.0;
        const CollisionCheckResult r = checkMotionCollisions(req);
        QVERIFY(r.ok && r.sceneComplete);
        QVERIFY(!r.collisionFree && !r.preflightPassed && !r.handoffAllowed);
        QCOMPARE(r.status, QStringLiteral("COLLISION"));
        QVERIFY(!r.violations.empty());
        const auto &v = r.violations.front();
        QVERIFY(!v.objectA.isEmpty() && !v.objectB.isEmpty());
        QVERIFY(v.segmentIndex == 0);
        QVERIFY(v.pathIndexStart == 0 && v.pathIndexEnd == 1);
        QVERIFY(v.minimumClearanceMm <= 0.0);
        QVERIFY(r.minimumClearanceMm <= 0.0);
        QVERIFY(r.summary.contains("碰撞"));
        // 端点单独检查无干涉（确认是中段碰撞而非端点）。
        CollisionCheckRequest endpoints = req; endpoints.waypoints = {wp(qA, 0, 0, "transition")};
        const CollisionCheckResult e0 = checkMotionCollisions(endpoints);
        endpoints.waypoints = {wp(qB, 0, 0, "transition")};
        const CollisionCheckResult e1 = checkMotionCollisions(endpoints);
        QVERIFY(e0.collisionFree && e1.collisionFree);
        // 结果序列化往返与硬件验收拒绝。
        QString error;
        CollisionCheckResult parsed;
        QVERIFY(CollisionCheckResult::fromVariant(r.toVariant(), parsed, error));
        QVERIFY(!parsed.collisionFree && parsed.violations.size() == r.violations.size());
        CollisionCheckResult forged = r; forged.hardwareValidated = true;
        QVERIFY(!forged.validate(error, false));
    }

    void restrictedProcessContact()
    {
        const Kr210ModelProfile p = profile();
        const RigidPose tcp = tcpOffset(100.0);
        const KrJointVector q = joints();
        const auto tcpPt = toolPoint(p, q, tcp);
        const auto fk = forwardKinematics(p, q, &tcp);
        const auto flangePt = fk.baseToFlange.translation;
        // 工具有效面沿 tcp 向法兰回退 20mm；在其侧面放置工件球形成轻微穿透（-0.2mm）。
        std::array<double,3> axis{{tcpPt[0]-flangePt[0], tcpPt[1]-flangePt[1], tcpPt[2]-flangePt[2]}};
        double len = std::sqrt(axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2]); if (len>1e-9) for (auto &a:axis) a/=len;
        std::array<double,3> perp{{-axis[1], axis[0], 0.0}};
        double pn = std::sqrt(perp[0]*perp[0]+perp[1]*perp[1]); if (pn<1e-6) { perp={{1,0,0}}; pn=1; } for(auto &a:perp) a/=pn;
        const double centerOffset = 10.0 + 12.0 - 0.2; // tool radius 10 + workpiece sphere radius 12 - 轻微穿透 0.2
        std::array<double,3> tcpBack{{tcpPt[0]-axis[0]*10.0, tcpPt[1]-axis[1]*10.0, tcpPt[2]-axis[2]*10.0}};
        std::array<double,3> wpCenter{{tcpBack[0]+perp[0]*centerOffset, tcpBack[1]+perp[1]*centerOffset, tcpBack[2]+perp[2]*centerOffset}};
        const auto makeScene = [&](const std::array<double,3> &center) {
            CollisionScene s = sceneBase();
            s.objects.pop_back(); // remove far workpiece
            s.objects.push_back(sphere("wp-1", "workpiece", center, 12.0));
            return s;
        };
        AuthorizedContact rule{3, "wp-1", "wp-1", true};
        CollisionCheckRequest req;
        req.scene = makeScene(wpCenter); req.profile = p; req.tcpToFlange = tcp; req.hasTcpToFlange = true;
        req.waypoints = {wp(q, 0, 3, "contact")};
        req.authorizedContacts = {rule};
        req.contactAllowedToleranceMm = 0.5;
        const CollisionCheckResult allowed = checkMotionCollisions(req);
        QVERIFY2(allowed.ok, qPrintable(allowed.error));
        QVERIFY2(allowed.collisionFree, allowed.violations.empty() ? "" : qPrintable(allowed.violations.front().message));
        QVERIFY(allowed.preflightPassed && allowed.handoffAllowed);

        // 去掉授权：同一接触判定异常干涉（工具越过允许接触范围）。
        CollisionCheckRequest unauthorized = req;
        unauthorized.authorizedContacts.clear();
        const CollisionCheckResult ur = checkMotionCollisions(unauthorized);
        QVERIFY(!ur.collisionFree && !ur.handoffAllowed);
        QVERIFY(!ur.violations.empty());
        QCOMPARE(ur.violations.front().code, QStringLiteral("UNAUTHORIZED_TOOL_CONTACT"));
        QVERIFY(ur.violations.front().objectA == "tool_effective" || ur.violations.front().objectB == "tool_effective");

        // 接触段号不匹配 -> 异常干涉。
        CollisionCheckRequest wrongSeg = req;
        wrongSeg.waypoints[0].segmentIndex = 4;
        const CollisionCheckResult ws = checkMotionCollisions(wrongSeg);
        QVERIFY(!ws.collisionFree);
        QCOMPARE(ws.violations.front().code, QStringLiteral("UNAUTHORIZED_TOOL_CONTACT"));

        // 非接触段（transition）越过允许接触范围 -> 异常干涉。
        CollisionCheckRequest transition = req;
        transition.waypoints[0].segmentType = "transition";
        const CollisionCheckResult tr = checkMotionCollisions(transition);
        QVERIFY(!tr.collisionFree);
        QCOMPARE(tr.violations.front().code, QStringLiteral("UNAUTHORIZED_TOOL_CONTACT"));

        // 主轴外壳碰工件：将工件球放到主轴外壳轴线上，即便工具接触授权也判定主轴干涉。
        const std::array<double,3> spindlePt{{flangePt[0]+(tcpPt[0]-flangePt[0])*0.25,
                                              flangePt[1]+(tcpPt[1]-flangePt[1])*0.25,
                                              flangePt[2]+(tcpPt[2]-flangePt[2])*0.25}};
        CollisionCheckRequest spindle = req;
        spindle.scene = makeScene(spindlePt);
        const CollisionCheckResult sp = checkMotionCollisions(spindle);
        QVERIFY(!sp.collisionFree);
        bool spindleCode = false;
        for (const auto &v : sp.violations) if (v.code == "SPINDLE_INTERFERENCE") spindleCode = true;
        QVERIFY(spindleCode);
    }

    void selfCollisionDetected()
    {
        // 平面六连杆（全部 a=100,d=0,alpha=0）折叠后非相邻连杆 1 与 3 平行相距 100mm；
        // 场景半径 60mm => 间距 -20mm 自碰，端点间距远大于 1mm 不按连接相邻跳过。
        Kr210ModelProfile p = profile();
        for (auto &l : p.links) l = Kr210Link{100, 0, 0, 0};
        p.minDeg = {{-180,-180,-180,-180,-180,-180}};
        p.maxDeg = {{180,180,180,180,180,180}};
        CollisionScene s = sceneBase();
        s.linkRadiiMm = {{60,60,60,60,60,60}};
        s.objects.clear();
        s.objects.push_back(box("fixture-1", "fixture", 0, 0, 900, 300, 300, 20));
        s.objects.push_back(box("wp-1", "workpiece", 0, 0, 900, 100, 100, 10));
        CollisionCheckRequest req;
        req.scene = s; req.profile = p;
        req.waypoints = {wp({{0, 90, -90, 0, 0, 0}}, 0, 0, "transition")};
        req.tcpToFlange = tcpOffset(5.0); req.hasTcpToFlange = true;
        req.sampleStepDeg = 1.0;
        const CollisionCheckResult r = checkMotionCollisions(req);
        QVERIFY(r.ok);
        QVERIFY(!r.collisionFree);
        bool self = false;
        for (const auto &v : r.violations)
            if (v.code == "SELF_COLLISION" && v.message.contains("自碰")) self = true;
        QVERIFY(self);
        QVERIFY(r.minimumClearanceMm <= 0.0);
    }

    void avoidancePreservesContactAndRejectsUncertain()
    {
        const Kr210ModelProfile p = profile();
        const RigidPose tcp = tcpOffset();
        const KrJointVector qA = joints(5, 20, 25, 0, 40, 10);
        KrJointVector qB = qA; qB[0] += 25.0; qB[1] += 8.0;
        KrJointVector qMid; for (int j = 0; j < 6; ++j) qMid[size_t(j)] = (qA[size_t(j)] + qB[size_t(j)]) * 0.5;
        const auto fkMid = forwardKinematics(p, qMid, nullptr);
        // 避开基准场景中夹具/工件（它们在 z=900 远处）；障碍球位于中段 arm link 3。
        const auto midPos = fkMid.linkPoses[2].translation;
        CollisionScene s = sceneBase();
        s.objects.push_back(sphere("support-1", "support", midPos, 20.0));
        std::vector<CollisionMotionWaypoint> wps = {
            wp(qA, 0, 0, "contact", "wp-1"),
            wp(qA, 10, 1, "transition", ""),
            wp(qB, 20, 1, "transition", ""),
            wp(qB, 21, 2, "contact", "wp-1")
        };
        // 两端接触点需位于目标允许接触域内？这里工件在远处，接触段无干涉；工具自碰需避免：调整工件/授权无碰撞即可。
        // 为避免接触段 tool 与远处工件无碰撞，同时保证夹具远离即可。
        CollisionAvoidanceRequest areq;
        areq.check.scene = s; areq.check.profile = p; areq.check.tcpToFlange = tcp; areq.check.hasTcpToFlange = true;
        areq.check.waypoints = wps; areq.check.sampleStepDeg = 1.0;
        areq.check.authorizedContacts = {AuthorizedContact{0, "wp-1", "wp-1", true}, AuthorizedContact{2, "wp-1", "wp-1", true}};
        areq.maxViaPoints = 3; areq.searchBudget = 256; areq.viaJointStepDeg = 12.0;
        const CollisionCheckResult pre = checkMotionCollisions(areq.check);
        QVERIFY(!pre.collisionFree);
        QVERIFY(!pre.violations.empty());
        CollisionAvoidanceResult avoided = avoidMotionCollisions(areq);
        QVERIFY2(avoided.ok, qPrintable(avoided.error));
        QVERIFY2(avoided.handoffAllowed, qPrintable(avoided.error));
        QVERIFY(avoided.contactPreserved && avoided.kinematicsRevalidated && avoided.collisionFree);
        QVERIFY(avoided.addedViaCount >= 1);
        QVERIFY(avoided.postCheck.collisionFree);
        int viaCount = 0; std::vector<KrJointVector> contactJoints;
        for (const auto &w : avoided.waypoints) {
            if (w.isVia) ++viaCount;
            if (w.segmentType == "contact") {
                QVERIFY(!w.isVia);
                contactJoints.push_back(w.joints);
            }
        }
        QCOMPARE(viaCount, avoided.addedViaCount);
        QCOMPARE(contactJoints.size(), size_t(2));
        QCOMPARE(contactJoints[0], qA);
        QCOMPARE(contactJoints[1], qB);
        // 避障结果序列化。
        const QVariantMap avMap = avoided.toVariant();
        QVERIFY(avMap.value("postCheck").toMap().value("collisionFree").toBool());
        QVERIFY(!avMap.value("hardwareValidated").toBool());
        QVERIFY(!avoided.metrics.value("timeKnown").toBool());

        // 接触轨迹碰撞：不可绕行，保持接触拒绝。
        CollisionScene contactScene = sceneBase();
        const auto fk = forwardKinematics(p, qA, &tcp);
        contactScene.objects.push_back(sphere("support-2", "support", fk.linkPoses[2].translation, 25.0));
        CollisionAvoidanceRequest contactReq = areq;
        contactReq.check.scene = contactScene;
        contactReq.check.waypoints = {wp(qA, 0, 0, "contact", "wp-1")};
        const CollisionAvoidanceResult contactFail = avoidMotionCollisions(contactReq);
        QVERIFY(!contactFail.ok && !contactFail.handoffAllowed && contactFail.waypoints.empty());
        QCOMPARE(contactFail.status, QStringLiteral("CONTACT_PATH_COLLISION"));
        QVERIFY(contactFail.error.contains("接触"));

        // 无解（障碍巨大）/预算耗尽/环境变化/取消：不通过且禁止直连端点回退。
        CollisionScene blocked = sceneBase();
        blocked.objects.push_back(sphere("blocker", "support", midPos, 1000.0));
        CollisionAvoidanceRequest blockedReq = areq;
        blockedReq.check.scene = blocked;
        blockedReq.check.waypoints = {wp(qA, 0, 1, "transition", ""), wp(qB, 1, 1, "transition", "")};
        const CollisionAvoidanceResult noPath = avoidMotionCollisions(blockedReq);
        QVERIFY(!noPath.ok && !noPath.handoffAllowed && noPath.waypoints.empty());
        QVERIFY(noPath.error.contains("禁止直连端点回退") || noPath.error.contains("拒绝不确定结果"));
        CollisionAvoidanceRequest tinyBudget = areq;
        tinyBudget.searchBudget = 1;
        const CollisionAvoidanceResult budget = avoidMotionCollisions(tinyBudget);
        QVERIFY(!budget.ok && !budget.handoffAllowed && budget.waypoints.empty());
        QVERIFY(budget.status == "AVOIDANCE_BUDGET_EXCEEDED" || budget.status == "NO_FREE_PATH");
        CollisionAvoidanceRequest envChanged = areq;
        envChanged.check.sceneDigestExpected = QString(64, 'z');
        const CollisionAvoidanceResult env = avoidMotionCollisions(envChanged);
        QVERIFY(!env.ok && !env.handoffAllowed && env.waypoints.empty());
        QCOMPARE(env.status, QStringLiteral("SCENE_CHANGED"));
        auto cancel = std::make_shared<std::atomic_bool>(true);
        const CollisionAvoidanceResult cancelled = avoidMotionCollisions(areq, 0, cancel);
        QVERIFY(!cancelled.ok && !cancelled.handoffAllowed);
        QVERIFY(cancelled.status == "CANCELLED");
        // 预检结果序列化往返。
        QString error;
        CollisionCheckResult parsed;
        QVERIFY(CollisionCheckResult::fromVariant(avoided.postCheck.toVariant(), parsed, error));
        QVERIFY(parsed.validate(error, true));
    }
};

QTEST_MAIN(TestGrindingCollision)
#include "tst_grinding_collision.moc"
