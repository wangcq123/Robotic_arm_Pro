#include "sanding_ui/offline_controller.h"
#include "sanding_ui/planning_controller.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonObject>
#include <QSaveFile>
#include <QUrl>
#include <cmath>
#include <limits>

namespace sanding_ui {
namespace {
bool finiteValue(const QVariant &v, double &out)
{
    bool ok = false;
    out = v.toDouble(&ok);
    return ok && std::isfinite(out);
}
bool readArray6(const QVariant &v, std::array<double, 6> &out)
{
    const QVariantList list = v.toList();
    if (list.size() != 6) return false;
    for (int i = 0; i < 6; ++i)
        if (!finiteValue(list.at(i), out[size_t(i)])) return false;
    return true;
}
bool readArray9(const QVariant &v, std::array<double, 9> &out)
{
    const QVariantList list = v.toList();
    if (list.size() != 9) return false;
    for (int i = 0; i < 9; ++i)
        if (!finiteValue(list.at(i), out[size_t(i)])) return false;
    return true;
}
bool localPath(const QString &fileUrl, QString &path)
{
    const QUrl url(fileUrl);
    if (!url.isLocalFile() || !url.host().isEmpty() || url.toLocalFile().isEmpty()) return false;
    path = url.toLocalFile();
    return true;
}
QString issuesText(const QVariantList &issues)
{
    QStringList parts;
    for (const QVariant &v : issues) {
        const QVariantMap m = v.toMap();
        const QString field = m.value("field").toString();
        const QString msg = m.value("message").toString();
        parts << (field.isEmpty() ? msg : field + QStringLiteral("：") + msg);
    }
    return parts.join(QStringLiteral("；"));
}
QVariantMap waypointsToVariant(const std::vector<CollisionMotionWaypoint> &waypoints)
{
    QVariantList out;
    for (const auto &w : waypoints) out << w.toVariant();
    return QVariantMap{{"waypoints", out}, {"count", out.size()}};
}
CollisionAvoidanceResult parseAvoidance(const QVariantMap &m)
{
    CollisionAvoidanceResult r;
    r.ok = m.value("ok").toBool();
    r.handoffAllowed = m.value("handoffAllowed").toBool();
    r.hardwareValidated = false;
    r.contactPreserved = m.value("contactPreserved").toBool();
    r.kinematicsRevalidated = m.value("kinematicsRevalidated").toBool();
    r.collisionFree = m.value("collisionFree").toBool();
    r.status = m.value("status").toString();
    r.error = m.value("error").toString();
    r.addedViaCount = m.value("addedViaCount").toInt();
    r.issues = m.value("issues").toList();
    r.metrics = m.value("metrics").toMap();
    r.summary = m.value("summary").toString();
    for (const QVariant &v : m.value("waypoints").toList()) {
        CollisionMotionWaypoint w; QString error;
        if (CollisionMotionWaypoint::fromVariant(v.toMap(), w, error)) r.waypoints.push_back(w);
    }
    QString error;
    if (m.contains("preCheck")) CollisionCheckResult::fromVariant(m.value("preCheck").toMap(), r.preCheck, error);
    if (m.contains("postCheck")) CollisionCheckResult::fromVariant(m.value("postCheck").toMap(), r.postCheck, error);
    return r;
}
TimedPreflightResult parsePreflightResult(const QVariantMap &m)
{
    TimedPreflightResult r;
    r.ok = m.value("ok").toBool();
    r.preflightPassed = m.value("preflightPassed").toBool();
    r.exportAllowed = m.value("exportAllowed").toBool();
    r.handoffAllowed = false;
    r.hardwareValidated = false;
    r.status = m.value("status").toString();
    r.error = m.value("error").toString();
    r.summary = m.value("summary").toString();
    r.totalDurationSec = m.value("totalDurationSec").toDouble();
    r.issues = m.value("issues").toList();
    return r;
}
RescanMatchRequest parseRescan(const QVariantMap &m)
{
    RescanMatchRequest r;
    r.preWorkpieceId = m.value("preWorkpieceId").toString();
    r.postWorkpieceId = m.value("postWorkpieceId").toString();
    r.preScanValid = m.value("preScanValid", true).toBool();
    r.postScanValid = m.value("postScanValid", true).toBool();
    r.baselineRegionValid = m.value("baselineRegionValid", true).toBool();
    r.baselineRegistrationResidualMm = m.value("baselineRegistrationResidualMm").toDouble();
    r.maxBaselineResidualMm = m.value("maxBaselineResidualMm").toDouble();
    r.coordinateVersion = m.value("coordinateVersion").toString();
    return r;
}
DeviationMapRequest parseDeviationRequest(const QVariantMap &m)
{
    DeviationMapRequest r;
    r.width = m.value("width").toInt();
    r.height = m.value("height").toInt();
    r.cellMm = m.value("cellMm").toDouble();
    r.referenceHeightMm = m.value("referenceHeightMm").toDouble();
    r.toleranceMm = m.value("toleranceMm", -1.0).toDouble();
    r.unit = m.value("unit", "mm").toString();
    r.normalDirection = m.value("normalDirection", "+Z").toString();
    for (const QVariant &v : m.value("postHeightMm").toList()) {
        if (v.isNull() || !v.isValid()) { r.postHeightMm.push_back(std::numeric_limits<double>::quiet_NaN()); continue; }
        bool ok = false; const double d = v.toDouble(&ok);
        r.postHeightMm.push_back(ok ? d : std::numeric_limits<double>::quiet_NaN());
    }
    for (const QVariant &v : m.value("validMask").toList()) r.validMask.push_back(quint8(v.toUInt() ? 1 : 0));
    return r;
}
RealPermitInputs parsePermitInputs(const QVariantMap &m)
{
    RealPermitInputs p;
    const auto readInput = [&](const char *key, SafetyInput &s) {
        const QVariantMap im = m.value(QString::fromLatin1(key)).toMap();
        s.known = im.value("known").toBool();
        s.ok = im.value("ok").toBool();
    };
    readInput("estop", p.estop); readInput("door", p.door); readInput("clamp", p.clamp);
    readInput("comm", p.comm); readInput("force", p.force); readInput("tool", p.tool);
    readInput("spindle", p.spindle);
    p.preflightPassed = m.value("preflightPassed").toBool();
    return p;
}
} // namespace

OfflineController::OfflineController(PlanningController *planning, QObject *parent)
    : QObject(parent), m_planning(planning)
{
    m_parameterStatus = QStringLiteral("请导入参数快照文件；当前没有已应用快照。");
    m_modelStatus = QStringLiteral("尚未加载 KR210 模型绑定。");
    m_collisionStatus = QStringLiteral("尚未审核碰撞场景。");
    m_simulationStatus = QStringLiteral("尚未载入定时仿真轨迹。");
    m_engineeringStatus = QStringLiteral("尚未校验工程适配档案。");
    m_driverStatus = QStringLiteral("尚未建立驱动会话。");
    m_supervisedStatus = QStringLiteral("监督执行未启动。");
    m_qualityStatus = QStringLiteral("尚未关联复扫结果或打开报告。");
    m_acceptanceStatus = QStringLiteral("尚未评估验收项。");
    m_forceStatus = QVariantMap{{"connected", false}, {"available", false}, {"permitRevoked", true}, {"reason", QStringLiteral("未建立力会话")}};
    m_spindleStatus = QVariantMap{{"connected", false}, {"contactBlocked", true}, {"reason", QStringLiteral("未建立主轴会话")}};
    m_simulationState = m_console.toVariant();
}

bool OfflineController::readJsonFile(const QString &fileUrl, QVariantMap &out, QString &error, qint64 maxBytes) const
{
    QString path;
    if (!localPath(fileUrl, path)) { error = QStringLiteral("请选择本地 JSON 文件"); return false; }
    QFile file(path);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly)) { error = QStringLiteral("无法读取文件"); return false; }
    if (file.size() <= 0 || file.size() > maxBytes) { error = QStringLiteral("文件为空或超过大小上限"); return false; }
    const QByteArray bytes = file.read(maxBytes + 1);
    if (file.error() != QFile::NoError || bytes.size() > maxBytes || !file.atEnd()) {
        error = QStringLiteral("文件读取失败或超过大小上限"); return false;
    }
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) { error = QStringLiteral("JSON 格式错误"); return false; }
    out = doc.object().toVariantMap();
    return true;
}
void OfflineController::setParameterStatus(const QString &status) { m_parameterStatus = status; emit parameterChanged(); }
void OfflineController::setModelStatus(const QString &status) { m_modelStatus = status; emit modelChanged(); }
void OfflineController::setCollisionStatus(const QString &status) { m_collisionStatus = status; emit collisionChanged(); }
void OfflineController::setSimulationStatus(const QString &status) { m_simulationStatus = status; emit simulationChanged(); }
void OfflineController::setEngineeringStatus(const QString &status) { m_engineeringStatus = status; emit engineeringChanged(); }
void OfflineController::setDriverStatus(const QString &status) { m_driverStatus = status; emit driverChanged(); }
void OfflineController::setSupervisedStatus(const QString &status) { m_supervisedStatus = status; emit supervisedChanged(); }
void OfflineController::setQualityStatus(const QString &status) { m_qualityStatus = status; emit qualityChanged(); }
void OfflineController::setAcceptanceStatus(const QString &status) { m_acceptanceStatus = status; emit acceptanceChanged(); }

