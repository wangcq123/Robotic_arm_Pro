#ifndef GRINDING_TARGET_H
#define GRINDING_TARGET_H

/**
 * @file grinding_target.h
 * @brief 打磨目标（面/线）数据契约、版本上下文与有界空间索引。
 *
 * 本模块只做纯数据校验、序列化与几何查询，不依赖相机 SDK、Qt GUI 或 QML。
 * 目标几何统一使用工件坐标系 workpiece、毫米；源坐标系通过 T_workpiece_source 绑定。
 * 选择目标不改写预处理输入，也不生成机器人轨迹。
 */
#include "sanding_ui/camera_backend.h"

#include <QByteArray>
#include <QString>
#include <QVariantMap>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace sanding_ui {

constexpr int kGrindingTargetSchemaVersion = 1;
constexpr int kMaxTargetPoints = 2000000;
constexpr int kMaxTargetCount = 4096;
constexpr int kMaxControlPoints = 100000;
constexpr int kMaxFeatureCandidates = 256;
constexpr int kMaxFeaturePoints = 500000;
constexpr int kMaxFeatureEdgesPerPoint = 32;
constexpr int kMaxLinePasses = 20;
constexpr double kMaxLineWidthMm = 1000.0;
constexpr double kMaxLineOffsetMm = 100.0;

/** @brief 目标引用的几何与版本上下文；任何字段变化都使依赖目标失效。 */
struct GeometryContext {
    QString taskId;
    quint64 inputRevision = 0;
    quint64 parametersRevision = 0;
    quint64 calibrationRevision = 0;
    quint64 geometryRevision = 0;
    QString geometryDigest;
    QString sourceFrame = QStringLiteral("source");
    QString targetFrame = QStringLiteral("workpiece");
    QString sourceUnit = QStringLiteral("mm");
    std::array<double, 6> pose{{0, 0, 0, 0, 0, 0}}; // T_workpiece_source：Rz(A)Ry(B)Rx(C)+XYZ
    QString algorithmVersion = QStringLiteral("grinding-target-v1");

    bool validate(QString &error) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, GeometryContext &context, QString &error);
};

/** @brief 可见拾取请求；只接受与操作员实际所见渲染帧一致的请求。 */
struct PickRequest {
    quint64 requestId = 0;
    quint64 frameId = 0;
    quint64 cloudRevision = 0;
    QString layer; // processed / raw
    double u = 0.0; // 图像内容矩形内归一化坐标
    double v = 0.0;
    bool validate(QString &error) const;
};

/** @brief 可见拾取结果；pointIndex 绑定请求帧的处理点集。 */
struct PickResult {
    bool ok = false;
    QString status; // hit / blank / ambiguous / stale / invalid
    QString message;
    quint64 requestId = 0;
    quint64 frameId = 0;
    quint64 cloudRevision = 0;
    int pointIndex = -1;
    std::array<double, 3> position{{0, 0, 0}};
    bool ambiguous = false;
    QVariantMap toVariant() const;
};

enum class GrindingTargetKind { Face, Line };
enum class GrindingTargetState { Draft, Ready, Confirmed, Invalid, Stale };

QString grindingTargetKindName(GrindingTargetKind kind);
bool grindingTargetKindFromName(const QString &name, GrindingTargetKind &kind);
QString grindingTargetStateName(GrindingTargetState state);

/** @brief 目标局部质量结论；不含运动许可。 */
struct TargetQuality {
    bool checked = false;
    bool passed = false;
    QString ruleId;
    QString ruleType;       ///< 评估时使用的显式规则集：plane_reference / surface_geometry
    QString message;
    double lengthMm = 0.0;
    double areaMm2 = -1.0; // 负值表示待计算/无有效依据。
    int boundaryCount = 0;
};

