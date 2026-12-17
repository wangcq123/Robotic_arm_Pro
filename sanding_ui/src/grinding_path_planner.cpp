/**
 * @file grinding_path_planner.cpp
 * @brief 打磨工艺路径生成实现（纯离线几何计算，工件坐标系/毫米）。
 */
#include "sanding_ui/grinding_path_planner.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSet>
#include <QDebug>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <unordered_map>
#include <functional>

namespace sanding_ui {

namespace {

constexpr double kEps = 1e-9;
constexpr double kTiny = 1e-6;

using Vec3 = std::array<double, 3>;
using Vec2 = std::array<double, 2>;

bool finiteNumber(double v) { return std::isfinite(v); }

bool finite3(const Vec3 &p) { return finiteNumber(p[0]) && finiteNumber(p[1]) && finiteNumber(p[2]); }

Vec3 add3(const Vec3 &a, const Vec3 &b) { return {{a[0] + b[0], a[1] + b[1], a[2] + b[2]}}; }
Vec3 sub3(const Vec3 &a, const Vec3 &b) { return {{a[0] - b[0], a[1] - b[1], a[2] - b[2]}}; }
Vec3 mul3(const Vec3 &a, double s) { return {{a[0] * s, a[1] * s, a[2] * s}}; }
double dot3(const Vec3 &a, const Vec3 &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross3(const Vec3 &a, const Vec3 &b)
{
    return {{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}};
}
double norm3(const Vec3 &a) { return std::sqrt(dot3(a, a)); }
double dist3(const Vec3 &a, const Vec3 &b) { return norm3(sub3(a, b)); }
bool normalize3(Vec3 &a)
{
    const double n = norm3(a);
    if (!finiteNumber(n) || n < kEps) return false;
    a = mul3(a, 1.0 / n);
    return true;
}
double dist2(const Vec2 &a, const Vec2 &b)
{
    const double dx = a[0] - b[0], dy = a[1] - b[1];
    return std::sqrt(dx * dx + dy * dy);
}

QVariantList pointList(const std::vector<Vec3> &points)
{
    QVariantList list;
    list.reserve(int(points.size()));
    for (const auto &p : points)
        list.push_back(QVariantList{p[0], p[1], p[2]});
    return list;
}

bool readPointList(const QVariant &value, std::vector<Vec3> &points, size_t maxCount, QString &error)
{
    const QVariantList list = value.toList();
    if (list.size() > int(maxCount)) { error = QStringLiteral("点数量超过上限"); return false; }
    points.clear();
    points.reserve(size_t(list.size()));
    for (const QVariant &item : list)
    {
        const QVariantList v = item.toList();
        if (v.size() != 3) { error = QStringLiteral("点必须包含 XYZ 三个数值"); return false; }
        bool okX = false, okY = false, okZ = false;
        const double x = v[0].toDouble(&okX), y = v[1].toDouble(&okY), z = v[2].toDouble(&okZ);
        if (!okX || !okY || !okZ || !finiteNumber(x) || !finiteNumber(y) || !finiteNumber(z))
        {
            error = QStringLiteral("点包含非有限或无效数值");
            return false;
        }
        points.push_back({{x, y, z}});
    }
    return true;
}

QVariantList rangeList(const std::vector<std::array<int, 2>> &ranges)
{
    QVariantList list;
    for (const auto &r : ranges) list.push_back(QVariantList{r[0], r[1]});
    return list;
}

bool readRangeList(const QVariant &value, std::vector<std::array<int, 2>> &ranges, int pointCount,
                   QString &error)
{
    ranges.clear();
    const QVariantList list = value.toList();
    if (list.size() > 100000) { error = QStringLiteral("违规区间数量超过上限"); return false; }
    for (const QVariant &item : list)
    {
        const QVariantList r = item.toList();
        if (r.size() != 2) { error = QStringLiteral("违规区间格式非法"); return false; }
        bool okA = false, okB = false;
        const int a = r[0].toInt(&okA), b = r[1].toInt(&okB);
        if (!okA || !okB || a < 0 || b < a || (pointCount >= 0 && b >= pointCount))
        {
            error = QStringLiteral("违规区间越界");
            return false;
        }
        ranges.push_back({{a, b}});
    }
    return true;
}

bool readBool(const QVariantMap &map, const QString &key, bool &value)
{
    const QVariant v = map.value(key);
    if (!v.isValid()) return false;
    const QString s = v.toString();
    if (v.type() == QVariant::Bool) { value = v.toBool(); return true; }
    if (s == QStringLiteral("true")) { value = true; return true; }
    if (s == QStringLiteral("false")) { value = false; return true; }
    return false;
}

bool readDouble(const QVariantMap &map, const QString &key, double &value)
{
    bool ok = false;
    const double v = map.value(key).toDouble(&ok);
    if (!ok || !finiteNumber(v)) return false;
    value = v;
    return true;
}

bool readInt(const QVariantMap &map, const QString &key, int &value)
{
    bool ok = false;
    const int v = map.value(key).toInt(&ok);
    if (!ok) return false;
    value = v;
    return true;
}

QVariantMap issue(const QString &field, const QString &code, const QString &message)
{
    return QVariantMap{{QStringLiteral("field"), field}, {QStringLiteral("code"), code},
                       {QStringLiteral("message"), message}};
}

PathProblem makeProblem(const QString &code, const QString &targetId, const Vec3 &position,
                        const QString &message, int segmentIndex = -1, int pointIndex = -1,
                        const QString &segmentType = QString())
{
    PathProblem p;
    p.code = code;
    p.targetId = targetId;
    p.position = position;
    p.message = message;
    p.segmentIndex = segmentIndex;
    p.pointIndex = pointIndex;
    p.segmentType = segmentType;
    return p;
}

// ── 小型线性代数与平面拟合 ─────────────────────────────────────────────────

void jacobiEigen(double a[3][3], double vec[3][3], double val[3])
{
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) vec[i][j] = (i == j) ? 1.0 : 0.0;
    for (int sweep = 0; sweep < 32; ++sweep)
    {
        int p = 0, q = 1;
        double maxOff = std::abs(a[0][1]);
        if (std::abs(a[0][2]) > maxOff) { maxOff = std::abs(a[0][2]); p = 0; q = 2; }
        if (std::abs(a[1][2]) > maxOff) { maxOff = std::abs(a[1][2]); p = 1; q = 2; }
        if (maxOff < 1e-14) break;
        const double phi = 0.5 * std::atan2(2.0 * a[p][q], a[q][q] - a[p][p]);
        const double c = std::cos(phi), s = std::sin(phi);
        const double app = a[p][p], aqq = a[q][q], apq = a[p][q];
        a[p][p] = c * c * app - 2 * s * c * apq + s * s * aqq;
        a[q][q] = s * s * app + 2 * s * c * apq + c * c * aqq;
        a[p][q] = a[q][p] = 0.0;
        for (int r = 0; r < 3; ++r)
        {
            if (r == p || r == q) continue;
            const double arp = a[r][p], arq = a[r][q];
            a[r][p] = a[p][r] = c * arp - s * arq;
            a[r][q] = a[q][r] = s * arp + c * arq;
        }
        for (int r = 0; r < 3; ++r)
        {
            const double vrp = vec[r][p], vrq = vec[r][q];
            vec[r][p] = c * vrp - s * vrq;
            vec[r][q] = s * vrp + c * vrq;
        }
    }
    for (int i = 0; i < 3; ++i) val[i] = a[i][i];
}

struct PlaneFit {
    bool ok = false;
    Vec3 origin{{0, 0, 0}}, normal{{0, 0, 1}};
    double rms = 0.0;
};

PlaneFit fitPlane(const std::vector<Vec3> &points)
{
    PlaneFit result;
    if (points.size() < 3) return result;
    for (const auto &p : points)
        if (!finite3(p)) return result;
    Vec3 centroid{{0, 0, 0}};
    for (const auto &p : points) centroid = add3(centroid, p);
    centroid = mul3(centroid, 1.0 / double(points.size()));
    double cov[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    for (const auto &p : points)
    {
        const Vec3 d = sub3(p, centroid);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) cov[i][j] += d[size_t(i)] * d[size_t(j)];
    }
    double vec[3][3], vals[3];
    jacobiEigen(cov, vec, vals);
    int minIdx = 0;
    for (int i = 1; i < 3; ++i)
        if (vals[i] < vals[minIdx]) minIdx = i;
    Vec3 normal{{vec[0][minIdx], vec[1][minIdx], vec[2][minIdx]}};
    if (!normalize3(normal)) return result;
    double sumSq = 0.0;
    for (const auto &p : points)
    {
        const double d = dot3(sub3(p, centroid), normal);
        sumSq += d * d;
    }
    result.ok = true;
    result.origin = centroid;
    result.normal = normal;
    result.rms = std::sqrt(sumSq / double(points.size()));
    return result;
}

bool estimateLocalNormal(const std::vector<Vec3> &neighbors, Vec3 &normal)
{
    if (neighbors.size() < 3) return false;
    Vec3 centroid{{0, 0, 0}};
    for (const auto &p : neighbors) centroid = add3(centroid, p);
    centroid = mul3(centroid, 1.0 / double(neighbors.size()));
    double cov[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    for (const auto &p : neighbors)
    {
        const Vec3 d = sub3(p, centroid);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) cov[i][j] += d[size_t(i)] * d[size_t(j)];
    }
    double vec[3][3], vals[3];
    jacobiEigen(cov, vec, vals);
    int minIdx = 0;
    for (int i = 1; i < 3; ++i)
        if (vals[i] < vals[minIdx]) minIdx = i;
    normal = {{vec[0][minIdx], vec[1][minIdx], vec[2][minIdx]}};
    return normalize3(normal);
}

// ── 序列化辅助 ─────────────────────────────────────────────────────────────

bool parseToolParameters(const QVariantMap &v, PathToolParameters &p, QVariantList *issues)
{
    PathToolParameters parsed;
    bool ok = true;
    const auto fail = [&](const QString &msg) {
        ok = false;
        if (issues) issues->push_back(issue(QStringLiteral("tool"), QStringLiteral("PATH_PARAM_SCHEMA"), msg));
    };
    if (!readDouble(v, QStringLiteral("toolDiameterMm"), parsed.toolDiameterMm)) fail(QStringLiteral("工具直径缺失或非法"));
    if (!readDouble(v, QStringLiteral("effectiveWidthMm"), parsed.effectiveWidthMm)) fail(QStringLiteral("有效宽度缺失或非法"));
    if (!readDouble(v, QStringLiteral("edgeMarginMm"), parsed.edgeMarginMm)) fail(QStringLiteral("边距缺失或非法"));
    if (!readInt(v, QStringLiteral("passes"), parsed.passes)) fail(QStringLiteral("道数缺失或非法"));
    if (!readDouble(v, QStringLiteral("overlapRatio"), parsed.overlapRatio)) fail(QStringLiteral("重叠率缺失或非法"));
    parsed.recipeId = v.value(QStringLiteral("recipeId")).toString();
    parsed.recipeVersion = v.value(QStringLiteral("recipeVersion")).toString();
    if (parsed.recipeId.isEmpty()) fail(QStringLiteral("配方标识缺失"));
    if (parsed.recipeVersion.isEmpty()) fail(QStringLiteral("配方版本缺失"));
    if (!ok) return false;
    QVariantList localIssues;
    if (!parsed.validate(issues ? &localIssues : nullptr))
    {
        if (issues) issues->append(localIssues);
        return false;
    }
    p = parsed;
    return true;
}

bool parseTransitionParameters(const QVariantMap &v, PathTransitionParameters &p, QString &error)
{
    PathTransitionParameters parsed;
    if (!readDouble(v, QStringLiteral("approachMm"), parsed.approachMm) ||
        !readDouble(v, QStringLiteral("retractMm"), parsed.retractMm) ||
        !readDouble(v, QStringLiteral("clearanceMm"), parsed.clearanceMm))
    {
        error = QStringLiteral("过渡参数缺失或包含非有限值");
        return false;
    }
    p = parsed;
    return true;
}

Vec2 uvOfPoint(const Vec3 &origin, const Vec3 &u, const Vec3 &v, const Vec3 &p)
{
    const Vec3 d = sub3(p, origin);
    return {{dot3(d, u), dot3(d, v)}};
}

Vec3 pointOfUv(const Vec3 &origin, const Vec3 &u, const Vec3 &v, const Vec2 &uv)
{
    return add3(origin, add3(mul3(u, uv[0]), mul3(v, uv[1])));
}

bool pointInPolygon(const std::vector<Vec2> &poly, const Vec2 &p)
{
    bool inside = false;
    const size_t n = poly.size();
    if (n < 3) return false;
    for (size_t i = 0, j = n - 1; i < n; j = i++)
    {
        const Vec2 &a = poly[j], &b = poly[i];
        if (((b[1] > p[1]) != (a[1] > p[1])) &&
            (p[0] < (a[0] - b[0]) * (p[1] - b[1]) / (a[1] - b[1] + 1e-30) + b[0]))
            inside = !inside;
    }
    return inside;
}

double signedArea2(const std::vector<Vec2> &poly)
{
    double a = 0.0;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i)
    {
        const Vec2 &p = poly[i], &q = poly[(i + 1) % n];
        a += p[0] * q[1] - q[0] * p[1];
    }
    return 0.5 * a;
}

bool segmentsIntersect2(const Vec2 &a, const Vec2 &b, const Vec2 &c, const Vec2 &d)
{
    const auto cross2 = [](const Vec2 &p, const Vec2 &q) { return p[0] * q[1] - p[1] * q[0]; };
    const auto sub2 = [](const Vec2 &p, const Vec2 &q) { return Vec2{{p[0] - q[0], p[1] - q[1]}}; };
    const auto orient = [&](const Vec2 &p, const Vec2 &q, const Vec2 &r) {
        return cross2(sub2(q, p), sub2(r, p));
    };
    const double o1 = orient(a, b, c), o2 = orient(a, b, d);
    const double o3 = orient(c, d, a), o4 = orient(c, d, b);
    const double eps = 1e-10;
    return ((o1 > eps && o2 < -eps) || (o1 < -eps && o2 > eps)) &&
           ((o3 > eps && o4 < -eps) || (o3 < -eps && o4 > eps));
}

bool pointInLoops(const std::vector<std::vector<Vec2>> &loops, const Vec2 &p)
{
    bool inside = false;
    for (const auto &loop : loops)
        if (pointInPolygon(loop, p)) inside = !inside;
    return inside;
}

double pointSegmentDistance2(const Vec2 &p, const Vec2 &a, const Vec2 &b)
{
    const double dx = b[0] - a[0], dy = b[1] - a[1];
    const double len2 = dx * dx + dy * dy;
    if (len2 < 1e-18) return dist2(p, a);
    double t = ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / len2;
    t = std::max(0.0, std::min(1.0, t));
    return dist2(p, Vec2{{a[0] + t * dx, a[1] + t * dy}});
}

double pointSegmentDistance3(const Vec3 &p, const Vec3 &a, const Vec3 &b)
{
    const Vec3 ab = sub3(b, a);
    const double len2 = dot3(ab, ab);
    if (len2 < 1e-18) return dist3(p, a);
    double t = dot3(sub3(p, a), ab) / len2;
    t = std::max(0.0, std::min(1.0, t));
    return dist3(p, add3(a, mul3(ab, t)));
}

double distanceToSegments3(const Vec3 &p, const std::vector<const GrindingPathSegment *> &segments)
{
    double best = std::numeric_limits<double>::infinity();
    for (const auto *seg : segments)
    {
        for (size_t i = 0; i + 1 < seg->points.size(); ++i)
            best = std::min(best, pointSegmentDistance3(p, seg->points[i], seg->points[i + 1]));
        if (seg->points.size() == 1)
            best = std::min(best, dist3(p, seg->points.front()));
    }
    return best;
}

double polylineLength(const std::vector<Vec3> &points)
{
    double total = 0.0;
    for (size_t i = 0; i + 1 < points.size(); ++i) total += dist3(points[i], points[i + 1]);
    return total;
}

/** @brief 与包围盒（线段）相交检测；返回参数区间 [t0,t1]（0..1）。 */
bool segmentIntersectsBox(const Vec3 &a, const Vec3 &b, const TargetBox &box, double &t0, double &t1)
{
    double lo = 0.0, hi = 1.0;
    for (int axis = 0; axis < 3; ++axis)
    {
        const double d = b[size_t(axis)] - a[size_t(axis)];
        const double p = a[size_t(axis)];
        if (std::abs(d) < 1e-15)
        {
            if (p < box.min[size_t(axis)] || p > box.max[size_t(axis)]) return false;
            continue;
        }
        double u1 = (box.min[size_t(axis)] - p) / d;
        double u2 = (box.max[size_t(axis)] - p) / d;
        if (u1 > u2) std::swap(u1, u2);
        lo = std::max(lo, u1);
        hi = std::min(hi, u2);
        if (lo > hi) return false;
    }
    t0 = lo;
    t1 = hi;
    return true;
}

// ── 曲面索引 ───────────────────────────────────────────────────────────────

struct SurfaceIndex {
    std::vector<Vec3> points;
    double cell = 1.0;
    std::unordered_map<qint64, std::vector<size_t>> cells;

    static qint64 key(int x, int y, int z)
    {
        return (qint64(x & 0x1FFFFF) << 42) ^ (qint64(y & 0x1FFFFF) << 21) ^ qint64(z & 0x1FFFFF);
    }
    int coord(double v) const { return int(std::floor(v / cell)); }

