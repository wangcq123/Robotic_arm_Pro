/**
 * @file grinding_inspection_trace.cpp
 * @brief V1.23 打磨后质检与生产追溯纯离线实现。
 */
#include "sanding_ui/grinding_inspection_trace.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <cmath>
#include <limits>

namespace sanding_ui {
namespace {
bool finiteN(double v) { return std::isfinite(v); }
QString digestOf(const QVariantMap &m)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(m).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
}

RescanMatchResult matchRescanPair(const RescanMatchRequest &r)
{
    RescanMatchResult out;
    if (r.preWorkpieceId.trimmed().isEmpty() || r.postWorkpieceId.trimmed().isEmpty()) out.reasons << QStringLiteral("缺少工件标识");
    else if (r.preWorkpieceId != r.postWorkpieceId) out.reasons << QStringLiteral("前后扫描工件标识不一致（%1 vs %2）").arg(r.preWorkpieceId, r.postWorkpieceId);
    if (!r.preScanValid) out.reasons << QStringLiteral("前扫描无效/缺失");
    if (!r.postScanValid) out.reasons << QStringLiteral("后扫描无效/缺失");
    if (!r.baselineRegionValid) out.reasons << QStringLiteral("基准区无效/缺失，无法配准");
    if (!finiteN(r.baselineRegistrationResidualMm) || r.baselineRegistrationResidualMm < 0.0 ||
        !finiteN(r.maxBaselineResidualMm) || r.maxBaselineResidualMm <= 0.0)
        out.reasons << QStringLiteral("基准区配准残差/阈值缺失或非法");
    else if (r.baselineRegistrationResidualMm > r.maxBaselineResidualMm + 1e-9)
        out.reasons << QStringLiteral("基准区配准残差 %1 mm 超过阈值 %2 mm").arg(r.baselineRegistrationResidualMm, 0, 'f', 3).arg(r.maxBaselineResidualMm, 0, 'f', 3);
    if (r.coordinateVersion.trimmed().isEmpty()) out.reasons << QStringLiteral("缺少坐标/版本标识");
    out.ok = out.reasons.isEmpty();
    out.qualificationAllowed = out.ok;
    return out;
}
QVariantMap RescanMatchResult::toVariant() const
{
    return QVariantMap{{"ok", ok}, {"qualificationAllowed", qualificationAllowed}, {"reasons", reasons}};
}

DeviationMapResult buildDeviationMap(const DeviationMapRequest &req)
{
    DeviationMapResult r; r.unit = req.unit; r.normalDirection = req.normalDirection;
    auto fail = [&](const QString &reason) {
        r.ok = false; r.qualified = false; r.status = "BLOCKED"; r.reason = reason;
        r.unknownNotCountedAsPass = true; return r;
    };
    if (req.width <= 0 || req.height <= 0 || req.width > 8192 || req.height > 8192)
        return fail(QStringLiteral("偏差图尺寸非法/超过上限"));
    if (!finiteN(req.cellMm) || req.cellMm <= 0.0 || req.cellMm > 1000.0) return fail(QStringLiteral("网格单元尺寸非法"));
    if (req.unit != "mm") return fail(QStringLiteral("偏差图单位必须为 mm"));
    if (req.normalDirection.trimmed().isEmpty()) return fail(QStringLiteral("缺少参考面法向约定"));
    if (!finiteN(req.referenceHeightMm) || std::abs(req.referenceHeightMm) > 1e6) return fail(QStringLiteral("有效参考面缺失或参考高度非法"));
    if (!finiteN(req.toleranceMm) || req.toleranceMm <= 0.0 || req.toleranceMm > 1e6) return fail(QStringLiteral("缺少有效公差，无法判定合格"));
    const size_t total = size_t(req.width) * size_t(req.height);
    if (req.postHeightMm.size() != total) return fail(QStringLiteral("偏差点数据与网格尺寸不一致"));
    if (!req.validMask.empty() && req.validMask.size() != total) return fail(QStringLiteral("遮挡/有效掩码与网格尺寸不一致"));
    const double cellArea = req.cellMm * req.cellMm;
    r.totalCells = int(total); r.totalAreaMm2 = double(total) * cellArea;
    for (size_t i = 0; i < total; ++i) {
        const bool masked = !req.validMask.empty() && req.validMask[i] == 0;
        const double h = req.postHeightMm[i];
        if (masked || !finiteN(h)) {
            ++r.unknownCells; r.unknownAreaMm2 += cellArea; continue;
        }
        ++r.measuredCells; r.measuredAreaMm2 += cellArea;
        const double dev = h - req.referenceHeightMm;
        if (dev > req.toleranceMm + 1e-9) {
            ++r.positiveCells; r.positiveAreaMm2 += cellArea; ++r.outOfToleranceCells; r.outOfToleranceAreaMm2 += cellArea;
            r.maxPositiveDeviationMm = std::max(r.maxPositiveDeviationMm, dev);
        } else if (dev < -req.toleranceMm - 1e-9) {
            ++r.negativeCells; r.negativeAreaMm2 += cellArea; ++r.outOfToleranceCells; r.outOfToleranceAreaMm2 += cellArea;
            r.maxNegativeDeviationMm = std::max(r.maxNegativeDeviationMm, -dev);
        }
    }
    r.coverage = r.totalAreaMm2 > 0.0 ? r.measuredAreaMm2 / r.totalAreaMm2 : 0.0;
    r.ok = true;
    r.qualified = (r.outOfToleranceCells == 0) && (r.unknownCells == 0);
    r.unknownNotCountedAsPass = r.unknownCells > 0;
    if (r.qualified) { r.status = "QUALIFIED"; r.reason = QStringLiteral("全部有效区域在公差内且无未知缺测"); }
    else if (r.outOfToleranceCells > 0) {
        r.status = "OUT_OF_TOLERANCE";
        r.reason = QStringLiteral("存在超差：正偏差 %1 mm² / 负偏差 %2 mm²，未知遮挡 %3 mm² 不计作合格")
            .arg(r.positiveAreaMm2, 0, 'f', 2).arg(r.negativeAreaMm2, 0, 'f', 2).arg(r.unknownAreaMm2, 0, 'f', 2);
    } else { r.status = "UNKNOWN_INCOMPLETE"; r.reason = QStringLiteral("存在遮挡/缺测未知区 %1 mm²，缺测不计作合格").arg(r.unknownAreaMm2, 0, 'f', 2); }
    return r;
}
QVariantMap DeviationMapResult::toVariant() const
{
    return QVariantMap{{"ok", ok}, {"qualified", qualified}, {"unknownNotCountedAsPass", unknownNotCountedAsPass},
        {"status", status}, {"reason", reason}, {"unit", unit}, {"normalDirection", normalDirection},
        {"positiveDirection", positiveDirection}, {"negativeDirection", negativeDirection},
        {"totalCells", totalCells}, {"measuredCells", measuredCells}, {"unknownCells", unknownCells},
        {"positiveCells", positiveCells}, {"negativeCells", negativeCells}, {"outOfToleranceCells", outOfToleranceCells},
        {"totalAreaMm2", totalAreaMm2}, {"measuredAreaMm2", measuredAreaMm2}, {"unknownAreaMm2", unknownAreaMm2},
        {"positiveAreaMm2", positiveAreaMm2}, {"negativeAreaMm2", negativeAreaMm2}, {"outOfToleranceAreaMm2", outOfToleranceAreaMm2},
        {"coverage", coverage}, {"maxPositiveDeviationMm", maxPositiveDeviationMm}, {"maxNegativeDeviationMm", maxNegativeDeviationMm}};
}

InspectionCapabilityResult evaluateInspectionCapability(const InspectionCapabilityInput &in)
{
    InspectionCapabilityResult r;
    r.changeOnly = true;
    r.capabilityLevel = "change_only";
    if (!in.hasPrePostClouds) { r.reasons << QStringLiteral("缺少前后点云，无法给出变化量"); r.capabilityLevel = "none"; }
    if (!in.hasTolerance) r.reasons << QStringLiteral("缺少公差，不可判定尺寸超差/合格");
    if (!in.hasEffectiveReference) r.reasons << QStringLiteral("缺少有效参考面，不可判定偏差指向/覆盖");
    r.dimensionalQualified = in.hasPrePostClouds && in.hasTolerance && in.hasEffectiveReference && in.hasDimensionalMetrology;
    r.roughnessQualified = in.hasRoughnessMetrology;
    if (!r.dimensionalQualified) r.reasons << QStringLiteral("未声明尺寸计量能力，不宣称尺寸合格");
    if (!r.roughnessQualified) r.reasons << QStringLiteral("未声明粗糙度计量能力，不宣称粗糙度合格");
    if (r.dimensionalQualified || r.roughnessQualified) r.capabilityLevel = "qualified_metrology";
    else if (in.hasPrePostClouds && in.hasTolerance && in.hasEffectiveReference) r.capabilityLevel = "deviation_not_metrology_qualified";
    r.report = QVariantMap{{"changeMeanMm", in.changeMeanMm}, {"changeMaxAbsMm", in.changeMaxAbsMm},
        {"changeOnly", r.changeOnly}, {"dimensionalQualified", r.dimensionalQualified},
        {"roughnessQualified", r.roughnessQualified}, {"reasons", r.reasons}};
    return r;
}
QVariantMap InspectionCapabilityResult::toVariant() const
{
    return QVariantMap{{"changeOnly", changeOnly}, {"dimensionalQualified", dimensionalQualified},
        {"roughnessQualified", roughnessQualified}, {"capabilityLevel", capabilityLevel},
        {"reasons", reasons}, {"report", report}};
}

bool ProductionEvidenceRecord::validate(QString &error) const
{
    if (schemaVersion != 1) { error = QStringLiteral("生产证据 schema 版本不支持"); return false; }
    const std::pair<const char *, const QString *> req[] = {
        {"evidenceId", &evidenceId}, {"createdAt", &createdAt}, {"taskId", &taskId}, {"workpieceId", &workpieceId},
        {"recipeId", &recipeId}, {"recipeVersion", &recipeVersion}, {"toolVersion", &toolVersion},
        {"calibrationVersion", &calibrationVersion}, {"trajectoryDigest", &trajectoryDigest},
        {"alarmLogDigest", &alarmLogDigest}, {"inspectionConclusion", &inspectionConclusion}
    };
    for (const auto &kv : req) if (kv.second->trimmed().isEmpty()) { error = QStringLiteral("生产证据缺少必需字段：%1").arg(QString::fromLatin1(kv.first)); return false; }
    if (!finiteN(actualDurationSec) || actualDurationSec < 0.0 || actualDurationSec > 1e8) { error = QStringLiteral("实际耗时非法"); return false; }
    if (hardwareValidated) { error = QStringLiteral("离线生产证据不得声明硬件验收"); return false; }
    if (recordDigest.isEmpty()) { error = QStringLiteral("生产证据缺少完整性摘要"); return false; }
    return true;
}
QVariantMap ProductionEvidenceRecord::toVariant() const
{
    return QVariantMap{{"schemaVersion", schemaVersion}, {"evidenceId", evidenceId}, {"createdAt", createdAt},
        {"taskId", taskId}, {"workpieceId", workpieceId}, {"recipeId", recipeId}, {"recipeVersion", recipeVersion},
        {"toolVersion", toolVersion}, {"calibrationVersion", calibrationVersion}, {"trajectoryDigest", trajectoryDigest},
        {"alarmLogDigest", alarmLogDigest}, {"actualDurationSec", actualDurationSec},
        {"inspectionConclusion", inspectionConclusion}, {"hardwareValidated", hardwareValidated},
        {"inspectionDetails", inspectionDetails}, {"recordDigest", recordDigest}};
}
bool ProductionEvidenceRecord::fromVariant(const QVariantMap &v, ProductionEvidenceRecord &rec, QString &error)
{
    ProductionEvidenceRecord r;
    r.schemaVersion = v.value("schemaVersion", 0).toInt(); r.evidenceId = v.value("evidenceId").toString();
    r.createdAt = v.value("createdAt").toString(); r.taskId = v.value("taskId").toString();
    r.workpieceId = v.value("workpieceId").toString(); r.recipeId = v.value("recipeId").toString();
    r.recipeVersion = v.value("recipeVersion").toString(); r.toolVersion = v.value("toolVersion").toString();
    r.calibrationVersion = v.value("calibrationVersion").toString(); r.trajectoryDigest = v.value("trajectoryDigest").toString();
    r.alarmLogDigest = v.value("alarmLogDigest").toString(); r.actualDurationSec = v.value("actualDurationSec", -1.0).toDouble();
    r.inspectionConclusion = v.value("inspectionConclusion").toString(); r.hardwareValidated = v.value("hardwareValidated").toBool();
    r.inspectionDetails = v.value("inspectionDetails").toMap(); r.recordDigest = v.value("recordDigest").toString();
    QString e; if (!r.validate(e)) { error = e; return false; }
    QVariantMap core = r.toVariant(); core.remove("recordDigest");
    const QString digest = digestOf(core);
    if (digest != r.recordDigest) { error = QStringLiteral("生产证据完整性摘要不匹配（被篡改或损坏）"); return false; }
    rec = r; return true;
}
bool saveProductionEvidenceFile(const QString &path, const ProductionEvidenceRecord &record, QString &error, qint64 maxBytes)
{
    if (path.trimmed().isEmpty() || maxBytes <= 0 || maxBytes > 64 * 1024 * 1024) { error = QStringLiteral("生产证据路径/大小上限非法"); return false; }
    ProductionEvidenceRecord r = record;
    if (r.recordDigest.isEmpty()) {
        QVariantMap core = r.toVariant(); core.remove("recordDigest");
        r.recordDigest = digestOf(core);
    }
    QString e; if (!r.validate(e)) { error = e; return false; }
    QVariantMap map = r.toVariant(); map.remove("recordDigest");
    if (digestOf(map) != r.recordDigest) { error = QStringLiteral("生产证据摘要与内容不一致，拒绝写入"); return false; }
    const QByteArray data = QJsonDocument::fromVariant(r.toVariant()).toJson(QJsonDocument::Indented);
    if (data.size() > maxBytes) { error = QStringLiteral("生产证据超过大小上限"); return false; }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) { error = QStringLiteral("生产证据原子写入失败，不显示成功"); return false; }
    return true;
}
bool loadProductionEvidenceFile(const QString &path, ProductionEvidenceRecord &record, QString &error, qint64 maxBytes)
{
    if (path.trimmed().isEmpty() || maxBytes <= 0 || maxBytes > 64 * 1024 * 1024) { error = QStringLiteral("生产证据路径/大小上限非法"); return false; }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { error = QStringLiteral("无法打开生产证据文件"); return false; }
    if (file.size() <= 0 || file.size() > maxBytes) { error = QStringLiteral("生产证据文件为空或超过大小上限"); return false; }
    const QByteArray data = file.read(maxBytes + 1);
    if (data.size() > maxBytes) { error = QStringLiteral("生产证据文件超过大小上限"); return false; }
    QJsonParseError pe{}; const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) { error = QStringLiteral("生产证据文件 JSON 损坏"); return false; }
    ProductionEvidenceRecord r; if (!ProductionEvidenceRecord::fromVariant(doc.object().toVariantMap(), r, error)) return false;
    record = r; return true;
}

