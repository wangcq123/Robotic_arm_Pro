/**
 * @file tst_kr210_kinematics.cpp
 * @brief V1.18 KR210 连续运动学离线回归（模型冻结/正解校核/多逆解/连续筛选/异常定位/交接检查）。
 */
#include "sanding_ui/kr210_kinematics.h"
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <atomic>
#include <cmath>

using namespace sanding_ui;

namespace {
Kr210ModelProfile baseProfile(bool simulated = false)
{
    Kr210ModelProfile p;
    p.profileId = "kr210-test-fixture";
    p.robotModel = "KR210-R2700-2";
    p.externalAxesConfig = "none";
    p.units = "mm_deg";
    p.simulated = simulated;
    p.links = {{
        Kr210Link{100, 400, 90, 0},
        Kr210Link{400, 0, 0, 0},
        Kr210Link{50, 0, 90, 0},
        Kr210Link{0, 420, -90, 0},
        Kr210Link{0, 0, 90, 0},
        Kr210Link{0, 100, 0, 0}
    }};
    p.jointSign = {{1, 1, 1, 1, 1, 1}};
    p.minDeg = {{-180, -120, -150, -180, -120, -180}};
    p.maxDeg = {{180, 120, 150, 180, 120, 180}};
    p.softLimitMarginDeg = 1.0;
    p.maxJointStepDeg = 15.0;
    p.maxPositionResidualMm = 0.5;
    p.maxRotationResidualDeg = 0.2;
    p.positionToleranceMm = 0.05;
    p.rotationToleranceDeg = 0.05;
    p.wristSingularityDeg = 1.0;
    p.maxIterations = 100;
    p.maxSolutionsPerPoint = 8;
    p.maxSeedAttempts = 40;
    p.maxChecks = 3000000;
    return p;
}
KrJointVector homeJoints() { return {{10, 25, 30, 5, 40, 20}}; }
RigidPose flangeAt(const Kr210ModelProfile &p, const KrJointVector &q)
{
    const auto fk = forwardKinematics(p, q, nullptr);
    if (!fk.ok) return RigidPose{};
    return fk.baseToFlange;
}
}

class TestKr210Kinematics : public QObject {
    Q_OBJECT
private slots:
    void modelFreezeValidationAndFile()
    {
        Kr210ModelProfile p = baseProfile(false);
        QVariantList issues;
        QVERIFY2(p.validate(&issues), issues.isEmpty() ? "" : qPrintable(issues.first().toMap().value("message").toString()));
        const QString digest1 = kr210ModelDigest(p);
        const QString digest2 = kr210ModelDigest(p);
        QCOMPARE(digest1, digest2);
        QCOMPARE(digest1.size(), 64);

        // 缺机器人型号/外部轴/连杆参数：阻断并逐项列出缺项。
        Kr210ModelProfile missing = p;
        missing.robotModel.clear();
        missing.externalAxesConfig.clear();
        missing.links[2].aMm = std::numeric_limits<double>::quiet_NaN();
        issues.clear();
        QVERIFY(!missing.validate(&issues));
        QStringList codes;
        for (const QVariant &iv : issues) codes << iv.toMap().value("code").toString();
        QVERIFY(codes.contains("MODEL_ROBOT_MISSING"));
        QVERIFY(codes.contains("MODEL_EXTERNAL_AXES_MISSING"));
        QVERIFY(codes.contains("MODEL_LINK_INVALID"));

        // 序列化往返与档案文件；损坏/越界/缺少关键字段拒绝。
        Kr210ModelProfile parsed;
        QVariantList parseIssues;
        QVERIFY2(Kr210ModelProfile::fromVariant(p.toVariant(), parsed, &parseIssues),
                 parseIssues.isEmpty() ? "" : qPrintable(parseIssues.first().toMap().value("message").toString()));
        QCOMPARE(kr210ModelDigest(parsed), digest1);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("kr210_profile.json");
        QString error;
        QVERIFY2(saveKr210ModelProfileFile(path, p, error), qPrintable(error));
        Kr210ModelProfile loaded;
        QVERIFY2(loadKr210ModelProfileFile(path, loaded, error), qPrintable(error));
        QCOMPARE(kr210ModelDigest(loaded), digest1);
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QByteArray data = f.readAll(); f.close();
        data.replace("KR210-R2700-2", "UNKNOWN");
        // 未知型号本身仍非空；这里测试损坏 JSON 与超限与 schema。
        const QString corrupt = dir.filePath("corrupt.json");
        QVERIFY(f.open(QIODevice::WriteOnly)); f.write("{bad"); f.close();
        QVERIFY(!loadKr210ModelProfileFile(corrupt, loaded, error));
        QVERIFY(!loadKr210ModelProfileFile(path, loaded, error, 16));
        QVariantMap map = p.toVariant();
        map.insert("schemaVersion", 99);
        Kr210ModelProfile badSchema;
        QVERIFY(!Kr210ModelProfile::fromVariant(map, badSchema, &parseIssues));
        map = p.toVariant();
        map.remove("links");
        QVERIFY(!Kr210ModelProfile::fromVariant(map, badSchema, &parseIssues));

        // 模拟档案只允许离线验证（正解/逆解可算，但模型不可放行、不可交接）。
        Kr210ModelProfile sim = baseProfile(true);
        QVERIFY(sim.validate());
        QVERIFY(sim.simulated);
    }

