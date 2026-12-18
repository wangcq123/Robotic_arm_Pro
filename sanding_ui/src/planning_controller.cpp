/**
 * @file planning_controller.cpp
 * @brief 规划控制器 — 工艺参数配置与轨迹生成。
 */
#include "sanding_ui/planning_controller.h"
#include "sanding_ui/perception_controller.h"
#include "sanding_ui/camera_controller.h"
#include "sanding_ui/config_loader.h"

#include <QDateTime>
#include <QDebug>
#include <QRegularExpression>
#include <QUrl>
#include <QSettings>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QUuid>
#include <QVariantList>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <unordered_set>

#include <cmath>
#include <limits>

namespace sanding_ui {

namespace {
using PathVec3 = std::array<double, 3>;
bool pathFinite3(const PathVec3 &p) {
    return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
}
PathVec3 pathAdd(const PathVec3 &a, const PathVec3 &b) {
    return {{a[0] + b[0], a[1] + b[1], a[2] + b[2]}};
}
PathVec3 pathSub(const PathVec3 &a, const PathVec3 &b) {
    return {{a[0] - b[0], a[1] - b[1], a[2] - b[2]}};
}
PathVec3 pathMul(const PathVec3 &a, double s) {
    return {{a[0] * s, a[1] * s, a[2] * s}};
}
} // namespace

QString PlanningController::toolName(SelectionTool tool) {
    switch (tool) {
    case SelectionTool::Browse: return QStringLiteral("browse");
    case SelectionTool::Roi: return QStringLiteral("roi");
    case SelectionTool::FaceRect: return QStringLiteral("faceRect");
    case SelectionTool::FacePolygon: return QStringLiteral("facePolygon");
    case SelectionTool::FaceSeed: return QStringLiteral("faceSeed");
    case SelectionTool::LineManual: return QStringLiteral("line");
    }
    return QStringLiteral("browse");
}

bool PlanningController::toolFromName(const QString &name, SelectionTool &tool) {
    if (name == QStringLiteral("browse")) { tool = SelectionTool::Browse; return true; }
    if (name == QStringLiteral("roi")) { tool = SelectionTool::Roi; return true; }
    if (name == QStringLiteral("faceRect")) { tool = SelectionTool::FaceRect; return true; }
    if (name == QStringLiteral("facePolygon")) { tool = SelectionTool::FacePolygon; return true; }
    if (name == QStringLiteral("faceSeed")) { tool = SelectionTool::FaceSeed; return true; }
    if (name == QStringLiteral("line")) { tool = SelectionTool::LineManual; return true; }
    return false;
}

QString PlanningController::selectionTool() const { return toolName(m_tool); }

QVariantMap PlanningController::selectionBounds() const {
    return {{QStringLiteral("min"), QVariantList{m_faceMin[0], m_faceMin[1], m_faceMin[2]}},
            {QStringLiteral("max"), QVariantList{m_faceMax[0], m_faceMax[1], m_faceMax[2]}},
            {QStringLiteral("count"), m_facePointCount}};
}

QVariantList PlanningController::polygonPoints() const {
    QVariantList list;
    list.reserve(int(m_polygonPoints.size()));
    for (const auto &point : m_polygonPoints) list.push_back(QVariantList{point.x(), point.y()});
    return list;
}

QVariantList PlanningController::linePoints() const {
    QVariantList list;
    list.reserve(int(m_linePoints.size()));
    for (const auto &point : m_linePoints)
        list.push_back(QVariantList{point[0], point[1], point[2]});
    return list;
}

int PlanningController::targetIndex(const QString &id) const {
    for (size_t i = 0; i < m_targets.size(); ++i)
        if (m_targets[i].id == id) return int(i);
    return -1;
}

QVariantList PlanningController::targets() const {
    QVariantList list;
    list.reserve(int(m_targets.size()));
    for (const auto &target : m_targets) {
        QString missing;
        const bool line = target.kind == GrindingTargetKind::Line;
        const bool attributesReady = !line || !lineTargetMissingAttributes(target, missing);
        const QString issues = targetIssue(target);
        QString state = grindingTargetStateName(target.state);
        bool confirmed = false;
        if (m_confirmedBundle) {
            for (const auto &item : m_confirmedBundle->targets) {
                if (item.id == target.id && item.state == GrindingTargetState::Confirmed) {
                    confirmed = true;
                    break;
                }
            }
        }
        if (confirmed) state = grindingTargetStateName(GrindingTargetState::Confirmed);
        QVariantMap item{{QStringLiteral("id"), target.id},
                         {QStringLiteral("name"), target.name},
                         {QStringLiteral("kind"), grindingTargetKindName(target.kind)},
                         {QStringLiteral("state"), state},
                         {QStringLiteral("confirmed"), confirmed},
                         {QStringLiteral("enabled"), target.enabled},
                         {QStringLiteral("order"), target.order},
                         {QStringLiteral("source"), target.source},
                         {QStringLiteral("candidateId"), target.candidateId},
                         {QStringLiteral("selectionMode"), target.selectionMode},
                         {QStringLiteral("pointCount"), int(target.pointIndices.size())},
                         {QStringLiteral("controlPointCount"), int(target.controlPoints.size())},
                         {QStringLiteral("samplePointCount"), int(target.sampledPoints.size())},
                         {QStringLiteral("lengthMm"), target.lengthMm},
                         {QStringLiteral("areaMm2"), target.areaMm2},
                         {QStringLiteral("areaMethod"), target.areaMethod},
                         {QStringLiteral("boundaryCount"), target.quality.boundaryCount},
                         {QStringLiteral("widthMm"), target.widthMm},
                         {QStringLiteral("offsetMm"), target.offsetMm},
                         {QStringLiteral("passes"), target.passes},
                         {QStringLiteral("belongsToFaceId"), target.belongsToFaceId},
                         {QStringLiteral("belongsToFaceName"), faceTargetName(target.belongsToFaceId)},
                         {QStringLiteral("directionReversed"), target.reversed},
                         {QStringLiteral("normalSideX"), target.normalSide[0]},
                         {QStringLiteral("normalSideY"), target.normalSide[1]},
                         {QStringLiteral("normalSideZ"), target.normalSide[2]},
                         {QStringLiteral("bandChecked"), target.bandChecked},
                         {QStringLiteral("bandPassed"), target.bandPassed},
                         {QStringLiteral("bandMessage"), target.bandMessage},
                         {QStringLiteral("bandUnsupportedSamples"), target.bandUnsupportedSamples},
                         {QStringLiteral("attributesReady"), attributesReady},
                         {QStringLiteral("issues"), issues},
                         {QStringLiteral("qualityChecked"), target.quality.checked},
                         {QStringLiteral("qualityPassed"), target.quality.passed},
                         {QStringLiteral("qualityMessage"), target.quality.message},
                         {QStringLiteral("ruleId"), target.quality.ruleId},
                         {QStringLiteral("ruleType"), target.quality.ruleType}};
        list.push_back(item);
    }
    return list;
}

QVariantMap PlanningController::selectedTarget() const {
    const int index = targetIndex(m_selectedTargetId);
    if (index < 0) return {};
    return targets().at(index).toMap();
}

void PlanningController::renumberTargets() {
    for (size_t i = 0; i < m_targets.size(); ++i) m_targets[i].order = int(i);
}

void PlanningController::pushTargetHistory() {
    if (m_undo.size() >= 50) m_undo.erase(m_undo.begin());
    m_undo.push_back(m_targets);
    m_redo.clear();
    // 任何目标编辑（几何/工艺/规则/启停/顺序）撤销已确认批次并更新选择版本。
    invalidateTargetConfirmation(QStringLiteral("目标已编辑"));
    ++m_selectionRevision;
}

GeometryContext PlanningController::buildGeometryContext(const BackendPointCloud &cloud) const {
    GeometryContext context;
    context.geometryDigest = pointCloudDigest(cloud);
    context.sourceFrame = QStringLiteral("source");
    context.sourceUnit = QStringLiteral("mm");
    context.algorithmVersion = QStringLiteral("grinding-target-v1");
    if (m_camera) context.inputRevision = m_camera->pointCloudRevision();
    if (m_perception) {
        const QVariantMap report = m_perception->qualityReport();
        const QVariantMap parameters = m_perception->inspectionParameters();
        context.parametersRevision = report.value(QStringLiteral("parametersRevision")).toULongLong();
        context.calibrationRevision = report.value(QStringLiteral("calibrationRevision")).toULongLong();
        context.geometryRevision = report.value(QStringLiteral("revision")).toULongLong();
        const QString frame = parameters.value(QStringLiteral("sourceFrame")).toString();
        if (!frame.isEmpty()) context.sourceFrame = frame;
        const QString unit = report.value(QStringLiteral("unit")).toString();
        if (!unit.isEmpty()) context.sourceUnit = unit;
        const QStringList keys{QStringLiteral("poseX"), QStringLiteral("poseY"), QStringLiteral("poseZ"),
                               QStringLiteral("poseA"), QStringLiteral("poseB"), QStringLiteral("poseC")};
        for (int i = 0; i < 6; ++i) context.pose[size_t(i)] = parameters.value(keys[i]).toDouble();
    }
    if (m_perception) context.taskId = m_perception->taskId();
    else if (m_input) context.taskId = m_input->taskId;
    return context;
}

void PlanningController::markTargetsStale(const QString &reason) {
    invalidateFeatureRecognition(reason.isEmpty() ? QStringLiteral("点云或处理版本已变化，旧候选已清除")
                                                  : reason + QStringLiteral("，旧候选已清除"));
    if (m_targets.empty()) return;
    invalidateTargetConfirmation(reason.isEmpty() ? QStringLiteral("点云或处理版本已变化")
                                                  : reason);
    bool changed = false;
    for (auto &target : m_targets) {
        if (target.state == GrindingTargetState::Stale) continue;
        target.state = GrindingTargetState::Stale;
        if (target.kind == GrindingTargetKind::Line) {
            // 点云/处理版本变化后带宽结论不再对应当前数据。
            invalidateLineBand(target);
        }
        changed = true;
    }
    if (changed) {
        m_hint = reason.isEmpty() ? QStringLiteral("点云或处理版本已变化，已有目标标记为待更新")
                                  : reason + QStringLiteral("，已有目标标记为待更新");
        emit targetsChanged();
        emit selectionChanged();
    }
}

bool PlanningController::commitFaceDraftAsTargets() {
    if (!m_faceDraftCloud || m_faceComponents.empty()) {
        emit selectionError(QStringLiteral("TARGET_DRAFT_EMPTY"), QStringLiteral("没有可提交的选面草稿或连通面尚未分离完成"));
        return false;
    }
    const GeometryContext context = buildGeometryContext(*m_faceDraftCloud);
    QString error;
    if (!context.validate(error)) {
        emit selectionError(QStringLiteral("TARGET_CONTEXT_INVALID"), error);
        return false;
    }
    std::vector<GrindingTarget> created;
    for (const auto &component : m_faceComponents) {
        if (m_targets.size() + created.size() >= size_t(kMaxTargetCount)) break;
        if (component.pointIndices.empty()) continue;
        GrindingTarget target;
        target.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        target.name = QStringLiteral("打磨面 %1").arg(int(m_targets.size() + created.size()) + 1);
        target.kind = GrindingTargetKind::Face;
        target.state = GrindingTargetState::Draft;
        target.enabled = true;
        target.order = int(m_targets.size() + created.size());
        target.context = context;
        target.selectionMode = m_faceSelectionMode;
        target.source = QStringLiteral("manual");
        target.pointIndices = component.pointIndices;
        target.normalSide = {{0, 0, 1}};
        target.areaMm2 = component.areaValid ? component.areaMm2 : -1.0;
        target.areaMethod = component.areaValid ? component.areaMethod : QStringLiteral("unavailable_curved");
        target.quality.areaMm2 = target.areaMm2;
        target.quality.boundaryCount = component.boundaryCount;
        target.quality.message = component.areaValid
            ? QStringLiteral("面积估计 %1 mm²（平面网格投影）").arg(component.areaMm2, 0, 'f', 1)
            : QStringLiteral("面积待计算：%1").arg(component.areaResidualMm > 0.0
                ? QStringLiteral("平面残差 %1 mm").arg(component.areaResidualMm, 0, 'f', 2)
                : QStringLiteral("无平面参考"));
        // 在当前显式质量规则下评估局部质量；不切换规则或放宽阈值。
        evaluateTargetLocalQuality(target);
        refreshTargetState(target);
        if (!target.validate(error)) {
            emit selectionError(QStringLiteral("TARGET_INVALID"), error);
            return false;
        }
        created.push_back(std::move(target));
    }
    if (created.empty()) {
        emit selectionError(QStringLiteral("TARGET_DRAFT_EMPTY"), QStringLiteral("连通面没有有效支持点"));
        return false;
    }
    pushTargetHistory();
    for (auto &target : created) m_targets.push_back(std::move(target));
    renumberTargets();
    m_selectedTargetId = m_targets[size_t(m_targets.size() - created.size())].id;
    m_facePointIndices.clear();
    m_faceComponents.clear();
    m_faceComponentSummary.clear();
    m_facePointCount = 0;
    m_faceDraftCloud.reset();
    m_hint = QStringLiteral("已添加 %1 个打磨面目标；启用的有效目标才可交接").arg(created.size());
    emit targetsChanged();
    emit selectionChanged();
    return true;
}

bool PlanningController::commitLineDraftAsTarget() {
    if (m_linePoints.size() < (m_lineClosed ? 3u : 2u)) {
        emit selectionError(QStringLiteral("TARGET_LINE_SHORT"), QStringLiteral("手动线控制点数量不足"));
        return false;
    }
    if (!m_lineFit) {
        emit selectionError(QStringLiteral("TARGET_LINE_UNVALIDATED"),
                            QStringLiteral("请先点击“完成”执行整段贴面校验"));
        return false;
    }
    const auto cloud = m_lineDraftCloud ? m_lineDraftCloud
                                        : (m_camera ? m_camera->pointCloudForFrame(m_camera->pointCloudFrameId())
                                                    : std::shared_ptr<const BackendPointCloud>());
    if (!cloud) {
        emit selectionError(QStringLiteral("TARGET_CONTEXT_INVALID"), QStringLiteral("线草稿缺少当前点云，请重新选择"));
        return false;
    }
    const GeometryContext context = buildGeometryContext(*cloud);
    QString error;
    if (!context.validate(error)) {
        emit selectionError(QStringLiteral("TARGET_CONTEXT_INVALID"), error);
        return false;
    }
    GrindingTarget target;
    target.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    target.name = QStringLiteral("打磨线 %1").arg(m_targets.size() + 1);
    target.kind = GrindingTargetKind::Line;
    target.state = m_lineFit->ok ? GrindingTargetState::Draft : GrindingTargetState::Invalid;
    target.enabled = true;
    target.order = int(m_targets.size());
    target.context = context;
    target.selectionMode = m_lineDraftAuto ? QStringLiteral("auto") : QStringLiteral("manual");
    target.source = m_lineDraftAuto ? QStringLiteral("auto") : QStringLiteral("manual");
    target.candidateId = m_lineDraftAuto ? m_lineDraftCandidateId : QString();
    target.controlPoints = m_linePoints;
    target.sampledPoints = m_lineFit->samplePoints;
    target.closed = m_lineClosed;
    target.widthMm = -1.0;
    target.normalSide = {{0, 0, 1}};
    target.lengthMm = m_lineFit->lengthMm;
    target.quality.checked = true;
    target.quality.passed = m_lineFit->ok;
    target.quality.lengthMm = m_lineFit->lengthMm;
    target.quality.message = m_lineFit->ok ? QStringLiteral("整段贴面校验通过") : m_lineFit->error;
    evaluateTargetLocalQuality(target);
    refreshLineTargetState(target);
    if (!target.validate(error)) {
        emit selectionError(QStringLiteral("TARGET_INVALID"), error);
        return false;
    }
    pushTargetHistory();
    m_targets.push_back(std::move(target));
    renumberTargets();
    m_selectedTargetId = m_targets.back().id;
    const bool valid = m_lineFit->ok;
    m_linePoints.clear();
    m_linePointIndices.clear();
    m_selectedLinePoint = -1;
    m_lineClosed = false;
    m_lineDraftAuto = false;
    m_lineDraftCandidateId.clear();
    invalidateLineFit();
    m_hint = valid ? (target.source == QStringLiteral("auto")
                          ? QStringLiteral("已添加自动候选打磨线目标（保留自动来源；宽度待配置）")
                          : QStringLiteral("已添加手动打磨线目标（贴面校验通过，宽度待配置）"))
                   : QStringLiteral("已添加打磨线目标，但整段校验未通过，不能交接");
    emit targetsChanged();
    emit selectionChanged();
    return true;
}

void PlanningController::selectTarget(const QString &id) {
    if (!id.isEmpty() && targetIndex(id) < 0) return;
    m_selectedTargetId = id;
    emit targetsChanged();
}

bool PlanningController::renameTarget(const QString &id, const QString &name) {
    const int index = targetIndex(id);
    const QString trimmed = name.trimmed();
    if (index < 0 || trimmed.isEmpty() || trimmed.size() > 128) {
        emit selectionError(QStringLiteral("TARGET_RENAME_INVALID"), QStringLiteral("目标名称不能为空且不超过 128 字符"));
        return false;
    }
    pushTargetHistory();
    m_targets[size_t(index)].name = trimmed;
    m_hint = QStringLiteral("已重命名目标");
    emit targetsChanged();
    return true;
}

bool PlanningController::setTargetEnabled(const QString &id, bool enabled) {
    const int index = targetIndex(id);
    if (index < 0) return false;
    if (m_targets[size_t(index)].enabled == enabled) return true;
    pushTargetHistory();
    m_targets[size_t(index)].enabled = enabled;
    m_hint = enabled ? QStringLiteral("目标已启用") : QStringLiteral("目标已禁用；禁用目标不参与交接");
    emit targetsChanged();
    return true;
}

bool PlanningController::setTargetLineWidth(const QString &id, double widthMm) {
    const int index = targetIndex(id);
    if (index < 0) return false;
    GrindingTarget &target = m_targets[size_t(index)];
    if (target.kind != GrindingTargetKind::Line) {
        emit selectionError(QStringLiteral("TARGET_NOT_LINE"), QStringLiteral("线工艺属性仅适用于打磨线目标"));
        return false;
    }
    if (!std::isfinite(widthMm) || widthMm < m_lineWidthMinMm || widthMm > m_lineWidthMaxMm) {
        emit selectionError(QStringLiteral("TARGET_LINE_WIDTH_RANGE"),
                            QStringLiteral("线宽需在 %1–%2 mm 范围内")
                                .arg(m_lineWidthMinMm, 0, 'f', 2).arg(m_lineWidthMaxMm, 0, 'f', 2));
        return false;
    }
    if (std::abs(target.widthMm - widthMm) < 1e-9) return true;
    pushTargetHistory();
    target.widthMm = widthMm;
    // 线宽决定带宽，旧校验结果不再对应当前带宽。
    invalidateLineBand(target);
    refreshLineTargetState(target);
    m_hint = QStringLiteral("已设置线宽 %1 mm，请重新校验带宽").arg(widthMm, 0, 'f', 2);
    emit targetsChanged();
    emit selectionChanged();
    return true;
}

bool PlanningController::setTargetLineOffset(const QString &id, double offsetMm) {
    const int index = targetIndex(id);
    if (index < 0) return false;
    GrindingTarget &target = m_targets[size_t(index)];
    if (target.kind != GrindingTargetKind::Line) {
        emit selectionError(QStringLiteral("TARGET_NOT_LINE"), QStringLiteral("线工艺属性仅适用于打磨线目标"));
        return false;
    }
    if (!std::isfinite(offsetMm) || std::abs(offsetMm) > kMaxLineOffsetMm) {
        emit selectionError(QStringLiteral("TARGET_LINE_OFFSET_RANGE"),
                            QStringLiteral("法向偏置需在 ±%1 mm 范围内").arg(kMaxLineOffsetMm, 0, 'f', 1));
        return false;
    }
    if (std::abs(target.offsetMm - offsetMm) < 1e-9) return true;
    pushTargetHistory();
    target.offsetMm = offsetMm;
    refreshLineTargetState(target);
    m_hint = QStringLiteral("已设置线法向偏置 %1 mm").arg(offsetMm, 0, 'f', 2);
    emit targetsChanged();
    emit selectionChanged();
    return true;
}

bool PlanningController::setTargetLinePasses(const QString &id, int passes) {
    const int index = targetIndex(id);
    if (index < 0) return false;
    GrindingTarget &target = m_targets[size_t(index)];
    if (target.kind != GrindingTargetKind::Line) {
        emit selectionError(QStringLiteral("TARGET_NOT_LINE"), QStringLiteral("线工艺属性仅适用于打磨线目标"));
        return false;
    }
    if (passes < 1 || passes > kMaxLinePasses) {
        emit selectionError(QStringLiteral("TARGET_LINE_PASSES_RANGE"),
                            QStringLiteral("打磨道数需在 1–%1 之间").arg(kMaxLinePasses));
        return false;
    }
    if (target.passes == passes) return true;
    pushTargetHistory();
    target.passes = passes;
    refreshLineTargetState(target);
    m_hint = QStringLiteral("已设置打磨道数 %1").arg(passes);
    emit targetsChanged();
    emit selectionChanged();
    return true;
}

bool PlanningController::setTargetBelongsToFace(const QString &id, const QString &faceId) {
    const int index = targetIndex(id);
    if (index < 0) return false;
    GrindingTarget &target = m_targets[size_t(index)];
    if (target.kind != GrindingTargetKind::Line) {
        emit selectionError(QStringLiteral("TARGET_NOT_LINE"), QStringLiteral("所属面仅适用于打磨线目标"));
        return false;
    }
    const QString trimmed = faceId.trimmed();
    if (!trimmed.isEmpty()) {
        const int faceIndex = targetIndex(trimmed);
        if (faceIndex < 0 || m_targets[size_t(faceIndex)].kind != GrindingTargetKind::Face) {
            emit selectionError(QStringLiteral("TARGET_FACE_INVALID"), QStringLiteral("所属面必须是已存在的面目标"));
            return false;
        }
        if (trimmed == id) {
            emit selectionError(QStringLiteral("TARGET_FACE_INVALID"), QStringLiteral("线目标不能以自身作为所属面"));
            return false;
        }
    }
    if (target.belongsToFaceId == trimmed) return true;
    pushTargetHistory();
    target.belongsToFaceId = trimmed;
    // 所属面变化会改变带宽有效范围，旧带宽结果失效。
    invalidateLineBand(target);
    refreshLineTargetState(target);
    m_hint = trimmed.isEmpty() ? QStringLiteral("已解除所属面绑定")
                               : QStringLiteral("已绑定所属面：%1").arg(faceTargetName(trimmed));
    emit targetsChanged();
    emit selectionChanged();
    return true;
}

bool PlanningController::setTargetNormalSide(const QString &id, double x, double y, double z) {
    const int index = targetIndex(id);
    if (index < 0) return false;
    GrindingTarget &target = m_targets[size_t(index)];
    if (target.kind != GrindingTargetKind::Line) {
        emit selectionError(QStringLiteral("TARGET_NOT_LINE"), QStringLiteral("法向侧别仅适用于打磨线目标"));
        return false;
    }
    const double length = std::sqrt(x * x + y * y + z * z);
    if (!std::isfinite(length) || length < 1e-9) {
        emit selectionError(QStringLiteral("TARGET_NORMAL_INVALID"), QStringLiteral("法向侧别不能为零向量"));
        return false;
    }
    const std::array<double, 3> side{{x / length, y / length, z / length}};
    if (std::abs(target.normalSide[0] - side[0]) < 1e-9 &&
        std::abs(target.normalSide[1] - side[1]) < 1e-9 &&
        std::abs(target.normalSide[2] - side[2]) < 1e-9)
        return true;
    pushTargetHistory();
    target.normalSide = side;
    invalidateLineBand(target);
    refreshLineTargetState(target);
    m_hint = QStringLiteral("已设置法向侧别 (%1, %2, %3)")
                 .arg(side[0], 0, 'f', 2).arg(side[1], 0, 'f', 2).arg(side[2], 0, 'f', 2);
    emit targetsChanged();
    emit selectionChanged();
    return true;
}

bool PlanningController::setTargetDirectionReversed(const QString &id, bool reversed) {
    const int index = targetIndex(id);
    if (index < 0) return false;
    GrindingTarget &target = m_targets[size_t(index)];
    if (target.kind != GrindingTargetKind::Line) {
        emit selectionError(QStringLiteral("TARGET_NOT_LINE"), QStringLiteral("方向仅适用于打磨线目标"));
        return false;
    }
    if (target.reversed == reversed) return true;
    pushTargetHistory();
    target.reversed = reversed;
    refreshLineTargetState(target);
    m_hint = reversed ? QStringLiteral("线方向已反向（相对采样顺序）") : QStringLiteral("线方向已恢复为采样顺序");
    emit targetsChanged();
    emit selectionChanged();
    return true;
}

void PlanningController::invalidateLineBand(GrindingTarget &target) const {
    target.bandChecked = false;
    target.bandPassed = false;
    target.bandWidthMm = -1.0;
    target.bandUnsupportedSamples = 0;
    target.bandMessage.clear();
}

bool PlanningController::lineTargetMissingAttributes(const GrindingTarget &target, QString &missing) const {
    QStringList items;
    if (target.kind == GrindingTargetKind::Line) {
        if (m_lineWidthRequired && target.widthMm < 0.0) items << QStringLiteral("线宽");
        if (target.passes < 1) items << QStringLiteral("打磨道数");
        if (!std::isfinite(target.normalSide[0]) || !std::isfinite(target.normalSide[1]) ||
            !std::isfinite(target.normalSide[2]))
            items << QStringLiteral("法向侧别");
    }
    missing = items.join(QStringLiteral("、"));
    return !items.isEmpty();
}

void PlanningController::refreshLineTargetState(GrindingTarget &target) const {
    if (target.kind != GrindingTargetKind::Line) return;
    if (target.state == GrindingTargetState::Stale) return;
    if (!target.quality.checked) {
        // 从未校验（例如复制出的目标）保持草稿，不冒充无效或就绪。
        target.state = GrindingTargetState::Draft;
        return;
    }
    if (!target.quality.passed) {
        target.state = GrindingTargetState::Invalid;
        return;
    }
    QString missing;
    if (lineTargetMissingAttributes(target, missing)) {
        target.state = GrindingTargetState::Draft;
        return;
    }
    // 线宽配置后必须有与当前线宽一致的带宽校验结果才可进入就绪态。
    if (!target.bandChecked || !target.bandPassed) {
        target.state = GrindingTargetState::Draft;
        return;
    }
    target.state = GrindingTargetState::Ready;
}

QString PlanningController::faceTargetName(const QString &id) const {
    const int index = targetIndex(id);
    if (index < 0 || m_targets[size_t(index)].kind != GrindingTargetKind::Face) return QString();
    return m_targets[size_t(index)].name;
}

void PlanningController::sanitizeRestoredTargets() {
    // 撤销/重做只恢复编辑内容，不得把旧点云版本上的带宽结论或就绪态带回。
    const quint64 inputRevision = m_camera ? m_camera->pointCloudRevision() : 0;
    quint64 geometryRevision = 0;
    if (m_perception)
        geometryRevision = m_perception->qualityReport().value(QStringLiteral("revision")).toULongLong();
    for (auto &target : m_targets) {
        const bool dataChanged =
            (target.context.inputRevision != 0 && inputRevision != 0 &&
             target.context.inputRevision != inputRevision) ||
            (target.context.geometryRevision != 0 && geometryRevision != 0 &&
             target.context.geometryRevision != geometryRevision);
        if (!dataChanged) continue;
        target.state = GrindingTargetState::Stale;
        if (target.kind == GrindingTargetKind::Line) invalidateLineBand(target);
    }
}

std::vector<int> PlanningController::facePointIndicesFor(const QString &id) const {
    const int index = targetIndex(id);
    if (index < 0 || m_targets[size_t(index)].kind != GrindingTargetKind::Face)
        return {};
    return m_targets[size_t(index)].pointIndices;
}

bool PlanningController::validateTargetLineBand(const QString &id) {
    const int index = targetIndex(id);
    if (index < 0) return false;
    const GrindingTarget &target = m_targets[size_t(index)];
    if (target.kind != GrindingTargetKind::Line) {
        emit selectionError(QStringLiteral("TARGET_NOT_LINE"), QStringLiteral("带宽校验仅适用于打磨线目标"));
        return false;
    }
    if (m_bandBusy) {
        emit selectionError(QStringLiteral("TARGET_BAND_BUSY"), QStringLiteral("带宽校验正在进行，请稍候"));
        return false;
    }
    if (target.widthMm < 0.0) {
        emit selectionError(QStringLiteral("TARGET_LINE_WIDTH_MISSING"),
                            QStringLiteral("请先设置线宽再校验带宽"));
        return false;
    }
    if (!target.quality.checked || !target.quality.passed) {
        emit selectionError(QStringLiteral("TARGET_LINE_UNVALIDATED"),
                            QStringLiteral("整段贴面校验未通过，不能校验带宽"));
        return false;
    }
    const auto cloud = m_camera ? m_camera->pointCloudForFrame(m_camera->pointCloudFrameId())
                                : std::shared_ptr<const BackendPointCloud>();
    if (!cloud) {
        emit selectionError(QStringLiteral("TARGET_CONTEXT_INVALID"), QStringLiteral("当前没有可用处理点云"));
        return false;
    }
    // 用轻量版本比较确认目标仍绑定当前处理结果，避免把旧目标套用到新点云。
    if (m_camera && target.context.inputRevision != 0 &&
        target.context.inputRevision != m_camera->pointCloudRevision()) {
        emit selectionError(QStringLiteral("TARGET_STALE"),
                            QStringLiteral("目标绑定的点云版本已变化，请重新选择并提交目标"));
        return false;
    }
    {
        // 以当前处理点云内容摘要确认几何一致；质量规则变化不改变几何，不应误判为旧目标。
        const QString currentDigest = pointCloudDigest(*cloud);
        if (!target.context.geometryDigest.isEmpty() && target.context.geometryDigest != currentDigest) {
            emit selectionError(QStringLiteral("TARGET_STALE"),
                                QStringLiteral("处理结果几何已变化，请重新选择并提交目标"));
            return false;
        }
    }
    std::vector<int> faceIndices;
    if (!target.belongsToFaceId.isEmpty()) {
        faceIndices = facePointIndicesFor(target.belongsToFaceId);
        if (faceIndices.empty()) {
            emit selectionError(QStringLiteral("TARGET_FACE_INVALID"),
                                QStringLiteral("所属面目标不存在或没有支持点"));
            return false;
        }
    }
    const std::array<double, 3> normalSide =
        grindingTransformDirection(target.context, target.normalSide, true);
    const auto sampled = target.sampledPoints;
    const std::vector<TargetBox> exclusions = m_exclusionBoxes;
    const double width = target.widthMm;
    const double tolerance = m_lineBandToleranceMm;
    const int minNeighbors = m_lineMinNeighbors;
    const int maxSamples = m_lineBandMaxSamples;
    const qint64 maxChecks = m_lineBandMaxChecks;
    const quint64 requestId = ++m_bandRequestId;
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_bandCancel = cancel;
    m_bandTargetId = id;
    m_bandWidthMm = width;
    m_bandNormalSide = target.normalSide;
    m_bandSampleCount = sampled.size();
    m_bandBusy = true;
    m_bandResult.reset();
    m_hint = QStringLiteral("正在校验线宽带宽沿表面支持…");
    emit targetsChanged();
    emit selectionChanged();
    m_bandWatcher.setFuture(QtConcurrent::run(
        [cloud, sampled, normalSide, width, tolerance, minNeighbors, maxSamples, maxChecks,
         exclusions, faceIndices, cancel, requestId]() {
            auto result = std::make_shared<LineBandResult>(
                validateLineBand(*cloud, sampled, normalSide, width, tolerance, minNeighbors,
                                 maxSamples, maxChecks, exclusions, faceIndices, cancel));
            result->widthMm = width;
            Q_UNUSED(requestId)
            return result;
        }));
    return true;
}

void PlanningController::handleLineBandFinished() {
    const auto result = m_bandWatcher.result();
    m_bandBusy = false;
    if (!result) {
        emit targetsChanged();
        return;
    }
    m_bandResult = result;
    const int index = targetIndex(m_bandTargetId);
    if (index < 0 || m_targets[size_t(index)].kind != GrindingTargetKind::Line) {
        emit targetsChanged();
        return;
    }
    GrindingTarget &target = m_targets[size_t(index)];
    // 校验期间目标可能被修改或重新校验：线宽、法向侧别或采样点变化都作废旧结果。
    const bool stale = std::abs(target.widthMm - m_bandWidthMm) > 1e-9 ||
                       std::abs(target.normalSide[0] - m_bandNormalSide[0]) > 1e-9 ||
                       std::abs(target.normalSide[1] - m_bandNormalSide[1]) > 1e-9 ||
                       std::abs(target.normalSide[2] - m_bandNormalSide[2]) > 1e-9 ||
                       target.sampledPoints.size() != m_bandSampleCount;
    if (stale) {
        m_hint = QStringLiteral("目标已修改，本次带宽校验结果已作废");
        emit targetsChanged();
        emit selectionChanged();
        return;
    }
    if (result->cancelled) {
        m_hint = result->error.isEmpty() ? QStringLiteral("带宽校验已取消") : result->error;
        emit targetsChanged();
        emit selectionChanged();
        return;
    }
    target.bandChecked = true;
    target.bandPassed = result->ok && result->error.isEmpty();
    target.bandWidthMm = m_bandWidthMm;
    target.bandUnsupportedSamples =
        result->unsupportedSamples + result->outsideFaceSamples + result->excludedSamples;
    if (target.bandPassed) {
        target.bandMessage = QStringLiteral("带宽校验通过：线宽 %1 mm，检查 %2 个采样点")
                                 .arg(m_bandWidthMm, 0, 'f', 2).arg(result->checkedSamples);
    } else {
        target.bandMessage = result->error.isEmpty() ? QStringLiteral("带宽校验未通过") : result->error;
    }
    refreshLineTargetState(target);
    m_hint = target.bandMessage;
    emit targetsChanged();
    emit selectionChanged();
}

bool PlanningController::moveTarget(const QString &id, int delta) {
    const int index = targetIndex(id);
    const int destination = index + delta;
    if (index < 0 || delta == 0 || destination < 0 || destination >= int(m_targets.size())) return false;
    pushTargetHistory();
    std::swap(m_targets[size_t(index)], m_targets[size_t(destination)]);
    renumberTargets();
    m_hint = QStringLiteral("已调整目标顺序");
    emit targetsChanged();
    return true;
}

bool PlanningController::duplicateTarget(const QString &id) {
    const int index = targetIndex(id);
    if (index < 0 || m_targets.size() >= size_t(kMaxTargetCount)) return false;
    GrindingTarget copy = m_targets[size_t(index)];
    copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    copy.name = copy.name + QStringLiteral(" 副本");
    copy.order = int(m_targets.size());
    copy.state = GrindingTargetState::Draft;
    copy.quality = TargetQuality{};
    // 副本必须重新校验带宽，不能沿用原目标的带宽结论。
    invalidateLineBand(copy);
    QString error;
    if (!copy.validate(error)) {
        emit selectionError(QStringLiteral("TARGET_INVALID"), error);
        return false;
    }
    pushTargetHistory();
    m_targets.push_back(std::move(copy));
    renumberTargets();
    m_selectedTargetId = m_targets.back().id;
    m_hint = QStringLiteral("已复制目标");
    emit targetsChanged();
    return true;
}

bool PlanningController::removeTarget(const QString &id) {
    const int index = targetIndex(id);
    if (index < 0) return false;
    pushTargetHistory();
    m_targets.erase(m_targets.begin() + index);
    renumberTargets();
    // 删除面目标后，引用它的线目标解除绑定并需重新校验带宽。
    for (auto &target : m_targets) {
        if (target.kind == GrindingTargetKind::Line && target.belongsToFaceId == id) {
            target.belongsToFaceId.clear();
            invalidateLineBand(target);
            refreshLineTargetState(target);
        }
    }
    if (m_selectedTargetId == id) m_selectedTargetId = m_targets.empty() ? QString() : m_targets.front().id;
    m_hint = QStringLiteral("已删除目标");
    emit targetsChanged();
    return true;
}

void PlanningController::undoTargets() {
    if (m_undo.empty()) return;
    m_redo.push_back(m_targets);
    m_targets = m_undo.back();
    m_undo.pop_back();
    renumberTargets();
    sanitizeRestoredTargets();
    invalidateTargetConfirmation(QStringLiteral("已撤销目标编辑"));
    ++m_selectionRevision;
    if (targetIndex(m_selectedTargetId) < 0)
        m_selectedTargetId = m_targets.empty() ? QString() : m_targets.front().id;
    m_hint = QStringLiteral("已撤销目标编辑；不会自动恢复任何确认");
    emit targetsChanged();
}

void PlanningController::redoTargets() {
    if (m_redo.empty()) return;
    m_undo.push_back(m_targets);
    m_targets = m_redo.back();
    m_redo.pop_back();
    renumberTargets();
    sanitizeRestoredTargets();
    invalidateTargetConfirmation(QStringLiteral("已重做目标编辑"));
    ++m_selectionRevision;
    if (targetIndex(m_selectedTargetId) < 0)
        m_selectedTargetId = m_targets.empty() ? QString() : m_targets.front().id;
    m_hint = QStringLiteral("已重做目标编辑；仍需重新检查确认");
    emit targetsChanged();
}

void PlanningController::clearTargets() {
    if (m_targets.empty()) return;
    pushTargetHistory();
    m_targets.clear();
    m_selectedTargetId.clear();
    m_hint = QStringLiteral("已清空目标；撤销可恢复编辑内容，但不恢复确认");
    emit targetsChanged();
}

bool PlanningController::roiSelectionAvailable() const {
    return m_camera && m_camera->isPointCloudView() && m_perception && m_perception->inputAvailable() &&
           !m_perception->busy() && !m_camera->busy();
}
bool PlanningController::faceSelectionAvailable() const {
    return m_camera && m_camera->isPointCloudView() &&
           m_camera->pointCloudLayer() == QStringLiteral("processed") &&
           m_perception && m_perception->processedSnapshot() && !m_perception->busy() && !m_camera->busy();
}
bool PlanningController::lineSelectionAvailable() const { return faceSelectionAvailable(); }

void PlanningController::notifyAvailability() {
    syncRuleAndConfirmation();
    if (m_tool == SelectionTool::Roi && !roiSelectionAvailable()) {
        setTool(SelectionTool::Browse, QStringLiteral("点云输入不可用，已退出 ROI 工具"));
    } else if ((m_tool == SelectionTool::FaceRect || m_tool == SelectionTool::FacePolygon ||
                m_tool == SelectionTool::FaceSeed || m_tool == SelectionTool::LineManual) &&
               !faceSelectionAvailable()) {
        setTool(SelectionTool::Browse, QStringLiteral("处理点云预览不可用，已退出选择工具"));
    }
    emit selectionAvailabilityChanged();
}

void PlanningController::setTool(SelectionTool tool, const QString &hint) {
    m_tool = tool;
    m_hint = hint;
    emit selectionChanged();
    emit selectionAvailabilityChanged();
}

void PlanningController::setCameraController(CameraController *camera) {
    if (m_camera) disconnect(m_camera, nullptr, this, nullptr);
    m_camera = camera;
    if (camera) {
        connect(camera, &CameraController::pointPicked, this, &PlanningController::handlePointPicked);
        connect(camera, &CameraController::pointPickRejected, this, &PlanningController::handlePointPickRejected);
        connect(camera, &CameraController::visiblePointsSelected, this, &PlanningController::handleVisiblePointsSelected);
        connect(camera, &CameraController::visiblePointsSelectionRejected, this,
                &PlanningController::handleVisiblePointsRejected);
        connect(camera, &CameraController::pointCloudPickFrameChanged, this, &PlanningController::notifyAvailability);
        connect(camera, &CameraController::pointCloudViewChanged, this, &PlanningController::notifyAvailability);
        connect(camera, &CameraController::cameraStateChanged, this, &PlanningController::notifyAvailability);
        connect(camera, &CameraController::pointCloudChanged, this, [this] {
            markTargetsStale(QStringLiteral("点云输入已变化"));
        });
    }
    notifyAvailability();
}

void PlanningController::setPerceptionController(PerceptionController *perception) {
    if(m_perception) disconnect(m_perception,nullptr,this,nullptr);
    m_perception=perception;
    connect(perception,&PerceptionController::inspectionInvalidated,this,[this]{m_input.reset();clearTrajectory();markTargetsStale(QStringLiteral("点云或处理参数已变化"));emit planningInputChanged();});
    connect(perception,&PerceptionController::planningInputConfirmed,this,[this]{acceptPlanningInput();});
    connect(perception,&PerceptionController::inspectionChanged,this,&PlanningController::notifyAvailability);
    connect(perception,&PerceptionController::inputChanged,this,&PlanningController::notifyAvailability);
    connect(perception,&PerceptionController::processingStateChanged,this,&PlanningController::notifyAvailability);
    notifyAvailability();
}

bool PlanningController::beginSelectionTool(const QString &tool) {
    SelectionTool target = SelectionTool::Browse;
    if (!toolFromName(tool, target)) {
        emit selectionError(QStringLiteral("SELECTION_TOOL_INVALID"), QStringLiteral("未知的选择工具"));
        return false;
    }
    if (target == m_tool) {
        if (target == SelectionTool::Browse) return true;
        cancelSelectionTool();
        return true;
    }
    if (target == SelectionTool::Roi && !roiSelectionAvailable()) {
        emit selectionError(QStringLiteral("SELECTION_ROI_UNAVAILABLE"),
                            QStringLiteral("当前没有可用的点云输入或预览"));
        return false;
    }
    if ((target == SelectionTool::FaceRect || target == SelectionTool::FacePolygon ||
         target == SelectionTool::FaceSeed || target == SelectionTool::LineManual) && !faceSelectionAvailable()) {
        emit selectionError(QStringLiteral("SELECTION_FACE_UNAVAILABLE"),
                            QStringLiteral("请先在处理结果图层完成点云处理并等待预览"));
        return false;
    }
    m_pendingPickRequest = 0;
    m_pendingRectRequest = 0;
    m_pendingSeedRequest = 0;
    invalidateSplit();
    invalidateSeed();
    const QString combine = m_combineMode == QStringLiteral("add") ? QStringLiteral("添加")
                          : m_combineMode == QStringLiteral("subtract") ? QStringLiteral("减去")
                          : m_combineMode == QStringLiteral("exclude") ? QStringLiteral("禁磨区")
                                                                       : QStringLiteral("替换");
    if (target == SelectionTool::LineManual) {
        if (m_linePoints.empty()) {
            m_lineDraftAuto = false;
            m_lineDraftCandidateId.clear();
        }
        m_linePickAction = LinePickAction::Append;
        m_linePickIndex = -1;
        m_selectedLinePoint = int(m_linePoints.size()) - 1;
        invalidateLineFit();
        setTool(target, m_linePoints.empty()
            ? QStringLiteral("手动选线：点击可见表面添加控制点；完成后点“完成”，取消丢弃草稿")
            : QStringLiteral("手动选线：继续编辑 %1 个控制点；完成后重新校验").arg(m_linePoints.size()));
    } else if (target == SelectionTool::FaceRect) {
        m_polygonPoints.clear();
        setTool(target, QStringLiteral("矩形选面（%1）：拖动框选可见前表面，松开后返回浏览").arg(combine));
    } else if (target == SelectionTool::FacePolygon) {
        m_polygonPoints.clear();
        setTool(target, QStringLiteral("多边形选面（%1）：依次点击顶点，闭合后提交").arg(combine));
    } else if (target == SelectionTool::FaceSeed) {
        setTool(target, QStringLiteral("种子选面（%1）：点击可见表面一点，在有界邻域内扩展").arg(combine));
    } else if (target == SelectionTool::Roi) {
        setTool(target, QStringLiteral("框选 ROI：拖动一次，松开恢复浏览"));
    } else {
        setTool(target, QString());
    }
    return true;
}

void PlanningController::cancelSelectionTool() {
    m_pendingPickRequest = 0;
    m_pendingRectRequest = 0;
    m_pendingSeedRequest = 0;
    invalidateSplit();
    invalidateSeed();
    m_linePoints.clear();
    m_linePointIndices.clear();
    m_selectedLinePoint = -1;
    m_lineClosed = false;
    m_lineDraftAuto = false;
    m_lineDraftCandidateId.clear();
    invalidateLineFit();
    m_facePointIndices.clear();
    m_faceComponents.clear();
    m_faceComponentSummary.clear();
    m_facePointCount = 0;
    m_polygonPoints.clear();
    m_exclusionBoxes.clear();
    m_faceDraftCloud.reset();
    m_faceMin = {{0, 0, 0}};
    m_faceMax = {{0, 0, 0}};
    setTool(SelectionTool::Browse, QStringLiteral("已取消当前选择工具，草稿已丢弃"));
}

bool PlanningController::finishSelectionTool() {
    if (m_tool != SelectionTool::LineManual) {
        emit selectionError(QStringLiteral("SELECTION_NOT_LINE"), QStringLiteral("当前不是手动选线工具"));
        return false;
    }
    if (m_lineFitBusy) return false;
    if (m_linePoints.size() < (m_lineClosed ? 3u : 2u)) {
        emit selectionError(QStringLiteral("SELECTION_LINE_TOO_SHORT"),
                            m_lineClosed ? QStringLiteral("闭合打磨线至少需要三个不同控制点")
                                         : QStringLiteral("开放打磨线至少需要两个不同控制点"));
        return false;
    }
    const auto cloud = m_lineDraftCloud ? m_lineDraftCloud
                                        : (m_camera ? m_camera->pointCloudForFrame(m_camera->pointCloudFrameId())
                                                    : std::shared_ptr<const BackendPointCloud>());
    if (!cloud) {
        emit selectionError(QStringLiteral("SELECTION_NO_FRAME"), QStringLiteral("线草稿缺少当前点云，请重新拾取控制点"));
        return false;
    }
    invalidateLineFit();
    const quint64 requestId = m_lineFitRequestId;
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_lineFitCancel = cancel;
    m_lineFitBusy = true;
    m_lineFitMessage = QStringLiteral("正在校验整段贴面…");
    const std::vector<std::array<double, 3>> points = m_linePoints;
    const bool closed = m_lineClosed;
    const double step = m_lineSampleStepMm;
    const double projection = m_lineMaxProjectionMm;
    const double gap = m_lineMaxGapMm;
    const double normal = m_lineMaxNormalDeg;
    const int minNeighbors = m_lineMinNeighbors;
    const std::vector<TargetBox> exclusions = m_exclusionBoxes;
    m_hint = m_lineFitMessage;
    emit selectionChanged();
    m_lineWatcher.setFuture(QtConcurrent::run(
        [cloud, points, closed, step, projection, gap, normal, minNeighbors, exclusions, cancel, requestId]() {
            auto fit = std::make_shared<LineFitResult>(
                fitSurfaceLine(*cloud, points, closed, step, projection, gap, normal, minNeighbors,
                               50000000, exclusions, cancel));
            fit->requestId = requestId;
            return fit;
        }));
    return true;
}

bool PlanningController::addLinePoint(double u, double v, quint64 frameId) {
    if (m_tool != SelectionTool::LineManual) {
        emit selectionError(QStringLiteral("SELECTION_NOT_LINE"), QStringLiteral("当前不是手动选线工具"));
        return false;
    }
    m_linePickAction = LinePickAction::Append;
    m_linePickIndex = -1;
    if (!m_camera || frameId == 0) {
        emit selectionError(QStringLiteral("SELECTION_NO_FRAME"), QStringLiteral("点云预览尚未就绪"));
        return false;
    }
    const quint64 requestId = m_camera->pickPointCloud(u, v, frameId);
    if (requestId == 0) {
        m_hint = QStringLiteral("拾取请求被拒绝，请等待预览完成");
        emit selectionChanged();
        return false;
    }
    m_pendingPickRequest = requestId;
    m_hint = QStringLiteral("拾取控制点…");
    emit selectionChanged();
    return true;
}

void PlanningController::undoLastLinePoint() {
    if (m_linePoints.empty()) {
        emit selectionError(QStringLiteral("SELECTION_LINE_EMPTY"), QStringLiteral("没有可撤销的线控制点"));
        return;
    }
    m_linePoints.pop_back();
    if (!m_linePointIndices.empty()) m_linePointIndices.pop_back();
    m_selectedLinePoint = int(m_linePoints.size()) - 1;
    invalidateLineFit();
    m_hint = QStringLiteral("手动线草稿：%1 个控制点").arg(m_linePoints.size());
    emit selectionChanged();
}

void PlanningController::selectLinePoint(int index) {
    if (index < -1 || index >= int(m_linePoints.size())) return;
    m_selectedLinePoint = index;
    emit selectionChanged();
}

bool PlanningController::insertLinePoint(int afterIndex, double u, double v, quint64 frameId) {
    if (m_tool != SelectionTool::LineManual) {
        emit selectionError(QStringLiteral("SELECTION_NOT_LINE"), QStringLiteral("当前不是手动选线工具"));
        return false;
    }
    if (afterIndex < 0 || afterIndex >= int(m_linePoints.size())) {
        emit selectionError(QStringLiteral("SELECTION_LINE_INDEX"), QStringLiteral("请选择一个有效控制点"));
        return false;
    }
    if (!m_camera || frameId == 0) {
        emit selectionError(QStringLiteral("SELECTION_NO_FRAME"), QStringLiteral("点云预览尚未就绪"));
        return false;
    }
    const quint64 requestId = m_camera->pickPointCloud(u, v, frameId);
    if (requestId == 0) return false;
    m_linePickAction = LinePickAction::Insert;
    m_linePickIndex = afterIndex;
    m_pendingPickRequest = requestId;
    m_hint = QStringLiteral("拾取插入点…");
    emit selectionChanged();
    return true;
}

bool PlanningController::moveLinePoint(int index, double u, double v, quint64 frameId) {
    if (m_tool != SelectionTool::LineManual) {
        emit selectionError(QStringLiteral("SELECTION_NOT_LINE"), QStringLiteral("当前不是手动选线工具"));
        return false;
    }
    if (index < 0 || index >= int(m_linePoints.size())) {
        emit selectionError(QStringLiteral("SELECTION_LINE_INDEX"), QStringLiteral("请选择一个有效控制点"));
        return false;
    }
    if (!m_camera || frameId == 0) {
        emit selectionError(QStringLiteral("SELECTION_NO_FRAME"), QStringLiteral("点云预览尚未就绪"));
        return false;
    }
    const quint64 requestId = m_camera->pickPointCloud(u, v, frameId);
    if (requestId == 0) return false;
    m_linePickAction = LinePickAction::Move;
    m_linePickIndex = index;
    m_pendingPickRequest = requestId;
    m_hint = QStringLiteral("拾取新的控制点位置…");
    emit selectionChanged();
    return true;
}

bool PlanningController::removeLinePoint(int index) {
    if (index < 0 || index >= int(m_linePoints.size())) return false;
    if (m_lineClosed && m_linePoints.size() <= 3) {
        emit selectionError(QStringLiteral("SELECTION_LINE_CLOSED_SHORT"),
                            QStringLiteral("闭合线至少需要三个控制点；请先改为开放线"));
        return false;
    }
    m_linePoints.erase(m_linePoints.begin() + index);
    if (index < int(m_linePointIndices.size())) m_linePointIndices.erase(m_linePointIndices.begin() + index);
    m_selectedLinePoint = qMin(index, int(m_linePoints.size()) - 1);
    invalidateLineFit();
    m_hint = QStringLiteral("手动线草稿：%1 个控制点").arg(m_linePoints.size());
    emit selectionChanged();
    return true;
}

bool PlanningController::reverseLine() {
    if (m_linePoints.size() < 2) return false;
    std::reverse(m_linePoints.begin(), m_linePoints.end());
    std::reverse(m_linePointIndices.begin(), m_linePointIndices.end());
    if (m_selectedLinePoint >= 0)
        m_selectedLinePoint = int(m_linePoints.size()) - 1 - m_selectedLinePoint;
    invalidateLineFit();
    m_hint = QStringLiteral("已反转打磨线方向");
    emit selectionChanged();
    return true;
}

bool PlanningController::setLineClosed(bool closed) {
    if (closed && m_linePoints.size() < 3) {
        emit selectionError(QStringLiteral("SELECTION_LINE_CLOSED_SHORT"),
                            QStringLiteral("闭合线至少需要三个控制点"));
        return false;
    }
    if (m_lineClosed == closed) return true;
    m_lineClosed = closed;
    invalidateLineFit();
    m_hint = closed ? QStringLiteral("打磨线已设为闭合") : QStringLiteral("打磨线已设为开放");
    emit selectionChanged();
    return true;
}

void PlanningController::handlePointPicked(const QVariantMap &result) {
    const quint64 requestId = result.value(QStringLiteral("requestId")).toULongLong();
    if (requestId == 0) return;
    if (m_pendingSeedRequest != 0 && requestId == m_pendingSeedRequest &&
        m_tool == SelectionTool::FaceSeed) {
        m_pendingSeedRequest = 0;
        if (!result.value(QStringLiteral("ok")).toBool()) {
            const QString message = result.value(QStringLiteral("message")).toString();
            setTool(SelectionTool::Browse, message.isEmpty() ? QStringLiteral("种子点未命中可见表面") : message);
            return;
        }
        const quint64 frameId = result.value(QStringLiteral("frameId")).toULongLong();
        const auto cloud = m_camera ? m_camera->pointCloudForFrame(frameId)
                                    : std::shared_ptr<const BackendPointCloud>();
        const int seedIndex = result.value(QStringLiteral("pointIndex")).toInt();
        if (!cloud || seedIndex < 0) {
            setTool(SelectionTool::Browse, QStringLiteral("种子点对应的预览点云已失效"));
            return;
        }
        invalidateSeed();
        const quint64 seedRequestId = m_seedRequestId;
        auto cancel = std::make_shared<std::atomic_bool>(false);
        m_seedCancel = cancel;
        m_seedCloud = cloud;
        const double radius = m_faceConnectRadiusMm;
        const double maxNormal = m_seedMaxNormalDeg;
        const int minNeighbors = m_seedMinNeighbors;
        const double boundaryRatio = m_seedBoundaryRatio;
        const int maxPoints = m_seedMaxPoints;
        const qint64 maxChecks = m_seedMaxChecks;
        const std::vector<TargetBox> exclusions = m_exclusionBoxes;
        setTool(SelectionTool::Browse, QStringLiteral("正在从种子点扩展表面…"));
        m_seedWatcher.setFuture(QtConcurrent::run(
            [cloud, seedIndex, radius, maxNormal, minNeighbors, boundaryRatio, maxPoints, maxChecks,
             exclusions, cancel, seedRequestId]() {
                auto expansion = std::make_shared<FaceSeedExpansion>(
                    expandFaceSeed(*cloud, seedIndex, radius, maxNormal, minNeighbors, boundaryRatio,
                                   maxPoints, maxChecks, exclusions, cancel));
                expansion->requestId = seedRequestId;
                return expansion;
            }));
        return;
    }
    if (requestId != m_pendingPickRequest) return;
    m_pendingPickRequest = 0;
    if (m_tool != SelectionTool::LineManual) return;
    if (!result.value(QStringLiteral("ok")).toBool()) {
        m_hint = result.value(QStringLiteral("message")).toString();
        if (m_hint.isEmpty()) m_hint = QStringLiteral("拾取未命中可见表面");
        emit selectionChanged();
        return;
    }
    const QVariantList position = result.value(QStringLiteral("position")).toList();
    if (position.size() != 3) {
        m_hint = QStringLiteral("拾取结果缺少三维坐标");
        emit selectionChanged();
        return;
    }
    const std::array<double, 3> point{{position.at(0).toDouble(), position.at(1).toDouble(),
                                       position.at(2).toDouble()}};
    const int pickedIndex = result.value(QStringLiteral("pointIndex")).toInt();
    if (m_camera) m_lineDraftCloud = m_camera->pointCloudForFrame(result.value(QStringLiteral("frameId")).toULongLong());
    const auto samePoint = [](const std::array<double, 3> &a, const std::array<double, 3> &b) {
        const double dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return dx * dx + dy * dy + dz * dz < 1e-12;
    };
    if (m_linePickAction == LinePickAction::Move) {
        const int index = qBound(0, m_linePickIndex, int(m_linePoints.size()) - 1);
        if ((index > 0 && samePoint(point, m_linePoints[size_t(index - 1)])) ||
            (index + 1 < int(m_linePoints.size()) && samePoint(point, m_linePoints[size_t(index + 1)]))) {
            m_hint = QStringLiteral("移动后与相邻控制点重复；请选择不同位置");
            m_linePickAction = LinePickAction::Append;
            emit selectionChanged();
            return;
        }
        m_linePoints[size_t(index)] = point;
        if (index < int(m_linePointIndices.size())) m_linePointIndices[size_t(index)] = pickedIndex;
        m_selectedLinePoint = index;
    } else {
        int insertAt = int(m_linePoints.size());
        if (m_linePickAction == LinePickAction::Insert)
            insertAt = qBound(0, m_linePickIndex + 1, int(m_linePoints.size()));
        if ((insertAt > 0 && samePoint(point, m_linePoints[size_t(insertAt - 1)])) ||
            (insertAt < int(m_linePoints.size()) && samePoint(point, m_linePoints[size_t(insertAt)]))) {
            m_hint = QStringLiteral("插入点与相邻控制点重复；请选择不同位置");
            m_linePickAction = LinePickAction::Append;
            emit selectionChanged();
            return;
        }
        m_linePoints.insert(m_linePoints.begin() + insertAt, point);
        m_linePointIndices.insert(m_linePointIndices.begin() + qMin(insertAt, int(m_linePointIndices.size())),
                                  pickedIndex);
        m_selectedLinePoint = insertAt;
    }
    m_linePickAction = LinePickAction::Append;
    invalidateLineFit();
    m_hint = QStringLiteral("手动线草稿：%1 点 · 最近 (%2, %3, %4) mm · %5")
                 .arg(m_linePoints.size())
                 .arg(point[0], 0, 'f', 2)
                 .arg(point[1], 0, 'f', 2)
                 .arg(point[2], 0, 'f', 2)
                 .arg(result.value(QStringLiteral("ambiguous")).toBool()
                          ? QStringLiteral("已取最前层（存在多深度层）")
                          : QStringLiteral("source 坐标"));
    emit selectionChanged();
}

void PlanningController::handlePointPickRejected(const QString &, const QString &message) {
    if (m_pendingSeedRequest != 0 && m_tool == SelectionTool::FaceSeed) {
        m_pendingSeedRequest = 0;
        setTool(SelectionTool::Browse, message);
        return;
    }
    if (m_tool != SelectionTool::LineManual || m_pendingPickRequest == 0) return;
    m_pendingPickRequest = 0;
    m_hint = message;
    emit selectionChanged();
}

bool PlanningController::submitRectangleSelection(double u1, double v1, double u2, double v2,
                                                  quint64 frameId) {
    if (m_tool != SelectionTool::FaceRect) {
        emit selectionError(QStringLiteral("SELECTION_NOT_FACE"), QStringLiteral("当前不是矩形选面工具"));
        return false;
    }
    if (!m_camera || frameId == 0) {
        emit selectionError(QStringLiteral("SELECTION_NO_FRAME"), QStringLiteral("点云预览尚未就绪"));
        return false;
    }
    const quint64 requestId = m_camera->selectVisiblePoints(u1, v1, u2, v2, frameId);
    if (requestId == 0) {
        m_hint = QStringLiteral("矩形选择请求被拒绝，请等待预览完成或调整范围");
        emit selectionChanged();
        return false;
    }
    invalidateSplit();
    m_pendingRectRequest = requestId;
    m_faceSelectionMode = QStringLiteral("rect");
    setTool(SelectionTool::Browse, QStringLiteral("正在计算矩形内可见前表面…"));
    return true;
}

bool PlanningController::setSelectionCombineMode(const QString &mode) {
    if (mode != QStringLiteral("replace") && mode != QStringLiteral("add") &&
        mode != QStringLiteral("subtract") && mode != QStringLiteral("exclude")) {
        emit selectionError(QStringLiteral("SELECTION_MODE_INVALID"), QStringLiteral("未知的组合方式"));
        return false;
    }
    m_combineMode = mode;
    m_hint = mode == QStringLiteral("add") ? QStringLiteral("后续选面将添加到当前草稿")
          : mode == QStringLiteral("subtract") ? QStringLiteral("后续选面将从当前草稿中减去")
          : mode == QStringLiteral("exclude") ? QStringLiteral("后续选区将记录为禁磨区并从草稿移除")
                                              : QStringLiteral("后续选面将替换当前草稿");
    emit selectionChanged();
    return true;
}

void PlanningController::clearExclusions() {
    m_exclusionBoxes.clear();
    m_hint = QStringLiteral("已清除禁磨区记录；已移除的点需重新选择");
    emit selectionChanged();
}

bool PlanningController::expandFromSeed(double u, double v, quint64 frameId) {
    if (m_tool != SelectionTool::FaceSeed) {
        emit selectionError(QStringLiteral("SELECTION_NOT_SEED"), QStringLiteral("当前不是种子选面工具"));
        return false;
    }
    if (!m_camera || frameId == 0) {
        emit selectionError(QStringLiteral("SELECTION_NO_FRAME"), QStringLiteral("点云预览尚未就绪"));
        return false;
    }
    const quint64 requestId = m_camera->pickPointCloud(u, v, frameId);
    if (requestId == 0) {
        m_hint = QStringLiteral("种子拾取请求被拒绝，请等待预览完成");
        emit selectionChanged();
        return false;
    }
    m_pendingSeedRequest = requestId;
    m_faceSelectionMode = QStringLiteral("seed");
    m_hint = QStringLiteral("拾取种子点…");
    emit selectionChanged();
    return true;
}

bool PlanningController::addPolygonPoint(double u, double v) {
    if (m_tool != SelectionTool::FacePolygon) {
        emit selectionError(QStringLiteral("SELECTION_NOT_POLYGON"), QStringLiteral("当前不是多边形选面工具"));
        return false;
    }
    if (!std::isfinite(u) || !std::isfinite(v) || u < 0.0 || u > 1.0 || v < 0.0 || v > 1.0) {
        emit selectionError(QStringLiteral("SELECTION_INVALID_POLYGON"), QStringLiteral("多边形顶点超出图像内容矩形"));
        return false;
    }
    if (!m_polygonPoints.empty()) {
        const auto &last = m_polygonPoints.back();
        if (std::abs(last.x() - u) < 1e-6 && std::abs(last.y() - v) < 1e-6) {
            m_hint = QStringLiteral("重复顶点已忽略");
            emit selectionChanged();
            return true;
        }
    }
    if (m_polygonPoints.size() >= 256) {
        emit selectionError(QStringLiteral("SELECTION_POLYGON_LIMIT"), QStringLiteral("多边形最多 256 个顶点"));
        return false;
    }
    m_polygonPoints.emplace_back(u, v);
    m_hint = QStringLiteral("多边形选面：%1 个顶点；至少 3 个后点“完成”闭合").arg(m_polygonPoints.size());
    emit selectionChanged();
    return true;
}

void PlanningController::undoLastPolygonPoint() {
    if (m_polygonPoints.empty()) {
        emit selectionError(QStringLiteral("SELECTION_POLYGON_EMPTY"), QStringLiteral("没有可撤销的多边形顶点"));
        return;
    }
    m_polygonPoints.pop_back();
    m_hint = QStringLiteral("多边形选面：%1 个顶点").arg(m_polygonPoints.size());
    emit selectionChanged();
}

bool PlanningController::finishPolygonSelection(quint64 frameId) {
    if (m_tool != SelectionTool::FacePolygon) {
        emit selectionError(QStringLiteral("SELECTION_NOT_POLYGON"), QStringLiteral("当前不是多边形选面工具"));
        return false;
    }
    if (m_polygonPoints.size() < 3) {
        emit selectionError(QStringLiteral("SELECTION_POLYGON_TOO_SHORT"), QStringLiteral("多边形至少需要三个顶点"));
        return false;
    }
    if (!m_camera || frameId == 0) {
        emit selectionError(QStringLiteral("SELECTION_NO_FRAME"), QStringLiteral("点云预览尚未就绪"));
        return false;
    }
    QVariantList polygon;
    polygon.reserve(int(m_polygonPoints.size()) * 2);
    for (const auto &point : m_polygonPoints) {
        polygon.push_back(point.x());
        polygon.push_back(point.y());
    }
    const quint64 requestId = m_camera->selectVisiblePointsPolygon(polygon, frameId);
    if (requestId == 0) {
        m_hint = QStringLiteral("多边形选择请求被拒绝，请等待预览完成或调整选区");
        emit selectionChanged();
        return false;
    }
    invalidateSplit();
    m_pendingRectRequest = requestId;
    m_faceSelectionMode = QStringLiteral("polygon");
    setTool(SelectionTool::Browse, QStringLiteral("正在计算多边形内可见前表面…"));
    return true;
}

void PlanningController::handleVisiblePointsSelected(const QVariantMap &result) {
    const quint64 requestId = result.value(QStringLiteral("requestId")).toULongLong();
    if (requestId == 0 || requestId != m_pendingRectRequest) return;
    m_pendingRectRequest = 0;
    if (!result.value(QStringLiteral("ok")).toBool()) {
        m_hint = result.value(QStringLiteral("message")).toString();
        emit selectionChanged();
        return;
    }
    const QVariantList indices = result.value(QStringLiteral("pointIndices")).toList();
    std::vector<int> selectedIndices;
    selectedIndices.reserve(size_t(indices.size()));
    for (const QVariant &item : indices) selectedIndices.push_back(item.toInt());
    const auto cloud = m_camera ? m_camera->pointCloudForFrame(result.value(QStringLiteral("frameId")).toULongLong())
                                : std::shared_ptr<const BackendPointCloud>();
    applyFaceSelection(selectedIndices, cloud, QStringLiteral("选区"),
                       result.value(QStringLiteral("truncated")).toBool());
}

void PlanningController::handleVisiblePointsRejected(const QString &, const QString &message) {
    if (m_pendingRectRequest == 0) return;
    m_pendingRectRequest = 0;
    m_hint = message;
    emit selectionChanged();
}

void PlanningController::applyFaceSelection(const std::vector<int> &incoming,
                                            const std::shared_ptr<const BackendPointCloud> &cloud,
                                            const QString &sourceLabel, bool truncated) {
    if (!cloud) {
        m_hint = QStringLiteral("选区对应的预览点云已失效，请重新选择");
        emit selectionChanged();
        return;
    }
    const int total = qBound(0, cloud->validCount, int(cloud->xyz.size() / 3));
    m_faceDraftCloud = cloud;
    std::vector<int> next;
    if (m_combineMode == QStringLiteral("add")) {
        std::unordered_set<int> merged(m_facePointIndices.begin(), m_facePointIndices.end());
        for (int id : incoming) if (id >= 0 && id < total) merged.insert(id);
        next.assign(merged.begin(), merged.end());
    } else if (m_combineMode == QStringLiteral("subtract")) {
        if (m_facePointIndices.empty()) {
            m_hint = QStringLiteral("当前没有可减去的选面草稿");
            emit selectionChanged();
            return;
        }
        std::unordered_set<int> removed(incoming.begin(), incoming.end());
        for (int id : m_facePointIndices)
            if (removed.find(id) == removed.end()) next.push_back(id);
    } else if (m_combineMode == QStringLiteral("exclude")) {
        if (incoming.empty()) {
            m_hint = QStringLiteral("禁磨区选区为空");
            emit selectionChanged();
            return;
        }
        TargetBox box;
        box.min = {{1e30, 1e30, 1e30}};
        box.max = {{-1e30, -1e30, -1e30}};
        for (int id : incoming) {
            if (id < 0 || id >= total) continue;
            const float *p = cloud->xyz.data() + size_t(id) * 3;
            for (int a = 0; a < 3; ++a) {
                box.min[size_t(a)] = std::min(box.min[size_t(a)], double(p[a]));
                box.max[size_t(a)] = std::max(box.max[size_t(a)], double(p[a]));
            }
        }
        QString error;
        if (!box.valid(error)) {
            m_hint = error;
            emit selectionChanged();
            return;
        }
        if (m_exclusionBoxes.size() >= 32) {
            m_hint = QStringLiteral("禁磨区最多 32 个，请清除后重试");
            emit selectionChanged();
            return;
        }
        m_exclusionBoxes.push_back(box);
        for (int id : m_facePointIndices) {
            if (id < 0 || id >= total) continue;
            const float *p = cloud->xyz.data() + size_t(id) * 3;
            if (box.contains({{double(p[0]), double(p[1]), double(p[2])}})) continue;
            next.push_back(id);
        }
    } else {
        next = incoming;
    }
    next.erase(std::remove_if(next.begin(), next.end(), [total](int id) { return id < 0 || id >= total; }),
               next.end());
    std::sort(next.begin(), next.end());
    next.erase(std::unique(next.begin(), next.end()), next.end());
    bool capped = false;
    if (int(next.size()) > m_seedMaxPoints) {
        next.resize(size_t(m_seedMaxPoints));
        capped = true;
    }
    m_facePointIndices = std::move(next);
    m_facePointCount = int(m_facePointIndices.size());
    m_faceMin = {{0, 0, 0}};
    m_faceMax = {{0, 0, 0}};
    if (!m_facePointIndices.empty()) {
        m_faceMin = {{1e30, 1e30, 1e30}};
        m_faceMax = {{-1e30, -1e30, -1e30}};
        for (int id : m_facePointIndices) {
            const float *p = cloud->xyz.data() + size_t(id) * 3;
            for (int a = 0; a < 3; ++a) {
                m_faceMin[size_t(a)] = std::min(m_faceMin[size_t(a)], double(p[a]));
                m_faceMax[size_t(a)] = std::max(m_faceMax[size_t(a)], double(p[a]));
            }
        }
    }
    const QString mode = m_combineMode == QStringLiteral("add") ? QStringLiteral("添加")
                       : m_combineMode == QStringLiteral("subtract") ? QStringLiteral("减去")
                       : m_combineMode == QStringLiteral("exclude") ? QStringLiteral("禁磨区")
                                                                    : QStringLiteral("替换");
    QStringList notes;
    if (truncated) notes << QStringLiteral("选区索引已截断");
    if (capped) notes << QStringLiteral("草稿点数达到上限");
    m_lastApplyNote = notes.join(QStringLiteral("；"));
    if (m_facePointIndices.empty()) {
        m_faceComponents.clear();
        m_faceComponentSummary.clear();
        m_hint = QStringLiteral("选面草稿（%1 · %2）：没有有效点").arg(mode, sourceLabel);
        emit selectionChanged();
        return;
    }
    m_hint = QStringLiteral("选面草稿（%1 · %2）：%3 点，正在分离连通表面…")
                 .arg(mode, sourceLabel).arg(m_facePointCount);
    emit selectionChanged();
    startFaceSplit(cloud);
}

void PlanningController::startFaceSplit(const std::shared_ptr<const BackendPointCloud> &cloud) {
    if (!cloud || m_facePointIndices.empty()) return;
    invalidateSplit();
    const quint64 splitRequestId = m_splitRequestId;
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_splitCancel = cancel;
    const std::vector<int> selectedIndices = m_facePointIndices;
    const double radius = m_faceConnectRadiusMm;
    const int minPoints = m_faceMinComponentPoints;
    const int maxComponents = m_faceMaxComponents;
    const double areaCell = m_faceAreaCellMm;
    const double areaResidual = m_faceAreaMaxResidualMm;
    m_splitWatcher.setFuture(QtConcurrent::run(
        [cloud, selectedIndices, radius, minPoints, maxComponents, areaCell, areaResidual, cancel, splitRequestId]() {
            auto split = std::make_shared<FaceComponentSplit>(
                splitFaceComponents(*cloud, selectedIndices, radius, minPoints, maxComponents, 50000000, cancel));
            for (auto &component : split->components) {
                const FaceAreaResult area = estimateFaceArea(*cloud, component.pointIndices, areaCell,
                                                             areaResidual, 256, cancel);
                component.areaValid = area.valid;
                component.areaMm2 = area.areaMm2;
                component.areaMethod = area.method;
                component.areaResidualMm = area.residualMm;
                component.boundaryCount = area.boundaryCount;
                component.boundaryPoints = area.boundaryPoints;
            }
            split->requestId = splitRequestId;
            return split;
        }));
}

void PlanningController::invalidateLineFit() {
    ++m_lineFitRequestId;
    if (m_lineFitCancel) m_lineFitCancel->store(true);
    m_lineFitCancel.reset();
    m_lineFitBusy = false;
    m_lineFit.reset();
    m_lineFitMessage.clear();
}

void PlanningController::handleLineFitFinished() {
    const auto fit = m_lineWatcher.result();
    if (!fit || fit->requestId != m_lineFitRequestId) return;
    m_lineFitCancel.reset();
    m_lineFitBusy = false;
    m_lineFit = fit;
    m_lineFitMessage = fit->ok
        ? QStringLiteral("整段贴面通过 · 长度 %1 mm · 最大投影 %2 mm")
              .arg(fit->lengthMm, 0, 'f', 2).arg(fit->maxProjectionMm, 0, 'f', 2)
        : fit->error;
    if (m_tool == SelectionTool::LineManual) {
        setTool(SelectionTool::Browse, fit->ok
            ? QStringLiteral("手动线草稿：%1 点，贴面校验通过，长度 %2 mm")
                  .arg(m_linePoints.size()).arg(fit->lengthMm, 0, 'f', 2)
            : QStringLiteral("手动线未通过整段校验：%1").arg(fit->error));
    }
    emit selectionChanged();
}

void PlanningController::invalidateSeed() {
    ++m_seedRequestId;
    if (m_seedCancel) m_seedCancel->store(true);
    m_seedCancel.reset();
    m_seedCloud.reset();
}

void PlanningController::handleSeedFinished() {
    const auto expansion = m_seedWatcher.result();
    if (!expansion || expansion->requestId != m_seedRequestId) return;
    m_seedCancel.reset();
    if (!expansion->ok) {
        m_hint = expansion->error.isEmpty() ? QStringLiteral("种子扩展失败") : expansion->error;
        emit selectionChanged();
        return;
    }
    const auto cloud = m_seedCloud;
    QStringList notes;
    if (expansion->boundaryCount > 0) notes << QStringLiteral("边界 %1").arg(expansion->boundaryCount);
    if (expansion->edgeCount > 0) notes << QStringLiteral("折边 %1").arg(expansion->edgeCount);
    if (expansion->excludedCount > 0) notes << QStringLiteral("禁磨 %1").arg(expansion->excludedCount);
    if (expansion->truncated) notes << QStringLiteral("达到点数上限");
    applyFaceSelection(expansion->pointIndices, cloud, QStringLiteral("种子"), false);
    if (!notes.isEmpty()) {
        m_lastApplyNote = notes.join(QStringLiteral(" · "));
        if (!m_facePointIndices.empty()) {
            m_hint = QStringLiteral("选面草稿：%1 点（%2），正在分离连通表面…")
                         .arg(m_facePointCount).arg(m_lastApplyNote);
        }
        emit selectionChanged();
    }
}

void PlanningController::invalidateSplit() {
    ++m_splitRequestId;
    if (m_splitCancel) m_splitCancel->store(true);
    m_splitCancel.reset();
}

void PlanningController::handleSplitFinished() {
    const auto split = m_splitWatcher.result();
    if (!split || split->requestId != m_splitRequestId) return;
    m_splitCancel.reset();
    if (!split->ok) {
        m_hint = split->error.isEmpty() ? QStringLiteral("连通面分离失败") : split->error;
        emit selectionChanged();
        return;
    }
    m_faceComponents = split->components;
    QStringList counts;
    int smallCount = 0;
    for (size_t i = 0; i < m_faceComponents.size() && i < 4; ++i) {
        counts << QString::number(m_faceComponents[i].pointCount());
        if (m_faceComponents[i].small) ++smallCount;
    }
    for (size_t i = 4; i < m_faceComponents.size(); ++i)
        if (m_faceComponents[i].small) ++smallCount;
    m_faceComponentSummary = QStringLiteral("连通面 %1：%2 点%3%4")
                                 .arg(m_faceComponents.size())
                                 .arg(counts.join(QStringLiteral(" / ")))
                                 .arg(m_faceComponents.size() > 4 ? QStringLiteral(" …") : QString())
                                 .arg(smallCount > 0 ? QStringLiteral("；其中 %1 个小面待确认").arg(smallCount)
                                                     : QString());
    QString areaNote;
    if (!m_faceComponents.empty()) {
        areaNote = m_faceComponents.front().areaValid
            ? QStringLiteral(" · 最大面面积 %1 mm²（%2）")
                  .arg(m_faceComponents.front().areaMm2, 0, 'f', 1)
                  .arg(m_faceComponents.front().areaMethod)
            : QStringLiteral(" · 面积待计算");
    }
    m_hint = QStringLiteral("选面草稿：%1 个可见点 → %2%3%4%5")
                 .arg(m_facePointCount)
                 .arg(m_faceComponentSummary)
                 .arg(areaNote)
                 .arg(split->truncated ? QStringLiteral("（超出面数上限，已截断）") : QString())
                 .arg(m_lastApplyNote.isEmpty() ? QString() : QStringLiteral(" · ") + m_lastApplyNote);
    emit selectionChanged();
}
bool PlanningController::planningInputValid() const {return m_perception&&m_perception->validatePlanningInput(m_input);}
bool PlanningController::acceptPlanningInput() {
    if(!m_perception||!m_perception->planningInputValid())return false;
    // 规划接收端复核：存在启用目标时，必须持有仍对应当前数据/规则的有效确认批次。
    bool hasEnabledTarget=false;
    for(const auto &target:m_targets)if(target.enabled){hasEnabledTarget=true;break;}
    if(hasEnabledTarget){
        QString reason;
        if(!acceptedBundleValid(reason)){
            m_hint=reason.isEmpty()?QStringLiteral("打磨目标尚未确认或已失效"):reason;
            emit selectionError("TARGET_HANDOFF_BLOCKED",m_hint);
            return false;
        }
    }
    m_input=m_perception->planningInput();emit planningInputChanged();return planningInputValid();
}