QVariantMap ReworkDraft::toVariant() const
{
    return QVariantMap{{"ok", ok}, {"code", code}, {"reason", reason}, {"draftTaskId", draftTaskId},
        {"parentTaskId", parentTaskId}, {"sourceReportDigest", sourceReportDigest}, {"status", status},
        {"originalReportPreserved", originalReportPreserved}, {"requiresTargetConfirmation", requiresTargetConfirmation},
        {"requiresPreflight", requiresPreflight}, {"autoExecuted", false}, {"hardwareValidated", false}};
}
ReworkDraft acceptReworkSuggestion(const ReworkSuggestion &s, const QString &operatorName, const QString &originalReportDigest)
{
    ReworkDraft d;
    auto fail = [&](const QString &code, const QString &reason) {
        d.ok = false; d.code = code; d.reason = reason; d.autoExecuted = false; d.hardwareValidated = false; return d;
    };
    if (s.suggestionId.trimmed().isEmpty() || s.sourceTaskId.trimmed().isEmpty() || s.sourceReportDigest.trimmed().isEmpty())
        return fail("REWORK_CONTEXT_MISSING", QStringLiteral("返修建议缺少编号/原任务/原报告摘要"));
    if (originalReportDigest.trimmed().isEmpty() || originalReportDigest != s.sourceReportDigest)
        return fail("REWORK_REPORT_MISMATCH", QStringLiteral("原报告摘要不匹配，禁止覆盖或关联错误报告"));
    if (operatorName.trimmed().isEmpty()) return fail("REWORK_OPERATOR_MISSING", QStringLiteral("缺少操作员确认"));
    if (!s.reviewEligible) return fail("REWORK_NOT_ELIGIBLE", QStringLiteral("剩余余量未通过返修评审条件"));
    if (!finiteN(s.remainingMarginMm) || !finiteN(s.minMarginMm) || !finiteN(s.maxMarginMm) || s.minMarginMm > s.maxMarginMm)
        return fail("REWORK_MARGIN_INVALID", QStringLiteral("返修余量范围非法"));
    if (s.remainingMarginMm < s.minMarginMm - 1e-9 || s.remainingMarginMm > s.maxMarginMm + 1e-9)
        return fail("REWORK_MARGIN_OUT_OF_RANGE", QStringLiteral("剩余余量 %1 mm 不在评审条件 [%2,%3] 内").arg(s.remainingMarginMm, 0, 'f', 3).arg(s.minMarginMm, 0, 'f', 3).arg(s.maxMarginMm, 0, 'f', 3));
    d.ok = true; d.code = "REWORK_DRAFT_CREATED";
    d.reason = QStringLiteral("已生成关联原任务的新草稿，原报告保留；需重新目标确认与预检，不自动执行");
    d.parentTaskId = s.sourceTaskId; d.sourceReportDigest = s.sourceReportDigest;
    d.status = "DRAFT"; d.originalReportPreserved = true; d.requiresTargetConfirmation = true; d.requiresPreflight = true;
    d.autoExecuted = false; d.hardwareValidated = false;
    d.draftTaskId = QStringLiteral("rework-%1").arg(digestOf(QVariantMap{{"suggestionId", s.suggestionId}, {"sourceTaskId", s.sourceTaskId}, {"operator", operatorName}, {"report", s.sourceReportDigest}}).left(24));
    return d;
}

} // namespace sanding_ui