/** @brief 面或线目标；线与面共享公共字段，线专用字段在 kind=Line 时有效。 */
struct GrindingTarget {
    QString id;
    QString name;
    GrindingTargetKind kind = GrindingTargetKind::Face;
    GrindingTargetState state = GrindingTargetState::Draft;
    bool enabled = true;
    int order = 0;
    bool orderLocked = false; ///< 多目标顺序优化时锁定相对次序。
    GeometryContext context;
    QString selectionMode; // rect / polygon / seed / manual / auto
    QString source;        // manual / auto
    QString candidateId;   // 自动候选来源标识
    std::vector<int> pointIndices;
    std::vector<std::array<double, 3>> controlPoints;
    std::vector<std::array<double, 3>> sampledPoints; ///< 贴面拟合后的有序采样点。
    std::array<double, 3> normalSide{{0, 0, 1}};
    double widthMm = -1.0;
    // ── 线工艺属性（kind=Line 时有效；面目标忽略）──────────────
    QString belongsToFaceId;          ///< 所属面目标 id；空表示未绑定，仍按当前表面逐段校验。
    double offsetMm = 0.0;            ///< 沿法向偏置，mm。
    int passes = 1;                   ///< 打磨道数，1..kMaxLinePasses。
    bool bandChecked = false;         ///< 是否已完成沿表面带宽校验。
    bool bandPassed = false;
    double bandWidthMm = -1.0;        ///< 校验时的线宽，用于判断校验结果是否过期。
    int bandUnsupportedSamples = 0;   ///< 带宽越出表面、所属面或禁磨区的采样数。
    QString bandMessage;
    bool closed = false;
    bool reversed = false;
    double lengthMm = 0.0;
    double areaMm2 = -1.0;
    QString areaMethod = QStringLiteral("unavailable");
    TargetQuality quality;

    bool validate(QString &error) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, GrindingTarget &target, QString &error);
};

/** @brief 自动识别候选；评分只是可解释的几何排序分，不是缺陷概率。 */
struct FeatureCandidate {
    QString id;
    GrindingTargetKind kind = GrindingTargetKind::Line;
    QString featureType; // parting_line / burr_line
    double score = 0.0;
    QString algorithmVersion;
    std::vector<std::array<double, 3>> controlPoints;
    std::vector<std::array<double, 3>> evidencePoints;
    bool hasBranch = false;
    bool hasGap = false;
    double lengthMm = 0.0;
    double maxGapMm = 0.0;
    double evidenceStrength = 0.0; ///< 平均局部几何证据强度（0..1，排序依据，非缺陷概率）。
    int supportPoints = 0;         ///< 追踪链上的支持点数。

    bool validate(QString &error) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, FeatureCandidate &candidate, QString &error);
};

/** @brief 自动合模线/毛刺线识别请求；搜索范围仅约束识别，不改写预处理 ROI。 */
struct FeatureLineRequest {
    QString featureType = QStringLiteral("parting_line"); // parting_line / burr_line
    bool rangeDefined = false;
    /// 搜索范围 AABB，单位为来源坐标 mm（与当前处理点云一致；输出候选转换到 workpiece）。
    std::array<double, 3> rangeMin{{-1000, -1000, -1000}};
    std::array<double, 3> rangeMax{{1000, 1000, 1000}};
    /// 可选：复用当前选面点序号作为搜索点集；非空时优先于 AABB。
    std::vector<int> searchPointIndices;
    double connectRadiusMm = 2.0;
    double ridgeRatio = 0.08;            ///< 合模线：局部平面残差 / 邻域半径 阈值。
    double burrHeightMm = 1.0;           ///< 毛刺线：点相对邻域平面的突出高度阈值。
    double burrBaselineResidualMm = 0.5; ///< 毛刺线：邻域平面基线残差上限。
    double minLineLengthMm = 5.0;
    int minSupportPoints = 8;
    int maxCandidates = 32;
    int maxPoints = 100000;
    qint64 maxChecks = 20000000;

    bool validate(QString &error) const;
};

/** @brief 自动识别结果：候选为待审核几何证据，不构成目标确认或缺陷真实性结论。 */
struct FeatureLineResult {
    bool ok = false, cancelled = false, truncated = false;
    QString error, featureType, algorithmVersion;
    quint64 requestId = 0;
    int inputPoints = 0, consideredPoints = 0, featurePoints = 0;
    qint64 checks = 0;
    double elapsedMs = 0.0;
    std::vector<FeatureCandidate> candidates;
};