    // ── 目标局部质量、显式规则与确认批次 ─────────────────────
    std::shared_ptr<const BackendPointCloud> PlanningController::currentProcessedCloud() const {
        if (!m_camera) return {};
        return m_camera->pointCloudForFrame(m_camera->pointCloudFrameId());
    }

    QVariantMap PlanningController::currentQualityRule() const {
        if (m_perception) {
            const QVariantMap parameters = m_perception->inspectionParameters();
            return {{QStringLiteral("ruleId"), parameters.value(QStringLiteral("ruleId"), QStringLiteral("offline-plane-v1")).toString()},
                    {QStringLiteral("ruleType"), parameters.value(QStringLiteral("ruleType"), QStringLiteral("plane_reference")).toString()},
                    {QStringLiteral("requireCoverage"), parameters.value(QStringLiteral("requireCoverage"), true).toBool()}};
        }
        return {{QStringLiteral("ruleId"), QStringLiteral("offline-plane-v1")},
                {QStringLiteral("ruleType"), QStringLiteral("plane_reference")},
                {QStringLiteral("requireCoverage"), true}};
    }

    void PlanningController::evaluateTargetLocalQuality(GrindingTarget &target) const {
        const QVariantMap rule = currentQualityRule();
        const QString ruleId = rule.value(QStringLiteral("ruleId")).toString();
        const QString ruleType = rule.value(QStringLiteral("ruleType")).toString();
        const bool requireCoverage = rule.value(QStringLiteral("requireCoverage")).toBool();
        target.quality.ruleId = ruleId;
        target.quality.ruleType = ruleType;
        // 线目标的局部质量只来自整段贴面与带宽；规则级阻断由 targetIssue/批次确认判定，
        // 这里不覆写 fit 结论，避免切换规则后丢失已有贴面校验结果。
        if (target.kind != GrindingTargetKind::Face) return;
        if (ruleType != QStringLiteral("plane_reference") && ruleType != QStringLiteral("surface_geometry")) {
            target.quality.checked = true;
            target.quality.passed = false;
            target.quality.message = QStringLiteral("未知质量规则集：%1；不能放行").arg(ruleType);
            return;
        }
        {
            const bool pointsOk = !target.pointIndices.empty() && target.pointIndices.size() <= size_t(kMaxTargetPoints);
            target.quality.checked = true;
            if (ruleType == QStringLiteral("plane_reference")) {
                const bool areaOk = pointsOk && target.areaMm2 >= 0.0 &&
                                    target.areaMethod.startsWith(QStringLiteral("plane_grid"));
                target.quality.passed = areaOk;
                target.quality.message = areaOk
                    ? QStringLiteral("平面参考规则：面积 %1 mm²（%2），边界 %3 格")
                          .arg(target.areaMm2, 0, 'f', 1).arg(target.areaMethod).arg(target.quality.boundaryCount)
                    : QStringLiteral("平面参考规则下面积不可用（曲面或缺失平面参考），不能放行");
            } else {
                if (requireCoverage) {
                    target.quality.passed = false;
                    target.quality.message = QStringLiteral("规则要求参考覆盖，但当前为曲面几何规则且无参考面；不能放行");
                } else {
                    target.quality.passed = pointsOk;
                    target.quality.message = pointsOk
                        ? QStringLiteral("曲面几何规则：支持点 %1 个（数据与法向有效性由区域质量步骤检查）；"
                                         "无参考面，未计算覆盖率").arg(target.pointIndices.size())
                        : QStringLiteral("曲面几何规则：无有效支持点，不能放行");
                }
            }
            return;
        }
    }