    bool build(const BackendPointCloud &cloud, const GeometryContext &context, double cellMm,
               qint64 maxChecks, const std::shared_ptr<std::atomic_bool> &cancel,
               qint64 &checks, bool &cancelled, bool &budget)
    {
        cancelled = false;
        budget = false;
        cell = std::max(0.25, cellMm);
        points.clear();
        cells.clear();
        const size_t total = cloud.xyz.size() / 3;
        for (size_t i = 0; i < total; ++i)
        {
            if ((i & 1023) == 0)
            {
                if (cancel && cancel->load()) { cancelled = true; return false; }
                if (checks > maxChecks) { budget = true; return false; }
            }
            ++checks;
            const Vec3 src{{double(cloud.xyz[i * 3]), double(cloud.xyz[i * 3 + 1]),
                            double(cloud.xyz[i * 3 + 2])}};
            if (!finite3(src)) continue;
            const Vec3 p = grindingTransformPoint(context, src);
            if (!finite3(p)) continue;
            const size_t idx = points.size();
            points.push_back(p);
            cells[key(coord(p[0]), coord(p[1]), coord(p[2]))].push_back(idx);
        }
        return true;
    }

    bool nearest(const Vec3 &query, double radius, Vec3 &bestPoint, double &bestDist, int &neighborCount,
                 std::vector<Vec3> *neighborsOut, qint64 maxChecks, const std::shared_ptr<std::atomic_bool> &cancel,
                 qint64 &checks, bool &cancelled, bool &budget) const
    {
        cancelled = false;
        budget = false;
        const int r = std::max(1, int(std::ceil(radius / cell)));
        const int cx = coord(query[0]), cy = coord(query[1]), cz = coord(query[2]);
        bestDist = std::numeric_limits<double>::infinity();
        bestPoint = query;
        neighborCount = 0;
        if (neighborsOut) neighborsOut->clear();
        for (int dx = -r; dx <= r; ++dx)
            for (int dy = -r; dy <= r; ++dy)
                for (int dz = -r; dz <= r; ++dz)
                {
                    auto it = cells.find(key(cx + dx, cy + dy, cz + dz));
                    if (it == cells.end()) continue;
                    for (size_t idx : it->second)
                    {
                        if ((checks & 1023) == 0)
                        {
                            if (cancel && cancel->load()) { cancelled = true; return false; }
                            if (checks > maxChecks) { budget = true; return false; }
                        }
                        ++checks;
                        const Vec3 &p = points[idx];
                        const double d = dist3(query, p);
                        if (d < bestDist) { bestDist = d; bestPoint = p; }
                        if (d <= radius)
                        {
                            ++neighborCount;
                            if (neighborsOut && neighborsOut->size() < 96) neighborsOut->push_back(p);
                        }
                    }
                }
        return true;
    }
};

// ── 加工域与边界提取 ───────────────────────────────────────────────────────

struct UvLoop {
    std::vector<Vec2> points;
    double signedArea = 0.0;
    QString kind;
    int component = -1;
};

struct DomainGrid {
    bool ok = false;
    bool cancelled = false;
    bool budgetExceeded = false;
    QString error;
    Vec3 origin{{0, 0, 0}}, normal{{0, 0, 1}}, u{{1, 0, 0}}, v{{0, 1, 0}};
    double cell = 1.0;
    double minU = 0.0, maxU = 0.0, minV = 0.0, maxV = 0.0;
    int cols = 0, rows = 0;
    std::vector<quint8> occupied;
    std::vector<UvLoop> uvLoops;
    std::vector<PathBoundaryLoop> loops;
    std::vector<Vec3> targetPoints;
};

void addCollinearSimplify(std::vector<Vec2> &pts)
{
    if (pts.size() < 4) return;
    std::vector<Vec2> out;
    const size_t n = pts.size();
    for (size_t i = 0; i < n; ++i)
    {
        const Vec2 &prev = pts[(i + n - 1) % n], &cur = pts[i], &next = pts[(i + 1) % n];
        const double ax = cur[0] - prev[0], ay = cur[1] - prev[1];
        const double bx = next[0] - cur[0], by = next[1] - cur[1];
        const double cross = ax * by - ay * bx;
        const double dot = ax * bx + ay * by;
        if (std::abs(cross) < 1e-9 && dot >= 0.0) continue;
        out.push_back(cur);
    }
    if (out.size() >= 3) pts.swap(out);
}

DomainGrid buildFaceDomain(const BackendPointCloud &cloud, const GrindingTarget &target,
                           const GeometryContext &context, double cellMm,
                           bool hasDirection, const Vec3 &direction,
                           qint64 maxChecks, const std::shared_ptr<std::atomic_bool> &cancel,
                           qint64 &checks, std::vector<PathProblem> *problems)
{
    DomainGrid grid;
    grid.cell = cellMm;
    grid.targetPoints.clear();
    grid.targetPoints.reserve(target.pointIndices.size());
    const size_t cloudPoints = cloud.xyz.size() / 3;
    for (int index : target.pointIndices)
    {
        if ((checks & 1023) == 0)
        {
            if (cancel && cancel->load()) { grid.cancelled = true; grid.error = QStringLiteral("路径规划已取消"); return grid; }
            if (checks > maxChecks) { grid.budgetExceeded = true; grid.error = QStringLiteral("路径规划预算耗尽"); return grid; }
        }
        ++checks;
        if (index < 0 || size_t(index) >= cloudPoints) continue;
        const Vec3 src{{double(cloud.xyz[size_t(index) * 3]), double(cloud.xyz[size_t(index) * 3 + 1]),
                        double(cloud.xyz[size_t(index) * 3 + 2])}};
        if (!finite3(src)) continue;
        const Vec3 p = grindingTransformPoint(context, src);
        if (finite3(p)) grid.targetPoints.push_back(p);
    }
    if (grid.targetPoints.size() < 3)
    {
        grid.error = QStringLiteral("目标有效支持点不足，无法计算加工域");
        return grid;
    }
    const PlaneFit plane = fitPlane(grid.targetPoints);
    if (!plane.ok)
    {
        grid.error = QStringLiteral("目标平面拟合失败");
        return grid;
    }
    grid.origin = plane.origin;
    grid.normal = plane.normal;
    // 面法向朝向目标显式法向侧别，保持显示/接触方向一致。
    Vec3 desiredNormal = target.normalSide;
    if (finite3(desiredNormal) && normalize3(desiredNormal) && dot3(desiredNormal, grid.normal) < 0.0)
        grid.normal = mul3(grid.normal, -1.0);
    Vec3 u;
    if (hasDirection)
    {
        const Vec3 proj = sub3(direction, mul3(grid.normal, dot3(direction, grid.normal)));
        u = proj;
        if (!normalize3(u))
        {
            grid.error = QStringLiteral("扫描方向与目标平面法向平行，无法生成路径");
            return grid;
        }
    }
    else
    {
        const Vec3 axes[3] = {{{1, 0, 0}}, {{0, 1, 0}}, {{0, 0, 1}}};
        int least = 0;
        double leastAbs = std::abs(dot3(grid.normal, axes[0]));
        for (int i = 1; i < 3; ++i)
        {
            const double a = std::abs(dot3(grid.normal, axes[i]));
            if (a < leastAbs) { leastAbs = a; least = i; }
        }
        u = cross3(grid.normal, axes[least]);
        if (!normalize3(u)) u = {{1, 0, 0}};
    }
    grid.u = u;
    grid.v = cross3(grid.normal, grid.u);
    if (!normalize3(grid.v) || !normalize3(grid.normal))
    {
        grid.error = QStringLiteral("加工域局部基构造失败");
        return grid;
    }
    double minU = std::numeric_limits<double>::infinity();
    double maxU = -minU, minV = std::numeric_limits<double>::infinity(), maxV = -minV;
    for (const auto &p : grid.targetPoints)
    {
        const Vec2 uv = uvOfPoint(grid.origin, grid.u, grid.v, p);
        minU = std::min(minU, uv[0]); maxU = std::max(maxU, uv[0]);
        minV = std::min(minV, uv[1]); maxV = std::max(maxV, uv[1]);
    }
    if (!(maxU - minU > 0.0) || !(maxV - minV > 0.0))
    {
        grid.error = QStringLiteral("目标加工域面积无效");
        return grid;
    }
    grid.minU = minU; grid.minV = minV;
    grid.maxU = maxU; grid.maxV = maxV;
    grid.cols = std::max(1, int(std::ceil((maxU - minU) / grid.cell)));
    grid.rows = std::max(1, int(std::ceil((maxV - minV) / grid.cell)));
    if (qint64(grid.cols) * qint64(grid.rows) > 4000000 || grid.cols > 4096 || grid.rows > 4096)
    {
        grid.budgetExceeded = true;
        grid.error = QStringLiteral("加工域网格超过预算上限");
        return grid;
    }
    grid.occupied.assign(size_t(grid.cols) * size_t(grid.rows), 0);
    for (const auto &p : grid.targetPoints)
    {
        const Vec2 uv = uvOfPoint(grid.origin, grid.u, grid.v, p);
        const int cx = std::max(0, std::min(grid.cols - 1, int(std::floor((uv[0] - minU) / grid.cell))));
        const int cy = std::max(0, std::min(grid.rows - 1, int(std::floor((uv[1] - minV) / grid.cell))));
        grid.occupied[size_t(cy) * size_t(grid.cols) + size_t(cx)] = 1;
    }

    // 连通分量 + 边界有向边追踪：外轮廓为正面积，内孔为负面积，孤岛独立编号。
    std::vector<int> component(grid.occupied.size(), -1);
    struct ComponentInfo { std::vector<Vec2> centers; std::vector<UvLoop> loops; bool insideHole = false; };
    std::vector<ComponentInfo> components;
    const int dirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int cy = 0; cy < grid.rows; ++cy)
        for (int cx = 0; cx < grid.cols; ++cx)
        {
            const size_t idx = size_t(cy) * size_t(grid.cols) + size_t(cx);
            if (!grid.occupied[idx] || component[idx] >= 0) continue;
            const int compId = int(components.size());
            components.push_back(ComponentInfo{});
            auto &comp = components.back();
            std::vector<std::pair<int, int>> stack{{cx, cy}};
            component[idx] = compId;
            while (!stack.empty())
            {
                if ((checks & 1023) == 0)
                {
                    if (cancel && cancel->load()) { grid.cancelled = true; grid.error = QStringLiteral("路径规划已取消"); return grid; }
                    if (checks > maxChecks) { grid.budgetExceeded = true; grid.error = QStringLiteral("路径规划预算耗尽"); return grid; }
                }
                ++checks;
                const auto [x, y] = stack.back();
                stack.pop_back();
                comp.centers.push_back({{x + 0.5, y + 0.5}});
                for (const auto &d : dirs)
                {
                    const int nx = x + d[0], ny = y + d[1];
                    if (nx < 0 || ny < 0 || nx >= grid.cols || ny >= grid.rows) continue;
                    const size_t ni = size_t(ny) * size_t(grid.cols) + size_t(nx);
                    if (!grid.occupied[ni] || component[ni] >= 0) continue;
                    component[ni] = compId;
                    stack.push_back({nx, ny});
                }
            }
        }

    std::vector<UvLoop> allLoops;
    for (int compId = 0; compId < int(components.size()); ++compId)
    {
        struct Edge { int x1, y1, x2, y2; };
        std::vector<Edge> edges;
        const auto isComp = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= grid.cols || y >= grid.rows) return false;
            return component[size_t(y) * size_t(grid.cols) + size_t(x)] == compId;
        };
        for (int cy = 0; cy < grid.rows; ++cy)
            for (int cx = 0; cx < grid.cols; ++cx)
            {
                if (component[size_t(cy) * size_t(grid.cols) + size_t(cx)] != compId) continue;
                if (!isComp(cx, cy - 1)) edges.push_back({cx, cy, cx + 1, cy});
                if (!isComp(cx + 1, cy)) edges.push_back({cx + 1, cy, cx + 1, cy + 1});
                if (!isComp(cx, cy + 1)) edges.push_back({cx + 1, cy + 1, cx, cy + 1});
                if (!isComp(cx - 1, cy)) edges.push_back({cx, cy + 1, cx, cy});
            }
        if (edges.empty()) continue;
        auto vkey = [](int x, int y) -> qint64 { return (qint64(x) << 32) ^ qint64(quint32(y)); };
        std::unordered_map<qint64, std::vector<size_t>> outgoing;
        for (size_t i = 0; i < edges.size(); ++i)
            outgoing[vkey(edges[i].x1, edges[i].y1)].push_back(i);
        std::vector<bool> used(edges.size(), false);
        for (size_t startIdx = 0; startIdx < edges.size(); ++startIdx)
        {
            if (used[startIdx]) continue;
            std::vector<Vec2> poly;
            size_t current = startIdx;
            bool closed = false;
            for (size_t step = 0; step <= edges.size(); ++step)
            {
                if ((checks & 1023) == 0)
                {
                    if (cancel && cancel->load()) { grid.cancelled = true; grid.error = QStringLiteral("路径规划已取消"); return grid; }
                    if (checks > maxChecks) { grid.budgetExceeded = true; grid.error = QStringLiteral("路径规划预算耗尽"); return grid; }
                }
                ++checks;
                used[current] = true;
                const Edge &e = edges[current];
                poly.push_back({{double(e.x1), double(e.y1)}});
                const qint64 endKey = vkey(e.x2, e.y2);
                if (endKey == vkey(edges[startIdx].x1, edges[startIdx].y1))
                {
                    closed = true;
                    break;
                }
                size_t nextEdge = edges.size();
                auto it = outgoing.find(endKey);
                if (it != outgoing.end())
                {
                    for (size_t candidate : it->second)
                        if (!used[candidate]) { nextEdge = candidate; break; }
                }
                if (nextEdge == edges.size()) break;
                current = nextEdge;
            }
            if (!closed)
            {
                if (problems)
                {
                    const auto &e = edges[startIdx];
                    const Vec2 uv{{minU + e.x1 * grid.cell, minV + e.y1 * grid.cell}};
                    problems->push_back(makeProblem(QStringLiteral("BOUNDARY_GAP"), target.id,
                                                    pointOfUv(grid.origin, grid.u, grid.v, uv),
                                                    QStringLiteral("加工域边界无法闭合（缺口）")));
                }
                continue;
            }
            addCollinearSimplify(poly);
            if (poly.size() < 3) continue;
            UvLoop loop;
            loop.points = std::move(poly);
            loop.signedArea = signedArea2(loop.points);
            loop.component = compId;
            if (std::abs(loop.signedArea) < 1e-9) continue;
            loop.kind = loop.signedArea > 0.0 ? QStringLiteral("outer") : QStringLiteral("hole");
            components[size_t(compId)].loops.push_back(loop);
            allLoops.push_back(loop);
        }
    }

    // 判断孤岛：连通分量整体位于其他分量的内孔中。
    for (int compId = 0; compId < int(components.size()); ++compId)
    {
        const auto &comp = components[size_t(compId)];
        if (comp.centers.empty()) continue;
        Vec2 center{{0, 0}};
        for (const auto &c : comp.centers) { center[0] += c[0]; center[1] += c[1]; }
        center[0] /= double(comp.centers.size());
        center[1] /= double(comp.centers.size());
        bool insideOtherHole = false;
        for (const auto &loop : allLoops)
        {
            if (loop.component == compId || loop.kind != QStringLiteral("hole")) continue;
            if (pointInPolygon(loop.points, center)) { insideOtherHole = true; break; }
        }
        components[size_t(compId)].insideHole = insideOtherHole;
    }

    int outerCount = 0, holeCount = 0, islandCount = 0;
    for (auto &comp : components)
    {
        for (auto &loop : comp.loops)
        {
            if (loop.kind == QStringLiteral("outer") && comp.insideHole)
                loop.kind = QStringLiteral("island");
        }
    }
    for (int compId = 0; compId < int(components.size()); ++compId)
    {
        for (const auto &loop : components[size_t(compId)].loops)
        {
            QString kind = loop.kind;
            QString id;
            if (kind == QStringLiteral("outer")) id = QStringLiteral("outer-%1").arg(++outerCount);
            else if (kind == QStringLiteral("hole")) id = QStringLiteral("hole-%1").arg(++holeCount);
            else { kind = QStringLiteral("island"); id = QStringLiteral("island-%1").arg(++islandCount); }
            UvLoop normalized = loop;
            normalized.kind = kind;
            grid.uvLoops.push_back(normalized);
            PathBoundaryLoop out;
            out.id = target.id + QStringLiteral("-") + id;
            out.targetId = target.id;
            out.kind = kind;
            out.closed = true;
            out.signedAreaMm2 = loop.signedArea * grid.cell * grid.cell;
            for (const Vec2 &uvCell : loop.points)
            {
                const Vec2 uv{{minU + uvCell[0] * grid.cell, minV + uvCell[1] * grid.cell}};
                out.points.push_back(pointOfUv(grid.origin, grid.u, grid.v, uv));
            }
            grid.loops.push_back(std::move(out));
        }
    }
    if (grid.loops.empty())
    {
        grid.error = QStringLiteral("加工域边界为空");
        return grid;
    }
    grid.ok = true;
    return grid;
}

std::vector<double> scanLineIntersections(const std::vector<std::vector<Vec2>> &loops, double t)
{
    std::vector<double> xs;
    for (const auto &loop : loops)
    {
        const size_t n = loop.size();
        for (size_t i = 0; i < n; ++i)
        {
            const Vec2 &a = loop[i], &b = loop[(i + 1) % n];
            if ((a[1] <= t && b[1] > t) || (b[1] <= t && a[1] > t))
            {
                const double x = a[0] + (t - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
                xs.push_back(x);
            }
        }
    }
    std::sort(xs.begin(), xs.end());
    return xs;
}

} // namespace

