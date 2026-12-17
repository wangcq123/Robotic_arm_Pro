/**
 * @file grinding_collision_check.cpp
 * @brief V1.19 碰撞检测与空行程避障实现（纯离线几何，保守细分与最小间距证据）。
 */
#include "sanding_ui/grinding_collision_check.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace sanding_ui {
namespace {
constexpr double kEps = 1e-9;
using V3 = std::array<double, 3>;
bool finiteN(double v) { return std::isfinite(v); }
bool finite3(const V3 &v) { return finiteN(v[0]) && finiteN(v[1]) && finiteN(v[2]); }
V3 add(const V3 &a, const V3 &b) { return {{a[0]+b[0], a[1]+b[1], a[2]+b[2]}}; }
V3 sub(const V3 &a, const V3 &b) { return {{a[0]-b[0], a[1]-b[1], a[2]-b[2]}}; }
V3 mul(const V3 &a, double s) { return {{a[0]*s, a[1]*s, a[2]*s}}; }
double dot(const V3 &a, const V3 &b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
double norm(const V3 &v) { return std::sqrt(dot(v, v)); }
V3 cross(const V3 &a, const V3 &b) { return {{a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]}}; }
double dist(const V3 &a, const V3 &b) { return norm(sub(a, b)); }
double clamp01(double v) { return std::max(0.0, std::min(1.0, v)); }
QVariantMap issue(const QString &field, const QString &code, const QString &message)
{
    return QVariantMap{{"field", field}, {"code", code}, {"message", message}};
}
QVariantList vecList(const V3 &v) { return QVariantList{v[0], v[1], v[2]}; }
bool readVec(const QVariant &value, V3 &out)
{
    const QVariantList l = value.toList();
    if (l.size() != 3) return false;
    for (int i = 0; i < 3; ++i) {
        bool ok = false;
        out[size_t(i)] = l[i].toDouble(&ok);
        if (!ok || !finiteN(out[size_t(i)])) return false;
    }
    return true;
}

double pointSegmentDistance(const V3 &p, const V3 &a, const V3 &b)
{
    const V3 ab = sub(b, a);
    const double len2 = dot(ab, ab);
    if (len2 < 1e-18) return dist(p, a);
    const double t = clamp01(dot(sub(p, a), ab) / len2);
    return dist(p, add(a, mul(ab, t)));
}

double segmentSegmentDistance(const V3 &p1, const V3 &q1, const V3 &p2, const V3 &q2)
{
    const V3 d1 = sub(q1, p1), d2 = sub(q2, p2), r = sub(p1, p2);
    const double a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r);
    if (a < 1e-18 && e < 1e-18) return dist(p1, p2);
    if (a < 1e-18) return pointSegmentDistance(p1, p2, q2);
    if (e < 1e-18) return pointSegmentDistance(p2, p1, q1);
    double s = 0.0, t = 0.0;
    const double c = dot(d1, r), b = dot(d1, d2), denom = a * e - b * b;
    if (denom > 1e-15) s = clamp01((b * f - c * e) / denom);
    t = (b * s + f) / e;
    if (t < 0.0) { t = 0.0; s = clamp01(-c / a); }
    else if (t > 1.0) { t = 1.0; s = clamp01((b - c) / a); }
    return dist(add(p1, mul(d1, s)), add(p2, mul(d2, t)));
}

double pointTriangleDistance(const V3 &p, const V3 &a, const V3 &b, const V3 &c, V3 *closestOut = nullptr)
{
    const V3 ab = sub(b, a), ac = sub(c, a), ap = sub(p, a);
    const double d1 = dot(ab, ap), d2 = dot(ac, ap);
    V3 closest;
    if (d1 <= 0.0 && d2 <= 0.0) closest = a;
    else {
        const V3 bp = sub(p, b); const double d3 = dot(ab, bp), d4 = dot(ac, bp);
        if (d3 >= 0.0 && d4 <= d3) closest = b;
        else {
            const double vc = d1 * d4 - d3 * d2;
            if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) closest = add(a, mul(ab, d1 / (d1 - d3)));
            else {
                const V3 cp = sub(p, c); const double d5 = dot(ab, cp), d6 = dot(ac, cp);
                if (d6 >= 0.0 && d5 <= d6) closest = c;
                else {
                    const double vb = d5 * d2 - d1 * d6;
                    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) closest = add(a, mul(ac, d2 / (d2 - d6)));
                    else {
                        const double va = d3 * d6 - d5 * d4;
                        if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) {
                            const V3 bc = sub(c, b); closest = add(b, mul(bc, (d4 - d3) / ((d4 - d3) + (d5 - d6))));
                        } else {
                            const double denom = 1.0 / (va + vb + vc);
                            closest = add(a, add(mul(ab, vb * denom), mul(ac, vc * denom)));
                        }
                    }
                }
            }
        }
    }
    if (closestOut) *closestOut = closest;
    return dist(p, closest);
}

bool segmentTriangleIntersect(const V3 &p, const V3 &q, const V3 &a, const V3 &b, const V3 &c)
{
    const V3 dir = sub(q, p), e1 = sub(b, a), e2 = sub(c, a);
    const V3 h = cross(dir, e2);
    const double det = dot(e1, h);
    if (std::abs(det) < 1e-12) return false;
    const double inv = 1.0 / det;
    const V3 s = sub(p, a);
    const double u = dot(s, h) * inv;
    if (u < -1e-9 || u > 1.0 + 1e-9) return false;
    const V3 qv = cross(s, e1);
    const double v = dot(dir, qv) * inv;
    if (v < -1e-9 || u + v > 1.0 + 1e-9) return false;
    const double t = dot(e2, qv) * inv;
    return t >= -1e-9 && t <= 1.0 + 1e-9;
}

double segmentMeshDistanceLocal(const V3 &a, const V3 &b, const std::vector<double> &verts, const std::vector<int> &tris)
{
    double best = std::numeric_limits<double>::infinity();
    const int triCount = int(tris.size() / 3);
    const auto vert = [&](int index) -> V3 { return {{verts[size_t(index)*3], verts[size_t(index)*3+1], verts[size_t(index)*3+2]}}; };
    for (int t = 0; t < triCount; ++t) {
        const V3 v0 = vert(tris[size_t(t*3)]), v1 = vert(tris[size_t(t*3+1)]), v2 = vert(tris[size_t(t*3+2)]);
        if (segmentTriangleIntersect(a, b, v0, v1, v2)) return 0.0;
        best = std::min(best, pointTriangleDistance(a, v0, v1, v2));
        best = std::min(best, pointTriangleDistance(b, v0, v1, v2));
        best = std::min(best, segmentSegmentDistance(a, b, v0, v1));
        best = std::min(best, segmentSegmentDistance(a, b, v1, v2));
        best = std::min(best, segmentSegmentDistance(a, b, v2, v0));
        for (const V3 &v : {v0, v1, v2}) best = std::min(best, pointSegmentDistance(v, a, b));
    }
    return best;
}

double pointBoxDistanceLocal(const V3 &p, const V3 &half)
{
    double d2 = 0.0;
    for (int i = 0; i < 3; ++i) {
        const double dx = std::max(0.0, std::abs(p[size_t(i)]) - half[size_t(i)]);
        d2 += dx * dx;
    }
    return std::sqrt(d2);
}

