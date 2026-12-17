/**
 * @file timed_grinding_preview.cpp
 * @brief V1.20 轨迹定时与三维预检实现（纯离线）。
 */
#include "sanding_ui/timed_grinding_preview.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <cmath>
#include <limits>

namespace sanding_ui {
namespace {
QVariantMap issueMap(const QString &code, const QString &axis, const QString &constraint,
                     double t0, double t1, const QString &message,
                     const QString &field = QString())
{
    return QVariantMap{{"code", code}, {"axis", axis}, {"constraint", constraint},
        {"timeStartSec", t0}, {"timeEndSec", t1}, {"message", message},
        {"field", field.isEmpty() ? constraint : field}};
}
bool finiteN(double v) { return std::isfinite(v); }
bool finiteJoints(const KrJointVector &q) { for (double v : q) if (!finiteN(v)) return false; return true; }
QString digestOf(const QVariantMap &map)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(map).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
QString contextKeyName(const QString &key)
{
    if (key == "trajectory") return "trajectoryDigest";
    if (key == "tool") return "toolDigest";
    if (key == "scene") return "sceneDigest";
    if (key == "limits") return "limitsProfile";
    if (key == "algorithm") return "algorithmVersion";
    return key;
}
QVariantMap contextBindings(const TimedPreflightContext &ctx)
{
    return QVariantMap{{"trajectory", ctx.trajectoryDigest}, {"tool", ctx.toolDigest},
        {"scene", ctx.sceneDigest}, {"limits", ctx.limitsProfile}, {"algorithm", ctx.algorithmVersion}};
}
QString limitsDigest(const MotionLimits &limits)
{
    QVariantList axes;
    for (const auto &a : limits.axis)
        axes.push_back(QVariantMap{{"min", a.minPosition}, {"max", a.maxPosition}, {"v", a.maxVelocity},
            {"a", a.maxAcceleration}, {"j", a.maxJerk}, {"valid", a.valid}});
    return digestOf(QVariantMap{{"axes", axes}});
}
bool validLimits(const MotionLimits &limits, QString &error)
{
    if (!limits.allValid()) { error = QStringLiteral("运动限值档案无效或未全部配置"); return false; }
    for (int i = 0; i < kJointCount; ++i) {
        const auto &a = limits.axis[size_t(i)];
        if (!finiteN(a.minPosition) || !finiteN(a.maxPosition) || a.minPosition >= a.maxPosition ||
            !finiteN(a.maxVelocity) || a.maxVelocity <= 0.0 || !finiteN(a.maxAcceleration) || a.maxAcceleration <= 0.0 ||
            !finiteN(a.maxJerk) || a.maxJerk <= 0.0) {
            error = QStringLiteral("关节 %1 运动限值非法").arg(i + 1); return false;
        }
    }
    return true;
}
} // namespace

QVariantMap TimedTrajectorySample::toVariant() const
{
    QVariantList q; for (double v : joints) q.push_back(v);
    return QVariantMap{{"timeSec", timeSec}, {"joints", q}, {"segmentIndex", segmentIndex},
        {"segmentType", segmentType}, {"targetId", targetId}, {"workObjectId", workObjectId},
        {"processSpeedActualMmS", processSpeedActualMmS}, {"processSpeedTargetMmS", processSpeedTargetMmS},
        {"speedDeviationRatio", speedDeviationRatio}};
}
bool TimedTrajectorySample::fromVariant(const QVariantMap &v, TimedTrajectorySample &sample, QString &error)
{
    TimedTrajectorySample s; s.timeSec = v.value("timeSec", -1.0).toDouble();
    const QVariantList q = v.value("joints").toList();
    if (q.size() != kJointCount || !finiteN(s.timeSec) || s.timeSec < 0.0) { error = QStringLiteral("时间轴采样时间/关节数量非法"); return false; }
    for (int i = 0; i < kJointCount; ++i) { bool ok = false; s.joints[size_t(i)] = q[i].toDouble(&ok); if (!ok || !finiteN(s.joints[size_t(i)])) { error = QStringLiteral("时间轴采样关节包含非有限值"); return false; } }
    s.segmentIndex = v.value("segmentIndex", -1).toInt(); s.segmentType = v.value("segmentType").toString();
    s.targetId = v.value("targetId").toString(); s.workObjectId = v.value("workObjectId").toString();
    s.processSpeedActualMmS = v.value("processSpeedActualMmS", 0.0).toDouble();
    s.processSpeedTargetMmS = v.value("processSpeedTargetMmS", 0.0).toDouble();
    s.speedDeviationRatio = v.value("speedDeviationRatio", 0.0).toDouble();
    if (!finiteN(s.processSpeedActualMmS) || !finiteN(s.processSpeedTargetMmS) || !finiteN(s.speedDeviationRatio)) { error = QStringLiteral("时间轴采样速度字段非法"); return false; }
    sample = s; return true;
}

bool TimedTrajectoryResult::validate(QString &error, bool requireHandoff) const
{
    if (schemaVersion != 1 || algorithmVersion.isEmpty() || status.isEmpty()) { error = QStringLiteral("时间轴结果 schema/状态缺失"); return false; }
    if (hardwareValidated) { error = QStringLiteral("离线时间轴不得声明硬件验收"); return false; }
    if (!ok && error.isEmpty()) error = QStringLiteral("失败时间轴结果缺少原因");
    if (!finiteN(cycleTimeSec) || cycleTimeSec <= 0.0 || !finiteN(totalDurationSec) || totalDurationSec < 0.0 ||
        !finiteN(maxProcessSpeedDeviationRatio) || maxProcessSpeedDeviationRatio < 0.0) { error = QStringLiteral("时间轴数值字段非法"); return false; }
    if (samples.size() > size_t(kMaxPathTotalPoints)) { error = QStringLiteral("时间轴采样数量超过上限"); return false; }
    double prev = -1.0;
    for (const auto &s : samples) {
        if (!finiteJoints(s.joints) || !finiteN(s.timeSec) || s.timeSec <= prev + 1e-12) { error = QStringLiteral("时间轴时间非严格递增或关节非有限"); return false; }
        prev = s.timeSec;
    }
    if (ok && samples.size() < 2) { error = QStringLiteral("成功时间轴采样不足"); return false; }
    if (requireHandoff && (!ok || !handoffAllowed || samples.empty())) { error = QStringLiteral("时间轴结果不可交接"); return false; }
    return true;
}
QVariantMap TimedTrajectoryResult::toVariant() const
{
    QVariantList ss; for (const auto &s : samples) ss.push_back(s.toVariant());
    return QVariantMap{{"schemaVersion", schemaVersion}, {"algorithmVersion", algorithmVersion}, {"ok", ok},
        {"handoffAllowed", handoffAllowed}, {"hardwareValidated", hardwareValidated}, {"status", status},
        {"error", error}, {"jobId", jobId}, {"pathDigest", pathDigest}, {"toolDigest", toolDigest},
        {"limitsProfile", limitsProfile}, {"cycleTimeSec", cycleTimeSec}, {"totalDurationSec", totalDurationSec},
        {"maxProcessSpeedDeviationRatio", maxProcessSpeedDeviationRatio}, {"samples", ss},
        {"issues", issues}, {"metrics", metrics}, {"summary", summary}};
}
bool TimedTrajectoryResult::fromVariant(const QVariantMap &v, TimedTrajectoryResult &result, QString &error)
{
    TimedTrajectoryResult r; r.schemaVersion = v.value("schemaVersion", 0).toInt();
    r.algorithmVersion = v.value("algorithmVersion").toString(); r.ok = v.value("ok").toBool();
    r.handoffAllowed = v.value("handoffAllowed").toBool(); r.hardwareValidated = v.value("hardwareValidated").toBool();
    r.status = v.value("status").toString(); r.error = v.value("error").toString(); r.jobId = v.value("jobId").toString();
    r.pathDigest = v.value("pathDigest").toString(); r.toolDigest = v.value("toolDigest").toString();
    r.limitsProfile = v.value("limitsProfile").toString(); r.cycleTimeSec = v.value("cycleTimeSec", 0.0).toDouble();
    r.totalDurationSec = v.value("totalDurationSec", 0.0).toDouble();
    r.maxProcessSpeedDeviationRatio = v.value("maxProcessSpeedDeviationRatio", 0.0).toDouble();
    r.issues = v.value("issues").toList(); r.metrics = v.value("metrics").toMap(); r.summary = v.value("summary").toString();
    const QVariantList ss = v.value("samples").toList();
    if (ss.size() > kMaxPathTotalPoints) { error = QStringLiteral("时间轴采样数量超过上限"); return false; }
    for (const QVariant &iv : ss) { TimedTrajectorySample s; if (!TimedTrajectorySample::fromVariant(iv.toMap(), s, error)) return false; r.samples.push_back(std::move(s)); }
    if (!r.validate(error, false)) return false;
    result = std::move(r); return true;
}

TimedTrajectoryResult planTimedTrajectory(const TimedTrajectoryRequest &request)
{
    TimedTrajectoryResult r; r.jobId = request.jobId; r.pathDigest = request.pathDigest;
    r.toolDigest = request.toolDigest; r.limitsProfile = request.limitsProfile; r.cycleTimeSec = request.cycleTimeSec;
    auto fail = [&](const QString &code, const QString &constraint, const QString &msg, const QString &axis = QString(), double t0 = 0, double t1 = 0) {
        r.ok = false; r.handoffAllowed = false; r.status = "BLOCKED"; r.error = msg;
        QVariantMap issue = issueMap(code, axis, constraint, t0, t1, msg);
        r.issues.push_back(issue);
        r.summary = QStringLiteral("时间轴生成阻断：") + msg;
        return r;
    };
    if (request.jobId.trimmed().isEmpty() || request.pathDigest.isEmpty() || request.toolDigest.isEmpty() || request.limitsProfile.trimmed().isEmpty())
        return fail("TIMELINE_CONTEXT_MISSING", "context", QStringLiteral("缺少任务/路径/工具/限值档案上下文"));
    if (!finiteN(request.cycleTimeSec) || request.cycleTimeSec <= 0.0 || request.cycleTimeSec > 10.0)
        return fail("TIMELINE_CYCLE_INVALID", "cycleTimeSec", QStringLiteral("设备周期必须为 (0,10] s 的有限值"));
    if (request.waypoints.size() < 2 || request.waypoints.size() > size_t(kMaxPathTotalPoints))
        return fail("TIMELINE_WAYPOINTS_INVALID", "waypoints", QStringLiteral("时间轴航点数量不足或超过上限"));
    QString limitError; if (!validLimits(request.limits, limitError)) return fail("TIMELINE_LIMITS_INVALID", "limits", limitError);
    if (!finiteN(request.maxDurationSec) || request.maxDurationSec <= 0.0 || request.maxDurationSec > 1e7)
        return fail("TIMELINE_DURATION_LIMIT_INVALID", "maxDurationSec", QStringLiteral("最大总工时约束非法"));
    if (request.hasProcessSpeed && (!finiteN(request.processSpeedTargetMmS) || request.processSpeedTargetMmS <= 0.0))
        return fail("TIMELINE_SPEED_TARGET_INVALID", "processSpeedTargetMmS", QStringLiteral("工艺目标速度必须为正有限值"));
    if (!finiteN(request.maxProcessSpeedDeviationRatio) || request.maxProcessSpeedDeviationRatio < 0.0 || request.maxProcessSpeedDeviationRatio > 10.0)
        return fail("TIMELINE_SPEED_TOLERANCE_INVALID", "maxProcessSpeedDeviationRatio", QStringLiteral("工艺速度偏差容差非法"));
    double time = 0.0;
    for (size_t i = 0; i < request.waypoints.size(); ++i) {
        const auto &wp = request.waypoints[i];
        if (!finiteJoints(wp.joints)) return fail("TIMELINE_JOINT_INVALID", "joints", QStringLiteral("航点包含非有限关节值"), QString(), time, time);
        for (int j = 0; j < kJointCount; ++j) {
            const auto &a = request.limits.axis[size_t(j)];
            if (wp.joints[size_t(j)] < a.minPosition - 1e-9 || wp.joints[size_t(j)] > a.maxPosition + 1e-9)
                return fail("TIMELINE_JOINT_LIMIT", "position", QStringLiteral("关节 %1 超出限值").arg(j + 1), QStringLiteral("J%1").arg(j + 1), time, time);
        }
        TimedTrajectorySample s; s.timeSec = time; s.joints = wp.joints; s.segmentIndex = wp.segmentIndex;
        s.segmentType = wp.segmentType; s.targetId = wp.targetId; s.workObjectId = wp.workObjectId;
        if (i + 1 < request.waypoints.size()) {
            const auto &next = request.waypoints[i + 1];
            if (!finiteJoints(next.joints)) return fail("TIMELINE_JOINT_INVALID", "joints", QStringLiteral("航点包含非有限关节值"));
            double minDt = 0.0;
            for (int j = 0; j < kJointCount; ++j) {
                const auto &a = request.limits.axis[size_t(j)];
                const double delta = std::abs(next.joints[size_t(j)] - wp.joints[size_t(j)]);
                const double dtVel = delta / a.maxVelocity;
                const double dtAcc = a.maxAcceleration > 0 ? std::sqrt(2.0 * delta / a.maxAcceleration) : 0.0;
                minDt = std::max(minDt, std::max(dtVel, dtAcc));
            }
            if (!(minDt > 0.0) || !finiteN(minDt)) minDt = request.cycleTimeSec;
            double idealDt = minDt;
            double contactTarget = 0.0;
            if (wp.segmentType == "contact") {
                if (wp.processSpeedTargetMmS > 0) contactTarget = wp.processSpeedTargetMmS;
                else if (request.hasProcessSpeed) contactTarget = request.processSpeedTargetMmS;
            } else if (request.hasProcessSpeed && wp.processSpeedTargetMmS > 0 && false) {
                contactTarget = 0.0;
            }
            if (contactTarget > 0) {
                const double length = wp.pathLengthMm > 0 ? wp.pathLengthMm : (next.hasPathLength ? next.pathLengthMm : 0.0);
                if (!wp.hasPathLength && !next.hasPathLength) return fail("TIMELINE_LENGTH_MISSING", "pathLength", QStringLiteral("接触段缺少路径长度，无法计算工艺速度偏差"));
                if (!(length > 0.0)) return fail("TIMELINE_LENGTH_INVALID", "pathLength", QStringLiteral("接触段路径长度非法"));
                idealDt = std::max(idealDt, length / contactTarget);
            }
            const int cycles = std::max(1, int(std::ceil(idealDt / request.cycleTimeSec - 1e-9)));
            const double dt = cycles * request.cycleTimeSec;
            if (contactTarget > 0) {
                const double length = wp.pathLengthMm > 0 ? wp.pathLengthMm : (next.hasPathLength ? next.pathLengthMm : 0.0);
                const double actualSpeed = length / dt;
                const double dev = std::abs(actualSpeed - contactTarget) / contactTarget;
                s.processSpeedActualMmS = actualSpeed; s.processSpeedTargetMmS = contactTarget; s.speedDeviationRatio = dev;
                r.maxProcessSpeedDeviationRatio = std::max(r.maxProcessSpeedDeviationRatio, dev);
                if (dev > request.maxProcessSpeedDeviationRatio + 1e-9)
                    return fail("TIMELINE_SPEED_DEVIATION", "processSpeed", QStringLiteral("工艺速度偏差 %1 超过容差 %2（段 %3）")
                        .arg(dev, 0, 'f', 4).arg(request.maxProcessSpeedDeviationRatio, 0, 'f', 4).arg(wp.segmentIndex),
                        QStringLiteral("speed"), time, time + dt);
            } else {
                s.processSpeedTargetMmS = contactTarget;
                s.processSpeedActualMmS = (wp.hasPathLength && wp.pathLengthMm > 0 && dt > 0) ? wp.pathLengthMm / dt : 0.0;
                s.speedDeviationRatio = 0.0;
            }
            r.samples.push_back(s);
            time += dt;
            if (time > request.maxDurationSec + 1e-9) {
                r.maxProcessSpeedDeviationRatio = std::max(r.maxProcessSpeedDeviationRatio, s.speedDeviationRatio);
                return fail("TIMELINE_DURATION_EXCEEDED", "totalDuration", QStringLiteral("总工时 %1 s 超过约束 %2 s").arg(time, 0, 'f', 3).arg(request.maxDurationSec, 0, 'f', 3),
                            QString(), 0.0, time);
            }
        } else {
            r.samples.push_back(s);
        }
    }
    r.totalDurationSec = time;
    r.ok = true; r.handoffAllowed = true; r.status = "PLANNED";
    r.summary = QStringLiteral("时间轴 %1 周期，%2 采样，总工时 %3 s，最大工艺速度偏差 %4%")
        .arg(request.cycleTimeSec, 0, 'f', 4).arg(r.samples.size()).arg(r.totalDurationSec, 0, 'f', 3)
        .arg(r.maxProcessSpeedDeviationRatio * 100.0, 0, 'f', 2);
    r.metrics = QVariantMap{{"sampleCount", int(r.samples.size())}, {"cycleTimeSec", request.cycleTimeSec},
        {"totalDurationSec", r.totalDurationSec}, {"maxProcessSpeedDeviationRatio", r.maxProcessSpeedDeviationRatio},
        {"timeKnown", true}, {"estimatedTimeSec", r.totalDurationSec}};
    QString e; if (!r.validate(e, false)) { const QString err = e; return fail("TIMELINE_INVALID", "validate", err); }
    return r;
}

QVariantMap TimedPreflightIssue::toVariant() const
{
    return QVariantMap{{"code", code}, {"axis", axis}, {"timeStartSec", timeStartSec}, {"timeEndSec", timeEndSec},
        {"constraint", constraint}, {"objectA", objectA}, {"objectB", objectB}, {"segmentIndex", segmentIndex}, {"message", message}};
}

bool TimedPreflightResult::validate(QString &error, bool requireHandoff) const
{
    if (schemaVersion != 1 || algorithmVersion.isEmpty() || status.isEmpty()) { error = QStringLiteral("预检结果 schema/状态缺失"); return false; }
    if (hardwareValidated) { error = QStringLiteral("离线预检不得声明硬件验收"); return false; }
    if (!ok && error.isEmpty()) error = QStringLiteral("失败预检结果缺少原因");
    if (!finiteN(totalDurationSec) || totalDurationSec < 0.0 || !finiteN(maxTrackErrorDeg) || maxTrackErrorDeg < 0.0 ||
        !finiteN(maxProcessSpeedDeviationRatio) || maxProcessSpeedDeviationRatio < 0.0) { error = QStringLiteral("预检数值字段非法"); return false; }
    if (requireHandoff) {
        if (!ok || !preflightPassed || !exportAllowed || !handoffAllowed || !discretePassed || !interpolationPassed ||
            !collisionFree || !sceneComplete || !issues.isEmpty()) { error = QStringLiteral("预检未通过或存在不确定项，不可导出/交接"); return false; }
    }
    return true;
}
QVariantMap TimedPreflightResult::toVariant() const
{
    return QVariantMap{{"schemaVersion", schemaVersion}, {"algorithmVersion", algorithmVersion}, {"ok", ok},
        {"discretePassed", discretePassed}, {"interpolationPassed", interpolationPassed}, {"collisionFree", collisionFree},
        {"sceneComplete", sceneComplete}, {"preflightPassed", preflightPassed}, {"exportAllowed", exportAllowed},
        {"handoffAllowed", handoffAllowed}, {"hardwareValidated", hardwareValidated}, {"status", status},
        {"error", error}, {"jobId", jobId}, {"pathDigest", pathDigest}, {"toolDigest", toolDigest},
        {"limitsProfile", limitsProfile}, {"sceneDigest", sceneDigest}, {"totalDurationSec", totalDurationSec},
        {"maxTrackErrorDeg", maxTrackErrorDeg}, {"maxProcessSpeedDeviationRatio", maxProcessSpeedDeviationRatio},
        {"issues", issues}, {"collision", collision.toVariant()}, {"metrics", metrics}, {"summary", summary}};
}

TimedPreflightResult runTimedPreflight(const TimedPreflightRequest &request)
{
    TimedPreflightResult r; r.jobId = request.timed.jobId; r.pathDigest = request.timed.pathDigest;
    r.toolDigest = request.timed.toolDigest; r.limitsProfile = request.timed.limitsProfile;
    r.totalDurationSec = request.timed.totalDurationSec;
    r.maxProcessSpeedDeviationRatio = request.timed.maxProcessSpeedDeviationRatio;
    QString error;
    auto fail = [&](const QString &code, const QString &message) {
        r.ok = false; r.preflightPassed = false; r.exportAllowed = false; r.handoffAllowed = false; r.status = "BLOCKED";
        r.error = message; r.issues.push_back(issueMap(code, QString(), "preflight", 0.0, r.totalDurationSec, message));
        r.summary = QStringLiteral("最终预检阻断：") + message; return r;
    };
    if (!request.timed.ok || !request.timed.validate(error, false))
        return fail("PREFLIGHT_TIMELINE_INVALID", QStringLiteral("时间轴无效：") + error);
    QString limitError; if (!validLimits(request.limits, limitError)) return fail("PREFLIGHT_LIMITS_INVALID", limitError);
    if (request.interpolationCheckSamples < 1 || request.interpolationCheckSamples > 256) return fail("PREFLIGHT_SAMPLES_INVALID", QStringLiteral("插补复核采样数非法"));
    if (!finiteN(request.collisionSampleStepDeg) || request.collisionSampleStepDeg <= 0.0) return fail("PREFLIGHT_STEP_INVALID", QStringLiteral("碰撞细分步进非法"));
    r.discretePassed = true;
    // 离散点仅检查位置/有限性；插补段再查速度/加速度/加加速度与中间碰撞。
    for (const auto &s : request.timed.samples) {
        for (int j = 0; j < kJointCount; ++j) {
            const auto &a = request.limits.axis[size_t(j)];
            if (s.joints[size_t(j)] < a.minPosition - 1e-9 || s.joints[size_t(j)] > a.maxPosition + 1e-9) {
                r.discretePassed = false;
                r.issues.push_back(issueMap("DISCRETE_JOINT_LIMIT", QStringLiteral("J%1").arg(j + 1), "position", s.timeSec, s.timeSec,
                    QStringLiteral("离散点关节 %1 超限").arg(j + 1)));
            }
        }
    }
    r.interpolationPassed = true;
    QVariantList velocities; // per interval per axis
    for (size_t i = 0; i + 1 < request.timed.samples.size(); ++i) {
        const auto &a = request.timed.samples[i], &b = request.timed.samples[i + 1];
        const double dt = b.timeSec - a.timeSec;
        if (!(dt > 0.0)) { r.interpolationPassed = false; r.issues.push_back(issueMap("INTERP_TIME_INVALID", QString(), "time", a.timeSec, b.timeSec, QStringLiteral("时间间隔非正"))); continue; }
        QVariantList velRow;
        for (int j = 0; j < kJointCount; ++j) {
            const auto &limit = request.limits.axis[size_t(j)];
            const double dq = b.joints[size_t(j)] - a.joints[size_t(j)];
            const double vel = dq / dt;
            velRow.push_back(vel);
            // 插补中间点位置/速度约束（线性插补凸组合下位置介于端点，但端点合法不代表速度/加速度合法）。
            for (int k = 1; k <= request.interpolationCheckSamples; ++k) {
                const double f = double(k) / request.interpolationCheckSamples;
                const double q = a.joints[size_t(j)] + dq * f;
                const double t = a.timeSec + dt * f;
                if (q < limit.minPosition - 1e-9 || q > limit.maxPosition + 1e-9) {
                    r.interpolationPassed = false;
                    r.issues.push_back(issueMap("INTERP_JOINT_LIMIT", QStringLiteral("J%1").arg(j + 1), "position", a.timeSec, b.timeSec,
                        QStringLiteral("插补中途关节 %1 越限").arg(j + 1)));
                    break;
                }
                if (std::abs(vel) > limit.maxVelocity + 1e-9) {
                    r.interpolationPassed = false;
                    const double t0 = a.timeSec + dt * double(k - 1) / request.interpolationCheckSamples;
                    r.issues.push_back(issueMap("INTERP_VELOCITY_LIMIT", QStringLiteral("J%1").arg(j + 1), "velocity", t0, t,
                        QStringLiteral("插补中途关节 %1 速度 %2°/s 超过约束 %3°/s").arg(j + 1).arg(std::abs(vel), 0, 'f', 3).arg(limit.maxVelocity, 0, 'f', 3)));
                    break;
                }
            }
            r.maxTrackErrorDeg = std::max(r.maxTrackErrorDeg, 0.0);
        }
        if (i > 0 && velocities.size() == 1) {
            const QVariantList prev = velocities.last().toList();
            const double prevDt = request.timed.samples[i - 1].timeSec - request.timed.samples[i - 2].timeSec;
            const double accDt = 0.5 * (dt + prevDt);
            for (int j = 0; j < kJointCount; ++j) {
                const auto &limit = request.limits.axis[size_t(j)];
                const double acc = std::abs(velRow[j].toDouble() - prev[j].toDouble()) / std::max(1e-9, accDt);
                if (acc > limit.maxAcceleration + 1e-6) {
                    r.interpolationPassed = false;
                    r.issues.push_back(issueMap("INTERP_ACCELERATION_LIMIT", QStringLiteral("J%1").arg(j + 1), "acceleration", a.timeSec - prevDt, b.timeSec,
                        QStringLiteral("插补中途关节 %1 加速度 %2°/s² 超过约束 %3°/s²").arg(j + 1).arg(acc, 0, 'f', 2).arg(limit.maxAcceleration, 0, 'f', 2)));
                }
            }
        }
        if (i > 1 && velocities.size() >= 2) {
            // 加加速度近似检验
            const QVariantList prevRow = velocities[velocities.size() - 2].toList();
            const QVariantList prevPrevRow = velocities[velocities.size() - 3].toList();
            const double prevDt = request.timed.samples[i - 1].timeSec - request.timed.samples[i - 2].timeSec;
            const double prevPrevDt = request.timed.samples[i - 2].timeSec - request.timed.samples[i - 3].timeSec;
            for (int j = 0; j < kJointCount; ++j) {
                const auto &limit = request.limits.axis[size_t(j)];
                const double acc0 = std::abs(prevRow[j].toDouble() - prevPrevRow[j].toDouble()) / std::max(1e-9, 0.5 * (prevDt + prevPrevDt));
                const double acc1 = std::abs(velRow[j].toDouble() - prevRow[j].toDouble()) / std::max(1e-9, 0.5 * (dt + prevDt));
                const double jerk = std::abs(acc1 - acc0) / std::max(1e-9, 0.5 * (dt + prevDt));
                if (jerk > limit.maxJerk + 1e-3) {
                    r.interpolationPassed = false;
                    r.issues.push_back(issueMap("INTERP_JERK_LIMIT", QStringLiteral("J%1").arg(j + 1), "jerk", a.timeSec - prevDt, b.timeSec,
                        QStringLiteral("插补中途关节 %1 加加速度 %2°/s³ 超过约束 %3°/s³").arg(j + 1).arg(jerk, 0, 'f', 1).arg(limit.maxJerk, 0, 'f', 1)));
                }
            }
        }
        velocities.push_back(velRow);
    }
    // 全段碰撞（使用最终插补轨迹；碰撞模块自身按 sampleStepDeg 保守细分）。
    CollisionCheckRequest creq;
    creq.scene = request.scene; creq.profile = request.profile; creq.tcpToFlange = request.tcpToFlange;
    creq.hasTcpToFlange = request.hasTcpToFlange; creq.authorizedContacts = request.authorizedContacts;
    creq.sceneDigestExpected = request.sceneDigestExpected; creq.sampleStepDeg = request.collisionSampleStepDeg;
    creq.maxChecks = request.maxChecks;
    for (const auto &s : request.timed.samples) {
        CollisionMotionWaypoint w; w.joints = s.joints; w.pathIndex = int(&s - request.timed.samples.data());
        w.segmentIndex = s.segmentIndex; w.segmentType = s.segmentType; w.targetId = s.targetId; w.workObjectId = s.workObjectId;
        creq.waypoints.push_back(w);
    }
    r.collision = checkMotionCollisions(creq);
    r.sceneDigest = r.collision.sceneDigest;
    r.collisionFree = r.collision.collisionFree;
    r.sceneComplete = r.collision.sceneComplete;
    if (r.collision.status == "CANCELLED" || r.collision.status == "BUDGET_EXCEEDED" || r.collision.status == "SCENE_CHANGED" ||
        r.collision.status == "INVALID_INPUT" || r.collision.status == "SCENE_INCOMPLETE" || r.collision.status == "INVALID_MODEL") {
        for (const QVariant &iv : r.collision.missingObjects)
            r.issues.push_back(issueMap("COLLISION_SCENE_INCOMPLETE", QString(), iv.toString(), 0.0, r.totalDurationSec, QStringLiteral("场景不完整：") + iv.toString()));
        if (r.collision.missingObjects.isEmpty())
            r.issues.push_back(issueMap("COLLISION_" + r.collision.status, QString(), "scene", 0.0, r.totalDurationSec,
                r.collision.error.isEmpty() ? QStringLiteral("碰撞检查未完成") : r.collision.error));
    } else {
        for (const auto &v : r.collision.violations) {
            double t0 = 0.0, t1 = r.totalDurationSec;
            if (v.pathIndexStart >= 0 && v.pathIndexStart < int(request.timed.samples.size()))
                t0 = request.timed.samples[size_t(v.pathIndexStart)].timeSec;
            if (v.pathIndexEnd >= 0 && v.pathIndexEnd < int(request.timed.samples.size()))
                t1 = request.timed.samples[size_t(v.pathIndexEnd)].timeSec;
            TimedPreflightIssue issue;
            issue.code = v.code; issue.axis.clear(); issue.timeStartSec = t0; issue.timeEndSec = t1;
            issue.constraint = "collision"; issue.objectA = v.objectA; issue.objectB = v.objectB;
            issue.segmentIndex = v.segmentIndex; issue.message = v.message;
            r.issues.push_back(issue.toVariant());
        }
    }
    r.ok = true;
    r.preflightPassed = r.ok && r.discretePassed && r.interpolationPassed && r.collisionFree && r.sceneComplete &&
                        r.collision.status != "SCENE_CHANGED" && r.issues.isEmpty();
    r.exportAllowed = r.preflightPassed;
    r.handoffAllowed = r.preflightPassed;
    r.status = r.preflightPassed ? "PASSED" : "BLOCKED";
    r.error = r.preflightPassed ? QString() : (r.issues.isEmpty() ? QStringLiteral("最终预检未通过") : r.issues.first().toMap().value("message").toString());
    r.summary = r.preflightPassed
        ? QStringLiteral("最终预检通过：离散点/插补段/全段碰撞均满足约束，总工时 %1 s").arg(r.totalDurationSec, 0, 'f', 3)
        : QStringLiteral("最终预检阻断：%1 项问题，禁止导出通过结论").arg(r.issues.size());
    r.metrics = QVariantMap{{"issueCount", int(r.issues.size())}, {"discretePassed", r.discretePassed},
        {"interpolationPassed", r.interpolationPassed}, {"collisionFree", r.collisionFree},
        {"totalDurationSec", r.totalDurationSec}, {"maxProcessSpeedDeviationRatio", r.maxProcessSpeedDeviationRatio},
        {"maxTrackErrorDeg", r.maxTrackErrorDeg}, {"timeKnown", true}, {"estimatedTimeSec", r.totalDurationSec}};
    if (!r.validate(error, false)) return fail("PREFLIGHT_INVALID", error);
    return r;
}

bool TimedTrajectoryPlayer::load(const TimedTrajectoryResult &plan, const Kr210ModelProfile *profile,
                                 const RigidPose *tcpToFlange, QString *error)
{
    QString e; if (!plan.validate(e, false)) { if (error) *error = e; return false; }
    if (plan.samples.empty()) { if (error) *error = QStringLiteral("时间轴无采样"); return false; }
    QString pe;
    if (profile) {
        if (!profile->validate(nullptr)) { if (error) *error = QStringLiteral("运动学档案非法"); return false; }
        m_profile = *profile; m_hasProfile = true;
    } else m_hasProfile = false;
    if (tcpToFlange) {
        if (!tcpToFlange->validate(pe) || tcpToFlange->fromFrame != "tcp" || tcpToFlange->toFrame != "flange") { if (error) *error = pe; return false; }
        m_tcpToFlange = *tcpToFlange; m_hasTcp = true;
    } else m_hasTcp = false;
    m_plan = plan; m_sourceDigest = digestOf(plan.toVariant());
    m_timeSec = 0.0; m_rate = 1.0; m_playing = false;
    if (error) error->clear();
    return true;
}
double TimedTrajectoryPlayer::durationSec() const { return m_plan.samples.empty() ? 0.0 : m_plan.samples.back().timeSec; }
void TimedTrajectoryPlayer::play() { m_playing = true; }
void TimedTrajectoryPlayer::pause() { m_playing = false; }
void TimedTrajectoryPlayer::seek(double timeSec) { if (!finiteN(timeSec)) return; m_timeSec = std::max(0.0, std::min(durationSec(), timeSec)); }
void TimedTrajectoryPlayer::step(double dtSec) { if (!finiteN(dtSec)) return; seek(m_timeSec + dtSec); }
void TimedTrajectoryPlayer::setRate(double rate) { if (finiteN(rate) && rate > 0.0 && rate <= 100.0) m_rate = rate; }
void TimedTrajectoryPlayer::advance(double realDtSec) { if (!m_playing || !finiteN(realDtSec) || realDtSec <= 0.0) return; seek(m_timeSec + realDtSec * m_rate); }
TimedPlayerFrame TimedTrajectoryPlayer::sampleAt(double timeSec) const
{
    TimedPlayerFrame f; if (m_plan.samples.empty()) return f;
    const double t = std::max(0.0, std::min(durationSec(), finiteN(timeSec) ? timeSec : 0.0));
    f.timeSec = t;
    size_t idx = 0;
    while (idx + 1 < m_plan.samples.size() && m_plan.samples[idx + 1].timeSec < t - 1e-12) ++idx;
    idx = std::min(idx, m_plan.samples.size() - 1);
    const auto &a = m_plan.samples[idx];
    f.segmentIndex = a.segmentIndex; f.segmentType = a.segmentType; f.targetId = a.targetId;
    if (idx + 1 >= m_plan.samples.size() || t <= a.timeSec + 1e-12) {
        f.joints = a.joints;
    } else {
        const auto &b = m_plan.samples[idx + 1];
        const double dt = b.timeSec - a.timeSec;
        const double frac = dt > 0.0 ? (t - a.timeSec) / dt : 0.0;
        for (int j = 0; j < kJointCount; ++j) f.joints[size_t(j)] = a.joints[size_t(j)] + (b.joints[size_t(j)] - a.joints[size_t(j)]) * frac;
    }
    if (m_hasProfile) {
        const auto fk = forwardKinematics(m_profile, f.joints, m_hasTcp ? &m_tcpToFlange : nullptr);
        if (fk.ok) { f.hasToolPose = true; f.baseToFlange = fk.baseToFlange; f.baseToTcp = fk.baseToTcp; }
    }
    return f;
}

QVariantMap TimedPreflightReport::toVariant() const
{
    return QVariantMap{{"schemaVersion", schemaVersion}, {"reportId", reportId}, {"jobId", jobId}, {"createdAt", createdAt},
        {"passed", passed}, {"exportAllowed", exportAllowed}, {"hardwareValidated", hardwareValidated},
        {"mode", mode}, {"conclusion", conclusion}, {"bindings", bindings}, {"reportDigest", reportDigest}};
}
bool TimedPreflightReport::fromVariant(const QVariantMap &v, TimedPreflightReport &report, QString &error)
{
    TimedPreflightReport r; if (v.value("schemaVersion", 0).toInt() != 1) { error = QStringLiteral("预检报告 schema 不支持"); return false; }
    r.reportId = v.value("reportId").toString(); r.jobId = v.value("jobId").toString(); r.createdAt = v.value("createdAt").toString();
    r.passed = v.value("passed").toBool(); r.exportAllowed = v.value("exportAllowed").toBool(); r.hardwareValidated = v.value("hardwareValidated").toBool();
    r.mode = v.value("mode").toString(); r.conclusion = v.value("conclusion").toString(); r.bindings = v.value("bindings").toMap();
    r.reportDigest = v.value("reportDigest").toString();
    if (r.reportId.isEmpty() || r.jobId.isEmpty() || r.bindings.isEmpty() || r.reportDigest.isEmpty()) { error = QStringLiteral("预检报告缺少关键字段"); return false; }
    if (digestOf(QVariantMap{{"reportId", r.reportId}, {"jobId", r.jobId}, {"passed", r.passed}, {"mode", r.mode}, {"bindings", r.bindings}}) != r.reportDigest) {
        error = QStringLiteral("预检报告摘要不匹配（证书被篡改或损坏）"); return false;
    }
    report = r; return true;
}
TimedPreflightReport createTimedPreflightReport(const TimedPreflightResult &result, const TimedPreflightContext &context)
{
    TimedPreflightReport r; r.jobId = result.jobId; r.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    r.passed = result.preflightPassed; r.exportAllowed = result.preflightPassed; r.hardwareValidated = false;
    r.mode = context.demoMode ? "demo" : "offline";
    r.conclusion = r.passed ? (context.demoMode ? "DEMO_PREFLIGHT_PASSED_NOT_FOR_REAL" : "OFFLINE_PREFLIGHT_PASSED_NOT_FOR_REAL") : "PREFLIGHT_BLOCKED";
    r.bindings = contextBindings(context);
    r.reportId = digestOf(QVariantMap{{"jobId", r.jobId}, {"createdAt", r.createdAt}, {"bindings", r.bindings}, {"passed", r.passed}}).left(24);
    r.reportDigest = digestOf(QVariantMap{{"reportId", r.reportId}, {"jobId", r.jobId}, {"passed", r.passed}, {"mode", r.mode}, {"bindings", r.bindings}});
    return r;
}
PreflightReportValidation validateTimedPreflightReport(const TimedPreflightReport &report, const TimedPreflightContext &currentContext)
{
    PreflightReportValidation out;
    if (report.reportDigest.isEmpty() || report.bindings.isEmpty()) { out.code = "REPORT_INVALID"; out.reason = QStringLiteral("预检报告缺失摘要/绑定信息"); return out; }
    if (digestOf(QVariantMap{{"reportId", report.reportId}, {"jobId", report.jobId}, {"passed", report.passed}, {"mode", report.mode}, {"bindings", report.bindings}}) != report.reportDigest) {
        out.code = "REPORT_TAMPERED"; out.reason = QStringLiteral("预检报告摘要不匹配"); return out;
    }
    const QVariantMap current = contextBindings(currentContext);
    const QStringList keys{"trajectory", "tool", "scene", "limits", "algorithm"};
    for (const QString &key : keys) {
        const QString oldDigest = report.bindings.value(key).toString();
        const QString newDigest = current.value(key).toString();
        if (oldDigest.isEmpty() || oldDigest != newDigest)
            out.differences.push_back(QVariantMap{{"field", key}, {"oldDigest", oldDigest}, {"newDigest", newDigest}});
    }
    if (!out.differences.isEmpty()) {
        out.valid = false; out.code = "REPORT_STALE";
        out.reason = QStringLiteral("预检报告已失效：轨迹/工具/场景/限值/算法摘要发生变化，需重新预检");
        return out;
    }
    out.valid = true;
    out.usableForRealMachine = false;
    out.code = report.mode == "demo" ? "DEMO_PREFLIGHT_NOT_FOR_REAL" : "OFFLINE_PREFLIGHT_NOT_FOR_REAL";
    out.reason = QStringLiteral("演示/离线预检不能用于实机（hardwareValidated=false，需现场授权与实际设备验收）");
    return out;
}
QVariantMap PreflightReportValidation::toVariant() const
{
    return QVariantMap{{"valid", valid}, {"usableForRealMachine", usableForRealMachine}, {"code", code},
        {"reason", reason}, {"differences", differences}};
}

void TimedPreviewRequestGate::cancelActive()
{
    if (m_activeCancel) m_activeCancel->store(true);
    m_activeCancel.reset();
}
TimedPreviewToken TimedPreviewRequestGate::begin(const QString &taskId)
{
    if (!m_taskId.isEmpty() && taskId != m_taskId) { ++m_generation; cancelActive(); }
    m_taskId = taskId;
    m_pageOpen = true;
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_activeCancel = cancel;
    const quint64 rid = ++m_requestId;
    m_latestRequestId = rid;
    TimedPreviewToken token; token.requestId = rid; token.generation = m_generation; token.taskId = taskId; token.cancel = cancel;
    return token;
}
void TimedPreviewRequestGate::switchTask(const QString &taskId)
{
    ++m_generation; cancelActive(); m_taskId = taskId; m_latestRequestId = 0;
}
void TimedPreviewRequestGate::closePage()
{
    ++m_generation; cancelActive(); m_pageOpen = false; m_latestRequestId = 0;
}
bool TimedPreviewRequestGate::accepts(const TimedPreviewToken &token) const
{
    return m_pageOpen && token.generation == m_generation && token.taskId == m_taskId &&
           token.requestId == m_latestRequestId && token.cancel && !token.cancel->load();
}
bool TimedPreviewRequestGate::recordIfAccepted(const TimedPreviewToken &token)
{
    if (!accepts(token)) return false;
    ++m_acceptedCount; return true;
}

} // namespace sanding_ui
