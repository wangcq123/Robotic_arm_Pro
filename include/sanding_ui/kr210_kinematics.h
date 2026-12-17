#ifndef KR210_KINEMATICS_H
#define KR210_KINEMATICS_H

/**
 * @file kr210_kinematics.h
 * @brief V1.18 KR210 连续运动学纯离线模块：冻结模型档案、正解校核、多组逆解筛选、
 *        奇异/翻腕/不可达检测、起始与工具依赖检查。仅输出未定时六轴关节路径，
 *        不发送机器人指令、不做碰撞避障或时间参数化、不声明硬件验收。
 */
#include "sanding_ui/grinding_tool_poses.h"
#include "sanding_ui/joint_trajectory.h"

#include <QVariantList>
#include <QVariantMap>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace sanding_ui {

constexpr int kKr210SchemaVersion = 1;
using KrJointVector = std::array<double, kJointCount>;

/** @brief 标准 DH 连杆参数（mm/deg）与约定；参数全部来自冻结档案，不硬编码。 */
struct Kr210Link {
    double aMm = 0.0;
    double dMm = 0.0;
    double alphaDeg = 0.0;
    double thetaOffsetDeg = 0.0;
    bool validate(QString &error) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, Kr210Link &link, QString &error);
};

/** @brief 冻结设备模型档案；缺失型号/外部轴/参数/限位时阻断求解。 */
struct Kr210ModelProfile {
    int schemaVersion = kKr210SchemaVersion;
    QString profileId;
    QString robotModel;
    QString externalAxesConfig; ///< 必须显式（"none" 或外部轴配置标识）
    QString units = QStringLiteral("mm_deg");
    bool simulated = true;      ///< 模拟档案只允许离线验证，不可交接
    std::array<Kr210Link, kJointCount> links{};
    std::array<double, kJointCount> jointSign{{1, 1, 1, 1, 1, 1}};
    std::array<double, kJointCount> minDeg{{-180, -145, -120, -350, -120, -350}};
    std::array<double, kJointCount> maxDeg{{180, 0, 150, 350, 120, 350}}; // 示例值需由实际档案覆盖
    double maxPositionResidualMm = 0.5;
    double maxRotationResidualDeg = 0.2;
    double maxJointStepDeg = 15.0;
    double softLimitMarginDeg = 0.0;
    double wristSingularityDeg = 1.0;
    double positionToleranceMm = 0.05;
    double rotationToleranceDeg = 0.05;
    int maxIterations = 80;
    int maxSolutionsPerPoint = 8;
    int maxSeedAttempts = 32;
    qint64 maxChecks = 3000000;

    bool validate(QVariantList *issues = nullptr) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, Kr210ModelProfile &profile,
                            QVariantList *issues = nullptr);
};

QString kr210ModelDigest(const Kr210ModelProfile &profile);
QString kr210JointSnapshotDigest(const KrJointVector &joints);
QString kr210JointPathDigest(const QString &modelDigest, const QString &startDigest,
                             const QString &toolDigest, const QString &pathDigest,
                             const std::vector<RigidPose> &targets);
bool saveKr210ModelProfileFile(const QString &path, const Kr210ModelProfile &profile, QString &error);
bool loadKr210ModelProfileFile(const QString &path, Kr210ModelProfile &profile, QString &error,
                               qint64 maxBytes = 2 * 1024 * 1024);

struct ForwardKinematicsResult {
    bool ok = false;
    QString error;
    RigidPose baseToFlange;
    RigidPose baseToTcp;
    std::vector<RigidPose> linkPoses; ///< 各连杆相对基座位姿（索引 0..5）
};

/** @brief 正解：标准 DH 正变换与可选工具链（tcpToFlange）。 */
ForwardKinematicsResult forwardKinematics(const Kr210ModelProfile &profile,
                                         const KrJointVector &joints,
                                         const RigidPose *tcpToFlange = nullptr);
/** @brief 几何雅可比（位置 mm/deg，姿态 deg/deg）与可操作度；用于逆解和奇异检测。 */
bool kinematicJacobian(const Kr210ModelProfile &profile, const KrJointVector &joints,
                       double jacobian[6][6], double &manipulability, QString &error);