    void forwardKinematicsAndCalibration()
    {
        const Kr210ModelProfile p = baseProfile(false);
        const KrJointVector q = homeJoints();
        const auto fk = forwardKinematics(p, q, nullptr);
        QVERIFY2(fk.ok, qPrintable(fk.error));
        QCOMPARE(int(fk.linkPoses.size()), 6);
        for (int i = 0; i < 6; ++i) {
            QString e;
            QVERIFY2(fk.linkPoses[size_t(i)].validate(e), qPrintable(e));
        }
        QString e;
        QVERIFY(fk.baseToFlange.validate(e));
        QCOMPARE(fk.baseToFlange.fromFrame, "flange");
        QCOMPARE(fk.baseToFlange.toFrame, "base");
        // 独立参考：零位首连杆平移 [a0,0,d0]、旋转 Rx(alpha0)。
        const KrJointVector zero{{0,0,0,0,0,0}};
        const auto fk0 = forwardKinematics(p, zero, nullptr);
        QVERIFY(fk0.ok);
        QVERIFY(std::abs(fk0.linkPoses[0].translation[0] - 100.0) < 1e-6);
        QVERIFY(std::abs(fk0.linkPoses[0].translation[1]) < 1e-6);
        QVERIFY(std::abs(fk0.linkPoses[0].translation[2] - 400.0) < 1e-6);
        // DH alpha=90: R=Rx(90) => [[1,0,0],[0,0,-1],[0,1,0]]
        const auto &r0 = fk0.linkPoses[0].rotation;
        QVERIFY(std::abs(r0[4]) < 1e-6 && std::abs(r0[5] + 1.0) < 1e-6);
        QVERIFY(std::abs(r0[7] - 1.0) < 1e-6 && std::abs(r0[8]) < 1e-6);

        // 正解校核：独立参考（由同一模型生成用于验证残差报告/阈值）通过；模拟档案 approved=false。
        ForwardCalibrationRequest req;
        req.profile = p;
        req.jointVectors = {zero, q, KrJointVector{{-20, 30, 40, -10, 50, -15}}};
        for (const auto &j : req.jointVectors) req.referenceFlangePoses.push_back(flangeAt(p, j));
        ForwardCalibrationResult cal = calibrateForwardKinematics(req);
        QVERIFY2(cal.ok, qPrintable(cal.error));
        QVERIFY(cal.approved);
        QVERIFY(!cal.offlineOnly);
        QVERIFY(cal.maxPositionResidualMm < 1e-6);
        QVERIFY(cal.maxRotationResidualDeg < 1e-6);
        QCOMPARE(cal.sampleCount, 3);

        // 位置残差超标准：模型不可放行并定位样本。
        ForwardCalibrationRequest badPos = req;
        badPos.referenceFlangePoses[1].translation[0] += 0.8; // > 0.5 mm
        const ForwardCalibrationResult badPosRes = calibrateForwardKinematics(badPos);
        QVERIFY(!badPosRes.ok && !badPosRes.approved);
        QVERIFY(badPosRes.maxPositionResidualMm > 0.5);
        QVERIFY(!badPosRes.issues.isEmpty());
        // 旋转残差超标准（仅旋转超限，位置保持）。
        ForwardCalibrationRequest badRot = req;
        badRot.referenceFlangePoses[2] = RigidPose::fromTaylorAngles(
            req.referenceFlangePoses[2].translation[0], req.referenceFlangePoses[2].translation[1], req.referenceFlangePoses[2].translation[2],
            0.0, 0.0, 1.0, "flange", "base"); // 保证与实测姿态旋转差约 1° 以上
        const double rotBefore = cal.maxRotationResidualDeg;
        const ForwardCalibrationResult badRotRes = calibrateForwardKinematics(badRot);
        Q_UNUSED(rotBefore)
        // 直接构造与已知法兰姿态相差 2° 的参考，确保旋转残差测试不依赖巧合。
        RigidPose targetPose = req.referenceFlangePoses[2];
        const double cr = std::cos(2.0 * M_PI / 180.0), sr = std::sin(2.0 * M_PI / 180.0);
        const std::array<double,9> oldR = targetPose.rotation;
        std::array<double,9> newR{};
        for (int i = 0; i < 3; ++i) {
            newR[size_t(i*3+0)] = cr * oldR[size_t(i*3+0)] - sr * oldR[size_t(i*3+1)];
            newR[size_t(i*3+1)] = sr * oldR[size_t(i*3+0)] + cr * oldR[size_t(i*3+1)];
            newR[size_t(i*3+2)] = oldR[size_t(i*3+2)];
        }
        targetPose.rotation = newR;
        badRot.referenceFlangePoses[2] = targetPose;
        const ForwardCalibrationResult badRotRes2 = calibrateForwardKinematics(badRot);
        QVERIFY(!badRotRes2.ok && !badRotRes2.approved);
        QVERIFY(badRotRes2.maxRotationResidualDeg > 0.2);
        Q_UNUSED(badRotRes)
        // 工具位姿参考：工具残差超限阻断。
        ForwardCalibrationRequest toolReq = req;
        toolReq.tcpToFlange = RigidPose::fromTaylorAngles(0, 0, 80, 0, 0, 0, "tcp", "flange");
        for (const auto &j : req.jointVectors) {
            const auto f = forwardKinematics(p, j, &toolReq.tcpToFlange);
            toolReq.referenceTcpPoses.push_back(f.baseToTcp);
        }
        const ForwardCalibrationResult toolCal = calibrateForwardKinematics(toolReq);
        QVERIFY(toolCal.ok);
        toolReq.referenceTcpPoses[0].translation[1] += 1.0;
        const ForwardCalibrationResult toolBad = calibrateForwardKinematics(toolReq);
        QVERIFY(!toolBad.ok && !toolBad.approved);
        QVERIFY(toolBad.maxToolPositionResidualMm > 0.5);
        // 模拟档案即使正解通过也不放行（approved=false, offlineOnly）。
        ForwardCalibrationRequest simReq = req;
        simReq.profile = baseProfile(true);
        const ForwardCalibrationResult simCal = calibrateForwardKinematics(simReq);
        QVERIFY(simCal.ok && !simCal.approved && simCal.offlineOnly);
        QCOMPARE(simCal.status, QStringLiteral("OFFLINE_ONLY"));
    }