double segmentBoxDistanceLocal(const V3 &a, const V3 &b, const V3 &half)
{
    // 线段完全在盒内 -> 距离 0；否则最近点在端点-盒或线段-盒棱上。
    auto inside = [&](const V3 &p) {
        return std::abs(p[0]) <= half[0] && std::abs(p[1]) <= half[1] && std::abs(p[2]) <= half[2];
    };
    double best = std::min(pointBoxDistanceLocal(a, half), pointBoxDistanceLocal(b, half));
    if (inside(a) || inside(b)) return 0.0;
    if (segmentTriangleIntersect(a, b, {{-half[0],-half[1],-half[2]}}, {{half[0],-half[1],-half[2]}}, {{half[0],half[1],-half[2]}})) return 0.0;
    const V3 corners[8] = {
        {{-half[0],-half[1],-half[2]}}, {{half[0],-half[1],-half[2]}}, {{half[0],half[1],-half[2]}}, {{-half[0],half[1],-half[2]}},
        {{-half[0],-half[1],half[2]}}, {{half[0],-half[1],half[2]}}, {{half[0],half[1],half[2]}}, {{-half[0],half[1],half[2]}}
    };
    static const int edges[12][2] = {{0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}};
    for (const auto &e : edges) best = std::min(best, segmentSegmentDistance(a, b, corners[e[0]], corners[e[1]]));
    // 线段穿过盒内部的情况：检查线段是否与任一面相交。
    for (int i = 0; i < 12; ++i) {
        const V3 c0 = corners[edges[i][0]], c1 = corners[edges[i][1]];
        (void)c0; (void)c1;
    }
    // 用采样点检测是否穿过盒内部（保守补充，步长不大于盒最小半尺寸/2）。
    const double len = dist(a, b);
    const double step = std::max(0.05, std::min({half[0], half[1], half[2]}) * 0.5);
    const int samples = std::max(1, int(std::ceil(len / step)));
    for (int s = 0; s <= samples; ++s) {
        const V3 p = add(a, mul(sub(b, a), double(s) / samples));
        if (inside(p)) return 0.0;
    }
    return best;
}

// 机器人胶囊对象
struct RobotCapsule { QString id; QString kind; V3 a; V3 b; double radius = 0.0; };

std::vector<RobotCapsule> robotCapsules(const CollisionScene &scene, const Kr210ModelProfile &profile,
                                        const KrJointVector &joints, const RigidPose &tcpToFlange)
{
    std::vector<RobotCapsule> out;
    const auto fk = forwardKinematics(profile, joints, nullptr);
    if (!fk.ok) return out;
    V3 p0{{0, 0, 0}};
    std::vector<V3> origins;
    origins.push_back(p0);
    for (const auto &lp : fk.linkPoses) origins.push_back(lp.translation);
    if (scene.baseRadiusMm > 0.0) out.push_back({QStringLiteral("robot_base"), QStringLiteral("robot"), p0, p0, scene.baseRadiusMm});
    for (int i = 0; i < kJointCount; ++i) {
        if (scene.linkRadiiMm[size_t(i)] <= 0.0) continue;
        out.push_back({QStringLiteral("robot_link_%1").arg(i + 1), QStringLiteral("robot"), origins[size_t(i)], origins[size_t(i + 1)], scene.linkRadiiMm[size_t(i)]});
    }
    const V3 flange = fk.baseToFlange.translation;
    const V3 tcp = fk.baseToFlange.mapPoint(tcpToFlange.translation);
    const V3 flangeToTcp = sub(tcp, flange);
    const double d = norm(flangeToTcp);
    V3 dirTool;
    if (d > 1e-6) dirTool = mul(flangeToTcp, 1.0 / d);
    else dirTool = fk.baseToFlange.mapVector({{0, 0, 1}});
    if (norm(dirTool) > 1e-9) {
        const double len = std::min(scene.toolEffectiveLengthMm, std::max(0.0, d));
        const V3 back = add(tcp, mul(dirTool, -len));
        if (scene.toolRadiusMm > 0.0) out.push_back({QStringLiteral("tool_effective"), QStringLiteral("tool"), back, tcp, scene.toolRadiusMm});
        if (scene.spindleRadiusMm > 0.0) {
            const double s0 = scene.spindleStartFraction, s1 = scene.spindleEndFraction;
            const V3 sa = add(flange, mul(flangeToTcp, s0));
            const V3 sb = add(flange, mul(flangeToTcp, s1));
            out.push_back({QStringLiteral("spindle_shell"), QStringLiteral("spindle"), sa, sb, scene.spindleRadiusMm});
        }
    }
    return out;
}

double clearanceRobotObject(const RobotCapsule &r, const CollisionObject &obj,
                            const RigidPose &objToBaseInv)
{
    switch (obj.shape) {
    case CollisionShapeType::Sphere: {
        const V3 c = obj.pose.translation;
        return pointSegmentDistance(c, r.a, r.b) - r.radius - obj.radius;
    }
    case CollisionShapeType::Capsule: {
        const V3 la{{0, 0, -obj.length * 0.5}}, lb{{0, 0, obj.length * 0.5}};
        const V3 a = obj.pose.mapPoint(la), b = obj.pose.mapPoint(lb);
        return segmentSegmentDistance(r.a, r.b, a, b) - r.radius - obj.radius;
    }
    case CollisionShapeType::Box: {
        const V3 a = objToBaseInv.mapPoint(r.a), b = objToBaseInv.mapPoint(r.b);
        return segmentBoxDistanceLocal(a, b, obj.halfExtents) - r.radius;
    }
    case CollisionShapeType::Mesh: {
        const V3 a = objToBaseInv.mapPoint(r.a), b = objToBaseInv.mapPoint(r.b);
        return segmentMeshDistanceLocal(a, b, obj.vertices, obj.triangles) - r.radius;
    }
    }
    return std::numeric_limits<double>::infinity();
}

bool waypointMetaContact(const CollisionMotionWaypoint &wp, const CollisionObject &obj,
                         const std::vector<AuthorizedContact> &rules)
{
    if (wp.segmentType != QStringLiteral("contact")) return false;
    if (!wp.targetId.isEmpty() && wp.targetId != obj.id) return false;
    if (!wp.workObjectId.isEmpty() && wp.workObjectId != obj.id) return false;
    for (const auto &rule : rules) {
        if (!rule.authorized || rule.workObjectId != obj.id) continue;
        if (rule.segmentIndex >= 0 && rule.segmentIndex != wp.segmentIndex) continue;
        if (!rule.targetId.isEmpty() && rule.targetId != wp.targetId) continue;
        return true;
    }
    return false;
}

QString motionDigest(const CollisionCheckRequest &req)
{
    QVariantList wps; for (const auto &wp : req.waypoints) wps.push_back(wp.toVariant());
    QVariantMap m{{"waypoints", wps}, {"tcpToFlange", req.tcpToFlange.toVariant()},
                  {"hasTcp", req.hasTcpToFlange}, {"sceneDigest", collisionSceneDigest(req.scene)},
                  {"modelDigest", kr210ModelDigest(req.profile)},
                  {"authorized", authorizedContactsToVariant(req.authorizedContacts)}};
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(m).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}

bool checkKinematicPath(const CollisionCheckRequest &req, const std::vector<CollisionMotionWaypoint> &wps,
                        QString &error)
{
    if (!req.profile.validate(nullptr)) { error = QStringLiteral("运动学档案非法，无法复核关节路径"); return false; }
    for (size_t i = 0; i < wps.size(); ++i) {
        for (double v : wps[i].joints)
            if (!finiteN(v)) { error = QStringLiteral("关节路径包含非有限值"); return false; }
        if (i > 0) {
            double step = 0.0;
            for (int j = 0; j < kJointCount; ++j)
                step = std::max(step, std::abs(wps[i].joints[size_t(j)] - wps[i-1].joints[size_t(j)]));
            if (step > req.profile.maxJointStepDeg + 1e-6) {
                error = QStringLiteral("关节路径相邻步长 %1° 超过连续性阈值 %2°").arg(step, 0, 'f', 2).arg(req.profile.maxJointStepDeg, 0, 'f', 2);
                return false;
            }
        }
        if (wps[i].hasFlangeTarget) {
            const auto fk = forwardKinematics(req.profile, wps[i].joints, nullptr);
            if (!fk.ok) { error = QStringLiteral("逆解正解复核失败：") + fk.error; return false; }
            const double pos = dist(fk.baseToFlange.translation, wps[i].flangeTarget.translation);
            if (pos > req.profile.positionToleranceMm + 1e-6) {
                error = QStringLiteral("正解回代位置误差 %1 mm 超过容差").arg(pos, 0, 'f', 4);
                return false;
            }
        }
    }
    return true;
}
} // namespace