    void PlanningController::refreshTargetState(GrindingTarget &target) const {
        if (target.state == GrindingTargetState::Stale) return;
        if (target.kind == GrindingTargetKind::Face) {
            if (!target.quality.checked) { target.state = GrindingTargetState::Draft; return; }
            target.state = target.quality.passed ? GrindingTargetState::Ready : GrindingTargetState::Invalid;
            return;
        }
        refreshLineTargetState(target);
    }

    bool PlanningController::targetContextCurrent(const GrindingTarget &target) const {
        const quint64 inputRevision = m_camera ? m_camera->pointCloudRevision() : 0;
        if (target.context.inputRevision != 0 && inputRevision != 0 &&
            target.context.inputRevision != inputRevision)
            return false;
        if (m_perception) {
            const QVariantMap report = m_perception->qualityReport();
            // 不比较 inspectionRevision：质量规则/阈值变化会递增它，但处理几何不变。
            if (target.context.parametersRevision != 0 &&
                target.context.parametersRevision != report.value(QStringLiteral("parametersRevision")).toULongLong())
                return false;
            if (target.context.calibrationRevision != 0 &&
                target.context.calibrationRevision != report.value(QStringLiteral("calibrationRevision")).toULongLong())
                return false;
        }
        if (m_input && !target.context.taskId.isEmpty() && target.context.taskId != m_input->taskId)
            return false;
        return true;
    }

