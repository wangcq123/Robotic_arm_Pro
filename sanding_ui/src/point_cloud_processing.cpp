#include "sanding_ui/point_cloud_processing.h"
#include <QElapsedTimer>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace sanding_ui {
namespace {
using Point = std::array<double, 3>;
struct Cell {
    qint64 x, y, z;
    bool operator==(const Cell &b) const { return x == b.x && y == b.y && z == b.z; }
};
struct Hash {
    size_t operator()(const Cell &c) const {
        size_t h = std::hash<qint64>{}(c.x);
        h ^= std::hash<qint64>{}(c.y) + 0x9e3779b9U + (h << 6) + (h >> 2);
        return h ^ (std::hash<qint64>{}(c.z) + 0x9e3779b9U + (h << 6) + (h >> 2));
    }
};
Cell cell(const Point &p, double size) {
    return {qint64(std::floor(p[0] / size)), qint64(std::floor(p[1] / size)),
            qint64(std::floor(p[2] / size))};
}
struct Guard {
    const PointCloudOptions &options;
    std::shared_ptr<std::atomic_bool> cancel;
    QElapsedTimer timer;
    qint64 stageChecks = 0; // 预算按阶段独立计算，避免多阶段累计后误判超限。
    qint64 totalChecks = 0;
    Guard(const PointCloudOptions &o, std::shared_ptr<std::atomic_bool> c) : options(o), cancel(std::move(c)) { timer.start(); }
    void poll() const {
        if (cancel && cancel->load()) throw std::runtime_error("cancelled");
    }
    void beginStage() { stageChecks = 0; }
    void check() {
        ++totalChecks;
        if (++stageChecks > options.maxNeighborChecks) throw std::runtime_error("budget");
        if ((totalChecks & 1023) == 0) poll();
    }
};
class Grid {
    const std::vector<Point> &points;
    double radius;
    std::unordered_map<Cell, std::vector<int>, Hash> cells;
public:
    Grid(const std::vector<Point> &p, double r, Guard &guard) : points(p), radius(r) {
        cells.reserve(p.size());
        for (size_t i = 0; i < p.size(); ++i) {
            if ((i & 1023) == 0) guard.poll();
            cells[cell(p[i], r)].push_back(int(i));
        }
    }
    template<typename Visitor> void neighbors(int i, Guard &guard, Visitor visit) const {
        const auto c = cell(points[size_t(i)], radius);
        for (int x = -1; x <= 1; ++x) for (int y = -1; y <= 1; ++y) for (int z = -1; z <= 1; ++z) {
            const auto it = cells.find({c.x + x, c.y + y, c.z + z});
            if (it == cells.end()) continue;
            for (int j : it->second) {
                guard.check();
                if (i == j) continue;
                double d2 = 0;
                for (int k = 0; k < 3; ++k) {
                    const double d = points[size_t(i)][size_t(k)] - points[size_t(j)][size_t(k)];
                    d2 += d * d;
                }
                if (d2 <= radius * radius && !visit(j, d2)) return;
            }
        }
    }
};

// 算子：每个函数接收当前工作点集并原地产出结果；错误通过 error 返回。
void applyRoi(std::vector<Point> &points, const PointCloudOptions &o, Guard &guard) {
    std::vector<Point> kept;
    kept.reserve(points.size());
    for (size_t i = 0; i < points.size(); ++i) {
        if ((i & 1023) == 0) guard.poll();
        bool inside = true;
        for (int k = 0; k < 3; ++k) if (points[i][size_t(k)] < o.roiMin[size_t(k)] || points[i][size_t(k)] > o.roiMax[size_t(k)]) inside = false;
        if (inside) kept.push_back(points[i]);
    }
    points.swap(kept);
}

bool applyVoxel(std::vector<Point> &points, const PointCloudOptions &o, Guard &guard, QString &error) {
    struct Acc { Point sum{{0, 0, 0}}; int count = 0; };
    std::unordered_map<Cell, int, Hash> indices;
    std::vector<Acc> voxels;
    for (size_t i = 0; i < points.size(); ++i) {
        if ((i & 1023) == 0) guard.poll();
        const Point &p = points[i];
        const Cell key = cell(p, o.voxelMm);
        auto it = indices.find(key);
        if (it == indices.end()) {
            if (voxels.size() >= size_t(o.maxWorkingPoints)) {
                error = QStringLiteral("降采样后点数超限，请增大体素或缩小 ROI");
                return false;
            }
            it = indices.emplace(key, int(voxels.size())).first;
            voxels.emplace_back();
        }
        auto &a = voxels[size_t(it->second)];
        for (int k = 0; k < 3; ++k) a.sum[size_t(k)] += p[size_t(k)];
        ++a.count;
    }
    std::vector<Point> centroids;
    centroids.reserve(voxels.size());
    for (const auto &a : voxels) { Point p = a.sum; for (double &v : p) v /= a.count; centroids.push_back(p); }
    points.swap(centroids);
    return true;
}

void applyRadius(std::vector<Point> &points, const PointCloudOptions &o, Guard &guard) {
    if (o.minNeighbors <= 0 || points.empty()) return;
    guard.beginStage();
    Grid grid(points, o.radiusMm, guard);
    std::vector<Point> clean;
    clean.reserve(points.size());
    for (int i = 0; i < int(points.size()); ++i) {
        guard.poll();
        int count = 0;
        grid.neighbors(i, guard, [&](int, double) { return ++count < o.minNeighbors; });
        if (count >= o.minNeighbors) clean.push_back(points[size_t(i)]);
    }
    points.swap(clean);
}

void applyLargestCluster(std::vector<Point> &points, const PointCloudOptions &o, Guard &guard) {
    if (points.empty()) return;
    guard.beginStage();
    Grid grid(points, o.clusterRadiusMm, guard);
    std::vector<unsigned char> seen(points.size(), 0);
    std::vector<int> best, queue;
    for (int i = 0; i < int(points.size()); ++i) {
        guard.poll();
        if (seen[size_t(i)]) continue;
        queue.clear(); queue.push_back(i); seen[size_t(i)] = 1;
        for (size_t n = 0; n < queue.size(); ++n) {
            guard.poll();
            grid.neighbors(queue[n], guard, [&](int j, double) {
                if (!seen[size_t(j)]) { seen[size_t(j)] = 1; queue.push_back(j); }
                return true;
            });
        }
        if (queue.size() > best.size()) best.swap(queue);
    }
    // 保留输入顺序，保证同一数据离线/在线得到一致输出。
    std::sort(best.begin(), best.end());
    std::vector<Point> region;
    region.reserve(best.size());
    for (int i : best) region.push_back(points[size_t(i)]);
    points.swap(region);
}
} // namespace