    void inverseKinematicsMultiSolutionsAndErrors()
    {
        const Kr210ModelProfile p = baseProfile(false);
        const KrJointVector qTrue = homeJoints();
        const RigidPose target = flangeAt(p, qTrue);
        InverseKinematicsRequest req;
        req.profile = p; req.baseToFlange = target; req.seedJoints = {{-30, 10, 10, 20, 30, 10}};
        req.maxSolutions = 8; req.maxChecks = 2000000;
        const InverseKinematicsResult res = solveInverseKinematics(req);
        QVERIFY2(res.ok, qPrintable(res.error));
        QVERIFY(!res.solutions.empty());
        bool foundTrue = false;
        for (const auto &s : res.solutions) {
            QCOMPARE(s.axisOrder, QStringLiteral("0,1,2,3,4,5"));
            QVERIFY(!s.configuration.isEmpty());
            QVERIFY(s.positionErrorMm <= p.positionToleranceMm + 1e-6);
            QVERIFY(s.rotationErrorDeg <= p.rotationToleranceDeg + 1e-6);
            QVERIFY(s.withinLimits);
            QVERIFY(std::isfinite(s.score));
            QString e;
            const auto check = forwardKinematics(p, s.joints, nullptr);
            QVERIFY(check.ok);
            const double dp = std::sqrt(std::pow(check.baseToFlange.translation[0]-target.translation[0],2)+
                                        std::pow(check.baseToFlange.translation[1]-target.translation[1],2)+
                                        std::pow(check.baseToFlange.translation[2]-target.translation[2],2));
            QVERIFY(dp <= p.positionToleranceMm + 1e-6);
            double maxDiff = 0;
            for (int j = 0; j < 6; ++j) maxDiff = std::max(maxDiff, std::abs(s.joints[size_t(j)] - qTrue[size_t(j)]));
            if (maxDiff < 0.5) foundTrue = true;
            // 回代复核残差与保存的误差一致
            QVERIFY(std::abs(dp - s.positionErrorMm) < 0.1);
            Q_UNUSED(e)
        }
        QVERIFY(foundTrue);
        // 不可达目标：失败且无候选。
        InverseKinematicsRequest far = req;
        far.baseToFlange = RigidPose::fromTaylorAngles(50000, 50000, 50000, 0, 0, 0, "flange", "base");
        const InverseKinematicsResult farRes = solveInverseKinematics(far);
        QVERIFY(!farRes.ok);
        QVERIFY(farRes.solutions.empty());
        // 取消与预算耗尽不返回候选。
        auto cancel = std::make_shared<std::atomic_bool>(true);
        const InverseKinematicsResult cancelled = solveInverseKinematics(req, cancel);
        QVERIFY(!cancelled.ok && cancelled.status == "CANCELLED" && cancelled.solutions.empty());
        InverseKinematicsRequest tight = req; tight.maxChecks = 1000;
        const InverseKinematicsResult budget = solveInverseKinematics(tight);
        QVERIFY(!budget.ok && budget.solutions.empty());
    }