    QString PlanningController::targetIssue(const GrindingTarget &target) const {
        if (target.state == GrindingTargetState::Stale) return QStringLiteral("待更新（数据/版本已变化）");
        const QVariantMap rule = currentQualityRule();
        const QString ruleType = rule.value(QStringLiteral("ruleType")).toString();
        if (ruleType != QStringLiteral("plane_reference") && ruleType != QStringLiteral("surface_geometry"))
            return QStringLiteral("未知质量规则集：%1").arg(ruleType);
        if (ruleType == QStringLiteral("surface_geometry") && rule.value(QStringLiteral("requireCoverage")).toBool())
            return QStringLiteral("规则要求参考覆盖，缺少参考面，不能放行");
        if (target.kind == GrindingTargetKind::Line) {
            QString missing;
            if (lineTargetMissingAttributes(target, missing))
                return QStringLiteral("缺少必填属性：") + missing;
            if (!target.quality.checked) return QStringLiteral("整段贴面校验未完成");
            if (!target.quality.passed) return QStringLiteral("整段贴面校验未通过");
            if (!target.bandChecked) return QStringLiteral("带宽未校验");
            if (!target.bandPassed) return QStringLiteral("带宽校验未通过");
            return QString();
        }
        if (!target.quality.checked) return QStringLiteral("局部质量未校验");
        if (!target.quality.passed)
            return target.quality.message.isEmpty() ? QStringLiteral("局部质量未通过") : target.quality.message;
        return QString();
    }

    void PlanningController::syncRuleAndConfirmation() {
        auto rule = currentQualityRule();
        const QString fingerprint = rule.value(QStringLiteral("ruleId")).toString() + QLatin1Char('|') +
                                    rule.value(QStringLiteral("ruleType")).toString() + QLatin1Char('|') +
                                    (rule.value(QStringLiteral("requireCoverage")).toBool()
                                         ? QStringLiteral("cov") : QStringLiteral("nocov"));
        if (m_ruleFingerprint == fingerprint) return;
        const bool initial = m_ruleFingerprint.isEmpty();
        m_ruleFingerprint = fingerprint;
        if (initial) return;
        invalidateTargetConfirmation(QStringLiteral("质量规则已变化"));
        bool changed = false;
        for (auto &target : m_targets) {
            if (target.state == GrindingTargetState::Stale) continue;
            evaluateTargetLocalQuality(target);
            refreshTargetState(target);
            changed = true;
        }
        if (changed) {
            m_hint = QStringLiteral("质量规则已变化，目标需重新校验与确认");
            emit targetsChanged();
            emit selectionChanged();
        }
    }

    bool PlanningController::validateTargets() {
        if (m_lineFitBusy || m_bandBusy) {
            emit selectionError(QStringLiteral("TARGET_BUSY"), QStringLiteral("后台校验进行中，请等待完成"));
            return false;
        }
        bool allValid = true;
        bool changed = false;
        const auto cloud = currentProcessedCloud();
        const QString digest = cloud ? pointCloudDigest(*cloud) : QString();
        const quint64 inputRevision = m_camera ? m_camera->pointCloudRevision() : 0;
        quint64 parametersRevision = 0, calibrationRevision = 0;
        if (m_perception) {
            const QVariantMap report = m_perception->qualityReport();
            parametersRevision = report.value(QStringLiteral("parametersRevision")).toULongLong();
            calibrationRevision = report.value(QStringLiteral("calibrationRevision")).toULongLong();
        }
        const QString taskId = m_input ? m_input->taskId : QString();
        for (auto &target : m_targets) {
            if (target.state == GrindingTargetState::Stale) {
                // 仅当处理几何、定位、处理参数、标定与任务仍匹配时，待更新目标才允许按当前规则重新评估
                // （例如只更换了质量规则）；数据/几何变化保持只读待更新，不自动映射到新点云。
                const bool geometryMatches = !digest.isEmpty() &&
                    target.context.geometryDigest == digest &&
                    target.context.inputRevision == inputRevision &&
                    target.context.parametersRevision == parametersRevision &&
                    target.context.calibrationRevision == calibrationRevision &&
                    (taskId.isEmpty() || target.context.taskId == taskId);
                if (!geometryMatches) { if (target.enabled) allValid = false; continue; }
                target.state = GrindingTargetState::Draft;
                changed = true;
            }
            if (!targetContextCurrent(target) || (!digest.isEmpty() && target.context.geometryDigest != digest)) {
                target.state = GrindingTargetState::Stale;
                if (target.kind == GrindingTargetKind::Line) invalidateLineBand(target);
                if (target.enabled) allValid = false;
                changed = true;
                continue;
            }
            evaluateTargetLocalQuality(target);
            refreshTargetState(target);
            changed = true;
            if (target.enabled && (target.state != GrindingTargetState::Ready || !targetIssue(target).isEmpty()))
                allValid = false;
        }
        if (changed) {
            emit targetsChanged();
            emit selectionChanged();
        }
        m_hint = allValid ? QStringLiteral("目标局部质量与工艺属性校验完成；启用目标可确认")
                          : QStringLiteral("存在未就绪的启用目标，请修正或禁用后重试");
        return allValid;
    }

    bool PlanningController::validateBundleForCurrent(const ConfirmedTargetBundle &bundle, QString &reason) const {
        if (!bundle.validate(reason)) return false;
        const auto cloud = currentProcessedCloud();
        if (!cloud) { reason = QStringLiteral("当前没有可用处理点云"); return false; }
        const GeometryContext current = buildGeometryContext(*cloud);
        if (bundle.context.geometryDigest != current.geometryDigest ||
            bundle.context.inputRevision != current.inputRevision ||
            bundle.context.parametersRevision != current.parametersRevision ||
            bundle.context.calibrationRevision != current.calibrationRevision ||
            bundle.context.geometryRevision != current.geometryRevision ||
            bundle.context.taskId != current.taskId ||
            bundle.context.pose != current.pose ||
            bundle.context.targetFrame != current.targetFrame ||
            bundle.context.sourceUnit != current.sourceUnit) {
            reason = QStringLiteral("目标批次绑定的点云/处理/标定/任务版本已变化，请重新校验并确认");
            return false;
        }
        const QVariantMap rule = currentQualityRule();
        const QString ruleType = rule.value(QStringLiteral("ruleType")).toString();
        if (ruleType == QStringLiteral("surface_geometry") && rule.value(QStringLiteral("requireCoverage")).toBool()) {
            reason = QStringLiteral("规则要求参考覆盖，缺少参考面，不能交接目标批次");
            return false;
        }
        for (const auto &target : bundle.targets) {
            if (target.state != GrindingTargetState::Confirmed || !target.quality.checked || !target.quality.passed) {
                reason = QStringLiteral("目标批次包含未确认或质量未通过的对象");
                return false;
            }
            if (target.quality.ruleId != rule.value(QStringLiteral("ruleId")).toString() ||
                target.quality.ruleType != ruleType) {
                reason = QStringLiteral("目标批次使用的质量规则与当前规则不一致");
                return false;
            }
        }
        for (const auto &live : m_targets) {
            if (!live.enabled) continue;
            bool found = false;
            for (const auto &target : bundle.targets)
                if (target.id == live.id) { found = true; break; }
            if (!found) { reason = QStringLiteral("确认批次未包含当前启用的目标"); return false; }
        }
        return true;
    }

    bool PlanningController::acceptedBundleValid(QString &reason) const {
        if (!m_confirmedBundle) { reason = QStringLiteral("尚未确认目标批次"); return false; }
        if (m_confirmedBundle->selectionRevision != m_selectionRevision) {
            reason = QStringLiteral("目标编辑后确认批次已失效，请重新确认");
            return false;
        }
        return validateBundleForCurrent(*m_confirmedBundle, reason);
    }

    bool PlanningController::targetsCanConfirm() const {
        if (m_targets.empty() || m_confirmedBundle) return m_confirmedBundle != nullptr;
        if (m_tool != SelectionTool::Browse || m_lineFitBusy || m_bandBusy ||
            m_splitWatcher.isRunning() || m_seedWatcher.isRunning() || m_bandWatcher.isRunning())
            return false;
        const QVariantMap rule = currentQualityRule();
        if (rule.value(QStringLiteral("ruleType")) == QStringLiteral("surface_geometry") &&
            rule.value(QStringLiteral("requireCoverage")).toBool())
            return false;
        bool anyEnabled = false;
        for (const auto &target : m_targets) {
            if (!target.enabled) continue;
            anyEnabled = true;
            if (target.state != GrindingTargetState::Ready || !targetIssue(target).isEmpty()) return false;
        }
        return anyEnabled;
    }

    QVariantMap PlanningController::confirmedTargetBundle() const {
        QVariantMap map;
        if (!m_confirmedBundle) return map;
        map.insert(QStringLiteral("confirmed"), true);
        map.insert(QStringLiteral("targetCount"), int(m_confirmedBundle->targets.size()));
        map.insert(QStringLiteral("selectionRevision"), QVariant::fromValue<qulonglong>(m_confirmedBundle->selectionRevision));
        map.insert(QStringLiteral("createdAt"), m_confirmedBundle->createdAt);
        map.insert(QStringLiteral("mode"), m_confirmedBundle->mode);
        map.insert(QStringLiteral("hardwareValidated"), m_confirmedBundle->hardwareValidated);
        map.insert(QStringLiteral("geometryDigest"), m_confirmedBundle->context.geometryDigest);
        QVariantList names;
        for (const auto &target : m_confirmedBundle->targets) names.push_back(target.name);
        map.insert(QStringLiteral("names"), names);
        return map;
    }

    QString PlanningController::targetsIssueSummary() const {
        if (m_targets.empty()) return QStringLiteral("尚未创建打磨目标");
        QStringList issues;
        const QVariantMap rule = currentQualityRule();
        if (rule.value(QStringLiteral("ruleType")) == QStringLiteral("surface_geometry") &&
            rule.value(QStringLiteral("requireCoverage")).toBool())
            issues << QStringLiteral("规则要求参考覆盖，缺少参考面");
        bool anyEnabled = false;
        for (const auto &target : m_targets) {
            if (!target.enabled) continue;
            anyEnabled = true;
            const QString issue = targetIssue(target);
            if (target.state != GrindingTargetState::Ready || !issue.isEmpty())
                issues << target.name + QStringLiteral("：") + (issue.isEmpty() ? grindingTargetStateName(target.state) : issue);
        }
        if (!anyEnabled) issues << QStringLiteral("没有启用的目标");
        if (m_confirmedBundle && m_confirmedBundle->selectionRevision != m_selectionRevision)
            issues << QStringLiteral("目标编辑后确认批次已失效，请重新确认");
        return issues.join(QStringLiteral("；"));
    }

    bool PlanningController::confirmTargets() {
        if (m_tool != SelectionTool::Browse || m_lineFitBusy || m_bandBusy ||
            m_splitWatcher.isRunning() || m_seedWatcher.isRunning() || m_bandWatcher.isRunning()) {
            emit selectionError(QStringLiteral("TARGET_BUSY"), QStringLiteral("存在进行中的选择或校验，暂不能确认目标批次"));
            return false;
        }
        if (!validateTargets()) {
            emit selectionError(QStringLiteral("TARGETS_NOT_READY"),
                                QStringLiteral("存在未就绪的启用目标，已阻断整批确认；可修正或禁用后重试"));
            return false;
        }
        const QVariantMap rule = currentQualityRule();
        const QString ruleType = rule.value(QStringLiteral("ruleType")).toString();
        if (ruleType != QStringLiteral("plane_reference") && ruleType != QStringLiteral("surface_geometry")) {
            emit selectionError(QStringLiteral("TARGET_RULE_INVALID"), QStringLiteral("当前质量规则集无效，不能确认"));
            return false;
        }
        if (ruleType == QStringLiteral("surface_geometry") && rule.value(QStringLiteral("requireCoverage")).toBool()) {
            emit selectionError(QStringLiteral("TARGET_RULE_REQUIRES_REFERENCE"),
                                QStringLiteral("规则要求参考覆盖，缺少参考面，不能确认目标批次"));
            return false;
        }
        const auto cloud = currentProcessedCloud();
        if (!cloud) {
            emit selectionError(QStringLiteral("TARGET_CONTEXT_INVALID"), QStringLiteral("缺少当前处理点云，无法确认目标批次"));
            return false;
        }
        ConfirmedTargetBundle bundle;
        QString error;
        bundle.context = buildGeometryContext(*cloud);
        if (!bundle.context.validate(error)) {
            emit selectionError(QStringLiteral("TARGET_CONTEXT_INVALID"), error);
            return false;
        }
        bundle.selectionRevision = m_selectionRevision ? m_selectionRevision : 1;
        bundle.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        bundle.mode = QStringLiteral("offline");
        bundle.hardwareValidated = false;
        for (const auto &target : m_targets) {
            if (!target.enabled) continue;
            if (target.state != GrindingTargetState::Ready || !targetIssue(target).isEmpty()) {
                emit selectionError(QStringLiteral("TARGETS_NOT_READY"),
                                    QStringLiteral("启用目标“%1”未就绪，整批不交接").arg(target.name));
                return false;
            }
            GrindingTarget confirmed = target;
            confirmed.state = GrindingTargetState::Confirmed;
            bundle.targets.push_back(std::move(confirmed));
        }
        if (bundle.targets.empty()) {
            emit selectionError(QStringLiteral("TARGETS_EMPTY"), QStringLiteral("没有启用的有效目标可确认"));
            return false;
        }
        if (!bundle.validate(error) || !validateBundleForCurrent(bundle, error)) {
            emit selectionError(QStringLiteral("TARGET_BUNDLE_INVALID"), error);
            return false;
        }
        m_confirmedBundle = std::make_shared<const ConfirmedTargetBundle>(bundle);
        m_confirmInvalidReason.clear();
        m_hint = QStringLiteral("已确认 %1 个启用目标（离线批次，不含运动许可；仍需区域交接）")
                     .arg(int(bundle.targets.size()));
        emit targetsChanged();
        emit selectionChanged();
        return true;
    }

    void PlanningController::invalidateTargetConfirmation(const QString &reason) {
        if (!m_confirmedBundle) return;
        m_confirmedBundle.reset();
        m_confirmInvalidReason = reason;
    }

    bool PlanningController::saveTargetFile(const QString &fileUrl) {
        const QUrl url(fileUrl);
        if (!url.isLocalFile() || url.toLocalFile().isEmpty()) {
            emit selectionError(QStringLiteral("TARGET_FILE_PATH"), QStringLiteral("请选择本地目标文件路径"));
            return false;
        }
        if (m_targets.empty()) {
            emit selectionError(QStringLiteral("TARGET_FILE_EMPTY"), QStringLiteral("没有可保存的打磨目标"));
            return false;
        }
        GrindingTargetDocument document;
        document.savedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        document.mode = QStringLiteral("offline");
        document.hardwareValidated = false;
        document.selectionRevision = m_selectionRevision;
        document.context = m_targets.front().context;
        document.targets = m_targets;
        for (auto &target : document.targets)
            if (target.state == GrindingTargetState::Confirmed) target.state = GrindingTargetState::Ready;
        QString error;
        if (!saveTargetDocumentFile(url.toLocalFile(), document, error, m_targetFileMaxBytes)) {
            emit selectionError(QStringLiteral("TARGET_FILE_SAVE_FAILED"), QStringLiteral("目标保存失败：") + error);
            m_hint = QStringLiteral("目标保存失败，请检查目标目录和写入权限");
            emit targetsChanged();
            return false;
        }
        m_hint = QStringLiteral("目标已保存：%1 个对象（不含确认批次与运动许可）").arg(int(document.targets.size()));
        emit targetsChanged();
        return true;
    }