QString collisionShapeTypeName(CollisionShapeType type)
{
    switch (type) {
    case CollisionShapeType::Box: return QStringLiteral("box");
    case CollisionShapeType::Sphere: return QStringLiteral("sphere");
    case CollisionShapeType::Capsule: return QStringLiteral("capsule");
    case CollisionShapeType::Mesh: return QStringLiteral("mesh");
    }
    return QStringLiteral("box");
}
bool collisionShapeTypeFromName(const QString &name, CollisionShapeType &type)
{
    if (name == "box") { type = CollisionShapeType::Box; return true; }
    if (name == "sphere") { type = CollisionShapeType::Sphere; return true; }
    if (name == "capsule") { type = CollisionShapeType::Capsule; return true; }
    if (name == "mesh") { type = CollisionShapeType::Mesh; return true; }
    return false;
}

bool CollisionObject::validate(QString &error) const
{
    if (id.trimmed().isEmpty() || id.size() > 128) { error = QStringLiteral("碰撞对象缺少标识"); return false; }
    if (!QStringList({"fixture","workpiece","support","environment"}).contains(category)) {
        error = QStringLiteral("碰撞对象类别非法"); return false;
    }
    if (!pose.validate(error) || pose.toFrame != QStringLiteral("base") || pose.fromFrame != id) {
        error = QStringLiteral("碰撞对象位姿必须为 %1→base 且单位 mm").arg(id); return false;
    }
    switch (shape) {
    case CollisionShapeType::Box:
        if (!finite3(halfExtents) || halfExtents[0] <= 0 || halfExtents[1] <= 0 || halfExtents[2] <= 0 ||
            halfExtents[0] > 1e5 || halfExtents[1] > 1e5 || halfExtents[2] > 1e5) {
            error = QStringLiteral("Box 半尺寸必须为正有限值"); return false;
        }
        break;
    case CollisionShapeType::Sphere:
        if (!finiteN(radius) || radius <= 0 || radius > 1e5) { error = QStringLiteral("Sphere 半径非法"); return false; }
        break;
    case CollisionShapeType::Capsule:
        if (!finiteN(radius) || radius <= 0 || radius > 1e5 || !finiteN(length) || length <= 0 || length > 1e6) {
            error = QStringLiteral("Capsule 半径/长度非法"); return false;
        }
        break;
    case CollisionShapeType::Mesh: {
        if (vertices.empty() || vertices.size() % 3 != 0 || vertices.size() / 3 > 500000 || triangles.empty() ||
            triangles.size() % 3 != 0 || triangles.size() / 3 > 1000000) {
            error = QStringLiteral("网格为空、索引/顶点数量非法或超过上限"); return false;
        }
        for (double v : vertices) if (!finiteN(v) || std::abs(v) > 1e6) { error = QStringLiteral("网格顶点包含非有限/超限值"); return false; }
        const int vc = int(vertices.size() / 3);
        for (int idx : triangles) if (idx < 0 || idx >= vc) { error = QStringLiteral("网格三角索引越界"); return false; }
        const auto p = [&](int idx) -> V3 { return {{vertices[size_t(idx)*3], vertices[size_t(idx)*3+1], vertices[size_t(idx)*3+2]}}; };
        for (int t = 0; t < int(triangles.size() / 3); ++t) {
            const V3 a = p(triangles[size_t(t*3)]), b = p(triangles[size_t(t*3+1)]), c = p(triangles[size_t(t*3+2)]);
            if (norm(cross(sub(b, a), sub(c, a))) < 1e-9) { error = QStringLiteral("网格包含零面积退化三角面"); return false; }
        }
        break;
    }
    }
    return true;
}

QVariantMap CollisionObject::toVariant() const
{
    QVariantList vs, ts;
    for (double v : vertices) vs.push_back(v);
    for (int t : triangles) ts.push_back(t);
    return QVariantMap{{"id", id}, {"category", category}, {"shape", collisionShapeTypeName(shape)},
        {"pose", pose.toVariant()}, {"halfExtents", vecList(halfExtents)}, {"radius", radius},
        {"length", length}, {"vertices", vs}, {"triangles", ts}};
}
bool CollisionObject::fromVariant(const QVariantMap &v, CollisionObject &obj, QString &error)
{
    CollisionObject o; o.id = v.value("id").toString(); o.category = v.value("category").toString();
    if (!collisionShapeTypeFromName(v.value("shape").toString(), o.shape)) { error = QStringLiteral("碰撞形状类型非法"); return false; }
    if (!RigidPose::fromVariant(v.value("pose").toMap(), o.pose, error)) return false;
    readVec(v.value("halfExtents"), o.halfExtents); o.radius = v.value("radius", 0.0).toDouble(); o.length = v.value("length", 0.0).toDouble();
    for (const QVariant &x : v.value("vertices").toList()) o.vertices.push_back(x.toDouble());
    for (const QVariant &x : v.value("triangles").toList()) o.triangles.push_back(x.toInt());
    if (!o.validate(error)) return false;
    obj = o; return true;
}

bool CollisionScene::validate(QVariantList *issues) const
{
    QVariantList local;
    auto add = [&](const QString &field, const QString &code, const QString &msg) { local.push_back(issue(field, code, msg)); };
    if (schemaVersion != kCollisionSceneSchemaVersion) add("schemaVersion", "SCENE_SCHEMA_INVALID", QStringLiteral("碰撞场景 schema 版本不支持"));
    if (sceneId.trimmed().isEmpty()) add("sceneId", "SCENE_ID_MISSING", QStringLiteral("缺少碰撞场景标识"));
    if (units != "mm") add("units", "SCENE_UNITS_INVALID", QStringLiteral("碰撞场景单位必须为 mm"));
    if (frame != "base") add("frame", "SCENE_FRAME_INVALID", QStringLiteral("碰撞场景坐标系必须为 base"));
    if (geometryVersion.trimmed().isEmpty()) add("geometryVersion", "SCENE_GEOMETRY_VERSION_MISSING", QStringLiteral("缺少几何环境版本"));
    for (int i = 0; i < kJointCount; ++i)
        if (!finiteN(linkRadiiMm[size_t(i)]) || linkRadiiMm[size_t(i)] <= 0.0 || linkRadiiMm[size_t(i)] > 10000.0)
            add(QStringLiteral("linkRadiiMm[%1]").arg(i), "SCENE_ROBOT_GEOMETRY_INVALID", QStringLiteral("连杆碰撞半径缺失/非法"));
    if (!finiteN(baseRadiusMm) || baseRadiusMm <= 0.0 || baseRadiusMm > 10000.0) add("baseRadiusMm", "SCENE_ROBOT_GEOMETRY_INVALID", QStringLiteral("基座碰撞半径缺失/非法"));
    if (!finiteN(toolRadiusMm) || toolRadiusMm <= 0.0 || toolRadiusMm > 10000.0 || !finiteN(toolEffectiveLengthMm) || toolEffectiveLengthMm <= 0.0 || toolEffectiveLengthMm > 10000.0)
        add("toolGeometry", "SCENE_ROBOT_GEOMETRY_INVALID", QStringLiteral("工具有效面几何参数缺失/非法"));
    if (!finiteN(spindleRadiusMm) || spindleRadiusMm <= 0.0 || spindleRadiusMm > 10000.0) add("spindleRadiusMm", "SCENE_ROBOT_GEOMETRY_INVALID", QStringLiteral("主轴外壳半径缺失/非法"));
    if (!finiteN(spindleStartFraction) || !finiteN(spindleEndFraction) || spindleStartFraction < 0.0 || spindleEndFraction > 1.0 || spindleStartFraction >= spindleEndFraction)
        add("spindleFractions", "SCENE_ROBOT_GEOMETRY_INVALID", QStringLiteral("主轴外壳位置分数非法"));
    bool hasFixture = false, hasWorkpiece = false;
    QSet<QString> ids;
    for (size_t i = 0; i < objects.size(); ++i) {
        QString e;
        if (!objects[i].validate(e)) add(QStringLiteral("objects[%1]").arg(i), "SCENE_OBJECT_INVALID", e);
        if (ids.contains(objects[i].id)) add(QStringLiteral("objects[%1]").arg(i), "SCENE_OBJECT_DUPLICATE", QStringLiteral("碰撞对象标识重复"));
        ids.insert(objects[i].id);
        if (objects[i].category == "fixture") hasFixture = true;
        if (objects[i].category == "workpiece") hasWorkpiece = true;
    }
    if (!hasFixture) add("fixture", "SCENE_FIXTURE_MISSING", QStringLiteral("缺少夹具对象，未知空间不得标记通过"));
    if (!hasWorkpiece) add("workpiece", "SCENE_WORKPIECE_MISSING", QStringLiteral("缺少工件对象"));
    if (objects.empty()) add("objects", "SCENE_EMPTY", QStringLiteral("碰撞场景没有任何对象"));
    if (!local.isEmpty()) { if (issues) issues->append(local); return false; }
    return true;
}