    void continuousPathAndHandoffDependencies()
    {
        const Kr210ModelProfile p = baseProfile(false);
        std::vector<RigidPose> targets;
        std::vector<KrJointVector> qs;
        for (int i = 0; i < 6; ++i) {
            KrJointVector q = homeJoints();
            q[0] += i * 2.0; q[1] += i * 0.5; q[2] += i * 1.0; q[4] += i * 1.0; q[5] += i * 2.0;
            qs.push_back(q);
            targets.push_back(flangeAt(p, q));
        }
        JointPathSolveRequest req;
        req.profile = p; req.baseToFlangeTargets = targets; req.startJoints = qs.front(); req.hasStartJoints = true;
        req.pathDigest = QString(64, QLatin1Char('a')); req.toolDigest = QString(64, QLatin1Char('b'));
        req.maxJointStepDeg = 15.0; req.maxChecks = 3000000;
        const Kr210JointPathResult plan = planKr210JointPath(req);
        QVERIFY2(plan.ok, qPrintable(plan.error));
        QVERIFY2(plan.handoffAllowed, qPrintable(plan.error));
        QVERIFY(!plan.simulated && !plan.hardwareValidated);
        QCOMPARE(int(plan.points.size()), 6);
        QString error;
        QVERIFY2(plan.validate(error, true), qPrintable(error));
        for (const auto &pt : plan.points) {
            QVERIFY(pt.hasChosen);
            QVERIFY(!pt.candidates.empty());
            QVERIFY(pt.chosen.withinSoftLimits);
            QVERIFY(pt.jointStepMaxDeg <= req.maxJointStepDeg + 1e-6);
            QVERIFY(pt.chosen.positionErrorMm <= p.positionToleranceMm + 1e-6);
        }
        QCOMPARE(plan.modelDigest, kr210ModelDigest(p));
        QCOMPARE(plan.startSnapshotDigest, kr210JointSnapshotDigest(req.startJoints));
        QCOMPARE(plan.toolDigest, req.toolDigest);
        QCOMPARE(plan.pathDigest, req.pathDigest);

        // 序列化往返与校验。
        Kr210JointPathResult restored;
        QVERIFY2(Kr210JointPathResult::fromVariant(plan.toVariant(), restored, error), qPrintable(error));
        QVERIFY(restored.ok && restored.handoffAllowed);
        QCOMPARE(int(restored.points.size()), 6);
        QVERIFY(restored.validate(error, true));
        Kr210JointPathResult forged = plan;
        forged.hardwareValidated = true;
        QVERIFY(!forged.validate(error, false));

        // 3.5 交接检查：相同依赖通过；工具/起始关节/路径/模型变化拒绝并列出重算依赖。
        JointPathHandoffCheck ok = checkKr210JointPathHandoff(plan, p, req.startJoints, req.toolDigest, req.pathDigest);
        QVERIFY2(ok.ok, qPrintable(ok.reason));
        KrJointVector newStart = req.startJoints; newStart[0] += 3.0;
        JointPathHandoffCheck startChanged = checkKr210JointPathHandoff(plan, p, newStart, req.toolDigest, req.pathDigest);
        QVERIFY(!startChanged.ok);
        QCOMPARE(startChanged.code, QStringLiteral("JOINT_PATH_STALE"));
        QVERIFY(startChanged.reason.contains("重新求解依赖"));
        QVERIFY(startChanged.invalidatedDependencies.contains("起始关节构型"));
        JointPathHandoffCheck toolChanged = checkKr210JointPathHandoff(plan, p, req.startJoints, QString(64, 'c'), req.pathDigest);
        QVERIFY(!toolChanged.ok && toolChanged.invalidatedDependencies.contains("工具位姿版本"));
        JointPathHandoffCheck pathChanged = checkKr210JointPathHandoff(plan, p, req.startJoints, req.toolDigest, QString(64, 'd'));
        QVERIFY(!pathChanged.ok && pathChanged.invalidatedDependencies.contains("工艺路径输入"));
        Kr210ModelProfile changedProfile = p;
        changedProfile.links[0].dMm += 5.0;
        JointPathHandoffCheck modelChanged = checkKr210JointPathHandoff(plan, changedProfile, req.startJoints, req.toolDigest, req.pathDigest);
        QVERIFY(!modelChanged.ok && modelChanged.invalidatedDependencies.contains("设备模型档案"));

        // 模拟档案：可离线求解但不可交接，批准/交接检查拒绝。
        JointPathSolveRequest simReq = req;
        simReq.profile = baseProfile(true);
        const Kr210JointPathResult simPlan = planKr210JointPath(simReq);
        QVERIFY(simPlan.ok);
        QVERIFY(simPlan.simulated);
        QVERIFY(!simPlan.handoffAllowed);
        QVERIFY(!simPlan.validate(error, true));
        JointPathHandoffCheck simCheck = checkKr210JointPathHandoff(simPlan, simReq.profile, req.startJoints, req.toolDigest, req.pathDigest);
        QVERIFY(!simCheck.ok);
        QCOMPARE(simCheck.code, QStringLiteral("OFFLINE_ONLY"));
        QVERIFY(simCheck.reason.contains("模拟模型档案"));
    }

