#ifndef GRINDING_PATH_PLANNER_H
#define GRINDING_PATH_PLANNER_H

/**
 * @file grinding_path_planner.h
 * @brief 打磨工艺路径生成：路径契约、批次复核、工具参数、边界提取、往复/线偏置路径、
 *        禁磨区/曲面贴合/局部姿态校验、真实指标、顺序优化与离线保存恢复。
 *
 * 本模块为纯离线几何计算，不依赖相机 SDK/QML/设备通信，不生成基座位姿或关节路径，
 * 也不授予任何真实运动许可。所有坐标统一为工件坐标系（mm）。
 */
#include "sanding_ui/grinding_target.h"

#include <QVariantMap>
#include <QVariantList>
#include <QStringList>
#include <atomic>
#include <array>
#include <memory>
#include <vector>

namespace sanding_ui {

constexpr int kGrindingPathSchemaVersion = 1;
constexpr int kMaxPathSegments = 8192;
constexpr int kMaxPathPointsPerSegment = 200000;
constexpr int kMaxPathTotalPoints = 500000;
constexpr qint64 kDefaultPathFileMaxBytes = 16 * 1024 * 1024;
constexpr qint64 kMaxPathFileMaxBytes = 64 * 1024 * 1024;

enum class PathSegmentType { Approach, Contact, Retract, Transition };
QString pathSegmentTypeName(PathSegmentType type);
bool pathSegmentTypeFromName(const QString &name, PathSegmentType &type);

/** @brief 路径工具参数（毫米/比例）；合法值随配方版本保存在路径结果中。 */
struct PathToolParameters {
    double toolDiameterMm = 80.0;
    double effectiveWidthMm = 10.0;
    double edgeMarginMm = 0.0;
    int passes = 1;
    double overlapRatio = 0.0; ///< 0 <= overlap < 1（不是百分数）
    QString recipeId = QStringLiteral("path-default");
    QString recipeVersion = QStringLiteral("grinding-path-recipe-v1");

    bool validate(QVariantList *issues = nullptr) const;
    double spacingMm() const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, PathToolParameters &params,
                            QVariantList *issues = nullptr);
};

/** @brief 进退刀与转场参数；缺失或非法时阻断路径交接。 */
struct PathTransitionParameters {
    double approachMm = 5.0;
    double retractMm = 5.0;
    double clearanceMm = 10.0;

    bool validate(QString &field, QString &error) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, PathTransitionParameters &params,
                            QString &error);
};

/** @brief 单段路径契约；每段绑定批次摘要、目标、段号、类型、坐标系、法向/切向与版本。 */
struct GrindingPathSegment {
    QString batchDigest;
    QString targetId;
    QString targetName;
    QString targetKind;
    int segmentIndex = 0;
    PathSegmentType type = PathSegmentType::Contact;
    QString coordinateFrame = QStringLiteral("workpiece");
    std::vector<std::array<double, 3>> points;   ///< 毫米位置
    std::vector<std::array<double, 3>> normals;  ///< 单位法向
    std::vector<std::array<double, 3>> tangents; ///< 单位切向
    std::vector<std::array<double, 3>> localX;   ///< 接触局部参考系 X 轴
    std::vector<std::array<double, 3>> localY;   ///< 接触局部参考系 Y 轴（Z=法向）
    QString processRef;                         ///< 配方引用 recipeId@version
    QString version = QStringLiteral("grinding-path-v1");
    int passIndex = 1;
    double passOffsetMm = 0.0;
    bool directionReversed = false;
    bool needsObstacleAvoidance = false;
    bool hasProblem = false;
    QString issue;
    std::vector<std::array<int, 2>> violationRanges; ///< 样本索引闭区间 [first,last]
    double lengthMm = 0.0;
    double maxSurfaceDeviationMm = 0.0;

    bool validate(QString &error) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, GrindingPathSegment &segment, QString &error);
};

/** @brief 加工域边界环；kind=outer/hole/island，孤岛独立编号。 */
struct PathBoundaryLoop {
    QString id;
    QString targetId;
    QString kind = QStringLiteral("outer");
    bool closed = false;
    std::vector<std::array<double, 3>> points;
    double signedAreaMm2 = 0.0;

    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, PathBoundaryLoop &loop, QString &error);
};

/** @brief 可定位的问题记录（问题位置为工件坐标 mm）。 */
struct PathProblem {
    QString code;
    QString targetId;
    QString segmentType;
    int segmentIndex = -1;
    int pointIndex = -1;
    std::array<double, 3> position{{0, 0, 0}};
    QString message;

    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, PathProblem &problem, QString &error);
};

/** @brief 路径真实统计；覆盖不重复计数，分母无效或未定时保持未知。 */
struct GrindingPathMetrics {
    int totalPoints = 0;
    int contactSegments = 0;
    int transitionSegments = 0;
    double contactLengthMm = 0.0;
    double airLengthMm = 0.0;
    double totalLengthMm = 0.0;
    bool coverageKnown = false;
    double coverage = -1.0;          ///< 面优先：覆盖面积/有效目标面积；线另报。
    bool faceCoverageKnown = false;
    double faceCoverage = -1.0;
    double coveredAreaMm2 = -1.0;
    double targetAreaMm2 = -1.0;
    bool lineCoverageKnown = false;
    double lineCoverage = -1.0;
    double coveredLengthMm = -1.0;
    double targetLengthMm = -1.0;
    double nominalSpacingMm = 0.0;
    double edgeResidualWidthMm = -1.0;
    bool timeKnown = false;
    double estimatedTimeSec = -1.0;  ///< 未定时为负值，不显示固定工时
    double maxSurfaceDeviationMm = 0.0;
    int problemCount = 0;

    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, GrindingPathMetrics &metrics, QString &error);
};

