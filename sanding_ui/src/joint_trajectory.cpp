/**
 * @file joint_trajectory.cpp
 * @brief 六轴关节时间轨迹解析、校验与插值采样实现。
 */
#include "sanding_ui/joint_trajectory.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>

#include <algorithm>
#include <cmath>
#include <limits>

namespace sanding_ui
{
    namespace
    {
        constexpr double kEpsilon = 1e-9;

        bool finiteVector(const JointVector &v)
        {
            return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); });
        }

        bool readVector(const QJsonValue &value, JointVector &out)
        {
            if (!value.isArray())
                return false;
            const QJsonArray array = value.toArray();
            if (array.size() != kJointCount)
                return false;
            for (int i = 0; i < kJointCount; ++i)
            {
                const QJsonValue item = array.at(i);
                if (!item.isDouble())
                    return false;
                out[static_cast<std::size_t>(i)] = item.toDouble();
            }
            return finiteVector(out);
        }

        QJsonArray writeVector(const JointVector &v)
        {
            QJsonArray array;
            for (double x : v)
                array.append(x);
            return array;
        }

        /** @brief 三次 Hermite 基函数及其导数（自变量 u∈[0,1]） */
        struct CubicBasis
        {
            double h00, h10, h01, h11;
            double d00, d10, d01, d11;
            double dd00, dd10, dd01, dd11;
        };

        CubicBasis cubicBasis(double u)
        {
            const double u2 = u * u;
            const double u3 = u2 * u;
            CubicBasis b;
            b.h00 = 2 * u3 - 3 * u2 + 1;
            b.h10 = u3 - 2 * u2 + u;
            b.h01 = -2 * u3 + 3 * u2;
            b.h11 = u3 - u2;
            b.d00 = 6 * u2 - 6 * u;
            b.d10 = 3 * u2 - 4 * u + 1;
            b.d01 = -6 * u2 + 6 * u;
            b.d11 = 3 * u2 - 2 * u;
            b.dd00 = 12 * u - 6;
            b.dd10 = 6 * u - 4;
            b.dd01 = -12 * u + 6;
            b.dd11 = 6 * u - 2;
            return b;
        }

        /** @brief 五次 Hermite 基函数及其一/二阶导数 */
        struct QuinticBasis
        {
            double s0, s1, s2, s3, s4, s5;
            double d0, d1, d2, d3, d4, d5;
            double dd0, dd1, dd2, dd3, dd4, dd5;
        };

        QuinticBasis quinticBasis(double u)
        {
            const double u2 = u * u;
            const double u3 = u2 * u;
            const double u4 = u3 * u;
            const double u5 = u4 * u;
            QuinticBasis b;
            b.s0 = 1 - 10 * u3 + 15 * u4 - 6 * u5;
            b.s1 = u - 6 * u3 + 8 * u4 - 3 * u5;
            b.s2 = 0.5 * u2 - 1.5 * u3 + 1.5 * u4 - 0.5 * u5;
            b.s3 = 10 * u3 - 15 * u4 + 6 * u5;
            b.s4 = -4 * u3 + 7 * u4 - 3 * u5;
            b.s5 = 0.5 * u3 - u4 + 0.5 * u5;
            b.d0 = -30 * u2 + 60 * u3 - 30 * u4;
            b.d1 = 1 - 18 * u2 + 32 * u3 - 15 * u4;
            b.d2 = u - 4.5 * u2 + 6 * u3 - 2.5 * u4;
            b.d3 = 30 * u2 - 60 * u3 + 30 * u4;
            b.d4 = -12 * u2 + 28 * u3 - 15 * u4;
            b.d5 = 1.5 * u2 - 4 * u3 + 2.5 * u4;
            b.dd0 = -60 * u + 180 * u2 - 120 * u3;
            b.dd1 = -36 * u + 96 * u2 - 60 * u3;
            b.dd2 = 1 - 9 * u + 18 * u2 - 10 * u3;
            b.dd3 = 60 * u - 180 * u2 + 120 * u3;
            b.dd4 = -24 * u + 84 * u2 - 60 * u3;
            b.dd5 = 3 * u - 12 * u2 + 10 * u3;
            return b;
        }

        /** @brief 段内插值，依据端点导数完整度选择五次/三次/线性 */
        JointTrajectoryPoint interpolate(const JointTrajectoryPoint &p0,
                                         const JointTrajectoryPoint &p1,
                                         double t, double h)
        {
            JointTrajectoryPoint result;
            result.t = t;
            result.hasVelocity = true;
            result.hasAcceleration = true;
            const double u = h > 0.0 ? (t - p0.t) / h : 0.0;

            if (p0.hasVelocity && p0.hasAcceleration && p1.hasVelocity && p1.hasAcceleration)
            {
                const QuinticBasis b = quinticBasis(u);
                for (int i = 0; i < kJointCount; ++i)
                {
                    const auto a = static_cast<std::size_t>(i);
                    result.position[a] = b.s0 * p0.position[a] + h * b.s1 * p0.velocity[a]
                                       + h * h * b.s2 * p0.acceleration[a]
                                       + b.s3 * p1.position[a] + h * b.s4 * p1.velocity[a]
                                       + h * h * b.s5 * p1.acceleration[a];
                    result.velocity[a] = (b.d0 * p0.position[a] + h * b.d1 * p0.velocity[a]
                                        + h * h * b.d2 * p0.acceleration[a]
                                        + b.d3 * p1.position[a] + h * b.d4 * p1.velocity[a]
                                        + h * h * b.d5 * p1.acceleration[a]) / h;
                    result.acceleration[a] = (b.dd0 * p0.position[a] + h * b.dd1 * p0.velocity[a]
                                            + h * h * b.dd2 * p0.acceleration[a]
                                            + b.dd3 * p1.position[a] + h * b.dd4 * p1.velocity[a]
                                            + h * h * b.dd5 * p1.acceleration[a]) / (h * h);
                }
            }
            else if (p0.hasVelocity && p1.hasVelocity)
            {
                const CubicBasis b = cubicBasis(u);
                for (int i = 0; i < kJointCount; ++i)
                {
                    const auto a = static_cast<std::size_t>(i);
                    result.position[a] = b.h00 * p0.position[a] + h * b.h10 * p0.velocity[a]
                                       + b.h01 * p1.position[a] + h * b.h11 * p1.velocity[a];
                    result.velocity[a] = (b.d00 * p0.position[a] + h * b.d10 * p0.velocity[a]
                                        + b.d01 * p1.position[a] + h * b.d11 * p1.velocity[a]) / h;
                    result.acceleration[a] = (b.dd00 * p0.position[a] + h * b.dd10 * p0.velocity[a]
                                            + b.dd01 * p1.position[a] + h * b.dd11 * p1.velocity[a]) / (h * h);
                }
            }
            else
            {
                for (int i = 0; i < kJointCount; ++i)
                {
                    const auto a = static_cast<std::size_t>(i);
                    const double delta = p1.position[a] - p0.position[a];
                    result.position[a] = p0.position[a] + u * delta;
                    result.velocity[a] = delta / h;
                    result.acceleration[a] = 0.0;
                }
            }
            return result;
        }

        bool within(double value, double bound, double tolerance)
        {
            return std::abs(value) <= bound + tolerance;
        }
    } // namespace

    bool MotionLimits::allValid() const
    {
        return std::all_of(axis.begin(), axis.end(), [](const AxisLimit &l) { return l.valid; });
    }

    double JointTrajectory::startTime() const
    {
        return points.isEmpty() ? 0.0 : points.first().t;
    }

    double JointTrajectory::endTime() const
    {
        return points.isEmpty() ? 0.0 : points.last().t;
    }

    double JointTrajectory::duration() const
    {
        return endTime() - startTime();
    }

    QByteArray JointTrajectoryCodec::toJson(const JointTrajectory &trajectory)
    {
        QJsonObject root;
        root.insert(QStringLiteral("schema_version"), trajectory.schemaVersion);
        root.insert(QStringLiteral("robot_model"), trajectory.robotModel);
        QJsonArray names;
        for (const QString &name : trajectory.jointNames)
            names.append(name);
        root.insert(QStringLiteral("joint_names"), names);
        root.insert(QStringLiteral("time_unit"), trajectory.timeUnit);
        root.insert(QStringLiteral("angle_unit"), trajectory.angleUnit);
        root.insert(QStringLiteral("tool_version"), trajectory.toolVersion);
        root.insert(QStringLiteral("payload_version"), trajectory.payloadVersion);
        root.insert(QStringLiteral("base_frame_version"), trajectory.baseFrameVersion);
        root.insert(QStringLiteral("limit_profile"), trajectory.limitProfile);
        QJsonArray points;
        for (const JointTrajectoryPoint &point : trajectory.points)
        {
            QJsonObject item;
            item.insert(QStringLiteral("t"), point.t);
            item.insert(QStringLiteral("q"), writeVector(point.position));
            if (point.hasVelocity)
                item.insert(QStringLiteral("qd"), writeVector(point.velocity));
            if (point.hasAcceleration)
                item.insert(QStringLiteral("qdd"), writeVector(point.acceleration));
            points.append(item);
        }
        root.insert(QStringLiteral("points"), points);
        return QJsonDocument(root).toJson(QJsonDocument::Compact);
    }

    QByteArray JointTrajectoryCodec::computeContentHash(const JointTrajectory &trajectory)
    {
        JointTrajectory copy = trajectory;
        copy.contentHash.clear();
        return QCryptographicHash::hash(toJson(copy), QCryptographicHash::Sha256).toHex();
    }

    bool JointTrajectoryCodec::fromJson(const QByteArray &data, JointTrajectory &out,
                                        QString &error, const TrajectoryConfig &config)
    {
        if (data.isEmpty())
        {
            error = QStringLiteral("轨迹内容为空");
            return false;
        }
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject())
        {
            error = QStringLiteral("轨迹 JSON 解析失败：%1").arg(parseError.errorString());
            return false;
        }
        const QJsonObject root = document.object();

        JointTrajectory trajectory;
        trajectory.schemaVersion = root.value(QStringLiteral("schema_version")).toInt(-1);
        if (trajectory.schemaVersion != 1)
        {
            error = QStringLiteral("不支持的轨迹 schema 版本");
            return false;
        }
        trajectory.robotModel = root.value(QStringLiteral("robot_model")).toString();
        trajectory.timeUnit = root.value(QStringLiteral("time_unit")).toString(QStringLiteral("s"));
        trajectory.angleUnit = root.value(QStringLiteral("angle_unit")).toString(QStringLiteral("deg"));
        trajectory.toolVersion = root.value(QStringLiteral("tool_version")).toString();
        trajectory.payloadVersion = root.value(QStringLiteral("payload_version")).toString();
        trajectory.baseFrameVersion = root.value(QStringLiteral("base_frame_version")).toString();
        trajectory.limitProfile = root.value(QStringLiteral("limit_profile")).toString();
        if (trajectory.robotModel.trimmed().isEmpty())
        {
            error = QStringLiteral("轨迹缺少 robot_model");
            return false;
        }
        if (trajectory.timeUnit != QStringLiteral("s"))
        {
            error = QStringLiteral("轨迹时间单位必须为 s");
            return false;
        }
        if (trajectory.angleUnit != QStringLiteral("deg") && trajectory.angleUnit != QStringLiteral("rad"))
        {
            error = QStringLiteral("轨迹角度单位非法：%1").arg(trajectory.angleUnit);
            return false;
        }

        const QJsonArray names = root.value(QStringLiteral("joint_names")).toArray();
        if (names.size() != kJointCount)
        {
            error = QStringLiteral("轨迹关节名称数量必须为 %1").arg(kJointCount);
            return false;
        }
        for (const QJsonValue &name : names)
            trajectory.jointNames.append(name.toString());

        const QJsonValue pointsValue = root.value(QStringLiteral("points"));
        if (!pointsValue.isArray() || pointsValue.toArray().isEmpty())
        {
            error = QStringLiteral("轨迹不含轨迹点");
            return false;
        }
        const QJsonArray points = pointsValue.toArray();
        if (points.size() > config.maxPoints)
        {
            error = QStringLiteral("轨迹点数超过上限 %1").arg(config.maxPoints);
            return false;
        }

        double previousTime = -std::numeric_limits<double>::infinity();
        for (const QJsonValue &value : points)
        {
            if (!value.isObject())
            {
                error = QStringLiteral("轨迹点必须为对象");
                return false;
            }
            const QJsonObject item = value.toObject();
            JointTrajectoryPoint point;
            const QJsonValue timeValue = item.value(QStringLiteral("t"));
            if (!timeValue.isDouble() || !std::isfinite(timeValue.toDouble()))
            {
                error = QStringLiteral("轨迹点时间非有限数值");
                return false;
            }
            point.t = timeValue.toDouble();
            if (point.t <= previousTime + kEpsilon)
            {
                error = QStringLiteral("轨迹时间必须严格递增");
                return false;
            }
            previousTime = point.t;
            if (!readVector(item.value(QStringLiteral("q")), point.position))
            {
                error = QStringLiteral("轨迹点缺少合法六轴位置 q");
                return false;
            }
            if (item.contains(QStringLiteral("qd")))
            {
                if (!readVector(item.value(QStringLiteral("qd")), point.velocity))
                {
                    error = QStringLiteral("轨迹点速度 qd 非法");
                    return false;
                }
                point.hasVelocity = true;
            }
            if (item.contains(QStringLiteral("qdd")))
            {
                if (!readVector(item.value(QStringLiteral("qdd")), point.acceleration))
                {
                    error = QStringLiteral("轨迹点加速度 qdd 非法");
                    return false;
                }
                point.hasAcceleration = true;
            }
            trajectory.points.append(point);
        }

        if (trajectory.duration() > config.maxDurationSec)
        {
            error = QStringLiteral("轨迹时长超过上限 %1 s").arg(config.maxDurationSec);
            return false;
        }

        const QString hashText = root.value(QStringLiteral("content_sha256")).toString();
        if (!hashText.isEmpty())
        {
            const QByteArray expected = hashText.toLower().toLatin1();
            const QByteArray actual = computeContentHash(trajectory);
            if (expected != actual)
            {
                error = QStringLiteral("轨迹内容校验不匹配");
                return false;
            }
            trajectory.contentHash = actual;
        }

        out = trajectory;
        return true;
    }

    bool JointTrajectoryCodec::loadFile(const QString &path, JointTrajectory &out, QString &error,
                                        qint64 maxBytes, const TrajectoryConfig &config)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
        {
            error = QStringLiteral("无法打开轨迹文件");
            return false;
        }
        if (file.size() > maxBytes)
        {
            error = QStringLiteral("轨迹文件超过大小上限");
            return false;
        }
        const QByteArray data = file.read(maxBytes + 1);
        if (data.size() > maxBytes)
        {
            error = QStringLiteral("轨迹文件超过大小上限");
            return false;
        }
        return fromJson(data, out, error, config);
    }

    TrajectoryValidationResult TrajectoryValidator::validate(const JointTrajectory &trajectory,
                                                             const MotionLimits &limits,
                                                             const TrajectoryConfig &config,
                                                             const JointVector *currentPosition)
    {
        TrajectoryValidationResult result;
        if (!limits.allValid())
        {
            result.code = QStringLiteral("LIMITS_MISSING");
            result.message = QStringLiteral("运动限制档案缺失或不合法");
            return result;
        }
        if (trajectory.points.size() < 2)
        {
            result.code = QStringLiteral("TOO_FEW_POINTS");
            result.message = QStringLiteral("轨迹至少需要两个轨迹点");
            return result;
        }
        if (trajectory.points.size() > config.maxPoints)
        {
            result.code = QStringLiteral("TOO_MANY_POINTS");
            result.message = QStringLiteral("轨迹点数超过上限");
            return result;
        }
        if (trajectory.duration() > config.maxDurationSec)
        {
            result.code = QStringLiteral("TOO_LONG");
            result.message = QStringLiteral("轨迹时长超过上限");
            return result;
        }

        const double positionTolerance = 1e-6;
        const double dynamicTolerance = 1e-6;
        for (const JointTrajectoryPoint &point : trajectory.points)
        {
            if (!finiteVector(point.position))
            {
                result.code = QStringLiteral("NON_FINITE");
                result.message = QStringLiteral("轨迹含非有限位置");
                return result;
            }
            for (int i = 0; i < kJointCount; ++i)
            {
                const auto a = static_cast<std::size_t>(i);
                const AxisLimit &limit = limits.axis[a];
                if (point.position[a] < limit.minPosition - positionTolerance
                    || point.position[a] > limit.maxPosition + positionTolerance)
                {
                    result.code = QStringLiteral("POSITION_LIMIT");
                    result.message = QStringLiteral("第 %1 轴位置超出范围").arg(i + 1);
                    return result;
                }
                if (point.hasVelocity
                    && !within(point.velocity[a], limit.maxVelocity, dynamicTolerance))
                {
                    result.code = QStringLiteral("VELOCITY_LIMIT");
                    result.message = QStringLiteral("第 %1 轴速度超出范围").arg(i + 1);
                    return result;
                }
                if (point.hasAcceleration
                    && !within(point.acceleration[a], limit.maxAcceleration, dynamicTolerance))
                {
                    result.code = QStringLiteral("ACCELERATION_LIMIT");
                    result.message = QStringLiteral("第 %1 轴加速度超出范围").arg(i + 1);
                    return result;
                }
            }
        }

        if (currentPosition)
        {
            for (int i = 0; i < kJointCount; ++i)
            {
                const auto a = static_cast<std::size_t>(i);
                if (std::abs(trajectory.points.first().position[a] - (*currentPosition)[a])
                    > config.startTolerance + positionTolerance)
                {
                    result.code = QStringLiteral("START_MISMATCH");
                    result.message = QStringLiteral("轨迹首点与当前轴位置不匹配");
                    return result;
                }
            }
        }

        const int checkSamples = std::max(2, config.interpolationCheckSamples);
        const double jerkEps = 1e-5;
        const TrajectorySampler sampler(trajectory);
        for (int segment = 0; segment + 1 < trajectory.points.size(); ++segment)
        {
            const JointTrajectoryPoint &p0 = trajectory.points.at(segment);
            const JointTrajectoryPoint &p1 = trajectory.points.at(segment + 1);
            const double h = p1.t - p0.t;
            if (h < config.minSampleDt)
            {
                result.code = QStringLiteral("INVALID_SEGMENT");
                result.message = QStringLiteral("轨迹段时长过小");
                return result;
            }
            if (p0.hasVelocity != p1.hasVelocity || p0.hasAcceleration != p1.hasAcceleration)
            {
                result.code = QStringLiteral("INCONSISTENT_DERIVATIVES");
                result.message = QStringLiteral("相邻轨迹点导数完整度不一致");
                return result;
            }
            for (int k = 1; k < checkSamples; ++k)
            {
                const double u = static_cast<double>(k) / checkSamples;
                const JointTrajectoryPoint sample = sampler.sampleAt(segment, p0.t + u * h);
                for (int i = 0; i < kJointCount; ++i)
                {
                    const auto a = static_cast<std::size_t>(i);
                    const AxisLimit &limit = limits.axis[a];
                    if (sample.position[a] < limit.minPosition - positionTolerance
                        || sample.position[a] > limit.maxPosition + positionTolerance)
                    {
                        result.code = QStringLiteral("INTERP_POSITION_LIMIT");
                        result.message = QStringLiteral("插补段第 %1 轴位置超出范围").arg(i + 1);
                        return result;
                    }
                    if (!within(sample.velocity[a], limit.maxVelocity, dynamicTolerance))
                    {
                        result.code = QStringLiteral("INTERP_VELOCITY_LIMIT");
                        result.message = QStringLiteral("插补段第 %1 轴速度超出范围").arg(i + 1);
                        return result;
                    }
                    if (!within(sample.acceleration[a], limit.maxAcceleration, dynamicTolerance))
                    {
                        result.code = QStringLiteral("INTERP_ACCELERATION_LIMIT");
                        result.message = QStringLiteral("插补段第 %1 轴加速度超出范围").arg(i + 1);
                        return result;
                    }
                    if (limit.maxJerk > 0.0)
                    {
                        const double t = p0.t + u * h;
                        const double before = std::max(p0.t, t - jerkEps);
                        const double after = std::min(p1.t, t + jerkEps);
                        if (after > before)
                        {
                            const JointTrajectoryPoint low = sampler.sampleAt(segment, before);
                            const JointTrajectoryPoint high = sampler.sampleAt(segment, after);
                            const double jerk = (high.acceleration[a] - low.acceleration[a])
                                              / (after - before);
                            if (!within(jerk, limit.maxJerk, dynamicTolerance))
                            {
                                result.code = QStringLiteral("INTERP_JERK_LIMIT");
                                result.message = QStringLiteral("插补段第 %1 轴 jerk 超出范围").arg(i + 1);
                                return result;
                            }
                        }
                    }
                }
            }
        }

        result.valid = true;
        result.code = QStringLiteral("OK");
        result.message = QStringLiteral("轨迹校验通过");
        return result;
    }

    TrajectorySampler::TrajectorySampler(const JointTrajectory &trajectory)
        : m_trajectory(trajectory), m_valid(trajectory.points.size() >= 2)
    {
    }

    int TrajectorySampler::segmentCount() const
    {
        return m_valid ? m_trajectory.points.size() - 1 : 0;
    }

    int TrajectorySampler::segmentForTime(double t) const
    {
        if (!m_valid)
            return 0;
        const int last = segmentCount() - 1;
        for (int i = 0; i < segmentCount(); ++i)
        {
            if (t < m_trajectory.points.at(i + 1).t || i == last)
                return i;
        }
        return last;
    }

    JointTrajectoryPoint TrajectorySampler::sampleAt(int segment, double t) const
    {
        if (!m_valid)
            return JointTrajectoryPoint();
        segment = std::clamp(segment, 0, segmentCount() - 1);
        const JointTrajectoryPoint &p0 = m_trajectory.points.at(segment);
        const JointTrajectoryPoint &p1 = m_trajectory.points.at(segment + 1);
        if (t <= p0.t)
            return p0;
        if (t >= p1.t)
            return p1;
        return interpolate(p0, p1, t, p1.t - p0.t);
    }

    JointTrajectoryPoint TrajectorySampler::sample(double t) const
    {
        return sampleAt(segmentForTime(t), t);
    }

} // namespace sanding_ui