    bool PlanningController::loadTargetFile(const QString &fileUrl) {
        const QUrl url(fileUrl);
        if (!url.isLocalFile() || url.toLocalFile().isEmpty()) {
            emit selectionError(QStringLiteral("TARGET_FILE_PATH"), QStringLiteral("请选择本地目标文件路径"));
            return false;
        }
        if (m_tool != SelectionTool::Browse || m_lineFitBusy || m_bandBusy ||
            m_splitWatcher.isRunning() || m_seedWatcher.isRunning() || m_bandWatcher.isRunning()) {
            emit selectionError(QStringLiteral("TARGET_BUSY"), QStringLiteral("存在进行中的选择或校验，暂不能恢复目标"));
            return false;
        }
        GrindingTargetDocument document;
        QString error;
        if (!loadTargetDocumentFile(url.toLocalFile(), document, error, m_targetFileMaxBytes)) {
            emit selectionError(QStringLiteral("TARGET_FILE_LOAD_FAILED"), QStringLiteral("目标读取失败：") + error);
            m_hint = QStringLiteral("目标文件无效或超限，当前目标未改变");
            return false;
        }
        const auto cloud = currentProcessedCloud();
        const GeometryContext current = cloud ? buildGeometryContext(*cloud) : GeometryContext{};
        int staleCount = 0;
        for (auto &target : document.targets) {
            const bool matches = !current.geometryDigest.isEmpty() &&
                target.context.geometryDigest == current.geometryDigest &&
                target.context.inputRevision == current.inputRevision &&
                target.context.parametersRevision == current.parametersRevision &&
                target.context.calibrationRevision == current.calibrationRevision &&
                target.context.geometryRevision == current.geometryRevision &&
                target.context.taskId == current.taskId &&
                target.context.pose == current.pose &&
                target.context.targetFrame == current.targetFrame &&
                target.context.sourceUnit == current.sourceUnit;
            if (!matches) {
                target.state = GrindingTargetState::Stale;
                if (target.kind == GrindingTargetKind::Line) invalidateLineBand(target);
                ++staleCount;
            } else {
                // 与当前数据一致也必须经过显式重新校验，不得自动就绪或确认。
                target.state = GrindingTargetState::Draft;
            }
        }
        pushTargetHistory();
        m_targets = std::move(document.targets);
        renumberTargets();
        m_selectedTargetId = m_targets.empty() ? QString() : m_targets.front().id;
        m_facePointIndices.clear();
        m_faceComponents.clear();
        m_faceComponentSummary.clear();
        m_facePointCount = 0;
        m_faceDraftCloud.reset();
        m_linePoints.clear();
        m_linePointIndices.clear();
        m_selectedLinePoint = -1;
        m_lineClosed = false;
        invalidateLineFit();
        invalidateTargetConfirmation(QStringLiteral("已从文件恢复目标，需重新校验与确认"));
        m_hint = staleCount > 0
            ? QStringLiteral("已恢复 %1 个目标；其中 %2 个与当前数据不匹配，标记待更新且不能确认")
                  .arg(int(m_targets.size())).arg(staleCount)
            : QStringLiteral("已恢复 %1 个目标；需显式重新校验与确认批次").arg(int(m_targets.size()));
        emit targetsChanged();
        emit selectionChanged();
        return true;
    }

    QVariantList PlanningController::featureCandidates() const {
        QVariantList list;
        list.reserve(int(m_featureCandidates.size()));
        for (const auto &candidate : m_featureCandidates) {
            QVariantMap item = candidate.toVariant();
            item.insert(QStringLiteral("reviewState"),
                        m_featureReview.value(candidate.id, QStringLiteral("pending")));
            list.push_back(item);
        }
        return list;
    }

    void PlanningController::setFeatureType(const QString &type) {
        if (type != QStringLiteral("parting_line") && type != QStringLiteral("burr_line")) {
            emit selectionError(QStringLiteral("FEATURE_TYPE_INVALID"),
                                QStringLiteral("未知自动识别类型：仅支持合模线或毛刺线"));
            return;
        }
        if (m_featureRequest.featureType == type) return;
        m_featureRequest.featureType = type;
        invalidateFeatureRecognition(QStringLiteral("识别类型已切换为 %1，旧候选已清除").arg(type));
    }

    bool PlanningController::featureCanRecognize() const {
        if (m_featureBusy || m_tool != SelectionTool::Browse) return false;
        FeatureLineRequest request = m_featureRequest;
        request.connectRadiusMm = m_featureConnectRadiusMm;
        request.ridgeRatio = m_featureRidgeRatio;
        request.burrHeightMm = m_featureBurrHeightMm;
        request.burrBaselineResidualMm = m_featureBurrBaselineResidualMm;
        request.minLineLengthMm = m_featureMinLineLengthMm;
        request.minSupportPoints = m_featureMinSupportPoints;
        request.maxCandidates = m_featureMaxCandidates;
        request.maxPoints = m_featureMaxPoints;
        QString error;
        if (!request.validate(error)) return false;
        return currentProcessedCloud() != nullptr;
    }

    QVariantMap PlanningController::featureSearchRange() const {
        return {{QStringLiteral("defined"), m_featureRequest.rangeDefined},
                {QStringLiteral("subsetCount"), int(m_featureRequest.searchPointIndices.size())},
                {QStringLiteral("minX"), m_featureRequest.rangeMin[0]},
                {QStringLiteral("minY"), m_featureRequest.rangeMin[1]},
                {QStringLiteral("minZ"), m_featureRequest.rangeMin[2]},
                {QStringLiteral("maxX"), m_featureRequest.rangeMax[0]},
                {QStringLiteral("maxY"), m_featureRequest.rangeMax[1]},
                {QStringLiteral("maxZ"), m_featureRequest.rangeMax[2]}};
    }

    bool PlanningController::setFeatureSearchRange(double minX, double minY, double minZ,
                                                   double maxX, double maxY, double maxZ) {
        FeatureLineRequest request = m_featureRequest;
        request.rangeMin = {{minX, minY, minZ}};
        request.rangeMax = {{maxX, maxY, maxZ}};
        request.rangeDefined = true;
        request.searchPointIndices.clear();
        QString error;
        if (!request.validate(error)) {
            emit selectionError(QStringLiteral("FEATURE_RANGE_INVALID"), error);
            return false;
        }
        m_featureRequest = request;
        invalidateFeatureRecognition(QStringLiteral("搜索范围已更新，旧候选已清除（不改写预处理 ROI）"));
        return true;
    }

    bool PlanningController::setFeatureSearchFromFace(const QString &faceId) {
        const int index = targetIndex(faceId);
        if (index < 0 || m_targets[size_t(index)].kind != GrindingTargetKind::Face) {
            emit selectionError(QStringLiteral("FEATURE_FACE_INVALID"),
                                QStringLiteral("请选择已存在的面目标作为搜索范围"));
            return false;
        }
        const std::vector<int> &indices = m_targets[size_t(index)].pointIndices;
        if (indices.empty()) {
            emit selectionError(QStringLiteral("FEATURE_FACE_EMPTY"), QStringLiteral("所选面目标没有支持点"));
            return false;
        }
        if (indices.size() > size_t(m_featureMaxPoints)) {
            emit selectionError(QStringLiteral("FEATURE_FACE_TOO_LARGE"),
                                QStringLiteral("所选面支持点数 %1 超过识别上限 %2，请缩小选面或调整上限")
                                    .arg(indices.size()).arg(m_featureMaxPoints));
            return false;
        }
        FeatureLineRequest request = m_featureRequest;
        request.searchPointIndices = indices;
        request.rangeDefined = false;
        QString error;
        if (!request.validate(error)) {
            emit selectionError(QStringLiteral("FEATURE_RANGE_INVALID"), error);
            return false;
        }
        m_featureRequest = request;
        invalidateFeatureRecognition(QStringLiteral("搜索范围已复用面目标“%1”的 %2 个支持点，旧候选已清除")
                                         .arg(m_targets[size_t(index)].name).arg(indices.size()));
        return true;
    }

    void PlanningController::clearFeatureSearchRange() {
        m_featureRequest.rangeDefined = false;
        m_featureRequest.searchPointIndices.clear();
        invalidateFeatureRecognition(QStringLiteral("搜索范围已清除，旧候选已清除"));
    }

    void PlanningController::invalidateFeatureRecognition(const QString &reason) {
        const bool hadWork = m_featureBusy || !m_featureCandidates.empty() || !m_featureReview.isEmpty();
        if (m_featureCancel) m_featureCancel->store(true);
        if (m_featureBusy) ++m_featureRequestId;
        m_featureCandidates.clear();
        m_featureReview.clear();
        m_featureCloudDigest.clear();
        m_featureContext = GeometryContext{};
        if (m_featureBusy) {
            // 取消在途请求，结果回调仍会到达并清除忙碌标记；不发布任何旧候选。
            if (m_featureMessage.startsWith(QStringLiteral("正在自动识别")))
                m_featureMessage = reason.isEmpty() ? QStringLiteral("识别已取消") : reason;
        } else if (hadWork || !reason.isEmpty()) {
            m_featureMessage = reason;
        }
        if (hadWork || !reason.isEmpty()) emit featureRecognitionChanged();
    }

    bool PlanningController::startFeatureRecognition() {
        if (m_featureBusy) {
            emit selectionError(QStringLiteral("FEATURE_BUSY"), QStringLiteral("自动识别正在进行，请等待或取消"));
            return false;
        }
        if (m_tool != SelectionTool::Browse) {
            emit selectionError(QStringLiteral("FEATURE_TOOL_ACTIVE"),
                                QStringLiteral("请先完成或取消当前选择/编辑工具，再开始自动识别"));
            return false;
        }
        if ((m_perception && m_perception->busy()) || (m_camera && m_camera->busy())) {
            emit selectionError(QStringLiteral("FEATURE_INPUT_BUSY"),
                                QStringLiteral("点云处理或相机仍在运行，请稍后再识别"));
            return false;
        }
        const auto cloud = currentProcessedCloud();
        if (!cloud) {
            emit selectionError(QStringLiteral("FEATURE_NO_CLOUD"), QStringLiteral("当前没有可用处理点云"));
            return false;
        }
        FeatureLineRequest request = m_featureRequest;
        request.connectRadiusMm = m_featureConnectRadiusMm;
        request.ridgeRatio = m_featureRidgeRatio;
        request.burrHeightMm = m_featureBurrHeightMm;
        request.burrBaselineResidualMm = m_featureBurrBaselineResidualMm;
        request.minLineLengthMm = m_featureMinLineLengthMm;
        request.minSupportPoints = m_featureMinSupportPoints;
        request.maxCandidates = m_featureMaxCandidates;
        request.maxPoints = m_featureMaxPoints;
        request.maxChecks = 20000000;
        QString error;
        if (!request.validate(error)) {
            m_featureMessage = error;
            emit selectionError(QStringLiteral("FEATURE_REQUEST_INVALID"), error);
            emit featureRecognitionChanged();
            return false;
        }
        const GeometryContext context = buildGeometryContext(*cloud);
        if (!context.validate(error)) {
            emit selectionError(QStringLiteral("TARGET_CONTEXT_INVALID"), error);
            return false;
        }
        const quint64 requestId = ++m_featureRequestId;
        auto cancel = std::make_shared<std::atomic_bool>(false);
        m_featureCancel = cancel;
        m_featureContext = context;
        m_featureCloudDigest = pointCloudDigest(*cloud);
        m_featureCandidates.clear();
        m_featureReview.clear();
        m_featureBusy = true;
        m_featureMessage = QStringLiteral("正在自动识别（%1，搜索点集有界）…").arg(request.featureType);
        emit featureRecognitionChanged();
        m_featureWatcher.setFuture(QtConcurrent::run(
            [cloud, context, request, requestId, cancel]() {
                return std::make_shared<FeatureLineResult>(
                    detectFeatureLines(*cloud, context, request, requestId, cancel));
            }));
        return true;
    }

    void PlanningController::cancelFeatureRecognition() {
        if (!m_featureBusy) {
            m_featureMessage = QStringLiteral("当前没有进行中的自动识别");
            emit featureRecognitionChanged();
            return;
        }
        if (m_featureCancel) m_featureCancel->store(true);
        ++m_featureRequestId;
        m_featureMessage = QStringLiteral("正在取消自动识别…");
        emit featureRecognitionChanged();
    }

    void PlanningController::clearFeatureCandidates() {
        if (m_featureBusy) {
            if (m_featureCancel) m_featureCancel->store(true);
            ++m_featureRequestId;
            m_featureCandidates.clear();
            m_featureReview.clear();
            m_featureMessage = QStringLiteral("已取消识别并清空候选");
            emit featureRecognitionChanged();
            return;
        }
        const bool had = !m_featureCandidates.empty() || !m_featureReview.isEmpty() || !m_featureMessage.isEmpty();
        m_featureCandidates.clear();
        m_featureReview.clear();
        m_featureMessage = QStringLiteral("候选已清空");
        if (had) emit featureRecognitionChanged();
    }

    void PlanningController::handleFeatureRecognitionFinished() {
        const auto result = m_featureWatcher.result();
        m_featureBusy = false;
        if (!result) { emit featureRecognitionChanged(); return; }
        if (result->requestId != m_featureRequestId || result->cancelled) {
            if (m_featureMessage.startsWith(QStringLiteral("正在自动识别")) ||
                m_featureMessage.startsWith(QStringLiteral("正在取消")))
                m_featureMessage = QStringLiteral("自动识别已取消或结果已失效，未发布候选");
            emit featureRecognitionChanged();
            return;
        }
        if (!result->ok) {
            m_featureMessage = result->error.isEmpty() ? QStringLiteral("自动识别失败") : result->error;
            emit featureRecognitionChanged();
            return;
        }
        const auto cloud = currentProcessedCloud();
        if (!cloud || pointCloudDigest(*cloud) != m_featureCloudDigest) {
            m_featureMessage = QStringLiteral("识别期间点云已变化，旧候选已丢弃，请重新识别");
            emit featureRecognitionChanged();
            return;
        }
        m_featureCandidates = result->candidates;
        m_featureReview.clear();
        for (const auto &candidate : m_featureCandidates)
            m_featureReview.insert(candidate.id, QStringLiteral("pending"));
        if (m_featureCandidates.empty()) {
            m_featureMessage = QStringLiteral("未识别到候选（未生成示例线）；请检查类型、搜索范围或补充数据");
        } else {
            m_featureMessage = (result->truncated ? QStringLiteral("候选超过上限已截断为 ")
                                                  : QStringLiteral("识别到 "))
                               + QString::number(m_featureCandidates.size())
                               + QStringLiteral(" 个候选（几何证据排序，非缺陷概率；需逐条审核）");
        }
        m_hint = m_featureMessage;
        emit featureRecognitionChanged();
    }

    bool PlanningController::acceptFeatureCandidate(const QString &candidateId) {
        if (m_lineFitBusy) {
            emit selectionError(QStringLiteral("TARGET_BUSY"), QStringLiteral("整段贴面校验进行中，请稍候"));
            return false;
        }
        auto it = std::find_if(m_featureCandidates.begin(), m_featureCandidates.end(),
                               [&candidateId](const FeatureCandidate &candidate) {
                                   return candidate.id == candidateId;
                               });
        if (it == m_featureCandidates.end()) {
            emit selectionError(QStringLiteral("FEATURE_CANDIDATE_NOT_FOUND"), QStringLiteral("候选编号不存在或已清空"));
            return false;
        }
        const QString review = m_featureReview.value(candidateId, QStringLiteral("pending"));
        if (review == QStringLiteral("excluded")) {
            emit selectionError(QStringLiteral("FEATURE_CANDIDATE_EXCLUDED"), QStringLiteral("候选已排除，不能再接受"));
            return false;
        }
        if (review == QStringLiteral("accepted")) {
            emit selectionError(QStringLiteral("FEATURE_CANDIDATE_ACCEPTED"), QStringLiteral("候选已接受并进入线草稿"));
            return false;
        }
        const auto cloud = currentProcessedCloud();
        if (!cloud || m_featureCloudDigest.isEmpty() || pointCloudDigest(*cloud) != m_featureCloudDigest) {
            emit selectionError(QStringLiteral("FEATURE_CANDIDATE_STALE"),
                                QStringLiteral("候选绑定的点云已变化，请重新识别后再接受"));
            return false;
        }
        const GeometryContext current = buildGeometryContext(*cloud);
        if (m_featureContext.pose != current.pose ||
            m_featureContext.sourceFrame != current.sourceFrame ||
            m_featureContext.sourceUnit != current.sourceUnit ||
            m_featureContext.targetFrame != current.targetFrame ||
            m_featureContext.geometryDigest != current.geometryDigest) {
            emit selectionError(QStringLiteral("FEATURE_CANDIDATE_STALE"),
                                QStringLiteral("候选绑定的坐标/夹具/处理版本已变化，请重新识别"));
            return false;
        }
        std::vector<std::array<double, 3>> sourcePoints;
        sourcePoints.reserve(it->controlPoints.size());
        for (const auto &point : it->controlPoints)
            sourcePoints.push_back(grindingTransformPoint(m_featureContext, point, true));
        if (sourcePoints.size() < 2) {
            emit selectionError(QStringLiteral("FEATURE_CANDIDATE_INVALID"), QStringLiteral("候选控制点不足"));
            return false;
        }
        m_linePoints = sourcePoints;
        m_linePointIndices.clear();
        m_selectedLinePoint = -1;
        m_lineClosed = false;
        m_lineDraftCloud = cloud;
        // 保留自动来源与候选编号：提交目标时写入 source=auto/candidateId，仍走同样质量规则。
        m_lineDraftAuto = true;
        m_lineDraftCandidateId = candidateId;
        invalidateLineFit();
        m_featureReview.insert(candidateId, QStringLiteral("accepted"));
        setTool(SelectionTool::LineManual,
                QStringLiteral("已接受自动候选 %1：可插点/移点/删除/截取，完成后重新校验并提交").arg(candidateId));
        m_featureMessage = QStringLiteral("已接受候选 %1（保留自动来源），正在整段贴面校验；不自动确认批次")
                               .arg(candidateId);
        emit featureRecognitionChanged();
        return finishSelectionTool();
    }

    bool PlanningController::excludeFeatureCandidate(const QString &candidateId) {
        auto it = std::find_if(m_featureCandidates.begin(), m_featureCandidates.end(),
                               [&candidateId](const FeatureCandidate &candidate) {
                                   return candidate.id == candidateId;
                               });
        if (it == m_featureCandidates.end()) {
            emit selectionError(QStringLiteral("FEATURE_CANDIDATE_NOT_FOUND"), QStringLiteral("候选编号不存在或已清空"));
            return false;
        }
        const QString review = m_featureReview.value(candidateId, QStringLiteral("pending"));
        if (review == QStringLiteral("accepted")) {
            emit selectionError(QStringLiteral("FEATURE_CANDIDATE_ACCEPTED"),
                                QStringLiteral("候选已接受并进入线草稿；请取消或完成草稿后再处理"));
            return false;
        }
        if (review == QStringLiteral("excluded")) return true;
        m_featureReview.insert(candidateId, QStringLiteral("excluded"));
        m_featureMessage = QStringLiteral("候选 %1 已排除，不参与目标交接").arg(candidateId);
        emit featureRecognitionChanged();
        return true;
    }

