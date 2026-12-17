#ifndef GRINDING_TOOL_POSES_H
#define GRINDING_TOOL_POSES_H

/**
 * @file grinding_tool_poses.h
 * @brief V1.17 工件定位与工具姿态：坐标链与基准点校验、标定来源复核、工具几何补偿、
 *        控制柜姿态往返转换、工件移动监测及基座系 TCP/法兰离线位姿序列。
 *
 * 纯离线计算，不依赖相机 SDK/QML/设备通信，不发送机器人指令、不声明硬件验收。
 * 变换约定：RigidPose 由 fromFrame 映射到 toFrame（列向量左乘），平移/位置单位 mm。
 */
#include "sanding_ui/grinding_path_planner.h"

#include <QVariantList>
#include <QVariantMap>
#include <array>
#include <memory>
#include <vector>

namespace sanding_ui {

constexpr int kGrindingToolPoseSchemaVersion = 1;

struct RigidPose {
    QString fromFrame;
    QString toFrame;
    QString unit = QStringLiteral("mm");
    std::array<double, 9> rotation{{1, 0, 0, 0, 1, 0, 0, 0, 1}}; ///< 行主序旋转矩阵
    std::array<double, 3> translation{{0, 0, 0}};

    bool validate(QString &error) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, RigidPose &pose, QString &error);
    static RigidPose identity(const QString &fromFrame, const QString &toFrame);
    static RigidPose fromTaylorAngles(double x, double y, double z, double a, double b, double c,
                                      const QString &fromFrame, const QString &toFrame);
    std::array<double, 3> mapPoint(const std::array<double, 3> &p) const;
    std::array<double, 3> mapVector(const std::array<double, 3> &v) const;
    std::array<double, 4> rotationQuaternion() const; ///< 归一化(x,y,z,w)，w>=0
};

bool composeRigidPoses(const RigidPose &second, const RigidPose &first, RigidPose &out, QString &error);
bool invertRigidPose(const RigidPose &input, RigidPose &out, QString &error);
QString rigidPoseDigest(const RigidPose &pose);
QString grindingPathPlanDigest(const GrindingPathPlan &plan);

/** @brief 2.1 坐标链验证请求：独立已知点（工件系）与相机观测点（相机系）。 */
struct CoordinateChainRequest {
    QString mounting = QStringLiteral("eye_to_hand"); ///< eye_in_hand / eye_to_hand
    RigidPose baseToWorkpiece; ///< from=workpiece, to=base（夹具变换，非零旋转）
    RigidPose cameraExtrinsic; ///< eye_in_hand: camera->flange；eye_to_hand: camera->base
    RigidPose baseToFlange;    ///< eye_in_hand 采集时 flange->base
    std::vector<std::array<double, 3>> workpiecePoints;
    std::vector<std::array<double, 3>> cameraPoints;
    double maxErrorMm = 0.5;
    double maxRoundTripErrorMm = 1e-6;

    bool validate(QVariantList *issues = nullptr) const;
};

struct CoordinateChainResult {
    bool ok = false;
    QString status;
    QString error;
    QString mounting;
    int pointCount = 0;
    double maxReferenceErrorMm = 0.0;
    double maxRoundTripErrorMm = 0.0;
    RigidPose baseToCamera; ///< 合成 camera->base
    QVariantMap toVariant() const;
};

/** @brief 分别验证眼在手上/眼在外的正反变换与独立基准点误差。 */
CoordinateChainResult validateCoordinateChain(const CoordinateChainRequest &request);

/** @brief 2.2 标定来源复核：列出来源缺失/失配，禁止零旋转补齐。 */
struct CalibrationPoseSources {
    bool hasHandEye = false;
    RigidPose handEye;
    QString mounting;
    bool hasFlangePose = false;
    bool flangeOrientationValid = false;
    RigidPose baseToFlange;
    qint64 flangeTimestampMs = 0;
    bool hasCameraTarget = false;
    bool cameraTargetOrientationValid = false;
    RigidPose cameraToTarget;
    qint64 cameraTimestampMs = 0;
    bool hasWorkpieceFixture = false;
    RigidPose baseToWorkpiece;
    bool hasTcpResult = false;
    bool tcpOrientationAvailable = false;
    RigidPose tcpToFlange;
    qint64 maxSourceSkewMs = 500;
    double maxHandEyeErrorMm = 1.0;
    double handEyeErrorMm = 0.0;
    RigidPose baseToFlangeAtCapture; ///< 眼在手上采集时法兰位姿（用于配对）
    qint64 captureFlangeTimestampMs = 0;
};

struct PoseSourceReview {
    bool ok = false;
    bool complete = false;
    QString error;
    QStringList missing;
    QStringList mismatched;
    QVariantList issues;
    QVariantMap toVariant() const;
};

PoseSourceReview reviewCalibrationPoseSources(const CalibrationPoseSources &sources);

/** @brief 2.3 工具几何补偿参数与连续位姿结果。 */
struct ToolGeometryParameters {
    double tiltDeg = 5.0;
    double toolOffsetMm = 50.0;
    double wearOffsetMm = 0.0;
    QString wearVersion = QStringLiteral("wear-v1");
    QString recipeId = QStringLiteral("tool-pose-default");
    QString recipeVersion = QStringLiteral("tool-pose-recipe-v1");
    double maxContactErrorMm = 0.5;
    double maxPoseJumpDeg = 20.0;
    QString angularConvention = QStringLiteral("KUKA_ABC_ZYX");
    double maxRoundTripErrorDeg = 0.01;

