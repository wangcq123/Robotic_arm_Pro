#ifndef PLANNING_UI_SUPPORT_H
#define PLANNING_UI_SUPPORT_H
/** @file planning_ui_support.h @brief 第二轮规划交互支持：参数快照/模型视图/场景管理与定时仿真界面状态。纯离线，不授予运动许可。 */
#include "sanding_ui/offline_pipeline.h"
#include "sanding_ui/timed_grinding_preview.h"
#include <QByteArray>
#include <QVariantList>
#include <QVariantMap>

namespace sanding_ui {

// V1.25 参数来源与快照
struct PlanningSourceReview {
    bool handEyeTimeMatched = true;
    bool tcpOrientationAvailable = true;
    QString handEyeSource;
    QString toolOrientationSource;
    bool ok() const { return handEyeTimeMatched && tcpOrientationAvailable; }
    QVariantMap toVariant() const;
};
PlanningSourceReview reviewPlanningSources(bool handEyeTimeMatched, bool tcpOrientationAvailable,
                                           const QString &handEyeSource = QString(),
                                           const QString &toolOrientationSource = QString());
struct PlanningParameterSnapshot {
    int schemaVersion = 1;
    QString snapshotId;
    QString source;
    QString unit = QStringLiteral("mm_deg");
    QVariantMap values; // baseToWorkpiece/tcpToFlange/tool/profile/startJoints/cycleTimeSec/limits/scene/authorizedContacts...
    QString digest;
    bool confirmed = false;
    bool permissionGranted = false;
    bool validate(QVariantList *issues = nullptr) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &v, PlanningParameterSnapshot &out, QVariantList *issues = nullptr);
};
struct ParameterFileResult {
    bool ok = false;
    QString code;
    QString reason;
    QVariantList issues;
    PlanningParameterSnapshot snapshot;
    bool preservedOriginal = true;
    QVariantMap toVariant() const;
};
ParameterFileResult importPlanningParameterFile(const QByteArray &bytes, qint64 maxBytes,
                                                const PlanningParameterSnapshot &current);
struct ParameterApplyResult {
    bool ok = false;
    QString code;
    QString reason;
    QVariantList issues;
    QVariantList differences; // {field, oldDigest,newDigest}
    bool reportInvalidated = false;
    bool confirmationCarried = false;
    bool permissionCarried = false;
    PlanningParameterSnapshot applied;
    QVariantMap toVariant() const;
};
ParameterApplyResult applyPlanningParameterSnapshot(const PlanningParameterSnapshot &currentApplied,
                                                    const PlanningParameterSnapshot &draft,
                                                    const QString &currentReportDigest,
                                                    bool cancelEdit = false);

// V1.26 KR210 三维模型视图
struct ModelViewBinding {
    Kr210ModelProfile profile;
    RigidPose tcpToFlange;
    QString baseFrame = QStringLiteral("base");
    QString workpieceFrame = QStringLiteral("workpiece");
    QString zeroConvention;
    bool validate(QVariantList *issues = nullptr) const;
    QVariantMap toVariant() const;
};
struct ModelViewFrame {
    double timeSec = 0.0;
    KrJointVector joints{};
    std::vector<RigidPose> linkPoses;
    RigidPose baseToFlange;
    RigidPose baseToTcp;
    QString baseFrame, workpieceFrame;
    bool valid = false;
    QVariantMap toVariant() const;
};
ModelViewFrame sampleModelViewFrame(const ModelViewBinding &binding, const KrJointVector &joints, double timeSec);
struct ModelHierarchyCheck {
    bool ok = false;
    QString error;
    int changedJoint = -1;
    double upstreamMaxErrorMm = 0.0;
    double downstreamMaxErrorMm = 0.0;
    QVariantMap toVariant() const;
};
ModelHierarchyCheck checkModelJointHierarchy(const ModelViewBinding &binding, const KrJointVector &referenceJoints,
                                             int changedJoint, double deltaDeg);