// ── 枚举与参数校验 ─────────────────────────────────────────────────────────

QString pathSegmentTypeName(PathSegmentType type)
{
    switch (type)
    {
    case PathSegmentType::Approach: return QStringLiteral("approach");
    case PathSegmentType::Contact: return QStringLiteral("contact");
    case PathSegmentType::Retract: return QStringLiteral("retract");
    case PathSegmentType::Transition: return QStringLiteral("transition");
    }
    return QStringLiteral("contact");
}

bool pathSegmentTypeFromName(const QString &name, PathSegmentType &type)
{
    if (name == QStringLiteral("approach")) { type = PathSegmentType::Approach; return true; }
    if (name == QStringLiteral("contact")) { type = PathSegmentType::Contact; return true; }
    if (name == QStringLiteral("retract")) { type = PathSegmentType::Retract; return true; }
    if (name == QStringLiteral("transition")) { type = PathSegmentType::Transition; return true; }
    return false;
}

bool PathToolParameters::validate(QVariantList *issues) const
{
    QVariantList local;
    if (!finiteNumber(toolDiameterMm) || toolDiameterMm <= 0.0 || toolDiameterMm > 500.0)
        local.push_back(issue(QStringLiteral("toolDiameterMm"), QStringLiteral("PATH_PARAM_DIAMETER"),
                              QStringLiteral("工具直径必须大于 0 且不超过 500 mm")));
    if (!finiteNumber(effectiveWidthMm) || effectiveWidthMm <= 0.0 || effectiveWidthMm > 1000.0)
        local.push_back(issue(QStringLiteral("effectiveWidthMm"), QStringLiteral("PATH_PARAM_WIDTH"),
                              QStringLiteral("有效宽度必须大于 0 且不超过 1000 mm")));
    else if (effectiveWidthMm > toolDiameterMm + 1e-9)
        local.push_back(issue(QStringLiteral("effectiveWidthMm"), QStringLiteral("PATH_PARAM_WIDTH_DIAMETER"),
                              QStringLiteral("有效宽度不能大于工具直径")));
    if (!finiteNumber(edgeMarginMm) || edgeMarginMm < 0.0 || edgeMarginMm > 500.0)
        local.push_back(issue(QStringLiteral("edgeMarginMm"), QStringLiteral("PATH_PARAM_MARGIN"),
                              QStringLiteral("边距必须为非负有限值且不超过 500 mm")));
    if (passes < 1 || passes > kMaxLinePasses)
        local.push_back(issue(QStringLiteral("passes"), QStringLiteral("PATH_PARAM_PASSES"),
                              QStringLiteral("道数需在 1–%1 之间").arg(kMaxLinePasses)));
    if (!finiteNumber(overlapRatio) || overlapRatio < 0.0 || overlapRatio >= 1.0)
        local.push_back(issue(QStringLiteral("overlapRatio"), QStringLiteral("PATH_PARAM_OVERLAP"),
                              QStringLiteral("重叠率必须在 [0, 1) 范围内")));
    if (recipeId.trimmed().isEmpty() || recipeId.size() > 128)
        local.push_back(issue(QStringLiteral("recipeId"), QStringLiteral("PATH_PARAM_RECIPE"),
                              QStringLiteral("配方标识不能为空且不超过 128 字符")));
    if (recipeVersion.trimmed().isEmpty() || recipeVersion.size() > 128)
        local.push_back(issue(QStringLiteral("recipeVersion"), QStringLiteral("PATH_PARAM_RECIPE_VERSION"),
                              QStringLiteral("配方版本不能为空且不超过 128 字符")));
    if (!local.isEmpty())
    {
        if (issues) issues->append(local);
        return false;
    }
    return true;
}

double PathToolParameters::spacingMm() const
{
    return effectiveWidthMm * (1.0 - overlapRatio);
}

QVariantMap PathToolParameters::toVariant() const
{
    return QVariantMap{{QStringLiteral("toolDiameterMm"), toolDiameterMm},
                       {QStringLiteral("effectiveWidthMm"), effectiveWidthMm},
                       {QStringLiteral("edgeMarginMm"), edgeMarginMm},
                       {QStringLiteral("passes"), passes},
                       {QStringLiteral("overlapRatio"), overlapRatio},
                       {QStringLiteral("nominalSpacingMm"), spacingMm()},
                       {QStringLiteral("recipeId"), recipeId},
                       {QStringLiteral("recipeVersion"), recipeVersion}};
}

bool PathToolParameters::fromVariant(const QVariantMap &value, PathToolParameters &params,
                                     QVariantList *issues)
{
    return parseToolParameters(value, params, issues);
}

bool PathTransitionParameters::validate(QString &field, QString &error) const
{
    const auto check = [&](double v, const QString &name) {
        if (!finiteNumber(v) || v <= 0.0 || v > 5000.0)
        {
            field = name;
            error = name + QStringLiteral(" 必须为大于 0 且不超过 5000 mm 的有限值");
            return false;
        }
        return true;
    };
    if (!check(approachMm, QStringLiteral("approachMm"))) return false;
    if (!check(retractMm, QStringLiteral("retractMm"))) return false;
    if (!check(clearanceMm, QStringLiteral("clearanceMm"))) return false;
    field.clear();
    error.clear();
    return true;
}

QVariantMap PathTransitionParameters::toVariant() const
{
    return QVariantMap{{QStringLiteral("approachMm"), approachMm},
                       {QStringLiteral("retractMm"), retractMm},
                       {QStringLiteral("clearanceMm"), clearanceMm}};
}

bool PathTransitionParameters::fromVariant(const QVariantMap &value, PathTransitionParameters &params,
                                           QString &error)
{
    PathTransitionParameters parsed;
    if (!parseTransitionParameters(value, parsed, error)) return false;
    QString field;
    if (!parsed.validate(field, error)) return false;
    params = parsed;
    return true;
}

bool PathPlanningRequest::validate(QVariantList *issues) const
{
    QVariantList local;
    tool.validate(&local);
    QString field, error;
    if (!transition.validate(field, error))
        local.push_back(issue(field, QStringLiteral("PATH_TRANSITION_INVALID"), error));
    if (!finiteNumber(boundaryCellMm) || boundaryCellMm < 0.05 || boundaryCellMm > 50.0)
        local.push_back(issue(QStringLiteral("boundaryCellMm"), QStringLiteral("PATH_PARAM_BOUNDARY_CELL"),
                              QStringLiteral("边界网格边长需在 0.05–50 mm")));
    if (!finiteNumber(lineResampleStepMm) || lineResampleStepMm < 0.05 || lineResampleStepMm > 100.0)
        local.push_back(issue(QStringLiteral("lineResampleStepMm"), QStringLiteral("PATH_PARAM_RESAMPLE"),
                              QStringLiteral("线重采样步长需在 0.05–100 mm")));
    if (!(lineOffsetSpacingMm == -1.0) &&
        (!finiteNumber(lineOffsetSpacingMm) || lineOffsetSpacingMm <= 0.0 || lineOffsetSpacingMm > 1000.0))
        local.push_back(issue(QStringLiteral("lineOffsetSpacingMm"), QStringLiteral("PATH_PARAM_OFFSET_SPACING"),
                              QStringLiteral("线偏置道距必须为正值或 -1（沿用工具道距）")));
    if (!finiteNumber(surfaceToleranceMm) || surfaceToleranceMm <= 0.0 || surfaceToleranceMm > 100.0)
        local.push_back(issue(QStringLiteral("surfaceToleranceMm"), QStringLiteral("PATH_PARAM_SURFACE"),
                              QStringLiteral("曲面贴合容差需大于 0 且不超过 100 mm")));
    if (!finiteNumber(normalNeighborRadiusMm) || normalNeighborRadiusMm <= 0.0 || normalNeighborRadiusMm > 100.0)
        local.push_back(issue(QStringLiteral("normalNeighborRadiusMm"), QStringLiteral("PATH_PARAM_NORMAL_RADIUS"),
                              QStringLiteral("法向邻域半径需大于 0 且不超过 100 mm")));
    if (!finiteNumber(maxNormalAngleDeg) || maxNormalAngleDeg < 0.0 || maxNormalAngleDeg > 180.0)
        local.push_back(issue(QStringLiteral("maxNormalAngleDeg"), QStringLiteral("PATH_PARAM_NORMAL_ANGLE"),
                              QStringLiteral("最大法向夹角需在 0–180°")));
    if (minNeighbors < 1 || minNeighbors > 64)
        local.push_back(issue(QStringLiteral("minNeighbors"), QStringLiteral("PATH_PARAM_MIN_NEIGHBORS"),
                              QStringLiteral("最少邻点需在 1–64 之间")));
    if (!finiteNumber(snapToleranceMm) || snapToleranceMm <= 0.0 || snapToleranceMm > 100.0)
        local.push_back(issue(QStringLiteral("snapToleranceMm"), QStringLiteral("PATH_PARAM_SNAP"),
                              QStringLiteral("贴面吸附容差需大于 0 且不超过 100 mm")));
    if (maxChecks < 1000 || maxChecks > 1000000000LL)
        local.push_back(issue(QStringLiteral("maxChecks"), QStringLiteral("PATH_PARAM_BUDGET"),
                              QStringLiteral("工作量预算需在 1000–1e9 之间")));
    if (hasStartPoint && !finite3(startPoint))
        local.push_back(issue(QStringLiteral("startPoint"), QStringLiteral("PATH_PARAM_START"),
                              QStringLiteral("起点包含非有限值")));
    if (hasScanDirection)
    {
        if (!finite3(scanDirection) || norm3(scanDirection) < kEps)
            local.push_back(issue(QStringLiteral("scanDirection"), QStringLiteral("PATH_PARAM_DIRECTION"),
                                  QStringLiteral("扫描方向不能为零向量或包含非有限值")));
    }
    for (size_t i = 0; i < exclusions.size(); ++i)
    {
        QString boxError;
        if (!exclusions[i].valid(boxError))
            local.push_back(issue(QStringLiteral("exclusions[%1]").arg(i), QStringLiteral("PATH_PARAM_EXCLUSION"),
                                  boxError));
    }
    if (!local.isEmpty())
    {
        if (issues) issues->append(local);
        return false;
    }
    return true;
}

QVariantMap PathPlanningRequest::toVariant() const
{
    QVariantList boxes;
    for (const auto &box : exclusions)
    {
        boxes.push_back(QVariantMap{{QStringLiteral("min"), QVariantList{box.min[0], box.min[1], box.min[2]}},
                                    {QStringLiteral("max"), QVariantList{box.max[0], box.max[1], box.max[2]}}});
    }
    return QVariantMap{{QStringLiteral("tool"), tool.toVariant()},
                       {QStringLiteral("transition"), transition.toVariant()},
                       {QStringLiteral("exclusions"), boxes},
                       {QStringLiteral("hasStartPoint"), hasStartPoint},
                       {QStringLiteral("startPoint"), QVariantList{startPoint[0], startPoint[1], startPoint[2]}},
                       {QStringLiteral("hasScanDirection"), hasScanDirection},
                       {QStringLiteral("scanDirection"), QVariantList{scanDirection[0], scanDirection[1], scanDirection[2]}},
                       {QStringLiteral("boundaryCellMm"), boundaryCellMm},
                       {QStringLiteral("lineResampleStepMm"), lineResampleStepMm},
                       {QStringLiteral("lineOffsetSpacingMm"), lineOffsetSpacingMm},
                       {QStringLiteral("surfaceToleranceMm"), surfaceToleranceMm},
                       {QStringLiteral("normalNeighborRadiusMm"), normalNeighborRadiusMm},
                       {QStringLiteral("maxNormalAngleDeg"), maxNormalAngleDeg},
                       {QStringLiteral("minNeighbors"), minNeighbors},
                       {QStringLiteral("snapToleranceMm"), snapToleranceMm},
                       {QStringLiteral("maxChecks"), QVariant::fromValue<qlonglong>(maxChecks)}};
}

bool PathPlanningRequest::fromVariant(const QVariantMap &value, PathPlanningRequest &request,
                                      QVariantList *issues)
{
    PathPlanningRequest parsed;
    QVariantList local;
    const QVariantMap toolMap = value.value(QStringLiteral("tool")).toMap();
    if (!PathToolParameters::fromVariant(toolMap, parsed.tool, &local))
        return false;
    const QVariantMap t = value.value(QStringLiteral("transition")).toMap();
    if (!readDouble(t, QStringLiteral("approachMm"), parsed.transition.approachMm)) parsed.transition.approachMm = -1.0;
    if (!readDouble(t, QStringLiteral("retractMm"), parsed.transition.retractMm)) parsed.transition.retractMm = -1.0;
    if (!readDouble(t, QStringLiteral("clearanceMm"), parsed.transition.clearanceMm)) parsed.transition.clearanceMm = -1.0;
    readBool(value, QStringLiteral("hasStartPoint"), parsed.hasStartPoint);
    readBool(value, QStringLiteral("hasScanDirection"), parsed.hasScanDirection);
    const QVariantList sp = value.value(QStringLiteral("startPoint")).toList();
    if (sp.size() == 3)
        parsed.startPoint = {{sp[0].toDouble(), sp[1].toDouble(), sp[2].toDouble()}};
    const QVariantList sd = value.value(QStringLiteral("scanDirection")).toList();
    if (sd.size() == 3)
        parsed.scanDirection = {{sd[0].toDouble(), sd[1].toDouble(), sd[2].toDouble()}};
    if (!readDouble(value, QStringLiteral("boundaryCellMm"), parsed.boundaryCellMm)) parsed.boundaryCellMm = 1.0;
    if (!readDouble(value, QStringLiteral("lineResampleStepMm"), parsed.lineResampleStepMm)) parsed.lineResampleStepMm = 1.0;
    if (!readDouble(value, QStringLiteral("lineOffsetSpacingMm"), parsed.lineOffsetSpacingMm)) parsed.lineOffsetSpacingMm = -1.0;
    if (!readDouble(value, QStringLiteral("surfaceToleranceMm"), parsed.surfaceToleranceMm)) parsed.surfaceToleranceMm = 2.0;
    if (!readDouble(value, QStringLiteral("normalNeighborRadiusMm"), parsed.normalNeighborRadiusMm)) parsed.normalNeighborRadiusMm = 3.0;
    if (!readDouble(value, QStringLiteral("maxNormalAngleDeg"), parsed.maxNormalAngleDeg)) parsed.maxNormalAngleDeg = 45.0;
    if (!readInt(value, QStringLiteral("minNeighbors"), parsed.minNeighbors)) parsed.minNeighbors = 3;
    if (!readDouble(value, QStringLiteral("snapToleranceMm"), parsed.snapToleranceMm)) parsed.snapToleranceMm = 2.0;
    bool okChecks = false;
    parsed.maxChecks = value.value(QStringLiteral("maxChecks")).toLongLong(&okChecks);
    if (!okChecks) parsed.maxChecks = 50000000;
    for (const QVariant &b : value.value(QStringLiteral("exclusions")).toList())
    {
        const QVariantMap m = b.toMap();
        const QVariantList mn = m.value(QStringLiteral("min")).toList();
        const QVariantList mx = m.value(QStringLiteral("max")).toList();
        if (mn.size() == 3 && mx.size() == 3)
        {
            TargetBox box;
            box.min = {{mn[0].toDouble(), mn[1].toDouble(), mn[2].toDouble()}};
            box.max = {{mx[0].toDouble(), mx[1].toDouble(), mx[2].toDouble()}};
            parsed.exclusions.push_back(box);
        }
    }
    if (!parsed.validate(&local))
    {
        if (issues) issues->append(local);
        return false;
    }
    request = parsed;
    return true;
}

// ── 路径契约校验与序列化 ───────────────────────────────────────────────────

bool GrindingPathSegment::validate(QString &error) const
{
    if (batchDigest.isEmpty() || targetId.isEmpty() || targetName.isEmpty() || coordinateFrame.isEmpty())
    {
        error = QStringLiteral("路径段缺少批次摘要、目标、坐标系或段号");
        return false;
    }
    if (coordinateFrame != QStringLiteral("workpiece"))
    {
        error = QStringLiteral("路径段坐标系必须为 workpiece");
        return false;
    }
    if (segmentIndex < 0 || processRef.isEmpty() || version.isEmpty())
    {
        error = QStringLiteral("路径段段号/工艺引用/版本非法");
        return false;
    }
    if (points.empty() || points.size() > size_t(kMaxPathPointsPerSegment))
    {
        error = QStringLiteral("路径段点为空或超过上限");
        return false;
    }
    for (const auto &p : points)
        if (!finite3(p)) { error = QStringLiteral("路径段位置包含非有限值"); return false; }
    const auto checkVectors = [&](const std::vector<Vec3> &vec, const QString &name, bool unit) {
        if (vec.empty()) return true;
        if (vec.size() != points.size()) { error = QStringLiteral("路径段%1数量与点不一致").arg(name); return false; }
        for (const auto &v : vec)
        {
            if (!finite3(v)) { error = QStringLiteral("路径段%1包含非有限值").arg(name); return false; }
            if (unit && std::abs(norm3(v) - 1.0) > 1e-2)
            {
                error = QStringLiteral("路径段%1必须为单位向量").arg(name);
                return false;
            }
        }
        return true;
    };
    if (!checkVectors(normals, QStringLiteral("法向"), true)) return false;
    if (!checkVectors(tangents, QStringLiteral("切向"), true)) return false;
    if (!checkVectors(localX, QStringLiteral("局部 X 轴"), true)) return false;
    if (!checkVectors(localY, QStringLiteral("局部 Y 轴"), true)) return false;
    if (type == PathSegmentType::Contact)
    {
        if (normals.size() != points.size() || tangents.size() != points.size() ||
            localX.size() != points.size() || localY.size() != points.size())
        {
            error = QStringLiteral("接触段缺少法向/切向/局部姿态轴");
            return false;
        }
        for (size_t i = 0; i < points.size(); ++i)
        {
            if (std::abs(dot3(localX[i], normals[i])) > 1e-2 ||
                std::abs(dot3(localY[i], normals[i])) > 1e-2 ||
                std::abs(dot3(localX[i], localY[i])) > 1e-2)
            {
                error = QStringLiteral("接触局部参考系不正交");
                return false;
            }
            const Vec3 c = cross3(localX[i], localY[i]);
            if (dot3(c, normals[i]) < 0.9)
            {
                error = QStringLiteral("接触局部参考系朝向不一致");
                return false;
            }
        }
    }
    if (!finiteNumber(lengthMm) || lengthMm < 0.0 ||
        !finiteNumber(maxSurfaceDeviationMm) || maxSurfaceDeviationMm < 0.0 || maxSurfaceDeviationMm > 1e7)
    {
        error = QStringLiteral("路径段长度或偏差非法");
        return false;
    }
    if (!finiteNumber(passOffsetMm) || !finiteNumber(passIndex) || passIndex < 1)
    {
        error = QStringLiteral("路径段道次/偏置非法");
        return false;
    }
    for (const auto &range : violationRanges)
        if (range[0] < 0 || range[1] < range[0] || range[1] >= int(points.size()))
        {
            error = QStringLiteral("路径段违规区间越界");
            return false;
        }
    return true;
}

