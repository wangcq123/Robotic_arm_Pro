#ifndef POINT_CLOUD_PROCESSING_H
#define POINT_CLOUD_PROCESSING_H

#include "sanding_ui/camera_backend.h"
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace sanding_ui {

// 可编辑的点云算子；流水线中每个算子最多出现一次，按列表顺序作用于工作点集。
enum class PointCloudOperator { Roi, Voxel, RadiusDenoise, LargestCluster };

QString pointCloudOperatorName(PointCloudOperator op);
QString pointCloudOperatorLabel(PointCloudOperator op);
bool pointCloudOperatorFromName(const QString &name, PointCloudOperator &op);
std::vector<PointCloudOperator> pointCloudOperatorCatalog();

// 单位统一为毫米。限额同时约束文件解析、在线帧和邻域计算。
struct PointCloudOptions {
    int maxInputPoints = 2000000;
    int maxWorkingPoints = 500000;
    qint64 maxNeighborChecks = 300000000; // 每个邻域阶段的独立上限。
    double voxelMm = 1.0;
    double radiusMm = 3.0;
    int minNeighbors = 2;
    double clusterRadiusMm = 5.0;
    int minRegionPoints = 3;
    std::array<double, 3> roiMin{{-10000, -10000, -10000}};
    std::array<double, 3> roiMax{{10000, 10000, 10000}};
    std::vector<PointCloudOperator> pipeline{PointCloudOperator::Voxel, PointCloudOperator::RadiusDenoise,
                                             PointCloudOperator::LargestCluster};
    bool hasOperator(PointCloudOperator op) const;
    bool validate(QString &error) const;
};

struct PointCloudResult {
    bool ok = false;
    bool cancelled = false;
    QString error;
    BackendPointCloud cloud;
    int rawCount = 0;
    int finiteCount = 0;
    int roiCount = 0;
    int voxelCount = 0;
    int denoisedCount = 0;
    double retention = 0.0;
    double spacingMm = 0.0; // 有邻域样本的点的最近邻距离均值，非表面覆盖率。
    int spacingSamples = 0;
    qint64 neighborChecks = 0; // 三个邻域阶段的累计检查次数，用于诊断预算。
    double elapsedMs = 0.0;
    std::array<double, 3> center{{0, 0, 0}}, min{{0, 0, 0}}, max{{0, 0, 0}};
};

class PointCloudProcessing {
public:
    static PointCloudResult process(const BackendPointCloud &cloud, const PointCloudOptions &options,
                                   const std::shared_ptr<std::atomic_bool> &cancel = {});
};

class PointCloudIO {
public:
    static bool load(const QString &path, BackendPointCloud &cloud, QString &error,
                     double scaleToMm = 1.0, int maxPoints = 2000000,
                     qint64 maxBytes = 256 * 1024 * 1024);
    static bool save(const QString &path, const BackendPointCloud &cloud, QString &error);
};

} // namespace sanding_ui

// 六步离线检查；变换约定 T_workpiece_source，长度始终使用毫米。
namespace sanding_ui {
constexpr int kInspectionStageCount = 6;

struct PointCloudInspectionOptions {
    bool sourceConfirmed = false, fixtureConfirmed = false, referenceDefined = false;
    bool statisticalEnabled = true;
    QString sourceFrame = "source", ruleId = "offline-plane-v1";
    /// 显式质量规则集：plane_reference（既有平面参考）/ surface_geometry（无参考曲面局部几何）。
    QString ruleType = "plane_reference";
    bool requireCoverage = true; ///< 规则要求参考覆盖；无参考面或非平面规则时不得放行。
    int statisticalK = 16, normalK = 16;
    double stddevMultiplier = 1.5, normalRadiusMm = 5.0;
    bool normalPositiveZ = true;
    std::array<double, 6> pose{{0, 0, 0, 0, 0, 0}};
    double referenceMinX = -10, referenceMaxX = 10, referenceMinY = -10, referenceMaxY = 10;
    double referenceZ = 0, referenceCellMm = 2, toleranceMm = 1;
    double minCoverage = 0.95, minNormalRatio = 0.9, maxResidualMm = 1;
    bool validate(QString &error) const;
};
struct PointCloudInspectionResult {
    bool ok = false, cancelled = false, pending = false, qualityPassed = false;
    QString error, qualityState = "PENDING";
    QString ruleType = "plane_reference";
    bool coverageAvailable = true; ///< surface_geometry 无参考面时覆盖率不可用，不伪造 0%。
    QString coverageStatus = "available"; ///< available / unavailable_no_reference / required_missing
    int stage = -1, residualSamples = 0, validNormals = 0, missingCells = 0, referenceCells = 0;
    double coverage = 0, residualMm = 0, elapsedMs = 0, normalRatio = 0;
    qint64 neighborChecks = 0;
    std::shared_ptr<const BackendPointCloud> previewCloud;
    BackendPointCloud cloud; // 0/1/2 为 source，3/4/5 为 workpiece。
    std::vector<float> normals; // 与 cloud 一一对应，退化点用零法向。
    std::vector<float> missing; // workpiece 中缺失格中心。
    PointCloudResult preprocessing;
};
PointCloudInspectionResult inspectPointCloudStage(int stage, const BackendPointCloud &input,
    const PointCloudOptions &options, const PointCloudInspectionOptions &inspection,
    const std::shared_ptr<const PointCloudInspectionResult> &upstream = {},
    const std::shared_ptr<std::atomic_bool> &cancel = {});
// 使用相同的变换代码反变换显示点；法向由调用者作为向量转换。
std::array<double, 3> inspectionTransform(const std::array<double, 3> &point,
    const PointCloudInspectionOptions &options, bool inverse = false, bool vector = false);
}

#endif