struct ModelLoadToken { quint64 requestId = 0; quint64 generation = 0; QString profileId; };
class ModelLoadGate {
public:
    ModelLoadToken begin(const QString &profileId);
    bool accepts(const ModelLoadToken &token) const;
    bool finish(const ModelLoadToken &token, const QString &profileId, bool success);
    void replaceProfile(const QString &profileId);
    bool canRetry() const { return !m_loading || m_failed; }
    bool loading() const { return m_loading; }
    QString currentProfileId() const { return m_profileId; }
    QString lastError() const { return m_lastError; }
private:
    quint64 m_generation = 0, m_requestId = 0, m_activeRequest = 0;
    QString m_profileId, m_lastError;
    bool m_loading = false, m_failed = false;
};

// V1.27 碰撞场景管理与避障对照
struct CollisionSceneAudit {
    bool ok = false;
    bool unknownSpace = true;
    QVariantList issues;
    QStringList missingObjects;
    QString sceneDigest;
    QVariantMap toVariant() const;
};
CollisionSceneAudit auditCollisionScene(const CollisionScene &scene);
struct ViolationSelection {
    bool ok = false;
    int violationIndex = -1;
    QString objectA, objectB, code, message;
    int segmentIndex = -1, pathIndexStart = -1, pathIndexEnd = -1;
    double minimumClearanceMm = 0.0;
    KrJointVector poseJoints{};
    bool hasPose = false;
    QVariantMap highlight;
    QVariantMap toVariant() const;
};
ViolationSelection selectCollisionViolation(const CollisionCheckResult &result,
                                            const std::vector<CollisionMotionWaypoint> &waypoints,
                                            int violationIndex);
struct ContactAuthorizationAudit {
    bool ok = false;
    QVariantList unauthorized;
    QVariantMap authorizationDiff;
    QVariantMap toVariant() const;
};
ContactAuthorizationAudit auditContactAuthorization(const CollisionCheckResult &result,
                                                    const std::vector<AuthorizedContact> &rules);
struct AvoidanceComparison {
    bool ok = false;
    bool changed = false;
    bool contactPreserved = false;
    bool collisionFreeAfter = false;
    bool canAdopt = false;
    int originalPoints = 0, newPoints = 0, addedViaCount = 0;
    double minimumClearanceBeforeMm = 0.0, minimumClearanceAfterMm = 0.0;
    QVariantList addedViaPoints;
    QString reason;
    QVariantMap toVariant() const;
};
AvoidanceComparison compareAvoidance(const std::vector<CollisionMotionWaypoint> &original,
                                     const CollisionAvoidanceResult &avoided);
std::vector<CollisionMotionWaypoint> adoptAvoidanceWaypoints(const CollisionAvoidanceResult &avoided,
                                                             bool &ok, QString &reason);

// V1.28 定时仿真界面
struct TimedSimulationStage {
    QString type;
    QString colorToken;
    QString label;
    int startSample = 0;
    int endSample = 0;
    QVariantMap toVariant() const;
};
struct TimedSimulationConsole {
    bool loaded = false;
    QString trajectoryDigest;
    QString reportDigest;
    QString status;
    TimedTrajectoryPlayer player;
    std::vector<TimedSimulationStage> stages;
    QVariantList preflightIssues;
    int selectedIssue = -1;
    double selectedIssueTimeSec = 0.0;
    bool confirmAllowed = false;
    bool closePage();
    bool load(const TimedTrajectoryResult &timed, const TimedPreflightResult &preflight,
              const Kr210ModelProfile *profile = nullptr, const RigidPose *tcpToFlange = nullptr);
    QVariantMap currentFrame() const;
    QVariantMap seekToIssue(int issueIndex);
    QVariantMap validateReport(const TimedPreflightReport &report, const TimedPreflightContext &current);
    QVariantMap toVariant() const;
};
QString timedStageColorToken(const QString &segmentType);
QString timedStageLabel(const QString &segmentType);

} // namespace sanding_ui
#endif