/**
 * @brief 从当前处理点云提取合模线/毛刺线候选。
 *
 * 使用有界空间索引对搜索范围内点做局部 PCA 几何证据筛选，再按邻接半径追踪有序链；
 * 不跨缺口自动架桥，分支处拆分为独立候选并标记；无有效候选时返回空列表而非示例线。
 * 候选控制点/证据点输出到 workpiece 坐标；分数仅用于几何排序。
 */
FeatureLineResult detectFeatureLines(const BackendPointCloud &cloud,
                                     const GeometryContext &context,
                                     const FeatureLineRequest &request,
                                     quint64 requestId = 0,
                                     const std::shared_ptr<std::atomic_bool> &cancel = {});

/** @brief 已确认的启用目标批次；仅用于离线交接，不含执行许可。 */
struct ConfirmedTargetBundle {
    int schemaVersion = kGrindingTargetSchemaVersion;
    GeometryContext context;
    quint64 selectionRevision = 0;
    QString createdAt;
    QString mode = QStringLiteral("offline");
    bool hardwareValidated = false;
    std::vector<GrindingTarget> targets;

    bool validate(QString &error) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, ConfirmedTargetBundle &bundle, QString &error);
};

/**
 * @brief 可保存/恢复的目标集合文档（草稿/就绪/失效目标；不包含确认批次或运动许可）。
 *
 * 保存对象几何、坐标/规则/版本、必需属性与已计算的局部质量快照；恢复后不得自动成为
 * 就绪或确认状态。文件读写有字节/数量上限，先完整校验再替换现有目标。
 */
struct GrindingTargetDocument {
    int schemaVersion = 1;
    QString savedAt;
    QString mode = QStringLiteral("offline");
    bool hardwareValidated = false;
    GeometryContext context;
    quint64 selectionRevision = 0;
    std::vector<GrindingTarget> targets;

    bool validate(QString &error) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, GrindingTargetDocument &document, QString &error);
};

/** @brief 有界目标文档文件上限常量（字节）。 */
constexpr qint64 kDefaultTargetFileMaxBytes = 8 * 1024 * 1024;
constexpr qint64 kMaxTargetFileBytes = 64 * 1024 * 1024;

/** @brief 原子保存目标文档；成功仅以完整落盘为准。 */
bool saveTargetDocumentFile(const QString &path, const GrindingTargetDocument &document,
                            QString &error, qint64 maxBytes = kDefaultTargetFileMaxBytes);
/** @brief 读取并校验目标文档；失败时清空输出且不改动文件。 */
bool loadTargetDocumentFile(const QString &path, GrindingTargetDocument &document,
                            QString &error, qint64 maxBytes = kDefaultTargetFileMaxBytes);

/** @brief 点云内容摘要，用于目标恢复和版本绑定。 */
QString pointCloudDigest(const BackendPointCloud &cloud);
/** @brief 使用 T_workpiece_source 将源坐标点/向量变换到工件坐标。 */
std::array<double, 3> grindingTransformPoint(const GeometryContext &context,
                                             const std::array<double, 3> &point,
                                             bool inverse = false);
/** @brief 只应用 T_workpiece_source 的旋转部分，用于法向/方向向量。 */
std::array<double, 3> grindingTransformDirection(const GeometryContext &context,
                                                 const std::array<double, 3> &direction,
                                                 bool inverse = false);

/** @brief 选面草稿中的一个连通面；只保存真实点序号，不用包围盒代替选区。 */
struct FaceComponent {
    std::vector<int> pointIndices;
    std::array<double, 3> min{{0, 0, 0}}, max{{0, 0, 0}};
    bool small = false; ///< 点数低于建议门限，仅提示，不静默丢弃。
    bool areaValid = false;
    double areaMm2 = -1.0, areaResidualMm = 0.0;
    QString areaMethod = QStringLiteral("unavailable");
    int boundaryCount = 0;
    std::vector<std::array<double, 3>> boundaryPoints;
    int pointCount() const { return int(pointIndices.size()); }
};

