#ifndef GRINDING_INSPECTION_TRACE_H
#define GRINDING_INSPECTION_TRACE_H

/**
 * @file grinding_inspection_trace.h
 * @brief V1.23 打磨后质检与生产追溯纯离线模块：前后扫描匹配、参考面偏差图与覆盖率
 *        （过磨/欠磨/遮挡未知区不计合格）、检测能力区分、生产证据原子保存/重开与
 *        待审核返修建议草稿。无自动返修、无机器人执行、无计量未验证粗糙度结论。
 */
#include <QStringList>
#include <QVariantMap>
#include <vector>

namespace sanding_ui {

struct RescanMatchRequest {
    QString preWorkpieceId;
    QString postWorkpieceId;
    bool preScanValid = true;
    bool postScanValid = true;
    bool baselineRegionValid = true;
    double baselineRegistrationResidualMm = 0.0;
    double maxBaselineResidualMm = 0.0;
    QString coordinateVersion;
};
struct RescanMatchResult {
    bool ok = false;
    bool qualificationAllowed = false;
    QStringList reasons;
    QVariantMap toVariant() const;
};
RescanMatchResult matchRescanPair(const RescanMatchRequest &request);

struct DeviationMapRequest {
    int width = 0;
    int height = 0;
    double cellMm = 0.0;
    double referenceHeightMm = 0.0;
    double toleranceMm = -1.0;
    QString unit = QStringLiteral("mm");
    QString normalDirection = QStringLiteral("+Z");
    std::vector<double> postHeightMm; ///< width*height 高度（非有限视为未知）
    std::vector<quint8> validMask;    ///< 空=按高度有限判断；0 表示遮挡/缺测
};
struct DeviationMapResult {
    bool ok = false;
    bool qualified = false;
    bool unknownNotCountedAsPass = true;
    QString status;
    QString reason;
    QString unit;
    QString normalDirection;
    QString positiveDirection = QStringLiteral("+Z 高于参考面（余量/欠磨侧）");
    QString negativeDirection = QStringLiteral("-Z 低于参考面（过磨侧）");
    int totalCells = 0, measuredCells = 0, unknownCells = 0;
    int positiveCells = 0, negativeCells = 0, outOfToleranceCells = 0;
    double totalAreaMm2 = 0.0, measuredAreaMm2 = 0.0, unknownAreaMm2 = 0.0;
    double positiveAreaMm2 = 0.0, negativeAreaMm2 = 0.0, outOfToleranceAreaMm2 = 0.0;
    double coverage = 0.0;
    double maxPositiveDeviationMm = 0.0, maxNegativeDeviationMm = 0.0;
    QVariantMap toVariant() const;
};
DeviationMapResult buildDeviationMap(const DeviationMapRequest &request);

struct InspectionCapabilityInput {
    bool hasPrePostClouds = true;
    bool hasEffectiveReference = false;
    bool hasTolerance = false;
    bool hasDimensionalMetrology = false;
    bool hasRoughnessMetrology = false;
    double changeMeanMm = 0.0;
    double changeMaxAbsMm = 0.0;
};
struct InspectionCapabilityResult {
    bool changeOnly = true;
    bool dimensionalQualified = false;
    bool roughnessQualified = false;
    QString capabilityLevel;
    QStringList reasons;
    QVariantMap report;
    QVariantMap toVariant() const;
};
InspectionCapabilityResult evaluateInspectionCapability(const InspectionCapabilityInput &input);

struct ProductionEvidenceRecord {
    int schemaVersion = 1;
    QString evidenceId;
    QString createdAt;
    QString taskId;
    QString workpieceId;
    QString recipeId;
    QString recipeVersion;
    QString toolVersion;
    QString calibrationVersion;
    QString trajectoryDigest;
    QString alarmLogDigest;
    double actualDurationSec = 0.0;
    QString inspectionConclusion;
    bool hardwareValidated = false;
    QVariantMap inspectionDetails;
    QString recordDigest;

    bool validate(QString &error) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, ProductionEvidenceRecord &record, QString &error);
};
bool saveProductionEvidenceFile(const QString &path, const ProductionEvidenceRecord &record,
                                QString &error, qint64 maxBytes = 4 * 1024 * 1024);
bool loadProductionEvidenceFile(const QString &path, ProductionEvidenceRecord &record,
                                QString &error, qint64 maxBytes = 4 * 1024 * 1024);

struct ReworkSuggestion {
    QString suggestionId;
    QString sourceTaskId;
    QString sourceReportDigest;
    double remainingMarginMm = 0.0;
    double minMarginMm = 0.0;
    double maxMarginMm = 0.0;
    bool reviewEligible = false;
};
struct ReworkDraft {
    bool ok = false;
    QString code;
    QString reason;
    QString draftTaskId;
    QString parentTaskId;
    QString sourceReportDigest;
    QString status;
    bool originalReportPreserved = true;
    bool requiresTargetConfirmation = true;
    bool requiresPreflight = true;
    bool autoExecuted = false;
    bool hardwareValidated = false;
    QVariantMap toVariant() const;
};
ReworkDraft acceptReworkSuggestion(const ReworkSuggestion &suggestion, const QString &operatorName,
                                   const QString &originalReportDigest);

} // namespace sanding_ui

#endif // GRINDING_INSPECTION_TRACE_H
