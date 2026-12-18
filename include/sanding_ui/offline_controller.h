#ifndef OFFLINE_CONTROLLER_H
#define OFFLINE_CONTROLLER_H
/**
 * @file offline_controller.h
 * @brief 第二轮离线交互控制器：协调参数快照、模型视图、碰撞场景、定时仿真、
 *        工程适配、力/主轴回放会话、监督执行、质量报告与验收矩阵界面。
 *        全部仅离线运行，不发送真实设备命令、不授予运动许可。
 */
#include "sanding_ui/engineering_support.h"
#include "sanding_ui/planning_ui_support.h"

#include <QHash>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

namespace sanding_ui {
class PlanningController;

class OfflineController : public QObject
{
    Q_OBJECT
    // V1.25 参数快照
    Q_PROPERTY(QVariantMap parameterSnapshot READ parameterSnapshot NOTIFY parameterChanged)
    Q_PROPERTY(QVariantMap parameterDraft READ parameterDraft NOTIFY parameterChanged)
    Q_PROPERTY(QVariantMap parameterImportResult READ parameterImportResult NOTIFY parameterChanged)
    Q_PROPERTY(QVariantMap parameterApplyResult READ parameterApplyResult NOTIFY parameterChanged)
    Q_PROPERTY(QVariantMap parameterSourceReview READ parameterSourceReview NOTIFY parameterChanged)
    Q_PROPERTY(QString parameterStatus READ parameterStatus NOTIFY parameterChanged)
    // V1.26 模型视图
    Q_PROPERTY(QVariantMap modelBinding READ modelBinding NOTIFY modelChanged)
    Q_PROPERTY(QVariantMap modelFrame READ modelFrame NOTIFY modelChanged)
    Q_PROPERTY(QVariantMap modelHierarchy READ modelHierarchy NOTIFY modelChanged)
    Q_PROPERTY(QString modelStatus READ modelStatus NOTIFY modelChanged)
    // V1.27 碰撞场景
    Q_PROPERTY(QVariantMap collisionSceneAudit READ collisionSceneAudit NOTIFY collisionChanged)
    Q_PROPERTY(QVariantList collisionViolations READ collisionViolations NOTIFY collisionChanged)
    Q_PROPERTY(QVariantMap collisionSelection READ collisionSelection NOTIFY collisionChanged)
    Q_PROPERTY(QVariantMap contactAuthorizationAudit READ contactAuthorizationAudit NOTIFY collisionChanged)
    Q_PROPERTY(QVariantMap avoidanceComparison READ avoidanceComparison NOTIFY collisionChanged)
    Q_PROPERTY(QString collisionStatus READ collisionStatus NOTIFY collisionChanged)
    // V1.28 定时仿真
    Q_PROPERTY(QVariantMap simulationState READ simulationState NOTIFY simulationChanged)
    Q_PROPERTY(QString simulationStatus READ simulationStatus NOTIFY simulationChanged)
    // V1.30 工程适配
    Q_PROPERTY(QVariantMap engineeringResult READ engineeringResult NOTIFY engineeringChanged)
    Q_PROPERTY(QString engineeringStatus READ engineeringStatus NOTIFY engineeringChanged)
    // V1.31 力/主轴会话
    Q_PROPERTY(QVariantMap forceStatus READ forceStatus NOTIFY driverChanged)
    Q_PROPERTY(QVariantMap spindleStatus READ spindleStatus NOTIFY driverChanged)
    Q_PROPERTY(QString driverStatus READ driverStatus NOTIFY driverChanged)
    // V1.32 监督执行
    Q_PROPERTY(QVariantMap supervisedState READ supervisedState NOTIFY supervisedChanged)
    Q_PROPERTY(QVariantMap supervisedLastResult READ supervisedLastResult NOTIFY supervisedChanged)
    Q_PROPERTY(QVariantMap recoveryDecision READ recoveryDecision NOTIFY supervisedChanged)
    Q_PROPERTY(QString supervisedStatus READ supervisedStatus NOTIFY supervisedChanged)
    // V1.33 质量报告
    Q_PROPERTY(QVariantMap qualityState READ qualityState NOTIFY qualityChanged)
    Q_PROPERTY(QVariantList qualityHistory READ qualityHistory NOTIFY qualityChanged)
    Q_PROPERTY(QVariantMap reworkDraft READ reworkDraft NOTIFY qualityChanged)
    Q_PROPERTY(QString qualityStatus READ qualityStatus NOTIFY qualityChanged)
    // V1.34 系统验收
    Q_PROPERTY(QVariantMap acceptanceState READ acceptanceState NOTIFY acceptanceChanged)
    Q_PROPERTY(QString acceptanceStatus READ acceptanceStatus NOTIFY acceptanceChanged)

public:
    explicit OfflineController(PlanningController *planning = nullptr, QObject *parent = nullptr);