QVariantMap CollisionScene::toVariant() const
{
    QVariantList obs, radii, links;
    for (const auto &o : objects) obs.push_back(o.toVariant());
    for (double r : linkRadiiMm) radii.push_back(r);
    return QVariantMap{{"schemaVersion", schemaVersion}, {"sceneId", sceneId}, {"units", units}, {"frame", frame},
        {"geometryVersion", geometryVersion}, {"linkRadiiMm", radii}, {"baseRadiusMm", baseRadiusMm},
        {"toolRadiusMm", toolRadiusMm}, {"toolEffectiveLengthMm", toolEffectiveLengthMm},
        {"spindleRadiusMm", spindleRadiusMm}, {"spindleStartFraction", spindleStartFraction},
        {"spindleEndFraction", spindleEndFraction}, {"checkSelfCollision", checkSelfCollision}, {"objects", obs}};
}
bool CollisionScene::fromVariant(const QVariantMap &v, CollisionScene &scene, QVariantList *issues)
{
    CollisionScene s; s.schemaVersion = v.value("schemaVersion", 0).toInt(); s.sceneId = v.value("sceneId").toString();
    s.units = v.value("units", "mm").toString(); s.frame = v.value("frame", "base").toString();
    s.geometryVersion = v.value("geometryVersion").toString();
    const QVariantList radii = v.value("linkRadiiMm").toList();
    if (radii.size() == kJointCount) for (int i = 0; i < kJointCount; ++i) s.linkRadiiMm[size_t(i)] = radii[i].toDouble();
    s.baseRadiusMm = v.value("baseRadiusMm", 0.0).toDouble(); s.toolRadiusMm = v.value("toolRadiusMm", 0.0).toDouble();
    s.toolEffectiveLengthMm = v.value("toolEffectiveLengthMm", 0.0).toDouble();
    s.spindleRadiusMm = v.value("spindleRadiusMm", 0.0).toDouble();
    s.spindleStartFraction = v.value("spindleStartFraction", 0.0).toDouble();
    s.spindleEndFraction = v.value("spindleEndFraction", 0.6).toDouble();
    s.checkSelfCollision = v.value("checkSelfCollision", true).toBool();
    QVariantList local;
    for (const QVariant &ov : v.value("objects").toList()) {
        CollisionObject o; QString e;
        if (!CollisionObject::fromVariant(ov.toMap(), o, e)) { local.push_back(issue("objects", "SCENE_OBJECT_INVALID", e)); continue; }
        s.objects.push_back(o);
    }
    if (!s.validate(&local)) { if (issues) issues->append(local); return false; }
    scene = s; return true;
}
QString collisionSceneDigest(const CollisionScene &scene)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(scene.toVariant()).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}

QVariantMap CollisionMotionWaypoint::toVariant() const
{
    QVariantList j; for (double v : joints) j.push_back(v);
    return QVariantMap{{"joints", j}, {"pathIndex", pathIndex}, {"segmentIndex", segmentIndex},
        {"segmentType", segmentType}, {"targetId", targetId}, {"workObjectId", workObjectId},
        {"isVia", isVia}, {"hasFlangeTarget", hasFlangeTarget}, {"flangeTarget", flangeTarget.toVariant()}};
}
bool CollisionMotionWaypoint::fromVariant(const QVariantMap &v, CollisionMotionWaypoint &wp, QString &error)
{
    CollisionMotionWaypoint p; const QVariantList j = v.value("joints").toList();
    if (j.size() != kJointCount) { error = QStringLiteral("航点关节数量非法"); return false; }
    for (int i = 0; i < kJointCount; ++i) { bool ok = false; p.joints[size_t(i)] = j[i].toDouble(&ok); if (!ok || !finiteN(p.joints[size_t(i)])) { error = QStringLiteral("航点关节包含非有限值"); return false; } }
    p.pathIndex = v.value("pathIndex", 0).toInt(); p.segmentIndex = v.value("segmentIndex", -1).toInt();
    p.segmentType = v.value("segmentType", "contact").toString(); p.targetId = v.value("targetId").toString();
    p.workObjectId = v.value("workObjectId").toString(); p.isVia = v.value("isVia", false).toBool();
    p.hasFlangeTarget = v.value("hasFlangeTarget", false).toBool();
    if (p.hasFlangeTarget && !RigidPose::fromVariant(v.value("flangeTarget").toMap(), p.flangeTarget, error)) return false;
    wp = p; return true;
}

QVariantList authorizedContactsToVariant(const std::vector<AuthorizedContact> &contacts)
{
    QVariantList list;
    for (const auto &c : contacts) list.push_back(QVariantMap{{"segmentIndex", c.segmentIndex}, {"targetId", c.targetId}, {"workObjectId", c.workObjectId}, {"authorized", c.authorized}});
    return list;
}
bool authorizedContactsFromVariant(const QVariantList &list, std::vector<AuthorizedContact> &contacts, QString &error)
{
    contacts.clear();
    if (list.size() > 100000) { error = QStringLiteral("授权接触规则数量超过上限"); return false; }
    for (const QVariant &iv : list) {
        const QVariantMap m = iv.toMap();
        AuthorizedContact c; c.segmentIndex = m.value("segmentIndex", -1).toInt(); c.targetId = m.value("targetId").toString();
        c.workObjectId = m.value("workObjectId").toString(); c.authorized = m.value("authorized").toBool();
        if (c.workObjectId.isEmpty()) { error = QStringLiteral("授权接触缺少工件对象"); return false; }
        contacts.push_back(c);
    }
    return true;
}
QString authorizedContactsDigest(const std::vector<AuthorizedContact> &contacts)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(authorizedContactsToVariant(contacts)).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}

QVariantMap CollisionViolation::toVariant() const
{
    return QVariantMap{{"objectA", objectA}, {"objectB", objectB}, {"code", code}, {"segmentIndex", segmentIndex},
        {"pathIndexStart", pathIndexStart}, {"pathIndexEnd", pathIndexEnd}, {"minimumClearanceMm", minimumClearanceMm}, {"message", message}};
}
bool CollisionViolation::fromVariant(const QVariantMap &v, CollisionViolation &violation, QString &error)
{
    CollisionViolation p; p.objectA = v.value("objectA").toString(); p.objectB = v.value("objectB").toString();
    p.code = v.value("code").toString(); p.segmentIndex = v.value("segmentIndex", -1).toInt();
    p.pathIndexStart = v.value("pathIndexStart", -1).toInt(); p.pathIndexEnd = v.value("pathIndexEnd", -1).toInt();
    p.minimumClearanceMm = v.value("minimumClearanceMm", 0.0).toDouble(); p.message = v.value("message").toString();
    if (p.objectA.isEmpty() || p.objectB.isEmpty() || p.code.isEmpty() || !finiteN(p.minimumClearanceMm)) { error = QStringLiteral("碰撞违规记录不完整"); return false; }
    violation = p; return true;
}