// ── V1.25 参数快照 ────────────────────────────────────────
QVariantMap OfflineController::reviewParameterSources(bool handEyeTimeMatched, bool tcpOrientationAvailable,
                                                      const QString &handEyeSource, const QString &toolOrientationSource)
{
    m_parameterSourceReview = reviewPlanningSources(handEyeTimeMatched, tcpOrientationAvailable,
                                                    handEyeSource, toolOrientationSource).toVariant();
    setParameterStatus(m_parameterSourceReview.value("ok").toBool()
        ? QStringLiteral("坐标与来源核对通过（仍需显式确认，不继承运动许可）")
        : QStringLiteral("坐标来源缺失，禁止申请完整工具姿态：") + issuesText(m_parameterSourceReview.value("reasons").toList()));
    return m_parameterSourceReview;
}
QVariantMap OfflineController::importParameterJson(const QString &jsonText)
{
    const QByteArray bytes = jsonText.toUtf8();
    const PlanningParameterSnapshot baseline = m_hasSnapshot ? m_parameterSnapshot
        : (!m_parameterDraft.snapshotId.isEmpty() ? m_parameterDraft : PlanningParameterSnapshot{});
    ParameterFileResult r = importPlanningParameterFile(bytes, 8 * 1024 * 1024, baseline);
    if (!r.ok) {
        r.preservedOriginal = !baseline.snapshotId.isEmpty();
        r.snapshot = baseline;
    }
    m_parameterImportResult = r.toVariant();
    if (r.ok) {
        m_parameterDraft = r.snapshot;
        m_parameterDraft.confirmed = false;
        m_parameterDraft.permissionGranted = false;
        m_parameterStatus = QStringLiteral("参数文件校验通过并载入草稿；尚未应用。");
    } else {
        m_parameterStatus = QStringLiteral("参数文件被拒绝，保留原快照：") + r.reason
            + (r.issues.isEmpty() ? QString() : QStringLiteral("（") + issuesText(r.issues) + QStringLiteral("）"));
    }
    emit parameterChanged();
    return m_parameterImportResult;
}
QVariantMap OfflineController::importParameterFile(const QString &fileUrl)
{
    QString path;
    if (!localPath(fileUrl, path)) {
        ParameterFileResult r; r.ok = false; r.code = "PARAM_PATH_INVALID";
        r.reason = QStringLiteral("请选择本地参数文件"); r.snapshot = m_hasSnapshot ? m_parameterSnapshot : m_parameterDraft;
        r.preservedOriginal = m_hasSnapshot || !m_parameterDraft.snapshotId.isEmpty(); r.issues << QVariantMap{{"field", "file"}, {"code", r.code}, {"message", r.reason}};
        m_parameterImportResult = r.toVariant();
        setParameterStatus(r.reason);
        return m_parameterImportResult;
    }
    QFile file(path);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly)) {
        ParameterFileResult r; r.ok = false; r.code = "PARAM_FILE_UNREADABLE";
        r.reason = QStringLiteral("无法读取参数文件"); r.snapshot = m_hasSnapshot ? m_parameterSnapshot : m_parameterDraft;
        r.preservedOriginal = m_hasSnapshot || !m_parameterDraft.snapshotId.isEmpty(); r.issues << QVariantMap{{"field", "file"}, {"code", r.code}, {"message", r.reason}};
        m_parameterImportResult = r.toVariant();
        setParameterStatus(r.reason);
        return m_parameterImportResult;
    }
    const qint64 maxBytes = 8 * 1024 * 1024;
    if (file.size() > maxBytes) {
        ParameterFileResult r; r.ok = false; r.code = "PARAM_FILE_TOO_LARGE";
        r.reason = QStringLiteral("参数文件超过 8 MiB，保留原快照"); r.snapshot = m_hasSnapshot ? m_parameterSnapshot : m_parameterDraft;
        r.preservedOriginal = m_hasSnapshot || !m_parameterDraft.snapshotId.isEmpty(); r.issues << QVariantMap{{"field", "file"}, {"code", r.code}, {"message", r.reason}};
        m_parameterImportResult = r.toVariant();
        setParameterStatus(r.reason);
        return m_parameterImportResult;
    }
    const QByteArray bytes = file.read(maxBytes + 1);
    if (bytes.size() > maxBytes) {
        ParameterFileResult r; r.ok = false; r.code = "PARAM_FILE_TOO_LARGE";
        r.reason = QStringLiteral("参数文件超过 8 MiB，保留原快照"); r.snapshot = m_hasSnapshot ? m_parameterSnapshot : m_parameterDraft;
        r.preservedOriginal = m_hasSnapshot || !m_parameterDraft.snapshotId.isEmpty(); r.issues << QVariantMap{{"field", "file"}, {"code", r.code}, {"message", r.reason}};
        m_parameterImportResult = r.toVariant();
        setParameterStatus(r.reason);
        return m_parameterImportResult;
    }
    const QByteArray text = QString::fromUtf8(bytes).toUtf8();
    return importParameterJson(QString::fromUtf8(text));
}
QVariantMap OfflineController::updateParameterDraftFromFields(double a1, double a2, double a3, double a4,
                                                              double a5, double a6, double cycleTimeSec,
                                                              double toolOffsetMm, double wearOffsetMm)
{
    if (!m_hasSnapshot && m_parameterDraft.snapshotId.isEmpty()) {
        m_parameterStatus = QStringLiteral("请先导入参数快照文件后再编辑。");
        emit parameterChanged();
        return QVariantMap{{"ok", false}, {"reason", m_parameterStatus}};
    }
    PlanningParameterSnapshot draft = m_parameterDraft.snapshotId.isEmpty() ? m_parameterSnapshot : m_parameterDraft;
    const double joints[6] = {a1, a2, a3, a4, a5, a6};
    QVariantList start;
    for (double v : joints) {
        if (!std::isfinite(v)) {
            m_parameterStatus = QStringLiteral("起始关节包含非有限值，草稿未修改。");
            emit parameterChanged();
            return QVariantMap{{"ok", false}, {"reason", m_parameterStatus}};
        }
        start << v;
    }
    draft.values["startJoints"] = start;
    draft.values["cycleTimeSec"] = cycleTimeSec;
    QVariantMap tool = draft.values.value("tool").toMap();
    tool["toolOffsetMm"] = toolOffsetMm;
    tool["wearOffsetMm"] = wearOffsetMm;
    draft.values["tool"] = tool;
    draft.confirmed = false;
    draft.permissionGranted = false;
    draft.digest.clear();
    m_parameterDraft = draft;
    m_parameterStatus = QStringLiteral("草稿字段已更新（未应用，不改变当前快照）。");
    emit parameterChanged();
    return m_parameterDraft.toVariant();
}
QVariantMap OfflineController::updateParameterDraft(const QVariantMap &snapshot)
{
    PlanningParameterSnapshot parsed; QVariantList issues;
    if (!PlanningParameterSnapshot::fromVariant(snapshot, parsed, &issues)) {
        m_parameterStatus = QStringLiteral("草稿校验失败：") + issuesText(issues);
        emit parameterChanged();
        return QVariantMap{{"ok", false}, {"issues", issues}, {"reason", m_parameterStatus}};
    }
    parsed.confirmed = false;
    parsed.permissionGranted = false;
    m_parameterDraft = parsed;
    m_parameterStatus = QStringLiteral("草稿已载入（未应用）。");
    emit parameterChanged();
    return QVariantMap{{"ok", true}, {"draft", m_parameterDraft.toVariant()}};
}
QVariantMap OfflineController::applyParameterDraft()
{
    if (!m_hasSnapshot && m_parameterDraft.snapshotId.isEmpty()) {
        m_parameterStatus = QStringLiteral("没有可应用的参数草稿。");
        emit parameterChanged();
        return QVariantMap{{"ok", false}, {"reason", m_parameterStatus}};
    }
    if (m_parameterDraft.snapshotId.isEmpty()) m_parameterDraft = m_parameterSnapshot;
    m_parameterDraft.digest.clear();
    QString reportDigest;
    if (m_planning) {
        const QVariantMap result = m_planning->offlinePreviewResult();
        if (!result.isEmpty())
            reportDigest = result.value("report").toMap().value("reportDigest").toString();
    }
    const PlanningParameterSnapshot current = m_hasSnapshot ? m_parameterSnapshot : PlanningParameterSnapshot{};
    ParameterApplyResult r = applyPlanningParameterSnapshot(current, m_parameterDraft, reportDigest, false);
    m_parameterApplyResult = r.toVariant();
    if (r.ok) {
        m_parameterSnapshot = r.applied;
        m_parameterSnapshot.confirmed = false;
        m_parameterSnapshot.permissionGranted = false;
        m_hasSnapshot = true;
        m_parameterDraft = m_parameterSnapshot;
        if (r.reportInvalidated && m_planning) m_planning->invalidateOfflinePreview();
        m_parameterStatus = r.reportInvalidated
            ? QStringLiteral("参数已应用并显示版本差异，下游离线预检报告已撤销。")
            : QStringLiteral("参数已原子应用；确认与运动许可不继承。");
    } else {
        m_parameterStatus = QStringLiteral("应用失败：") + r.reason;
    }
    emit parameterChanged();
    return m_parameterApplyResult;
}
QVariantMap OfflineController::cancelParameterEdit()
{
    if (!m_hasSnapshot) {
        m_parameterDraft = PlanningParameterSnapshot{};
        m_parameterStatus = QStringLiteral("已取消编辑，当前无快照。");
    } else {
        m_parameterDraft = m_parameterSnapshot;
        m_parameterStatus = QStringLiteral("已取消编辑，保留原快照。");
    }
    m_parameterApplyResult = QVariantMap{{"ok", true}, {"code", "EDIT_CANCELLED"}, {"reason", m_parameterStatus},
                                         {"differences", QVariantList{}}, {"reportInvalidated", false},
                                         {"confirmationCarried", false}, {"permissionCarried", false},
                                         {"applied", (m_hasSnapshot ? m_parameterSnapshot : PlanningParameterSnapshot{}).toVariant()}};
    emit parameterChanged();
    return m_parameterApplyResult;
}
QVariantMap OfflineController::restoreParameterFile(const QString &fileUrl)
{
    const QVariantMap imported = importParameterFile(fileUrl);
    if (!imported.value("ok").toBool()) return imported;
    // 恢复配置不带确认与许可，也不自动应用。
    PlanningParameterSnapshot s = m_parameterDraft;
    s.confirmed = false; s.permissionGranted = false;
    m_parameterDraft = s;
    m_parameterStatus = QStringLiteral("已恢复保存的配置为草稿；来源、单位已读取，不带确认或许可。");
    emit parameterChanged();
    return QVariantMap{{"ok", true}, {"snapshot", m_parameterDraft.toVariant()}, {"reason", m_parameterStatus}};
}
QVariantMap OfflineController::saveParameterFile(const QString &fileUrl)
{
    if (!m_hasSnapshot) return QVariantMap{{"ok", false}, {"reason", QStringLiteral("没有可保存的参数快照")}};
    QString path;
    if (!localPath(fileUrl, path)) return QVariantMap{{"ok", false}, {"reason", QStringLiteral("请选择本地 JSON 文件")}};
    const QByteArray bytes = QJsonDocument::fromVariant(m_parameterSnapshot.toVariant()).toJson(QJsonDocument::Indented);
    if (bytes.size() > 8 * 1024 * 1024) return QVariantMap{{"ok", false}, {"reason", QStringLiteral("快照超过大小上限")}};
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return QVariantMap{{"ok", false}, {"reason", QStringLiteral("参数快照保存失败，请检查目标目录")}};
    m_parameterStatus = QStringLiteral("参数快照已原子保存。");
    emit parameterChanged();
    return QVariantMap{{"ok", true}, {"reason", m_parameterStatus}};
}
QVariantMap OfflineController::resetParameterDraft()
{
    m_parameterDraft = m_hasSnapshot ? m_parameterSnapshot : PlanningParameterSnapshot{};
    m_parameterStatus = m_hasSnapshot ? QStringLiteral("草稿已重置为当前快照。") : QStringLiteral("已清空草稿。");
    emit parameterChanged();
    return m_parameterDraft.toVariant();
}

