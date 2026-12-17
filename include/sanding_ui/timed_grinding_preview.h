#ifndef TIMED_GRINDING_PREVIEW_H
#define TIMED_GRINDING_PREVIEW_H

/**
 * @file timed_grinding_preview.h
 * @brief V1.20 轨迹定时与三维预检纯离线模块：设备周期时间轴、工艺速度偏差与总工时、
 *        离散点与插补中间量/碰撞最终预检、只读播放采样、预检报告摘要失效与演示隔离、
 *        预览请求取消/迟到结果隔离。不发送机器人指令、不声明硬件验收。
 */
#include "sanding_ui/grinding_collision_check.h"
#include "sanding_ui/joint_trajectory.h"

#include <QVariantList>
#include <QVariantMap>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace sanding_ui {

struct TimedMotionPoint {
    KrJointVector joints{};
    int segmentIndex = -1;
    QString segmentType = QStringLiteral("contact"); ///< contact/transition/approach/retract
    QString targetId;
    QString workObjectId;
    double pathLengthMm = 0.0;
    bool hasPathLength = false;
    double processSpeedTargetMmS = 0.0;
};

struct TimedTrajectoryRequest {
    QString jobId;
    QString pathDigest;
    QString toolDigest;
    QString limitsProfile;
    std::vector<TimedMotionPoint> waypoints;
    double cycleTimeSec = 0.01;
    MotionLimits limits;
    bool hasProcessSpeed = false;
    double processSpeedTargetMmS = 80.0;
    double maxProcessSpeedDeviationRatio = 0.2;
    double maxDurationSec = 3600.0;
    qint64 maxChecks = 1000000;
};

struct TimedTrajectorySample {
    double timeSec = 0.0;
    KrJointVector joints{};
    int segmentIndex = -1;
    QString segmentType;
    QString targetId;
    QString workObjectId;
    double processSpeedActualMmS = 0.0;
    double processSpeedTargetMmS = 0.0;
    double speedDeviationRatio = 0.0;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, TimedTrajectorySample &sample, QString &error);
};

struct TimedTrajectoryResult {
    int schemaVersion = 1;
    QString algorithmVersion = QStringLiteral("timed-grinding-preview-v1");
    bool ok = false;
    bool handoffAllowed = false;
    bool hardwareValidated = false;
    QString status;
    QString error;
    QString jobId;
    QString pathDigest;
    QString toolDigest;
    QString limitsProfile;
    double cycleTimeSec = 0.0;
    double totalDurationSec = 0.0;
    double maxProcessSpeedDeviationRatio = 0.0;
    std::vector<TimedTrajectorySample> samples;
    QVariantList issues;
    QVariantMap metrics;
    QString summary;

    bool validate(QString &error, bool requireHandoff = false) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, TimedTrajectoryResult &result, QString &error);
};

/** @brief 5.1 按设备档案周期生成严格递增时间轴；报告工艺速度偏差/总工时，无法满足约束拒绝。 */
TimedTrajectoryResult planTimedTrajectory(const TimedTrajectoryRequest &request);

struct TimedPreflightIssue {
    QString code;
    QString axis;
    double timeStartSec = 0.0;
    double timeEndSec = 0.0;
    QString constraint;
    QString objectA, objectB;
    int segmentIndex = -1;
    QString message;
    QVariantMap toVariant() const;
};

struct TimedPreflightRequest {
    TimedTrajectoryResult timed;
    MotionLimits limits;
    CollisionScene scene;
    Kr210ModelProfile profile;
    RigidPose tcpToFlange;
    bool hasTcpToFlange = false;
    std::vector<AuthorizedContact> authorizedContacts;
    QString sceneDigestExpected;
    int interpolationCheckSamples = 8; ///< 每段额外中间采样
    double collisionSampleStepDeg = 1.0;
    qint64 maxChecks = 5000000;
};

struct TimedPreflightResult {
    int schemaVersion = 1;
    QString algorithmVersion = QStringLiteral("timed-preflight-v1");
    bool ok = false;
    bool discretePassed = false;
    bool interpolationPassed = false;
    bool collisionFree = false;
    bool sceneComplete = false;
    bool preflightPassed = false;
    bool exportAllowed = false;
    bool handoffAllowed = false;
    bool hardwareValidated = false;
    QString status;
    QString error;
    QString jobId;
    QString pathDigest;
    QString toolDigest;
    QString limitsProfile;
    QString sceneDigest;
    double totalDurationSec = 0.0;
    double maxTrackErrorDeg = 0.0;
    double maxProcessSpeedDeviationRatio = 0.0;
    QVariantList issues;
    CollisionCheckResult collision;
    QVariantMap metrics;
    QString summary;