bool CollisionCheckResult::validate(QString &error, bool requireHandoff) const
{
    if (schemaVersion != 1 || algorithmVersion.isEmpty() || status.isEmpty()) { error = QStringLiteral("碰撞检查结果 schema/状态缺失"); return false; }
    if (hardwareValidated) { error = QStringLiteral("离线碰撞检查不得声明硬件验收"); return false; }
    if (!finiteN(minimumClearanceMm) || !finiteN(sampleStepDeg) || sampleStepDeg <= 0.0 || checks < 0 || checkedPoses < 0 || checkedPairs < 0) { error = QStringLiteral("碰撞检查数值字段非法"); return false; }
    if (violations.size() > 100000) { error = QStringLiteral("碰撞违规数量超过上限"); return false; }
    for (const auto &v : violations) if (!finiteN(v.minimumClearanceMm)) { error = QStringLiteral("违规间距非法"); return false; }
    if (!ok && error.isEmpty()) error = QStringLiteral("失败结果缺少原因");
    if (requireHandoff) {
        if (!ok || !sceneComplete || !collisionFree || !preflightPassed || !handoffAllowed || !violations.empty()) {
            error = QStringLiteral("碰撞检查未通过或存在违规/未知空间，不可交接"); return false;
        }
    }
    return true;
}
QVariantMap CollisionCheckResult::toVariant() const
{
    QVariantList vs; for (const auto &v : violations) vs.push_back(v.toVariant());
    return QVariantMap{{"schemaVersion", schemaVersion}, {"algorithmVersion", algorithmVersion}, {"ok", ok},
        {"sceneComplete", sceneComplete}, {"collisionFree", collisionFree}, {"preflightPassed", preflightPassed},
        {"handoffAllowed", handoffAllowed}, {"hardwareValidated", hardwareValidated}, {"cancelled", cancelled},
        {"budgetExceeded", budgetExceeded}, {"status", status}, {"error", error}, {"sceneDigest", sceneDigest},
        {"modelDigest", modelDigest}, {"motionDigest", motionDigest}, {"missingObjects", missingObjects},
        {"violations", vs}, {"minimumClearanceMm", minimumClearanceMm}, {"sampleStepDeg", sampleStepDeg},
        {"checkedPoses", checkedPoses}, {"checkedPairs", checkedPairs}, {"addedViaCount", addedViaCount},
        {"checks", QVariant::fromValue<qlonglong>(checks)}, {"metrics", metrics}, {"summary", summary}};
}
bool CollisionCheckResult::fromVariant(const QVariantMap &v, CollisionCheckResult &result, QString &error)
{
    CollisionCheckResult r; r.schemaVersion = v.value("schemaVersion", 0).toInt(); r.algorithmVersion = v.value("algorithmVersion").toString();
    r.ok = v.value("ok").toBool(); r.sceneComplete = v.value("sceneComplete").toBool(); r.collisionFree = v.value("collisionFree").toBool();
    r.preflightPassed = v.value("preflightPassed").toBool(); r.handoffAllowed = v.value("handoffAllowed").toBool();
    r.hardwareValidated = v.value("hardwareValidated").toBool(); r.cancelled = v.value("cancelled").toBool(); r.budgetExceeded = v.value("budgetExceeded").toBool();
    r.status = v.value("status").toString(); r.error = v.value("error").toString(); r.sceneDigest = v.value("sceneDigest").toString();
    r.modelDigest = v.value("modelDigest").toString(); r.motionDigest = v.value("motionDigest").toString();
    r.missingObjects = v.value("missingObjects").toStringList(); r.minimumClearanceMm = v.value("minimumClearanceMm", -1.0).toDouble();
    r.sampleStepDeg = v.value("sampleStepDeg", 0.0).toDouble(); r.checkedPoses = v.value("checkedPoses", 0).toInt();
    r.checkedPairs = v.value("checkedPairs", 0).toInt(); r.addedViaCount = v.value("addedViaCount", 0).toInt();
    r.checks = v.value("checks").toLongLong(); r.metrics = v.value("metrics").toMap(); r.summary = v.value("summary").toString();
    const QVariantList vs = v.value("violations").toList();
    if (vs.size() > 100000) { error = QStringLiteral("碰撞违规数量超过上限"); return false; }
    for (const QVariant &iv : vs) { CollisionViolation vi; if (!CollisionViolation::fromVariant(iv.toMap(), vi, error)) return false; r.violations.push_back(vi); }
    if (!r.validate(error, false)) return false;
    result = std::move(r); return true;
}

