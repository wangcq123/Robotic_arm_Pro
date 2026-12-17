/**
 * @file tst_grinding_tool_poses.cpp
 * @brief V1.17 工件定位与工具姿态离线回归（坐标链/来源/工具补偿/姿态转换/工件移动）。
 */
#include "sanding_ui/grinding_tool_poses.h"
#include <QTest>
#include <atomic>
#include <cmath>

using namespace sanding_ui;

namespace {
constexpr double kPi = 3.14159265358979323846;
RigidPose pose(const char *from, const char *to, double x, double y, double z, double a, double b, double c)
{
    return RigidPose::fromTaylorAngles(x, y, z, a, b, c, QString::fromLatin1(from), QString::fromLatin1(to));
}
ToolPoseSample sampleAt(double x, double y, double z, const std::array<double,3> &n = {{0,0,1}},
                        const std::array<double,3> &t = {{1,0,0}}, int seg = 0, int idx = 0)
{
    ToolPoseSample s; s.position={{x,y,z}}; s.normal=n; s.tangent=t; s.segmentIndex=seg; s.pointIndex=idx; s.targetId=QStringLiteral("face-1");
    return s;
}
}

class TestGrindingToolPoses : public QObject {
    Q_OBJECT
private slots:
    void coordinateChainBothMountings()
    {
        const RigidPose fixture = pose("workpiece", "base", 100, 200, 300, 30, 10, 20);
        const std::vector<std::array<double,3>> wpts = {{{0,0,0}}, {{10,0,0}}, {{0,15,0}}, {{5,5,7}}};
        // 眼在手外：固定外参 camera->base，独立基准点由 fixture 正变换得到。
        const RigidPose cameraBase = pose("camera", "base", 400, -50, 250, 180, 0, 15);
        RigidPose invCam; QString error;
        QVERIFY2(invertRigidPose(cameraBase, invCam, error), qPrintable(error));
        CoordinateChainRequest outReq;
        outReq.mounting = "eye_to_hand";
        outReq.baseToWorkpiece = fixture;
        outReq.cameraExtrinsic = cameraBase;
        outReq.workpiecePoints = wpts;
        for (const auto &p : wpts) outReq.cameraPoints.push_back(invCam.mapPoint(fixture.mapPoint(p)));
        outReq.maxErrorMm = 0.1;
        CoordinateChainResult r = validateCoordinateChain(outReq);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.status, QStringLiteral("PASSED"));
        QCOMPARE(r.pointCount, 4);
        QVERIFY(r.maxReferenceErrorMm < 1e-9);
        QVERIFY(r.maxRoundTripErrorMm < 1e-9);
        QVERIFY(r.baseToCamera.validate(error));

        // 眼在手上：采集时法兰位姿 flange->base 与手眼外参 camera->flange。
        const RigidPose flangeBase = pose("flange", "base", 80, 120, 220, 45, -15, 60);
        const RigidPose cameraFlange = pose("camera", "flange", 20, -10, 35, 175, 5, -30);
        RigidPose baseCamera;
        QVERIFY2(composeRigidPoses(flangeBase, cameraFlange, baseCamera, error), qPrintable(error));
        RigidPose invBaseCam;
        QVERIFY2(invertRigidPose(baseCamera, invBaseCam, error), qPrintable(error));
        CoordinateChainRequest inReq;
        inReq.mounting = "eye_in_hand";
        inReq.baseToWorkpiece = fixture;
        inReq.baseToFlange = flangeBase;
        inReq.cameraExtrinsic = cameraFlange;
        inReq.workpiecePoints = wpts;
        for (const auto &p : wpts) inReq.cameraPoints.push_back(invBaseCam.mapPoint(fixture.mapPoint(p)));
        CoordinateChainResult r2 = validateCoordinateChain(inReq);
        QVERIFY2(r2.ok, qPrintable(r2.error));
        QVERIFY(r2.maxReferenceErrorMm < 1e-9);
        QVERIFY(r2.maxRoundTripErrorMm < 1e-9);