/** @brief 面边界/面积估计结果；平面网格投影为估计值，不代表真实曲面面积。 */
struct FaceAreaResult {
    bool valid = false, cancelled = false;
    QString method = QStringLiteral("unavailable");
    QString error;
    double areaMm2 = -1.0, residualMm = 0.0;
    int cellCount = 0, boundaryCount = 0;
    std::vector<std::array<double, 3>> boundaryPoints;
};

/**
 * @brief 估计面目标边界与面积。
 *
 * 先对点集做平面拟合；残差超过阈值时返回 `unavailable_curved`，不伪造曲面面积。
 * 通过时在拟合平面内做有界占据网格，面积 = 占据格数 × 格面积；内部空洞不计入。
 */
FaceAreaResult estimateFaceArea(const BackendPointCloud &cloud, const std::vector<int> &pointIndices,
                                double cellMm, double maxResidualMm, int maxBoundaryPoints,
                                const std::shared_ptr<std::atomic_bool> &cancel = {});

/** @brief 源/工件坐标系中的轴对齐排除区（禁磨区/保护面）。 */
struct TargetBox {
    std::array<double, 3> min{{0, 0, 0}}, max{{0, 0, 0}};
    bool valid(QString &error) const;
    bool contains(const std::array<double, 3> &point) const;
};

/** @brief 贴面线拟合结果；samplePoints 为实际验证后的三维采样点。 */
struct LineFitResult {
    bool ok = false, cancelled = false;
    QString error;
    quint64 requestId = 0;
    double lengthMm = 0.0, maxProjectionMm = 0.0, maxGapMm = 0.0;
    int unsupportedSamples = 0, excludedSamples = 0, normalFailures = 0, gapFailures = 0;
    std::vector<std::array<double, 3>> samplePoints;
};

/**
 * @brief 沿受支持表面对有顺序控制点做弦长采样与整段校验。
 *
 * 每个采样点必须在 `maxProjectionMm` 内找到表面点，并满足邻域支持、法向连续性、
 * 禁磨区与相邻采样最大间隙；跨孔/跨空返回失败，不自动架桥。
 */
LineFitResult fitSurfaceLine(const BackendPointCloud &cloud,
                             const std::vector<std::array<double, 3>> &controlPoints,
                             bool closed, double sampleStepMm, double maxProjectionMm,
                             double maxGapMm, double maxNormalAngleDeg, int minNeighbors,
                             qint64 maxChecks,
                             const std::vector<TargetBox> &exclusions = {},
                             const std::shared_ptr<std::atomic_bool> &cancel = {});

/** @brief 打磨线带宽沿表面校验结果；只描述几何支持，不含运动许可。 */
struct LineBandResult {
    bool ok = false, cancelled = false;
    QString error;
    double widthMm = 0.0;
    int checkedSamples = 0;
    int unsupportedSamples = 0;  ///< 带宽边缘在容差内找不到表面点。
    int outsideFaceSamples = 0;  ///< 带宽越出所属面（仅绑定面时统计）。
    int excludedSamples = 0;     ///< 带宽落入禁磨区。
    double maxEdgeDistanceMm = 0.0;
    std::vector<std::array<double, 3>> leftEdge;  ///< 显示用带宽边界，数量有界。
    std::vector<std::array<double, 3>> rightEdge;
};

/**
 * @brief 校验线宽形成的工艺带宽是否始终落在受支持表面上。
 *
 * 对采样点估计局部法向，按法向侧别确定带宽方向，向两侧偏移 width/2 取得带宽边缘；
 * 每个边缘点必须在 `toleranceMm` 内找到表面点，且不得越出所属面点集或落入禁磨区。
 * 不在全局 XY 平移整条线，只做逐点表面支持检查。采样数有界并可取消。
 */