// ── V1.26 模型视图 ────────────────────────────────────────
QVariantMap OfflineController::loadModelBinding(const QVariantMap &binding)
{
    ModelViewBinding parsed; QVariantList issues; QString error;
    const QVariantMap profileMap = binding.value("profile").toMap();
    if (!Kr210ModelProfile::fromVariant(profileMap, parsed.profile, &issues))
        issues << QVariantMap{{"field", "profile"}, {"code", "MODEL_PROFILE_INVALID"}, {"message", QStringLiteral("机器人档案解析失败")}};
    if (!RigidPose::fromVariant(binding.value("tcpToFlange").toMap(), parsed.tcpToFlange, error))
        issues << QVariantMap{{"field", "tcpToFlange"}, {"code", "MODEL_TOOL_INVALID"}, {"message", error}};
    parsed.baseFrame = binding.value("baseFrame", "base").toString();
    parsed.workpieceFrame = binding.value("workpieceFrame", "workpiece").toString();
    parsed.zeroConvention = binding.value("zeroConvention").toString();
    if (!parsed.validate(&issues)) {
        m_modelBinding = QVariantMap{{"ok", false}, {"issues", issues},
                                     {"reason", QStringLiteral("模型绑定缺项，禁止标记为联动成功：") + issuesText(issues)}};
        setModelStatus(m_modelBinding.value("reason").toString());
        return m_modelBinding;
    }
    m_modelViewBinding = parsed;
    m_hasModelBinding = true;
    m_modelBinding = parsed.toVariant();
    m_modelBinding["ok"] = true;
    m_modelBinding["hardwareValidated"] = false;
    const ModelViewFrame frame = sampleModelViewFrame(parsed, KrJointVector{}, 0.0);
    m_modelFrame = frame.toVariant();
    setModelStatus(QStringLiteral("模型绑定校验通过：单位、连杆、零位约定齐全（离线显示，非碰撞认证）。"));
    return m_modelBinding;
}
QVariantMap OfflineController::loadModelBindingFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) {
        m_modelBinding = QVariantMap{{"ok", false}, {"reason", error}, {"issues", QVariantList{QVariantMap{{"field", "file"}, {"message", error}}}}};
        setModelStatus(QStringLiteral("模型档案读取失败：") + error);
        return m_modelBinding;
    }
    const QVariantMap binding = m.contains("binding") ? m.value("binding").toMap() : m;
    return loadModelBinding(binding);
}
QVariantMap OfflineController::sampleModelAt(double timeSec)
{
    if (!m_hasModelBinding) {
        m_modelFrame = QVariantMap{{"valid", false}, {"reason", QStringLiteral("尚未加载有效模型绑定")}};
        setModelStatus(QStringLiteral("无法采样：模型绑定无效。"));
        return m_modelFrame;
    }
    KrJointVector joints{};
    if (m_console.loaded) joints = m_console.player.sampleAt(timeSec).joints;
    const ModelViewFrame frame = sampleModelViewFrame(m_modelViewBinding, joints, timeSec);
    m_modelFrame = frame.toVariant();
    if (!frame.valid) setModelStatus(QStringLiteral("正解失败，无法显示同帧法兰与 TCP。"));
    else setModelStatus(QStringLiteral("已按时间戳显示同帧关节、法兰与 TCP（基座/工件坐标标识齐全）。"));
    return m_modelFrame;
}
QVariantMap OfflineController::verifyModelHierarchy(int changedJoint, double deltaDeg)
{
    if (!m_hasModelBinding) {
        m_modelHierarchy = QVariantMap{{"ok", false}, {"error", QStringLiteral("尚未加载有效模型绑定")}};
        setModelStatus(m_modelHierarchy.value("error").toString());
        return m_modelHierarchy;
    }
    KrJointVector ref{};
    const QVariantList jointList = m_modelFrame.value("joints").toList();
    if (jointList.size() == kJointCount) for (int i = 0; i < kJointCount; ++i) ref[size_t(i)] = jointList.at(i).toDouble();
    const ModelHierarchyCheck check = checkModelJointHierarchy(m_modelViewBinding, ref, changedJoint, deltaDeg);
    m_modelHierarchy = check.toVariant();
    setModelStatus(check.ok ? QStringLiteral("关节层级校核通过：上游连杆保持不变。") : QStringLiteral("关节层级校核失败：") + check.error);
    return m_modelHierarchy;
}
quint64 OfflineController::beginModelLoad(const QString &profileId)
{
    const ModelLoadToken token = m_modelLoadGate.begin(profileId);
    m_modelLoadTokens.insert(token.requestId, token);
    setModelStatus(QStringLiteral("模型加载中（档案 %1）…").arg(profileId));
    return token.requestId;
}
bool OfflineController::finishModelLoad(quint64 requestId, const QString &profileId, bool success)
{
    if (!m_modelLoadTokens.contains(requestId)) return false;
    const ModelLoadToken token = m_modelLoadTokens.take(requestId);
    const bool accepted = m_modelLoadGate.finish(token, profileId, success);
    if (!accepted) {
        setModelStatus(QStringLiteral("迟到模型加载结果已丢弃，不覆盖当前场景。"));
        return false;
    }
    setModelStatus(success ? QStringLiteral("模型加载完成，可重试或切换档案。")
                           : QStringLiteral("模型加载失败，可重试。"));
    return true;
}
QVariantMap OfflineController::replaceModelProfile(const QString &profileId)
{
    m_modelLoadGate.replaceProfile(profileId);
    setModelStatus(QStringLiteral("已切换模型档案 %1，旧加载请求失效。").arg(profileId));
    return QVariantMap{{"ok", true}, {"profileId", m_modelLoadGate.currentProfileId()}, {"status", m_modelStatus}};
}

