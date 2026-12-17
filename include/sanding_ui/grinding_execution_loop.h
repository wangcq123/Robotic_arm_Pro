#ifndef GRINDING_EXECUTION_LOOP_H
#define GRINDING_EXECUTION_LOOP_H

/**
 * @file grinding_execution_loop.h
 * @brief V1.22 力控、主轴与任务执行纯离线模块：六维力处理/补偿、力控包络与停止、
 *        主轴反馈接触门禁、真实许可复核、按反馈推进多目标进度、中断恢复与独立接触验收记录。
 *        不发送真实运动命令、不自动续跑/自动返修或声明硬件验收。
 */
#include <QVariantList>
#include <QVariantMap>
#include <QStringList>
#include <array>
#include <vector>

namespace sanding_ui {

struct ForceSensorFrame {
    bool connected = false;
    bool valid = false;
    qint64 timestampMs = 0;
    QString unit; ///< 期望 "N/Nm"
    std::array<double, 6> wrench{{0, 0, 0, 0, 0, 0}};
};
struct ForceCalibration {
    std::array<double, 6> zero{{0, 0, 0, 0, 0, 0}};
    std::array<double, 6> gravityBase{{0, 0, 0, 0, 0, 0}};
    std::array<double, 9> toolToBaseRotation{{1,0,0, 0,1,0, 0,0,1}};
    QString unit = QStringLiteral("N/Nm");
};
struct ForceProcessResult {
    bool valid = false;
    bool rawReported = false;
    bool compensatedValid = false;
    QString code;
    QString reason;
    QString unit;
    std::array<double, 6> raw{{0,0,0,0,0,0}};
    std::array<double, 6> compensated{{0,0,0,0,0,0}};
    qint64 ageMs = -1;
    QVariantMap toVariant() const;
};
ForceProcessResult processForceFrame(const ForceSensorFrame &frame, const ForceCalibration &calibration,
                                     qint64 nowMs, qint64 maxAgeMs);

struct ForceControlEnvelope {
    double targetForceN = 20.0;
    double minContactForceN = 5.0;
    double maxForceN = 80.0;
    double maxTrackingErrorN = 10.0;
    double minCompensation = -5.0;
    double maxCompensation = 5.0;
    QString compensationUnit = QStringLiteral("mm");
    bool approvedStopStrategy = true;
    QString stopStrategyId = QStringLiteral("stop-safe-1");
};
struct ForceControlState {
    bool feedbackValid = false;
    bool contactDetected = false;
    double measuredForceN = 0.0;
    double compensation = 0.0;
    QString compensationUnit = QStringLiteral("mm");
};
struct ForceControlDecision {
    bool ok = false;
    bool stopTriggered = false;
    bool locked = false;
    QString code;
    QString reason;
    double trackingErrorN = 0.0;
    QVariantMap toVariant() const;
};
ForceControlDecision evaluateForceControl(const ForceControlState &state, const ForceControlEnvelope &envelope);

struct SpindleFeedback {
    bool valid = false;
    double requestedRpm = 0.0;
    double actualRpm = 0.0;
    qint64 timestampMs = 0;
    qint64 nowMs = 0;
    qint64 maxAgeMs = 100;
    bool driveAlarm = false;
    QString unit = QStringLiteral("rpm");
};
struct SpindleCheckResult {
    bool contactEntryAllowed = false;
    bool feedbackFresh = false;
    bool alarm = false;
    double differenceRpm = 0.0;
    QString code;
    QString reason;
    QVariantMap toVariant() const;
};
SpindleCheckResult checkSpindleForContact(const SpindleFeedback &feedback, double toleranceRpm = 50.0);

struct SafetyInput { bool known = false; bool ok = false; };
struct RealPermitInputs {
    SafetyInput estop, door, clamp, comm, force, tool, spindle;
    bool preflightPassed = false;
};
struct RealPermitState {
    bool running = false;
    bool permitActive = false;
    bool fault = false;
    bool stopRequired = false;
    QString faultReason;
};
bool requestRealStart(const RealPermitInputs &inputs, RealPermitState &state, QStringList *reasons = nullptr);
bool validateRealRunning(const RealPermitInputs &inputs, RealPermitState &state, QStringList *reasons = nullptr);
void resetRealPermit(RealPermitState &state);

struct JobOperation { QString operationId; int segmentIndex = 0; };
struct JobProgressState {
    QString jobId;
    std::vector<JobOperation> operations;
    size_t currentIndex = 0;
    bool currentAccepted = false;
    std::vector<QVariantMap> completed;
    QStringList ignored;
};
struct JobOperationFeedback {
    QString jobId;
    QString operationId;
    int segmentIndex = 0;
    QString type; ///< accept/repeat/out_of_order/complete/reject
    bool hasCompletionEvidence = false;
    QString processData;
};
struct JobProgressUpdate {
    bool accepted = false;
    bool advanced = false;
    bool ignored = false;
    QString code;
    QString reason;
    JobProgressState state;
    QVariantMap toVariant() const;
};
JobProgressState initializeJobProgress(const QString &jobId, const std::vector<JobOperation> &operations);
JobProgressUpdate applyJobFeedback(const JobProgressState &state, const JobOperationFeedback &feedback);

struct ExecutionCheckpoint {
    QString jobId;
    QString taskId;
    QString lastConfirmedOperationId;
    int lastConfirmedSegmentIndex = -1;
    QString preflightDigest;
    bool stopConfirmed = false;
};
struct DeviceRestartReport {
    int deviceReportedSegmentIndex = -1;
    QString deviceState;
    bool actualStateChecked = false;
    bool workpieceVerified = false;
    bool rePreflightPassed = false;
    QString rePreflightDigest;
    bool newAuthorizationValid = false;
};
struct RecoveryDecision {
    bool canContinue = false;
    bool autoResumed = false;
    bool requiresWorkpieceCheck = true;
    bool requiresRePreflight = true;
    bool requiresNewAuthorization = true;
    QStringList differences;
    QString code;
    QString reason;
    QVariantMap toVariant() const;
};
RecoveryDecision recoverExecutionAfterInterruption(const ExecutionCheckpoint &checkpoint,
                                                   const DeviceRestartReport &report);

struct ContactAcceptanceRequest {
    bool noncontactRecordValid = false;
    QString noncontactRecordDigest;
    bool currentAuthorizationValid = false;
    QString authorizationId;
    bool contactTrialEvidencePresent = false;
    QString contactTrialDigest;
    double trackingErrorMm = 0.0;
    double maxTrackingErrorMm = 0.0;
    bool abnormalStopEvidencePresent = false;
    QStringList abnormalStopEvents;
    QString reviewer;
    QString date;
    QString scope;
};
struct ContactAcceptanceRecord {
    bool signedOk = false;
    bool passed = false;
    bool productionReady = false;
    bool hardwareValidated = false;
    QString scope;
    QString failureReason;
    QStringList missingEvidence;
    QString recordDigest;
    QVariantMap toVariant() const;
};
ContactAcceptanceRecord signContactAcceptance(const ContactAcceptanceRequest &request);

} // namespace sanding_ui

#endif // GRINDING_EXECUTION_LOOP_H