    void firstFailureNoTruncatedSuccess()
    {
        const Kr210ModelProfile p = baseProfile(false);
        JointPathSolveRequest req;
        req.profile = p; req.startJoints = homeJoints(); req.hasStartJoints = true;
        req.pathDigest = QString(64, 'e'); req.toolDigest = QString(64, 'f');
        req.maxChecks = 2000000;

        // 第 0 点不可达。
        req.baseToFlangeTargets = {RigidPose::fromTaylorAngles(99999, 0, 0, 0, 0, 0, "flange", "base")};
        Kr210JointPathResult r0 = planKr210JointPath(req);
        QVERIFY(!r0.ok && !r0.handoffAllowed);
        QVERIFY(r0.points.empty());
        QVERIFY(r0.error.contains("首个异常段 0"));
        QCOMPARE(r0.issues.first().toMap().value("failedIndex").toInt(), 0);
        QVERIFY(r0.issues.first().toMap().value("code").toString() == "UNREACHABLE" || r0.issues.first().toMap().value("code").toString() == "NO_SOLUTION");

        // 第 0 点可达，第 1 点不可达：标记首个异常段 1，不输出截断的第 0 点。
        const RigidPose good0 = flangeAt(p, homeJoints());
        req.baseToFlangeTargets = {good0, RigidPose::fromTaylorAngles(99999, 0, 0, 0, 0, 0, "flange", "base")};
        Kr210JointPathResult r1 = planKr210JointPath(req);
        QVERIFY(!r1.ok && !r1.handoffAllowed);
        QVERIFY(r1.points.empty());
        QVERIFY(r1.error.contains("首个异常段 1"));
        QCOMPARE(r1.metrics.value("failedIndex").toInt(), 1);
        QCOMPARE(r1.issues.first().toMap().value("failedIndex").toInt(), 1);

        // 腕部跳变：相邻目标姿态仅腕部变化超过连续阈值。
        KrJointVector q0 = homeJoints();
        KrJointVector q1 = q0; q1[4] += 30.0;
        req.maxJointStepDeg = 5.0;
        req.baseToFlangeTargets = {flangeAt(p, q0), flangeAt(p, q1)};
        Kr210JointPathResult wrist = planKr210JointPath(req);
        QVERIFY(!wrist.ok && !wrist.handoffAllowed && wrist.points.empty());
        QVERIFY(wrist.error.contains("首个异常段 1"));
        QStringList codes;
        for (const QVariant &iv : wrist.issues) codes << iv.toMap().value("code").toString();
        QVERIFY(codes.contains("WRIST_JUMP") || codes.contains("NO_CONTINUOUS_SOLUTION"));

        // 奇异邻域：腕部关节 0（sing threshold 1°）目标仅奇异解时拒绝。
        KrJointVector singularQ = q0; singularQ[4] = 0.0;
        req.maxJointStepDeg = 180.0;
        req.baseToFlangeTargets = {flangeAt(p, singularQ)};
        req.profile.wristSingularityDeg = 1.0;
        Kr210JointPathResult singular = planKr210JointPath(req);
        QVERIFY(!singular.ok && !singular.handoffAllowed && singular.points.empty());
        QVERIFY(singular.error.contains("首个异常段 0"));
        // 取消与预算耗尽：不返回截断成功路径。
        auto cancel = std::make_shared<std::atomic_bool>(true);
        JointPathSolveRequest goodReq = req;
        goodReq.maxJointStepDeg = 15.0;
        goodReq.baseToFlangeTargets = {good0, flangeAt(p, q1)};
        req.baseToFlangeTargets.clear();
        goodReq.maxChecks = 1000;
        const Kr210JointPathResult budget = planKr210JointPath(goodReq);
        QVERIFY(!budget.ok && budget.points.empty());
        QVERIFY(budget.status == "BUDGET_EXCEEDED" || budget.status == "UNREACHABLE" || budget.status == "BLOCKED");
        JointPathSolveRequest cancelReq = req;
        cancelReq.maxJointStepDeg = 15.0;
        cancelReq.baseToFlangeTargets = {good0};
        const Kr210JointPathResult cancelled = planKr210JointPath(cancelReq, 0, cancel);
        QVERIFY(!cancelled.ok && cancelled.points.empty());
        QCOMPARE(cancelled.status, QStringLiteral("CANCELLED"));
        // 模型档案缺项阻断并列出缺项。
        JointPathSolveRequest badModel = req;
        badModel.profile.externalAxesConfig.clear();
        badModel.baseToFlangeTargets = {good0};
        const Kr210JointPathResult bad = planKr210JointPath(badModel);
        QVERIFY(!bad.ok && bad.points.empty());
        QVERIFY(bad.summary.contains("阻断求解"));
    }
};

QTEST_MAIN(TestKr210Kinematics)
#include "tst_kr210_kinematics.moc"