// ── V1.27 碰撞场景 ────────────────────────────────────────
QVariantMap OfflineController::auditCollisionScene(const QVariantMap &sceneMap)
{
    CollisionScene scene; QVariantList parseIssues;
    const bool parsed = CollisionScene::fromVariant(sceneMap, scene, &parseIssues);
    const CollisionSceneAudit audit = sanding_ui::auditCollisionScene(scene);
    m_collisionSceneAudit = audit.toVariant();
    m_collisionSceneAudit["parsed"] = parsed;
    if (!parsed) {
        QVariantList merged = parseIssues;
        for (const QVariant &v : m_collisionSceneAudit.value("issues").toList()) merged << v;
        m_collisionSceneAudit["issues"] = merged;
    }
    m_collisionScene = scene;
    m_hasCollisionScene = parsed && audit.ok;
    if (!m_hasCollisionScene) {
        m_collisionSceneAudit["unknownSpace"] = true;
        setCollisionStatus(QStringLiteral("碰撞场景缺项或未知空间，不能通过：") +
                           m_collisionSceneAudit.value("missingObjects").toStringList().join(QStringLiteral("、")));
    } else {
        setCollisionStatus(QStringLiteral("碰撞场景完整，对象 %1 个；仍不代表现场安全距离认证。").arg(int(scene.objects.size())));
    }
    return m_collisionSceneAudit;
}
QVariantMap OfflineController::loadCollisionSceneFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) {
        m_collisionSceneAudit = QVariantMap{{"ok", false}, {"unknownSpace", true}, {"issues", QVariantList{QVariantMap{{"field", "file"}, {"message", error}}}}, {"missingObjects", QStringList{"file"}}};
        setCollisionStatus(QStringLiteral("场景文件读取失败：") + error);
        return m_collisionSceneAudit;
    }
    const QVariantMap sceneMap = m.contains("scene") ? m.value("scene").toMap() : m;
    return auditCollisionScene(sceneMap);
}
QVariantMap OfflineController::loadCollisionReviewFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) {
        m_collisionStatus = QStringLiteral("碰撞复核文件读取失败：") + error;
        emit collisionChanged();
        return QVariantMap{{"ok", false}, {"reason", m_collisionStatus}};
    }
    if (m.contains("scene")) auditCollisionScene(m.value("scene").toMap());
    QString parseError;
    if (m.contains("result")) {
        if (!CollisionCheckResult::fromVariant(m.value("result").toMap(), m_collisionResult, parseError)) {
            m_collisionStatus = QStringLiteral("碰撞结果解析失败：") + parseError;
            emit collisionChanged();
            return QVariantMap{{"ok", false}, {"reason", m_collisionStatus}};
        }
    } else {
        m_collisionResult = CollisionCheckResult{};
    }
    m_collisionWaypoints.clear();
    for (const QVariant &v : m.value("waypoints").toList()) {
        CollisionMotionWaypoint w; QString e;
        if (CollisionMotionWaypoint::fromVariant(v.toMap(), w, e)) m_collisionWaypoints.push_back(w);
    }
    m_collisionRules.clear();
    if (m.contains("authorizedContacts"))
        authorizedContactsFromVariant(m.value("authorizedContacts").toList(), m_collisionRules, parseError);
    m_collisionViolations.clear();
    for (const auto &v : m_collisionResult.violations) m_collisionViolations << v.toVariant();
    m_collisionSelection = QVariantMap{};
    m_hasAvoidanceResult = m.contains("avoidance");
    if (m_hasAvoidanceResult) {
        m_avoidanceResult = parseAvoidance(m.value("avoidance").toMap());
        m_avoidanceComparison = compareAvoidance(m_collisionWaypoints, m_avoidanceResult).toVariant();
    } else {
        m_avoidanceComparison = QVariantMap{};
    }
    m_contactAuthorizationAudit = sanding_ui::auditContactAuthorization(m_collisionResult, m_collisionRules).toVariant();
    m_collisionStatus = QStringLiteral("已载入碰撞复核数据：违规 %1 项，场景%2。")
        .arg(int(m_collisionResult.violations.size()))
        .arg(m_collisionResult.sceneComplete ? QStringLiteral("完整") : QStringLiteral("未知"));
    emit collisionChanged();
    return QVariantMap{{"ok", true}, {"violations", m_collisionViolations}, {"sceneAudit", m_collisionSceneAudit},
                       {"selection", m_collisionSelection}, {"contactAudit", m_contactAuthorizationAudit},
                       {"avoidance", m_avoidanceComparison}, {"reason", m_collisionStatus}};
}
QVariantMap OfflineController::selectCollisionViolation(int index)
{
    const ViolationSelection sel = sanding_ui::selectCollisionViolation(m_collisionResult, m_collisionWaypoints, index);
    m_collisionSelection = sel.toVariant();
    if (!sel.ok) {
        m_collisionStatus = QStringLiteral("违规索引无效。");
    } else {
        m_collisionStatus = QStringLiteral("已定位违规：%1 / %2 · 段 %3 · 区间 %4-%5 · 最小间距 %6 mm")
            .arg(sel.objectA, sel.objectB).arg(sel.segmentIndex).arg(sel.pathIndexStart).arg(sel.pathIndexEnd)
            .arg(sel.minimumClearanceMm, 0, 'f', 3);
        if (sel.hasPose && m_hasModelBinding) {
            const ModelViewFrame frame = sampleModelViewFrame(m_modelViewBinding, sel.poseJoints, 0.0);
            if (frame.valid) { m_modelFrame = frame.toVariant(); emit modelChanged(); }
        }
    }
    emit collisionChanged();
    return m_collisionSelection;
}
QVariantMap OfflineController::auditCurrentContacts()
{
    m_contactAuthorizationAudit = sanding_ui::auditContactAuthorization(m_collisionResult, m_collisionRules).toVariant();
    m_collisionStatus = m_contactAuthorizationAudit.value("ok").toBool()
        ? QStringLiteral("接触授权核对通过。")
        : QStringLiteral("接触授权核对未通过：保留违规对象与授权差异。");
    emit collisionChanged();
    return m_contactAuthorizationAudit;
}
QVariantMap OfflineController::compareCurrentAvoidance()
{
    if (!m_hasAvoidanceResult) {
        m_avoidanceComparison = QVariantMap{{"ok", false}, {"canAdopt", false}, {"reason", QStringLiteral("没有绕行建议")}};
    } else {
        m_avoidanceComparison = compareAvoidance(m_collisionWaypoints, m_avoidanceResult).toVariant();
    }
    m_collisionStatus = m_avoidanceComparison.value("reason").toString();
    emit collisionChanged();
    return m_avoidanceComparison;
}
QVariantMap OfflineController::adoptCurrentAvoidance()
{
    if (!m_hasAvoidanceResult) return QVariantMap{{"ok", false}, {"reason", QStringLiteral("没有绕行建议")}};
    bool ok = false; QString reason;
    const auto adopted = adoptAvoidanceWaypoints(m_avoidanceResult, ok, reason);
    if (ok) {
        m_collisionWaypoints = adopted;
        QVariantList list; for (const auto &w : adopted) list << w.toVariant();
        m_avoidanceComparison["adopted"] = true;
        m_collisionStatus = QStringLiteral("已采纳绕行点并重新预检通过；接触段保持不变。");
        emit collisionChanged();
        return QVariantMap{{"ok", true}, {"reason", reason}, {"waypoints", list}, {"count", list.size()}};
    }
    m_collisionStatus = QStringLiteral("绕行建议未通过复核：") + reason;
    emit collisionChanged();
    return QVariantMap{{"ok", false}, {"reason", reason}};
}