QVariantMap GrindingPathSegment::toVariant() const
{
    return QVariantMap{{QStringLiteral("batchDigest"), batchDigest},
                       {QStringLiteral("targetId"), targetId},
                       {QStringLiteral("targetName"), targetName},
                       {QStringLiteral("targetKind"), targetKind},
                       {QStringLiteral("segmentIndex"), segmentIndex},
                       {QStringLiteral("type"), pathSegmentTypeName(type)},
                       {QStringLiteral("coordinateFrame"), coordinateFrame},
                       {QStringLiteral("points"), pointList(points)},
                       {QStringLiteral("normals"), pointList(normals)},
                       {QStringLiteral("tangents"), pointList(tangents)},
                       {QStringLiteral("localX"), pointList(localX)},
                       {QStringLiteral("localY"), pointList(localY)},
                       {QStringLiteral("processRef"), processRef},
                       {QStringLiteral("version"), version},
                       {QStringLiteral("passIndex"), passIndex},
                       {QStringLiteral("passOffsetMm"), passOffsetMm},
                       {QStringLiteral("directionReversed"), directionReversed},
                       {QStringLiteral("needsObstacleAvoidance"), needsObstacleAvoidance},
                       {QStringLiteral("hasProblem"), hasProblem},
                       {QStringLiteral("issue"), issue},
                       {QStringLiteral("violationRanges"), rangeList(violationRanges)},
                       {QStringLiteral("lengthMm"), lengthMm},
                       {QStringLiteral("maxSurfaceDeviationMm"), maxSurfaceDeviationMm}};
}

bool GrindingPathSegment::fromVariant(const QVariantMap &value, GrindingPathSegment &segment,
                                      QString &error)
{
    GrindingPathSegment parsed;
    parsed.batchDigest = value.value(QStringLiteral("batchDigest")).toString();
    parsed.targetId = value.value(QStringLiteral("targetId")).toString();
    parsed.targetName = value.value(QStringLiteral("targetName")).toString();
    parsed.targetKind = value.value(QStringLiteral("targetKind")).toString();
    if (!readInt(value, QStringLiteral("segmentIndex"), parsed.segmentIndex))
    { error = QStringLiteral("段号缺失"); return false; }
    if (!pathSegmentTypeFromName(value.value(QStringLiteral("type")).toString(), parsed.type))
    { error = QStringLiteral("段类型非法"); return false; }
    parsed.coordinateFrame = value.value(QStringLiteral("coordinateFrame")).toString();
    if (!readPointList(value.value(QStringLiteral("points")), parsed.points,
                       size_t(kMaxPathPointsPerSegment), error)) return false;
    if (!readPointList(value.value(QStringLiteral("normals")), parsed.normals,
                       size_t(kMaxPathPointsPerSegment), error)) return false;
    if (!readPointList(value.value(QStringLiteral("tangents")), parsed.tangents,
                       size_t(kMaxPathPointsPerSegment), error)) return false;
    if (!readPointList(value.value(QStringLiteral("localX")), parsed.localX,
                       size_t(kMaxPathPointsPerSegment), error)) return false;
    if (!readPointList(value.value(QStringLiteral("localY")), parsed.localY,
                       size_t(kMaxPathPointsPerSegment), error)) return false;
    parsed.processRef = value.value(QStringLiteral("processRef")).toString();
    parsed.version = value.value(QStringLiteral("version")).toString();
    if (!readInt(value, QStringLiteral("passIndex"), parsed.passIndex)) parsed.passIndex = 1;
    if (!readDouble(value, QStringLiteral("passOffsetMm"), parsed.passOffsetMm)) parsed.passOffsetMm = 0.0;
    readBool(value, QStringLiteral("directionReversed"), parsed.directionReversed);
    readBool(value, QStringLiteral("needsObstacleAvoidance"), parsed.needsObstacleAvoidance);
    readBool(value, QStringLiteral("hasProblem"), parsed.hasProblem);
    parsed.issue = value.value(QStringLiteral("issue")).toString();
    if (parsed.issue.size() > 512) { error = QStringLiteral("路径段问题说明过长"); return false; }
    if (!readRangeList(value.value(QStringLiteral("violationRanges")), parsed.violationRanges,
                       int(parsed.points.size()), error)) return false;
    if (!readDouble(value, QStringLiteral("lengthMm"), parsed.lengthMm) ||
        !readDouble(value, QStringLiteral("maxSurfaceDeviationMm"), parsed.maxSurfaceDeviationMm))
    {
        error = QStringLiteral("路段长度/偏差缺失或非法");
        return false;
    }
    if (!parsed.validate(error)) return false;
    segment = parsed;
    return true;
}

QVariantMap PathBoundaryLoop::toVariant() const
{
    return QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("targetId"), targetId},
                       {QStringLiteral("kind"), kind}, {QStringLiteral("closed"), closed},
                       {QStringLiteral("points"), pointList(points)},
                       {QStringLiteral("signedAreaMm2"), signedAreaMm2}};
}

bool PathBoundaryLoop::fromVariant(const QVariantMap &value, PathBoundaryLoop &loop, QString &error)
{
    PathBoundaryLoop parsed;
    parsed.id = value.value(QStringLiteral("id")).toString();
    parsed.targetId = value.value(QStringLiteral("targetId")).toString();
    parsed.kind = value.value(QStringLiteral("kind"), QStringLiteral("outer")).toString();
    if (parsed.kind != QStringLiteral("outer") && parsed.kind != QStringLiteral("hole") &&
        parsed.kind != QStringLiteral("island"))
    { error = QStringLiteral("边界环类型非法"); return false; }
    readBool(value, QStringLiteral("closed"), parsed.closed);
    if (!readPointList(value.value(QStringLiteral("points")), parsed.points, kMaxPathPointsPerSegment, error))
        return false;
    if (!parsed.closed || parsed.points.size() < 3)
    { error = QStringLiteral("边界环未闭合或点数不足"); return false; }
    if (!readDouble(value, QStringLiteral("signedAreaMm2"), parsed.signedAreaMm2) ||
        !finiteNumber(parsed.signedAreaMm2))
    { error = QStringLiteral("边界带有向面积非法"); return false; }
    loop = parsed;
    return true;
}

QVariantMap PathProblem::toVariant() const
{
    return QVariantMap{{QStringLiteral("code"), code}, {QStringLiteral("targetId"), targetId},
                       {QStringLiteral("segmentType"), segmentType},
                       {QStringLiteral("segmentIndex"), segmentIndex},
                       {QStringLiteral("pointIndex"), pointIndex},
                       {QStringLiteral("position"), QVariantList{position[0], position[1], position[2]}},
                       {QStringLiteral("message"), message}};
}

bool PathProblem::fromVariant(const QVariantMap &value, PathProblem &problem, QString &error)
{
    PathProblem parsed;
    parsed.code = value.value(QStringLiteral("code")).toString();
    parsed.targetId = value.value(QStringLiteral("targetId")).toString();
    parsed.segmentType = value.value(QStringLiteral("segmentType")).toString();
    if (parsed.code.isEmpty() || parsed.code.size() > 128 ||
        parsed.message.size() > 512 || parsed.segmentType.size() > 32)
    { error = QStringLiteral("路径问题字段缺失或超长"); return false; }
    parsed.segmentIndex = value.value(QStringLiteral("segmentIndex"), -1).toInt();
    parsed.pointIndex = value.value(QStringLiteral("pointIndex"), -1).toInt();
    const QVariantList pos = value.value(QStringLiteral("position")).toList();
    if (pos.size() != 3) { error = QStringLiteral("路径问题位置格式非法"); return false; }
    bool okX = false, okY = false, okZ = false;
    const double x = pos[0].toDouble(&okX), y = pos[1].toDouble(&okY), z = pos[2].toDouble(&okZ);
    if (!okX || !okY || !okZ || !finiteNumber(x) || !finiteNumber(y) || !finiteNumber(z))
    { error = QStringLiteral("路径问题位置包含非有限值"); return false; }
    parsed.position = {{x, y, z}};
    parsed.message = value.value(QStringLiteral("message")).toString();
    problem = parsed;
    return true;
}

QVariantMap GrindingPathMetrics::toVariant() const
{
    return QVariantMap{{QStringLiteral("totalPoints"), totalPoints},
                       {QStringLiteral("contactSegments"), contactSegments},
                       {QStringLiteral("transitionSegments"), transitionSegments},
                       {QStringLiteral("contactLengthMm"), contactLengthMm},
                       {QStringLiteral("airLengthMm"), airLengthMm},
                       {QStringLiteral("totalLengthMm"), totalLengthMm},
                       {QStringLiteral("coverageKnown"), coverageKnown},
                       {QStringLiteral("coverage"), coverage},
                       {QStringLiteral("faceCoverageKnown"), faceCoverageKnown},
                       {QStringLiteral("faceCoverage"), faceCoverage},
                       {QStringLiteral("coveredAreaMm2"), coveredAreaMm2},
                       {QStringLiteral("targetAreaMm2"), targetAreaMm2},
                       {QStringLiteral("lineCoverageKnown"), lineCoverageKnown},
                       {QStringLiteral("lineCoverage"), lineCoverage},
                       {QStringLiteral("coveredLengthMm"), coveredLengthMm},
                       {QStringLiteral("targetLengthMm"), targetLengthMm},
                       {QStringLiteral("nominalSpacingMm"), nominalSpacingMm},
                       {QStringLiteral("edgeResidualWidthMm"), edgeResidualWidthMm},
                       {QStringLiteral("timeKnown"), timeKnown},
                       {QStringLiteral("estimatedTimeSec"), estimatedTimeSec},
                       {QStringLiteral("maxSurfaceDeviationMm"), maxSurfaceDeviationMm},
                       {QStringLiteral("problemCount"), problemCount}};
}

bool GrindingPathMetrics::fromVariant(const QVariantMap &value, GrindingPathMetrics &metrics, QString &error)
{
    GrindingPathMetrics parsed;
    const auto readD = [&](const QString &key, double &out, double minV, double maxV) {
        if (!readDouble(value, key, out) || out < minV || out > maxV)
        { error = QStringLiteral("路径指标 %1 缺失或越界").arg(key); return false; }
        return true;
    };
    const auto readI = [&](const QString &key, int &out, int minV, int maxV) {
        if (!readInt(value, key, out) || out < minV || out > maxV)
        { error = QStringLiteral("路径指标 %1 缺失或越界").arg(key); return false; }
        return true;
    };
    readBool(value, QStringLiteral("coverageKnown"), parsed.coverageKnown);
    readBool(value, QStringLiteral("faceCoverageKnown"), parsed.faceCoverageKnown);
    readBool(value, QStringLiteral("lineCoverageKnown"), parsed.lineCoverageKnown);
    readBool(value, QStringLiteral("timeKnown"), parsed.timeKnown);
    if (!readI(QStringLiteral("totalPoints"), parsed.totalPoints, 0, kMaxPathTotalPoints) ||
        !readI(QStringLiteral("contactSegments"), parsed.contactSegments, 0, kMaxPathSegments) ||
        !readI(QStringLiteral("transitionSegments"), parsed.transitionSegments, 0, kMaxPathSegments) ||
        !readI(QStringLiteral("problemCount"), parsed.problemCount, 0, 100000) ||
        !readD(QStringLiteral("contactLengthMm"), parsed.contactLengthMm, 0.0, 1e9) ||
        !readD(QStringLiteral("airLengthMm"), parsed.airLengthMm, 0.0, 1e9) ||
        !readD(QStringLiteral("totalLengthMm"), parsed.totalLengthMm, 0.0, 1e9) ||
        !readD(QStringLiteral("coverage"), parsed.coverage, -1.0, 1.0) ||
        !readD(QStringLiteral("faceCoverage"), parsed.faceCoverage, -1.0, 1.0) ||
        !readD(QStringLiteral("coveredAreaMm2"), parsed.coveredAreaMm2, -1.0, 1e15) ||
        !readD(QStringLiteral("targetAreaMm2"), parsed.targetAreaMm2, -1.0, 1e15) ||
        !readD(QStringLiteral("lineCoverage"), parsed.lineCoverage, -1.0, 1.0) ||
        !readD(QStringLiteral("coveredLengthMm"), parsed.coveredLengthMm, -1.0, 1e12) ||
        !readD(QStringLiteral("targetLengthMm"), parsed.targetLengthMm, -1.0, 1e12) ||
        !readD(QStringLiteral("nominalSpacingMm"), parsed.nominalSpacingMm, 0.0, 1000.0) ||
        !readD(QStringLiteral("edgeResidualWidthMm"), parsed.edgeResidualWidthMm, -1.0, 1000.0) ||
        !readD(QStringLiteral("estimatedTimeSec"), parsed.estimatedTimeSec, -1.0, 1e12) ||
        !readD(QStringLiteral("maxSurfaceDeviationMm"), parsed.maxSurfaceDeviationMm, 0.0, 1e7))
        return false;
    if (!parsed.timeKnown && parsed.estimatedTimeSec >= 0.0)
    { error = QStringLiteral("未定时不得给出固定工时"); return false; }
    metrics = parsed;
    return true;
}

