#ifndef JOINT_TRAJECTORY_H
#define JOINT_TRAJECTORY_H

/**
 * @file joint_trajectory.h
 * @brief 六轴关节时间轨迹的数据契约、解析、全段校验与连续采样。
 *
 * 本模块为纯计算实现，不访问设备、不访问 UI，可在离线单元测试中直接验证。
 * 轨迹文件为版本化 JSON，包含模型/关节顺序/单位/工具与坐标版本及 SHA-256 内容校验。
 */

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>
#include <array>

namespace sanding_ui
{

constexpr int kJointCount = 6;

using JointVector = std::array<double, kJointCount>;

/** @brief 单个轨迹航点：严格递增时间 + 六轴位置，可选速度/加速度 */
struct JointTrajectoryPoint
{
    double t = 0.0;
    JointVector position{};
    JointVector velocity{};
    JointVector acceleration{};
    bool hasVelocity = false;
    bool hasAcceleration = false;
};

/** @brief 单轴位置/速度/加速度/jerk 限制；valid=false 表示禁止真实执行 */
struct AxisLimit
{
    double minPosition = 0.0;
    double maxPosition = 0.0;
    double maxVelocity = 0.0;
    double maxAcceleration = 0.0;
    double maxJerk = 0.0;
    bool valid = false;
};

/** @brief 六轴运动限制档案 */
struct MotionLimits
{
    std::array<AxisLimit, kJointCount> axis{};
    bool allValid() const;
};

/** @brief 轨迹解析/校验规模与容差配置 */
struct TrajectoryConfig
{
    int maxPoints = 20000;
    double maxDurationSec = 300.0;
    double minSampleDt = 1e-6;
    double startTolerance = 1.0;
    int interpolationCheckSamples = 16;
};

/** @brief 校验结果 */
struct TrajectoryValidationResult
{
    bool valid = false;
    QString code;
    QString message;
};

/** @brief 完整六轴关节时间轨迹 */
struct JointTrajectory
{
    int schemaVersion = 1;
    QString robotModel;
    QStringList jointNames;
    QString timeUnit = QStringLiteral("s");
    QString angleUnit = QStringLiteral("deg");
    QString toolVersion;
    QString payloadVersion;
    QString baseFrameVersion;
    QString limitProfile;
    QByteArray contentHash;
    QVector<JointTrajectoryPoint> points;

    double startTime() const;
    double endTime() const;
    double duration() const;
};

/** @brief 轨迹 JSON 编解码与内容校验 */
class JointTrajectoryCodec
{
public:
    /** @brief 从 JSON 字节解析轨迹；校验 schema、字段、有限性、时间单调与点数上限 */
    static bool fromJson(const QByteArray &data, JointTrajectory &out, QString &error,
                         const TrajectoryConfig &config = TrajectoryConfig());
    /** @brief 序列化轨迹为 JSON（不含 contentHash 字段） */
    static QByteArray toJson(const JointTrajectory &trajectory);
    /** @brief 计算除 contentHash 外内容的 SHA-256 */
    static QByteArray computeContentHash(const JointTrajectory &trajectory);
    /** @brief 从文件读取轨迹，受 maxBytes 限制 */
    static bool loadFile(const QString &path, JointTrajectory &out, QString &error,
                         qint64 maxBytes = 8 * 1024 * 1024,
                         const TrajectoryConfig &config = TrajectoryConfig());
};

/** @brief 全段与插补段运动约束校验，纯函数 */
class TrajectoryValidator
{
public:
    static TrajectoryValidationResult validate(const JointTrajectory &trajectory,
                                               const MotionLimits &limits,
                                               const TrajectoryConfig &config = TrajectoryConfig(),
                                               const JointVector *currentPosition = nullptr);
};

/** @brief 分段五次/三次/线性插值采样，只读取不可变轨迹 */
class TrajectorySampler
{
public:
    explicit TrajectorySampler(const JointTrajectory &trajectory);

    bool isValid() const { return m_valid; }
    int segmentCount() const;
    /** @brief 归位时间到所在段索引（越界返回边界段） */
    int segmentForTime(double t) const;
    /** @brief 在指定段内按绝对时间采样位置/速度/加速度 */
    JointTrajectoryPoint sampleAt(int segment, double t) const;
    /** @brief 按绝对时间采样，自动定位段；超界钳制到端点 */
    JointTrajectoryPoint sample(double t) const;

private:
    JointTrajectory m_trajectory;
    bool m_valid = false;
};

} // namespace sanding_ui

#endif // JOINT_TRAJECTORY_H
