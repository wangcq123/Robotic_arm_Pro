#include "sanding_ui/offline_pipeline.h"
#include "sanding_ui/timed_grinding_preview.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>

namespace sanding_ui {
namespace {
QString digest(const QVariantMap &map)
{
    return QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument::fromVariant(map).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
}

bool number(const QVariant &v, double &out)
{
    switch (v.type()) {
    case QVariant::Int: case QVariant::UInt: case QVariant::LongLong:
    case QVariant::ULongLong: case QVariant::Double:
        out = v.toDouble();
        return std::isfinite(out);
    default:
        return false;
    }
}

bool readLimits(const QVariantList &list, const Kr210ModelProfile &model,
                TimedTrajectoryRequest &request)
{
    if (list.size() != kJointCount) return false;
    for (int i = 0; i < kJointCount; ++i) {
        const auto map = list.at(i).toMap();
        auto &a = request.limits.axis[i];
        if (!number(map.value("minPosition"), a.minPosition) ||
            !number(map.value("maxPosition"), a.maxPosition) ||
            !number(map.value("maxVelocity"), a.maxVelocity) ||
            !number(map.value("maxAcceleration"), a.maxAcceleration) ||
            !number(map.value("maxJerk"), a.maxJerk)) return false;
        a.minPosition = std::max(a.minPosition, model.minDeg[i] + model.softLimitMarginDeg);
        a.maxPosition = std::min(a.maxPosition, model.maxDeg[i] - model.softLimitMarginDeg);
        if (a.minPosition >= a.maxPosition || a.maxVelocity <= 0 ||
            a.maxAcceleration <= 0 || a.maxJerk <= 0) return false;
        // 定时器按 int 周期数取整，提前排除溢出。
        const double span = std::min(a.maxPosition - a.minPosition, model.maxJointStepDeg + 1e-6);
        if (std::max(span / a.maxVelocity, std::sqrt(2 * span / a.maxAcceleration))
            / request.cycleTimeSec > 2e9) return false;
        a.valid = true;
    }
    return true;
}
} // namespace

QVariantMap runOfflinePipeline(const Kr210JointPathResult &path,
                               const Kr210ModelProfile &profile,
                               const GrindingToolPosePlan &poses,
                               const QVariantMap &config,
                               const std::shared_ptr<std::atomic_bool> &cancel)
{
    QVariantMap out{{"ok", false}, {"error", QString()}, {"report", QVariantMap{}},
                    {"totalDurationSec", 0.0}, {"hardwareValidated", false},
                    {"exportAllowed", false}, {"handoffAllowed", false},
                    {"simulated", profile.simulated}, {"mode", "offline"}};
    const auto cancelled = [&] { return cancel && cancel->load(); };
    const auto fail = [&](QString stage, QString reason) {
        if (cancelled()) {
            stage = "cancelled";
            reason = QStringLiteral("离线预检已取消");
        }
        out["stage"] = stage;
        out["error"] = reason.isEmpty() ? QStringLiteral("离线预检失败") : reason;
        return out;
    };
    QString error;
    if (cancelled()) return fail({}, {});
    if (!profile.validate() || !path.ok || !path.issues.isEmpty() ||
        !path.validate(error, !profile.simulated) || !poses.validate(error, true) ||
        path.points.empty() || path.points.size() != poses.poses.size() ||
        path.simulated != profile.simulated || path.modelDigest != kr210ModelDigest(profile) ||
        path.pathDigest != poses.pathDigest || path.toolDigest != digest(poses.toVariant()))
        return fail("input", error.isEmpty() ? QStringLiteral("关节路径、模型或工具位姿失效") : error);

    CollisionAvoidanceRequest avoidance;
    auto &check = avoidance.check;
    check.profile = profile;
    check.tcpToFlange = poses.tcpToFlange;
    check.hasTcpToFlange = true;
    const auto scene = config.value("scene").toMap();
    const int count = scene.value("objects").toList().size();
    // 防止场景解析器跳过非法对象后仍以残缺场景通过。
    if (count > 256 || !CollisionScene::fromVariant(scene, check.scene) ||
        int(check.scene.objects.size()) != count || !check.scene.checkSelfCollision)
        return fail("scene", QStringLiteral("场景缺失、对象非法或自碰检查关闭"));
    check.sceneDigestExpected = collisionSceneDigest(check.scene);
    const auto contacts = config.value("authorizedContacts").toList();
    if (contacts.size() > int(path.points.size()) ||
        !authorizedContactsFromVariant(contacts, check.authorizedContacts, error))
        return fail("scene", QStringLiteral("工艺接触授权非法"));
    if (config.contains("viaJointStepDeg") &&
        (!number(config.value("viaJointStepDeg"), avoidance.viaJointStepDeg) ||
         avoidance.viaJointStepDeg <= 0 || avoidance.viaJointStepDeg > profile.maxJointStepDeg))
        return fail("config", QStringLiteral("绕行步长非法"));

    TimedTrajectoryRequest timing;
    timing.jobId = config.value("jobId", path.pathDigest).toString();
    timing.pathDigest = path.pathDigest;
    timing.toolDigest = path.toolDigest;
    if (!number(config.value("cycleTimeSec"), timing.cycleTimeSec) ||
        timing.cycleTimeSec < 1e-6 || timing.cycleTimeSec > 10 ||
        !readLimits(config.value("limits").toList(), profile, timing))
        return fail("config", QStringLiteral("设备周期或六轴限值缺失或非法"));
    timing.limitsProfile = digest({{"limits", config.value("limits")},
                                   {"model", path.modelDigest}, {"cycle", timing.cycleTimeSec}});
    const auto types = config.value("segmentTypes").toStringList();
    const auto start = config.value("startJoints").toList();
    if (config.value("segmentTypes").type() != QVariant::StringList ||
        types.size() != int(path.points.size()) || start.size() != kJointCount)
        return fail("mapping", QStringLiteral("缺少逐姿态段类型或六轴起点"));
    // 首段空行程同样参与全段检查，不能继承首个接触目标的授权。
    CollisionMotionWaypoint initial;
    initial.segmentType = "transition";
    for (int j = 0; j < kJointCount; ++j) {
        const auto &axis = timing.limits.axis[j];
        if (!number(start.at(j), initial.joints[j]) ||
            initial.joints[j] < axis.minPosition || initial.joints[j] > axis.maxPosition)
            return fail("input", QStringLiteral("起始关节非法或超限"));
    }
    if (kr210JointSnapshotDigest(initial.joints) != path.startSnapshotDigest)
        return fail("input", QStringLiteral("起始关节已变更，请重新求解"));
    check.waypoints.push_back(initial);
    const auto objects = config.value("workObjectIds").toMap();
    for (size_t i = 0; i < path.points.size(); ++i) {
        if (cancelled()) return fail({}, {});
        const auto &point = path.points[i];
        const auto &pose = poses.poses[i];
        CollisionMotionWaypoint w;
        w.segmentIndex = pose.segmentIndex;
        w.segmentType = types.at(int(i));
        if (point.index != int(i) || w.segmentIndex < 0 ||
            (w.segmentType != "contact" && w.segmentType != "transition" &&
             w.segmentType != "approach" && w.segmentType != "retract") ||
            (w.segmentType == "contact" && pose.targetId.isEmpty()) ||
            point.targetFlange.toVariant() != pose.baseToFlange.toVariant())
            return fail("mapping", QStringLiteral("第 %1 点的段类型或法兰目标不匹配").arg(i));
        w.pathIndex = (int(i) + 1) * 16;
        w.targetId = pose.targetId;
        w.workObjectId = objects.value(w.targetId, w.targetId).toString();
        w.joints = point.chosen.joints;
        for (int j = 0; j < kJointCount; ++j) {
            const auto &axis = timing.limits.axis[j];
            if (w.joints[j] < axis.minPosition || w.joints[j] > axis.maxPosition)
                return fail("input", QStringLiteral("第 %1 点关节超限").arg(i));
        }
        w.hasFlangeTarget = true;
        w.flangeTarget = pose.baseToFlange;
        check.waypoints.push_back(w);
    }

    const auto route = avoidMotionCollisions(avoidance, 0, cancel);
    if (cancelled() || !route.ok || !route.collisionFree || !route.contactPreserved ||
        !route.kinematicsRevalidated || !route.postCheck.collisionFree)
        return fail("collision", route.error.isEmpty() ? route.status : route.error);
    // 必须沿复核后的完整航点定时，保留每个绕行点。
    for (const auto &w : route.waypoints)
        timing.waypoints.push_back({w.joints, w.segmentIndex, w.segmentType, w.targetId, w.workObjectId});
    TimedPreflightRequest finalCheck;
    finalCheck.timed = planTimedTrajectory(timing);
    if (cancelled() || !finalCheck.timed.ok)
        return fail("timing", finalCheck.timed.error);
    finalCheck.profile = profile;
    finalCheck.scene = check.scene;
    finalCheck.sceneDigestExpected = check.sceneDigestExpected;
    finalCheck.tcpToFlange = check.tcpToFlange;
    finalCheck.hasTcpToFlange = true;
    finalCheck.authorizedContacts = check.authorizedContacts;
    finalCheck.limits = timing.limits;
    finalCheck.collisionSampleStepDeg = check.sampleStepDeg;
    const auto result = runTimedPreflight(finalCheck);
    if (cancelled()) return fail({}, {});
    if (!result.ok || !result.preflightPassed || !result.collision.ok) {
        out["issues"] = result.issues;
        return fail("preflight", result.error.isEmpty() ? result.summary : result.error);
    }

    auto trajectory = finalCheck.timed.toVariant();
    trajectory["handoffAllowed"] = false;
    TimedPreflightContext context;
    context.trajectoryDigest = digest({{"trajectory", trajectory}, {"start", path.startSnapshotDigest},
                                       {"contacts", authorizedContactsDigest(check.authorizedContacts)}});
    context.toolDigest = path.toolDigest;
    context.sceneDigest = check.sceneDigestExpected;
    context.limitsProfile = timing.limitsProfile;
    auto report = createTimedPreflightReport(result, context);
    report.exportAllowed = false;
    if (cancelled()) return fail({}, {});
    out["report"] = report.toVariant();
    out["trajectory"] = trajectory;
    out["sampleCount"] = int(finalCheck.timed.samples.size());
    out["addedViaCount"] = route.addedViaCount;
    out["totalDurationSec"] = result.totalDurationSec;
    out["stage"] = "complete";
    out["ok"] = true;
    return out;
}
} // namespace sanding_ui