    bool PlanningController::trimFeatureCandidate(const QString &candidateId, int fromIndex, int toIndex) {
        auto it = std::find_if(m_featureCandidates.begin(), m_featureCandidates.end(),
                               [&candidateId](const FeatureCandidate &candidate) {
                                   return candidate.id == candidateId;
                               });
        if (it == m_featureCandidates.end()) {
            emit selectionError(QStringLiteral("FEATURE_CANDIDATE_NOT_FOUND"), QStringLiteral("候选编号不存在或已清空"));
            return false;
        }
        const QString review = m_featureReview.value(candidateId, QStringLiteral("pending"));
        if (review == QStringLiteral("accepted")) {
            emit selectionError(QStringLiteral("FEATURE_CANDIDATE_ACCEPTED"),
                                QStringLiteral("候选已接受为草稿；请在草稿中删除/移点或撤销后截取"));
            return false;
        }
        if (review == QStringLiteral("excluded")) {
            emit selectionError(QStringLiteral("FEATURE_CANDIDATE_EXCLUDED"), QStringLiteral("候选已排除，不能截取"));
            return false;
        }
        if (fromIndex < 0 || toIndex < fromIndex || toIndex >= int(it->controlPoints.size()) ||
            toIndex - fromIndex + 1 < 2) {
            emit selectionError(QStringLiteral("FEATURE_TRIM_INVALID"),
                                QStringLiteral("截取区间非法：需保留至少两个按顺序的控制点"));
            return false;
        }
        std::vector<std::array<double, 3>> sliced(it->controlPoints.begin() + fromIndex,
                                                  it->controlPoints.begin() + toIndex + 1);
        double length = 0.0, maxStep = 0.0;
        for (size_t i = 1; i < sliced.size(); ++i) {
            const double dx = sliced[i][0] - sliced[i - 1][0];
            const double dy = sliced[i][1] - sliced[i - 1][1];
            const double dz = sliced[i][2] - sliced[i - 1][2];
            const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (d < 1e-9) {
                emit selectionError(QStringLiteral("FEATURE_TRIM_DUPLICATE"),
                                    QStringLiteral("截取后包含重复相邻控制点"));
                return false;
            }
            length += d;
            maxStep = std::max(maxStep, d);
        }
        if (length < 0.1) {
            emit selectionError(QStringLiteral("FEATURE_TRIM_SHORT"), QStringLiteral("截取后线段过短"));
            return false;
        }
        const double dx = sliced.back()[0] - sliced.front()[0];
        const double dy = sliced.back()[1] - sliced.front()[1];
        const double dz = sliced.back()[2] - sliced.front()[2];
        const double straightness = qBound(0.0, std::sqrt(dx * dx + dy * dy + dz * dz) / length, 1.0);
        const double continuity = 1.0 - qBound(0.0, maxStep / qMax(0.05, m_featureConnectRadiusMm), 1.0);
        it->controlPoints = std::move(sliced);
        it->lengthMm = length;
        it->maxGapMm = maxStep;
        it->supportPoints = int(it->controlPoints.size());
        it->score = qBound(0.0, 0.55 * it->evidenceStrength + 0.25 * straightness + 0.20 * continuity, 1.0);
        QString error;
        if (!it->validate(error)) {
            emit selectionError(QStringLiteral("FEATURE_CANDIDATE_INVALID"), error);
            return false;
        }
        m_featureReview.insert(candidateId, QStringLiteral("pending"));
        m_featureMessage = QStringLiteral("候选 %1 已截取控制点 %2–%3，需重新审核后接受")
                               .arg(candidateId).arg(fromIndex).arg(toIndex);
        emit featureRecognitionChanged();
        return true;
    }

PlanningController::PlanningController(QObject *parent) : QObject(parent)
{
    connect(&m_splitWatcher, &QFutureWatcher<std::shared_ptr<FaceComponentSplit>>::finished,
            this, &PlanningController::handleSplitFinished);
    connect(&m_seedWatcher, &QFutureWatcher<std::shared_ptr<FaceSeedExpansion>>::finished,
            this, &PlanningController::handleSeedFinished);
    connect(&m_lineWatcher, &QFutureWatcher<std::shared_ptr<LineFitResult>>::finished,
            this, &PlanningController::handleLineFitFinished);
    connect(&m_bandWatcher, &QFutureWatcher<std::shared_ptr<LineBandResult>>::finished,
            this, &PlanningController::handleLineBandFinished);
    connect(&m_featureWatcher, &QFutureWatcher<std::shared_ptr<FeatureLineResult>>::finished,
            this, &PlanningController::handleFeatureRecognitionFinished);
    connect(this, &PlanningController::pathPlanChanged, this, &PlanningController::invalidateOfflinePreview);
    connect(this, &PlanningController::toolPoseChanged, this, &PlanningController::invalidateOfflinePreview);
    connect(this, &PlanningController::jointPathChanged, this, &PlanningController::invalidateOfflinePreview);
    connect(&m_pathWatcher, &QFutureWatcher<GrindingPathPlan>::finished,
            this, &PlanningController::handlePathPlanningFinished);
    connect(&m_toolPoseWatcher, &QFutureWatcher<GrindingToolPosePlan>::finished,
            this, &PlanningController::handleToolPoseFinished);
    connect(this, &PlanningController::pathPlanChanged, this, [this] {
        if (m_hasToolPosePlan || m_toolPoseBusy)
            invalidateToolPoses(QStringLiteral("路径结果已变化，需重新生成工具位姿"));
    });
    connect(&m_jointPathWatcher, &QFutureWatcher<Kr210JointPathResult>::finished,
            this, &PlanningController::handleJointPathFinished);
    connect(this, &PlanningController::toolPoseChanged, this, [this] {
        if (m_hasJointPathPlan || m_jointPathBusy)
            invalidateJointPath(QStringLiteral("工具位姿已变化，需重新求解关节路径"));
    });
    // 目标/批次、规划输入或工艺参数变化均使当前离线路径结果与下游确认失效。
    connect(this, &PlanningController::targetsChanged, this, [this] {
        invalidatePathPlan(QStringLiteral("目标或确认批次已变化"));
    });
    connect(this, &PlanningController::planningInputChanged, this, [this] {
        invalidatePathPlan(QStringLiteral("规划输入已变化"));
    });
    for (auto signal : {&PlanningController::pathTypeChanged, &PlanningController::toolDiameterChanged,
                        &PlanningController::overlapRatioChanged, &PlanningController::pathSpacingChanged,
                        &PlanningController::targetForceChanged, &PlanningController::maxForceChanged,
                        &PlanningController::sandingSpeedChanged, &PlanningController::spindleSpeedChanged,
                        &PlanningController::toolTiltAngleChanged, &PlanningController::normalOffsetChanged})
        connect(this, signal, this, [this] { invalidatePathPlan(QStringLiteral("工艺参数已变化")); });
    loadConfiguration();
}

void PlanningController::loadConfiguration(const QString &path)
{
    ConfigDocument document;
    if (path.isEmpty())
    {
        document = ConfigLoader::load(QStringLiteral("device.yaml"));
    }
    else
    {
        QString error;
        if (!document.loadFile(path, &error))
            qWarning().noquote() << "[config] device.yaml:" << error;
    }
    if (!document.isLoaded())
    {
        qWarning().noquote() << "[config] 未读取 sanding 段，工艺参数保持安全默认";
        return;
    }

    const QSettings settings;
    const QString pathType = ConfigLoader::resolveString(
        QStringLiteral("SANDING_PATH_TYPE"), settings, QStringLiteral("process/pathType"),
        document, QStringLiteral("sanding.path_type"), m_pathType);
    const double toolDiameter = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_TOOL_DIAMETER_MM"), settings,
        QStringLiteral("process/toolDiameterMm"), document,
        QStringLiteral("sanding.tool_diameter_mm"), m_toolDiameter, 1.0, 500.0);
    const double overlap = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_OVERLAP_RATIO"), settings,
        QStringLiteral("process/overlapRatio"), document,
        QStringLiteral("sanding.overlap_ratio"), m_overlapRatio, 0.0, 95.0);
    const double spacing = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_PATH_SPACING_MM"), settings,
        QStringLiteral("process/pathSpacingMm"), document,
        QStringLiteral("sanding.path_spacing_mm"), m_pathSpacing, 0.0, 500.0);
    const double speed = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_SPEED_MM_S"), settings,
        QStringLiteral("process/sandingSpeedMmS"), document,
        QStringLiteral("sanding.sanding_speed_mm_s"), m_sandingSpeed, 0.1, 2000.0);
    const double tilt = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_TOOL_TILT_DEG"), settings,
        QStringLiteral("process/toolTiltDeg"), document,
        QStringLiteral("sanding.tool_tilt_deg"), m_toolTiltAngle, -90.0, 90.0);
    const double offset = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_NORMAL_OFFSET_MM"), settings,
        QStringLiteral("process/normalOffsetMm"), document,
        QStringLiteral("sanding.normal_offset_mm"), m_normalOffset, -100.0, 100.0);

    // 力值以 force_sensor 段为单一来源，规划侧只读取限值。
    double maxForce = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_MAX_FORCE_N"), settings,
        QStringLiteral("process/maxForceN"), document,
        QStringLiteral("force_sensor.max_force_n"), m_maxForce, 0.001, 1000.0);
    const double defaultTarget = qMin(30.0, maxForce);
    const double targetForce = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_TARGET_FORCE_N"), settings,
        QStringLiteral("process/targetForceN"), document,
        QStringLiteral("force_sensor.target_force_n"), defaultTarget, 0.0, maxForce);

    int minRpm = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_SPINDLE_MIN_RPM"), settings,
        QStringLiteral("process/spindleMinRpm"), document,
        QStringLiteral("spindle.min_rpm"), 0, 0, 60000);
    int maxRpm = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_SPINDLE_MAX_RPM"), settings,
        QStringLiteral("process/spindleMaxRpm"), document,
        QStringLiteral("spindle.max_rpm"), 24000, 1, 60000);
    if (minRpm >= maxRpm)
    {
        qWarning().noquote() << "[config] spindle 转速范围倒置，采用内置默认";
        minRpm = 0;
        maxRpm = 24000;
    }
    const int rpm = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_SPINDLE_RPM"), settings,
        QStringLiteral("process/spindleRpm"), document,
        QStringLiteral("spindle.rpm"), qBound(minRpm, 6000, maxRpm), minRpm, maxRpm);

    if (!pathType.isEmpty() && pathType.size() <= 32)
        m_pathType = pathType;
    else
        qWarning().noquote() << "[config] sanding.path_type 非法，保留原值";
    m_toolDiameter = toolDiameter;
    m_overlapRatio = overlap;
    m_pathSpacing = spacing;
    m_sandingSpeed = speed;
    m_toolTiltAngle = tilt;
    m_normalOffset = offset;
    m_maxForce = maxForce;
    m_targetForce = targetForce;
    m_spindleSpeed = rpm;
    // 选择/拾取与线工艺参数属于界面交互配置，单独读取 ui.yaml；
    // 缺失时保留内置默认，不影响设备参数。
    ConfigDocument uiDocument;
    {
        QString uiError;
        uiDocument = ConfigLoader::load(QStringLiteral("ui.yaml"), &uiError);
        if (!uiDocument.isLoaded())
            qWarning().noquote() << "[config] 未读取 ui.yaml 选择参数：" << uiError;
    }
    m_faceConnectRadiusMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_FACE_CONNECT_RADIUS_MM"), settings,
        QStringLiteral("selection/faceConnectRadiusMm"), uiDocument,
        QStringLiteral("faceConnectRadiusMm"), m_faceConnectRadiusMm, 0.1, 50.0);
    m_faceMinComponentPoints = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_FACE_MIN_COMPONENT_POINTS"), settings,
        QStringLiteral("selection/faceMinComponentPoints"), uiDocument,
        QStringLiteral("faceMinComponentPoints"), m_faceMinComponentPoints, 1, 100000);
    m_faceMaxComponents = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_FACE_MAX_COMPONENTS"), settings,
        QStringLiteral("selection/faceMaxComponents"), uiDocument,
        QStringLiteral("faceMaxComponents"), m_faceMaxComponents, 1, 256);
    m_faceAreaCellMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_FACE_AREA_CELL_MM"), settings,
        QStringLiteral("selection/faceAreaCellMm"), uiDocument,
        QStringLiteral("faceAreaCellMm"), m_faceAreaCellMm, 0.05, 20.0);
    m_faceAreaMaxResidualMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_FACE_AREA_MAX_RESIDUAL_MM"), settings,
        QStringLiteral("selection/faceAreaMaxResidualMm"), uiDocument,
        QStringLiteral("faceAreaMaxResidualMm"), m_faceAreaMaxResidualMm, 0.01, 100.0);
    m_seedMaxNormalDeg = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_FACE_SEED_MAX_NORMAL_DEG"), settings,
        QStringLiteral("selection/faceSeedMaxNormalDeg"), uiDocument,
        QStringLiteral("faceSeedMaxNormalDeg"), m_seedMaxNormalDeg, 1.0, 180.0);
    m_seedMinNeighbors = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_FACE_SEED_MIN_NEIGHBORS"), settings,
        QStringLiteral("selection/faceSeedMinNeighbors"), uiDocument,
        QStringLiteral("faceSeedMinNeighbors"), m_seedMinNeighbors, 0, 64);
    m_seedBoundaryRatio = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_FACE_SEED_BOUNDARY_RATIO"), settings,
        QStringLiteral("selection/faceSeedBoundaryRatio"), uiDocument,
        QStringLiteral("faceSeedBoundaryRatio"), m_seedBoundaryRatio, 0.05, 1.0);
    m_seedMaxPoints = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_FACE_SEED_MAX_POINTS"), settings,
        QStringLiteral("selection/faceSeedMaxPoints"), uiDocument,
        QStringLiteral("faceSeedMaxPoints"), m_seedMaxPoints, 1000, 500000);
    m_lineSampleStepMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_LINE_SAMPLE_STEP_MM"), settings,
        QStringLiteral("selection/lineSampleStepMm"), uiDocument,
        QStringLiteral("lineSampleStepMm"), m_lineSampleStepMm, 0.1, 20.0);
    m_lineMaxProjectionMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_LINE_MAX_PROJECTION_MM"), settings,
        QStringLiteral("selection/lineMaxProjectionMm"), uiDocument,
        QStringLiteral("lineMaxProjectionMm"), m_lineMaxProjectionMm, 0.1, 20.0);
    m_lineMaxGapMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_LINE_MAX_GAP_MM"), settings,
        QStringLiteral("selection/lineMaxGapMm"), uiDocument,
        QStringLiteral("lineMaxGapMm"), m_lineMaxGapMm, 0.1, 50.0);
    m_lineMaxNormalDeg = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_LINE_MAX_NORMAL_DEG"), settings,
        QStringLiteral("selection/lineMaxNormalDeg"), uiDocument,
        QStringLiteral("lineMaxNormalDeg"), m_lineMaxNormalDeg, 1.0, 180.0);
    m_lineMinNeighbors = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_LINE_MIN_NEIGHBORS"), settings,
        QStringLiteral("selection/lineMinNeighbors"), uiDocument,
        QStringLiteral("lineMinNeighbors"), m_lineMinNeighbors, 0, 64);
    m_lineWidthMinMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_LINE_WIDTH_MIN_MM"), settings,
        QStringLiteral("selection/lineWidthMinMm"), uiDocument,
        QStringLiteral("lineWidthMinMm"), m_lineWidthMinMm, 0.01, 500.0);
    m_lineWidthMaxMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_LINE_WIDTH_MAX_MM"), settings,
        QStringLiteral("selection/lineWidthMaxMm"), uiDocument,
        QStringLiteral("lineWidthMaxMm"), m_lineWidthMaxMm, 0.02, kMaxLineWidthMm);
    if (m_lineWidthMinMm >= m_lineWidthMaxMm) {
        qWarning().noquote() << "[config] 线宽范围倒置，采用内置默认 0.5–200.0 mm";
        m_lineWidthMinMm = 0.5;
        m_lineWidthMaxMm = 200.0;
    }
    m_lineWidthRequired = ConfigLoader::resolveBool(
        QStringLiteral("SANDING_LINE_WIDTH_REQUIRED"), settings,
        QStringLiteral("selection/lineWidthRequired"), uiDocument,
        QStringLiteral("lineWidthRequired"), m_lineWidthRequired);
    m_lineBandToleranceMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_LINE_BAND_TOLERANCE_MM"), settings,
        QStringLiteral("selection/lineBandToleranceMm"), uiDocument,
        QStringLiteral("lineBandToleranceMm"), m_lineBandToleranceMm, 0.05, 20.0);
    m_lineBandMaxSamples = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_LINE_BAND_MAX_SAMPLES"), settings,
        QStringLiteral("selection/lineBandMaxSamples"), uiDocument,
        QStringLiteral("lineBandMaxSamples"), m_lineBandMaxSamples, 10, 20000);
    m_targetFileMaxBytes = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_TARGET_FILE_MAX_BYTES"), settings,
        QStringLiteral("selection/targetFileMaxBytes"), uiDocument,
        QStringLiteral("targetFileMaxBytes"), int(m_targetFileMaxBytes),
        65536, int(kMaxTargetFileBytes));
    m_featureConnectRadiusMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_FEATURE_CONNECT_RADIUS_MM"), settings,
        QStringLiteral("selection/featureConnectRadiusMm"), uiDocument,
        QStringLiteral("featureConnectRadiusMm"), m_featureConnectRadiusMm, 0.05, 20.0);
    m_featureRidgeRatio = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_FEATURE_RIDGE_RATIO"), settings,
        QStringLiteral("selection/featureRidgeRatio"), uiDocument,
        QStringLiteral("featureRidgeRatio"), m_featureRidgeRatio, 1e-4, 1.0);
    m_featureBurrHeightMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_FEATURE_BURR_HEIGHT_MM"), settings,
        QStringLiteral("selection/featureBurrHeightMm"), uiDocument,
        QStringLiteral("featureBurrHeightMm"), m_featureBurrHeightMm, 0.001, 1000.0);
    m_featureBurrBaselineResidualMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_FEATURE_BURR_BASELINE_RESIDUAL_MM"), settings,
        QStringLiteral("selection/featureBurrBaselineResidualMm"), uiDocument,
        QStringLiteral("featureBurrBaselineResidualMm"), m_featureBurrBaselineResidualMm, 0.001, 1000.0);
    m_featureMinLineLengthMm = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_FEATURE_MIN_LINE_LENGTH_MM"), settings,
        QStringLiteral("selection/featureMinLineLengthMm"), uiDocument,
        QStringLiteral("featureMinLineLengthMm"), m_featureMinLineLengthMm, 0.1, 10000.0);
    m_featureMinSupportPoints = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_FEATURE_MIN_SUPPORT_POINTS"), settings,
        QStringLiteral("selection/featureMinSupportPoints"), uiDocument,
        QStringLiteral("featureMinSupportPoints"), m_featureMinSupportPoints, 3, 100000);
    m_featureMaxCandidates = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_FEATURE_MAX_CANDIDATES"), settings,
        QStringLiteral("selection/featureMaxCandidates"), uiDocument,
        QStringLiteral("featureMaxCandidates"), m_featureMaxCandidates, 1, kMaxFeatureCandidates);
    m_featureMaxPoints = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_FEATURE_MAX_POINTS"), settings,
        QStringLiteral("selection/featureMaxPoints"), uiDocument,
        QStringLiteral("featureMaxPoints"), m_featureMaxPoints,
        m_featureMinSupportPoints, kMaxFeaturePoints);
    // V1.16 路径规划工具/过渡/曲面校验参数（离线，不含设备限值）。
    {
        ConfigDocument pathDocument = document;
        const auto read = [&](const QString &env, const QString &qs, const QString &key,
                              double fallback, double minV, double maxV) {
            return ConfigLoader::resolveDouble(env, settings, qs, pathDocument,
                                               QStringLiteral("sanding.") + key, fallback, minV, maxV);
        };
        const auto readIntCfg = [&](const QString &env, const QString &qs, const QString &key,
                                    int fallback, int minV, int maxV) {
            return ConfigLoader::resolveInt(env, settings, qs, pathDocument,
                                            QStringLiteral("sanding.") + key, fallback, minV, maxV);
        };
        m_pathTool.toolDiameterMm = m_toolDiameter;
        m_pathTool.overlapRatio = qBound(0.0, m_overlapRatio / 100.0, 0.999);
        m_pathTool.effectiveWidthMm = read(QStringLiteral("SANDING_PATH_EFFECTIVE_WIDTH_MM"),
                                           QStringLiteral("path/effectiveWidthMm"),
                                           QStringLiteral("effective_width_mm"),
                                           m_pathTool.effectiveWidthMm, 0.01, 1000.0);
        m_pathTool.edgeMarginMm = read(QStringLiteral("SANDING_PATH_EDGE_MARGIN_MM"),
                                       QStringLiteral("path/edgeMarginMm"),
                                       QStringLiteral("edge_margin_mm"),
                                       m_pathTool.edgeMarginMm, 0.0, 500.0);
        m_pathTool.passes = readIntCfg(QStringLiteral("SANDING_PATH_PASSES"),
                                       QStringLiteral("path/passes"),
                                       QStringLiteral("path_passes"),
                                       m_pathTool.passes, 1, kMaxLinePasses);
        m_pathTool.recipeId = ConfigLoader::resolveString(
            QStringLiteral("SANDING_PATH_RECIPE_ID"), settings,
            QStringLiteral("path/recipeId"), pathDocument,
            QStringLiteral("sanding.path_recipe_id"), m_pathTool.recipeId);
        m_pathTool.recipeVersion = ConfigLoader::resolveString(
            QStringLiteral("SANDING_PATH_RECIPE_VERSION"), settings,
            QStringLiteral("path/recipeVersion"), pathDocument,
            QStringLiteral("sanding.path_recipe_version"), m_pathTool.recipeVersion);
        m_pathTransition.approachMm = read(QStringLiteral("SANDING_PATH_APPROACH_MM"),
                                          QStringLiteral("path/approachMm"),
                                          QStringLiteral("path_approach_mm"),
                                          m_pathTransition.approachMm, 0.01, 5000.0);
        m_pathTransition.retractMm = read(QStringLiteral("SANDING_PATH_RETRACT_MM"),
                                         QStringLiteral("path/retractMm"),
                                         QStringLiteral("path_retract_mm"),
                                         m_pathTransition.retractMm, 0.01, 5000.0);
        m_pathTransition.clearanceMm = read(QStringLiteral("SANDING_PATH_CLEARANCE_MM"),
                                           QStringLiteral("path/clearanceMm"),
                                           QStringLiteral("path_clearance_mm"),
                                           m_pathTransition.clearanceMm, 0.01, 5000.0);
        m_pathBoundaryCellMm = read(QStringLiteral("SANDING_PATH_BOUNDARY_CELL_MM"),
                                    QStringLiteral("path/boundaryCellMm"),
                                    QStringLiteral("path_boundary_cell_mm"),
                                    m_pathBoundaryCellMm, 0.05, 50.0);
        m_pathLineResampleStepMm = read(QStringLiteral("SANDING_PATH_RESAMPLE_STEP_MM"),
                                        QStringLiteral("path/resampleStepMm"),
                                        QStringLiteral("path_resample_step_mm"),
                                        m_pathLineResampleStepMm, 0.05, 100.0);
        m_pathSurfaceToleranceMm = read(QStringLiteral("SANDING_PATH_SURFACE_TOLERANCE_MM"),
                                        QStringLiteral("path/surfaceToleranceMm"),
                                        QStringLiteral("path_surface_tolerance_mm"),
                                        m_pathSurfaceToleranceMm, 0.001, 100.0);
        m_pathNormalNeighborRadiusMm = read(QStringLiteral("SANDING_PATH_NORMAL_RADIUS_MM"),
                                            QStringLiteral("path/normalNeighborRadiusMm"),
                                            QStringLiteral("path_normal_neighbor_radius_mm"),
                                            m_pathNormalNeighborRadiusMm, 0.01, 100.0);
        m_pathMaxNormalAngleDeg = read(QStringLiteral("SANDING_PATH_MAX_NORMAL_ANGLE_DEG"),
                                       QStringLiteral("path/maxNormalAngleDeg"),
                                       QStringLiteral("path_max_normal_angle_deg"),
                                       m_pathMaxNormalAngleDeg, 0.0, 180.0);
        m_pathMinNeighbors = readIntCfg(QStringLiteral("SANDING_PATH_MIN_NEIGHBORS"),
                                        QStringLiteral("path/minNeighbors"),
                                        QStringLiteral("path_min_neighbors"),
                                        m_pathMinNeighbors, 1, 64);
        m_pathSnapToleranceMm = read(QStringLiteral("SANDING_PATH_SNAP_TOLERANCE_MM"),
                                     QStringLiteral("path/snapToleranceMm"),
                                     QStringLiteral("path_snap_tolerance_mm"),
                                     m_pathSnapToleranceMm, 0.001, 100.0);
        m_pathMaxChecks = readIntCfg(QStringLiteral("SANDING_PATH_MAX_CHECKS"),
                                     QStringLiteral("path/maxChecks"),
                                     QStringLiteral("path_max_checks"),
                                     int(std::min<qint64>(m_pathMaxChecks, std::numeric_limits<int>::max())),
                                     1000, std::numeric_limits<int>::max());
        // V1.17 工具姿态/工件定位配置。
        m_toolPoseTool.tiltDeg = read(QStringLiteral("SANDING_TOOL_POSE_TILT_DEG"),
            QStringLiteral("toolPose/tiltDeg"), QStringLiteral("tool_pose_tilt_deg"), m_toolPoseTool.tiltDeg, -89.0, 89.0);
        m_toolPoseTool.toolOffsetMm = read(QStringLiteral("SANDING_TOOL_POSE_OFFSET_MM"),
            QStringLiteral("toolPose/toolOffsetMm"), QStringLiteral("tool_pose_offset_mm"), m_toolPoseTool.toolOffsetMm, 0.01, 2000.0);
        m_toolPoseTool.wearOffsetMm = read(QStringLiteral("SANDING_TOOL_POSE_WEAR_MM"),
            QStringLiteral("toolPose/wearMm"), QStringLiteral("tool_pose_wear_mm"), m_toolPoseTool.wearOffsetMm, 0.0, 1000.0);
        m_toolPoseTool.maxContactErrorMm = read(QStringLiteral("SANDING_TOOL_POSE_MAX_CONTACT_ERROR_MM"),
            QStringLiteral("toolPose/maxContactErrorMm"), QStringLiteral("tool_pose_max_contact_error_mm"), m_toolPoseTool.maxContactErrorMm, 0.001, 1000.0);
        m_toolPoseTool.maxPoseJumpDeg = read(QStringLiteral("SANDING_TOOL_POSE_MAX_JUMP_DEG"),
            QStringLiteral("toolPose/maxPoseJumpDeg"), QStringLiteral("tool_pose_max_jump_deg"), m_toolPoseTool.maxPoseJumpDeg, 0.1, 180.0);
        m_toolPoseTool.maxRoundTripErrorDeg = read(QStringLiteral("SANDING_TOOL_POSE_MAX_ROUNDTRIP_ERROR_DEG"),
            QStringLiteral("toolPose/maxRoundTripErrorDeg"), QStringLiteral("tool_pose_max_roundtrip_error_deg"), m_toolPoseTool.maxRoundTripErrorDeg, 0.0001, 10.0);
        m_toolPoseTool.wearVersion = ConfigLoader::resolveString(QStringLiteral("SANDING_TOOL_POSE_WEAR_VERSION"),
            settings, QStringLiteral("toolPose/wearVersion"), pathDocument,
            QStringLiteral("sanding.tool_pose_wear_version"), m_toolPoseTool.wearVersion);
        m_toolPoseTool.recipeId = ConfigLoader::resolveString(QStringLiteral("SANDING_TOOL_POSE_RECIPE_ID"),
            settings, QStringLiteral("toolPose/recipeId"), pathDocument,
            QStringLiteral("sanding.tool_pose_recipe_id"), m_toolPoseTool.recipeId);
        m_toolPoseTool.recipeVersion = ConfigLoader::resolveString(QStringLiteral("SANDING_TOOL_POSE_RECIPE_VERSION"),
            settings, QStringLiteral("toolPose/recipeVersion"), pathDocument,
            QStringLiteral("sanding.tool_pose_recipe_version"), m_toolPoseTool.recipeVersion);
        m_toolPoseTool.angularConvention = ConfigLoader::resolveString(QStringLiteral("SANDING_TOOL_POSE_ANGULAR_CONVENTION"),
            settings, QStringLiteral("toolPose/angularConvention"), pathDocument,
            QStringLiteral("sanding.tool_pose_angular_convention"), m_toolPoseTool.angularConvention);
        m_workpieceMonitor.maxResidualMm = read(QStringLiteral("SANDING_WORKPIECE_MAX_RESIDUAL_MM"),
            QStringLiteral("workpiece/maxResidualMm"), QStringLiteral("workpiece_max_residual_mm"),
            m_workpieceMonitor.maxResidualMm, 0.001, 1000.0);
        if (m_toolPoseTool.wearOffsetMm >= m_toolPoseTool.toolOffsetMm)
        {
            qWarning().noquote() << "[config] tool_pose wear >= offset，采用安全默认";
            m_toolPoseTool.wearOffsetMm = 0.0;
        }
    }

    emit pathTypeChanged();
    emit toolDiameterChanged();
    emit overlapRatioChanged();
    emit pathSpacingChanged();
    emit sandingSpeedChanged();
    emit toolTiltAngleChanged();
    emit normalOffsetChanged();
    emit maxForceChanged();
    emit targetForceChanged();
    emit spindleSpeedChanged();
}

/** @brief 获取路径类型 */
QString PlanningController::pathType() const      { return m_pathType; }
/** @brief 获取磨头直径 */
double  PlanningController::toolDiameter() const  { return m_toolDiameter; }
/** @brief 获取重叠率 */
double  PlanningController::overlapRatio() const  { return m_overlapRatio; }
/** @brief 获取路径间距 */
double  PlanningController::pathSpacing() const   { return m_pathSpacing; }
/** @brief 获取目标力 */
double  PlanningController::targetForce() const   { return m_targetForce; }
/** @brief 获取最大力 */
double  PlanningController::maxForce() const      { return m_maxForce; }
/** @brief 获取打磨速度 */
double  PlanningController::sandingSpeed() const  { return m_sandingSpeed; }
/** @brief 获取主轴转速 */
double  PlanningController::spindleSpeed() const  { return m_spindleSpeed; }
/** @brief 获取工具倾角 */
double  PlanningController::toolTiltAngle() const { return m_toolTiltAngle; }
/** @brief 获取法向偏置 */
double  PlanningController::normalOffset() const  { return m_normalOffset; }
/** @brief 获取轨迹点数 */
int     PlanningController::trajectoryPoints() const { return m_trajectoryPoints; }
/** @brief 获取预计时间 */
double  PlanningController::estimatedTimeSec() const { return m_estimatedTimeSec; }
/** @brief 获取路径长度 */
double  PlanningController::pathLengthM() const      { return m_pathLengthM; }