LineBandResult validateLineBand(const BackendPointCloud &cloud,
                                const std::vector<std::array<double, 3>> &sampledPoints,
                                const std::array<double, 3> &normalSide, double widthMm,
                                double toleranceMm, int minNeighbors, int maxSamples,
                                qint64 maxChecks,
                                const std::vector<TargetBox> &exclusions = {},
                                const std::vector<int> &facePointIndices = {},
                                const std::shared_ptr<std::atomic_bool> &cancel = {});

struct FaceComponentSplit {
    bool ok = false, cancelled = false, truncated = false;
    QString error;
    int inputCount = 0, componentCount = 0;
    qint64 checks = 0;
    quint64 requestId = 0;
    std::vector<FaceComponent> components;
};

struct FaceSeedExpansion {
    bool ok = false, cancelled = false, truncated = false;
    QString error;
    int seedIndex = -1;
    int boundaryCount = 0, edgeCount = 0, excludedCount = 0;
    qint64 checks = 0;
    quint64 requestId = 0;
    std::vector<int> pointIndices;
};

/**
 * @brief 从可见种子点沿局部邻接扩展打磨面草稿。
 *
 * 扩展在半径邻接和法向连续性约束下进行；无足够邻点、法向突变、排除区、
 * 点数或预算上限都会停止并记录原因。结果只包含真实点序号。
 */
FaceSeedExpansion expandFaceSeed(const BackendPointCloud &cloud, int seedIndex,
                                 double connectRadiusMm, double maxNormalAngleDeg,
                                 int minNeighbors, double boundaryRatio, int maxPoints, qint64 maxChecks,
                                 const std::vector<TargetBox> &exclusions = {},
                                 const std::shared_ptr<std::atomic_bool> &cancel = {});

/**
 * @brief 按空间邻接把可见点拆分为连通面。
 * @param connectRadiusMm 邻接半径；来自配置并有界校验。
 * @param minPoints 建议最小支持点数，低于该值只标记 small，不丢弃。
 * @param maxComponents 输出面数上限，超出时保留最大面并报告截断。
 */
FaceComponentSplit splitFaceComponents(const BackendPointCloud &cloud,
                                       const std::vector<int> &pointIndices,
                                       double connectRadiusMm, int minPoints,
                                       int maxComponents, qint64 maxChecks,
                                       const std::shared_ptr<std::atomic_bool> &cancel = {});

/** @brief 有界空间索引；用于邻域扩展、线贴合和自动候选。 */
class TargetSpatialIndex {
public:
    struct Options {
        double cellMm = 5.0;
        int maxPoints = 500000;
        qint64 maxChecks = 20000000;
    };

    /**
     * @brief 建立索引。subset 为空时使用全部有限点。
     * @return 成功返回 true；超限、取消或非法输入返回 false 并写入 error。
     */
    bool build(const BackendPointCloud &cloud, const std::vector<int> &subset,
               const Options &options, QString &error,
               const std::shared_ptr<std::atomic_bool> &cancel = {});
    /** @brief 半径查询，返回原始点序号；工作量超过预算时失败。 */
    bool queryRadius(const std::array<double, 3> &center, double radiusMm,
                     std::vector<int> &indices, QString &error,
                     const std::shared_ptr<std::atomic_bool> &cancel = {}) const;
    int pointCount() const { return int(m_points.size()); }
    qint64 checks() const { return m_checks; }
    bool budgetExceeded() const { return m_budgetExceeded; }

private:
    struct CellKey {
        int x = 0, y = 0, z = 0;
        bool operator==(const CellKey &other) const {
            return x == other.x && y == other.y && z == other.z;
        }
    };
    struct CellHash {
        size_t operator()(const CellKey &key) const;
    };

    std::vector<std::array<double, 3>> m_points;
    std::vector<int> m_ids;
    std::unordered_map<CellKey, std::vector<int>, CellHash> m_cells;
    Options m_options;
    mutable qint64 m_checks = 0;
    mutable bool m_budgetExceeded = false;
};

} // namespace sanding_ui

#endif // GRINDING_TARGET_H