// ── V1.28 定时仿真 ────────────────────────────────────────
void OfflineController::refreshSimulationState()
{
    m_simulationState = m_console.toVariant();
    m_simulationState["hardwareValidated"] = false;
    m_simulationState["offlineOnly"] = true;
    emit simulationChanged();
    if (m_hasModelBinding && m_console.loaded) {
        const TimedPlayerFrame f = m_console.player.current();
        const ModelViewFrame frame = sampleModelViewFrame(m_modelViewBinding, f.joints, f.timeSec);
        if (frame.valid) { m_modelFrame = frame.toVariant(); emit modelChanged(); }
    }
}
QVariantMap OfflineController::loadTimedSimulation(const QVariantMap &timedMap, const QVariantMap &preflightMap,
                                                   const QVariantMap &modelBindingMap)
{
    TimedTrajectoryResult timed; QString error;
    if (!TimedTrajectoryResult::fromVariant(timedMap, timed, error)) {
        m_simulationStatus = QStringLiteral("定时轨迹解析失败：") + error;
        emit simulationChanged();
        return QVariantMap{{"ok", false}, {"reason", m_simulationStatus}};
    }
    if (!modelBindingMap.isEmpty()) loadModelBinding(modelBindingMap);
    const TimedPreflightResult preflight = parsePreflightResult(preflightMap);
    m_timedResult = timed;
    m_preflightResult = preflight;
    const bool loaded = m_console.load(timed, preflight,
        m_hasModelBinding ? &m_modelViewBinding.profile : nullptr,
        m_hasModelBinding ? &m_modelViewBinding.tcpToFlange : nullptr);
    if (!loaded) {
        m_simulationStatus = QStringLiteral("定时仿真载入失败：") + m_console.status;
        emit simulationChanged();
        return QVariantMap{{"ok", false}, {"reason", m_simulationStatus}};
    }
    m_console.reportDigest = preflightMap.value("reportDigest").toString();
    refreshSimulationState();
    m_simulationStatus = m_console.status;
    emit simulationChanged();
    return QVariantMap{{"ok", true}, {"state", m_simulationState}, {"status", m_simulationStatus}};
}
QVariantMap OfflineController::loadTimedSimulationFromPlanning()
{
    if (!m_planning) return QVariantMap{{"ok", false}, {"reason", QStringLiteral("规划控制器不可用")}};
    const QVariantMap result = m_planning->offlinePreviewResult();
    if (result.isEmpty()) return QVariantMap{{"ok", false}, {"reason", QStringLiteral("没有离线预检结果，请先完成联合预检")}};
    const QVariantMap trajectory = result.value("trajectory").toMap();
    if (trajectory.isEmpty()) return QVariantMap{{"ok", false}, {"reason", QStringLiteral("离线预检未产生可播放轨迹")}};
    const QVariantMap report = result.value("report").toMap();
    QVariantMap preflight{{"ok", result.value("ok").toBool()}, {"preflightPassed", report.value("passed").toBool()},
        {"exportAllowed", false}, {"hardwareValidated", false},
        {"status", report.value("conclusion").toString()}, {"error", result.value("error").toString()},
        {"totalDurationSec", result.value("totalDurationSec")}, {"issues", result.value("issues").toList()},
        {"reportDigest", report.value("reportDigest").toString()}};
    return loadTimedSimulation(trajectory, preflight, m_hasModelBinding ? m_modelBinding : QVariantMap{});
}
QVariantMap OfflineController::loadTimedSimulationFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) return QVariantMap{{"ok", false}, {"reason", error}};
    if (m.contains("timed") || m.contains("preflight")) {
        return loadTimedSimulation(m.value("timed").toMap(), m.value("preflight").toMap(), m.value("modelBinding").toMap());
    }
    if (m.contains("trajectory")) {
        QVariantMap pre{{"ok", true}, {"preflightPassed", m.value("report").toMap().value("passed").toBool()},
            {"exportAllowed", false}, {"hardwareValidated", false},
            {"totalDurationSec", m.value("totalDurationSec")}, {"issues", m.value("issues").toList()},
            {"reportDigest", m.value("report").toMap().value("reportDigest").toString()}};
        return loadTimedSimulation(m.value("trajectory").toMap(), pre, m.value("modelBinding").toMap());
    }
    return loadTimedSimulation(m, m.value("preflight").toMap(), QVariantMap{});
}
void OfflineController::simulationPlay() { m_console.player.play(); refreshSimulationState(); }
void OfflineController::simulationPause() { m_console.player.pause(); refreshSimulationState(); }
void OfflineController::simulationStep(double dtSec) { m_console.player.pause(); m_console.player.step(dtSec); refreshSimulationState(); }
void OfflineController::simulationSeek(double timeSec) { m_console.player.seek(timeSec); refreshSimulationState(); }
void OfflineController::simulationSetRate(double rate) { m_console.player.setRate(rate); refreshSimulationState(); }
void OfflineController::simulationAdvance(double realDtSec) { m_console.player.advance(realDtSec); refreshSimulationState(); }
QVariantMap OfflineController::simulationSelectIssue(int index)
{
    const QVariantMap r = m_console.seekToIssue(index);
    m_simulationStatus = r.value("ok").toBool()
        ? QStringLiteral("已跳转至预检问题时间并禁止确认通过。")
        : r.value("reason").toString();
    refreshSimulationState();
    return r;
}
QVariantMap OfflineController::validateSimulationReport(const QVariantMap &reportMap, const QVariantMap &contextMap)
{
    TimedPreflightReport report; QString error;
    if (!TimedPreflightReport::fromVariant(reportMap, report, error)) {
        m_simulationStatus = QStringLiteral("预检报告解析失败：") + error;
        emit simulationChanged();
        return QVariantMap{{"valid", false}, {"usableForRealMachine", false}, {"reason", m_simulationStatus}};
    }
    TimedPreflightContext context;
    context.trajectoryDigest = contextMap.value("trajectoryDigest").toString();
    context.toolDigest = contextMap.value("toolDigest").toString();
    context.sceneDigest = contextMap.value("sceneDigest").toString();
    context.limitsProfile = contextMap.value("limitsProfile").toString();
    context.algorithmVersion = contextMap.value("algorithmVersion", "timed-preflight-v1").toString();
    context.demoMode = contextMap.value("demoMode").toBool();
    const QVariantMap r = m_console.validateReport(report, context);
    m_simulationState = m_console.toVariant();
    m_simulationStatus = r.value("valid").toBool() ? QStringLiteral("报告摘要与当前版本一致（仍不可用于实机）。")
                                                   : r.value("reason").toString();
    emit simulationChanged();
    return r;
}
QVariantMap OfflineController::simulationClose()
{
    m_console.closePage();
    m_console.reportDigest.clear();
    refreshSimulationState();
    m_simulationStatus = m_console.status;
    emit simulationChanged();
    return QVariantMap{{"ok", true}, {"status", m_simulationStatus}};
}

// ── V1.30 工程适配 ────────────────────────────────────────
QVariantMap OfflineController::validateEngineering(const QVariantMap &profileMap)
{
    EngineeringProfile p;
    p.robotModel = profileMap.value("robotModel").toString();
    p.controlCabinetVersion = profileMap.value("controlCabinetVersion").toString();
    p.authorizationId = profileMap.value("authorizationId").toString();
    p.backupDigest = profileMap.value("backupDigest").toString();
    p.restoreEvidenceDigest = profileMap.value("restoreEvidenceDigest").toString();
    p.externalAxesConfig = profileMap.value("externalAxesConfig").toString();
    p.protocolProfileId = profileMap.value("protocolProfileId").toString();
    p.optionList = profileMap.value("optionList").toString();
    p.restoreVerified = profileMap.value("restoreVerified").toBool();
    p.simulatedOnly = profileMap.value("simulatedOnly").toBool();
    const EngineeringHandoffResult r = validateEngineeringProfile(p);
    m_engineeringResult = r.toVariant();
    m_engineeringResult["profile"] = p.toVariant();
    m_engineeringStatus = r.ok ? QStringLiteral("工程适配档案校验通过（未部署，仍需独立授权）。")
                               : QStringLiteral("工程档案缺项或非法：") + issuesText(r.issues);
    emit engineeringChanged();
    return m_engineeringResult;
}
QVariantMap OfflineController::validateEngineeringFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) {
        m_engineeringResult = QVariantMap{{"ok", false}, {"issues", QVariantList{QVariantMap{{"field", "file"}, {"message", error}}}}};
        setEngineeringStatus(QStringLiteral("工程档案读取失败：") + error);
        return m_engineeringResult;
    }
    return validateEngineering(m.contains("profile") ? m.value("profile").toMap() : m);
}
QVariantMap OfflineController::compareReadOnlyFeedback(const QVariantMap &inputMap)
{
    ReadOnlyProtocolCompare in;
    in.authorized = inputMap.value("authorized").toBool();
    in.unitA = inputMap.value("unitA").toString();
    in.unitB = inputMap.value("unitB").toString();
    in.directionA = inputMap.value("directionA").toString();
    in.directionB = inputMap.value("directionB").toString();
    in.sourceA = inputMap.value("sourceA").toString();
    in.sourceB = inputMap.value("sourceB").toString();
    in.ageMsA = qint64(inputMap.value("ageMsA").toDouble());
    in.ageMsB = qint64(inputMap.value("ageMsB").toDouble());
    in.maxAgeMs = qint64(inputMap.value("maxAgeMs").toDouble());
    in.motionCommandAttempted = inputMap.value("motionCommandAttempted").toBool();
    const ReadOnlyCompareResult r = compareProtocolFeedback(in);
    m_engineeringResult = r.toVariant();
    m_engineeringStatus = r.ok ? QStringLiteral("只读反馈核对一致，期间运动下发次数为 0。")
                               : QStringLiteral("只读反馈核对存在差异或未授权：") + issuesText(r.issues);
    emit engineeringChanged();
    return m_engineeringResult;
}
QVariantMap OfflineController::compareReadOnlyFeedbackFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) {
        m_engineeringResult = QVariantMap{{"ok", false}, {"issues", QVariantList{QVariantMap{{"field", "file"}, {"message", error}}}}};
        setEngineeringStatus(QStringLiteral("只读核对文件读取失败：") + error);
        return m_engineeringResult;
    }
    return compareReadOnlyFeedback(m.contains("compare") ? m.value("compare").toMap() : m);
}
QVariantMap OfflineController::evaluateToolTransaction(const QVariantMap &stateMap)
{
    ToolTransactionGate s;
    s.writeAccepted = stateMap.value("writeAccepted").toBool();
    s.readbackMatched = stateMap.value("readbackMatched").toBool();
    s.explicitRecovery = stateMap.value("explicitRecovery").toBool();
    s.rePrepared = stateMap.value("rePrepared").toBool();
    s.motionPrepRequested = stateMap.value("motionPrepRequested").toBool();
    const ToolTransactionGateResult r = evaluateToolTransactionGate(s);
    m_engineeringResult = r.toVariant();
    m_engineeringStatus = r.reason;
    emit engineeringChanged();
    return m_engineeringResult;
}