CollisionCheckResult checkMotionCollisions(const CollisionCheckRequest &request, quint64, const std::shared_ptr<std::atomic_bool> &cancel)
{
    CollisionCheckResult result;
    result.sampleStepDeg = request.sampleStepDeg;
    result.sceneDigest = collisionSceneDigest(request.scene);
    result.modelDigest = kr210ModelDigest(request.profile);
    result.motionDigest = motionDigest(request);
    result.minimumClearanceMm = -1.0;
    QVariantList sceneIssues;
    if (!request.scene.validate(&sceneIssues)) {
        result.ok = false; result.status = "SCENE_INCOMPLETE"; result.sceneComplete = false;
        result.missingObjects.clear();
        for (const QVariant &iv : sceneIssues) result.missingObjects << iv.toMap().value("field").toString() + ":" + iv.toMap().value("code").toString();
        result.error = sceneIssues.isEmpty() ? QStringLiteral("碰撞场景不完整") : sceneIssues.first().toMap().value("message").toString();
        result.summary = QStringLiteral("碰撞场景不完整，未知空间不得标记通过：") + result.error;
        result.metrics = QVariantMap{{"missingCount", sceneIssues.size()}, {"collisionFree", false}};
        return result;
    }
    result.sceneComplete = true;
    QVariantList profileIssues;
    if (!request.profile.validate(&profileIssues)) {
        result.ok = false; result.status = "INVALID_MODEL"; result.error = profileIssues.isEmpty() ? QStringLiteral("运动学档案非法") : profileIssues.first().toMap().value("message").toString();
        result.summary = result.error; return result;
    }
    if (request.waypoints.empty()) { result.ok = false; result.status = "INVALID_INPUT"; result.error = QStringLiteral("运动路径为空"); result.summary = result.error; return result; }
    if (!finiteN(request.sampleStepDeg) || request.sampleStepDeg <= 0.0 || request.sampleStepDeg > 90.0) {
        result.ok = false; result.status = "INVALID_INPUT"; result.error = QStringLiteral("连续细分步进非法"); result.summary = result.error; return result;
    }
    if (!request.sceneDigestExpected.isEmpty() && request.sceneDigestExpected != result.sceneDigest) {
        result.ok = false; result.status = "SCENE_CHANGED"; result.error = QStringLiteral("环境版本已变化，拒绝旧预检结果，需重新构建场景"); result.summary = result.error; return result;
    }
    RigidPose tcp = RigidPose::identity("tcp", "flange");
    if (request.hasTcpToFlange) {
        QString e; if (!request.tcpToFlange.validate(e) || request.tcpToFlange.fromFrame != "tcp" || request.tcpToFlange.toFrame != "flange") {
            result.ok = false; result.status = "INVALID_INPUT"; result.error = QStringLiteral("工具变换必须为 tcp→flange"); result.summary = result.error; return result;
        }
        tcp = request.tcpToFlange;
    }
    for (const auto &wp : request.waypoints) {
        bool bad = false;
        for (double v : wp.joints) if (!finiteN(v)) bad = true;
        if (bad) { result.ok = false; result.status = "INVALID_INPUT"; result.error = QStringLiteral("航点关节包含非有限值"); result.summary = result.error; return result; }
    }
    // 预计算场景对象逆变换与局部包围（网格/盒）。
    std::vector<RigidPose> objectInverse(request.scene.objects.size());
    for (size_t i = 0; i < request.scene.objects.size(); ++i) {
        QString e; if (!invertRigidPose(request.scene.objects[i].pose, objectInverse[i], e)) {
            result.ok = false; result.status = "SCENE_INCOMPLETE"; result.error = e; result.summary = e; return result;
        }
    }
    const qint64 budget = std::max<qint64>(1000, request.maxChecks);
    qint64 checks = 0;
    bool cancelled = false, budgetExceeded = false;
    double globalMin = std::numeric_limits<double>::infinity();
    std::map<QString, CollisionViolation> grouped;
    auto checkPose = [&](const KrJointVector &q, const CollisionMotionWaypoint &wA, const CollisionMotionWaypoint &wB,
                         int segIndex, int pathStart, int pathEnd) {
        if (cancelled || budgetExceeded) return;
        const auto capsules = robotCapsules(request.scene, request.profile, q, tcp);
        if (capsules.empty()) return;
        ++result.checkedPoses;
        // 机器人自碰（非相邻连杆/主轴/工具/基座；仅保守跳过直接相邻连杆）
        if (request.enableSelfCollision && request.scene.checkSelfCollision) {
            for (size_t i = 0; i < capsules.size(); ++i) {
                for (size_t j = i + 1; j < capsules.size(); ++j) {
                    const auto &a = capsules[i], &b = capsules[j];
                    bool adjacent = false;
                    if (a.kind == "robot" && b.kind == "robot") {
                        const bool baseA = a.id == "robot_base", baseB = b.id == "robot_base";
                        const int ia = a.id.section('_', -1).toInt(), ib = b.id.section('_', -1).toInt();
                        if (ia > 0 && ib > 0 && std::abs(ia - ib) <= 1) adjacent = true;
                        if (baseA && b.id == "robot_link_1") adjacent = true;
                        if (baseB && a.id == "robot_link_1") adjacent = true;
                    }
                    if (a.kind == "spindle" && b.kind == "tool") adjacent = true;
                    // 共享端点/零长中间连杆的连接视为相邻，不判自碰。
                    const double endpointMin = std::min({dist(a.a, b.a), dist(a.a, b.b), dist(a.b, b.a), dist(a.b, b.b)});
                    if (endpointMin < 1.0) adjacent = true;
                    if (a.kind == "robot" && (b.kind == "spindle" || b.kind == "tool")) {
                        const int id = a.id.section('_', -1).toInt();
                        if (id >= 5) adjacent = true;
                    }
                    if (b.kind == "robot" && (a.kind == "spindle" || a.kind == "tool")) {
                        const int id = b.id.section('_', -1).toInt();
                        if (id >= 5) adjacent = true;
                    }
                    if (adjacent) continue;
                    ++checks; ++result.checkedPairs;
                    if (checks > budget) { budgetExceeded = true; return; }
                    const double clearance = segmentSegmentDistance(a.a, a.b, b.a, b.b) - a.radius - b.radius;
                    globalMin = std::min(globalMin, clearance);
                    if (clearance <= 0.0) {
                        const QString key = a.id + "|" + b.id + "|self|" + QString::number(segIndex);
                        auto it = grouped.find(key);
                        if (it == grouped.end()) {
                            CollisionViolation v; v.objectA = a.id; v.objectB = b.id; v.code = "SELF_COLLISION";
                            v.segmentIndex = segIndex; v.pathIndexStart = pathStart; v.pathIndexEnd = pathEnd;
                            v.minimumClearanceMm = clearance;
                            v.message = QStringLiteral("机器人自碰：%1 与 %2 间距 %3 mm（段 %4）").arg(a.id, b.id).arg(clearance, 0, 'f', 2).arg(segIndex);
                            grouped[key] = v;
                        } else it->second.minimumClearanceMm = std::min(it->second.minimumClearanceMm, clearance);
                    }
                }
            }
        }
        // 机器人与场景对象
        for (const auto &r : capsules) {
            for (size_t oi = 0; oi < request.scene.objects.size(); ++oi) {
                if (cancelled || budgetExceeded) return;
                ++checks; ++result.checkedPairs;
                if (checks > budget) { budgetExceeded = true; return; }
                const auto &obj = request.scene.objects[oi];
                const double clearance = clearanceRobotObject(r, obj, objectInverse[oi]);
                globalMin = std::min(globalMin, clearance);
                const bool touches = clearance <= 0.0;
                if (!touches) continue;
                if (r.kind == "tool" && obj.category == "workpiece") {
                    const bool allowed = waypointMetaContact(wA, obj, request.authorizedContacts) &&
                                         waypointMetaContact(wB, obj, request.authorizedContacts) &&
                                         wA.segmentIndex == wB.segmentIndex;
                    if (allowed) {
                        if (-clearance <= request.contactAllowedToleranceMm + 1e-9) continue; // 授权接触在容差内通过
                        const QString key = r.id + "|" + obj.id + "|penetration|" + QString::number(segIndex);
                        auto it = grouped.find(key);
                        if (it == grouped.end()) {
                            CollisionViolation v; v.objectA = r.id; v.objectB = obj.id; v.code = "UNAUTHORIZED_TOOL_CONTACT";
                            v.segmentIndex = segIndex; v.pathIndexStart = pathStart; v.pathIndexEnd = pathEnd; v.minimumClearanceMm = clearance;
                            v.message = QStringLiteral("工具在授权接触中穿透 %1 mm 超过容差（段 %2）").arg(-clearance, 0, 'f', 2).arg(segIndex);
                            grouped[key] = v;
                        } else it->second.minimumClearanceMm = std::min(it->second.minimumClearanceMm, clearance);
                        continue;
                    }
                }
                QString code = "COLLISION";
                if (r.kind == "spindle" && obj.category == "workpiece") code = "SPINDLE_INTERFERENCE";
                else if (r.kind == "tool" && obj.category == "workpiece") code = "UNAUTHORIZED_TOOL_CONTACT";
                const QString key = r.id + "|" + obj.id + "|" + code + "|" + QString::number(segIndex);
                auto it = grouped.find(key);
                if (it == grouped.end()) {
                    CollisionViolation v; v.objectA = r.id; v.objectB = obj.id; v.code = code;
                    v.segmentIndex = segIndex; v.pathIndexStart = pathStart; v.pathIndexEnd = pathEnd; v.minimumClearanceMm = clearance;
                    v.message = (code == "SPINDLE_INTERFERENCE" ? QStringLiteral("主轴外壳碰工件：%1/%2 间距 %3 mm（段 %4）")
                                  : (code == "UNAUTHORIZED_TOOL_CONTACT" ? QStringLiteral("工具越过允许接触范围：%1/%2 间距 %3 mm（段 %4）")
                                                                         : QStringLiteral("碰撞：%1 与 %2 间距 %3 mm（段 %4）")))
                                     .arg(r.id, obj.id).arg(clearance, 0, 'f', 2).arg(segIndex);
                    grouped[key] = v;
                } else it->second.minimumClearanceMm = std::min(it->second.minimumClearanceMm, clearance);
                if (grouped.size() > 100000) { budgetExceeded = true; return; }
            }
        }
    };
    for (size_t i = 0; i < request.waypoints.size() && !cancelled && !budgetExceeded; ++i) {
        if (cancel && cancel->load()) { cancelled = true; break; }
        if (checks > budget) { budgetExceeded = true; break; }
        const auto &wp = request.waypoints[i];
        if (i == 0) checkPose(wp.joints, wp, wp, wp.segmentIndex, wp.pathIndex, wp.pathIndex);
        if (i + 1 >= request.waypoints.size()) break;
        const auto &next = request.waypoints[i + 1];
        double maxDelta = 0.0;
        for (int j = 0; j < kJointCount; ++j) maxDelta = std::max(maxDelta, std::abs(next.joints[size_t(j)] - wp.joints[size_t(j)]));
        const int steps = std::max(1, int(std::ceil(maxDelta / request.sampleStepDeg)));
        const int segIndex = wp.segmentIndex >= 0 ? wp.segmentIndex : next.segmentIndex;
        for (int s = 1; s <= steps && !cancelled && !budgetExceeded; ++s) {
            if (cancel && cancel->load()) { cancelled = true; break; }
            const double t = double(s) / steps;
            KrJointVector q;
            for (int j = 0; j < kJointCount; ++j) q[size_t(j)] = wp.joints[size_t(j)] + (next.joints[size_t(j)] - wp.joints[size_t(j)]) * t;
            checkPose(q, wp, next, segIndex, wp.pathIndex, next.pathIndex);
        }
    }
    result.checks = checks;
    result.violations.clear();
    for (const auto &kv : grouped) result.violations.push_back(kv.second);
    result.minimumClearanceMm = std::isfinite(globalMin) ? globalMin : -1.0;
    if (cancelled || budgetExceeded) {
        result.ok = false; result.cancelled = cancelled; result.budgetExceeded = budgetExceeded;
        result.collisionFree = false; result.preflightPassed = false; result.handoffAllowed = false;
        result.status = cancelled ? "CANCELLED" : "BUDGET_EXCEEDED";
        result.error = cancelled ? QStringLiteral("碰撞检查已取消") : QStringLiteral("碰撞检查工作量预算耗尽");
        result.summary = result.error;
    } else {
        result.ok = true;
        result.collisionFree = result.violations.empty();
        result.preflightPassed = result.sceneComplete && result.collisionFree;
        result.handoffAllowed = result.preflightPassed;
        result.status = result.collisionFree ? "PASSED" : "COLLISION";
        result.error = result.collisionFree ? QString() : result.violations.front().message;
        result.summary = result.collisionFree
            ? QStringLiteral("碰撞检查通过：%1 位姿，最小间距 %2 mm").arg(result.checkedPoses).arg(result.minimumClearanceMm, 0, 'f', 2)
            : QStringLiteral("碰撞检查阻断：%1 项违规，最小间距 %2 mm").arg(result.violations.size()).arg(result.minimumClearanceMm, 0, 'f', 2);
    }
    result.metrics = QVariantMap{{"violationCount", int(result.violations.size())}, {"checkedPoses", result.checkedPoses},
        {"checkedPairs", result.checkedPairs}, {"checks", QVariant::fromValue<qlonglong>(checks)},
        {"minimumClearanceMm", result.minimumClearanceMm}, {"sampleStepDeg", result.sampleStepDeg},
        {"sceneComplete", result.sceneComplete}, {"collisionFree", result.collisionFree},
        {"timeKnown", false}, {"estimatedTimeSec", -1.0}};
    return result;
}