/** @brief 设置路径类型（字母、数字、下划线、连字符，最长 32） */
void PlanningController::setPathType(const QString &t)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_-]{1,32}$"));
    if (!pattern.match(t).hasMatch())
    {
        emit planningError(QStringLiteral("INVALID_PATH_TYPE"),
                           QStringLiteral("路径类型只允许字母、数字、下划线与连字符"));
        return;
    }
    if (m_pathType != t) { m_pathType = t; emit pathTypeChanged(); }
}
/** @brief 设置磨头直径（1-500 mm） */
void PlanningController::setToolDiameter(double d)
{
    if (!std::isfinite(d) || d < 1.0 || d > 500.0)
    {
        emit planningError(QStringLiteral("INVALID_TOOL_DIAMETER"), QStringLiteral("磨头直径必须在 1-500 mm"));
        return;
    }
    if (m_toolDiameter != d) { m_toolDiameter = d; emit toolDiameterChanged(); }
}
/** @brief 设置重叠率（0-95 %） */
void PlanningController::setOverlapRatio(double r)
{
    if (!std::isfinite(r) || r < 0.0 || r > 95.0)
    {
        emit planningError(QStringLiteral("INVALID_OVERLAP"), QStringLiteral("重叠率必须在 0-95%"));
        return;
    }
    if (m_overlapRatio != r) { m_overlapRatio = r; emit overlapRatioChanged(); }
}
/** @brief 设置路径间距（0-500 mm） */
void PlanningController::setPathSpacing(double s)
{
    if (!std::isfinite(s) || s < 0.0 || s > 500.0)
    {
        emit planningError(QStringLiteral("INVALID_PATH_SPACING"), QStringLiteral("路径间距必须在 0-500 mm"));
        return;
    }
    if (m_pathSpacing != s) { m_pathSpacing = s; emit pathSpacingChanged(); }
}
/** @brief 设置目标力（0 至最大力） */
void PlanningController::setTargetForce(double f)
{
    if (!std::isfinite(f) || f < 0.0 || f > m_maxForce)
    {
        emit planningError(QStringLiteral("INVALID_TARGET_FORCE"), QStringLiteral("目标力必须在 0 与最大力之间"));
        return;
    }
    if (m_targetForce != f) { m_targetForce = f; emit targetForceChanged(); }
}
/** @brief 设置最大力（0-1000 N） */
void PlanningController::setMaxForce(double f)
{
    if (!std::isfinite(f) || f <= 0.0 || f > 1000.0)
    {
        emit planningError(QStringLiteral("INVALID_MAX_FORCE"), QStringLiteral("最大力必须为 0-1000 N"));
        return;
    }
    if (m_maxForce == f)
        return;
    m_maxForce = f;
    if (m_targetForce > m_maxForce)
    {
        m_targetForce = m_maxForce;
        emit targetForceChanged();
    }
    emit maxForceChanged();
}
/** @brief 设置打磨速度（0.1-2000 mm/s） */
void PlanningController::setSandingSpeed(double v)
{
    if (!std::isfinite(v) || v < 0.1 || v > 2000.0)
    {
        emit planningError(QStringLiteral("INVALID_SANDING_SPEED"), QStringLiteral("打磨速度必须在 0.1-2000 mm/s"));
        return;
    }
    if (m_sandingSpeed != v) { m_sandingSpeed = v; emit sandingSpeedChanged(); }
}
/** @brief 设置主轴转速（0-60000 rpm） */
void PlanningController::setSpindleSpeed(double rpm)
{
    if (!std::isfinite(rpm) || rpm < 0.0 || rpm > 60000.0)
    {
        emit planningError(QStringLiteral("INVALID_SPINDLE_SPEED"), QStringLiteral("主轴转速必须在 0-60000 rpm"));
        return;
    }
    if (m_spindleSpeed != rpm) { m_spindleSpeed = rpm; emit spindleSpeedChanged(); }
}
/** @brief 设置工具倾角（-90 至 90 度） */
void PlanningController::setToolTiltAngle(double a)
{
    if (!std::isfinite(a) || a < -90.0 || a > 90.0)
    {
        emit planningError(QStringLiteral("INVALID_TILT"), QStringLiteral("工具倾角必须在 -90 至 90 度"));
        return;
    }
    if (m_toolTiltAngle != a) { m_toolTiltAngle = a; emit toolTiltAngleChanged(); }
}
/** @brief 设置法向偏置（-100 至 100 mm） */
void PlanningController::setNormalOffset(double o)
{
    if (!std::isfinite(o) || o < -100.0 || o > 100.0)
    {
        emit planningError(QStringLiteral("INVALID_NORMAL_OFFSET"), QStringLiteral("法向偏置必须在 -100 至 100 mm"));
        return;
    }
    if (m_normalOffset != o) { m_normalOffset = o; emit normalOffsetChanged(); }
}

// ── V1.16 离线打磨工艺路径生成、预览、保存恢复与顺序优化 ──────────────────

PathPlanningRequest PlanningController::buildPathRequest() const
{
    PathPlanningRequest req;
    req.tool = m_pathTool;
    req.tool.toolDiameterMm = m_toolDiameter;
    req.tool.overlapRatio = m_overlapRatio / 100.0;
    req.transition = m_pathTransition;
    req.hasStartPoint = m_pathHasStartPoint;
    req.startPoint = m_pathStartPoint;
    req.hasScanDirection = m_pathHasScanDirection;
    req.scanDirection = m_pathScanDirection;
    req.boundaryCellMm = m_pathBoundaryCellMm;
    req.lineResampleStepMm = m_pathLineResampleStepMm;
    req.lineOffsetSpacingMm = m_pathLineOffsetSpacingMm;
    req.surfaceToleranceMm = m_pathSurfaceToleranceMm;
    req.normalNeighborRadiusMm = m_pathNormalNeighborRadiusMm;
    req.maxNormalAngleDeg = m_pathMaxNormalAngleDeg;
    req.minNeighbors = m_pathMinNeighbors;
    req.snapToleranceMm = m_pathSnapToleranceMm;
    req.maxChecks = m_pathMaxChecks;
    GeometryContext context;
    if (m_confirmedBundle) context = m_confirmedBundle->context;
    else if (const auto cloud = currentProcessedCloud()) context = buildGeometryContext(*cloud);
    for (const TargetBox &box : m_exclusionBoxes)
    {
        TargetBox wp;
        wp.min = {{1e300, 1e300, 1e300}};
        wp.max = {{-1e300, -1e300, -1e300}};
        bool any = false;
        for (int mask = 0; mask < 8; ++mask)
        {
            const PathVec3 src{{mask & 1 ? box.max[0] : box.min[0],
                            mask & 2 ? box.max[1] : box.min[1],
                            mask & 4 ? box.max[2] : box.min[2]}};
            const PathVec3 p = grindingTransformPoint(context, src);
            if (!pathFinite3(p)) continue;
            any = true;
            for (int a = 0; a < 3; ++a)
            {
                wp.min[size_t(a)] = std::min(wp.min[size_t(a)], p[size_t(a)]);
                wp.max[size_t(a)] = std::max(wp.max[size_t(a)], p[size_t(a)]);
            }
        }
        if (any) req.exclusions.push_back(wp);
    }
    return req;
}

QVariantMap PlanningController::pathPlan() const
{
    if (!m_hasPathPlan) return {};
    return m_pathPlan.toVariant();
}

QVariantList PlanningController::pathPlanIssues() const
{
    QVariantList list;
    if (!m_hasPathPlan) return list;
    for (const auto &problem : m_pathPlan.problems) list.push_back(problem.toVariant());
    return list;
}

QVariantMap PlanningController::pathPlanMetrics() const
{
    if (m_hasPathPlan) return m_pathPlan.metrics.toVariant();
    return QVariantMap{{QStringLiteral("nominalSpacingMm"), m_pathTool.spacingMm()},
                       {QStringLiteral("coverageKnown"), false},
                       {QStringLiteral("timeKnown"), false},
                       {QStringLiteral("estimatedTimeSec"), -1.0}};
}

bool PlanningController::pathTimeKnown() const
{
    if (m_hasPathPlan) return m_pathPlan.metrics.timeKnown;
    return m_pathPlanMode == QStringLiteral("demo");
}

void PlanningController::setPathEffectiveWidthMm(double widthMm)
{
    PathToolParameters candidate = m_pathTool;
    candidate.effectiveWidthMm = widthMm;
    QVariantList issues;
    if (!candidate.validate(&issues))
    {
        const QString message = issues.isEmpty() ? QStringLiteral("有效宽度非法")
                                                  : issues.first().toMap().value("message").toString();
        emit planningError(QStringLiteral("PATH_PARAM_WIDTH"), message);
        return;
    }
    if (std::abs(m_pathTool.effectiveWidthMm - widthMm) < 1e-9) return;
    m_pathTool.effectiveWidthMm = widthMm;
    invalidatePathPlan(QStringLiteral("路径有效宽度已变化"));
    emit pathPlanChanged();
}

void PlanningController::setPathEdgeMarginMm(double marginMm)
{
    PathToolParameters candidate = m_pathTool;
    candidate.edgeMarginMm = marginMm;
    QVariantList issues;
    if (!candidate.validate(&issues))
    {
        const QString message = issues.isEmpty() ? QStringLiteral("边距非法")
                                                  : issues.first().toMap().value("message").toString();
        emit planningError(QStringLiteral("PATH_PARAM_MARGIN"), message);
        return;
    }
    if (std::abs(m_pathTool.edgeMarginMm - marginMm) < 1e-9) return;
    m_pathTool.edgeMarginMm = marginMm;
    invalidatePathPlan(QStringLiteral("路径边距已变化"));
    emit pathPlanChanged();
}

void PlanningController::setPathPasses(int passes)
{
    PathToolParameters candidate = m_pathTool;
    candidate.passes = passes;
    QVariantList issues;
    if (!candidate.validate(&issues))
    {
        emit planningError(QStringLiteral("PATH_PARAM_PASSES"), QStringLiteral("路径道数非法"));
        return;
    }
    if (m_pathTool.passes == passes) return;
    m_pathTool.passes = passes;
    invalidatePathPlan(QStringLiteral("路径道数已变化"));
    emit pathPlanChanged();
}

bool PlanningController::setPathScanDirection(double x, double y, double z)
{
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
        std::sqrt(x * x + y * y + z * z) < 1e-9)
    {
        emit selectionError(QStringLiteral("PATH_DIRECTION_INVALID"), QStringLiteral("路径扫描方向不能为零向量或非有限值"));
        return false;
    }
    m_pathHasScanDirection = true;
    m_pathScanDirection = {{x, y, z}};
    invalidatePathPlan(QStringLiteral("路径扫描方向已变化"));
    emit pathPlanChanged();
    return true;
}

void PlanningController::clearPathScanDirection()
{
    m_pathHasScanDirection = false;
    invalidatePathPlan(QStringLiteral("路径扫描方向已清除"));
    emit pathPlanChanged();
}

bool PlanningController::setPathStartPoint(double x, double y, double z)
{
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
    {
        emit selectionError(QStringLiteral("PATH_START_INVALID"), QStringLiteral("路径起点必须为有限值"));
        return false;
    }
    m_pathHasStartPoint = true;
    m_pathStartPoint = {{x, y, z}};
    invalidatePathPlan(QStringLiteral("路径起点已变化"));
    emit pathPlanChanged();
    return true;
}

void PlanningController::clearPathStartPoint()
{
    m_pathHasStartPoint = false;
    invalidatePathPlan(QStringLiteral("路径起点已清除"));
    emit pathPlanChanged();
}

void PlanningController::updatePathPreviewOverlay()
{
    if (!m_camera) return;
    if (!m_hasPathPlan || m_pathPlan.segments.empty())
    {
        m_camera->setPointCloudColoredOverlay({});
        return;
    }
    const GeometryContext &context = m_pathPlan.context;
    const auto toSourcePoint = [&](const PathVec3 &p) { return grindingTransformPoint(context, p, true); };
    const auto toSourceDir = [&](const PathVec3 &d) { return grindingTransformDirection(context, d, true); };
    std::vector<std::array<double, 9>> lines;
    const size_t maxLines = 40000;
    const auto pushLine = [&](const PathVec3 &a, const PathVec3 &b, double r, double g, double bl) {
        if (lines.size() >= maxLines) return;
        const PathVec3 sa = toSourcePoint(a), sb = toSourcePoint(b);
        if (!pathFinite3(sa) || !pathFinite3(sb)) return;
        lines.push_back({{sa[0], sa[1], sa[2], sb[0], sb[1], sb[2], r, g, bl}});
    };
    for (const auto &seg : m_pathPlan.segments)
    {
        double r = 0.20, g = 0.85, bl = 0.55; // contact：绿色
        if (seg.type == PathSegmentType::Approach || seg.type == PathSegmentType::Retract)
        { r = 0.95; g = 0.72; bl = 0.25; } // 进退刀：黄色
        else if (seg.type == PathSegmentType::Transition)
        {
            if (seg.needsObstacleAvoidance) { r = 0.68; g = 0.45; bl = 1.0; } // 待避障转场：紫色
            else { r = 0.95; g = 0.55; bl = 0.20; } // 域内换向：橙色
        }
        if (seg.hasProblem) { r = 1.0; g = 0.30; bl = 0.30; } // 问题段：红色
        for (size_t i = 0; i + 1 < seg.points.size(); ++i)
            pushLine(seg.points[i], seg.points[i + 1], r, g, bl);
        if (seg.type == PathSegmentType::Contact && !seg.hasProblem)
        {
            const size_t stride = std::max<size_t>(1, seg.points.size() / 24);
            for (size_t i = 0; i < seg.points.size(); i += stride)
            {
                if (i >= seg.normals.size()) break;
                const PathVec3 n = toSourceDir(pathMul(seg.normals[i], 5.0));
                if (!pathFinite3(n)) continue;
                pushLine(seg.points[i], pathAdd(seg.points[i], n), 0.25, 0.62, 1.0); // 法向：蓝色
            }
        }
    }
    for (const auto &problem : m_pathPlan.problems)
    {
        const PathVec3 p = problem.position;
        const PathVec3 sx = grindingTransformDirection(context, PathVec3{{2.0, 0, 0}}, true);
        const PathVec3 sy = grindingTransformDirection(context, PathVec3{{0, 2.0, 0}}, true);
        const PathVec3 sz = grindingTransformDirection(context, PathVec3{{0, 0, 2.0}}, true);
        pushLine(pathSub(p, sx), pathAdd(p, sx), 1.0, 0.25, 0.25);
        pushLine(pathSub(p, sy), pathAdd(p, sy), 1.0, 0.25, 0.25);
        pushLine(pathSub(p, sz), pathAdd(p, sz), 1.0, 0.25, 0.25);
    }
    m_camera->setPointCloudColoredOverlay(std::move(lines));
}

void PlanningController::invalidatePathPlan(const QString &reason)
{
    ++m_pathRequestId;
    if (m_pathCancel) m_pathCancel->store(true);
    m_pathCancel.reset();
    const bool hadPath = m_hasPathPlan || m_pathPlanBusy || !m_pathPlanStatus.isEmpty() ||
                         m_pathPlanMode != QStringLiteral("none") || m_trajectoryPoints != 0;
    m_pathPlanBusy = false;
    m_pathPlan = GrindingPathPlan{};
    m_hasPathPlan = false;
    m_pathPlanMode = QStringLiteral("none");
    m_pathPlanStatus = reason;
    m_targetOrderSuggestion.clear();
    if (m_trajectoryPoints != 0 || std::abs(m_pathLengthM) > 1e-12 || std::abs(m_estimatedTimeSec) > 1e-12)
    {
        m_trajectoryPoints = 0;
        m_pathLengthM = 0.0;
        m_estimatedTimeSec = 0.0;
        emit trajectoryPointsChanged();
        emit pathLengthMChanged();
        emit estimatedTimeSecChanged();
    }
    if (hadPath)
    {
        updatePathPreviewOverlay();
        emit pathPlanChanged();
    }
}

void PlanningController::cancelPathPlanning()
{
    if (!m_pathPlanBusy) return;
    if (m_pathCancel) m_pathCancel->store(true);
    m_pathPlanStatus = QStringLiteral("正在取消离线路径规划…");
    emit pathPlanChanged();
}

bool PlanningController::optimizeTargetOrder()
{
    QString reason;
    if (!acceptedBundleValid(reason))
    {
        emit selectionError(QStringLiteral("TARGET_BATCH_REQUIRED"),
                            reason.isEmpty() ? QStringLiteral("请先确认有效目标批次再优化顺序") : reason);
        return false;
    }
    const auto cloud = currentProcessedCloud();
    const PathOrderSuggestion suggestion = sanding_ui::optimizeTargetOrder(*m_confirmedBundle, cloud.get());
    if (!suggestion.ok)
    {
        emit selectionError(QStringLiteral("PATH_ORDER_OPTIMIZE_FAILED"), suggestion.error);
        return false;
    }
    m_targetOrderSuggestion = suggestion.toVariant();
    m_hint = suggestion.changed
        ? QStringLiteral("顺序建议：转场 %1 → %2 mm（节省 %3 mm），采纳后重新验证全部过渡")
              .arg(suggestion.originalTransitionMm, 0, 'f', 1)
              .arg(suggestion.suggestedTransitionMm, 0, 'f', 1)
              .arg(suggestion.savingMm, 0, 'f', 1)
        : QStringLiteral("当前顺序已为约束下最短转场（%1 mm）").arg(suggestion.originalTransitionMm, 0, 'f', 1);
    emit pathPlanChanged();
    return true;
}

bool PlanningController::applyTargetOrderSuggestion()
{
    if (m_targetOrderSuggestion.isEmpty() && !optimizeTargetOrder()) return false;
    const QStringList order = m_targetOrderSuggestion.value(QStringLiteral("suggestedOrder")).toStringList();
    if (order.isEmpty())
    {
        emit selectionError(QStringLiteral("PATH_ORDER_SUGGESTION_EMPTY"), QStringLiteral("没有可采纳的顺序建议"));
        return false;
    }
    if (m_pathPlanBusy)
    {
        emit selectionError(QStringLiteral("PATH_BUSY"), QStringLiteral("路径规划进行中，暂不能调整目标顺序"));
        return false;
    }
    std::vector<GrindingTarget> reordered;
    reordered.reserve(m_targets.size());
    for (const QString &id : order)
    {
        const int index = targetIndex(id);
        if (index < 0) continue;
        reordered.push_back(m_targets[size_t(index)]);
    }
    for (const auto &target : m_targets)
        if (std::find_if(order.begin(), order.end(), [&](const QString &id) { return id == target.id; }) == order.end())
            reordered.push_back(target);
    if (reordered.size() != m_targets.size())
    {
        emit selectionError(QStringLiteral("PATH_ORDER_STALE"), QStringLiteral("顺序建议与当前目标不一致，请重新优化"));
        return false;
    }
    if (m_undo.size() >= 50) m_undo.erase(m_undo.begin());
    m_undo.push_back(m_targets);
    m_redo.clear();
    m_targets = std::move(reordered);
    for (size_t i = 0; i < m_targets.size(); ++i) m_targets[i].order = int(i);
    if (m_confirmedBundle)
    {
        ConfirmedTargetBundle updated = *m_confirmedBundle;
        updated.targets.clear();
        for (const auto &live : m_targets)
        {
            if (!live.enabled) continue;
            for (const auto &confirmed : m_confirmedBundle->targets)
                if (confirmed.id == live.id)
                {
                    GrindingTarget copy = confirmed;
                    copy.order = live.order;
                    copy.orderLocked = live.orderLocked;
                    updated.targets.push_back(copy);
                    break;
                }
        }
        m_confirmedBundle = std::make_shared<const ConfirmedTargetBundle>(updated);
    }
    m_targetOrderSuggestion.clear();
    m_hint = QStringLiteral("已采纳目标顺序建议，正在重新验证全部过渡与曲面约束");
    emit targetsChanged();
    if (planningInputValid())
        generateTrajectory();
    return true;
}

bool PlanningController::setTargetOrderLocked(const QString &id, bool locked)
{
    const int index = targetIndex(id);
    if (index < 0) return false;
    if (m_targets[size_t(index)].orderLocked == locked) return true;
    pushTargetHistory();
    m_targets[size_t(index)].orderLocked = locked;
    m_hint = locked ? QStringLiteral("已锁定目标顺序：%1").arg(m_targets[size_t(index)].name)
                    : QStringLiteral("已解除目标顺序锁定：%1").arg(m_targets[size_t(index)].name);
    emit targetsChanged();
    return true;
}

bool PlanningController::savePathPlanFile(const QString &fileUrl)
{
    if (!m_hasPathPlan || !m_pathPlan.ok)
    {
        emit planningError(QStringLiteral("PATH_SAVE_EMPTY"), QStringLiteral("尚无可保存的有效离线路径结果"));
        return false;
    }
    const QUrl url(fileUrl);
    if (!url.isLocalFile() || url.toLocalFile().isEmpty())
    {
        emit planningError(QStringLiteral("PATH_FILE_PATH"), QStringLiteral("请选择本地路径 JSON 文件"));
        return false;
    }
    QString error;
    if (!saveGrindingPathFile(url.toLocalFile(), m_pathPlan, error))
    {
        emit planningError(QStringLiteral("PATH_FILE_SAVE_FAILED"), QStringLiteral("路径保存失败：") + error);
        return false;
    }
    m_pathPlanStatus = QStringLiteral("离线路径已保存：%1 段（不包含确认与运动许可）")
                           .arg(int(m_pathPlan.segments.size()));
    emit pathPlanChanged();
    return true;
}

bool PlanningController::loadPathPlanFile(const QString &fileUrl)
{
    if (m_pathPlanBusy)
    {
        emit planningError(QStringLiteral("PATH_BUSY"), QStringLiteral("路径规划进行中，暂不能恢复路径文件"));
        return false;
    }
    const QUrl url(fileUrl);
    if (!url.isLocalFile() || url.toLocalFile().isEmpty())
    {
        emit planningError(QStringLiteral("PATH_FILE_PATH"), QStringLiteral("请选择本地路径 JSON 文件"));
        return false;
    }
    GrindingPathPlan loaded;
    QString error;
    if (!loadGrindingPathFile(url.toLocalFile(), loaded, error))
    {
        emit planningError(QStringLiteral("PATH_FILE_REJECTED"), QStringLiteral("路径文件被拒绝：") + error);
        return false;
    }
    QString reason;
    if (!acceptedBundleValid(reason) || !m_confirmedBundle)
    {
        emit planningError(QStringLiteral("PATH_FILE_BATCH_MISMATCH"),
                           QStringLiteral("当前没有仍有效的确认批次，拒绝替换：") +
                               (reason.isEmpty() ? QStringLiteral("确认批次缺失") : reason));
        return false;
    }
    const ConfirmedTargetBundle &currentBundle = *m_confirmedBundle;
    const QString currentDigest = grindingTargetBundleDigest(currentBundle);
    const auto cloud = currentProcessedCloud();
    if (!cloud || loaded.batchDigest != currentDigest ||
        loaded.context.geometryDigest != currentBundle.context.geometryDigest ||
        loaded.context.inputRevision != currentBundle.context.inputRevision ||
        loaded.context.parametersRevision != currentBundle.context.parametersRevision ||
        loaded.context.calibrationRevision != currentBundle.context.calibrationRevision ||
        loaded.context.geometryRevision != currentBundle.context.geometryRevision ||
        loaded.context.taskId != currentBundle.context.taskId ||
        loaded.context.pose != currentBundle.context.pose)
    {
        emit planningError(QStringLiteral("PATH_FILE_BATCH_MISMATCH"),
                           QStringLiteral("路径文件与当前批次/点云/标定版本不一致，拒绝替换当前数据"));
        return false;
    }
    loaded.restoredForPreviewOnly = true;
    loaded.handoffAllowed = false;
    loaded.mode = QStringLiteral("offline_restored_preview");
    loaded.status = QStringLiteral("RESTORED_PREVIEW");
    ++m_pathRequestId;
    if (m_pathCancel) m_pathCancel->store(true);
    m_pathCancel.reset();
    m_pathPlan = std::move(loaded);
    m_hasPathPlan = true;
    m_pathPlanBusy = false;
    m_pathPlanMode = QStringLiteral("offline_restored");
    m_pathPlanStatus = QStringLiteral("已恢复离线预览（同源校验通过；不恢复确认批次、下游确认或运动许可）");
    m_trajectoryPoints = m_pathPlan.metrics.totalPoints;
    m_pathLengthM = m_pathPlan.metrics.totalLengthMm / 1000.0;
    m_estimatedTimeSec = 0.0;
    updatePathPreviewOverlay();
    emit trajectoryPointsChanged();
    emit pathLengthMChanged();
    emit estimatedTimeSecChanged();
    emit pathPlanChanged();
    emit pathPlanRestoredForPreview();
    return true;
}