// ── V1.31 力/主轴会话 ─────────────────────────────────────
QVariantMap OfflineController::beginForceSession(const QString &id, const QString &source, const QString &unit,
                                                 bool connected, double calibrationAgeMs, double maxCalibrationAgeMs,
                                                 double maxAgeMs, const QVariantList &expectedCompensated,
                                                 double residualTolerance)
{
    m_forceSession.beginSession(id, source, unit, connected);
    m_forceSession.calibrationAgeMs = qint64(calibrationAgeMs);
    m_forceSession.maxCalibrationAgeMs = qint64(maxCalibrationAgeMs);
    m_forceSession.maxAgeMs = qint64(maxAgeMs);
    m_forceSession.residualTolerance = residualTolerance;
    m_forceSession.expectedCompensated.clear();
    for (const QVariant &v : expectedCompensated) m_forceSession.expectedCompensated.push_back(v.toDouble());
    m_forceStatus = QVariantMap{{"connected", connected}, {"available", false}, {"permitRevoked", true},
                                {"sessionId", id}, {"source", source}, {"unit", unit},
                                {"reason", QStringLiteral("力会话已建立，等待有效反馈")}};
    setDriverStatus(QStringLiteral("力会话已建立（%1），等待有效反馈。").arg(id));
    return m_forceStatus;
}
QVariantMap OfflineController::replayForceFrame(const QVariantMap &replayMap)
{
    if (m_forceSession.sessionId.isEmpty()) {
        beginForceSession("force-replay", "replay", "N/Nm", true, 0, 1000, 100, {}, 1e-3);
    }
    if (replayMap.contains("calibrationAgeMs")) m_forceSession.calibrationAgeMs = qint64(replayMap.value("calibrationAgeMs").toDouble());
    if (replayMap.contains("maxCalibrationAgeMs")) m_forceSession.maxCalibrationAgeMs = qint64(replayMap.value("maxCalibrationAgeMs").toDouble());
    if (replayMap.contains("maxAgeMs")) m_forceSession.maxAgeMs = qint64(replayMap.value("maxAgeMs").toDouble());
    if (replayMap.contains("residualTolerance")) m_forceSession.residualTolerance = replayMap.value("residualTolerance").toDouble();
    if (replayMap.contains("expectedCompensated")) {
        m_forceSession.expectedCompensated.clear();
        for (const QVariant &v : replayMap.value("expectedCompensated").toList()) m_forceSession.expectedCompensated.push_back(v.toDouble());
    }
    const QVariantMap frameMap = replayMap.contains("frame") ? replayMap.value("frame").toMap() : replayMap;
    ForceSensorFrame frame;
    frame.connected = frameMap.value("connected").toBool();
    frame.valid = frameMap.value("valid").toBool();
    frame.timestampMs = qint64(frameMap.value("timestampMs").toDouble());
    frame.unit = frameMap.value("unit", "N/Nm").toString();
    readArray6(frameMap.value("wrench"), frame.wrench);
    ForceCalibration cal;
    const QVariantMap calMap = replayMap.value("calibration").toMap();
    if (!calMap.isEmpty()) {
        readArray6(calMap.value("zero"), cal.zero);
        readArray6(calMap.value("gravityBase"), cal.gravityBase);
        readArray9(calMap.value("toolToBaseRotation"), cal.toolToBaseRotation);
        cal.unit = calMap.value("unit", "N/Nm").toString();
    }
    const qint64 nowMs = qint64(replayMap.value("nowMs", double(frame.timestampMs) + 10.0).toDouble());
    const QString sessionTag = replayMap.value("sessionIdTag", m_forceSession.sessionId).toString();
    const bool applyCompensation = replayMap.value("applyCompensation", true).toBool();
    QVariantMap result = m_forceSession.ingest(frame, cal, nowMs, sessionTag, applyCompensation);
    result["sessionId"] = m_forceSession.sessionId;
    result["acceptedSamples"] = m_forceSession.acceptedSamples;
    result["compensationApplied"] = m_forceSession.compensationApplied;
    result["residuals"] = QVariantList{m_forceSession.lastResiduals[0], m_forceSession.lastResiduals[1], m_forceSession.lastResiduals[2],
                                        m_forceSession.lastResiduals[3], m_forceSession.lastResiduals[4], m_forceSession.lastResiduals[5]};
    m_forceStatus = result;
    setDriverStatus(result.value("available").toBool()
        ? QStringLiteral("力反馈可用且已补偿，各分量残差已核对。")
        : QStringLiteral("力反馈不可用：") + result.value("reason").toString());
    return result;
}
QVariantMap OfflineController::replayForceFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) {
        m_forceStatus = QVariantMap{{"accepted", false}, {"available", false}, {"permitRevoked", true}, {"reason", error}};
        setDriverStatus(QStringLiteral("力回放文件读取失败：") + error);
        return m_forceStatus;
    }
    return replayForceFrame(m);
}
QVariantMap OfflineController::disconnectForceSession()
{
    const QVariantMap r = m_forceSession.disconnect();
    m_forceStatus = r;
    setDriverStatus(QStringLiteral("力会话已断开：%1").arg(r.value("reason").toString()));
    return r;
}
QVariantMap OfflineController::beginSpindleSession(const QString &id, const QString &source)
{
    m_spindleSession.beginSession(id, source);
    m_spindleStatus = QVariantMap{{"connected", true}, {"sessionId", id}, {"source", source},
                                  {"commandAccepted", false}, {"requestedRpm", 0.0}, {"actualRpm", 0.0},
                                  {"contactBlocked", true}, {"reason", QStringLiteral("主轴会话已建立，尚未设定转速")}};
    setDriverStatus(QStringLiteral("主轴会话已建立（%1）。").arg(id));
    return m_spindleStatus;
}
QVariantMap OfflineController::requestSpindleSpeed(double rpm)
{
    if (m_spindleSession.sessionId.isEmpty()) beginSpindleSession("spindle-replay", "replay");
    const QVariantMap r = m_spindleSession.requestSpeed(rpm, m_spindleSession.sessionId);
    m_spindleStatus = r;
    m_spindleStatus["sessionId"] = m_spindleSession.sessionId;
    setDriverStatus(r.value("accepted").toBool()
        ? QStringLiteral("主轴转速命令已接受，设定与实测分离，接触仍阻断。")
        : QStringLiteral("主轴转速命令被拒绝：") + r.value("reason").toString());
    return r;
}
QVariantMap OfflineController::ingestSpindleFeedback(const QVariantMap &feedbackMap, double toleranceRpm)
{
    SpindleFeedback f;
    f.valid = feedbackMap.value("valid").toBool();
    f.actualRpm = feedbackMap.value("actualRpm").toDouble();
    f.timestampMs = qint64(feedbackMap.value("timestampMs").toDouble());
    f.nowMs = qint64(feedbackMap.value("nowMs").toDouble());
    f.maxAgeMs = qint64(feedbackMap.value("maxAgeMs", 100.0).toDouble());
    f.driveAlarm = feedbackMap.value("driveAlarm").toBool();
    f.unit = feedbackMap.value("unit", "rpm").toString();
    f.requestedRpm = m_spindleSession.requestedRpm;
    const QString sessionTag = feedbackMap.value("sessionIdTag", m_spindleSession.sessionId).toString();
    QVariantMap result = m_spindleSession.ingestFeedback(f, sessionTag, toleranceRpm);
    result["sessionId"] = m_spindleSession.sessionId;
    result["requestedRpm"] = m_spindleSession.requestedRpm;
    result["actualRpm"] = m_spindleSession.actualRpm;
    result["contactBlocked"] = m_spindleSession.contactBlocked;
    result["faultCode"] = m_spindleSession.faultCode;
    result["faultReason"] = m_spindleSession.faultReason;
    m_spindleStatus = result;
    setDriverStatus(result.value("contactEntryAllowed").toBool()
        ? QStringLiteral("主轴反馈新鲜且达到目标转速，可评估进入接触段。")
        : QStringLiteral("主轴接触阻断：") + result.value("reason").toString());
    return result;
}
QVariantMap OfflineController::replaySpindleFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) {
        m_spindleStatus = QVariantMap{{"accepted", false}, {"contactBlocked", true}, {"reason", error}};
        setDriverStatus(QStringLiteral("主轴回放文件读取失败：") + error);
        return m_spindleStatus;
    }
    if (m_spindleSession.sessionId.isEmpty()) beginSpindleSession("spindle-replay", "replay");
    if (m.contains("requestRpm")) requestSpindleSpeed(m.value("requestRpm").toDouble());
    const QVariantMap feedback = m.contains("feedback") ? m.value("feedback").toMap() : m;
    return ingestSpindleFeedback(feedback, m.value("toleranceRpm", 50.0).toDouble());
}
QVariantMap OfflineController::disconnectSpindleSession()
{
    const QVariantMap r = m_spindleSession.disconnect();
    m_spindleStatus = r;
    setDriverStatus(QStringLiteral("主轴会话已断开：%1").arg(r.value("faultReason").toString()));
    return r;
}