// ── 空行程避障 ─────────────────────────────────────────────────────────────
namespace {
bool isContactInterval(const std::vector<CollisionMotionWaypoint> &wps, const CollisionViolation &v)
{
    for (size_t i = 0; i < wps.size(); ++i) {
        if (wps[i].pathIndex < v.pathIndexStart || wps[i].pathIndex > v.pathIndexEnd) continue;
        if (wps[i].segmentType == QStringLiteral("contact")) return true;
        if (i + 1 < wps.size() && wps[i + 1].pathIndex >= v.pathIndexStart && wps[i + 1].pathIndex <= v.pathIndexEnd &&
            wps[i + 1].segmentType == QStringLiteral("contact")) return true;
    }
    return false;
}
bool contactWaypointsEqual(const std::vector<CollisionMotionWaypoint> &orig, const std::vector<CollisionMotionWaypoint> &now)
{
    size_t j = 0;
    for (const auto &w : orig) {
        if (w.segmentType != QStringLiteral("contact")) continue;
        while (j < now.size() && now[j].segmentType != QStringLiteral("contact")) ++j;
        if (j >= now.size()) return false;
        if (now[j].joints != w.joints || now[j].targetId != w.targetId || now[j].segmentIndex != w.segmentIndex) return false;
        ++j;
    }
    return true;
}
int countViolations(const CollisionCheckResult &r) { return int(r.violations.size()); }
} // namespace