QString grindingTargetBundleDigest(const ConfirmedTargetBundle &bundle)
{
    const QByteArray data = QJsonDocument::fromVariant(bundle.toVariant()).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

QVariantList reviewTargetBatchForPathPlanning(const ConfirmedTargetBundle &bundle)
{
    QVariantList issues;
    QString error;
    if (bundle.targets.empty())
        issues.push_back(issue(QStringLiteral("targets"), QStringLiteral("BATCH_EMPTY"),
                               QStringLiteral("确认批次为空，不能生成工艺路径")));
    if (!bundle.validate(error))
        issues.push_back(issue(QStringLiteral("bundle"), QStringLiteral("BATCH_INVALID"), error));
    if (bundle.mode == QStringLiteral("demo") || bundle.mode.contains(QStringLiteral("synthetic"), Qt::CaseInsensitive))
        issues.push_back(issue(QStringLiteral("mode"), QStringLiteral("BATCH_DEMO_MODE"),
                               QStringLiteral("演示/合成批次不得混入工艺路径交接")));
    if (bundle.hardwareValidated)
        issues.push_back(issue(QStringLiteral("hardwareValidated"), QStringLiteral("BATCH_HARDWARE_CLAIM"),
                               QStringLiteral("离线路径规划不得接受 hardwareValidated=true 的批次")));
    for (const auto &target : bundle.targets)
    {
        const QString prefix = target.name.isEmpty() ? target.id : target.name;
        if (!target.enabled)
            issues.push_back(issue(prefix, QStringLiteral("TARGET_DISABLED"),
                                   QStringLiteral("批次包含未启用目标：%1").arg(prefix)));
        QString targetError;
        if (!target.validate(targetError))
            issues.push_back(issue(prefix, QStringLiteral("TARGET_INVALID"),
                                   QStringLiteral("目标无效：%1").arg(targetError)));
        if (target.state != GrindingTargetState::Confirmed)
            issues.push_back(issue(prefix, QStringLiteral("TARGET_NOT_CONFIRMED"),
                                   QStringLiteral("目标未确认：%1").arg(prefix)));
        const QString src = target.source.trimmed().toLower();
        if (src.contains(QStringLiteral("demo")) || src.contains(QStringLiteral("synthetic")) ||
            src.contains(QStringLiteral("sim")))
            issues.push_back(issue(prefix, QStringLiteral("TARGET_DEMO_DATA"),
                                   QStringLiteral("独立演示数据不得混入：%1").arg(prefix)));
        if (target.source == QStringLiteral("auto"))
        {
            const auto it = std::find_if(bundle.targets.begin(), bundle.targets.end(),
                                         [&](const GrindingTarget &) { return false; });
            Q_UNUSED(it)
            if (target.candidateId.trimmed().isEmpty())
                issues.push_back(issue(prefix, QStringLiteral("TARGET_CANDIDATE_UNREVIEWED"),
                                       QStringLiteral("自动候选缺少审核来源标识：%1").arg(prefix)));
            if (!target.quality.checked || !target.quality.passed)
                issues.push_back(issue(prefix, QStringLiteral("TARGET_CANDIDATE_UNREVIEWED"),
                                       QStringLiteral("自动候选未通过质量/审核：%1").arg(prefix)));
        }
        if (target.kind == GrindingTargetKind::Face && target.pointIndices.empty())
            issues.push_back(issue(prefix, QStringLiteral("TARGET_GEOMETRY_EMPTY"),
                                   QStringLiteral("面目标缺少支持点：%1").arg(prefix)));
        if (target.kind == GrindingTargetKind::Line)
        {
            if (target.belongsToFaceId.trimmed().isEmpty())
                issues.push_back(issue(prefix, QStringLiteral("TARGET_LINE_FACE_MISSING"),
                                       QStringLiteral("线目标缺少所属面：%1").arg(prefix)));
            if (!target.quality.checked || !target.quality.passed)
                issues.push_back(issue(prefix, QStringLiteral("TARGET_LINE_UNVALIDATED"),
                                       QStringLiteral("线目标整段贴面校验未通过：%1").arg(prefix)));
            else if (!target.bandChecked || !target.bandPassed || target.widthMm < 0.0)
                issues.push_back(issue(prefix, QStringLiteral("TARGET_LINE_BAND_INVALID"),
                                       QStringLiteral("线目标线宽/带宽校验未通过：%1").arg(prefix)));
            if (target.sampledPoints.empty() && target.controlPoints.size() < 2)
                issues.push_back(issue(prefix, QStringLiteral("TARGET_GEOMETRY_EMPTY"),
                                       QStringLiteral("线目标缺少采样/控制点：%1").arg(prefix)));
        }
        if (!(target.context.pose == bundle.context.pose) ||
            target.context.sourceFrame != bundle.context.sourceFrame ||
            target.context.targetFrame != bundle.context.targetFrame ||
            target.context.sourceUnit != bundle.context.sourceUnit ||
            (!target.context.geometryDigest.isEmpty() &&
             target.context.geometryDigest != bundle.context.geometryDigest))
            issues.push_back(issue(prefix, QStringLiteral("TARGET_CONTEXT_MISMATCH"),
                                   QStringLiteral("目标坐标系/版本与批次不一致：%1").arg(prefix)));
    }
    return issues;
}

bool GrindingPathPlan::validate(QString &error, bool requireHandoff) const
{
    if (schemaVersion != kGrindingPathSchemaVersion)
    { error = QStringLiteral("路径结果 schema 版本不支持"); return false; }
    if (algorithmVersion.isEmpty() || mode.isEmpty() || status.isEmpty() || processRef.isEmpty())
    { error = QStringLiteral("路径结果缺少算法/模式/状态/工艺引用"); return false; }
    if (hardwareValidated)
    { error = QStringLiteral("离线路径结果不得声明硬件验收"); return false; }
    if (batchDigest.isEmpty() || !context.validate(error))
    {
        if (!batchDigest.isEmpty()) error = QStringLiteral("路径结果上下文非法");
        else error = QStringLiteral("路径结果缺少批次摘要");
        return false;
    }
    if (!tool.validate(nullptr))
    { error = QStringLiteral("路径结果工具参数非法"); return false; }
    QString field, tError;
    if (!transition.validate(field, tError))
    { error = tError; return false; }
    if (!finiteNumber(elapsedMs) || elapsedMs < 0.0 || totalChecks < 0)
    { error = QStringLiteral("路径结果耗时/预算计数非法"); return false; }
    if (segments.size() > size_t(kMaxPathSegments) || problems.size() > 100000 || boundaries.size() > 10000)
    { error = QStringLiteral("路径结果段/问题/边界数量超过上限"); return false; }
    if (!ok && error.isEmpty())
    { error = QStringLiteral("失败路径结果缺少原因"); return false; }
    if (ok && segments.empty())
    { error = QStringLiteral("成功路径结果没有路径段"); return false; }
    int totalPoints = 0;
    for (const auto &segment : segments)
    {
        if (!segment.validate(error)) return false;
        if (segment.batchDigest != batchDigest)
        { error = QStringLiteral("路径段批次摘要与结果不一致"); return false; }
        if (segment.processRef != processRef)
        { error = QStringLiteral("路径段工艺引用与结果不一致"); return false; }
        totalPoints += int(segment.points.size());
        if (totalPoints > kMaxPathTotalPoints)
        { error = QStringLiteral("路径结果总点数超过上限"); return false; }
    }
    for (const auto &problem : problems)
        if (problem.code.isEmpty() || problem.message.isEmpty())
        { error = QStringLiteral("路径问题记录不完整"); return false; }
    if (!metrics.fromVariant(metrics.toVariant(), const_cast<GrindingPathMetrics &>(metrics), error))
        return false;
    if (requireHandoff)
    {
        if (!ok || !handoffAllowed || restoredForPreviewOnly || segments.empty())
        { error = QStringLiteral("路径结果不可交接（未通过校验、存在阻断问题或仅离线预览）"); return false; }
        if (!problems.empty())
        { error = QStringLiteral("路径结果存在未解决问题，禁止交接"); return false; }
    }
    return true;
}

QVariantMap GrindingPathPlan::toVariant() const
{
    QVariantList segs, probs, loops;
    for (const auto &s : segments) segs.push_back(s.toVariant());
    for (const auto &p : problems) probs.push_back(p.toVariant());
    for (const auto &l : boundaries) loops.push_back(l.toVariant());
    return QVariantMap{{QStringLiteral("schemaVersion"), schemaVersion},
                       {QStringLiteral("algorithmVersion"), algorithmVersion},
                       {QStringLiteral("mode"), mode},
                       {QStringLiteral("hardwareValidated"), hardwareValidated},
                       {QStringLiteral("ok"), ok},
                       {QStringLiteral("handoffAllowed"), handoffAllowed},
                       {QStringLiteral("restoredForPreviewOnly"), restoredForPreviewOnly},
                       {QStringLiteral("status"), status},
                       {QStringLiteral("error"), error},
                       {QStringLiteral("batchDigest"), batchDigest},
                       {QStringLiteral("context"), context.toVariant()},
                       {QStringLiteral("selectionRevision"), QVariant::fromValue<qulonglong>(selectionRevision)},
                       {QStringLiteral("createdAt"), createdAt},
                       {QStringLiteral("tool"), tool.toVariant()},
                       {QStringLiteral("transition"), transition.toVariant()},
                       {QStringLiteral("processRef"), processRef},
                       {QStringLiteral("segments"), segs},
                       {QStringLiteral("problems"), probs},
                       {QStringLiteral("boundaries"), loops},
                       {QStringLiteral("metrics"), metrics.toVariant()},
                       {QStringLiteral("summary"), summary},
                       {QStringLiteral("totalChecks"), totalChecks},
                       {QStringLiteral("elapsedMs"), elapsedMs}};
}

bool GrindingPathPlan::fromVariant(const QVariantMap &value, GrindingPathPlan &plan, QString &error)
{
    GrindingPathPlan parsed;
    if (!readInt(value, QStringLiteral("schemaVersion"), parsed.schemaVersion) ||
        parsed.schemaVersion != kGrindingPathSchemaVersion)
    { error = QStringLiteral("路径结果 schema 版本缺失或不支持"); return false; }
    parsed.algorithmVersion = value.value(QStringLiteral("algorithmVersion")).toString();
    parsed.mode = value.value(QStringLiteral("mode"), QStringLiteral("offline")).toString();
    readBool(value, QStringLiteral("hardwareValidated"), parsed.hardwareValidated);
    readBool(value, QStringLiteral("ok"), parsed.ok);
    readBool(value, QStringLiteral("handoffAllowed"), parsed.handoffAllowed);
    readBool(value, QStringLiteral("restoredForPreviewOnly"), parsed.restoredForPreviewOnly);
    parsed.status = value.value(QStringLiteral("status")).toString();
    parsed.error = value.value(QStringLiteral("error")).toString();
    parsed.batchDigest = value.value(QStringLiteral("batchDigest")).toString();
    if (parsed.error.size() > 1024 || parsed.summary.size() > 1024)
    { error = QStringLiteral("路径结果文本字段超长"); return false; }
    QString ctxError;
    if (!GeometryContext::fromVariant(value.value(QStringLiteral("context")).toMap(), parsed.context, ctxError))
    { error = ctxError; return false; }
    bool okRev = false;
    parsed.selectionRevision = value.value(QStringLiteral("selectionRevision")).toULongLong(&okRev);
    if (!okRev) { error = QStringLiteral("路径结果选择版本缺失"); return false; }
    parsed.createdAt = value.value(QStringLiteral("createdAt")).toString();
    if (!PathToolParameters::fromVariant(value.value(QStringLiteral("tool")).toMap(), parsed.tool, nullptr))
    { error = QStringLiteral("路径结果工具参数非法"); return false; }
    if (!PathTransitionParameters::fromVariant(value.value(QStringLiteral("transition")).toMap(),
                                               parsed.transition, error)) return false;
    parsed.processRef = value.value(QStringLiteral("processRef")).toString();
    const QVariantList segs = value.value(QStringLiteral("segments")).toList();
    if (segs.size() > kMaxPathSegments) { error = QStringLiteral("路径段数量超过上限"); return false; }
    for (const QVariant &v : segs)
    {
        GrindingPathSegment seg;
        if (!GrindingPathSegment::fromVariant(v.toMap(), seg, error)) return false;
        parsed.segments.push_back(std::move(seg));
    }
    const QVariantList probs = value.value(QStringLiteral("problems")).toList();
    if (probs.size() > 100000) { error = QStringLiteral("路径问题数量超过上限"); return false; }
    for (const QVariant &v : probs)
    {
        PathProblem prob;
        if (!PathProblem::fromVariant(v.toMap(), prob, error)) return false;
        parsed.problems.push_back(std::move(prob));
    }
    const QVariantList loops = value.value(QStringLiteral("boundaries")).toList();
    if (loops.size() > 10000) { error = QStringLiteral("路径边界数量超过上限"); return false; }
    for (const QVariant &v : loops)
    {
        PathBoundaryLoop loop;
        if (!PathBoundaryLoop::fromVariant(v.toMap(), loop, error)) return false;
        parsed.boundaries.push_back(std::move(loop));
    }
    if (!GrindingPathMetrics::fromVariant(value.value(QStringLiteral("metrics")).toMap(), parsed.metrics, error))
        return false;
    parsed.summary = value.value(QStringLiteral("summary")).toString();
    if (!readInt(value, QStringLiteral("totalChecks"), parsed.totalChecks) || parsed.totalChecks < 0 ||
        !readDouble(value, QStringLiteral("elapsedMs"), parsed.elapsedMs) || parsed.elapsedMs < 0.0)
    { error = QStringLiteral("路径结果耗时/预算计数非法"); return false; }
    if (!parsed.validate(error, false)) return false;
    plan = std::move(parsed);
    return true;
}

QVariantMap PathOrderSuggestion::toVariant() const
{
    return QVariantMap{{QStringLiteral("ok"), ok}, {QStringLiteral("error"), error},
                       {QStringLiteral("originalOrder"), originalOrder},
                       {QStringLiteral("suggestedOrder"), suggestedOrder},
                       {QStringLiteral("lockedTargets"), lockedTargets},
                       {QStringLiteral("originalTransitionMm"), originalTransitionMm},
                       {QStringLiteral("suggestedTransitionMm"), suggestedTransitionMm},
                       {QStringLiteral("savingMm"), savingMm},
                       {QStringLiteral("changed"), changed}};
}

// ── 重采样与局部姿态参考 ───────────────────────────────────────────────────

bool resampleGrindingPolyline(const std::vector<Vec3> &input, bool closed, double stepMm,
                              std::vector<Vec3> &output, QString &error)
{
    output.clear();
    if (!finiteNumber(stepMm) || stepMm <= 0.0)
    { error = QStringLiteral("重采样步长必须为正有限值"); return false; }
    std::vector<Vec3> pts;
    for (const auto &p : input)
    {
        if (!finite3(p)) { error = QStringLiteral("线采样点包含非有限值"); return false; }
        if (!pts.empty() && dist3(pts.back(), p) < 1e-12) continue;
        pts.push_back(p);
    }
    if (closed && pts.size() > 1 && dist3(pts.front(), pts.back()) < 1e-12) pts.pop_back();
    const size_t minPts = closed ? 3u : 2u;
    if (pts.size() < minPts)
    {
        error = closed ? QStringLiteral("闭合线至少需要三个不同点")
                       : QStringLiteral("开放线至少需要两个不同点");
        return false;
    }
    std::vector<Vec3> extended = pts;
    if (closed) extended.push_back(pts.front());
    std::vector<double> cum(extended.size(), 0.0);
    for (size_t i = 1; i < extended.size(); ++i)
    {
        const double d = dist3(extended[i], extended[i - 1]);
        if (!finiteNumber(d) || d < 1e-12)
        { error = QStringLiteral("线包含零长段"); return false; }
        cum[i] = cum[i - 1] + d;
    }
    const double total = cum.back();
    if (!(total > 0.0)) { error = QStringLiteral("线长度无效"); return false; }
    const auto pointAt = [&](double s) {
        s = std::max(0.0, std::min(total, s));
        auto it = std::upper_bound(cum.begin(), cum.end(), s);
        size_t idx = it == cum.begin() ? 0 : size_t(it - cum.begin() - 1);
        if (idx + 1 >= cum.size()) idx = cum.size() - 2;
        const double segLen = cum[idx + 1] - cum[idx];
        const double t = segLen > 0.0 ? (s - cum[idx]) / segLen : 0.0;
        return add3(extended[idx], mul3(sub3(extended[idx + 1], extended[idx]), t));
    };
    if (!closed)
    {
        output.push_back(extended.front());
        const int steps = int(std::floor((total - 1e-9) / stepMm));
        for (int k = 1; k <= steps; ++k)
        {
            const double s = k * stepMm;
            if (s >= total - 1e-9) break;
            output.push_back(pointAt(s));
        }
        if (dist3(output.back(), extended.back()) > 1e-9)
            output.push_back(extended.back());
    }
    else
    {
        const int count = std::max(3, int(std::ceil(total / stepMm - 1e-9)));
        const double step = total / count;
        for (int k = 0; k < count; ++k)
            output.push_back(pointAt(k * step));
        // 接缝连续：末点到首点的距离等于采样间距，且无重复首点/零长段。
        if (output.size() < 3) { error = QStringLiteral("闭合线重采样点数不足"); return false; }
    }
    for (size_t i = 0; i + 1 < output.size(); ++i)
        if (dist3(output[i], output[i + 1]) < 1e-12)
        { error = QStringLiteral("重采样产生零长段"); return false; }
    if (closed && dist3(output.back(), output.front()) < 1e-12)
    { error = QStringLiteral("闭合线接缝重复"); return false; }
    return true;
}

bool buildPathLocalFrame(const Vec3 &normal, const Vec3 &forward, Vec3 &xAxis, Vec3 &yAxis,
                         Vec3 &zAxis, QString &error)
{
    zAxis = normal;
    if (!normalize3(zAxis))
    { error = QStringLiteral("法向为零或包含非有限值"); return false; }
    Vec3 x = sub3(forward, mul3(zAxis, dot3(forward, zAxis)));
    if (!normalize3(x))
    { error = QStringLiteral("前进方向退化（与法向平行或为零），无法构造局部参考系"); return false; }
    Vec3 y = cross3(zAxis, x);
    if (!normalize3(y) || dot3(cross3(x, y), zAxis) < 0.9)
    { error = QStringLiteral("局部参考系正交化失败"); return false; }
    xAxis = x;
    yAxis = y;
    return true;
}

std::vector<PathBoundaryLoop> extractFaceBoundaryLoops(
    const BackendPointCloud &cloud, const GrindingTarget &target, double cellMm,
    std::vector<PathProblem> *problems, qint64 maxChecks,
    const std::shared_ptr<std::atomic_bool> &cancel, int *checksUsed)
{
    qint64 checks = 0;
    const DomainGrid grid = buildFaceDomain(cloud, target, target.context, cellMm, false, Vec3{{1, 0, 0}},
                                            maxChecks, cancel, checks, problems);
    if (checksUsed) *checksUsed = int(std::min<qint64>(checks, std::numeric_limits<int>::max()));
    if (!grid.ok)
    {
        if (problems && !grid.error.isEmpty() &&
            std::none_of(problems->begin(), problems->end(),
                         [](const PathProblem &p) { return p.code == QStringLiteral("BOUNDARY_GAP"); }))
        {
            problems->push_back(makeProblem(grid.cancelled ? QStringLiteral("CANCELLED")
                                                           : (grid.budgetExceeded ? QStringLiteral("BUDGET_EXCEEDED")
                                                                                  : QStringLiteral("BOUNDARY_INVALID")),
                                            target.id, grid.origin, grid.error));
        }
        return {};
    }
    return grid.loops;
}

// ── 曲面校验、指标与路径生成 ───────────────────────────────────────────────

namespace {

struct FaceRuntime {
    QString targetId;
    DomainGrid domain;
};

struct LineRuntime {
    QString targetId;
    std::vector<Vec3> basePoints;
    double baseLengthMm = 0.0;
    bool closed = false;
};

struct TargetGroupRuntime {
    QString targetId;
    QString targetName;
    QString targetKind;
    std::vector<GrindingPathSegment> segments;
    bool hasContact = false;
    Vec3 firstPoint{{0, 0, 0}}, lastPoint{{0, 0, 0}};
    Vec3 firstNormal{{0, 0, 1}}, lastNormal{{0, 0, 1}};
};

struct PlannerContext {
    const ConfirmedTargetBundle *bundle = nullptr;
    const BackendPointCloud *cloud = nullptr;
    const PathPlanningRequest *request = nullptr;
    GrindingPathPlan *plan = nullptr;
    SurfaceIndex surface;
    qint64 checks = 0;
    QElapsedTimer timer;
    std::shared_ptr<std::atomic_bool> cancel;

    bool check(const std::function<bool()> &atInterval = {})
    {
        if ((checks & 1023) == 0)
        {
            if (cancel && cancel->load())
            {
                plan->status = QStringLiteral("CANCELLED");
                plan->error = QStringLiteral("路径规划已取消");
                return false;
            }
            if (checks > request->maxChecks)
            {
                plan->status = QStringLiteral("BUDGET_EXCEEDED");
                plan->error = QStringLiteral("路径规划工作量预算耗尽");
                return false;
            }
        }
        Q_UNUSED(atInterval)
        return true;
    }
};

GrindingPathSegment makeSegment(const QString &batchDigest, const QString &processRef,
                                const GrindingTarget &target, PathSegmentType type,
                                const std::vector<Vec3> &points, const std::vector<Vec3> &normals,
                                int passIndex = 1, double passOffsetMm = 0.0, bool reversed = false)
{
    GrindingPathSegment seg;
    seg.batchDigest = batchDigest;
    seg.targetId = target.id;
    seg.targetName = target.name;
    seg.targetKind = grindingTargetKindName(target.kind);
    seg.type = type;
    seg.coordinateFrame = QStringLiteral("workpiece");
    seg.points = points;
    seg.normals = normals;
    seg.processRef = processRef;
    seg.version = QStringLiteral("grinding-path-v1");
    seg.passIndex = passIndex;
    seg.passOffsetMm = passOffsetMm;
    seg.directionReversed = reversed;
    seg.lengthMm = polylineLength(points);
    seg.needsObstacleAvoidance = type == PathSegmentType::Transition;
    return seg;
}

bool finalizeContactTangentsAndFrames(GrindingPathSegment &segment, PathPlanningRequest &request,
                                      GrindingPathPlan &plan, PlannerContext &ctx)
{
    const size_t n = segment.points.size();
    if (n < 2) return false;
    segment.tangents.assign(n, Vec3{{1, 0, 0}});
    segment.localX.assign(n, Vec3{{1, 0, 0}});
    segment.localY.assign(n, Vec3{{0, 1, 0}});
    for (size_t i = 0; i < n; ++i)
    {
        const Vec3 prev = segment.points[i == 0 ? 0 : i - 1];
        const Vec3 next = segment.points[i + 1 == n ? n - 1 : i + 1];
        Vec3 forward = sub3(next, prev);
        if (!normalize3(forward))
        {
            ctx.plan->problems.push_back(makeProblem(QStringLiteral("TANGENT_DEGENERATE"), segment.targetId,
                                                     segment.points[i],
                                                     QStringLiteral("切向退化，无法建立局部姿态参考")));
            segment.hasProblem = true;
            return false;
        }
        Vec3 x, y, z;
        QString err;
        if (!buildPathLocalFrame(segment.normals[i], forward, x, y, z, err))
        {
            ctx.plan->problems.push_back(makeProblem(QStringLiteral("TANGENT_DEGENERATE"), segment.targetId,
                                                     segment.points[i], err));
            segment.hasProblem = true;
            return false;
        }
        segment.normals[i] = z;
        segment.tangents[i] = x;
        segment.localX[i] = x;
        segment.localY[i] = y;
    }
    segment.lengthMm = polylineLength(segment.points);
    Q_UNUSED(request)
    return true;
}

bool addTransitionSegment(TargetGroupRuntime &group, const GrindingTarget &target,
                          const QString &batchDigest, const QString &processRef,
                          const Vec3 &from, const Vec3 &to, const Vec3 &normalFrom, const Vec3 &normalTo,
                          bool needsObstacleAvoidance, const QString &issueText = QString())
{
    if (dist3(from, to) < 1e-9) return true;
    Vec3 tangent = sub3(to, from);
    normalize3(tangent);
    std::vector<Vec3> pts{from, to};
    std::vector<Vec3> norms{normalFrom, normalTo};
    GrindingPathSegment seg = makeSegment(batchDigest, processRef, target, PathSegmentType::Transition,
                                          pts, norms);
    seg.tangents = {tangent, tangent};
    seg.needsObstacleAvoidance = needsObstacleAvoidance;
    if (!issueText.isEmpty()) { seg.issue = issueText; seg.hasProblem = true; }
    seg.lengthMm = polylineLength(pts);
    group.segments.push_back(std::move(seg));
    return true;
}

bool addLineGroup(PlannerContext &ctx, const GrindingTarget &target, const GrindingTarget *faceTarget,
                  const QString &batchDigest, const QString &processRef, TargetGroupRuntime &group,
                  std::vector<FaceRuntime> &, std::vector<LineRuntime> &lineRuntimes)
{
    const PathPlanningRequest &req = *ctx.request;
    const BackendPointCloud &cloud = *ctx.cloud;
    const GeometryContext &context = ctx.bundle->context;
    if (!faceTarget)
    {
        ctx.plan->problems.push_back(makeProblem(QStringLiteral("LINE_FACE_MISSING"), target.id, Vec3{{0, 0, 0}},
                                                 QStringLiteral("线目标缺少所属面目标，拒绝该批")));
        return false;
    }
    // 所属面支持点（工件坐标）。
    std::vector<Vec3> facePoints;
    const size_t cloudPoints = cloud.xyz.size() / 3;
    for (int idx : faceTarget->pointIndices)
    {
        if (idx < 0 || size_t(idx) >= cloudPoints) continue;
        const Vec3 src{{double(cloud.xyz[size_t(idx) * 3]), double(cloud.xyz[size_t(idx) * 3 + 1]),
                        double(cloud.xyz[size_t(idx) * 3 + 2])}};
        if (!finite3(src)) continue;
        const Vec3 p = grindingTransformPoint(context, src);
        if (finite3(p)) facePoints.push_back(p);
    }
    if (facePoints.size() < 3)
    {
        ctx.plan->problems.push_back(makeProblem(QStringLiteral("LINE_FACE_INVALID"), target.id, Vec3{{0, 0, 0}},
                                                 QStringLiteral("所属面缺少有效支持点，拒绝该批")));
        return false;
    }
    // 基础线点（源坐标 -> 工件坐标）。
    std::vector<Vec3> base;
    std::vector<Vec3> sourcePts = target.sampledPoints.size() >= 2 ? target.sampledPoints : target.controlPoints;
    for (const auto &p : sourcePts)
    {
        if (!finite3(p)) continue;
        const Vec3 wp = grindingTransformPoint(context, p);
        if (finite3(wp)) base.push_back(wp);
    }
    if (target.reversed)
    {
        if (target.closed && !base.empty())
        {
            base.erase(base.begin());
            std::reverse(base.begin(), base.end());
        }
        else
            std::reverse(base.begin(), base.end());
    }
    std::vector<Vec3> baseResampled;
    QString resErr;
    if (!resampleGrindingPolyline(base, target.closed, req.lineResampleStepMm, baseResampled, resErr))
    {
        ctx.plan->problems.push_back(makeProblem(QStringLiteral("LINE_RESAMPLE_FAILED"), target.id,
                                                 base.empty() ? Vec3{{0, 0, 0}} : base.front(), resErr));
        return false;
    }
    LineRuntime lineRt;
    lineRt.targetId = target.id;
    lineRt.basePoints = baseResampled;
    double baseLen = 0.0;
    for (size_t i = 0; i + 1 < baseResampled.size(); ++i) baseLen += dist3(baseResampled[i], baseResampled[i + 1]);
    if (target.closed)
        baseLen += dist3(baseResampled.back(), baseResampled.front());
    lineRt.baseLengthMm = baseLen;
    lineRt.closed = target.closed;
    lineRuntimes.push_back(lineRt);

    Vec3 normal = target.normalSide;
    if (!normalize3(normal)) normal = {{0, 0, 1}};
    const double offsetSpacing = req.lineOffsetSpacingMm >= 0.0
        ? req.lineOffsetSpacingMm
        : (target.widthMm > 0.0 ? target.widthMm * (1.0 - req.tool.overlapRatio) : req.tool.spacingMm());
    if (!finiteNumber(offsetSpacing) || offsetSpacing <= 0.0)
    {
        ctx.plan->problems.push_back(makeProblem(QStringLiteral("PATH_PARAM_OFFSET_SPACING"), target.id,
                                                 baseResampled.front(), QStringLiteral("线偏置道距非法")));
        return false;
    }
    const int passes = target.passes;
    for (int pass = 0; pass < passes; ++pass)
    {
        const double desiredOffset = target.offsetMm + pass * offsetSpacing;
        std::vector<Vec3> passPoints;
        passPoints.reserve(baseResampled.size());
        double actualOffsetSum = 0.0;
        int actualOffsetCount = 0;
        for (size_t i = 0; i < baseResampled.size(); ++i)
        {
            if (!ctx.check()) return false;
            const Vec3 prev = baseResampled[target.closed ? (i + baseResampled.size() - 1) % baseResampled.size()
                                                          : (i == 0 ? 0 : i - 1)];
            const Vec3 next = baseResampled[target.closed ? (i + 1) % baseResampled.size()
                                                          : (i + 1 == baseResampled.size() ? i : i + 1)];
            Vec3 tangent = sub3(next, prev);
            if (!normalize3(tangent)) tangent = {{1, 0, 0}};
            Vec3 lateral = cross3(normal, tangent);
            if (!normalize3(lateral)) lateral = {{0, 1, 0}};
            Vec3 desired = add3(baseResampled[i], mul3(lateral, desiredOffset));
            Vec3 chosen = desired;
            double actualOffset = desiredOffset;
            if (std::abs(desiredOffset) > 1e-9)
            {
                double bestDist = std::numeric_limits<double>::infinity();
                Vec3 bestPoint{{0, 0, 0}};
                for (const auto &fp : facePoints)
                {
                    if (!ctx.check()) return false;
                    ++ctx.checks;
                    const double d = dist3(desired, fp);
                    if (d < bestDist) { bestDist = d; bestPoint = fp; }
                }
                if (bestDist <= req.snapToleranceMm)
                {
                    chosen = bestPoint;
                    actualOffset = dot3(sub3(chosen, baseResampled[i]), lateral);
                    if (std::abs(actualOffset - desiredOffset) > req.snapToleranceMm)
                    {
                        ctx.plan->problems.push_back(makeProblem(
                            QStringLiteral("OFFSET_OUTSIDE_FACE"), target.id, desired,
                            QStringLiteral("偏置第 %1 道越出所属面（期望偏移 %2 mm，实际 %3 mm）")
                                .arg(pass + 1).arg(desiredOffset, 0, 'f', 2).arg(actualOffset, 0, 'f', 2)));
                        return false;
                    }
                }
                else
                {
                    ctx.plan->problems.push_back(makeProblem(
                        QStringLiteral("OFFSET_OUTSIDE_FACE"), target.id, desired,
                        QStringLiteral("偏置第 %1 道越出所属面或表面支持不足（偏移 %2 mm）")
                            .arg(pass + 1).arg(desiredOffset, 0, 'f', 2)));
                    return false;
                }
            }
            passPoints.push_back(chosen);
            actualOffsetSum += actualOffset;
            ++actualOffsetCount;
        }
        // 退化/自交检测（投影到所属面局部平面）。
        for (size_t i = 0; i + 1 < passPoints.size(); ++i)
        {
            if (dist3(passPoints[i], passPoints[i + 1]) < 1e-6)
            {
                ctx.plan->problems.push_back(makeProblem(
                    QStringLiteral("OFFSET_SELF_INTERSECTION"), target.id, passPoints[i],
                    QStringLiteral("偏置第 %1 道线退化/自交（相邻采样重合）").arg(pass + 1)));
                return false;
            }
        }
        if (target.closed && passPoints.size() >= 2 &&
            dist3(passPoints.back(), passPoints.front()) < 1e-6)
        {
            ctx.plan->problems.push_back(makeProblem(
                QStringLiteral("OFFSET_SELF_INTERSECTION"), target.id, passPoints.front(),
                QStringLiteral("偏置第 %1 道闭合线接缝退化/自交").arg(pass + 1)));
            return false;
        }
        const PlaneFit facePlane = fitPlane(facePoints);
        if (facePlane.ok)
        {
            std::vector<Vec2> uv;
            uv.reserve(passPoints.size());
            Vec3 u = cross3(facePlane.normal, Vec3{{1, 0, 0}});
            if (!normalize3(u)) u = cross3(facePlane.normal, Vec3{{0, 1, 0}});
            normalize3(u);
            const Vec3 v = cross3(facePlane.normal, u);
            for (const auto &p : passPoints) uv.push_back(uvOfPoint(facePlane.origin, u, v, p));
            const size_t n = uv.size();
            const size_t segCount = target.closed ? n : (n >= 2 ? n - 1 : 0);
            for (size_t i = 0; i < segCount; ++i)
            {
                if (!ctx.check()) return false;
                const Vec2 a = uv[i], b = uv[(i + 1) % n];
                for (size_t j = i + 2; j < segCount; ++j)
                {
                    if (target.closed && i == 0 && j == segCount - 1) continue;
                    const Vec2 c = uv[j], d = uv[(j + 1) % n];
                    if (segmentsIntersect2(a, b, c, d))
                    {
                        ctx.plan->problems.push_back(makeProblem(
                            QStringLiteral("OFFSET_SELF_INTERSECTION"), target.id, passPoints[i],
                            QStringLiteral("偏置第 %1 道线自交且无法消解").arg(pass + 1)));
                        return false;
                    }
                    if (!ctx.check()) return false;
                    ++ctx.checks;
                }
            }
        }
        std::vector<Vec3> normals(passPoints.size(), normal);
        GrindingPathSegment seg = makeSegment(batchDigest, processRef, target, PathSegmentType::Contact,
                                              passPoints, normals, pass + 1,
                                              actualOffsetCount > 0 ? actualOffsetSum / actualOffsetCount : desiredOffset,
                                              target.reversed);
        group.segments.push_back(std::move(seg));
    }
    lineRuntimes.back().baseLengthMm = baseLen;
    return true;
}

bool addFaceGroup(PlannerContext &ctx, const GrindingTarget &target, const QString &batchDigest,
                  const QString &processRef, TargetGroupRuntime &group,
                  std::vector<FaceRuntime> &faceRuntimes)
{
    const PathPlanningRequest &req = *ctx.request;
    const BackendPointCloud &cloud = *ctx.cloud;
    const GeometryContext &context = ctx.bundle->context;
    DomainGrid domain = buildFaceDomain(cloud, target, context, req.boundaryCellMm,
                                        req.hasScanDirection, req.scanDirection,
                                        req.maxChecks, ctx.cancel, ctx.checks, &ctx.plan->problems);
    if (!domain.ok)
    {
        if (domain.cancelled) { ctx.plan->status = QStringLiteral("CANCELLED"); }
        else if (domain.budgetExceeded) { ctx.plan->status = QStringLiteral("BUDGET_EXCEEDED"); }
        else
        {
            ctx.plan->status = QStringLiteral("BLOCKED");
            ctx.plan->problems.push_back(makeProblem(QStringLiteral("DOMAIN_INVALID"), target.id,
                                                     domain.origin, domain.error));
        }
        return false;
    }
    for (const auto &loop : domain.loops) ctx.plan->boundaries.push_back(loop);
    FaceRuntime faceRt;
    faceRt.targetId = target.id;
    faceRt.domain = domain;

    std::vector<std::vector<Vec2>> uvLoops;
    uvLoops.reserve(domain.uvLoops.size());
    double minU = std::numeric_limits<double>::infinity(), maxU = -minU;
    double minV = std::numeric_limits<double>::infinity(), maxV = -minV;
    for (const auto &loop : domain.uvLoops)
    {
        std::vector<Vec2> worldLoop;
        worldLoop.reserve(loop.points.size());
        for (const Vec2 &uvCell : loop.points)
        {
            const Vec2 uv{{domain.minU + uvCell[0] * domain.cell, domain.minV + uvCell[1] * domain.cell}};
            worldLoop.push_back(uv);
            minU = std::min(minU, uv[0]); maxU = std::max(maxU, uv[0]);
            minV = std::min(minV, uv[1]); maxV = std::max(maxV, uv[1]);
        }
        uvLoops.push_back(std::move(worldLoop));
    }
    const double margin = req.tool.edgeMarginMm;
    const double spacing = req.tool.spacingMm();
    if (!(spacing > 0.0) || !finiteNumber(spacing)) return false;
    const double allowedMinV = minV + margin;
    const double allowedMaxV = maxV - margin;
    const double allowedMinU = minU + margin;
    const double allowedMaxU = maxU - margin;
    if (allowedMaxV - allowedMinV < -1e-6 || allowedMaxU - allowedMinU < -1e-6)
    {
        ctx.plan->problems.push_back(makeProblem(QStringLiteral("DOMAIN_TOO_SMALL"), target.id,
                                                 domain.origin, QStringLiteral("边距超过加工域范围")));
        return false;
    }
    const double rangeV = std::max(0.0, allowedMaxV - allowedMinV);
    int lineCount = 1;
    if (rangeV > spacing * (1.0 + 1e-9))
        lineCount = std::max(1, int(std::floor(rangeV / spacing + 1e-9)));
    const double span = (lineCount - 1) * spacing;
    const double offsetV = lineCount == 1 ? rangeV * 0.5 : (rangeV - span) * 0.5;
    bool hasPrev = false;
    Vec3 prevEnd{{0, 0, 0}}, prevNormal = domain.normal;
    for (int row = 0; row < lineCount; ++row)
    {
        if (!ctx.check()) return false;
        const double v = allowedMinV + offsetV + row * spacing;
        std::vector<double> xs = scanLineIntersections(uvLoops, v);
        std::vector<std::array<double, 2>> intervals;
        for (size_t i = 0; i + 1 < xs.size(); i += 2)
        {
            const double a = std::max(xs[i], allowedMinU);
            const double b = std::min(xs[i + 1], allowedMaxU);
            if (b - a > std::max(1e-3, domain.cell * 0.05)) intervals.push_back({{a, b}});
        }
        if (intervals.empty()) continue;
        const bool forward = (row % 2) == 0;
        if (!forward) std::reverse(intervals.begin(), intervals.end());
        for (const auto &iv : intervals)
        {
            if (!ctx.check()) return false;
            const double u0 = forward ? iv[0] : iv[1];
            const double u1 = forward ? iv[1] : iv[0];
            const Vec3 p0 = pointOfUv(domain.origin, domain.u, domain.v, Vec2{{u0, v}});
            const Vec3 p1 = pointOfUv(domain.origin, domain.u, domain.v, Vec2{{u1, v}});
            std::vector<Vec3> rawLine{p0, p1};
            std::vector<Vec3> pts;
            QString resErr;
            if (!resampleGrindingPolyline(rawLine, false, req.lineResampleStepMm, pts, resErr))
            {
                ctx.plan->problems.push_back(makeProblem(QStringLiteral("RASTER_RESAMPLE_FAILED"), target.id,
                                                         p0, resErr));
                return false;
            }
            if (pts.size() < 2) continue;
            if (hasPrev)
            {
                // 行间/间隔换向段：只需在允许域内；越域时显式标记待避障，不冒充接触。
                const Vec3 mid = mul3(add3(prevEnd, pts.front()), 0.5);
                const Vec2 midUv = uvOfPoint(domain.origin, domain.u, domain.v, mid);
                const Vec2 endUv = uvOfPoint(domain.origin, domain.u, domain.v, prevEnd);
                const Vec2 startUv = uvOfPoint(domain.origin, domain.u, domain.v, pts.front());
                const bool inside = pointInLoops(uvLoops, endUv) && pointInLoops(uvLoops, startUv) &&
                                    pointInLoops(uvLoops, midUv);
                Vec3 tangent = sub3(pts.front(), prevEnd);
                normalize3(tangent);
                GrindingPathSegment turn = makeSegment(batchDigest, processRef, target,
                                                       PathSegmentType::Transition,
                                                       {prevEnd, pts.front()}, {prevNormal, domain.normal});
                turn.tangents = {tangent, tangent};
                turn.needsObstacleAvoidance = !inside;
                turn.lengthMm = polylineLength(turn.points);
                if (!inside)
                {
                    turn.issue = QStringLiteral("换向转场越出允许域，标记待避障");
                    turn.hasProblem = true;
                }
                group.segments.push_back(std::move(turn));
            }
            std::vector<Vec3> normals(pts.size(), domain.normal);
            GrindingPathSegment seg = makeSegment(batchDigest, processRef, target, PathSegmentType::Contact,
                                                  pts, normals, 1, 0.0, false);
            group.segments.push_back(std::move(seg));
            hasPrev = true;
            prevEnd = pts.back();
            prevNormal = domain.normal;
        }
    }
    if (!hasPrev) return false;
    faceRuntimes.push_back(std::move(faceRt));
    return true;
}

void stripContactProblems(PlannerContext &ctx, TargetGroupRuntime &group)
{
    const PathPlanningRequest &req = *ctx.request;
    std::vector<GrindingPathSegment> kept;
    kept.reserve(group.segments.size());
    for (auto &seg : group.segments)
    {
        if (seg.type != PathSegmentType::Contact)
        {
            kept.push_back(std::move(seg));
            continue;
        }
        const size_t n = seg.points.size();
        std::vector<bool> good(n, true);
        std::vector<Vec3> snappedPoints = seg.points;
        std::vector<Vec3> updatedNormals = seg.normals;
        const double searchRadius = std::max(req.surfaceToleranceMm, req.normalNeighborRadiusMm);
        double maxDev = 0.0;
        for (size_t i = 0; i < n; ++i)
        {
            if (!ctx.check()) return;
            Vec3 bestPoint;
            double bestDist = 0.0;
            int neighborCount = 0;
            std::vector<Vec3> neighbors;
            bool cancelled = false, budget = false;
            if (!ctx.surface.nearest(seg.points[i], searchRadius, bestPoint, bestDist, neighborCount,
                                     &neighbors, req.maxChecks, ctx.cancel, ctx.checks, cancelled, budget))
            {
                if (cancelled) { ctx.plan->status = QStringLiteral("CANCELLED"); ctx.plan->error = QStringLiteral("路径规划已取消"); }
                else if (budget) { ctx.plan->status = QStringLiteral("BUDGET_EXCEEDED"); ctx.plan->error = QStringLiteral("路径规划工作量预算耗尽"); }
                return;
            }
            maxDev = std::max(maxDev, bestDist);
            if (!std::isfinite(bestDist) || bestDist > req.surfaceToleranceMm)
            {
                good[i] = false;
                ctx.plan->problems.push_back(makeProblem(
                    QStringLiteral("SURFACE_GAP"), group.targetId, seg.points[i],
                    QStringLiteral("曲面支持缺失：最近点偏差 %1 mm 超过容差 %2 mm")
                        .arg(bestDist, 0, 'f', 3).arg(req.surfaceToleranceMm, 0, 'f', 3)));
                continue;
            }
            if (neighborCount < req.minNeighbors || neighbors.size() < 3)
            {
                good[i] = false;
                ctx.plan->problems.push_back(makeProblem(
                    QStringLiteral("SURFACE_SPARSE"), group.targetId, seg.points[i],
                    QStringLiteral("局部表面稀疏：邻点 %1 少于要求 %2").arg(neighborCount).arg(req.minNeighbors)));
                continue;
            }
            Vec3 localNormal;
            if (estimateLocalNormal(neighbors, localNormal))
            {
                if (dot3(localNormal, seg.normals[i]) < 0.0) localNormal = mul3(localNormal, -1.0);
                const double cosAngle = std::max(-1.0, std::min(1.0, dot3(localNormal, seg.normals[i])));
                const double angleDeg = std::acos(cosAngle) * 180.0 / 3.14159265358979323846;
                if (angleDeg > req.maxNormalAngleDeg)
                {
                    good[i] = false;
                    ctx.plan->problems.push_back(makeProblem(
                        QStringLiteral("NORMAL_DISCONTINUITY"), group.targetId, seg.points[i],
                        QStringLiteral("局部法向突变 %1° 超过阈值 %2°")
                            .arg(angleDeg, 0, 'f', 2).arg(req.maxNormalAngleDeg, 0, 'f', 2)));
                    continue;
                }
                updatedNormals[i] = localNormal;
            }
            snappedPoints[i] = bestPoint;
        }
        size_t start = 0;
        while (start < n)
        {
            while (start < n && !good[start]) ++start;
            if (start >= n) break;
            size_t end = start;
            while (end + 1 < n && good[end + 1]) ++end;
            if (end - start + 1 >= 2)
            {
                GrindingPathSegment piece = seg;
                piece.points.clear();
                piece.normals.clear();
                for (size_t i = start; i <= end; ++i)
                {
                    if (!piece.points.empty() && dist3(piece.points.back(), snappedPoints[i]) < 1e-6)
                        continue;
                    piece.points.push_back(snappedPoints[i]);
                    piece.normals.push_back(updatedNormals[i]);
                }
                if (piece.points.size() < 2)
                {
                    start = end + 1;
                    continue;
                }
                piece.tangents.clear();
                piece.localX.clear();
                piece.localY.clear();
                piece.lengthMm = polylineLength(piece.points);
                piece.maxSurfaceDeviationMm = maxDev;
                piece.violationRanges.clear();
                QString frameError;
                if (finalizeContactTangentsAndFrames(piece, const_cast<PathPlanningRequest &>(req),
                                                     *ctx.plan, ctx))
                {
                    kept.push_back(std::move(piece));
                }
            }
            start = end + 1;
        }
    }
    group.segments.swap(kept);
}

void checkForbiddenZones(PlannerContext &ctx)
{
    if (ctx.request->exclusions.empty()) return;
    const double radius = ctx.request->tool.effectiveWidthMm * 0.5;
    for (auto &seg : ctx.plan->segments)
    {
        if (seg.points.empty()) continue;
        size_t pairCount = seg.points.size() > 1 ? seg.points.size() - 1 : 1;
        for (size_t pair = 0; pair < pairCount; ++pair)
        {
            if (!ctx.check()) return;
            const Vec3 a = seg.points[pair];
            const Vec3 b = seg.points.size() > 1 ? seg.points[pair + 1] : a;
            for (size_t bi = 0; bi < ctx.request->exclusions.size(); ++bi)
            {
                TargetBox expanded = ctx.request->exclusions[bi];
                for (int axis = 0; axis < 3; ++axis)
                {
                    expanded.min[size_t(axis)] -= radius;
                    expanded.max[size_t(axis)] += radius;
                }
                double t0 = 0.0, t1 = 0.0;
                if (!segmentIntersectsBox(a, b, expanded, t0, t1)) continue;
                const int n = int(seg.points.size());
                const int first = std::max(0, std::min(n - 1, int(std::floor(std::min(t0, t1) * (n - 1)))));
                const int last = std::max(first, std::min(n - 1, int(std::ceil(std::max(t0, t1) * (n - 1)))));
                seg.violationRanges.push_back({{first, last}});
                seg.hasProblem = true;
                const Vec3 pos = seg.points[size_t(first)];
                const QString message = QStringLiteral("目标 %1 路径段 %2（%3）穿过禁磨区 [%4,%5]")
                                            .arg(seg.targetId).arg(seg.segmentIndex)
                                            .arg(pathSegmentTypeName(seg.type)).arg(first).arg(last);
                if (seg.issue.isEmpty()) seg.issue = message;
                ctx.plan->problems.push_back(makeProblem(QStringLiteral("FORBIDDEN_ZONE"), seg.targetId, pos,
                                                         message, seg.segmentIndex, first,
                                                         pathSegmentTypeName(seg.type)));
            }
        }
    }
}

void computeMetrics(PlannerContext &ctx, const std::vector<FaceRuntime> &faceRuntimes,
                    const std::vector<LineRuntime> &lineRuntimes)
{
    GrindingPathMetrics &m = ctx.plan->metrics;
    m = GrindingPathMetrics{};
    m.nominalSpacingMm = ctx.request->tool.spacingMm();
    m.timeKnown = false;
    m.estimatedTimeSec = -1.0;
    const double radius = ctx.request->tool.effectiveWidthMm * 0.5;
    std::vector<const GrindingPathSegment *> contacts;
    for (const auto &seg : ctx.plan->segments)
    {
        m.totalPoints += int(seg.points.size());
        if (seg.type == PathSegmentType::Contact)
        {
            ++m.contactSegments;
            m.contactLengthMm += seg.lengthMm;
            contacts.push_back(&seg);
        }
        else
        {
            ++m.transitionSegments;
            m.airLengthMm += seg.lengthMm;
        }
        m.maxSurfaceDeviationMm = std::max(m.maxSurfaceDeviationMm, seg.maxSurfaceDeviationMm);
    }
    m.totalLengthMm = m.contactLengthMm + m.airLengthMm;
    m.problemCount = int(ctx.plan->problems.size());

    double totalTargetArea = 0.0, totalCoveredArea = 0.0;
    bool anyFaceKnown = false;
    double maxResidual = -1.0;
    for (const auto &face : faceRuntimes)
    {
        if (!face.domain.ok || face.domain.occupied.empty()) continue;
        std::vector<const GrindingPathSegment *> targetContacts;
        for (const auto *seg : contacts)
            if (seg->targetId == face.targetId) targetContacts.push_back(seg);
        const DomainGrid &d = face.domain;
        qint64 occupiedCount = 0;
        for (quint8 v : d.occupied) if (v) ++occupiedCount;
        if (occupiedCount <= 0) continue;
        anyFaceKnown = true;
        const double cellArea = d.cell * d.cell;
        const double targetArea = double(occupiedCount) * cellArea;
        totalTargetArea += targetArea;
        qint64 coveredCells = 0;
        for (int cy = 0; cy < d.rows; ++cy)
            for (int cx = 0; cx < d.cols; ++cx)
            {
                if (!d.occupied[size_t(cy) * size_t(d.cols) + size_t(cx)]) continue;
                if (!ctx.check()) return;
                const Vec2 uv{{d.minU + (cx + 0.5) * d.cell, d.minV + (cy + 0.5) * d.cell}};
                const Vec3 p = pointOfUv(d.origin, d.u, d.v, uv);
                const double dist = distanceToSegments3(p, targetContacts);
                ++ctx.checks;
                const bool covered = dist <= radius + 1e-6;
                if (covered) ++coveredCells;
                const auto occupiedAt = [&](int x, int y) {
                    return x >= 0 && y >= 0 && x < d.cols && y < d.rows &&
                           d.occupied[size_t(y) * size_t(d.cols) + size_t(x)];
                };
                const bool boundary = !occupiedAt(cx + 1, cy) || !occupiedAt(cx - 1, cy) ||
                                      !occupiedAt(cx, cy + 1) || !occupiedAt(cx, cy - 1);
                if (boundary && !covered)
                    maxResidual = std::max(maxResidual, std::max(0.0, dist - radius));
            }
        totalCoveredArea += double(coveredCells) * cellArea;
    }
    if (anyFaceKnown)
    {
        m.faceCoverageKnown = true;
        m.coveredAreaMm2 = totalCoveredArea;
        m.targetAreaMm2 = totalTargetArea;
        m.faceCoverage = totalTargetArea > 0.0 ? std::max(0.0, std::min(1.0, totalCoveredArea / totalTargetArea)) : -1.0;
        m.edgeResidualWidthMm = maxResidual < 0.0 ? 0.0 : maxResidual;
    }
    double totalLine = 0.0, coveredLine = 0.0;
    bool anyLineKnown = false;
    for (const auto &line : lineRuntimes)
    {
        if (line.basePoints.size() < 2 || !(line.baseLengthMm > 0.0)) continue;
        std::vector<const GrindingPathSegment *> targetContacts;
        for (const auto *seg : contacts)
            if (seg->targetId == line.targetId) targetContacts.push_back(seg);
        anyLineKnown = true;
        totalLine += line.baseLengthMm;
        const size_t n = line.basePoints.size();
        const size_t segCount = line.closed ? n : n - 1;
        for (size_t i = 0; i < segCount; ++i)
        {
            if (!ctx.check()) return;
            const Vec3 &a = line.basePoints[i];
            const Vec3 &b = line.basePoints[(i + 1) % n];
            const Vec3 mid = mul3(add3(a, b), 0.5);
            const double dist = distanceToSegments3(mid, targetContacts);
            ++ctx.checks;
            if (dist <= radius + 1e-6) coveredLine += dist3(a, b);
        }
    }
    if (anyLineKnown)
    {
        m.lineCoverageKnown = true;
        m.coveredLengthMm = coveredLine;
        m.targetLengthMm = totalLine;
        m.lineCoverage = totalLine > 0.0 ? std::max(0.0, std::min(1.0, coveredLine / totalLine)) : -1.0;
    }
    if (m.faceCoverageKnown)
    {
        m.coverageKnown = true;
        m.coverage = m.faceCoverage;
    }
    else if (m.lineCoverageKnown)
    {
        m.coverageKnown = true;
        m.coverage = m.lineCoverage;
    }
    else
    {
        m.coverageKnown = false;
        m.coverage = -1.0;
    }
    m.problemCount = int(ctx.plan->problems.size());
}

GrindingPathPlan makeFailurePlan(const GrindingPathPlan &base, const QString &status, const QString &error)
{
    GrindingPathPlan plan = base;
    plan.ok = false;
    plan.handoffAllowed = false;
    plan.status = status;
    plan.error = error;
    plan.segments.clear();
    plan.boundaries.clear();
    plan.metrics = GrindingPathMetrics{};
    plan.metrics.timeKnown = false;
    plan.metrics.estimatedTimeSec = -1.0;
    return plan;
}

} // namespace

GrindingPathPlan planGrindingPath(const ConfirmedTargetBundle &bundle, const BackendPointCloud &cloud,
                                  const PathPlanningRequest &request, quint64,
                                  const std::shared_ptr<std::atomic_bool> &cancel)
{
    QElapsedTimer timer;
    timer.start();
    GrindingPathPlan plan;
    plan.context = bundle.context;
    plan.selectionRevision = bundle.selectionRevision;
    plan.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    plan.tool = request.tool;
    plan.transition = request.transition;
    plan.processRef = request.tool.recipeId + QStringLiteral("@") + request.tool.recipeVersion;
    plan.batchDigest = grindingTargetBundleDigest(bundle);
    plan.hardwareValidated = false;
    plan.mode = QStringLiteral("offline");

    const QVariantList batchIssues = reviewTargetBatchForPathPlanning(bundle);
    if (!batchIssues.isEmpty())
    {
        plan.status = QStringLiteral("BLOCKED");
        for (const QVariant &item : batchIssues)
        {
            const QVariantMap map = item.toMap();
            PathProblem prob;
            prob.code = map.value(QStringLiteral("code")).toString();
            prob.targetId = map.value(QStringLiteral("field")).toString();
            prob.position = bundle.context.pose.size() >= 3
                ? Vec3{{bundle.context.pose[0], bundle.context.pose[1], bundle.context.pose[2]}}
                : Vec3{{0, 0, 0}};
            prob.message = map.value(QStringLiteral("message")).toString();
            plan.problems.push_back(prob);
        }
        plan.error = plan.problems.front().message;
        plan.handoffAllowed = false;
        plan.metrics.problemCount = int(plan.problems.size());
        plan.metrics.timeKnown = false;
        plan.metrics.estimatedTimeSec = -1.0;
        plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
        plan.summary = QStringLiteral("批次复核阻断：%1 项原因").arg(plan.problems.size());
        return plan;
    }
    QVariantList requestIssues;
    if (!request.validate(&requestIssues))
    {
        plan.status = QStringLiteral("INVALID_INPUT");
        for (const QVariant &item : requestIssues)
        {
            const QVariantMap map = item.toMap();
            plan.problems.push_back(makeProblem(map.value(QStringLiteral("code")).toString(),
                                                map.value(QStringLiteral("field")).toString(),
                                                Vec3{{0, 0, 0}}, map.value(QStringLiteral("message")).toString()));
        }
        plan.error = plan.problems.empty() ? QStringLiteral("路径规划请求非法") : plan.problems.front().message;
        plan.metrics.problemCount = int(plan.problems.size());
        plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
        plan.summary = QStringLiteral("路径参数非法：%1").arg(plan.error);
        return plan;
    }
    if (cancel && cancel->load())
    {
        plan = makeFailurePlan(plan, QStringLiteral("CANCELLED"), QStringLiteral("路径规划已取消"));
        plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
        return plan;
    }

    PlannerContext ctx;
    ctx.bundle = &bundle;
    ctx.cloud = &cloud;
    ctx.request = &request;
    ctx.plan = &plan;
    ctx.cancel = cancel;
    ctx.timer.start();
    bool cancelled = false, budget = false;
    const double indexCell = std::max(request.normalNeighborRadiusMm, request.surfaceToleranceMm);
    if (!ctx.surface.build(cloud, bundle.context, indexCell, request.maxChecks, cancel, ctx.checks,
                           cancelled, budget))
    {
        plan = makeFailurePlan(plan, cancelled ? QStringLiteral("CANCELLED") : QStringLiteral("BUDGET_EXCEEDED"),
                               cancelled ? QStringLiteral("路径规划已取消") : QStringLiteral("路径规划工作量预算耗尽"));
        plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
        return plan;
    }

    std::vector<int> order(bundle.targets.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return bundle.targets[size_t(a)].order < bundle.targets[size_t(b)].order;
    });

    std::vector<TargetGroupRuntime> groups;
    std::vector<FaceRuntime> faceRuntimes;
    std::vector<LineRuntime> lineRuntimes;
    for (int index : order)
    {
        const GrindingTarget &target = bundle.targets[size_t(index)];
        TargetGroupRuntime group;
        group.targetId = target.id;
        group.targetName = target.name;
        group.targetKind = grindingTargetKindName(target.kind);
        if (!ctx.check())
        {
            plan = makeFailurePlan(plan, plan.status.isEmpty() ? QStringLiteral("CANCELLED") : plan.status,
                                   plan.error.isEmpty() ? QStringLiteral("路径规划已取消") : plan.error);
            plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
            return plan;
        }
        if (target.kind == GrindingTargetKind::Face)
        {
            if (!addFaceGroup(ctx, target, plan.batchDigest, plan.processRef, group, faceRuntimes))
            {
                if (plan.status == QStringLiteral("CANCELLED") || plan.status == QStringLiteral("BUDGET_EXCEEDED"))
                {
                    plan = makeFailurePlan(plan, plan.status, plan.error);
                }
                else
                {
                    plan = makeFailurePlan(plan, QStringLiteral("BLOCKED"),
                                           plan.problems.empty() ? QStringLiteral("面加工域路径生成失败")
                                                                   : plan.problems.back().message);
                }
                plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
                return plan;
            }
        }
        else
        {
            const GrindingTarget *faceTarget = nullptr;
            for (const auto &t : bundle.targets)
                if (t.id == target.belongsToFaceId && t.kind == GrindingTargetKind::Face) { faceTarget = &t; break; }
            if (!addLineGroup(ctx, target, faceTarget, plan.batchDigest, plan.processRef, group,
                              faceRuntimes, lineRuntimes))
            {
                const QString error = plan.problems.empty() ? QStringLiteral("线目标路径生成失败")
                                                              : plan.problems.back().message;
                plan = makeFailurePlan(plan,
                                       plan.status.isEmpty() ? QStringLiteral("BLOCKED") : plan.status,
                                       plan.error.isEmpty() ? error : plan.error);
                plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
                return plan;
            }
        }
        if (plan.status == QStringLiteral("CANCELLED") || plan.status == QStringLiteral("BUDGET_EXCEEDED"))
        {
            plan = makeFailurePlan(plan, plan.status, plan.error);
            plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
            return plan;
        }
        groups.push_back(std::move(group));
    }

    // 曲面贴合校验、法向更新与缺支持拆分（不跨空补线）。
    for (auto &group : groups)
        stripContactProblems(ctx, group);
    if (plan.status == QStringLiteral("CANCELLED") || plan.status == QStringLiteral("BUDGET_EXCEEDED"))
    {
        plan = makeFailurePlan(plan, plan.status, plan.error);
        plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
        return plan;
    }

    // 组装全局：进刀、接触/内部转场、退刀、目标间转场。
    std::vector<GrindingPathSegment> assembled;
    bool hasPrevGroup = false;
    Vec3 prevRetractEnd{{0, 0, 0}}, prevLastNormal{{0, 0, 1}};
    const GrindingTarget *prevTarget = nullptr;
    for (auto &group : groups)
    {
        const GrindingTarget *target = nullptr;
        for (const auto &t : bundle.targets)
            if (t.id == group.targetId) { target = &t; break; }
        if (!target) continue;
        bool hasContact = false;
        Vec3 firstPoint{{0, 0, 0}}, lastPoint{{0, 0, 0}}, firstNormal{{0, 0, 1}}, lastNormal{{0, 0, 1}};
        for (const auto &seg : group.segments)
        {
            if (seg.type != PathSegmentType::Contact || seg.points.size() < 2) continue;
            if (!hasContact)
            {
                hasContact = true;
                firstPoint = seg.points.front();
                firstNormal = seg.normals.front();
            }
            lastPoint = seg.points.back();
            lastNormal = seg.normals.back();
        }
        if (!hasContact)
        {
            plan.problems.push_back(makeProblem(QStringLiteral("NO_CONTACT_PATH"), group.targetId,
                                                Vec3{{0, 0, 0}}, QStringLiteral("目标未生成有效接触路径")));
            continue;
        }
        const Vec3 approachStart = request.hasStartPoint && !hasPrevGroup
            ? request.startPoint
            : add3(firstPoint, mul3(firstNormal, request.transition.approachMm));
        const Vec3 retractEnd = add3(lastPoint, mul3(lastNormal, request.transition.retractMm));
        if (hasPrevGroup)
        {
            Vec3 tangent = sub3(approachStart, prevRetractEnd);
            if (normalize3(tangent))
            {
                if (prevTarget)
                {
                    GrindingPathSegment trans = makeSegment(plan.batchDigest, plan.processRef, *prevTarget,
                                                            PathSegmentType::Transition,
                                                            {prevRetractEnd, approachStart},
                                                            {prevLastNormal, firstNormal});
                    trans.tangents = {tangent, tangent};
                    trans.needsObstacleAvoidance = true;
                    trans.lengthMm = polylineLength(trans.points);
                    assembled.push_back(std::move(trans));
                }
            }
        }
        {
            Vec3 tangent = sub3(firstPoint, approachStart);
            if (normalize3(tangent))
            {
                GrindingPathSegment approach = makeSegment(plan.batchDigest, plan.processRef, *target,
                                                           PathSegmentType::Approach, {approachStart, firstPoint},
                                                           {firstNormal, firstNormal});
                approach.tangents = {tangent, tangent};
                approach.lengthMm = polylineLength(approach.points);
                assembled.push_back(std::move(approach));
            }
        }
        for (auto &seg : group.segments) assembled.push_back(std::move(seg));
        {
            Vec3 tangent = sub3(retractEnd, lastPoint);
            if (normalize3(tangent))
            {
                GrindingPathSegment retract = makeSegment(plan.batchDigest, plan.processRef, *target,
                                                          PathSegmentType::Retract, {lastPoint, retractEnd},
                                                          {lastNormal, lastNormal});
                retract.tangents = {tangent, tangent};
                retract.lengthMm = polylineLength(retract.points);
                assembled.push_back(std::move(retract));
            }
        }
        prevRetractEnd = retractEnd;
        prevLastNormal = lastNormal;
        prevTarget = target;
        hasPrevGroup = true;
    }

    if (assembled.empty())
    {
        plan.status = QStringLiteral("BLOCKED");
        plan.error = QStringLiteral("未生成任何可交接路径段");
        plan.problems.push_back(makeProblem(QStringLiteral("NO_PATH"), QString(), Vec3{{0, 0, 0}}, plan.error));
        plan = makeFailurePlan(plan, plan.status, plan.error);
        plan.metrics.problemCount = int(plan.problems.size());
        plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
        return plan;
    }

    for (size_t i = 0; i < assembled.size(); ++i)
    {
        assembled[i].segmentIndex = int(i);
        if (assembled[i].batchDigest.isEmpty()) assembled[i].batchDigest = plan.batchDigest;
        if (assembled[i].processRef.isEmpty()) assembled[i].processRef = plan.processRef;
        assembled[i].coordinateFrame = QStringLiteral("workpiece");
    }
    plan.segments = std::move(assembled);

    // 全段禁磨区检查（端点合法不能代替中段/工具足迹）。
    checkForbiddenZones(ctx);
    if (plan.status == QStringLiteral("CANCELLED") || plan.status == QStringLiteral("BUDGET_EXCEEDED"))
    {
        plan = makeFailurePlan(plan, plan.status, plan.error);
        plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
        return plan;
    }

    computeMetrics(ctx, faceRuntimes, lineRuntimes);
    plan.totalChecks = int(std::min<qint64>(ctx.checks, std::numeric_limits<int>::max()));
    plan.ok = true;
    plan.status = QStringLiteral("PLANNED");
    plan.handoffAllowed = plan.problems.empty() && !plan.segments.empty();
    plan.metrics.problemCount = int(plan.problems.size());
    plan.summary = QStringLiteral("离线路径 %1 段（接触 %2 段），接触 %3 mm / 空行程 %4 mm，问题 %5 项%6")
                       .arg(int(plan.segments.size())).arg(plan.metrics.contactSegments)
                       .arg(plan.metrics.contactLengthMm, 0, 'f', 1)
                       .arg(plan.metrics.airLengthMm, 0, 'f', 1)
                       .arg(plan.problems.size())
                       .arg(plan.handoffAllowed ? QStringLiteral("，可离线交接审查")
                                                : QStringLiteral("，存在阻断项不可交接"));
    plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
    QString validationError;
    if (!plan.validate(validationError, false))
    {
        const QString originalError = validationError;
        plan = makeFailurePlan(plan, QStringLiteral("BLOCKED"),
                               QStringLiteral("路径结果契约校验失败：") + originalError);
        plan.elapsedMs = double(timer.nsecsElapsed()) / 1e6;
    }
    return plan;
}