bool PointCloudOptions::hasOperator(PointCloudOperator op) const {
    return std::find(pipeline.begin(), pipeline.end(), op) != pipeline.end();
}

QString pointCloudOperatorName(PointCloudOperator op) {
    switch (op) {
    case PointCloudOperator::Roi: return QStringLiteral("roi");
    case PointCloudOperator::Voxel: return QStringLiteral("voxel");
    case PointCloudOperator::RadiusDenoise: return QStringLiteral("radius");
    case PointCloudOperator::LargestCluster: return QStringLiteral("cluster");
    }
    return {};
}

QString pointCloudOperatorLabel(PointCloudOperator op) {
    switch (op) {
    case PointCloudOperator::Roi: return QStringLiteral("ROI 裁剪");
    case PointCloudOperator::Voxel: return QStringLiteral("体素降采样");
    case PointCloudOperator::RadiusDenoise: return QStringLiteral("半径去噪");
    case PointCloudOperator::LargestCluster: return QStringLiteral("最大连通区域");
    }
    return {};
}

bool pointCloudOperatorFromName(const QString &name, PointCloudOperator &op) {
    for (const PointCloudOperator candidate : pointCloudOperatorCatalog()) {
        if (pointCloudOperatorName(candidate) == name) { op = candidate; return true; }
    }
    return false;
}

std::vector<PointCloudOperator> pointCloudOperatorCatalog() {
    return {PointCloudOperator::Roi, PointCloudOperator::Voxel, PointCloudOperator::RadiusDenoise,
            PointCloudOperator::LargestCluster};
}

bool PointCloudOptions::validate(QString &error) const {
    const auto length = [](double v) { return std::isfinite(v) && v >= 0.001 && v <= 10000; };
    if (maxInputPoints < 3 || maxInputPoints > 5000000 || maxWorkingPoints < 3
        || maxWorkingPoints > maxInputPoints
        || maxNeighborChecks < 1 || maxNeighborChecks > 1000000000
        || !length(voxelMm) || !length(radiusMm) || !length(clusterRadiusMm)
        || minNeighbors < 0 || minNeighbors > 1000 || minRegionPoints < 3 || minRegionPoints > maxWorkingPoints) {
        error = QStringLiteral("点云参数或工作量限制超出范围"); return false;
    }
    for (int i = 0; i < 3; ++i) if (!std::isfinite(roiMin[size_t(i)]) || !std::isfinite(roiMax[size_t(i)])
        || roiMin[size_t(i)] >= roiMax[size_t(i)] || std::abs(roiMin[size_t(i)]) > 1e7 || std::abs(roiMax[size_t(i)]) > 1e7) {
        error = QStringLiteral("ROI 每轴下限必须小于上限，且位于 ±10000000 mm 内"); return false;
    }
    for (size_t i = 0; i < pipeline.size(); ++i) for (size_t j = i + 1; j < pipeline.size(); ++j) {
        if (pipeline[i] == pipeline[j]) { error = QStringLiteral("算子流水线中同一算子不能重复"); return false; }
    }
    return true;
}