    bool validate(QString &error, bool requireHandoff = false) const;
    QVariantMap toVariant() const;
};

/** @brief 5.2 最终预检：离散点与插补中间量轴限/速度/加速度/加加速度 + 全段碰撞。 */
TimedPreflightResult runTimedPreflight(const TimedPreflightRequest &request);

/** @brief 5.3 只读播放器：播放/暂停/拖动/单步/倍率均按同一时间戳采样，原始摘要不变。 */
struct TimedPlayerFrame {
    double timeSec = 0.0;
    KrJointVector joints{};
    int segmentIndex = -1;
    QString segmentType;
    QString targetId;
    bool hasToolPose = false;
    RigidPose baseToFlange;
    RigidPose baseToTcp;
};
class TimedTrajectoryPlayer {
public:
    bool load(const TimedTrajectoryResult &plan, const Kr210ModelProfile *profile = nullptr,
              const RigidPose *tcpToFlange = nullptr, QString *error = nullptr);
    QString sourceDigest() const { return m_sourceDigest; }
    double durationSec() const;
    double currentTimeSec() const { return m_timeSec; }
    double rate() const { return m_rate; }
    bool playing() const { return m_playing; }
    void play();
    void pause();
    void seek(double timeSec);
    void step(double dtSec);
    void setRate(double rate);
    void advance(double realDtSec);
    TimedPlayerFrame sampleAt(double timeSec) const;
    TimedPlayerFrame current() const { return sampleAt(m_timeSec); }
private:
    TimedTrajectoryResult m_plan;
    Kr210ModelProfile m_profile;
    bool m_hasProfile = false;
    RigidPose m_tcpToFlange;
    bool m_hasTcp = false;
    QString m_sourceDigest;
    double m_timeSec = 0.0;
    double m_rate = 1.0;
    bool m_playing = false;
};

/** @brief 5.4 预检报告：绑定轨迹/工具/场景/限值/算法摘要；修改即失效并展示新旧差异。 */
struct TimedPreflightContext {
    QString trajectoryDigest;
    QString toolDigest;
    QString sceneDigest;
    QString limitsProfile;
    QString algorithmVersion = QStringLiteral("timed-preflight-v1");
    bool demoMode = false;
};
struct TimedPreflightReport {
    int schemaVersion = 1;
    QString reportId;
    QString jobId;
    QString createdAt;
    bool passed = false;
    bool exportAllowed = false;
    bool hardwareValidated = false;
    QString mode; ///< offline / demo
    QString conclusion;
    QVariantMap bindings; ///< trajectory/tool/scene/limits/algorithm
    QString reportDigest;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, TimedPreflightReport &report, QString &error);
};
struct PreflightReportValidation {
    bool valid = false;
    bool usableForRealMachine = false;
    QString code;
    QString reason;
    QVariantList differences; ///< {field, oldDigest, newDigest}
    QVariantMap toVariant() const;
};
TimedPreflightReport createTimedPreflightReport(const TimedPreflightResult &result,
                                                 const TimedPreflightContext &context);
PreflightReportValidation validateTimedPreflightReport(const TimedPreflightReport &report,
                                                       const TimedPreflightContext &currentContext);

/** @brief 5.5 请求门：切换任务/关闭页面取消旧请求，迟到结果不能刷新新任务。 */
struct TimedPreviewToken {
    quint64 requestId = 0;
    quint64 generation = 0;
    QString taskId;
    std::shared_ptr<std::atomic_bool> cancel;
};
class TimedPreviewRequestGate {
public:
    TimedPreviewToken begin(const QString &taskId);
    void switchTask(const QString &taskId);
    void closePage();
    bool accepts(const TimedPreviewToken &token) const;
    bool recordIfAccepted(const TimedPreviewToken &token);
    int acceptedCount() const { return m_acceptedCount; }
    QString currentTaskId() const { return m_taskId; }
private:
    void cancelActive();
    QString m_taskId;
    quint64 m_generation = 0;
    quint64 m_requestId = 0;
    quint64 m_latestRequestId = 0;
    bool m_pageOpen = true;
    std::shared_ptr<std::atomic_bool> m_activeCancel;
    int m_acceptedCount = 0;
};

} // namespace sanding_ui

#endif // TIMED_GRINDING_PREVIEW_H