/** @brief 离线路径规划请求；exclusions/scanDirection/startPoint 均为工件坐标系。 */
struct PathPlanningRequest {
    PathToolParameters tool;
    PathTransitionParameters transition;
    std::vector<TargetBox> exclusions;
    bool hasStartPoint = false;
    std::array<double, 3> startPoint{{0, 0, 0}};
    bool hasScanDirection = false;
    std::array<double, 3> scanDirection{{1, 0, 0}};
    double boundaryCellMm = 1.0;
    double lineResampleStepMm = 1.0;
    double lineOffsetSpacingMm = -1.0; ///< <0 时使用 tool.spacingMm()
    double surfaceToleranceMm = 2.0;
    double normalNeighborRadiusMm = 3.0;
    double maxNormalAngleDeg = 45.0;
    int minNeighbors = 3;
    double snapToleranceMm = 2.0;
    qint64 maxChecks = 50000000;

    bool validate(QVariantList *issues = nullptr) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, PathPlanningRequest &request,
                            QVariantList *issues = nullptr);
};

/** @brief 离线路径规划结果；ok/handoffAllowed 仅表示软件与契约条件，不代表设备可用。 */
struct GrindingPathPlan {
    int schemaVersion = kGrindingPathSchemaVersion;
    QString algorithmVersion = QStringLiteral("grinding-path-v1");
    QString mode = QStringLiteral("offline");
    bool hardwareValidated = false;
    bool ok = false;
    bool handoffAllowed = false;
    bool restoredForPreviewOnly = false;
    QString status; ///< PLANNED / BLOCKED / INVALID_INPUT / CANCELLED / BUDGET_EXCEEDED
    QString error;
    QString batchDigest;
    GeometryContext context;
    quint64 selectionRevision = 0;
    QString createdAt;
    PathToolParameters tool;
    PathTransitionParameters transition;
    QString processRef;
    std::vector<GrindingPathSegment> segments;
    std::vector<PathProblem> problems;
    std::vector<PathBoundaryLoop> boundaries;
    GrindingPathMetrics metrics;
    QString summary;
    int totalChecks = 0;
    double elapsedMs = 0.0;

    bool validate(QString &error, bool requireHandoff = false) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, GrindingPathPlan &plan, QString &error);
};

/** @brief 顺序优化建议：仅在锁定顺序约束内比较转场长度。 */
struct PathOrderSuggestion {
    bool ok = false;
    QString error;
    QStringList originalOrder;
    QStringList suggestedOrder;
    QStringList lockedTargets;
    double originalTransitionMm = 0.0;
    double suggestedTransitionMm = 0.0;
    double savingMm = 0.0;
    bool changed = false;

    QVariantMap toVariant() const;
};

/** @brief 批次摘要（基于完整确认批次内容，确定性 SHA-256）。 */
QString grindingTargetBundleDigest(const ConfirmedTargetBundle &bundle);

/** @brief 批次复核：逐项收集阻断原因（空批次、失效/未确认、未审核候选、演示来源等）。 */
QVariantList reviewTargetBatchForPathPlanning(const ConfirmedTargetBundle &bundle);

/**
 * @brief 生成离线打磨工艺路径。
 *
 * 输出工件局部接触路径与显式进退刀/转场；任何校验失败、取消或预算耗尽都不返回
 * 可交接的部分批次（segments 清空，ok/handoffAllowed 为 false）。
 */
GrindingPathPlan planGrindingPath(const ConfirmedTargetBundle &bundle,
                                  const BackendPointCloud &cloud,
                                  const PathPlanningRequest &request,
                                  quint64 requestId = 0,
                                  const std::shared_ptr<std::atomic_bool> &cancel = {});

/** @brief 面目标域边界提取（外轮廓/内孔/孤岛），用于边界回归与诊断。 */
std::vector<PathBoundaryLoop> extractFaceBoundaryLoops(
    const BackendPointCloud &cloud, const GrindingTarget &target, double cellMm,
    std::vector<PathProblem> *problems = nullptr, qint64 maxChecks = 50000000,
    const std::shared_ptr<std::atomic_bool> &cancel = {}, int *checksUsed = nullptr);

/** @brief 弧长重采样：开线保留端点及不足一步的尾段；闭线接缝连续且无零长段。 */
bool resampleGrindingPolyline(const std::vector<std::array<double, 3>> &input, bool closed,
                              double stepMm, std::vector<std::array<double, 3>> &output,
                              QString &error);

/** @brief 构造一致朝向的右手正交接触参考系：Z=法向，X=前进方向去法向分量，Y=Z×X。 */
bool buildPathLocalFrame(const std::array<double, 3> &normal,
                         const std::array<double, 3> &forward,
                         std::array<double, 3> &xAxis, std::array<double, 3> &yAxis,
                         std::array<double, 3> &zAxis, QString &error);

/** @brief 多目标转场顺序建议；锁定目标保持原有相对次序，其余目标可调整。 */
PathOrderSuggestion optimizeTargetOrder(const ConfirmedTargetBundle &bundle,
                                        const BackendPointCloud *cloud = nullptr);

/** @brief 原子保存路径结果；仅在完整落盘后返回 true。 */
bool saveGrindingPathFile(const QString &path, const GrindingPathPlan &plan, QString &error,
                          qint64 maxBytes = kDefaultPathFileMaxBytes);
/** @brief 校验并读取路径文件；失败时清空输出且不覆盖已有数据。 */
bool loadGrindingPathFile(const QString &path, GrindingPathPlan &plan, QString &error,
                          qint64 maxBytes = kDefaultPathFileMaxBytes);

} // namespace sanding_ui

#endif // GRINDING_PATH_PLANNER_H
