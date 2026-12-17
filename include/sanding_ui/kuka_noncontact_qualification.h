#ifndef KUKA_NONCONTACT_QUALIFICATION_H
#define KUKA_NONCONTACT_QUALIFICATION_H

/**
 * @file kuka_noncontact_qualification.h
 * @brief V1.21 机器人非接触联调与验收纯离线记录模块：冻结联调资料、只读反馈核对、
 *        互斥/停止时序证据、周期性能评估、现场试验门禁与非接触结论签署。
 *        仅生成/核验离线证据记录，不发送真实运动/部署/试验指令，不批准接触加工。
 */
#include <QVariantList>
#include <QVariantMap>
#include <QStringList>
#include <vector>

namespace sanding_ui {

struct QualificationDossierItem {
    QString key;      ///< control_cabinet/options/project_backup/restore_evidence/protocol_adaptation 等
    QString version;
    bool present = false;
    bool reviewed = false;
    bool passed = false;
    QString reviewNote;
};
struct IntegrationDossier {
    QString robotModel;
    bool simulatedOnly = false;
    std::vector<QualificationDossierItem> items;
    bool validate(QVariantList *issues = nullptr) const;
    QVariantMap toVariant() const;
};
struct DossierValidationResult {
    bool ok = false;
    bool stageAdvanceAllowed = false;
    QVariantList issues;
    QStringList missingKeys;
    QVariantMap toVariant() const;
};
DossierValidationResult validateIntegrationDossier(const IntegrationDossier &dossier);

struct ReadOnlyFeedbackRequest {
    bool readOnlyAuthorizationValid = false;
    bool motionCommandAttempted = false;
    QString expectedAxisOrder;
    QString expectedUnit;
    QString expectedCoordinateFrame;
    QString expectedFlangeSource;
    QString actualAxisOrder;
    QString actualUnit;
    QString actualCoordinateFrame;
    QString actualFlangeSource;
    qint64 feedbackAgeMs = 0;
    qint64 maxFeedbackAgeMs = 100;
};
struct ReadOnlyFeedbackResult {
    bool ok = false;
    bool feedbackUsable = false;
    bool stale = false;
    bool staleBehaviorRecorded = false;
    int motionCommandsSent = 0;
    QStringList deviations;
    QVariantList issues;
    QVariantMap toVariant() const;
};
ReadOnlyFeedbackResult verifyReadOnlyFeedback(const ReadOnlyFeedbackRequest &request);

struct OwnershipEvent {
    double timeSec = 0.0;
    QString type; ///< permit_granted/disconnect/focus_loss/exit/permit_expired/dual_channel_contention/revoke/stop_request/stop_confirmed/conflict_rejected/reconnect/resume_attempt/motion_command
    QString channel;
};
struct OwnershipStopRequest {
    QString scenarioId;
    std::vector<OwnershipEvent> events;
    bool approvedStopMapKnown = true;
};
struct OwnershipStopResult {
    bool ok = false;
    bool permitRevoked = false;
    bool stopRequested = false;
    bool stopConfirmed = false;
    bool locked = true;
    bool reconnectNoResume = false;
    bool dualContentionRejected = false;
    int motionCommandsAfterRevoke = 0;
    QString evidenceDigest;
    QVariantList issues;
    QVariantMap toVariant() const;
};
OwnershipStopResult verifyOwnershipStopEvidence(const OwnershipStopRequest &request);

struct CyclePerformanceInput {
    QString profileId;
    double approvedDurationSec = 0.0;
    double testedDurationSec = 0.0;
    int sentCount = 0;
    int lateCount = 0;
    int dropCount = 0;
    std::vector<double> latenciesMs;
    double maxP95Ms = 0.0;
    double maxP99Ms = 0.0;
    double maxLatencyMs = 0.0;
    double maxLateRatio = 0.0;
    double maxDropRatio = 0.0;
    bool simulatedData = false;
};
struct CyclePerformanceResult {
    bool ok = false;
    bool dataSufficient = false;
    int sampleCount = 0;
    double p95Ms = -1.0, p99Ms = -1.0, maximumMs = -1.0;
    double lateRatio = 0.0, dropRatio = 0.0;
    QStringList exceeded;
    QString reason;
    QVariantMap toVariant() const;
};
CyclePerformanceResult evaluateCyclePerformance(const CyclePerformanceInput &input);

struct FieldTrialRequest {
    QString trialId;
    bool currentAuthorizationValid = false;
    QString authorizationId;
    bool spindleOffEvidencePresent = false;
    QString spindleOffEvidenceId;
    bool dedicatedNoncontactPreflightPassed = false;
    QString preflightDigest;
    bool preflightContainsContactSegments = true;
    bool safetyPermitReady = false;
};
struct FieldTrialDecision {
    bool dispatchAllowed = false;
    QStringList missingReasons;
    QVariantList issues;
    bool hardwareValidated = false;
    QVariantMap toVariant() const;
};
FieldTrialDecision restrictFieldTrial(const FieldTrialRequest &request);

struct NoncontactConclusionRequest {
    QString qualificationId;
    QString robotModel;
    bool dossierValid = false;
    QString dossierDigest;
    bool readOnlyCheckPassed = false;
    bool ownershipStopVerified = false;
    bool cyclePerformancePassed = false;
    bool fieldTrialRecordPresent = false;
    QString fieldTrialDigest;
    bool fieldTrialPassed = false;
    QString operatorName;
    QString date;
    QString scope;
    QString conclusionText;
    bool contactMachiningRequested = false;
};
struct NoncontactQualificationRecord {
    bool signedOk = false;
    bool hardwareValidated = false;
    bool contactMachiningApproved = false;
    bool productionReleaseApproved = false;
    QString qualificationId;
    QString operatorName, date, scope, conclusion;
    QStringList missingPrerequisites;
    QString recordDigest;
    QVariantMap toVariant() const;
};
NoncontactQualificationRecord signNoncontactConclusion(const NoncontactConclusionRequest &request);

} // namespace sanding_ui

#endif // KUKA_NONCONTACT_QUALIFICATION_H