    bool validate(QVariantList *issues = nullptr) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, ToolGeometryParameters &params,
                            QVariantList *issues = nullptr);
};

struct ToolPoseSample {
    std::array<double, 3> position{{0, 0, 0}};
    std::array<double, 3> normal{{0, 0, 1}};
    std::array<double, 3> tangent{{1, 0, 0}};
    QString targetId;
    int segmentIndex = -1;
    int pointIndex = -1;
    bool hasKnownFlangePose = false;
    RigidPose knownBaseToFlange; ///< 可选：独立已知法兰位姿用于反算接触点验证
};

struct ToolPosePlanRequest {
    QString pathDigest;
    RigidPose baseToWorkpiece; ///< workpiece->base
    RigidPose tcpToFlange;     ///< tcp->flange
    ToolGeometryParameters tool;
    std::vector<ToolPoseSample> samples;
    QString baseVersion = QStringLiteral("base-v1");
    double fixtureResidualMm = 0.0;
    double maxFixtureResidualMm = 0.5;
    bool poseSourceReviewed = false; ///< 若启用，则必须完整通过来源复核（无零旋转补齐）
    qint64 maxChecks = 5000000;

    bool validate(QVariantList *issues = nullptr) const;
};

struct ComputedToolPose {
    QString targetId;
    int segmentIndex = -1;
    int pointIndex = -1;
    RigidPose baseToTcp;    ///< tcp->base
    RigidPose baseToFlange; ///< flange->base
    RigidPose workpieceToContact; ///< contact->workpiece（接触局部参考系）
    std::array<double, 3> contactRecomputed{{0, 0, 0}};
    double inverseErrorMm = 0.0;
    double rotationJumpDeg = 0.0;
    double a = 0.0, b = 0.0, c = 0.0; ///< 控制柜约定角度（连续符号后转换）
    double cabinetRoundTripErrorDeg = 0.0;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, ComputedToolPose &pose, QString &error);
};

struct GrindingToolPosePlan {
    int schemaVersion = 1;
    QString algorithmVersion = QStringLiteral("grinding-tool-pose-v1");
    bool ok = false;
    bool handoffAllowed = false;
    bool hardwareValidated = false;
    QString status;
    QString error;
    QString pathDigest;
    QString baseVersion;
    double fixtureResidualMm = 0.0;
    ToolGeometryParameters tool;
    RigidPose baseToWorkpiece;
    RigidPose tcpToFlange;
    std::vector<ComputedToolPose> poses;
    QVariantList issues;
    QVariantMap metrics;
    QString summary;

    bool validate(QString &error, bool requireHandoff = false) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, GrindingToolPosePlan &plan, QString &error);
};

/** @brief 2.3 计算连续基座系 TCP/法兰位姿并反算接触点；姿态突变定位到段号。 */
GrindingToolPosePlan planGrindingToolPoses(const ToolPosePlanRequest &request,
                                           quint64 requestId = 0,
                                           const std::shared_ptr<std::atomic_bool> &cancel = {});

/** @brief 从已知基座系法兰/TCP 与工具几何反算工件系接触点。 */
bool solveToolContactPoint(const RigidPose &baseToWorkpiece, const RigidPose &baseToFlange,
                           const RigidPose &tcpToFlange, const ToolGeometryParameters &tool,
                           const std::array<double, 3> &normal, const std::array<double, 3> &tangent,
                           RigidPose &workpieceToContact, std::array<double, 3> &contactPoint,
                           QString &error);

/** @brief 2.4 控制柜姿态往返转换（显式约定）与连续路径检查。 */
struct PoseConversionResult {
    double qx = 0, qy = 0, qz = 0, qw = 1;
    double a = 0, b = 0, c = 0;
    double rotationErrorDeg = 0.0;
    bool gimbalLock = false;
    bool ok = false;
    QString error;
};

PoseConversionResult convertInternalToControlCabinet(const std::array<double, 4> &quaternion,
                                                     const QString &convention,
                                                     double maxErrorDeg = 0.01);
bool checkControlCabinetConversion(const RigidPose &internalPose, const QString &convention,
                                   double maxErrorDeg, PoseConversionResult &result);
/** @brief 连续化四元数并验证相邻姿态旋转跳变。 */
bool checkPoseSequenceContinuity(const std::vector<std::array<double, 4>> &quaternions,
                                 double maxJumpDeg, int &jumpIndex, double &jumpDeg,
                                 QString &error);

/** @brief 2.5 工件移动监测：残差越限或基座版本改变撤销历史位姿与复用。 */
struct WorkpiecePoseMonitor {
    bool hasValidPose = false;
    RigidPose baseToWorkpiece;
    QString baseVersion;
    double maxResidualMm = 0.5;
    quint64 revision = 0;
    QString invalidReason;

    bool update(const RigidPose &newPose, double residualMm, const QString &newBaseVersion,
                QString &reason);
    bool canReuse(const RigidPose &historicalPose, const QString &historicalBaseVersion,
                  const RigidPose &currentPose, double currentResidualMm,
                  const QString &currentBaseVersion, QString &reason) const;
    void invalidate(const QString &reason);
};

} // namespace sanding_ui

#endif // GRINDING_TOOL_POSES_H