PathOrderSuggestion optimizeTargetOrder(const ConfirmedTargetBundle &bundle, const BackendPointCloud *cloud)
{
    PathOrderSuggestion suggestion;
    if (bundle.targets.empty())
    {
        suggestion.error = QStringLiteral("批次为空，无法优化目标顺序");
        return suggestion;
    }
    const size_t n = bundle.targets.size();
    if (n > 8)
    {
        suggestion.error = QStringLiteral("目标数量超过顺序优化上限（8）");
        return suggestion;
    }
    std::vector<Vec3> centers;
    centers.reserve(n);
    for (const auto &target : bundle.targets)
    {
        Vec3 center{{0, 0, 0}};
        bool has = false;
        auto accumulate = [&](const Vec3 &p) { center = add3(center, p); has = true; };
        if (target.kind == GrindingTargetKind::Face)
        {
            if (cloud)
            {
                const size_t count = cloud->xyz.size() / 3;
                for (int idx : target.pointIndices)
                {
                    if (idx < 0 || size_t(idx) >= count) continue;
                    const Vec3 src{{double(cloud->xyz[size_t(idx) * 3]),
                                    double(cloud->xyz[size_t(idx) * 3 + 1]),
                                    double(cloud->xyz[size_t(idx) * 3 + 2])}};
                    if (finite3(src)) accumulate(grindingTransformPoint(bundle.context, src));
                }
            }
        }
        else
        {
            const auto &pts = target.sampledPoints.size() >= 2 ? target.sampledPoints : target.controlPoints;
            for (const auto &p : pts)
                if (finite3(p)) accumulate(grindingTransformPoint(bundle.context, p));
        }
        if (has)
        {
            // 累加的是全部点，需要除以点数；重新按点数量平均。
            size_t count = 0;
            if (target.kind == GrindingTargetKind::Face && cloud)
            {
                const size_t total = cloud->xyz.size() / 3;
                for (int idx : target.pointIndices) if (idx >= 0 && size_t(idx) < total) ++count;
            }
            else
            {
                const auto &pts = target.sampledPoints.size() >= 2 ? target.sampledPoints : target.controlPoints;
                for (const auto &p : pts) if (finite3(p)) ++count;
            }
            center = mul3(center, 1.0 / std::max<size_t>(1, count));
        }
        centers.push_back(center);
    }
    std::vector<int> original(n);
    std::iota(original.begin(), original.end(), 0);
    auto label = [&](int i) { return bundle.targets[size_t(i)].id; };
    for (int i : original)
    {
        suggestion.originalOrder.push_back(label(i));
        if (bundle.targets[size_t(i)].orderLocked) suggestion.lockedTargets.push_back(label(i));
    }
    const auto transitionCost = [&](const std::vector<int> &perm) {
        double total = 0.0;
        for (size_t i = 0; i + 1 < perm.size(); ++i)
            total += dist3(centers[size_t(perm[i])], centers[size_t(perm[i + 1])]);
        return total;
    };
    const auto preservesLocked = [&](const std::vector<int> &perm) {
        std::vector<int> lockedOrig, lockedPerm;
        for (int i : original)
            if (bundle.targets[size_t(i)].orderLocked) lockedOrig.push_back(i);
        for (int i : perm)
            if (bundle.targets[size_t(i)].orderLocked) lockedPerm.push_back(i);
        return lockedOrig == lockedPerm;
    };
    std::vector<int> best = original;
    double bestCost = transitionCost(original);
    std::vector<int> perm = original;
    do
    {
        if (!preservesLocked(perm)) continue;
        const double cost = transitionCost(perm);
        if (cost < bestCost - 1e-9)
        {
            bestCost = cost;
            best = perm;
        }
    } while (std::next_permutation(perm.begin(), perm.end()));
    suggestion.ok = true;
    suggestion.suggestedOrder.clear();
    for (int i : best) suggestion.suggestedOrder.push_back(label(i));
    suggestion.originalTransitionMm = transitionCost(original);
    suggestion.suggestedTransitionMm = bestCost;
    suggestion.savingMm = suggestion.originalTransitionMm - suggestion.suggestedTransitionMm;
    suggestion.changed = best != original;
    return suggestion;
}

