#ifndef ENGINEERING_SUPPORT_H
#define ENGINEERING_SUPPORT_H
/** @file engineering_support.h @brief 第二轮设备工程/驱动会话/执行闭环/质量报告/系统验收离线支持。不执行真实运动或现场授权。 */
#include "sanding_ui/grinding_execution_loop.h"
#include "sanding_ui/grinding_inspection_trace.h"
#include "sanding_ui/kuka_noncontact_qualification.h"
#include <QVariantList>
#include <QVariantMap>
#include <vector>

namespace sanding_ui {

// V1.30 设备工程与通信适配
struct EngineeringProfile {
    QString robotModel;
    QString controlCabinetVersion;
    QString authorizationId;
    QString backupDigest;
    QString restoreEvidenceDigest;
    QString externalAxesConfig;
    QString protocolProfileId;
    QString optionList;
    bool restoreVerified = false;
    bool simulatedOnly = false;
    QVariantMap toVariant() const;
};
struct EngineeringHandoffResult {
    bool ok = false;
    bool simulatedRejected = false;
    QVariantList issues;
    QStringList missingFields;
    QVariantMap toVariant() const;
};
EngineeringHandoffResult validateEngineeringProfile(const EngineeringProfile &profile);
struct ReadOnlyProtocolCompare {
    bool authorized = false;
    QString unitA, unitB, directionA, directionB, sourceA, sourceB;
    qint64 ageMsA = 0, ageMsB = 0, maxAgeMs = 0;
    bool motionCommandAttempted = false;
};
struct ReadOnlyCompareResult {
    bool ok = false;
    bool authorized = false;
    int motionCommandsSent = 0;
    QStringList deviations;
    QVariantList issues;
    QVariantMap toVariant() const;
};
ReadOnlyCompareResult compareProtocolFeedback(const ReadOnlyProtocolCompare &input);
struct ToolTransactionGate {
    bool writeAccepted = false;
    bool readbackMatched = false;
    bool explicitRecovery = false;
    bool rePrepared = false;
    bool motionPrepRequested = false;
};
struct ToolTransactionGateResult {
    bool toolUnknown = false;
    bool motionPrepAllowed = false;
    QString code;
    QString reason;
    QVariantMap toVariant() const;
};
ToolTransactionGateResult evaluateToolTransactionGate(const ToolTransactionGate &state);

// V1.31 力传感器与主轴驱动
struct ForceDriverSession {
    QString sessionId;
    QString source;
    QString unit = QStringLiteral("N/Nm");
    bool connected = false;
    qint64 lastTimestampMs = -1;
    qint64 maxAgeMs = 100;
    bool compensationApplied = false;
    qint64 calibrationAgeMs = 0;
    qint64 maxCalibrationAgeMs = 1000;
    std::vector<double> expectedCompensated;
    double residualTolerance = 1e-3;
    int acceptedSamples = 0;
    QString lastCode, lastReason;
    bool lastAvailable = false;
    bool lastPermitRevoked = true;
    std::array<double, 6> lastResiduals{{0,0,0,0,0,0}};
    void beginSession(const QString &id, const QString &sourceName, const QString &unitName, bool connectedFlag = true);
    QVariantMap ingest(const ForceSensorFrame &frame, const ForceCalibration &calibration, qint64 nowMs,
                       const QString &sessionIdTag, bool applyCompensation = true);
    QVariantMap disconnect();
};
struct SpindleDriverSession {
    QString sessionId;
    QString source;
    bool connected = false;
    bool commandAccepted = false;
    double requestedRpm = 0.0;
    double actualRpm = 0.0;
    QString unit = QStringLiteral("rpm");
    QString faultCode, faultReason;
    bool contactBlocked = true;
    qint64 lastTimestampMs = -1;
    void beginSession(const QString &id, const QString &sourceName);
    QVariantMap requestSpeed(double rpm, const QString &sessionIdTag);
    QVariantMap ingestFeedback(const SpindleFeedback &feedback, const QString &sessionIdTag, double toleranceRpm = 50.0);
    QVariantMap disconnect();
};

// V1.32 自动打磨执行闭环
struct SupervisedStartRequest {
    QString jobId;
    QString taskId;
    QString preflightDigest;
    QString noncontactRecordDigest;
    bool preflightValid = false;
    bool noncontactRecordValid = false;
    bool contactAuthorizationValid = false;
    QString contactAuthorizationId;
    bool forceFresh = false;
    bool spindleReady = false;
    bool demoMode = false;
    RealPermitInputs permitInputs;
};
struct SupervisedExecutionState {
    QString jobId, taskId, preflightDigest;
    bool running = false;
    bool permitActive = false;
    bool locked = true;
    bool stopRequested = false;
    bool stopConfirmed = false;
    bool autoResent = false;
    QString lastAnomaly;
    JobProgressState progress;
    ExecutionCheckpoint checkpoint;
    QVariantMap toVariant() const;
};
struct SupervisedStartResult { bool ok = false; QStringList reasons; QVariantMap toVariant() const; };
SupervisedStartResult startSupervisedExecution(const SupervisedStartRequest &req, SupervisedExecutionState &state);
struct SupervisedFeedbackResult { bool accepted = false; bool advanced = false; bool ignored = false; QString code; QString reason; QVariantMap toVariant() const; };
SupervisedFeedbackResult applySupervisedFeedback(SupervisedExecutionState &state, const JobOperationFeedback &fb);
struct SupervisedAnomalyResult { bool ok = false; bool locked = false; bool stopRequested = false; bool autoResent = false; QString code, reason; QVariantMap toVariant() const; };
SupervisedAnomalyResult handleSupervisedAnomaly(SupervisedExecutionState &state, const QString &anomaly,
                                                const ForceControlDecision &forceDecision, const SpindleCheckResult &spindle);
SupervisedAnomalyResult confirmSupervisedStop(SupervisedExecutionState &state);
bool saveSupervisedSnapshot(const QString &path, const SupervisedExecutionState &state, QString &error);
bool loadSupervisedSnapshot(const QString &path, SupervisedExecutionState &state, QString &error);
RecoveryDecision recoverSupervisedExecution(const SupervisedExecutionState &state, const DeviceRestartReport &report);

// V1.33 质量检测与生产报告界面
struct InspectionReportEntry {
    ProductionEvidenceRecord record;
    QString workpieceId, taskId, date;
};
struct InspectionHistoryQuery {
    QString workpieceId;
    QString dateFrom, dateTo;
    bool includeUnknownDate = false;
};
QVariantList queryInspectionReports(const std::vector<InspectionReportEntry> &entries, const InspectionHistoryQuery &query);
struct DeviationDisplayModel {
    bool ok = false;
    QString legendUnit;
    QString positiveLabel, negativeLabel, unknownLabel;
    bool unknownSeparate = true;
    bool qualified = false;
    QVariantMap stats;
    QVariantMap toVariant() const;
};
DeviationDisplayModel buildDeviationDisplay(const DeviationMapResult &map);
struct QualityConsoleState {
    bool rescanMatched = false;
    QStringList mismatchReasons;
    DeviationDisplayModel deviation;
    std::vector<InspectionReportEntry> history;
    mutable QVariantList lastQuery;
    QString lastReopenError;
    ReworkDraft reworkDraft;
    bool rescanQualificationAllowed() const { return rescanMatched; }
    bool reopenReport(const QString &path, InspectionReportEntry &entry);
    QVariantMap associateRescan(const RescanMatchRequest &req, const DeviationMapResult &map);
    QVariantMap queryHistory(const InspectionHistoryQuery &query) const;
    QVariantMap createReworkDraft(const ReworkSuggestion &suggestion, const QString &operatorName,
                                  const QString &originalReportDigest);
};

// V1.34 系统联调、性能与现场验收
struct FeatureLineAcceptanceMetrics {
    QString featureType; // parting_line/burr_line
    bool labelsComplete = false;
    bool overlapsTuningBatch = false;
    int truePositive = 0, falsePositive = 0, falseNegative = 0;
    double meanDistanceMm = 0.0, continuity = 0.0, meanCorrectionMm = 0.0;
};
struct FeatureLineAcceptanceResult {
    bool acceptable = false;
    QString status;
    QStringList blockers;
    QVariantMap metrics;
    QVariantMap toVariant() const;
};
FeatureLineAcceptanceResult evaluateFeatureLineAcceptance(const FeatureLineAcceptanceMetrics &m);
struct TargetPerformanceInput {
    int frozenPointCount = 0;
    QString loadProfile;
    double measurementDurationSec = 0.0;
    double approvedDurationSec = 0.0;
    double measuredPeakMemoryMb = 0.0, maxPeakMemoryMb = 0.0;
    double measuredUiLatencyMs = 0.0, maxUiLatencyMs = 0.0;
    double replyP95Ms = 0.0, replyP99Ms = 0.0, replyMaxMs = 0.0;
    double maxReplyP95Ms = 0.0, maxReplyP99Ms = 0.0, maxReplyMaxMs = 0.0;
    double dropRatio = 0.0, maxDropRatio = 0.0;
};
struct TargetPerformanceResult {
    bool passed = false;
    QVariantList comparisons; // {metric, measured, threshold, ok, missing}
    QStringList blockers;
    QVariantMap toVariant() const;
};
TargetPerformanceResult evaluateTargetPerformance(const TargetPerformanceInput &input);
enum class AcceptanceStage { Software, ReadOnly, NonContact, Contact, Metrology };
struct StagedAcceptanceEvidence {
    bool softwarePassed = false;
    bool readOnlyRecordPresent = false;
    bool noncontactRecordPresent = false;
    bool contactRecordPresent = false;
    bool contactCurrentAuthorization = false;
    bool metrologySampleIndependent = false;
    bool metrologyRecordPresent = false;
};
struct StagedAcceptanceResult {
    QVariantMap stages; // stage -> {state, verified}
    bool contactVerified = false;
    bool qualityVerified = false;
    bool fieldTrialRequiresAuthorization = true;
    QStringList blockers;
    QVariantMap toVariant() const;
};
StagedAcceptanceResult evaluateStagedAcceptance(const StagedAcceptanceEvidence &evidence);
struct ReleaseScopeVersions {
    QString engineeringVersion, deviceVersion, toolVersion;
};
struct SignedReleaseRecord {
    QString recordId;
    ReleaseScopeVersions versions;
    QStringList capabilities;
};
struct ReleaseScopeReview {
    bool publishAllowed = false;
    QStringList invalidatedItems;
    QStringList revalidationChecklist;
    QStringList blockedCapabilities;
    QVariantMap toVariant() const;
};
ReleaseScopeReview reviewReleaseScope(const ReleaseScopeVersions &current, const std::vector<SignedReleaseRecord> &signedRecords,
                                      const QStringList &requestedCapabilities);

} // namespace sanding_ui
#endif