void PlanningController::handlePathPlanningFinished()
{
    const GrindingPathPlan result = m_pathWatcher.result();
    if (m_pathActiveRequestId != m_pathRequestId)
        return;
    m_pathPlanBusy = false;
    m_pathCancel.reset();
    m_pathPlan = result;
    m_hasPathPlan = true;
    m_targetOrderSuggestion.clear();
    if (result.ok && result.handoffAllowed)
    {
        m_pathPlanMode = QStringLiteral("planned");
        m_pathPlanStatus = result.summary;
        m_trajectoryPoints = result.metrics.totalPoints;
        m_pathLengthM = result.metrics.totalLengthMm / 1000.0;
        m_estimatedTimeSec = result.metrics.timeKnown ? result.metrics.estimatedTimeSec : 0.0;
        updatePathPreviewOverlay();
        emit trajectoryPointsChanged();
        emit pathLengthMChanged();
        emit estimatedTimeSecChanged();
        emit pathPlanChanged();
        emit pathPlanningFinished(true, QString(), result.summary);
        emit trajectoryGenerated();
        return;
    }
    m_pathPlanMode = result.ok ? QStringLiteral("blocked") : QStringLiteral("failed");
    const QString code = result.ok
        ? (result.problems.empty() ? QStringLiteral("PATH_BLOCKED") : result.problems.front().code)
        : (result.status.isEmpty() ? QStringLiteral("PATH_FAILED") : result.status);
    const QString message = result.ok
        ? (result.problems.empty() ? QStringLiteral("路径存在阻断项，不可交接") : result.problems.front().message)
        : (result.error.isEmpty() ? QStringLiteral("离线路径规划失败") : result.error);
    m_pathPlanStatus = result.ok ? QStringLiteral("路径存在阻断项，不可交接：") + message : message;
    if (result.ok)
    {
        m_trajectoryPoints = result.metrics.totalPoints;
        m_pathLengthM = result.metrics.totalLengthMm / 1000.0;
    }
    else
    {
        m_trajectoryPoints = 0;
        m_pathLengthM = 0.0;
    }
    m_estimatedTimeSec = 0.0;
    updatePathPreviewOverlay();
    emit trajectoryPointsChanged();
    emit pathLengthMChanged();
    emit estimatedTimeSecChanged();
    emit pathPlanChanged();
    emit pathPlanningFinished(false, code, message);
}

// ── V1.17 工件定位与工具姿态 ───────────────────────────────────────────────

QVariantMap PlanningController::toolPosePlan() const
{
    return m_hasToolPosePlan ? m_toolPosePlan.toVariant() : QVariantMap{};
}

QVariantList PlanningController::toolPoseIssues() const
{
    return m_hasToolPosePlan ? m_toolPosePlan.issues : QVariantList{};
}

QVariantMap PlanningController::toolPoseMetrics() const
{
    if (m_hasToolPosePlan) return m_toolPosePlan.metrics;
    return QVariantMap{{QStringLiteral("poseCount"), 0},
                       {QStringLiteral("timeKnown"), false},
                       {QStringLiteral("estimatedTimeSec"), -1.0}};
}

bool PlanningController::setWorkpiecePose(double x, double y, double z, double a, double b, double c,
                                          double residualMm, const QString &baseVersion)
{
    RigidPose pose = RigidPose::fromTaylorAngles(x, y, z, a, b, c, QStringLiteral("workpiece"), QStringLiteral("base"));
    QString error;
    if (!pose.validate(error))
    {
        emit planningError(QStringLiteral("WORKPIECE_POSE_INVALID"), error);
        return false;
    }
    const bool samePose = m_workpieceMonitor.hasValidPose &&
                          m_workpieceMonitor.baseToWorkpiece.toVariant() == pose.toVariant() &&
                          m_workpieceMonitor.baseVersion == baseVersion;
    QString reason;
    if (!m_workpieceMonitor.update(pose, residualMm, baseVersion, reason))
    {
        invalidateToolPoses(reason);
        m_toolPoseStatus = reason;
        emit toolPoseChanged();
        emit workpiecePoseInvalidated(reason);
        emit planningError(QStringLiteral("WORKPIECE_RELOCATE_REQUIRED"), reason);
        return false;
    }
    const double oldResidual = m_toolPoseFixtureResidualMm;
    const bool poseChanged = m_toolPoseBaseToWorkpiece.toVariant() != pose.toVariant() ||
                             m_toolPoseBaseVersion != baseVersion ||
                             std::abs(oldResidual - residualMm) > 1e-12;
    m_toolPoseBaseToWorkpiece = pose;
    m_toolPoseBaseVersion = baseVersion;
    m_toolPoseFixtureResidualMm = residualMm;
    if (poseChanged && !samePose) invalidateToolPoses(QStringLiteral("工件定位已更新，请重新生成工具位姿"));
    else if (poseChanged && samePose && std::abs(oldResidual - residualMm) > 1e-12)
        invalidateToolPoses(QStringLiteral("夹具定位残差已变化，请重新生成工具位姿"));
    emit toolPoseChanged();
    return true;
}

bool PlanningController::setToolPoseTcpToFlange(double x, double y, double z, double a, double b, double c)
{
    RigidPose pose = RigidPose::fromTaylorAngles(x, y, z, a, b, c, QStringLiteral("tcp"), QStringLiteral("flange"));
    QString error;
    if (!pose.validate(error))
    {
        emit planningError(QStringLiteral("TOOL_POSE_TCP_FLANGE_INVALID"), error);
        return false;
    }
    m_toolPoseTcpToFlange = pose;
    invalidateToolPoses(QStringLiteral("工具 TCP/法兰变换已更新，请重新生成工具位姿"));
    emit toolPoseChanged();
    return true;
}

bool PlanningController::setToolPoseLimits(double maxContactErrorMm, double maxPoseJumpDeg,
                                           double maxRoundTripErrorDeg, const QString &angularConvention)
{
    ToolGeometryParameters candidate = m_toolPoseTool;
    candidate.maxContactErrorMm = maxContactErrorMm;
    candidate.maxPoseJumpDeg = maxPoseJumpDeg;
    candidate.maxRoundTripErrorDeg = maxRoundTripErrorDeg;
    candidate.angularConvention = angularConvention;
    QVariantList issues;
    if (!candidate.validate(&issues))
    {
        const QString message = issues.isEmpty() ? QStringLiteral("工具位姿阈值/约定非法")
                                                 : issues.first().toMap().value("message").toString();
        emit planningError(QStringLiteral("TOOL_POSE_PARAM_INVALID"), message);
        return false;
    }
    m_toolPoseTool = candidate;
    invalidateToolPoses(QStringLiteral("工具位姿阈值/约定已更新，请重新生成"));
    emit toolPoseChanged();
    return true;
}

bool PlanningController::generateToolPoses()
{
    if (!m_hasPathPlan || !m_pathPlan.ok || !m_pathPlan.handoffAllowed)
    {
        emit planningError(QStringLiteral("TOOL_PATH_REQUIRED"), QStringLiteral("缺少可交接的离线工艺路径，不能生成工具位姿"));
        return false;
    }
    if (m_pathPlanBusy)
    {
        emit planningError(QStringLiteral("PATH_BUSY"), QStringLiteral("工艺路径规划进行中，暂不能生成工具位姿"));
        return false;
    }
    if (!m_workpieceMonitor.hasValidPose)
    {
        emit planningError(QStringLiteral("WORKPIECE_POSE_REQUIRED"), QStringLiteral("缺少有效工件定位，请先确认工件/夹具位姿"));
        return false;
    }
    if (m_toolPoseBusy)
    {
        emit planningError(QStringLiteral("TOOL_POSE_BUSY"), QStringLiteral("工具位姿计算进行中，请等待或取消"));
        return false;
    }
    ToolPosePlanRequest request;
    request.pathDigest = grindingPathPlanDigest(m_pathPlan);
    request.baseToWorkpiece = m_toolPoseBaseToWorkpiece;
    request.tcpToFlange = m_toolPoseTcpToFlange;
    request.tool = m_toolPoseTool;
    request.baseVersion = m_toolPoseBaseVersion;
    request.fixtureResidualMm = m_toolPoseFixtureResidualMm;
    request.maxFixtureResidualMm = m_workpieceMonitor.maxResidualMm;
    for (const auto &seg : m_pathPlan.segments)
    {
        if (seg.type != PathSegmentType::Contact) continue;
        for (size_t i = 0; i < seg.points.size(); ++i)
        {
            if (i >= seg.normals.size() || i >= seg.tangents.size()) continue;
            ToolPoseSample sample;
            sample.position = seg.points[i];
            sample.normal = seg.normals[i];
            sample.tangent = seg.tangents[i];
            sample.targetId = seg.targetId;
            sample.segmentIndex = seg.segmentIndex;
            sample.pointIndex = int(i);
            request.samples.push_back(sample);
            if (request.samples.size() >= size_t(kMaxPathTotalPoints)) break;
        }
        if (request.samples.size() >= size_t(kMaxPathTotalPoints)) break;
    }
    QVariantList issues;
    if (!request.validate(&issues))
    {
        m_toolPoseStatus = issues.isEmpty() ? QStringLiteral("工具位姿请求非法")
                                            : issues.first().toMap().value("message").toString();
        emit toolPoseChanged();
        emit planningError(QStringLiteral("TOOL_POSE_REQUEST_INVALID"), m_toolPoseStatus);
        return false;
    }
    if (m_toolPoseCancel) m_toolPoseCancel->store(true);
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_toolPoseCancel = cancel;
    m_toolPoseBusy = true;
    m_hasToolPosePlan = false;
    m_toolPosePlan = GrindingToolPosePlan{};
    m_toolPoseStatus = QStringLiteral("离线工具位姿计算中…");
    const quint64 active = ++m_toolPoseRequestId;
    m_toolPoseActiveRequestId = active;
    emit toolPoseChanged();
    m_toolPoseWatcher.setFuture(QtConcurrent::run([request, cancel, active]() {
        return planGrindingToolPoses(request, active, cancel);
    }));
    return true;
}

void PlanningController::cancelToolPosePlanning()
{
    if (!m_toolPoseBusy) return;
    if (m_toolPoseCancel) m_toolPoseCancel->store(true);
    m_toolPoseStatus = QStringLiteral("正在取消离线工具位姿计算…");
    emit toolPoseChanged();
}

void PlanningController::invalidateToolPoses(const QString &reason)
{
    const bool had = m_hasToolPosePlan || m_toolPoseBusy || !m_toolPoseStatus.isEmpty();
    ++m_toolPoseRequestId;
    if (m_toolPoseCancel) m_toolPoseCancel->store(true);
    m_toolPoseCancel.reset();
    m_toolPoseBusy = false;
    m_hasToolPosePlan = false;
    m_toolPosePlan = GrindingToolPosePlan{};
    m_toolPoseStatus = reason;
    if (had) emit toolPoseChanged();
}

void PlanningController::handleToolPoseFinished()
{
    const GrindingToolPosePlan result = m_toolPoseWatcher.result();
    if (m_toolPoseActiveRequestId != m_toolPoseRequestId) return;
    m_toolPoseBusy = false;
    m_toolPoseCancel.reset();
    m_toolPosePlan = result;
    m_hasToolPosePlan = true;
    m_toolPoseStatus = result.ok ? result.summary
                                 : (result.error.isEmpty() ? QStringLiteral("工具位姿计算失败") : result.error);
    emit toolPoseChanged();
    const QString code = result.ok ? QString()
                                   : (result.issues.isEmpty() ? result.status
                                                              : result.issues.first().toMap().value("code").toString());
    emit toolPoseFinished(result.ok && result.handoffAllowed, code, m_toolPoseStatus);
}

// ── V1.18 KR210 连续运动学 ─────────────────────────────────────────────────

QVariantMap PlanningController::jointPathPlan() const
{
    return m_hasJointPathPlan ? m_jointPathPlan.toVariant() : QVariantMap{};
}

QVariantList PlanningController::jointPathIssues() const
{
    return m_hasJointPathPlan ? m_jointPathPlan.issues : QVariantList{};
}

QVariantMap PlanningController::jointPathMetrics() const
{
    if (m_hasJointPathPlan) return m_jointPathPlan.metrics;
    return QVariantMap{{QStringLiteral("pointCount"), 0},
                       {QStringLiteral("timeKnown"), false},
                       {QStringLiteral("estimatedTimeSec"), -1.0}};
}

bool PlanningController::setKinematicProfile(const QVariantMap &profileMap)
{
    Kr210ModelProfile profile;
    QVariantList issues;
    if (!Kr210ModelProfile::fromVariant(profileMap, profile, &issues))
    {
        const QString msg = issues.isEmpty() ? QStringLiteral("运动学档案非法")
                                             : issues.first().toMap().value(QStringLiteral("message")).toString();
        emit planningError(QStringLiteral("KINEMATIC_PROFILE_INVALID"), msg);
        return false;
    }
    m_kinematicProfile = profile;
    m_kinematicProfileValid = true;
    invalidateJointPath(QStringLiteral("运动学档案已更新，需重新求解关节路径"));
    emit jointPathChanged();
    return true;
}

bool PlanningController::loadKinematicProfileFile(const QString &fileUrl)
{
    const QUrl url(fileUrl);
    if (!url.isLocalFile() || url.toLocalFile().isEmpty())
    {
        emit planningError(QStringLiteral("KINEMATIC_PROFILE_PATH"), QStringLiteral("请选择本地运动学档案 JSON 文件"));
        return false;
    }
    Kr210ModelProfile profile;
    QString error;
    if (!loadKr210ModelProfileFile(url.toLocalFile(), profile, error))
    {
        emit planningError(QStringLiteral("KINEMATIC_PROFILE_INVALID"), QStringLiteral("运动学档案被拒绝：") + error);
        return false;
    }
    m_kinematicProfile = profile;
    m_kinematicProfileValid = true;
    invalidateJointPath(QStringLiteral("运动学档案已加载，需重新求解关节路径"));
    emit jointPathChanged();
    return true;
}

bool PlanningController::setJointStartConfiguration(double j0, double j1, double j2, double j3,
                                                    double j4, double j5)
{
    const KrJointVector q{{j0, j1, j2, j3, j4, j5}};
    for (double v : q)
        if (!std::isfinite(v))
        {
            emit planningError(QStringLiteral("JOINT_START_INVALID"), QStringLiteral("起始关节必须为有限值"));
            return false;
        }
    m_jointStartJoints = q;
    m_hasJointStart = true;
    invalidateJointPath(QStringLiteral("起始关节构型已变化，需重新求解关节路径"));
    emit jointPathChanged();
    return true;
}

bool PlanningController::generateJointPath()
{
    if (!m_kinematicProfileValid)
    {
        emit planningError(QStringLiteral("KINEMATIC_PROFILE_REQUIRED"), QStringLiteral("尚未加载有效运动学档案，不能求解关节路径"));
        return false;
    }
    if (!m_hasJointStart)
    {
        emit planningError(QStringLiteral("JOINT_START_REQUIRED"), QStringLiteral("缺少起始关节构型，不能求解连续关节路径"));
        return false;
    }
    if (!m_hasToolPosePlan || !m_toolPosePlan.ok || !m_toolPosePlan.handoffAllowed)
    {
        emit planningError(QStringLiteral("JOINT_TOOL_POSE_REQUIRED"), QStringLiteral("缺少可交接的离线工具位姿，不能求解关节路径"));
        return false;
    }
    if (m_jointPathBusy)
    {
        emit planningError(QStringLiteral("JOINT_PATH_BUSY"), QStringLiteral("关节路径求解进行中，请等待或取消"));
        return false;
    }
    JointPathSolveRequest request;
    request.profile = m_kinematicProfile;
    request.startJoints = m_jointStartJoints;
    request.hasStartJoints = true;
    request.pathDigest = grindingPathPlanDigest(m_pathPlan);
    request.toolDigest = QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument::fromVariant(m_toolPosePlan.toVariant()).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
    for (const auto &pose : m_toolPosePlan.poses) request.baseToFlangeTargets.push_back(pose.baseToFlange);
    QVariantList profileIssues;
    if (!m_kinematicProfile.validate(&profileIssues))
    {
        const QString msg = profileIssues.isEmpty() ? QStringLiteral("运动学档案非法")
                                                    : profileIssues.first().toMap().value(QStringLiteral("message")).toString();
        m_jointPathStatus = msg;
        emit jointPathChanged();
        emit planningError(QStringLiteral("KINEMATIC_PROFILE_INVALID"), msg);
        return false;
    }
    if (m_jointPathCancel) m_jointPathCancel->store(true);
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_jointPathCancel = cancel;
    m_jointPathBusy = true;
    m_hasJointPathPlan = false;
    m_jointPathPlan = Kr210JointPathResult{};
    m_jointPathStatus = QStringLiteral("KR210 连续关节路径求解中…");
    const quint64 active = ++m_jointPathRequestId;
    m_jointPathActiveRequestId = active;
    emit jointPathChanged();
    m_jointPathWatcher.setFuture(QtConcurrent::run([request, cancel, active]() {
        return planKr210JointPath(request, active, cancel);
    }));
    return true;
}

void PlanningController::cancelJointPathPlanning()
{
    if (!m_jointPathBusy) return;
    if (m_jointPathCancel) m_jointPathCancel->store(true);
    m_jointPathStatus = QStringLiteral("正在取消连续关节路径求解…");
    emit jointPathChanged();
}

void PlanningController::invalidateJointPath(const QString &reason)
{
    const bool had = m_hasJointPathPlan || m_jointPathBusy || !m_jointPathStatus.isEmpty();
    ++m_jointPathRequestId;
    if (m_jointPathCancel) m_jointPathCancel->store(true);
    m_jointPathCancel.reset();
    m_jointPathBusy = false;
    m_hasJointPathPlan = false;
    m_jointPathPlan = Kr210JointPathResult{};
    m_jointPathStatus = reason;
    if (had) emit jointPathChanged();
}

void PlanningController::handleJointPathFinished()
{
    const Kr210JointPathResult result = m_jointPathWatcher.result();
    if (m_jointPathActiveRequestId != m_jointPathRequestId) return;
    m_jointPathBusy = false;
    m_jointPathCancel.reset();
    m_jointPathPlan = result;
    m_hasJointPathPlan = true;
    m_jointPathStatus = result.ok ? result.summary
                                  : (result.error.isEmpty() ? QStringLiteral("关节路径求解失败") : result.error);
    emit jointPathChanged();
    emit jointPathFinished(result.ok && result.handoffAllowed,
                           result.issues.isEmpty() ? result.status
                                                   : result.issues.first().toMap().value("code").toString(),
                           m_jointPathStatus);
}

QVariantMap PlanningController::checkJointPathHandoff()
{
    if (!m_hasJointPathPlan)
    {
        JointPathHandoffCheck out;
        out.ok = false; out.code = QStringLiteral("JOINT_PATH_EMPTY");
        out.reason = QStringLiteral("尚未生成关节路径，不能交接");
        return out.toVariant();
    }
    const QString currentPathDigest = grindingPathPlanDigest(m_pathPlan);
    const QString currentToolDigest = QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument::fromVariant(m_toolPosePlan.toVariant()).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
    const JointPathHandoffCheck check = checkKr210JointPathHandoff(
        m_jointPathPlan, m_kinematicProfile, m_jointStartJoints, currentToolDigest, currentPathDigest);
    if (!check.ok) emit jointPathHandoffRejected(check.code, check.reason);
    return check.toVariant();
}

/** @brief 生成打磨轨迹：存在启用目标时执行离线工艺路径规划；无目标时保留明确演示入口。 */
void PlanningController::generateTrajectory()
{
    if (!planningInputValid())
    {
        emit planningError(QStringLiteral("STALE_PLANNING_INPUT"),
                           QStringLiteral("规划输入无效，请重新执行质量检查并确认"));
        return;
    }
    bool hasEnabledTarget = false;
    for (const auto &target : m_targets)
        if (target.enabled) { hasEnabledTarget = true; break; }
    if (m_pathPlanMode == QStringLiteral("offline_restored"))
    {
        emit planningError(QStringLiteral("RESTORED_PREVIEW_ONLY"),
                           QStringLiteral("当前仅有恢复的离线预览路径，不能作为正式规划；请重新确认目标批次并重新生成，演示须显式选择"));
        return;
    }
    if (!hasEnabledTarget)
    {
        emit planningError(QStringLiteral("TARGETS_REQUIRED"),
                           QStringLiteral("没有启用的打磨目标，正式规划被阻断；演示轨迹须独立显式选择"));
        return;
    }
    QString reason;
    if (!acceptedBundleValid(reason))
    {
        emit planningError(QStringLiteral("TARGET_BATCH_REQUIRED"),
                           reason.isEmpty() ? QStringLiteral("打磨目标尚未确认或已失效，不能生成工艺路径")
                                            : reason);
        return;
    }
    if (m_pathPlanBusy)
    {
        emit planningError(QStringLiteral("PATH_BUSY"), QStringLiteral("离线路径规划进行中，请等待或取消"));
        return;
    }
    const PathPlanningRequest request = buildPathRequest();
    QVariantList requestIssues;
    if (!request.validate(&requestIssues))
    {
        const QVariantMap first = requestIssues.isEmpty() ? QVariantMap() : requestIssues.first().toMap();
        const QString field = first.value(QStringLiteral("field")).toString();
        const QString message = first.value(QStringLiteral("message")).toString();
        m_pathPlanStatus = QStringLiteral("路径参数非法（%1）：%2").arg(field, message);
        m_pathPlanMode = QStringLiteral("invalid");
        m_hasPathPlan = false;
        emit pathPlanChanged();
        emit planningError(QStringLiteral("PATH_PARAM_INVALID"),
                           QStringLiteral("字段 %1：%2").arg(field, message));
        return;
    }
    const auto cloud = currentProcessedCloud();
    if (!cloud)
    {
        emit planningError(QStringLiteral("TARGET_CONTEXT_INVALID"), QStringLiteral("缺少当前处理点云，无法生成路径"));
        return;
    }
    if (m_pathCancel) m_pathCancel->store(true);
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_pathCancel = cancel;
    m_pathPlanBusy = true;
    m_pathPlanStatus = QStringLiteral("离线工艺路径规划中…");
    m_pathPlanMode = QStringLiteral("planning");
    m_hasPathPlan = false;
    m_pathPlan = GrindingPathPlan{};
    m_targetOrderSuggestion.clear();
    m_trajectoryPoints = 0;
    m_pathLengthM = 0.0;
    m_estimatedTimeSec = 0.0;
    updatePathPreviewOverlay();
    const quint64 activeRequestId = ++m_pathRequestId;
    m_pathActiveRequestId = activeRequestId;
    const auto bundle = m_confirmedBundle;
    emit pathPlanChanged();
    m_pathWatcher.setFuture(QtConcurrent::run([bundle, cloud, request, cancel]() {
        return planGrindingPath(*bundle, *cloud, request, 0, cancel);
    }));
}

void PlanningController::generateDemoTrajectory()
{
    if (!planningInputValid())
    {
        emit planningError(QStringLiteral("STALE_PLANNING_INPUT"),
                           QStringLiteral("规划输入无效，请重新执行质量检查并确认"));
        return;
    }
    // 独立演示入口：必须由调用方显式请求，结果不进入正式规划交接。
    ++m_pathRequestId;
    if (m_pathCancel) m_pathCancel->store(true);
    m_pathCancel.reset();
    m_pathPlanBusy = false;
    m_hasPathPlan = false;
    m_pathPlan = GrindingPathPlan{};
    m_pathPlanMode = QStringLiteral("demo");
    m_pathPlanStatus = QStringLiteral("独立演示轨迹数值（非真实路径，不参与正式规划）");
    m_trajectoryPoints = 1200;
    m_pathLengthM = 12.6;
    m_estimatedTimeSec = 522.0;
    updatePathPreviewOverlay();
    emit pathPlanChanged();
    emit trajectoryPointsChanged();
    emit pathLengthMChanged();
    emit estimatedTimeSecChanged();
    emit trajectoryGenerated();
}

/** @brief 清除轨迹及离线路径结果/预览（撤销过期结果）。 */
void PlanningController::clearTrajectory()
{
    ++m_pathRequestId;
    if (m_pathCancel) m_pathCancel->store(true);
    m_pathCancel.reset();
    const bool had = m_pathPlanBusy || m_hasPathPlan || m_trajectoryPoints != 0 ||
                     m_pathPlanMode != QStringLiteral("none") || !m_pathPlanStatus.isEmpty();
    m_pathPlanBusy = false;
    m_hasPathPlan = false;
    m_pathPlan = GrindingPathPlan{};
    m_pathPlanMode = QStringLiteral("none");
    m_pathPlanStatus.clear();
    m_targetOrderSuggestion.clear();
    m_trajectoryPoints = 0;
    m_pathLengthM = 0.0;
    m_estimatedTimeSec = 0.0;
    if (had) updatePathPreviewOverlay();
    emit trajectoryPointsChanged();
    emit pathLengthMChanged();
    emit estimatedTimeSecChanged();
    if (had) emit pathPlanChanged();
}

} // namespace sanding_ui