    QVariantMap parameterSnapshot() const { return m_parameterSnapshot.toVariant(); }
    QVariantMap parameterDraft() const { return m_parameterDraft.toVariant(); }
    QVariantMap parameterImportResult() const { return m_parameterImportResult; }
    QVariantMap parameterApplyResult() const { return m_parameterApplyResult; }
    QVariantMap parameterSourceReview() const { return m_parameterSourceReview; }
    QString parameterStatus() const { return m_parameterStatus; }
    QVariantMap modelBinding() const { return m_modelBinding; }
    QVariantMap modelFrame() const { return m_modelFrame; }
    QVariantMap modelHierarchy() const { return m_modelHierarchy; }
    QString modelStatus() const { return m_modelStatus; }
    QVariantMap collisionSceneAudit() const { return m_collisionSceneAudit; }
    QVariantList collisionViolations() const { return m_collisionViolations; }
    QVariantMap collisionSelection() const { return m_collisionSelection; }
    QVariantMap contactAuthorizationAudit() const { return m_contactAuthorizationAudit; }
    QVariantMap avoidanceComparison() const { return m_avoidanceComparison; }
    QString collisionStatus() const { return m_collisionStatus; }
    QVariantMap simulationState() const { return m_simulationState; }
    QString simulationStatus() const { return m_simulationStatus; }
    QVariantMap engineeringResult() const { return m_engineeringResult; }
    QString engineeringStatus() const { return m_engineeringStatus; }
    QVariantMap forceStatus() const { return m_forceStatus; }
    QVariantMap spindleStatus() const { return m_spindleStatus; }
    QString driverStatus() const { return m_driverStatus; }
    QVariantMap supervisedState() const { return m_supervised.toVariant(); }
    QVariantMap supervisedLastResult() const { return m_supervisedLastResult; }
    QVariantMap recoveryDecision() const { return m_recoveryDecision; }
    QString supervisedStatus() const { return m_supervisedStatus; }
    QVariantMap qualityState() const;
    QVariantList qualityHistory() const;
    QVariantMap reworkDraft() const { return m_reworkDraft; }
    QString qualityStatus() const { return m_qualityStatus; }
    QVariantMap acceptanceState() const { return m_acceptanceState; }
    QString acceptanceStatus() const { return m_acceptanceStatus; }

    // V1.25
    Q_INVOKABLE QVariantMap reviewParameterSources(bool handEyeTimeMatched, bool tcpOrientationAvailable,
                                                   const QString &handEyeSource = QString(),
                                                   const QString &toolOrientationSource = QString());
    Q_INVOKABLE QVariantMap importParameterFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap importParameterJson(const QString &jsonText);
    Q_INVOKABLE QVariantMap updateParameterDraftFromFields(double a1, double a2, double a3, double a4,
                                                           double a5, double a6, double cycleTimeSec,
                                                           double toolOffsetMm, double wearOffsetMm);
    Q_INVOKABLE QVariantMap updateParameterDraft(const QVariantMap &snapshot);
    Q_INVOKABLE QVariantMap applyParameterDraft();
    Q_INVOKABLE QVariantMap cancelParameterEdit();
    Q_INVOKABLE QVariantMap restoreParameterFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap saveParameterFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap resetParameterDraft();

    // V1.26
    Q_INVOKABLE QVariantMap loadModelBinding(const QVariantMap &binding);
    Q_INVOKABLE QVariantMap loadModelBindingFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap sampleModelAt(double timeSec);
    Q_INVOKABLE QVariantMap verifyModelHierarchy(int changedJoint, double deltaDeg);
    Q_INVOKABLE quint64 beginModelLoad(const QString &profileId);
    Q_INVOKABLE bool finishModelLoad(quint64 requestId, const QString &profileId, bool success);
    Q_INVOKABLE QVariantMap replaceModelProfile(const QString &profileId);