// ── V1.32 监督执行 ────────────────────────────────────────
QVariantMap OfflineController::startSupervisedExecution(const QVariantMap &requestMap)
{
    SupervisedStartRequest req;
    req.jobId = requestMap.value("jobId").toString();
    req.taskId = requestMap.value("taskId").toString();
    req.preflightDigest = requestMap.value("preflightDigest").toString();
    req.noncontactRecordDigest = requestMap.value("noncontactRecordDigest").toString();
    req.preflightValid = requestMap.value("preflightValid").toBool();
    req.noncontactRecordValid = requestMap.value("noncontactRecordValid").toBool();
    req.contactAuthorizationValid = requestMap.value("contactAuthorizationValid").toBool();
    req.contactAuthorizationId = requestMap.value("contactAuthorizationId").toString();
    req.forceFresh = requestMap.value("forceFresh").toBool();
    req.spindleReady = requestMap.value("spindleReady").toBool();
    req.demoMode = requestMap.value("demoMode").toBool();
    req.permitInputs = parsePermitInputs(requestMap.value("permitInputs").toMap());
    const SupervisedStartResult r = sanding_ui::startSupervisedExecution(req, m_supervised);
    m_supervisedLastResult = r.toVariant();
    m_recoveryDecision = QVariantMap{};
    m_supervisedStatus = r.ok ? QStringLiteral("监督执行已启动：启动条件、独立接触授权与唯一许可齐备（仅离线状态机，不下发设备）。")
                              : QStringLiteral("启动被拒绝：") + r.reasons.join(QStringLiteral("；"));
    emit supervisedChanged();
    return m_supervisedLastResult;
}
QVariantMap OfflineController::startSupervisedFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) {
        m_supervisedLastResult = QVariantMap{{"ok", false}, {"reasons", QStringList{error}}};
        setSupervisedStatus(QStringLiteral("启动请求文件读取失败：") + error);
        return m_supervisedLastResult;
    }
    return startSupervisedExecution(m);
}
QVariantMap OfflineController::applySupervisedFeedback(const QVariantMap &feedbackMap)
{
    JobOperationFeedback fb;
    fb.jobId = feedbackMap.value("jobId").toString();
    fb.operationId = feedbackMap.value("operationId").toString();
    fb.segmentIndex = feedbackMap.value("segmentIndex").toInt();
    fb.type = feedbackMap.value("type").toString();
    fb.hasCompletionEvidence = feedbackMap.value("hasCompletionEvidence").toBool();
    fb.processData = feedbackMap.value("processData").toString();
    const SupervisedFeedbackResult r = sanding_ui::applySupervisedFeedback(m_supervised, fb);
    m_supervisedLastResult = r.toVariant();
    m_supervisedStatus = r.advanced ? QStringLiteral("收到完成证据，已推进当前工艺段并记录确认段号。")
                                    : (r.accepted ? QStringLiteral("已接受当前操作，等待完成证据。")
                                                  : QStringLiteral("反馈未推进：") + r.reason);
    emit supervisedChanged();
    return m_supervisedLastResult;
}
QVariantMap OfflineController::superviseAnomaly(const QString &anomaly, const QVariantMap &forceDecision,
                                                const QVariantMap &spindle)
{
    ForceControlDecision fd;
    fd.ok = forceDecision.value("ok").toBool();
    fd.stopTriggered = forceDecision.value("stopTriggered").toBool();
    fd.locked = forceDecision.value("locked").toBool();
    fd.code = forceDecision.value("code").toString();
    fd.reason = forceDecision.value("reason").toString();
    SpindleCheckResult sp;
    sp.contactEntryAllowed = spindle.value("contactEntryAllowed").toBool();
    sp.code = spindle.value("code").toString();
    sp.reason = spindle.value("reason").toString();
    const SupervisedAnomalyResult r = handleSupervisedAnomaly(m_supervised, anomaly, fd, sp);
    m_supervisedLastResult = r.toVariant();
    m_supervisedStatus = r.reason;
    emit supervisedChanged();
    return m_supervisedLastResult;
}
QVariantMap OfflineController::confirmSupervisedStop()
{
    const SupervisedAnomalyResult r = sanding_ui::confirmSupervisedStop(m_supervised);
    m_supervisedLastResult = r.toVariant();
    m_supervisedStatus = r.reason;
    emit supervisedChanged();
    return m_supervisedLastResult;
}
QVariantMap OfflineController::saveSupervisedSnapshot(const QString &fileUrl)
{
    QString path;
    if (!localPath(fileUrl, path)) return QVariantMap{{"ok", false}, {"reason", QStringLiteral("请选择本地 JSON 文件")}};
    QString error;
    const bool ok = sanding_ui::saveSupervisedSnapshot(path, m_supervised, error);
    m_supervisedStatus = ok ? QStringLiteral("中断快照已原子保存，重开不会自动续跑。")
                            : QStringLiteral("中断快照保存失败：") + error;
    emit supervisedChanged();
    return QVariantMap{{"ok", ok}, {"reason", m_supervisedStatus}};
}
QVariantMap OfflineController::loadSupervisedSnapshot(const QString &fileUrl)
{
    QString path;
    if (!localPath(fileUrl, path)) return QVariantMap{{"ok", false}, {"reason", QStringLiteral("请选择本地 JSON 文件")}};
    QString error; SupervisedExecutionState loaded;
    const bool ok = sanding_ui::loadSupervisedSnapshot(path, loaded, error);
    if (ok) m_supervised = loaded;
    m_supervisedStatus = ok ? QStringLiteral("中断快照已重开：保持锁定，需核对设备、重新预检并取得新授权。")
                            : QStringLiteral("中断快照读取失败：") + error;
    emit supervisedChanged();
    return QVariantMap{{"ok", ok}, {"reason", m_supervisedStatus}, {"state", m_supervised.toVariant()}};
}
QVariantMap OfflineController::recoverSupervised(const QVariantMap &reportMap)
{
    DeviceRestartReport report;
    report.deviceReportedSegmentIndex = reportMap.value("deviceReportedSegmentIndex", -1).toInt();
    report.deviceState = reportMap.value("deviceState").toString();
    report.actualStateChecked = reportMap.value("actualStateChecked").toBool();
    report.workpieceVerified = reportMap.value("workpieceVerified").toBool();
    report.rePreflightPassed = reportMap.value("rePreflightPassed").toBool();
    report.rePreflightDigest = reportMap.value("rePreflightDigest").toString();
    report.newAuthorizationValid = reportMap.value("newAuthorizationValid").toBool();
    const RecoveryDecision r = recoverSupervisedExecution(m_supervised, report);
    m_recoveryDecision = r.toVariant();
    m_supervisedStatus = r.reason;
    emit supervisedChanged();
    return m_recoveryDecision;
}

// ── V1.33 质量报告 ────────────────────────────────────────
QVariantMap OfflineController::qualityState() const
{
    QVariantMap s = m_qualityState;
    s["rescanMatched"] = m_quality.rescanMatched;
    s["mismatchReasons"] = m_quality.mismatchReasons;
    s["reopenError"] = m_quality.lastReopenError;
    s["hardwareValidated"] = false;
    return s;
}
QVariantList OfflineController::qualityHistory() const
{
    return m_quality.lastQuery;
}
QVariantMap OfflineController::associateRescan(const QVariantMap &rescanMap, const QVariantMap &deviationMap)
{
    const RescanMatchRequest req = parseRescan(rescanMap);
    const DeviationMapResult map = buildDeviationMap(parseDeviationRequest(deviationMap));
    m_qualityState = m_quality.associateRescan(req, map);
    const bool matched = m_quality.rescanMatched;
    m_qualityStatus = matched ? QStringLiteral("复扫关联通过，偏差图与未知区单列已显示（不虚报尺寸/粗糙度）。")
                              : QStringLiteral("复扫失配，禁止判为合格：") + m_quality.mismatchReasons.join(QStringLiteral("；"));
    emit qualityChanged();
    return m_qualityState;
}
QVariantMap OfflineController::associateRescanFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) {
        m_qualityStatus = QStringLiteral("复扫数据文件读取失败：") + error;
        emit qualityChanged();
        return QVariantMap{{"ok", false}, {"reason", m_qualityStatus}};
    }
    return associateRescan(m.value("rescan").toMap(), m.value("deviation").toMap());
}
QVariantMap OfflineController::openQualityReportFile(const QString &fileUrl, const QString &workpieceId, const QString &date)
{
    QString path;
    if (!localPath(fileUrl, path)) {
        m_quality.lastReopenError = QStringLiteral("请选择本地报告文件");
        setQualityStatus(m_quality.lastReopenError);
        return QVariantMap{{"ok", false}, {"reason", m_quality.lastReopenError}};
    }
    InspectionReportEntry entry;
    if (!m_quality.reopenReport(path, entry)) {
        setQualityStatus(QStringLiteral("报告重开失败：") + m_quality.lastReopenError);
        return QVariantMap{{"ok", false}, {"reason", m_qualityStatus}};
    }
    if (!workpieceId.trimmed().isEmpty()) entry.workpieceId = workpieceId;
    if (!date.trimmed().isEmpty()) entry.date = date;
    m_quality.history.push_back(entry);
    m_qualityState = entry.record.toVariant();
    setQualityStatus(QStringLiteral("报告已重开：工具、配方、标定、轨迹、报警与实测数据可核对。"));
    return QVariantMap{{"ok", true}, {"record", entry.record.toVariant()}, {"reason", m_qualityStatus}};
}
QVariantMap OfflineController::queryQualityHistory(const QString &workpieceId, const QString &dateFrom,
                                                   const QString &dateTo, bool includeUnknownDate)
{
    InspectionHistoryQuery q;
    q.workpieceId = workpieceId;
    q.dateFrom = dateFrom;
    q.dateTo = dateTo;
    q.includeUnknownDate = includeUnknownDate;
    const QVariantMap r = m_quality.queryHistory(q);
    m_qualityStatus = QStringLiteral("按工件/日期查询到 %1 份报告。").arg(r.value("count").toInt());
    emit qualityChanged();
    return r;
}
QVariantMap OfflineController::createReworkDraft(const QVariantMap &suggestionMap, const QString &operatorName,
                                                 const QString &originalReportDigest)
{
    ReworkSuggestion s;
    s.suggestionId = suggestionMap.value("suggestionId").toString();
    s.sourceTaskId = suggestionMap.value("sourceTaskId").toString();
    s.sourceReportDigest = suggestionMap.value("sourceReportDigest").toString();
    s.remainingMarginMm = suggestionMap.value("remainingMarginMm").toDouble();
    s.minMarginMm = suggestionMap.value("minMarginMm").toDouble();
    s.maxMarginMm = suggestionMap.value("maxMarginMm").toDouble();
    s.reviewEligible = suggestionMap.value("reviewEligible").toBool();
    m_reworkDraft = m_quality.createReworkDraft(s, operatorName, originalReportDigest);
    m_qualityStatus = m_reworkDraft.value("ok").toBool()
        ? QStringLiteral("返修草稿已生成：保留原报告及关联编号，需重新确认目标与预检，不自动执行。")
        : QStringLiteral("返修草稿被拒绝：") + m_reworkDraft.value("reason").toString();
    emit qualityChanged();
    return m_reworkDraft;
}
QVariantMap OfflineController::createReworkDraftFile(const QString &fileUrl, const QString &operatorName,
                                                     const QString &originalReportDigest)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) {
        m_qualityStatus = QStringLiteral("返修建议文件读取失败：") + error;
        emit qualityChanged();
        return QVariantMap{{"ok", false}, {"reason", m_qualityStatus}};
    }
    return createReworkDraft(m.contains("suggestion") ? m.value("suggestion").toMap() : m, operatorName, originalReportDigest);
}