bool saveGrindingPathFile(const QString &path, const GrindingPathPlan &plan, QString &error, qint64 maxBytes)
{
    if (path.trimmed().isEmpty()) { error = QStringLiteral("路径文件路径为空"); return false; }
    if (maxBytes <= 0 || maxBytes > kMaxPathFileMaxBytes)
    { error = QStringLiteral("路径文件大小上限非法"); return false; }
    QString validationError;
    if (!plan.validate(validationError, false))
    { error = validationError; return false; }
    const QByteArray data = QJsonDocument::fromVariant(plan.toVariant()).toJson(QJsonDocument::Indented);
    if (data.size() > maxBytes)
    { error = QStringLiteral("路径文件超过大小上限"); return false; }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
    { error = QStringLiteral("路径文件原子写入失败"); return false; }
    return true;
}

bool loadGrindingPathFile(const QString &path, GrindingPathPlan &plan, QString &error, qint64 maxBytes)
{
    if (path.trimmed().isEmpty()) { error = QStringLiteral("路径文件路径为空"); return false; }
    if (maxBytes <= 0 || maxBytes > kMaxPathFileMaxBytes)
    { error = QStringLiteral("路径文件大小上限非法"); return false; }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { error = QStringLiteral("无法打开路径文件"); return false; }
    const qint64 size = file.size();
    if (size <= 0 || size > maxBytes)
    { error = QStringLiteral("路径文件为空或超过大小上限"); return false; }
    const QByteArray data = file.read(maxBytes + 1);
    if (data.size() > maxBytes) { error = QStringLiteral("路径文件超过大小上限"); return false; }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
    { error = QStringLiteral("路径文件 JSON 损坏"); return false; }
    GrindingPathPlan parsed;
    if (!GrindingPathPlan::fromVariant(doc.object().toVariantMap(), parsed, error))
        return false;
    QString validationError;
    if (!parsed.validate(validationError, false))
    { error = validationError; return false; }
    plan = std::move(parsed);
    return true;
}

} // namespace sanding_ui