    // V1.27
    Q_INVOKABLE QVariantMap auditCollisionScene(const QVariantMap &sceneMap);
    Q_INVOKABLE QVariantMap loadCollisionReviewFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap loadCollisionSceneFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap selectCollisionViolation(int index);
    Q_INVOKABLE QVariantMap auditCurrentContacts();
    Q_INVOKABLE QVariantMap compareCurrentAvoidance();
    Q_INVOKABLE QVariantMap adoptCurrentAvoidance();

    // V1.28
    Q_INVOKABLE QVariantMap loadTimedSimulationFromPlanning();
    Q_INVOKABLE QVariantMap loadTimedSimulationFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap loadTimedSimulation(const QVariantMap &timedMap, const QVariantMap &preflightMap,
                                                const QVariantMap &modelBindingMap = {});
    Q_INVOKABLE void simulationPlay();
    Q_INVOKABLE void simulationPause();
    Q_INVOKABLE void simulationStep(double dtSec);
    Q_INVOKABLE void simulationSeek(double timeSec);
    Q_INVOKABLE void simulationSetRate(double rate);
    Q_INVOKABLE void simulationAdvance(double realDtSec);
    Q_INVOKABLE QVariantMap simulationSelectIssue(int index);
    Q_INVOKABLE QVariantMap validateSimulationReport(const QVariantMap &reportMap,
                                                     const QVariantMap &contextMap);
    Q_INVOKABLE QVariantMap simulationClose();

    // V1.30
    Q_INVOKABLE QVariantMap validateEngineering(const QVariantMap &profileMap);
    Q_INVOKABLE QVariantMap validateEngineeringFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap compareReadOnlyFeedback(const QVariantMap &inputMap);
    Q_INVOKABLE QVariantMap compareReadOnlyFeedbackFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap evaluateToolTransaction(const QVariantMap &stateMap);

    // V1.31
    Q_INVOKABLE QVariantMap beginForceSession(const QString &id, const QString &source, const QString &unit,
                                              bool connected, double calibrationAgeMs, double maxCalibrationAgeMs,
                                              double maxAgeMs, const QVariantList &expectedCompensated,
                                              double residualTolerance);
    Q_INVOKABLE QVariantMap replayForceFrame(const QVariantMap &replayMap);
    Q_INVOKABLE QVariantMap replayForceFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap disconnectForceSession();
    Q_INVOKABLE QVariantMap beginSpindleSession(const QString &id, const QString &source);
    Q_INVOKABLE QVariantMap requestSpindleSpeed(double rpm);
    Q_INVOKABLE QVariantMap ingestSpindleFeedback(const QVariantMap &feedbackMap, double toleranceRpm);
    Q_INVOKABLE QVariantMap replaySpindleFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap disconnectSpindleSession();

    // V1.32
    Q_INVOKABLE QVariantMap startSupervisedExecution(const QVariantMap &requestMap);
    Q_INVOKABLE QVariantMap startSupervisedFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap applySupervisedFeedback(const QVariantMap &feedbackMap);
    Q_INVOKABLE QVariantMap superviseAnomaly(const QString &anomaly, const QVariantMap &forceDecision,
                                             const QVariantMap &spindle);
    Q_INVOKABLE QVariantMap confirmSupervisedStop();
    Q_INVOKABLE QVariantMap saveSupervisedSnapshot(const QString &fileUrl);
    Q_INVOKABLE QVariantMap loadSupervisedSnapshot(const QString &fileUrl);
    Q_INVOKABLE QVariantMap recoverSupervised(const QVariantMap &reportMap);

    // V1.33
    Q_INVOKABLE QVariantMap associateRescan(const QVariantMap &rescanMap, const QVariantMap &deviationMap);
    Q_INVOKABLE QVariantMap associateRescanFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap openQualityReportFile(const QString &fileUrl, const QString &workpieceId = QString(),
                                                  const QString &date = QString());
    Q_INVOKABLE QVariantMap queryQualityHistory(const QString &workpieceId, const QString &dateFrom,
                                                const QString &dateTo, bool includeUnknownDate);
    Q_INVOKABLE QVariantMap createReworkDraft(const QVariantMap &suggestionMap, const QString &operatorName,
                                              const QString &originalReportDigest);
    Q_INVOKABLE QVariantMap createReworkDraftFile(const QString &fileUrl, const QString &operatorName,
                                                  const QString &originalReportDigest);

