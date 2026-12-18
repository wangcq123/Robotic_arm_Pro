#include "sanding_ui/offline_pipeline.h"
#include <QJsonDocument>
#include <QCryptographicHash>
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
    p.externalAxesConfig = "none"; p.units = "mm_deg"; p.simulated = true;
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

struct Fixture {
    Kr210ModelProfile model = profile();
    GrindingToolPosePlan poses;
    Kr210JointPathResult path;
    QVariantMap config;

    explicit Fixture(bool obstacle = false)
    {
        const auto start = joints(5, 20, 25, 0, 40, 10);
        const auto end = joints(30, 28, 25, 0, 40, 10);
        auto scene = sceneBase();
        if (obstacle) {
            const auto mid = forwardKinematics(model, joints(17.5, 24, 25, 0, 40, 10));
            scene.objects.push_back(sphere("support-1", "support", mid.linkPoses.at(2).translation, 20));
        }
        QVariantList limits, values;
        for (double q : start) {
            values.append(q);
            limits.append(QVariantMap{{"minPosition", -180}, {"maxPosition", 180},
                                     {"maxVelocity", 10}, {"maxAcceleration", 10000},
                                     {"maxJerk", 1e8}});
        }
        config = {{"scene", scene.toVariant()}, {"cycleTimeSec", 0.01}, {"limits", limits},
                  {"segmentTypes", QStringList{"transition"}}, {"startJoints", values},
                  {"viaJointStepDeg", 12}};
        poses.ok = poses.handoffAllowed = true;
        poses.status = "PLANNED";
        poses.pathDigest = "path-1";
        poses.baseVersion = "base-1";
        poses.baseToWorkpiece = RigidPose::identity("workpiece", "base");
        poses.tcpToFlange = RigidPose::fromTaylorAngles(0, 0, 100, 0, 0, 0, "tcp", "flange");
        const auto fk = forwardKinematics(model, end, &poses.tcpToFlange);
        ComputedToolPose pose;
        pose.targetId = "wp-1";
        pose.segmentIndex = 7;
        pose.pointIndex = 0;
        pose.baseToTcp = fk.baseToTcp;
        pose.baseToFlange = fk.baseToFlange;
        pose.workpieceToContact = RigidPose::identity("contact", "workpiece");
        poses.poses.push_back(pose);
        path.ok = path.simulated = true;
        path.status = "OFFLINE_ONLY";
        path.modelDigest = kr210ModelDigest(model);
        path.startSnapshotDigest = kr210JointSnapshotDigest(start);
        path.pathDigest = poses.pathDigest;
        path.toolDigest = QString::fromLatin1(QCryptographicHash::hash(
            QJsonDocument::fromVariant(poses.toVariant()).toJson(QJsonDocument::Compact),
            QCryptographicHash::Sha256).toHex());
        JointPathPoint point;
        point.hasChosen = true;
        point.chosen.joints = end;
        point.targetFlange = pose.baseToFlange;
        path.points.push_back(point);
    }

    QVariantMap run() const { return runOfflinePipeline(path, model, poses, config, {}); }
};
} // namespace

class TestOfflinePipeline : public QObject {
    Q_OBJECT
private slots:
    void startIncludedAndSimulationIsolated()
    {
        Fixture f;
        const auto result = f.run();
        QVERIFY2(result.value("ok").toBool(), qPrintable(result.value("error").toString()));
        QCOMPARE(result.value("totalDurationSec").toDouble(), 2.5);
        QCOMPARE(result.value("sampleCount").toInt(), 2);
        QVERIFY(result.value("simulated").toBool());
        QVERIFY(!result.value("handoffAllowed").toBool());
        QVERIFY(!result.value("hardwareValidated").toBool());
        const auto report = result.value("report").toMap();
        QVERIFY(report.value("passed").toBool());
        QVERIFY(!report.value("exportAllowed").toBool());
        const auto trajectory = result.value("trajectory").toMap();
        QVERIFY(!trajectory.value("handoffAllowed").toBool());
        QCOMPARE(trajectory.value("samples").toList().first().toMap().value("joints").toList(),
                 f.config.value("startJoints").toList());
    }

    void firstIntervalRequiresDetour()
    {
        Fixture f(true);
        const auto result = f.run();
        QVERIFY2(result.value("ok").toBool(), qPrintable(result.value("error").toString()));
        const int via = result.value("addedViaCount").toInt();
        QVERIFY(via > 0);
        QCOMPARE(result.value("sampleCount").toInt(), 2 + via);
        f.config["segmentTypes"] = QStringList{"contact"};
        QCOMPARE(f.run().value("stage").toString(), QStringLiteral("collision"));
    }

    void invalidOrCancelled()
    {
        Fixture f;
        for (const auto key : {"scene", "cycleTimeSec", "limits", "startJoints", "segmentTypes"}) {
            auto config = f.config;
            config.remove(key);
            const auto r = runOfflinePipeline(f.path, f.model, f.poses, config, {});
            QVERIFY(!r.value("ok").toBool());
            QVERIFY(!r.contains("trajectory"));
            QVERIFY(!r.value("error").toString().isEmpty());
        }
        const auto flag = std::make_shared<std::atomic_bool>(true);
        QCOMPARE(runOfflinePipeline(f.path, f.model, f.poses, f.config, flag).value("stage").toString(),
                 QStringLiteral("cancelled"));
        f.config["startJoints"] = QVariantList{6, 20, 25, 0, 40, 10};
        QCOMPARE(f.run().value("stage").toString(), QStringLiteral("input"));
    }
};

QTEST_APPLESS_MAIN(TestOfflinePipeline)
#include "tst_offline_pipeline.moc"