PointCloudResult PointCloudProcessing::process(const BackendPointCloud &input, const PointCloudOptions &o,
                                               const std::shared_ptr<std::atomic_bool> &cancel) {
    PointCloudResult result;
    Guard guard(o, cancel);
    try {
        if (!o.validate(result.error)) return result;
        if (input.xyz.empty() || input.xyz.size() % 3 || input.xyz.size() / 3 > size_t(o.maxInputPoints)
            || input.width <= 0 || input.height <= 0
            || quint64(input.width) * quint64(input.height) != input.xyz.size() / 3) {
            result.error = QStringLiteral("点云为空、维度不匹配或点数超限"); return result;
        }
        result.rawCount = int(input.xyz.size() / 3);
        // 固定前置步骤：只保留有限且在可处理范围内的点。
        std::vector<Point> points;
        points.reserve(size_t(result.rawCount));
        for (int i = 0; i < result.rawCount; ++i) {
            if ((i & 1023) == 0) guard.poll();
            Point p{{input.xyz[size_t(i) * 3], input.xyz[size_t(i) * 3 + 1], input.xyz[size_t(i) * 3 + 2]}};
            if (!std::all_of(p.begin(), p.end(), [](double v) { return std::isfinite(v); })) continue;
            if (std::any_of(p.begin(), p.end(), [](double v) { return std::abs(v) > 1e7; })) {
                result.error = QStringLiteral("坐标超出可处理范围，请检查文件单位"); return result;
            }
            points.push_back(p);
        }
        result.finiteCount = int(points.size());
        for (const PointCloudOperator op : o.pipeline) {
            // 体素化之前的工作点集可能接近原始点数，超限时要求先降采样或缩小 ROI。
            if (op != PointCloudOperator::Voxel && points.size() > size_t(o.maxWorkingPoints)) {
                result.error = QStringLiteral("工作点数超限，请先体素降采样或缩小 ROI"); return result;
            }
            switch (op) {
            case PointCloudOperator::Roi:
                applyRoi(points, o, guard);
                result.roiCount = int(points.size());
                break;
            case PointCloudOperator::Voxel:
                if (!applyVoxel(points, o, guard, result.error)) return result;
                result.voxelCount = int(points.size());
                break;
            case PointCloudOperator::RadiusDenoise:
                applyRadius(points, o, guard);
                result.denoisedCount = int(points.size());
                break;
            case PointCloudOperator::LargestCluster:
                applyLargestCluster(points, o, guard);
                break;
            }
        }
        // 未包含的算子沿用前一阶段的计数，口径见 design.md 第 3 节。
        if (!o.hasOperator(PointCloudOperator::Roi)) result.roiCount = result.finiteCount;
        if (!o.hasOperator(PointCloudOperator::Voxel)) result.voxelCount = result.roiCount;
        if (!o.hasOperator(PointCloudOperator::RadiusDenoise)) result.denoisedCount = result.voxelCount;
        if (points.size() > size_t(o.maxWorkingPoints)) {
            result.error = QStringLiteral("工作点数超限，请先体素降采样或缩小 ROI"); return result;
        }
        if (points.size() < size_t(o.minRegionPoints)) {
            result.error = QStringLiteral("处理后候选区域点数不足，请检查 ROI 和滤波参数"); return result;
        }
        result.min = result.max = points.front();
        result.cloud.xyz.reserve(points.size() * 3);
        for (const auto &p : points) for (int k = 0; k < 3; ++k) {
            result.center[size_t(k)] += p[size_t(k)];
            result.min[size_t(k)] = std::min(result.min[size_t(k)], p[size_t(k)]);
            result.max[size_t(k)] = std::max(result.max[size_t(k)], p[size_t(k)]);
            result.cloud.xyz.push_back(float(p[size_t(k)]));
        }
        for (double &v : result.center) v /= double(points.size());
        guard.beginStage();
        Grid grid(points, std::max({o.clusterRadiusMm, o.radiusMm, o.voxelMm * 2}), guard);
        int measured = 0;
        // 对大点云均匀抽样至 2048 点；每个样本计算配置邻域内最近邻。
        const int stride = std::max(1, int((points.size() + 2047) / 2048));
        for (int i = 0; i < int(points.size()); i += stride) {
            guard.poll();
            double nearest = std::numeric_limits<double>::infinity();
            grid.neighbors(i, guard, [&](int, double d2) { nearest = std::min(nearest, d2); return true; });
            if (std::isfinite(nearest)) { result.spacingMm += std::sqrt(nearest); ++measured; }
        }
        if (measured) result.spacingMm /= measured;
        result.spacingSamples = measured;
        result.cloud.width = result.cloud.validCount = int(points.size()); result.cloud.height = 1;
        result.retention = double(points.size()) / result.rawCount;
        guard.poll(); result.ok = true;
        result.neighborChecks = guard.totalChecks;
    } catch (const std::runtime_error &) {
        result.neighborChecks = guard.totalChecks;
        result.cancelled = cancel && cancel->load();
        result.error = result.cancelled ? QStringLiteral("处理已取消") : QStringLiteral("邻域计算超过预算，请增大体素或缩小邻域");
        result.cloud = {};
    } catch (...) { result.error = QStringLiteral("点云处理资源不足或发生异常"); result.cloud = {}; }
    result.elapsedMs = guard.timer.nsecsElapsed() / 1000000.0;
    return result;
}
} // namespace sanding_ui