    // V1.34
    Q_INVOKABLE QVariantMap evaluateFeatureLineMetrics(const QVariantMap &metricsMap);
    Q_INVOKABLE QVariantMap evaluateFeatureLineFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap evaluateTargetPerformance(const QVariantMap &inputMap);
    Q_INVOKABLE QVariantMap evaluateTargetPerformanceFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap evaluateStagedAcceptance(const QVariantMap &evidenceMap);
    Q_INVOKABLE QVariantMap evaluateStagedAcceptanceFile(const QString &fileUrl);
    Q_INVOKABLE QVariantMap reviewReleaseScope(const QVariantMap &currentMap, const QVariantList &signedRecords,
                                               const QStringList &requestedCapabilities);
    Q_INVOKABLE QVariantMap reviewReleaseScopeFile(const QString &fileUrl);

signals:
    void parameterChanged();
    void modelChanged();
    void collisionChanged();
    void simulationChanged();
    void engineeringChanged();
    void driverChanged();
    void supervisedChanged();
    void qualityChanged();
    void acceptanceChanged();

private:
    bool readJsonFile(const QString &fileUrl, QVariantMap &out, QString &error, qint64 maxBytes = 8 * 1024 * 1024) const;
    void refreshSimulationState();
    void refreshModelFrameFromSimulation();
    void setParameterStatus(const QString &status);
    void setModelStatus(const QString &status);
    void setCollisionStatus(const QString &status);
    void setSimulationStatus(const QString &status);
    void setEngineeringStatus(const QString &status);
    void setDriverStatus(const QString &status);
    void setSupervisedStatus(const QString &status);
    void setQualityStatus(const QString &status);
    void setAcceptanceStatus(const QString &status);

    PlanningController *m_planning = nullptr;
    PlanningParameterSnapshot m_parameterSnapshot;
    PlanningParameterSnapshot m_parameterDraft;
    bool m_hasSnapshot = false;
    QVariantMap m_parameterImportResult;
    QVariantMap m_parameterApplyResult;
    QVariantMap m_parameterSourceReview;
    QString m_parameterStatus;

    ModelViewBinding m_modelViewBinding;
    bool m_hasModelBinding = false;
    QVariantMap m_modelBinding;
    QVariantMap m_modelFrame;
    QVariantMap m_modelHierarchy;
    ModelLoadGate m_modelLoadGate;
    QHash<quint64, ModelLoadToken> m_modelLoadTokens;
    QString m_modelStatus;

    CollisionScene m_collisionScene;
    bool m_hasCollisionScene = false;
    QVariantMap m_collisionSceneAudit;
    CollisionCheckResult m_collisionResult;
    std::vector<CollisionMotionWaypoint> m_collisionWaypoints;
    std::vector<AuthorizedContact> m_collisionRules;
    QVariantList m_collisionViolations;
    QVariantMap m_collisionSelection;
    QVariantMap m_contactAuthorizationAudit;
    QVariantMap m_avoidanceComparison;
    CollisionAvoidanceResult m_avoidanceResult;
    bool m_hasAvoidanceResult = false;
    QString m_collisionStatus;

    TimedSimulationConsole m_console;
    TimedTrajectoryResult m_timedResult;
    TimedPreflightResult m_preflightResult;
    QVariantMap m_simulationState;
    QString m_simulationStatus;

    QVariantMap m_engineeringResult;
    QString m_engineeringStatus;

    ForceDriverSession m_forceSession;
    SpindleDriverSession m_spindleSession;
    QVariantMap m_forceStatus;
    QVariantMap m_spindleStatus;
    QString m_driverStatus;

    SupervisedExecutionState m_supervised;
    QVariantMap m_supervisedLastResult;
    QVariantMap m_recoveryDecision;
    QString m_supervisedStatus;

    QualityConsoleState m_quality;
    QVariantMap m_qualityState;
    QVariantMap m_reworkDraft;
    QString m_qualityStatus;

    QVariantMap m_acceptanceState;
    QString m_acceptanceStatus;
};

} // namespace sanding_ui
#endif