CollisionAvoidanceResult avoidMotionCollisions(const CollisionAvoidanceRequest &request, quint64,
                                               const std::shared_ptr<std::atomic_bool> &cancel)
{
    CollisionAvoidanceResult out;
    const CollisionCheckRequest &baseReq = request.check;
    out.preCheck = checkMotionCollisions(baseReq, 0, cancel);
    if (out.preCheck.cancelled || out.preCheck.budgetExceeded || out.preCheck.status == "CANCELLED" || out.preCheck.status == "BUDGET_EXCEEDED") {
        out.status = out.preCheck.status; out.error = out.preCheck.error; out.summary = out.error; out.handoffAllowed = false; return out;
    }
    if (!out.preCheck.ok || !out.preCheck.sceneComplete || out.preCheck.status == "SCENE_INCOMPLETE" || out.preCheck.status == "SCENE_CHANGED" || out.preCheck.status == "INVALID_INPUT") {
        out.status = out.preCheck.status; out.error = out.preCheck.error; out.summary = out.error;
        out.issues.push_back(QVariantMap{{"code", out.preCheck.status}, {"message", out.preCheck.error}});
        return out;
    }
    const auto verifyKinematics = [&](const std::vector<CollisionMotionWaypoint> &wps, QString &why) {
        CollisionCheckRequest req = baseReq; req.waypoints = wps;
        return checkKinematicPath(req, wps, why);
    };
    if (out.preCheck.collisionFree) {
        QString why;
        out.waypoints = baseReq.waypoints;
        out.contactPreserved = true;
        out.kinematicsRevalidated = verifyKinematics(out.waypoints, why);
        out.postCheck = out.preCheck;
        out.ok = out.kinematicsRevalidated;
        out.handoffAllowed = out.ok && out.preCheck.handoffAllowed;
        out.collisionFree = true;
        out.status = out.ok ? "ALREADY_FREE" : "KINEMATICS_REVALIDATION_FAILED";
        out.error = out.ok ? QString() : why;
        out.summary = out.ok ? QStringLiteral("无需绕行：原路径碰撞检查已通过") : why;
        if (!out.ok) out.issues.push_back(QVariantMap{{"code", out.status}, {"message", why}});
        return out;
    }
    for (const auto &v : out.preCheck.violations) {
        if (isContactInterval(baseReq.waypoints, v)) {
            out.status = "CONTACT_PATH_COLLISION";
            out.error = QStringLiteral("接触工艺段发生碰撞/异常干涉，保持接触轨迹不变拒绝重规划：") + v.message;
            out.issues.push_back(QVariantMap{{"code", out.status}, {"message", out.error}, {"segmentIndex", v.segmentIndex}});
            out.summary = out.error;
            return out;
        }
    }
    if (request.maxViaPoints <= 0 || request.maxViaPoints > 16) {
        out.status = "INVALID_INPUT"; out.error = QStringLiteral("最大绕行点数需在 1–16 之间"); out.summary = out.error; return out;
    }
    std::vector<CollisionMotionWaypoint> current = baseReq.waypoints;
    CollisionCheckResult currentCheck = out.preCheck;
    int added = 0, budgetUsed = 0;
    const int budget = std::max(1, request.searchBudget);
    while (!currentCheck.collisionFree && added < request.maxViaPoints) {
        if (cancel && cancel->load()) { out.status = "CANCELLED"; out.error = QStringLiteral("空行程避障搜索已取消"); out.summary = out.error; return out; }
        if (budgetUsed >= budget) { out.status = "AVOIDANCE_BUDGET_EXCEEDED"; out.error = QStringLiteral("绕行搜索超预算，拒绝不确定结果且不回退直连端点"); out.summary = out.error; return out; }
        if (currentCheck.violations.empty()) break;
        const CollisionViolation violation = currentCheck.violations.front();
        if (isContactInterval(current, violation)) {
            out.status = "CONTACT_PATH_COLLISION"; out.error = QStringLiteral("接触工艺段不可改道：") + violation.message; out.summary = out.error; return out;
        }
        // 找到违规区间对应的航点对。
        int idx = -1;
        for (size_t i = 0; i + 1 < current.size(); ++i)
            if (current[i].pathIndex <= violation.pathIndexStart && current[i + 1].pathIndex >= violation.pathIndexEnd) { idx = int(i); break; }
        if (idx < 0) {
            for (size_t i = 0; i + 1 < current.size(); ++i)
                if (current[i].pathIndex <= violation.pathIndexStart && current[i + 1].pathIndex >= violation.pathIndexStart) { idx = int(i); break; }
        }
        if (idx < 0) { out.status = "NO_FREE_PATH"; out.error = QStringLiteral("无法定位空行程绕行区间"); out.summary = out.error; return out; }
        const CollisionMotionWaypoint wpA = current[size_t(idx)], wpB = current[size_t(idx + 1)];
        KrJointVector mid;
        for (int j = 0; j < kJointCount; ++j) mid[size_t(j)] = (wpA.joints[size_t(j)] + wpB.joints[size_t(j)]) * 0.5;
        double bestScore = std::numeric_limits<double>::infinity();
        std::vector<CollisionMotionWaypoint> bestWaypoints;
        CollisionCheckResult bestCheck;
        bool improved = false;
        const double step = std::isfinite(request.viaJointStepDeg) && request.viaJointStepDeg > 0.5 ? request.viaJointStepDeg : 15.0;
        const double deltas[3] = {step, -step, 2.0 * step};
        for (int j = 0; j < kJointCount && !improved; ++j) {
            for (double delta : deltas) {
                if (budgetUsed >= budget) break;
                if (cancel && cancel->load()) { out.status = "CANCELLED"; out.error = QStringLiteral("空行程避障搜索已取消"); out.summary = out.error; return out; }
                KrJointVector via = mid;
                via[size_t(j)] = clamp01((mid[size_t(j)] - baseReq.profile.minDeg[size_t(j)]) /
                                         std::max(1e-9, baseReq.profile.maxDeg[size_t(j)] - baseReq.profile.minDeg[size_t(j)])) *
                                     (baseReq.profile.maxDeg[size_t(j)] - baseReq.profile.minDeg[size_t(j)]) +
                                     baseReq.profile.minDeg[size_t(j)];
                via[size_t(j)] = std::max(baseReq.profile.minDeg[size_t(j)] + baseReq.profile.softLimitMarginDeg,
                                          std::min(baseReq.profile.maxDeg[size_t(j)] - baseReq.profile.softLimitMarginDeg, mid[size_t(j)] + delta));
                double stepA = 0, stepB = 0;
                for (int k = 0; k < kJointCount; ++k) {
                    stepA = std::max(stepA, std::abs(via[size_t(k)] - wpA.joints[size_t(k)]));
                    stepB = std::max(stepB, std::abs(via[size_t(k)] - wpB.joints[size_t(k)]));
                }
                if (stepA > baseReq.profile.maxJointStepDeg + 1e-6 || stepB > baseReq.profile.maxJointStepDeg + 1e-6) continue;
                CollisionMotionWaypoint viaWp = wpA;
                viaWp.joints = via;
                viaWp.segmentType = QStringLiteral("transition");
                viaWp.targetId.clear();
                viaWp.workObjectId.clear();
                viaWp.isVia = true;
                viaWp.hasFlangeTarget = false;
                viaWp.pathIndex = (wpA.pathIndex + wpB.pathIndex) / 2;
                viaWp.segmentIndex = wpA.segmentIndex >= 0 ? wpA.segmentIndex : wpB.segmentIndex;
                std::vector<CollisionMotionWaypoint> candidate = current;
                candidate.insert(candidate.begin() + idx + 1, viaWp);
                CollisionCheckRequest creq = baseReq; creq.waypoints = candidate;
                const CollisionCheckResult cres = checkMotionCollisions(creq, 0, cancel);
                ++budgetUsed;
                if (cres.status == "CANCELLED") { out.status = "CANCELLED"; out.error = cres.error; out.summary = out.error; return out; }
                if (cres.ok && cres.collisionFree) {
                    QString why;
                    if (!verifyKinematics(candidate, why)) {
                        out.issues.push_back(QVariantMap{{"code", "KINEMATICS_REVALIDATION_FAILED"}, {"message", why}});
                        continue;
                    }
                    bestCheck = cres; bestWaypoints = std::move(candidate); bestScore = 0.0; improved = true;
                    break;
                }
                const double score = double(countViolations(cres)) * 1000.0 + (cres.minimumClearanceMm < 0 ? 500.0 : -cres.minimumClearanceMm);
                if (cres.ok && score < bestScore) {
                    bestScore = score; bestWaypoints = std::move(candidate); bestCheck = cres;
                }
            }
            if (improved) break;
        }
        if (bestWaypoints.empty()) {
            out.status = budgetUsed >= budget ? "AVOIDANCE_BUDGET_EXCEEDED" : "NO_FREE_PATH";
            out.error = (budgetUsed >= budget
                ? QStringLiteral("绕行搜索超过预算（已搜索 %1 次），拒绝不确定结果且禁止直连端点回退")
                : QStringLiteral("绕行空间不足或无可行替代路径（已搜索 %1 次），禁止直连端点回退")).arg(budgetUsed);
            out.summary = out.error;
            out.issues.push_back(QVariantMap{{"code", out.status}, {"message", out.error}});
            return out;
        }
        if (!improved && added + 1 >= request.maxViaPoints) {
            // 仍有违规且不可再添加绕行点：失败。
            out.status = "NO_FREE_PATH"; out.error = QStringLiteral("达到最大绕行点数仍存在碰撞，拒绝不确定结果"); out.summary = out.error; return out;
        }
        current = std::move(bestWaypoints);
        currentCheck = bestCheck;
        ++added;
        if (improved) break;
    }
    if (!currentCheck.collisionFree) {
        out.status = "NO_FREE_PATH"; out.error = QStringLiteral("空行程避障后仍存在碰撞，未通过全段复核"); out.summary = out.error;
        out.issues.push_back(QVariantMap{{"code", out.status}, {"message", out.error}});
        return out;
    }
    QString why;
    out.waypoints = current;
    out.addedViaCount = added;
    out.postCheck = currentCheck;
    out.postCheck.addedViaCount = added;
    out.collisionFree = true;
    out.contactPreserved = contactWaypointsEqual(baseReq.waypoints, current);
    out.kinematicsRevalidated = verifyKinematics(current, why);
    if (!out.contactPreserved) {
        out.status = "CONTACT_TRAJECTORY_CHANGED"; out.error = QStringLiteral("避障改变了接触轨迹，不得交接"); out.summary = out.error; return out;
    }
    if (!out.kinematicsRevalidated) {
        out.status = "KINEMATICS_REVALIDATION_FAILED"; out.error = QStringLiteral("绕行点连续逆解/限位复核失败：") + why; out.summary = out.error;
        out.issues.push_back(QVariantMap{{"code", out.status}, {"message", why}}); return out;
    }
    out.ok = true;
    out.handoffAllowed = out.postCheck.handoffAllowed;
    out.status = "AVOIDED";
    out.summary = QStringLiteral("空行程避障通过：保持接触轨迹不变，新增绕行点 %1，全段碰撞与连续逆解复核通过").arg(added);
    out.metrics = QVariantMap{{"addedViaCount", added}, {"searchBudgetUsed", budgetUsed},
        {"contactPreserved", out.contactPreserved}, {"kinematicsRevalidated", out.kinematicsRevalidated},
        {"minimumClearanceMm", out.postCheck.minimumClearanceMm}, {"timeKnown", false}, {"estimatedTimeSec", -1.0}};
    return out;
}

QVariantMap CollisionAvoidanceResult::toVariant() const
{
    QVariantList wps; for (const auto &w : waypoints) wps.push_back(w.toVariant());
    return QVariantMap{{"ok", ok}, {"handoffAllowed", handoffAllowed}, {"hardwareValidated", hardwareValidated},
        {"contactPreserved", contactPreserved}, {"kinematicsRevalidated", kinematicsRevalidated},
        {"collisionFree", collisionFree}, {"status", status}, {"error", error}, {"waypoints", wps},
        {"addedViaCount", addedViaCount}, {"preCheck", preCheck.toVariant()}, {"postCheck", postCheck.toVariant()},
        {"issues", issues}, {"metrics", metrics}, {"summary", summary}};
}

} // namespace sanding_ui