        // 基准点误差超过阈值。
        CoordinateChainRequest bad = outReq;
        bad.cameraPoints[2][0] += 1.0;
        const CoordinateChainResult r3 = validateCoordinateChain(bad);
        QVERIFY(!r3.ok);
        QVERIFY(r3.maxReferenceErrorMm > bad.maxErrorMm);
        QVERIFY(r3.error.contains(QStringLiteral("基准点误差")));

        // 单位或变换方向缺失拒绝。
        CoordinateChainRequest noUnit = outReq;
        noUnit.cameraExtrinsic.unit.clear();
        QVERIFY(!validateCoordinateChain(noUnit).ok);
        CoordinateChainRequest noDir = outReq;
        noDir.baseToWorkpiece.fromFrame.clear();
        QVERIFY(!validateCoordinateChain(noDir).ok);
        CoordinateChainRequest wrongDir = outReq;
        wrongDir.baseToWorkpiece = pose("base", "workpiece", 0,0,0, 0,0,0);
        const CoordinateChainResult r4 = validateCoordinateChain(wrongDir);
        QVERIFY(!r4.ok && r4.error.contains(QStringLiteral("workpiece→base")));
        CoordinateChainRequest missingFlange = inReq;
        missingFlange.baseToFlange = RigidPose{};
        QVERIFY(!validateCoordinateChain(missingFlange).ok);
    }

    void calibrationSourceReviewNoZeroFill()
    {
        CalibrationPoseSources s;
        s.hasHandEye = true;
        s.handEye = pose("camera", "flange", 20, 10, 30, 0, 5, 10);
        s.mounting = "eye_in_hand";
        s.hasFlangePose = true; s.flangeOrientationValid = true;
        s.baseToFlange = pose("flange", "base", 10, 20, 30, 0, 0, 45);
        s.flangeTimestampMs = 10000;
        s.hasCameraTarget = true; s.cameraTargetOrientationValid = true;
        s.cameraToTarget = pose("target", "camera", 0, 0, 100, 0, 0, 0);
        s.cameraTimestampMs = 10100;
        s.hasWorkpieceFixture = true;
        s.baseToWorkpiece = pose("workpiece", "base", 0, 0, 0, 0, 0, 0);
        s.hasTcpResult = true; s.tcpOrientationAvailable = true;
        s.tcpToFlange = pose("tcp", "flange", 0, 0, 50, 0, 0, 0);
        s.maxSourceSkewMs = 500; s.handEyeErrorMm = 0.2; s.maxHandEyeErrorMm = 1.0;
        s.captureFlangeTimestampMs = 10000;
        PoseSourceReview ok = reviewCalibrationPoseSources(s);
        QVERIFY2(ok.ok && ok.complete, qPrintable(ok.error));
        QVERIFY(ok.missing.isEmpty() && ok.mismatched.isEmpty());

        // 仅有四点法位置：列出缺失姿态，禁止零旋转补齐。
        CalibrationPoseSources fourPoint = s;
        fourPoint.tcpOrientationAvailable = false;
        const PoseSourceReview missing = reviewCalibrationPoseSources(fourPoint);
        QVERIFY(!missing.ok && !missing.complete);
        QVERIFY(missing.missing.contains(QStringLiteral("TCP_ORIENTATION_MISSING")));
        QVERIFY(missing.error.contains(QStringLiteral("零旋转")));
        QVERIFY(!missing.toVariant().value(QStringLiteral("complete")).toBool());

        // 相机与法兰时间失配。
        CalibrationPoseSources skew = s;
        skew.cameraTimestampMs = 20000;
        const PoseSourceReview mismatch = reviewCalibrationPoseSources(skew);
        QVERIFY(!mismatch.ok && !mismatch.complete);
        QVERIFY(mismatch.mismatched.contains(QStringLiteral("CAMERA_FLANGE_TIME_MISMATCH")));
        QVERIFY(mismatch.error.contains(QStringLiteral("来源失配")));

        // 多来源缺失逐项列出。
        CalibrationPoseSources empty;
        const PoseSourceReview none = reviewCalibrationPoseSources(empty);
        QVERIFY(!none.ok);
        QVERIFY(none.missing.size() >= 4);
        QVERIFY(none.missing.contains(QStringLiteral("HAND_EYE_MISSING")));
        QVERIFY(none.missing.contains(QStringLiteral("TCP_RESULT_MISSING")));
        QVERIFY(none.missing.contains(QStringLiteral("FLANGE_POSE_MISSING")));
    }

    void toolGeometryCompensationAndJumps()
    {
        ToolPosePlanRequest req;
        req.pathDigest = QString(64, QLatin1Char('a'));
        req.baseToWorkpiece = pose("workpiece", "base", 50, -20, 100, 15, 5, 30);
        req.tcpToFlange = pose("tcp", "flange", 0, 0, 0, 0, 0, 0);
        req.tool.tiltDeg = 8.0;
        req.tool.toolOffsetMm = 60.0;
        req.tool.wearOffsetMm = 2.5;
        req.tool.wearVersion = "wear-2026-12";
        req.tool.recipeId = "tool-recipe"; req.tool.recipeVersion = "v1";
        req.tool.maxContactErrorMm = 0.2;
        req.tool.maxPoseJumpDeg = 15.0;
        req.tool.angularConvention = "KUKA_ABC_ZYX";
        for (int i = 0; i < 5; ++i)
            req.samples.push_back(sampleAt(i * 5.0, 0, 0, {{0,0,1}}, {{1,0,0}}, 2, i));
        GrindingToolPosePlan plan = planGrindingToolPoses(req, 1);
        QVERIFY2(plan.ok, qPrintable(plan.error));
        QVERIFY2(plan.handoffAllowed, qPrintable(plan.error));
        QString error;
        QVERIFY2(plan.validate(error, true), qPrintable(error));
        QCOMPARE(int(plan.poses.size()), 5);
        QVERIFY(plan.metrics.value("maxInverseErrorMm").toDouble() < 1e-6);
        QVERIFY(plan.metrics.value("maxCabinetRoundTripErrorDeg").toDouble() < 1e-4);
        QVERIFY(!plan.hardwareValidated);
        // 基座系法兰逆变换与 TCP/工具变换一致，且反算接触点与输入点一致。
        for (int i = 0; i < 5; ++i) {
            const auto &p = plan.poses[size_t(i)];
            QVERIFY(p.baseToTcp.validate(error) && p.baseToFlange.validate(error));
            QVERIFY(p.inverseErrorMm < 1e-6);
            QCOMPARE(p.targetId, QStringLiteral("face-1"));
            QCOMPARE(p.segmentIndex, 2);
            RigidPose check;
            QVERIFY(composeRigidPoses(p.baseToFlange, req.tcpToFlange, check, error));
            QVERIFY(std::abs(check.translation[0] - p.baseToTcp.translation[0]) < 1e-6);
        }
        // 序列往返契约
        GrindingToolPosePlan restored;
        QVERIFY2(GrindingToolPosePlan::fromVariant(plan.toVariant(), restored, error), qPrintable(error));
        QCOMPARE(int(restored.poses.size()), 5);
        QCOMPARE(restored.pathDigest, plan.pathDigest);
        QVERIFY(restored.validate(error, true));

        // 独立已知法兰位姿偏差 1 mm：反算接触点超差并定位段号。
        ToolPosePlanRequest shifted = req;
        shift: {
            const auto &p0 = plan.poses[2];
            RigidPose known = p0.baseToFlange;
            // 使用与现有法兰一致（误差 0）时通过；再对第 2 个样本加偏移。
            shifted.samples[2].hasKnownFlangePose = true;
            shifted.samples[2].knownBaseToFlange = known;
        }
        GrindingToolPosePlan shiftedOk = planGrindingToolPoses(shifted);
        QVERIFY2(shiftedOk.ok, qPrintable(shiftedOk.error));
        shifted.samples[2].knownBaseToFlange.translation[0] += 1.0;
        GrindingToolPosePlan shiftedBad = planGrindingToolPoses(shifted);
        QVERIFY(!shiftedBad.ok && !shiftedBad.handoffAllowed);
        bool inverseIssue = false;
        for (const QVariant &iv : shiftedBad.issues) {
            const QVariantMap m = iv.toMap();
            if (m.value("code").toString() == "CONTACT_INVERSE_ERROR" &&
                m.value("segmentIndex").toInt() == 2 && m.value("message").toString().contains("段 2")) inverseIssue = true;
        }
        QVERIFY(inverseIssue);
        QVERIFY(shiftedBad.metrics.value("maxInverseErrorMm").toDouble() > 0.5);

        // 姿态突变：第 4 个样本接触架旋转 45°，超过 15° 阈值并给出段号。
        ToolPosePlanRequest jump = req;
        jump.samples[3].normal = {{0.5, 0.0, 0.8660254037844386}};
        jump.samples[3].tangent = {{0.8660254037844386, 0.0, -0.5}};
        jump.samples[3].segmentIndex = 7;
        jump.samples[4].normal = {{0.5, 0.0, 0.8660254037844386}};
        jump.samples[4].tangent = {{0.8660254037844386, 0.0, -0.5}};
        GrindingToolPosePlan jumpPlan = planGrindingToolPoses(jump);
        QVERIFY(!jumpPlan.ok && !jumpPlan.handoffAllowed);
        bool jumpIssue = false;
        for (const QVariant &iv : jumpPlan.issues) {
            const QVariantMap m = iv.toMap();
            if (m.value("code").toString() == "POSE_JUMP" && m.value("segmentIndex").toInt() == 7) jumpIssue = true;
        }
        QVERIFY(jumpIssue);
        QVERIFY(jumpPlan.metrics.value("maxRotationJumpDeg").toDouble() > 15.0);

        // 参数缺失定位字段。
        ToolPosePlanRequest bad = req;
        bad.tool.tiltDeg = 90.0;
        bad.tool.wearOffsetMm = 100.0;
        bad.tool.wearVersion.clear();
        bad.tool.angularConvention.clear();
        QVariantList issues;
        QVERIFY(!bad.validate(&issues));
        QStringList fields;
        for (const QVariant &iv : issues) fields << iv.toMap().value("field").toString();
        QVERIFY(fields.contains("tiltDeg"));
        QVERIFY(fields.contains("wearOffsetMm"));
        QVERIFY(fields.contains("angularConvention"));
        // 夹具残差越限直接阻断。
        ToolPosePlanRequest moved = req;
        moved.fixtureResidualMm = 0.8; moved.maxFixtureResidualMm = 0.5;
        const GrindingToolPosePlan movedPlan = planGrindingToolPoses(moved);
        QVERIFY(!movedPlan.ok && !movedPlan.handoffAllowed);
        QVERIFY(movedPlan.error.contains(QStringLiteral("重新定位")));
        // 取消/预算耗尽不留部分批次。
        auto cancel = std::make_shared<std::atomic_bool>(true);
        const GrindingToolPosePlan cancelled = planGrindingToolPoses(req, 2, cancel);
        QVERIFY(!cancelled.ok && cancelled.status == "CANCELLED" && cancelled.poses.empty());
        ToolPosePlanRequest tight = req; tight.maxChecks = 1000;
        tight.samples.clear();
        for (int i = 0; i < 15; ++i)
            tight.samples.push_back(sampleAt(i * 1.0, 0, 0, {{0,0,1}}, {{1,0,0}}, i, i));
        const GrindingToolPosePlan budget = planGrindingToolPoses(tight);
        QVERIFY(!budget.ok && budget.poses.empty());
    }

    void orientationConversionAndContinuity()
    {
        const RigidPose p = pose("a", "b", 0, 0, 0, 179.0, 10.0, 20.0);
        const auto q = p.rotationQuaternion();
        PoseConversionResult conv = convertInternalToControlCabinet(q, "KUKA_ABC_ZYX", 0.001);
        QVERIFY2(conv.ok, qPrintable(conv.error));
        QVERIFY(conv.rotationErrorDeg < 1e-4);
        // 跨 ±180° 表示边界：角度可不同但实际旋转一致。
        const RigidPose p2 = pose("a", "b", 0, 0, 0, -179.0, 10.0, 20.0);
        const auto q2 = p2.rotationQuaternion();
        PoseConversionResult conv2 = convertInternalToControlCabinet(q2, "KUKA_ABC_ZYX", 0.001);
        QVERIFY2(conv2.ok, qPrintable(conv2.error));
        QVERIFY(conv2.rotationErrorDeg < 1e-4);
        // 无约定拒绝。
        QVERIFY(!convertInternalToControlCabinet(q, "", 0.01).ok);
        QVERIFY(!convertInternalToControlCabinet(q, "UNKNOWN", 0.01).ok);
        // 奇异（B=90°）无法消解边界跳变 -> 拒绝。
        const RigidPose gimbal = pose("a", "b", 0, 0, 0, 30.0, 90.0, 10.0);
        const PoseConversionResult g = convertInternalToControlCabinet(gimbal.rotationQuaternion(), "KUKA_ABC_ZYX", 0.01);
        QVERIFY(!g.ok);
        QVERIFY(g.gimbalLock);

        // 连续四元数序列：±180° 边界相邻应有小旋转差。
        std::vector<std::array<double,4>> qs;
        qs.push_back(pose("a","b",0,0,0,170,0,0).rotationQuaternion());
        qs.push_back(pose("a","b",0,0,0,-170,0,0).rotationQuaternion()); // 170->190 = 20° 实际旋转
        int idx = -1; double deg = 0.0; QString error;
        QVERIFY2(checkPoseSequenceContinuity(qs, 25.0, idx, deg, error), qPrintable(error));
        QVERIFY(deg <= 20.001 && deg >= 19.999);
        QVERIFY(idx == -1);
        // 跳变 70° 定位索引。
        std::vector<std::array<double,4>> jump = qs;
        jump.push_back(pose("a","b",0,0,0,-100,0,0).rotationQuaternion()); // +70° from -170
        QVERIFY(!checkPoseSequenceContinuity(jump, 25.0, idx, deg, error));
        QCOMPARE(idx, 2);
        QVERIFY(deg > 60.0);
        QVERIFY(error.contains(QStringLiteral("索引 2")));
        // 往返转换检查 API。
        PoseConversionResult viaPose;
        QVERIFY(checkControlCabinetConversion(p, "KUKA_ABC_ZYX", 0.001, viaPose));
        QVERIFY(!checkControlCabinetConversion(p, "", 0.001, viaPose));
    }

    void workpieceMoveMonitorAndReuse()
    {
        WorkpiecePoseMonitor m;
        m.maxResidualMm = 0.5;
        const RigidPose history = pose("workpiece", "base", 10, 20, 30, 5, 0, 45);
        QString reason;
        QVERIFY2(m.update(history, 0.1, "base-v1", reason), qPrintable(reason));
        QVERIFY(m.hasValidPose);
        QVERIFY2(m.canReuse(history, "base-v1", history, 0.2, "base-v1", reason), qPrintable(reason));
        // 残差越限撤销并要求重新定位。
        QVERIFY(!m.canReuse(history, "base-v1", history, 0.6, "base-v1", reason));
        QVERIFY(reason.contains(QStringLiteral("残差")) && reason.contains(QStringLiteral("重新定位")));
        // 基座版本改变撤销。
        QVERIFY(!m.canReuse(history, "base-v1", history, 0.1, "base-v2", reason));
        QVERIFY(reason.contains(QStringLiteral("基座版本")) && reason.contains(QStringLiteral("重新定位")));
        // 工件位姿变化超阈值撤销。
        const RigidPose moved = pose("workpiece", "base", 11.5, 20, 30, 5, 0, 45);
        QVERIFY(!m.canReuse(history, "base-v1", moved, 0.1, "base-v1", reason));
        QVERIFY(reason.contains(QStringLiteral("定位变化")));
        // 监测更新：残差越限/基座版本变更失效。
        QVERIFY(!m.update(moved, 0.7, "base-v1", reason));
        QVERIFY(!m.hasValidPose && m.invalidReason.contains(QStringLiteral("残差")));
        WorkpiecePoseMonitor m2;
        m2.maxResidualMm = 0.5;
        QVERIFY(m2.update(history, 0.1, "base-v1", reason));
        QVERIFY(!m2.update(history, 0.1, "base-v2", reason));
        QVERIFY(!m2.hasValidPose && m2.invalidReason.contains(QStringLiteral("基座版本")));
        QVERIFY(m2.revision >= 2);
    }
};

QTEST_MAIN(TestGrindingToolPoses)
#include "tst_grinding_tool_poses.moc"