// ── V1.34 系统验收 ────────────────────────────────────────
QVariantMap OfflineController::evaluateFeatureLineMetrics(const QVariantMap &metricsMap)
{
    FeatureLineAcceptanceMetrics m;
    m.featureType = metricsMap.value("featureType").toString();
    m.labelsComplete = metricsMap.value("labelsComplete").toBool();
    m.overlapsTuningBatch = metricsMap.value("overlapsTuningBatch").toBool();
    m.truePositive = metricsMap.value("truePositive").toInt();
    m.falsePositive = metricsMap.value("falsePositive").toInt();
    m.falseNegative = metricsMap.value("falseNegative").toInt();
    m.meanDistanceMm = metricsMap.value("meanDistanceMm").toDouble();
    m.continuity = metricsMap.value("continuity").toDouble();
    m.meanCorrectionMm = metricsMap.value("meanCorrectionMm").toDouble();
    const FeatureLineAcceptanceResult r = evaluateFeatureLineAcceptance(m);
    m_acceptanceState["featureLine"] = r.toVariant();
    m_acceptanceStatus = r.acceptable ? QStringLiteral("合模线/毛刺线样本指标可验收。")
                                      : QStringLiteral("样本指标不可验收：") + r.blockers.join(QStringLiteral("、"));
    emit acceptanceChanged();
    return r.toVariant();
}
QVariantMap OfflineController::evaluateFeatureLineFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) return QVariantMap{{"ok", false}, {"blockers", QStringList{error}}};
    return evaluateFeatureLineMetrics(m.contains("metrics") ? m.value("metrics").toMap() : m);
}
QVariantMap OfflineController::evaluateTargetPerformance(const QVariantMap &inputMap)
{
    TargetPerformanceInput in;
    in.frozenPointCount = inputMap.value("frozenPointCount").toInt();
    in.loadProfile = inputMap.value("loadProfile").toString();
    in.measurementDurationSec = inputMap.value("measurementDurationSec").toDouble();
    in.approvedDurationSec = inputMap.value("approvedDurationSec").toDouble();
    in.measuredPeakMemoryMb = inputMap.value("measuredPeakMemoryMb").toDouble();
    in.maxPeakMemoryMb = inputMap.value("maxPeakMemoryMb").toDouble();
    in.measuredUiLatencyMs = inputMap.value("measuredUiLatencyMs").toDouble();
    in.maxUiLatencyMs = inputMap.value("maxUiLatencyMs").toDouble();
    in.replyP95Ms = inputMap.value("replyP95Ms").toDouble();
    in.replyP99Ms = inputMap.value("replyP99Ms").toDouble();
    in.replyMaxMs = inputMap.value("replyMaxMs").toDouble();
    in.maxReplyP95Ms = inputMap.value("maxReplyP95Ms").toDouble();
    in.maxReplyP99Ms = inputMap.value("maxReplyP99Ms").toDouble();
    in.maxReplyMaxMs = inputMap.value("maxReplyMaxMs").toDouble();
    in.dropRatio = inputMap.value("dropRatio").toDouble();
    in.maxDropRatio = inputMap.value("maxDropRatio").toDouble();
    const TargetPerformanceResult r = sanding_ui::evaluateTargetPerformance(in);
    m_acceptanceState["performance"] = r.toVariant();
    m_acceptanceStatus = r.passed ? QStringLiteral("目标机性能与批准阈值逐项对照通过。")
                                  : QStringLiteral("目标机性能不通过：") + r.blockers.join(QStringLiteral("；"));
    emit acceptanceChanged();
    return r.toVariant();
}
QVariantMap OfflineController::evaluateTargetPerformanceFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) return QVariantMap{{"ok", false}, {"blockers", QStringList{error}}};
    return evaluateTargetPerformance(m.contains("input") ? m.value("input").toMap() : m);
}
QVariantMap OfflineController::evaluateStagedAcceptance(const QVariantMap &evidenceMap)
{
    StagedAcceptanceEvidence e;
    e.softwarePassed = evidenceMap.value("softwarePassed").toBool();
    e.readOnlyRecordPresent = evidenceMap.value("readOnlyRecordPresent").toBool();
    e.noncontactRecordPresent = evidenceMap.value("noncontactRecordPresent").toBool();
    e.contactRecordPresent = evidenceMap.value("contactRecordPresent").toBool();
    e.contactCurrentAuthorization = evidenceMap.value("contactCurrentAuthorization").toBool();
    e.metrologySampleIndependent = evidenceMap.value("metrologySampleIndependent").toBool();
    e.metrologyRecordPresent = evidenceMap.value("metrologyRecordPresent").toBool();
    const StagedAcceptanceResult r = sanding_ui::evaluateStagedAcceptance(e);
    m_acceptanceState["stages"] = r.toVariant();
    m_acceptanceStatus = QStringLiteral("分级验收矩阵已更新：接触=%1，质量=%2，现场试验仍需当次授权。")
        .arg(r.contactVerified ? QStringLiteral("已验收") : QStringLiteral("未验收"),
             r.qualityVerified ? QStringLiteral("已验收") : QStringLiteral("未验收"));
    emit acceptanceChanged();
    return r.toVariant();
}
QVariantMap OfflineController::evaluateStagedAcceptanceFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) return QVariantMap{{"ok", false}, {"blockers", QStringList{error}}};
    return evaluateStagedAcceptance(m.contains("evidence") ? m.value("evidence").toMap() : m);
}
QVariantMap OfflineController::reviewReleaseScope(const QVariantMap &currentMap, const QVariantList &signedRecords,
                                                  const QStringList &requestedCapabilities)
{
    ReleaseScopeVersions current;
    current.engineeringVersion = currentMap.value("engineeringVersion").toString();
    current.deviceVersion = currentMap.value("deviceVersion").toString();
    current.toolVersion = currentMap.value("toolVersion").toString();
    std::vector<SignedReleaseRecord> records;
    for (const QVariant &v : signedRecords) {
        const QVariantMap m = v.toMap();
        SignedReleaseRecord rec;
        rec.recordId = m.value("recordId").toString();
        const QVariantMap versions = m.value("versions").toMap();
        rec.versions.engineeringVersion = versions.value("engineeringVersion").toString();
        rec.versions.deviceVersion = versions.value("deviceVersion").toString();
        rec.versions.toolVersion = versions.value("toolVersion").toString();
        rec.capabilities = m.value("capabilities").toStringList();
        records.push_back(rec);
    }
    const ReleaseScopeReview r = sanding_ui::reviewReleaseScope(current, records, requestedCapabilities);
    m_acceptanceState["release"] = r.toVariant();
    m_acceptanceStatus = r.publishAllowed ? QStringLiteral("发布范围审查通过：所有请求能力均有有效签署。")
                                          : QStringLiteral("发布范围被阻断：") + r.blockedCapabilities.join(QStringLiteral("、"));
    emit acceptanceChanged();
    return r.toVariant();
}
QVariantMap OfflineController::reviewReleaseScopeFile(const QString &fileUrl)
{
    QVariantMap m; QString error;
    if (!readJsonFile(fileUrl, m, error)) return QVariantMap{{"publishAllowed", false}, {"reason", error}};
    return reviewReleaseScope(m.value("current").toMap(), m.value("signedRecords").toList(),
                              m.value("requestedCapabilities").toStringList());
}

} // namespace sanding_ui