struct ForwardCalibrationRequest {
    Kr210ModelProfile profile;
    std::vector<KrJointVector> jointVectors;
    std::vector<RigidPose> referenceFlangePoses;
    RigidPose tcpToFlange; ///< 可选工具位姿参考（from=tcp,to=flange）
    std::vector<RigidPose> referenceTcpPoses; ///< 与 jointVectors 对应（可选）
};
struct ForwardCalibrationResult {
    bool ok = false;
    bool approved = false;
    bool offlineOnly = true;
    QString status;
    QString error;
    int sampleCount = 0;
    double maxPositionResidualMm = 0.0;
    double maxRotationResidualDeg = 0.0;
    double maxToolPositionResidualMm = 0.0;
    double maxToolRotationResidualDeg = 0.0;
    int worstSample = -1;
    QVariantList issues;
    QVariantMap toVariant() const;
};
ForwardCalibrationResult calibrateForwardKinematics(const ForwardCalibrationRequest &request);

/** @brief 单点多组逆解候选（保留轴序、构型、回代误差、限位/奇异标记）。 */
struct InverseKinematicsSolution {
    KrJointVector joints{};
    QString axisOrder = QStringLiteral("0,1,2,3,4,5");
    QString configuration; ///< 肩/肘/腕构型标识
    bool withinLimits = false;
    bool withinSoftLimits = false;
    bool singular = false;
    bool wristFlip = false;
    double manipulability = 0.0;
    double positionErrorMm = 0.0;
    double rotationErrorDeg = 0.0;
    double jointDistanceDeg = 0.0;
    double score = 0.0;
    QVariantMap toVariant() const;
};

struct InverseKinematicsRequest {
    Kr210ModelProfile profile;
    RigidPose baseToFlange; ///< flange->base
    KrJointVector seedJoints{};
    int maxSolutions = 8;
    double jointSeedSpanDeg = 180.0;
    double maxStepDeg = 20.0;
    qint64 maxChecks = 300000;
};
struct InverseKinematicsResult {
    bool ok = false;
    bool offlineOnly = true;
    QString status;
    QString error;
    std::vector<InverseKinematicsSolution> solutions;
    qint64 checks = 0;
    QVariantMap toVariant() const;
};
InverseKinematicsResult solveInverseKinematics(const InverseKinematicsRequest &request,
                                               const std::shared_ptr<std::atomic_bool> &cancel = {});

struct JointPathSolveRequest {
    Kr210ModelProfile profile;
    std::vector<RigidPose> baseToFlangeTargets;
    KrJointVector startJoints{};
    bool hasStartJoints = false;
    QString pathDigest;
    QString toolDigest;
    double maxJointStepDeg = -1.0; // <0 用档案值
    double softLimitMarginDeg = -1.0;
    double wristSingularityDeg = -1.0;
    int maxSolutionsPerPoint = -1;
    qint64 maxChecks = 3000000;
    bool rejectSingular = true;
};
struct JointPathPoint {
    int index = 0;
    RigidPose targetFlange;
    std::vector<InverseKinematicsSolution> candidates;
    InverseKinematicsSolution chosen;
    bool hasChosen = false;
    double jointStepMaxDeg = 0.0;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, JointPathPoint &point, QString &error);
};
struct Kr210JointPathResult {
    int schemaVersion = kKr210SchemaVersion;
    QString algorithmVersion = QStringLiteral("kr210-joint-path-v1");
    bool ok = false;
    bool handoffAllowed = false;
    bool hardwareValidated = false;
    bool simulated = false;
    QString status;
    QString error;
    QString profileId;
    QString robotModel;
    QString modelDigest;
    QString startSnapshotDigest;
    QString toolDigest;
    QString pathDigest;
    std::vector<JointPathPoint> points;
    QVariantList issues;
    QVariantMap metrics;
    QString summary;

    bool validate(QString &error, bool requireHandoff = false) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, Kr210JointPathResult &result, QString &error);
};
Kr210JointPathResult planKr210JointPath(const JointPathSolveRequest &request, quint64 requestId = 0,
                                        const std::shared_ptr<std::atomic_bool> &cancel = {});

/** @brief 3.5 交接检查：工具、起始关节、路径或模型档案变化拒绝旧路径并说明重算依赖。 */
struct JointPathHandoffCheck {
    bool ok = false;
    QString code;
    QString reason;
    QStringList invalidatedDependencies;
    QVariantMap toVariant() const;
};
JointPathHandoffCheck checkKr210JointPathHandoff(const Kr210JointPathResult &result,
                                                 const Kr210ModelProfile &currentProfile,
                                                 const KrJointVector &currentStartJoints,
                                                 const QString &currentToolDigest,
                                                 const QString &currentPathDigest);

} // namespace sanding_ui

#endif // KR210_KINEMATICS_H
