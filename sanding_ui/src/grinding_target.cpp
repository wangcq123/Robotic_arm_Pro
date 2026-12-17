/**
 * @file grinding_target.cpp
 * @brief 打磨目标契约、序列化与有界空间索引实现。
 */
#include "sanding_ui/grinding_target.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QElapsedTimer>
#include <QSaveFile>
#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace sanding_ui {

namespace {

bool finite3(const std::array<double, 3> &p) {
    return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
}

bool readPoint(const QVariant &value, std::array<double, 3> &point) {
    const QVariantList list = value.toList();
    if (list.size() != 3) return false;
    for (int i = 0; i < 3; ++i) {
        bool ok = false;
        point[size_t(i)] = list.at(i).toDouble(&ok);
        if (!ok || !std::isfinite(point[size_t(i)])) return false;
    }
    return true;
}

QVariantList writePoint(const std::array<double, 3> &point) {
    return {point[0], point[1], point[2]};
}

QString kindToString(GrindingTargetKind kind) {
    return kind == GrindingTargetKind::Face ? QStringLiteral("face") : QStringLiteral("line");
}

double variantDouble(const QVariantMap &map, const QString &key, double fallback, bool &ok) {
    bool converted = false;
    const double value = map.value(key, fallback).toDouble(&converted);
    ok = converted && std::isfinite(value);
    return ok ? value : fallback;
}

int variantInt(const QVariantMap &map, const QString &key, int fallback, bool &ok) {
    bool converted = false;
    const int value = map.value(key, fallback).toInt(&converted);
    ok = converted;
    return ok ? value : fallback;
}

} // namespace

QString grindingTargetKindName(GrindingTargetKind kind) {
    return kindToString(kind);
}

bool grindingTargetKindFromName(const QString &name, GrindingTargetKind &kind) {
    if (name == QStringLiteral("face")) { kind = GrindingTargetKind::Face; return true; }
    if (name == QStringLiteral("line")) { kind = GrindingTargetKind::Line; return true; }
    return false;
}

QString grindingTargetStateName(GrindingTargetState state) {
    switch (state) {
    case GrindingTargetState::Draft: return QStringLiteral("DRAFT");
    case GrindingTargetState::Ready: return QStringLiteral("READY");
    case GrindingTargetState::Confirmed: return QStringLiteral("CONFIRMED");
    case GrindingTargetState::Invalid: return QStringLiteral("INVALID");
    case GrindingTargetState::Stale: return QStringLiteral("STALE");
    }
    return QStringLiteral("INVALID");
}

bool GeometryContext::validate(QString &error) const {
    if (targetFrame != QStringLiteral("workpiece")) {
        error = QStringLiteral("目标坐标系必须为 workpiece");
        return false;
    }
    if (sourceUnit != QStringLiteral("mm")) {
        error = QStringLiteral("目标单位必须为毫米");
        return false;
    }
    if (geometryDigest.size() != 64) {
        error = QStringLiteral("几何摘要缺失或长度非法");
        return false;
    }
    for (QChar c : geometryDigest)
        if (!QStringLiteral("0123456789abcdef").contains(c.toLower())) {
            error = QStringLiteral("几何摘要不是十六进制");
            return false;
        }
    for (double value : pose)
        if (!std::isfinite(value)) {
            error = QStringLiteral("坐标变换包含非有限值");
            return false;
        }
    if (algorithmVersion.isEmpty() || algorithmVersion.size() > 64) {
        error = QStringLiteral("算法版本非法");
        return false;
    }
    if (sourceFrame.isEmpty() || sourceFrame.size() > 64 || taskId.size() > 128) {
        error = QStringLiteral("来源坐标系或任务标识非法");
        return false;
    }
    return true;
}

QVariantMap GeometryContext::toVariant() const {
    QVariantMap map;
    map.insert(QStringLiteral("taskId"), taskId);
    map.insert(QStringLiteral("inputRevision"), QVariant::fromValue<qulonglong>(inputRevision));
    map.insert(QStringLiteral("parametersRevision"), QVariant::fromValue<qulonglong>(parametersRevision));
    map.insert(QStringLiteral("calibrationRevision"), QVariant::fromValue<qulonglong>(calibrationRevision));
    map.insert(QStringLiteral("geometryRevision"), QVariant::fromValue<qulonglong>(geometryRevision));
    map.insert(QStringLiteral("geometryDigest"), geometryDigest);
    map.insert(QStringLiteral("sourceFrame"), sourceFrame);
    map.insert(QStringLiteral("targetFrame"), targetFrame);
    map.insert(QStringLiteral("sourceUnit"), sourceUnit);
    map.insert(QStringLiteral("pose"), QVariantList{pose[0], pose[1], pose[2], pose[3], pose[4], pose[5]});
    map.insert(QStringLiteral("algorithmVersion"), algorithmVersion);
    return map;
}

bool GeometryContext::fromVariant(const QVariantMap &value, GeometryContext &context, QString &error) {
    GeometryContext parsed;
    parsed.taskId = value.value(QStringLiteral("taskId")).toString();
    parsed.geometryDigest = value.value(QStringLiteral("geometryDigest")).toString().toLower();
    parsed.sourceFrame = value.value(QStringLiteral("sourceFrame"), QStringLiteral("source")).toString();
    parsed.targetFrame = value.value(QStringLiteral("targetFrame"), QStringLiteral("workpiece")).toString();
    parsed.sourceUnit = value.value(QStringLiteral("sourceUnit"), QStringLiteral("mm")).toString();
    parsed.algorithmVersion = value.value(QStringLiteral("algorithmVersion"), QStringLiteral("grinding-target-v1")).toString();
    const QStringList revisionKeys{QStringLiteral("inputRevision"), QStringLiteral("parametersRevision"),
                                   QStringLiteral("calibrationRevision"), QStringLiteral("geometryRevision")};
    quint64 *revisions[4] = {&parsed.inputRevision, &parsed.parametersRevision,
                             &parsed.calibrationRevision, &parsed.geometryRevision};
    for (int i = 0; i < revisionKeys.size(); ++i) {
        bool ok = false;
        const qulonglong revision = value.value(revisionKeys.at(i)).toULongLong(&ok);
        if (!ok) { error = QStringLiteral("版本字段缺失或非法：%1").arg(revisionKeys.at(i)); return false; }
        *revisions[i] = quint64(revision);
    }
    const QVariantList pose = value.value(QStringLiteral("pose")).toList();
    if (pose.size() != 6) { error = QStringLiteral("坐标变换必须为 6 个有限值"); return false; }
    for (int i = 0; i < 6; ++i) {
        bool ok = false;
        parsed.pose[size_t(i)] = pose.at(i).toDouble(&ok);
        if (!ok || !std::isfinite(parsed.pose[size_t(i)])) {
            error = QStringLiteral("坐标变换必须为 6 个有限值");
            return false;
        }
    }
    if (!parsed.validate(error)) return false;
    context = parsed;
    return true;
}

bool PickRequest::validate(QString &error) const {
    if (frameId == 0) { error = QStringLiteral("拾取请求缺少渲染帧版本"); return false; }
    if (cloudRevision == 0) { error = QStringLiteral("拾取请求缺少点云版本"); return false; }
    if (layer != QStringLiteral("processed") && layer != QStringLiteral("raw")) {
        error = QStringLiteral("拾取图层非法");
        return false;
    }
    if (!std::isfinite(u) || !std::isfinite(v) || u < 0.0 || u > 1.0 || v < 0.0 || v > 1.0) {
        error = QStringLiteral("拾取坐标超出图像内容矩形");
        return false;
    }
    return true;
}

QVariantMap PickResult::toVariant() const {
    QVariantMap map;
    map.insert(QStringLiteral("ok"), ok);
    map.insert(QStringLiteral("status"), status);
    map.insert(QStringLiteral("message"), message);
    map.insert(QStringLiteral("requestId"), QVariant::fromValue<qulonglong>(requestId));
    map.insert(QStringLiteral("frameId"), QVariant::fromValue<qulonglong>(frameId));
    map.insert(QStringLiteral("cloudRevision"), QVariant::fromValue<qulonglong>(cloudRevision));
    map.insert(QStringLiteral("pointIndex"), pointIndex);
    map.insert(QStringLiteral("position"), writePoint(position));
    map.insert(QStringLiteral("ambiguous"), ambiguous);
    return map;
}

bool GrindingTarget::validate(QString &error) const {
    if (id.isEmpty() || id.size() > 64) { error = QStringLiteral("目标编号缺失或过长"); return false; }
    if (name.trimmed().isEmpty() || name.size() > 128) { error = QStringLiteral("目标名称缺失或过长"); return false; }
    if (order < 0 || order >= kMaxTargetCount) { error = QStringLiteral("目标顺序非法"); return false; }
    if (!context.validate(error)) return false;
    if (selectionMode.isEmpty() || selectionMode.size() > 32) { error = QStringLiteral("选择方式非法"); return false; }
    if (!finite3(normalSide)) { error = QStringLiteral("法向侧别包含非有限值"); return false; }
    const double normalLength = std::sqrt(normalSide[0] * normalSide[0] + normalSide[1] * normalSide[1] +
                                           normalSide[2] * normalSide[2]);
    if (normalLength < 1e-9) { error = QStringLiteral("法向侧别不能为零向量"); return false; }
    if (!quality.message.isEmpty() && quality.message.size() > 512) {
        error = QStringLiteral("质量说明过长");
        return false;
    }
    if (quality.ruleId.size() > 64 || quality.ruleType.size() > 32) {
        error = QStringLiteral("目标质量规则标识过长");
        return false;
    }
    if (!quality.ruleType.isEmpty() && quality.ruleType != QStringLiteral("plane_reference") &&
        quality.ruleType != QStringLiteral("surface_geometry")) {
        error = QStringLiteral("目标质量规则集非法");
        return false;
    }
    if (quality.areaMm2 >= 0.0 && !std::isfinite(quality.areaMm2)) {
        error = QStringLiteral("面积包含非有限值");
        return false;
    }

    if (kind == GrindingTargetKind::Face) {
        if (pointIndices.empty() || pointIndices.size() > size_t(kMaxTargetPoints)) {
            error = QStringLiteral("面目标支持点为空或超过上限");
            return false;
        }
        std::vector<int> sorted = pointIndices;
        std::sort(sorted.begin(), sorted.end());
        if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end()) {
            error = QStringLiteral("面目标支持点包含重复索引");
            return false;
        }
        if (sorted.front() < 0) { error = QStringLiteral("面目标支持点索引非法"); return false; }
        if (areaMm2 >= 0.0 && areaMethod.startsWith(QStringLiteral("unavailable"))) {
            error = QStringLiteral("面积缺少计算方法标识");
            return false;
        }
        if (areaMm2 < 0.0 && !areaMethod.startsWith(QStringLiteral("unavailable"))) {
            error = QStringLiteral("面积不可用时不应声明计算方法");
            return false;
        }
    } else {
        if (widthMm < -1.0 || !std::isfinite(widthMm) || widthMm > kMaxLineWidthMm) {
            error = QStringLiteral("线宽非法");
            return false;
        }
        if (!std::isfinite(offsetMm) || std::abs(offsetMm) > kMaxLineOffsetMm) {
            error = QStringLiteral("线法向偏置非法");
            return false;
        }
        if (passes < 1 || passes > kMaxLinePasses) {
            error = QStringLiteral("打磨道数非法");
            return false;
        }
        if (belongsToFaceId.size() > 64) {
            error = QStringLiteral("所属面标识过长");
            return false;
        }
        if (bandUnsupportedSamples < 0 || bandMessage.size() > 512) {
            error = QStringLiteral("带宽校验结果非法");
            return false;
        }
        // 带宽校验必须记录实际使用的线宽；线宽缺失或改变后旧结果不得继续有效。
        if (bandChecked && widthMm < 0.0) {
            error = QStringLiteral("线宽未配置但存在带宽校验结果");
            return false;
        }
        if (bandChecked && std::abs(bandWidthMm - widthMm) > 1e-9) {
            error = QStringLiteral("带宽校验结果与当前线宽不一致");
            return false;
        }
        if (!bandChecked && bandPassed) {
            error = QStringLiteral("缺少带宽校验记录但声明通过");
            return false;
        }
        if (controlPoints.size() > size_t(kMaxControlPoints)) {
            error = QStringLiteral("控制点超过上限");
            return false;
        }
        const size_t minimum = closed ? 3u : 2u;
        if (controlPoints.size() < minimum) {
            error = closed ? QStringLiteral("闭合线至少需要三个不同控制点")
                           : QStringLiteral("开放线至少需要两个不同控制点");
            return false;
        }
        for (const auto &point : controlPoints)
            if (!finite3(point)) { error = QStringLiteral("控制点包含非有限值"); return false; }
        for (size_t i = 1; i < controlPoints.size(); ++i) {
            const double dx = controlPoints[i][0] - controlPoints[i - 1][0];
            const double dy = controlPoints[i][1] - controlPoints[i - 1][1];
            const double dz = controlPoints[i][2] - controlPoints[i - 1][2];
            if (dx * dx + dy * dy + dz * dz < 1e-12) {
                error = QStringLiteral("相邻控制点重复或线段长度为零");
                return false;
            }
        }
        if (closed) {
            const auto &first = controlPoints.front();
            const auto &last = controlPoints.back();
            const double dx = first[0] - last[0], dy = first[1] - last[1], dz = first[2] - last[2];
            if (dx * dx + dy * dy + dz * dz < 1e-12) {
                error = QStringLiteral("闭合线末点与首点重复");
                return false;
            }
        }
        if (!std::isfinite(lengthMm) || lengthMm < 0.0) {
            error = QStringLiteral("线长非法");
            return false;
        }
        if (sampledPoints.size() == 1) {
            error = QStringLiteral("贴面采样点数量非法");
            return false;
        }
        for (const auto &point : sampledPoints)
            if (!finite3(point)) { error = QStringLiteral("贴面采样点包含非有限值"); return false; }
    }
    return true;
}

QVariantMap GrindingTarget::toVariant() const {
    QVariantMap map;
    map.insert(QStringLiteral("id"), id);
    map.insert(QStringLiteral("name"), name);
    map.insert(QStringLiteral("kind"), grindingTargetKindName(kind));
    map.insert(QStringLiteral("state"), grindingTargetStateName(state));
    map.insert(QStringLiteral("enabled"), enabled);
    map.insert(QStringLiteral("order"), order);
    map.insert(QStringLiteral("orderLocked"), orderLocked);
    map.insert(QStringLiteral("context"), context.toVariant());
    map.insert(QStringLiteral("selectionMode"), selectionMode);
    map.insert(QStringLiteral("source"), source);
    map.insert(QStringLiteral("candidateId"), candidateId);
    QVariantList indices;
    indices.reserve(int(pointIndices.size()));
    for (int index : pointIndices) indices.push_back(index);
    map.insert(QStringLiteral("pointIndices"), indices);
    QVariantList control;
    control.reserve(int(controlPoints.size()));
    for (const auto &point : controlPoints) control.push_back(writePoint(point));
    map.insert(QStringLiteral("controlPoints"), control);
    QVariantList sampled;
    sampled.reserve(int(sampledPoints.size()));
    for (const auto &point : sampledPoints) sampled.push_back(writePoint(point));
    map.insert(QStringLiteral("sampledPoints"), sampled);
    map.insert(QStringLiteral("normalSide"), writePoint(normalSide));
    map.insert(QStringLiteral("widthMm"), widthMm);
    map.insert(QStringLiteral("belongsToFaceId"), belongsToFaceId);
    map.insert(QStringLiteral("offsetMm"), offsetMm);
    map.insert(QStringLiteral("passes"), passes);
    map.insert(QStringLiteral("bandChecked"), bandChecked);
    map.insert(QStringLiteral("bandPassed"), bandPassed);
    map.insert(QStringLiteral("bandWidthMm"), bandWidthMm);
    map.insert(QStringLiteral("bandUnsupportedSamples"), bandUnsupportedSamples);
    map.insert(QStringLiteral("bandMessage"), bandMessage);
    map.insert(QStringLiteral("closed"), closed);
    map.insert(QStringLiteral("reversed"), reversed);
    map.insert(QStringLiteral("lengthMm"), lengthMm);
    map.insert(QStringLiteral("areaMm2"), areaMm2);
    map.insert(QStringLiteral("areaMethod"), areaMethod);
    QVariantMap qualityMap;
    qualityMap.insert(QStringLiteral("checked"), quality.checked);
    qualityMap.insert(QStringLiteral("passed"), quality.passed);
    qualityMap.insert(QStringLiteral("ruleId"), quality.ruleId);
    qualityMap.insert(QStringLiteral("ruleType"), quality.ruleType);
    qualityMap.insert(QStringLiteral("message"), quality.message);
    qualityMap.insert(QStringLiteral("lengthMm"), quality.lengthMm);
    qualityMap.insert(QStringLiteral("areaMm2"), quality.areaMm2);
    qualityMap.insert(QStringLiteral("boundaryCount"), quality.boundaryCount);
    map.insert(QStringLiteral("quality"), qualityMap);
    return map;
}

bool GrindingTarget::fromVariant(const QVariantMap &value, GrindingTarget &target, QString &error) {
    GrindingTarget parsed;
    parsed.id = value.value(QStringLiteral("id")).toString();
    parsed.name = value.value(QStringLiteral("name")).toString();
    if (!grindingTargetKindFromName(value.value(QStringLiteral("kind")).toString(), parsed.kind)) {
        error = QStringLiteral("目标类型非法");
        return false;
    }
    const QString state = value.value(QStringLiteral("state"), QStringLiteral("DRAFT")).toString();
    if (state == QStringLiteral("DRAFT")) parsed.state = GrindingTargetState::Draft;
    else if (state == QStringLiteral("READY")) parsed.state = GrindingTargetState::Ready;
    else if (state == QStringLiteral("CONFIRMED")) parsed.state = GrindingTargetState::Confirmed;
    else if (state == QStringLiteral("STALE")) parsed.state = GrindingTargetState::Stale;
    else if (state == QStringLiteral("INVALID")) parsed.state = GrindingTargetState::Invalid;
    else { error = QStringLiteral("目标状态非法"); return false; }
    parsed.enabled = value.value(QStringLiteral("enabled"), true).toBool();
    bool ok = false;
    parsed.order = variantInt(value, QStringLiteral("order"), 0, ok);
    parsed.orderLocked = value.value(QStringLiteral("orderLocked"), false).toBool();
    if (!ok) { error = QStringLiteral("目标顺序非法"); return false; }
    if (!GeometryContext::fromVariant(value.value(QStringLiteral("context")).toMap(), parsed.context, error))
        return false;
    parsed.selectionMode = value.value(QStringLiteral("selectionMode")).toString();
    parsed.source = value.value(QStringLiteral("source")).toString();
    parsed.candidateId = value.value(QStringLiteral("candidateId")).toString();

    const QVariantList indices = value.value(QStringLiteral("pointIndices")).toList();
    if (indices.size() > kMaxTargetPoints) { error = QStringLiteral("支持点超过上限"); return false; }
    parsed.pointIndices.reserve(size_t(indices.size()));
    for (const QVariant &item : indices) {
        bool converted = false;
        const int index = item.toInt(&converted);
        if (!converted || index < 0) { error = QStringLiteral("支持点索引非法"); return false; }
        parsed.pointIndices.push_back(index);
    }
    const QVariantList control = value.value(QStringLiteral("controlPoints")).toList();
    if (control.size() > kMaxControlPoints) { error = QStringLiteral("控制点超过上限"); return false; }
    parsed.controlPoints.reserve(size_t(control.size()));
    for (const QVariant &item : control) {
        std::array<double, 3> point{};
        if (!readPoint(item, point)) { error = QStringLiteral("控制点包含非有限值"); return false; }
        parsed.controlPoints.push_back(point);
    }
    const QVariantList sampled = value.value(QStringLiteral("sampledPoints")).toList();
    if (sampled.size() > kMaxControlPoints) { error = QStringLiteral("贴面采样点超过上限"); return false; }
    parsed.sampledPoints.reserve(size_t(sampled.size()));
    for (const QVariant &item : sampled) {
        std::array<double, 3> point{};
        if (!readPoint(item, point)) { error = QStringLiteral("贴面采样点包含非有限值"); return false; }
        parsed.sampledPoints.push_back(point);
    }
    if (!readPoint(value.value(QStringLiteral("normalSide")), parsed.normalSide)) {
        error = QStringLiteral("法向侧别非法");
        return false;
    }
    parsed.widthMm = variantDouble(value, QStringLiteral("widthMm"), -1.0, ok);
    if (!ok) { error = QStringLiteral("线宽非法"); return false; }
    parsed.belongsToFaceId = value.value(QStringLiteral("belongsToFaceId")).toString();
    parsed.offsetMm = variantDouble(value, QStringLiteral("offsetMm"), 0.0, ok);
    if (!ok) { error = QStringLiteral("线法向偏置非法"); return false; }
    parsed.passes = variantInt(value, QStringLiteral("passes"), 1, ok);
    if (!ok) { error = QStringLiteral("打磨道数非法"); return false; }
    parsed.bandChecked = value.value(QStringLiteral("bandChecked"), false).toBool();
    parsed.bandPassed = value.value(QStringLiteral("bandPassed"), false).toBool();
    parsed.bandWidthMm = variantDouble(value, QStringLiteral("bandWidthMm"), -1.0, ok);
    if (!ok) { error = QStringLiteral("带宽校验线宽非法"); return false; }
    parsed.bandUnsupportedSamples = variantInt(value, QStringLiteral("bandUnsupportedSamples"), 0, ok);
    if (!ok || parsed.bandUnsupportedSamples < 0) { error = QStringLiteral("带宽校验采样数非法"); return false; }
    parsed.bandMessage = value.value(QStringLiteral("bandMessage")).toString();
    parsed.closed = value.value(QStringLiteral("closed"), false).toBool();
    parsed.reversed = value.value(QStringLiteral("reversed"), false).toBool();
    parsed.lengthMm = variantDouble(value, QStringLiteral("lengthMm"), 0.0, ok);
    if (!ok) { error = QStringLiteral("线长非法"); return false; }
    parsed.areaMm2 = variantDouble(value, QStringLiteral("areaMm2"), -1.0, ok);
    if (!ok) { error = QStringLiteral("面积非法"); return false; }
    parsed.areaMethod = value.value(QStringLiteral("areaMethod"), QStringLiteral("unavailable")).toString();

    const QVariantMap quality = value.value(QStringLiteral("quality")).toMap();
    parsed.quality.checked = quality.value(QStringLiteral("checked"), false).toBool();
    parsed.quality.passed = quality.value(QStringLiteral("passed"), false).toBool();
    parsed.quality.ruleId = quality.value(QStringLiteral("ruleId")).toString();
    parsed.quality.ruleType = quality.value(QStringLiteral("ruleType")).toString();
    parsed.quality.message = quality.value(QStringLiteral("message")).toString();
    parsed.quality.lengthMm = quality.value(QStringLiteral("lengthMm"), 0.0).toDouble();
    parsed.quality.areaMm2 = quality.value(QStringLiteral("areaMm2"), -1.0).toDouble();
    parsed.quality.boundaryCount = quality.value(QStringLiteral("boundaryCount"), 0).toInt();
    if (!parsed.validate(error)) return false;
    target = parsed;
    return true;
}

bool FeatureCandidate::validate(QString &error) const {
    if (id.isEmpty() || id.size() > 64) { error = QStringLiteral("候选编号缺失或过长"); return false; }
    if (featureType != QStringLiteral("parting_line") && featureType != QStringLiteral("burr_line")) {
        error = QStringLiteral("候选特征类型非法");
        return false;
    }
    if (!std::isfinite(score)) { error = QStringLiteral("候选评分包含非有限值"); return false; }
    if (algorithmVersion.isEmpty() || algorithmVersion.size() > 64) {
        error = QStringLiteral("候选算法版本非法");
        return false;
    }
    if (controlPoints.size() < 2 || controlPoints.size() > size_t(kMaxControlPoints)) {
        error = QStringLiteral("候选控制点数量非法");
        return false;
    }
    for (const auto &point : controlPoints)
        if (!finite3(point)) { error = QStringLiteral("候选控制点包含非有限值"); return false; }
    for (const auto &point : evidencePoints) {
        if (!finite3(point) || evidencePoints.size() > size_t(kMaxTargetPoints)) {
            error = QStringLiteral("候选证据点非法");
            return false;
        }
    }
    if (!std::isfinite(lengthMm) || lengthMm < 0.0 || !std::isfinite(maxGapMm) || maxGapMm < 0.0) {
        error = QStringLiteral("候选长度或缺口非法");
        return false;
    }
    if (!std::isfinite(evidenceStrength) || evidenceStrength < 0.0 || evidenceStrength > 1.0) {
        error = QStringLiteral("候选证据强度非法");
        return false;
    }
    if (supportPoints < 0 || supportPoints > kMaxFeaturePoints) {
        error = QStringLiteral("候选支持点数非法");
        return false;
    }
    return true;
}

QVariantMap FeatureCandidate::toVariant() const {
    QVariantMap map;
    map.insert(QStringLiteral("id"), id);
    map.insert(QStringLiteral("featureType"), featureType);
    map.insert(QStringLiteral("score"), score);
    map.insert(QStringLiteral("algorithmVersion"), algorithmVersion);
    QVariantList points;
    for (const auto &point : controlPoints) points.push_back(writePoint(point));
    map.insert(QStringLiteral("controlPoints"), points);
    QVariantList evidence;
    for (const auto &point : evidencePoints) evidence.push_back(writePoint(point));
    map.insert(QStringLiteral("evidencePoints"), evidence);
    map.insert(QStringLiteral("hasBranch"), hasBranch);
    map.insert(QStringLiteral("hasGap"), hasGap);
    map.insert(QStringLiteral("lengthMm"), lengthMm);
    map.insert(QStringLiteral("maxGapMm"), maxGapMm);
    map.insert(QStringLiteral("evidenceStrength"), evidenceStrength);
    map.insert(QStringLiteral("supportPoints"), supportPoints);
    return map;
}

bool FeatureCandidate::fromVariant(const QVariantMap &value, FeatureCandidate &candidate, QString &error) {
    FeatureCandidate parsed;
    parsed.id = value.value(QStringLiteral("id")).toString();
    parsed.featureType = value.value(QStringLiteral("featureType")).toString();
    parsed.algorithmVersion = value.value(QStringLiteral("algorithmVersion")).toString();
    bool ok = false;
    parsed.score = variantDouble(value, QStringLiteral("score"), 0.0, ok);
    if (!ok) { error = QStringLiteral("候选评分非法"); return false; }
    parsed.hasBranch = value.value(QStringLiteral("hasBranch"), false).toBool();
    parsed.hasGap = value.value(QStringLiteral("hasGap"), false).toBool();
    parsed.lengthMm = variantDouble(value, QStringLiteral("lengthMm"), 0.0, ok);
    if (!ok) { error = QStringLiteral("候选长度非法"); return false; }
    parsed.maxGapMm = variantDouble(value, QStringLiteral("maxGapMm"), 0.0, ok);
    if (!ok) { error = QStringLiteral("候选缺口非法"); return false; }
    parsed.evidenceStrength = variantDouble(value, QStringLiteral("evidenceStrength"), 0.0, ok);
    if (!ok) { error = QStringLiteral("候选证据强度非法"); return false; }
    parsed.supportPoints = variantInt(value, QStringLiteral("supportPoints"), 0, ok);
    if (!ok) { error = QStringLiteral("候选支持点数非法"); return false; }
    const QVariantList points = value.value(QStringLiteral("controlPoints")).toList();
    if (points.size() > kMaxControlPoints) { error = QStringLiteral("候选控制点超过上限"); return false; }
    for (const QVariant &item : points) {
        std::array<double, 3> point{};
        if (!readPoint(item, point)) { error = QStringLiteral("候选控制点非法"); return false; }
        parsed.controlPoints.push_back(point);
    }
    const QVariantList evidence = value.value(QStringLiteral("evidencePoints")).toList();
    if (evidence.size() > kMaxTargetPoints) { error = QStringLiteral("候选证据点超过上限"); return false; }
    for (const QVariant &item : evidence) {
        std::array<double, 3> point{};
        if (!readPoint(item, point)) { error = QStringLiteral("候选证据点非法"); return false; }
        parsed.evidencePoints.push_back(point);
    }
    if (!parsed.validate(error)) return false;
    candidate = parsed;
    return true;
}

bool ConfirmedTargetBundle::validate(QString &error) const {
    if (schemaVersion != kGrindingTargetSchemaVersion) {
        error = QStringLiteral("目标批次 schema 版本不支持");
        return false;
    }
    if (!context.validate(error)) return false;
    if (selectionRevision == 0) { error = QStringLiteral("目标批次缺少选择版本"); return false; }
    if (createdAt.isEmpty() || createdAt.size() > 64) { error = QStringLiteral("目标批次创建时间非法"); return false; }
    if (mode != QStringLiteral("offline")) { error = QStringLiteral("目标批次必须标记为离线"); return false; }
    if (hardwareValidated) { error = QStringLiteral("目标批次不得声明硬件验收"); return false; }
    if (targets.empty() || targets.size() > size_t(kMaxTargetCount)) {
        error = QStringLiteral("目标批次数量非法");
        return false;
    }
    std::unordered_set<QString> ids;
    bool hasEnabled = false;
    for (const auto &target : targets) {
        if (!target.validate(error)) return false;
        if (!ids.insert(target.id).second) { error = QStringLiteral("目标编号重复"); return false; }
        if (target.state != GrindingTargetState::Confirmed || !target.quality.checked || !target.quality.passed) {
            error = QStringLiteral("目标批次包含未确认或质量未通过的目标");
            return false;
        }
        hasEnabled = hasEnabled || target.enabled;
    }
    if (!hasEnabled) { error = QStringLiteral("目标批次没有启用的有效目标"); return false; }
    return true;
}

QVariantMap ConfirmedTargetBundle::toVariant() const {
    QVariantMap map;
    map.insert(QStringLiteral("schemaVersion"), schemaVersion);
    map.insert(QStringLiteral("context"), context.toVariant());
    map.insert(QStringLiteral("selectionRevision"), QVariant::fromValue<qulonglong>(selectionRevision));
    map.insert(QStringLiteral("createdAt"), createdAt);
    map.insert(QStringLiteral("mode"), mode);
    map.insert(QStringLiteral("hardwareValidated"), hardwareValidated);
    QVariantList list;
    list.reserve(int(targets.size()));
    for (const auto &target : targets) list.push_back(target.toVariant());
    map.insert(QStringLiteral("targets"), list);
    return map;
}

bool ConfirmedTargetBundle::fromVariant(const QVariantMap &value, ConfirmedTargetBundle &bundle, QString &error) {
    ConfirmedTargetBundle parsed;
    bool ok = false;
    const int schema = variantInt(value, QStringLiteral("schemaVersion"), 0, ok);
    if (!ok || schema != kGrindingTargetSchemaVersion) {
        error = QStringLiteral("目标批次 schema 版本不支持");
        return false;
    }
    parsed.schemaVersion = schema;
    if (!GeometryContext::fromVariant(value.value(QStringLiteral("context")).toMap(), parsed.context, error))
        return false;
    const qulonglong revision = value.value(QStringLiteral("selectionRevision")).toULongLong(&ok);
    if (!ok) { error = QStringLiteral("目标批次缺少选择版本"); return false; }
    parsed.selectionRevision = quint64(revision);
    parsed.createdAt = value.value(QStringLiteral("createdAt")).toString();
    parsed.mode = value.value(QStringLiteral("mode"), QStringLiteral("offline")).toString();
    parsed.hardwareValidated = value.value(QStringLiteral("hardwareValidated"), false).toBool();
    const QVariantList list = value.value(QStringLiteral("targets")).toList();
    if (list.size() > kMaxTargetCount) { error = QStringLiteral("目标批次数量超过上限"); return false; }
    for (const QVariant &item : list) {
        GrindingTarget target;
        if (!GrindingTarget::fromVariant(item.toMap(), target, error)) return false;
        parsed.targets.push_back(std::move(target));
    }
    if (!parsed.validate(error)) return false;
    bundle = parsed;
    return true;
}

bool GrindingTargetDocument::validate(QString &error) const {
    if (schemaVersion != 1) { error = QStringLiteral("目标文档 schema 版本不支持"); return false; }
    if (savedAt.isEmpty() || savedAt.size() > 64) { error = QStringLiteral("目标文档保存时间非法"); return false; }
    if (mode != QStringLiteral("offline")) { error = QStringLiteral("目标文档必须标记为离线"); return false; }
    if (hardwareValidated) { error = QStringLiteral("目标文档不得声明硬件验收"); return false; }
    if (!context.validate(error)) return false;
    if (targets.size() > size_t(kMaxTargetCount)) { error = QStringLiteral("目标数量超过上限"); return false; }
    std::unordered_set<QString> ids;
    for (const auto &target : targets) {
        if (!target.validate(error)) return false;
        if (!ids.insert(target.id).second) { error = QStringLiteral("目标编号重复"); return false; }
        if (target.state == GrindingTargetState::Confirmed) {
            error = QStringLiteral("目标文件不得包含已确认对象");
            return false;
        }
    }
    return true;
}

QVariantMap GrindingTargetDocument::toVariant() const {
    QVariantMap map;
    map.insert(QStringLiteral("schemaVersion"), schemaVersion);
    map.insert(QStringLiteral("savedAt"), savedAt);
    map.insert(QStringLiteral("mode"), mode);
    map.insert(QStringLiteral("hardwareValidated"), hardwareValidated);
    map.insert(QStringLiteral("context"), context.toVariant());
    map.insert(QStringLiteral("selectionRevision"), QVariant::fromValue<qulonglong>(selectionRevision));
    QVariantList list;
    list.reserve(int(targets.size()));
    for (const auto &target : targets) list.push_back(target.toVariant());
    map.insert(QStringLiteral("targets"), list);
    return map;
}

bool GrindingTargetDocument::fromVariant(const QVariantMap &value, GrindingTargetDocument &document,
                                         QString &error) {
    GrindingTargetDocument parsed;
    bool ok = false;
    parsed.schemaVersion = variantInt(value, QStringLiteral("schemaVersion"), 0, ok);
    if (!ok || parsed.schemaVersion != 1) { error = QStringLiteral("目标文档 schema 版本不支持"); return false; }
    parsed.savedAt = value.value(QStringLiteral("savedAt")).toString();
    parsed.mode = value.value(QStringLiteral("mode"), QStringLiteral("offline")).toString();
    parsed.hardwareValidated = value.value(QStringLiteral("hardwareValidated"), false).toBool();
    if (!GeometryContext::fromVariant(value.value(QStringLiteral("context")).toMap(), parsed.context, error))
        return false;
    const qulonglong revision = value.value(QStringLiteral("selectionRevision")).toULongLong(&ok);
    if (!ok) { error = QStringLiteral("目标文档选择版本非法"); return false; }
    parsed.selectionRevision = quint64(revision);
    const QVariantList list = value.value(QStringLiteral("targets")).toList();
    if (list.size() > kMaxTargetCount) { error = QStringLiteral("目标数量超过上限"); return false; }
    parsed.targets.reserve(size_t(list.size()));
    for (const QVariant &item : list) {
        GrindingTarget target;
        if (!GrindingTarget::fromVariant(item.toMap(), target, error)) return false;
        parsed.targets.push_back(std::move(target));
    }
    if (!parsed.validate(error)) return false;
    document = std::move(parsed);
    return true;
}

bool saveTargetDocumentFile(const QString &path, const GrindingTargetDocument &document,
                            QString &error, qint64 maxBytes) {
    if (path.trimmed().isEmpty()) { error = QStringLiteral("目标文件路径为空"); return false; }
    if (maxBytes <= 0 || maxBytes > kMaxTargetFileBytes) {
        error = QStringLiteral("目标文件大小上限非法");
        return false;
    }
    if (!document.validate(error)) return false;
    const QByteArray data = QJsonDocument(QJsonObject::fromVariantMap(document.toVariant()))
                                .toJson(QJsonDocument::Compact);
    if (data.isEmpty()) { error = QStringLiteral("目标文档序列化为空"); return false; }
    if (qint64(data.size()) > maxBytes) {
        error = QStringLiteral("目标文档序列化后超过 %1 字节上限").arg(maxBytes);
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = QStringLiteral("无法写入目标文件：") + file.errorString();
        return false;
    }
    if (file.write(data) != data.size()) {
        error = QStringLiteral("写入目标文件不完整");
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        error = QStringLiteral("目标文件提交失败：") + file.errorString();
        return false;
    }
    return true;
}

bool loadTargetDocumentFile(const QString &path, GrindingTargetDocument &document,
                            QString &error, qint64 maxBytes) {
    if (maxBytes <= 0 || maxBytes > kMaxTargetFileBytes) {
        error = QStringLiteral("目标文件大小上限非法");
        return false;
    }
    QFile file(path);
    if (!file.exists()) { error = QStringLiteral("目标文件不存在"); return false; }
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("无法读取目标文件：") + file.errorString();
        return false;
    }
    if (file.size() <= 0 || file.size() > maxBytes) {
        error = QStringLiteral("目标文件为空或超过 %1 字节上限").arg(maxBytes);
        return false;
    }
    const QByteArray data = file.read(maxBytes + 1);
    if (qint64(data.size()) > maxBytes) {
        error = QStringLiteral("目标文件超过 %1 字节上限").arg(maxBytes);
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument json = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !json.isObject()) {
        error = QStringLiteral("目标文件损坏或不是有效 JSON 对象：") + parseError.errorString();
        return false;
    }
    GrindingTargetDocument parsed;
    if (!GrindingTargetDocument::fromVariant(json.object().toVariantMap(), parsed, error)) return false;
    document = std::move(parsed);
    return true;
}

QString pointCloudDigest(const BackendPointCloud &cloud) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const int count = qBound(0, cloud.validCount, int(cloud.xyz.size() / 3));
    hash.addData(reinterpret_cast<const char *>(cloud.xyz.data()), int(quint64(count) * 3 * sizeof(float)));
    const quint64 countValue = quint64(count);
    hash.addData(reinterpret_cast<const char *>(&countValue), int(sizeof(countValue)));
    return QString::fromLatin1(hash.result().toHex());
}

FaceComponentSplit splitFaceComponents(const BackendPointCloud &cloud,
                                       const std::vector<int> &pointIndices,
                                       double connectRadiusMm, int minPoints,
                                       int maxComponents, qint64 maxChecks,
                                       const std::shared_ptr<std::atomic_bool> &cancel) {
    FaceComponentSplit result;
    result.inputCount = int(pointIndices.size());
    if (!std::isfinite(connectRadiusMm) || connectRadiusMm <= 0.0 || connectRadiusMm > 100.0) {
        result.error = QStringLiteral("连通面邻接半径非法");
        return result;
    }
    if (minPoints < 1 || minPoints > kMaxTargetPoints) {
        result.error = QStringLiteral("连通面最小点数非法");
        return result;
    }
    if (maxComponents < 1 || maxComponents > 256) {
        result.error = QStringLiteral("连通面数量上限非法");
        return result;
    }
    if (pointIndices.empty()) {
        result.ok = true;
        return result;
    }
    if (pointIndices.size() > size_t(kMaxTargetPoints)) {
        result.error = QStringLiteral("连通面输入点数超过上限");
        return result;
    }
    const int total = qBound(0, cloud.validCount, int(cloud.xyz.size() / 3));
    std::unordered_map<int, int> localOf;
    localOf.reserve(pointIndices.size() * 2 + 1);
    for (size_t i = 0; i < pointIndices.size(); ++i) {
        const int id = pointIndices[i];
        if (id < 0 || id >= total) {
            result.error = QStringLiteral("连通面输入包含越界点序号");
            return result;
        }
        localOf[id] = int(i);
    }
    TargetSpatialIndex::Options options;
    options.cellMm = connectRadiusMm;
    options.maxPoints = int(pointIndices.size());
    options.maxChecks = maxChecks;
    TargetSpatialIndex index;
    QString error;
    if (!index.build(cloud, pointIndices, options, error, cancel)) {
        result.cancelled = cancel && cancel->load();
        result.error = error;
        return result;
    }
    std::vector<unsigned char> visited(pointIndices.size(), 0);
    std::vector<int> queue;
    queue.reserve(pointIndices.size());
    std::vector<int> neighbors;
    for (size_t start = 0; start < pointIndices.size(); ++start) {
        if (visited[start]) continue;
        if (cancel && cancel->load()) {
            result.cancelled = true;
            result.error = QStringLiteral("连通面分离已取消");
            return result;
        }
        FaceComponent component;
        queue.clear();
        queue.push_back(int(start));
        visited[start] = 1;
        for (size_t head = 0; head < queue.size(); ++head) {
            const int local = queue[head];
            const int id = pointIndices[size_t(local)];
            const float *p = cloud.xyz.data() + size_t(id) * 3;
            const std::array<double, 3> center{{double(p[0]), double(p[1]), double(p[2])}};
            if (!index.queryRadius(center, connectRadiusMm, neighbors, error, cancel)) {
                result.cancelled = cancel && cancel->load();
                result.error = error;
                return result;
            }
            for (int neighbor : neighbors) {
                const auto it = localOf.find(neighbor);
                if (it == localOf.end() || visited[size_t(it->second)]) continue;
                visited[size_t(it->second)] = 1;
                queue.push_back(it->second);
            }
        }
        component.pointIndices.reserve(queue.size());
        component.min = {{1e30, 1e30, 1e30}};
        component.max = {{-1e30, -1e30, -1e30}};
        for (int local : queue) {
            const int id = pointIndices[size_t(local)];
            component.pointIndices.push_back(id);
            const float *p = cloud.xyz.data() + size_t(id) * 3;
            for (int a = 0; a < 3; ++a) {
                component.min[size_t(a)] = std::min(component.min[size_t(a)], double(p[a]));
                component.max[size_t(a)] = std::max(component.max[size_t(a)], double(p[a]));
            }
        }
        component.small = component.pointCount() < minPoints;
        result.components.push_back(std::move(component));
    }
    std::sort(result.components.begin(), result.components.end(),
              [](const FaceComponent &a, const FaceComponent &b) {
                  return a.pointIndices.size() > b.pointIndices.size();
              });
    if (int(result.components.size()) > maxComponents) {
        result.components.resize(size_t(maxComponents));
        result.truncated = true;
    }
    result.componentCount = int(result.components.size());
    result.checks = index.checks();
    result.ok = true;
    return result;
}

bool TargetBox::valid(QString &error) const {
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(min[size_t(i)]) || !std::isfinite(max[size_t(i)])) {
            error = QStringLiteral("排除区包含非有限值");
            return false;
        }
        if (min[size_t(i)] > max[size_t(i)]) {
            error = QStringLiteral("排除区下限大于上限");
            return false;
        }
    }
    return true;
}

bool TargetBox::contains(const std::array<double, 3> &point) const {
    return point[0] >= min[0] && point[0] <= max[0] &&
           point[1] >= min[1] && point[1] <= max[1] &&
           point[2] >= min[2] && point[2] <= max[2];
}

namespace {

bool jacobiPlane(const std::vector<std::array<double, 3>> &points, std::array<double, 3> &normal,
                 std::array<double, 3> &centroid, double &residualMm) {
    if (points.size() < 3) return false;
    centroid = {{0, 0, 0}};
    for (const auto &p : points)
        for (int a = 0; a < 3; ++a) centroid[size_t(a)] += p[size_t(a)];
    for (double &v : centroid) v /= double(points.size());
    double matrix[3][3] = {}, vectors[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (const auto &p : points) {
        for (int a = 0; a < 3; ++a)
            for (int b = 0; b < 3; ++b)
                matrix[a][b] += (p[size_t(a)] - centroid[size_t(a)]) * (p[size_t(b)] - centroid[size_t(b)]);
    }
    for (int it = 0; it < 24; ++it) {
        int a = 0, b = 1;
        for (int i = 0; i < 3; ++i)
            for (int j = i + 1; j < 3; ++j)
                if (std::abs(matrix[i][j]) > std::abs(matrix[a][b])) { a = i; b = j; }
        if (std::abs(matrix[a][b]) < 1e-12) break;
        const double angle = 0.5 * std::atan2(2 * matrix[a][b], matrix[b][b] - matrix[a][a]);
        const double c = std::cos(angle), s = std::sin(angle);
        const double aa = matrix[a][a], bb = matrix[b][b], ab = matrix[a][b];
        for (int k = 0; k < 3; ++k) {
            if (k == a || k == b) continue;
            const double ka = matrix[k][a], kb = matrix[k][b];
            matrix[k][a] = matrix[a][k] = c * ka - s * kb;
            matrix[k][b] = matrix[b][k] = s * ka + c * kb;
        }
        matrix[a][a] = c * c * aa - 2 * c * s * ab + s * s * bb;
        matrix[b][b] = s * s * aa + 2 * c * s * ab + c * c * bb;
        matrix[a][b] = matrix[b][a] = 0;
        for (int k = 0; k < 3; ++k) {
            const double va = vectors[k][a], vb = vectors[k][b];
            vectors[k][a] = c * va - s * vb;
            vectors[k][b] = s * va + c * vb;
        }
    }
    std::array<int, 3> order{{0, 1, 2}};
    std::sort(order.begin(), order.end(), [&](int a, int b) { return matrix[a][a] < matrix[b][b]; });
    if (matrix[order[2]][order[2]] <= 1e-12 ||
        matrix[order[1]][order[1]] <= matrix[order[2]][order[2]] * 1e-6)
        return false;
    if (matrix[order[1]][order[1]] <= 1e-12) return false;
    residualMm = std::sqrt(std::max(0.0, matrix[order[0]][order[0]]) / double(points.size()));
    double length = 0;
    for (int k = 0; k < 3; ++k) length += vectors[k][order[0]] * vectors[k][order[0]];
    if (length <= 1e-18) return false;
    length = std::sqrt(length);
    for (int k = 0; k < 3; ++k) normal[size_t(k)] = vectors[k][order[0]] / length;
    return true;
}

bool localNormal(const BackendPointCloud &cloud, int index, const std::vector<int> &neighbors,
                 std::array<double, 3> &normal) {
    std::vector<std::pair<double, int>> near;
    near.reserve(neighbors.size());
    const float *centerPoint = cloud.xyz.data() + size_t(index) * 3;
    for (int id : neighbors) {
        if (id == index || id < 0 || id >= cloud.validCount) continue;
        const float *p = cloud.xyz.data() + size_t(id) * 3;
        double d2 = 0;
        for (int a = 0; a < 3; ++a) d2 += (double(p[a]) - centerPoint[a]) * (double(p[a]) - centerPoint[a]);
        near.emplace_back(d2, id);
    }
    if (near.size() < 3) return false;
    std::sort(near.begin(), near.end());
    if (near.size() > 16) near.resize(16);
    std::vector<std::array<double, 3>> points;
    points.reserve(near.size() + 1);
    points.push_back({{double(centerPoint[0]), double(centerPoint[1]), double(centerPoint[2])}});
    for (const auto &n : near) {
        const float *p = cloud.xyz.data() + size_t(n.second) * 3;
        points.push_back({{double(p[0]), double(p[1]), double(p[2])}});
    }
    std::array<double, 3> centroid;
    double residual = 0;
    return jacobiPlane(points, normal, centroid, residual);
}

} // namespace

FaceSeedExpansion expandFaceSeed(const BackendPointCloud &cloud, int seedIndex,
                                 double connectRadiusMm, double maxNormalAngleDeg,
                                 int minNeighbors, double boundaryRatio, int maxPoints, qint64 maxChecks,
                                 const std::vector<TargetBox> &exclusions,
                                 const std::shared_ptr<std::atomic_bool> &cancel) {
    FaceSeedExpansion result;
    result.seedIndex = seedIndex;
    const int total = qBound(0, cloud.validCount, int(cloud.xyz.size() / 3));
    if (!std::isfinite(connectRadiusMm) || connectRadiusMm <= 0.0 || connectRadiusMm > 100.0) {
        result.error = QStringLiteral("种子扩展邻接半径非法");
        return result;
    }
    if (!std::isfinite(maxNormalAngleDeg) || maxNormalAngleDeg <= 0.0 || maxNormalAngleDeg > 180.0) {
        result.error = QStringLiteral("种子扩展法向角阈值非法");
        return result;
    }
    if (!std::isfinite(boundaryRatio) || boundaryRatio <= 0.0 || boundaryRatio > 1.0) {
        result.error = QStringLiteral("种子扩展边界比例非法");
        return result;
    }
    if (minNeighbors < 0 || minNeighbors > 64 || maxPoints < 1 || maxPoints > kMaxTargetPoints ||
        maxChecks <= 0) {
        result.error = QStringLiteral("种子扩展参数或预算非法");
        return result;
    }
    if (seedIndex < 0 || seedIndex >= total) {
        result.error = QStringLiteral("种子点序号越界");
        return result;
    }
    const float *seed = cloud.xyz.data() + size_t(seedIndex) * 3;
    if (!std::isfinite(seed[0]) || !std::isfinite(seed[1]) || !std::isfinite(seed[2])) {
        result.error = QStringLiteral("种子点坐标无效");
        return result;
    }
    const std::array<double, 3> seedPoint{{double(seed[0]), double(seed[1]), double(seed[2])}};
    for (const auto &box : exclusions) {
        QString error;
        if (!box.valid(error)) {
            result.error = error;
            return result;
        }
        if (box.contains(seedPoint)) {
            result.error = QStringLiteral("种子点位于禁磨区，不能扩展");
            return result;
        }
    }
    TargetSpatialIndex::Options options;
    options.cellMm = connectRadiusMm;
    options.maxPoints = qMin(total, kMaxTargetPoints);
    options.maxChecks = maxChecks;
    TargetSpatialIndex index;
    QString error;
    if (!index.build(cloud, {}, options, error, cancel)) {
        result.cancelled = cancel && cancel->load();
        result.error = error;
        return result;
    }
    std::vector<unsigned char> visited(size_t(total), 0);
    std::vector<unsigned char> normalReady(size_t(total), 0);
    std::vector<std::array<double, 3>> normals;
    normals.resize(size_t(total));
    std::vector<int> neighbors;
    std::vector<int> queue;
    queue.reserve(size_t(qMin(maxPoints, 100000)));
    queue.push_back(seedIndex);
    visited[size_t(seedIndex)] = 1;
    const auto ensureNormal = [&](int id) -> bool {
        if (normalReady[size_t(id)]) return true;
        if (!index.queryRadius({ {double(cloud.xyz[size_t(id) * 3]), double(cloud.xyz[size_t(id) * 3 + 1]),
                                  double(cloud.xyz[size_t(id) * 3 + 2])} },
                               connectRadiusMm, neighbors, error, cancel))
            return false;
        normalReady[size_t(id)] = 1;
        return localNormal(cloud, id, neighbors, normals[size_t(id)]);
    };
    for (size_t head = 0; head < queue.size(); ++head) {
        if (cancel && cancel->load()) {
            result.cancelled = true;
            result.error = QStringLiteral("种子扩展已取消");
            return result;
        }
        if (int(queue.size()) >= maxPoints) {
            result.truncated = true;
            break;
        }
        const int id = queue[head];
        const float *p = cloud.xyz.data() + size_t(id) * 3;
        const std::array<double, 3> center{{double(p[0]), double(p[1]), double(p[2])}};
        if (!index.queryRadius(center, connectRadiusMm, neighbors, error, cancel)) {
            result.cancelled = cancel && cancel->load();
            result.error = error;
            return result;
        }
        int support = 0;
        for (int neighbor : neighbors)
            if (neighbor != id) ++support;
        if (support < minNeighbors) {
            ++result.boundaryCount;
            continue;
        }
        std::array<double, 3> centroid{{0, 0, 0}};
        int centroidCount = 0;
        for (int neighbor : neighbors) {
            if (neighbor == id) continue;
            const float *q = cloud.xyz.data() + size_t(neighbor) * 3;
            for (int a = 0; a < 3; ++a) centroid[size_t(a)] += q[a];
            ++centroidCount;
        }
        if (centroidCount > 0) {
            for (int a = 0; a < 3; ++a) centroid[size_t(a)] /= double(centroidCount);
            double offset = 0;
            for (int a = 0; a < 3; ++a) {
                const double delta = centroid[size_t(a)] - p[a];
                offset += delta * delta;
            }
            if (std::sqrt(offset) / connectRadiusMm > boundaryRatio) {
                ++result.boundaryCount;
                continue;
            }
        }
        if (!ensureNormal(id)) {
            ++result.edgeCount;
            continue;
        }
        for (int neighbor : neighbors) {
            if (neighbor == id || visited[size_t(neighbor)]) continue;
            const float *q = cloud.xyz.data() + size_t(neighbor) * 3;
            if (!std::isfinite(q[0]) || !std::isfinite(q[1]) || !std::isfinite(q[2])) continue;
            const std::array<double, 3> candidate{{double(q[0]), double(q[1]), double(q[2])}};
            bool excluded = false;
            for (const auto &box : exclusions) {
                if (box.contains(candidate)) { excluded = true; break; }
            }
            if (excluded) {
                visited[size_t(neighbor)] = 1;
                ++result.excludedCount;
                continue;
            }
            if (!ensureNormal(neighbor)) {
                visited[size_t(neighbor)] = 1;
                ++result.edgeCount;
                continue;
            }
            double dot = 0;
            for (int a = 0; a < 3; ++a) dot += normals[size_t(id)][size_t(a)] * normals[size_t(neighbor)][size_t(a)];
            dot = qBound(0.0, std::abs(dot), 1.0);
            const double angle = std::acos(dot) * 180.0 / M_PI;
            if (angle > maxNormalAngleDeg) {
                visited[size_t(neighbor)] = 1;
                ++result.edgeCount;
                continue;
            }
            visited[size_t(neighbor)] = 1;
            queue.push_back(neighbor);
            if (int(queue.size()) >= maxPoints) {
                result.truncated = true;
                break;
            }
        }
        if (result.truncated) break;
    }
    result.pointIndices = std::move(queue);
    result.checks = index.checks();
    result.ok = !result.pointIndices.empty();
    if (!result.ok && result.error.isEmpty()) result.error = QStringLiteral("种子点没有可扩展的邻接表面");
    return result;
}

FaceAreaResult estimateFaceArea(const BackendPointCloud &cloud, const std::vector<int> &pointIndices,
                                double cellMm, double maxResidualMm, int maxBoundaryPoints,
                                const std::shared_ptr<std::atomic_bool> &cancel) {
    FaceAreaResult result;
    if (!std::isfinite(cellMm) || cellMm < 0.01 || cellMm > 50.0 ||
        !std::isfinite(maxResidualMm) || maxResidualMm <= 0.0 || maxResidualMm > 1000.0 ||
        maxBoundaryPoints < 0 || maxBoundaryPoints > 100000) {
        result.error = QStringLiteral("面积估计参数非法");
        return result;
    }
    if (pointIndices.empty()) {
        result.error = QStringLiteral("面积估计输入为空");
        return result;
    }
    const int total = qBound(0, cloud.validCount, int(cloud.xyz.size() / 3));
    std::vector<std::array<double, 3>> points;
    points.reserve(qMin(pointIndices.size(), size_t(kMaxTargetPoints)));
    std::vector<int> ids;
    ids.reserve(qMin(pointIndices.size(), size_t(kMaxTargetPoints)));
    for (size_t i = 0; i < pointIndices.size(); ++i) {
        if ((i & 1023) == 0 && cancel && cancel->load()) {
            result.cancelled = true;
            result.error = QStringLiteral("面积估计已取消");
            return result;
        }
        const int id = pointIndices[i];
        if (id < 0 || id >= total) continue;
        const float *p = cloud.xyz.data() + size_t(id) * 3;
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) continue;
        points.push_back({{double(p[0]), double(p[1]), double(p[2])}});
        ids.push_back(id);
        if (points.size() >= size_t(kMaxTargetPoints)) break;
    }
    if (points.size() < 3) {
        result.error = QStringLiteral("面积估计有效点不足");
        return result;
    }
    std::array<double, 3> normal{{0, 0, 1}}, centroid{{0, 0, 0}};
    double residual = 0;
    if (!jacobiPlane(points, normal, centroid, residual)) {
        result.method = QStringLiteral("unavailable_curved");
        result.error = QStringLiteral("点集过于分散，无法建立平面参考；面积待计算");
        return result;
    }
    result.residualMm = residual;
    if (residual > maxResidualMm) {
        result.method = QStringLiteral("unavailable_curved");
        result.error = QStringLiteral("平面残差 %1 mm 超过阈值，曲面面积待计算").arg(residual, 0, 'f', 3);
        return result;
    }
    int axis = 0;
    for (int i = 1; i < 3; ++i)
        if (std::abs(normal[size_t(i)]) < std::abs(normal[size_t(axis)])) axis = i;
    std::array<double, 3> helper{{0, 0, 0}};
    helper[size_t(axis)] = 1.0;
    std::array<double, 3> u{{normal[1] * helper[2] - normal[2] * helper[1],
                             normal[2] * helper[0] - normal[0] * helper[2],
                             normal[0] * helper[1] - normal[1] * helper[0]}};
    double length = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    if (length <= 1e-12) {
        result.method = QStringLiteral("unavailable_curved");
        result.error = QStringLiteral("无法建立平面基底");
        return result;
    }
    for (double &v : u) v /= length;
    const std::array<double, 3> v{{normal[1] * u[2] - normal[2] * u[1],
                                   normal[2] * u[0] - normal[0] * u[2],
                                   normal[0] * u[1] - normal[1] * u[0]}};
    std::vector<std::array<double, 2>> projected;
    projected.reserve(points.size());
    double minU = 1e30, maxU = -1e30, minV = 1e30, maxV = -1e30;
    for (const auto &p : points) {
        const std::array<double, 3> d{{p[0] - centroid[0], p[1] - centroid[1], p[2] - centroid[2]}};
        const double pu = d[0] * u[0] + d[1] * u[1] + d[2] * u[2];
        const double pv = d[0] * v[0] + d[1] * v[1] + d[2] * v[2];
        projected.push_back({{pu, pv}});
        minU = std::min(minU, pu); maxU = std::max(maxU, pu);
        minV = std::min(minV, pv); maxV = std::max(maxV, pv);
    }
    const double nx = std::ceil((maxU - minU) / cellMm) + 1.0;
    const double ny = std::ceil((maxV - minV) / cellMm) + 1.0;
    if (!std::isfinite(nx) || !std::isfinite(ny) || nx * ny > 2000000.0) {
        result.error = QStringLiteral("面积网格过大，请减小选区或增大格边长");
        return result;
    }
    std::unordered_set<quint64> occupied;
    std::unordered_map<quint64, int> representative;
    occupied.reserve(projected.size() * 2 + 1);
    for (size_t i = 0; i < projected.size(); ++i) {
        if ((i & 1023) == 0 && cancel && cancel->load()) {
            result.cancelled = true;
            result.error = QStringLiteral("面积估计已取消");
            return result;
        }
        const int ix = int(std::floor((projected[i][0] - minU) / cellMm));
        const int iy = int(std::floor((projected[i][1] - minV) / cellMm));
        const quint64 key = (quint64(quint32(iy)) << 32) | quint32(ix);
        occupied.insert(key);
        representative.emplace(key, ids[i]);
    }
    result.areaMm2 = double(occupied.size()) * cellMm * cellMm;
    result.cellCount = int(occupied.size());
    result.method = QStringLiteral("plane_grid_projection");
    result.valid = true;
    const int offsets[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
    for (const quint64 key : occupied) {
        const int ix = int(quint32(key & 0xFFFFFFFFu));
        const int iy = int(quint32(key >> 32));
        bool boundary = false;
        for (const auto &offset : offsets) {
            const quint64 neighbor = (quint64(quint32(iy + offset[1])) << 32) | quint32(ix + offset[0]);
            if (occupied.find(neighbor) == occupied.end()) { boundary = true; break; }
        }
        if (!boundary) continue;
        ++result.boundaryCount;
        if (int(result.boundaryPoints.size()) < maxBoundaryPoints) {
            const auto it = representative.find(key);
            if (it != representative.end() && it->second >= 0 && it->second < total) {
                const float *p = cloud.xyz.data() + size_t(it->second) * 3;
                result.boundaryPoints.push_back({{double(p[0]), double(p[1]), double(p[2])}});
            }
        }
    }
    return result;
}

LineFitResult fitSurfaceLine(const BackendPointCloud &cloud,
                             const std::vector<std::array<double, 3>> &controlPoints,
                             bool closed, double sampleStepMm, double maxProjectionMm,
                             double maxGapMm, double maxNormalAngleDeg, int minNeighbors,
                             qint64 maxChecks,
                             const std::vector<TargetBox> &exclusions,
                             const std::shared_ptr<std::atomic_bool> &cancel) {
    LineFitResult result;
    if (controlPoints.size() < 2 || (closed && controlPoints.size() < 3)) {
        result.error = QStringLiteral("贴面线至少需要两个控制点，闭合线至少三个");
        return result;
    }
    if (!std::isfinite(sampleStepMm) || sampleStepMm < 0.05 || sampleStepMm > 50.0 ||
        !std::isfinite(maxProjectionMm) || maxProjectionMm < 0.01 || maxProjectionMm > 100.0 ||
        !std::isfinite(maxGapMm) || maxGapMm < 0.01 || maxGapMm > 500.0 ||
        !std::isfinite(maxNormalAngleDeg) || maxNormalAngleDeg <= 0.0 || maxNormalAngleDeg > 180.0 ||
        minNeighbors < 0 || minNeighbors > 64 || maxChecks <= 0) {
        result.error = QStringLiteral("贴面线参数或预算非法");
        return result;
    }
    const int total = qBound(0, cloud.validCount, int(cloud.xyz.size() / 3));
    TargetSpatialIndex::Options options;
    options.cellMm = qMax(maxProjectionMm, sampleStepMm);
    options.maxPoints = qMin(total, kMaxTargetPoints);
    options.maxChecks = maxChecks;
    TargetSpatialIndex index;
    QString error;
    if (!index.build(cloud, {}, options, error, cancel)) {
        result.cancelled = cancel && cancel->load();
        result.error = error;
        return result;
    }
    std::vector<int> neighbors;
    std::array<double, 3> previousNormal{{0, 0, 1}};
    bool hasPreviousNormal = false;
    std::array<double, 3> previousPoint{{0, 0, 0}};
    bool hasPreviousPoint = false;
    const int segmentCount = int(controlPoints.size()) - (closed ? 0 : 1);
    for (int segment = 0; segment < segmentCount; ++segment) {
        const auto &a = controlPoints[size_t(segment)];
        const auto &b = controlPoints[size_t((segment + 1) % controlPoints.size())];
        const double dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
        const double segmentLength = std::sqrt(dx * dx + dy * dy + dz * dz);
        const int samples = qBound(2, int(std::ceil(segmentLength / sampleStepMm)) + 1, 20000);
        for (int i = 0; i < samples; ++i) {
            if (cancel && cancel->load()) {
                result.cancelled = true;
                result.error = QStringLiteral("贴面线校验已取消");
                return result;
            }
            if (i == 0 && segment > 0) continue; // 避免重复上一段终点。
            const double t = double(i) / double(samples - 1);
            const std::array<double, 3> probe{{a[0] + dx * t, a[1] + dy * t, a[2] + dz * t}};
            if (!index.queryRadius(probe, maxProjectionMm, neighbors, error, cancel)) {
                result.cancelled = cancel && cancel->load();
                result.error = error;
                return result;
            }
            if (neighbors.size() < size_t(qMax(1, minNeighbors))) {
                ++result.unsupportedSamples;
                hasPreviousPoint = false;
                continue;
            }
            int best = -1;
            double bestDistance = 1e30;
            for (int id : neighbors) {
                if (id < 0 || id >= total) continue;
                const float *p = cloud.xyz.data() + size_t(id) * 3;
                const double ddx = p[0] - probe[0], ddy = p[1] - probe[1], ddz = p[2] - probe[2];
                const double d2 = ddx * ddx + ddy * ddy + ddz * ddz;
                if (d2 < bestDistance) { bestDistance = d2; best = id; }
            }
            if (best < 0) {
                ++result.unsupportedSamples;
                hasPreviousPoint = false;
                continue;
            }
            const float *bestPoint = cloud.xyz.data() + size_t(best) * 3;
            const std::array<double, 3> surfacePoint{{double(bestPoint[0]), double(bestPoint[1]),
                                                       double(bestPoint[2])}};
            bool excluded = false;
            for (const auto &box : exclusions) {
                if (box.contains(surfacePoint)) { excluded = true; break; }
            }
            if (excluded) {
                ++result.excludedSamples;
                hasPreviousPoint = false;
                hasPreviousNormal = false;
                continue;
            }
            std::array<double, 3> normal{{0, 0, 1}};
            if (!localNormal(cloud, best, neighbors, normal)) {
                ++result.normalFailures;
            } else if (hasPreviousNormal) {
                double dot = 0;
                for (int k = 0; k < 3; ++k) dot += previousNormal[size_t(k)] * normal[size_t(k)];
                dot = qBound(0.0, std::abs(dot), 1.0);
                if (std::acos(dot) * 180.0 / M_PI > maxNormalAngleDeg) ++result.normalFailures;
            }
            previousNormal = normal;
            hasPreviousNormal = true;
            const double projection = std::sqrt(bestDistance);
            result.maxProjectionMm = std::max(result.maxProjectionMm, projection);
            if (hasPreviousPoint) {
                const double gx = surfacePoint[0] - previousPoint[0];
                const double gy = surfacePoint[1] - previousPoint[1];
                const double gz = surfacePoint[2] - previousPoint[2];
                const double gap = std::sqrt(gx * gx + gy * gy + gz * gz);
                result.maxGapMm = std::max(result.maxGapMm, gap);
                if (gap > maxGapMm) ++result.gapFailures;
                result.lengthMm += gap;
            }
            previousPoint = surfacePoint;
            hasPreviousPoint = true;
            result.samplePoints.push_back(surfacePoint);
            if (result.samplePoints.size() >= 100000u) {
                result.error = QStringLiteral("贴面线采样点超过上限");
                return result;
            }
        }
    }
    result.ok = result.unsupportedSamples == 0 && result.excludedSamples == 0 &&
                result.normalFailures == 0 && result.gapFailures == 0 &&
                result.samplePoints.size() >= 2;
    if (!result.ok && result.error.isEmpty()) {
        QStringList reasons;
        if (result.unsupportedSamples > 0) reasons << QStringLiteral("无表面支持 %1 点").arg(result.unsupportedSamples);
        if (result.excludedSamples > 0) reasons << QStringLiteral("禁磨区 %1 点").arg(result.excludedSamples);
        if (result.normalFailures > 0) reasons << QStringLiteral("法向突变 %1 点").arg(result.normalFailures);
        if (result.gapFailures > 0) reasons << QStringLiteral("间隙超限 %1 点").arg(result.gapFailures);
        result.error = QStringLiteral("贴面线未通过：%1；请增加控制点、拆线或补扫").arg(reasons.join(QStringLiteral("，")));
    }
    return result;
}

LineBandResult validateLineBand(const BackendPointCloud &cloud,
                                const std::vector<std::array<double, 3>> &sampledPoints,
                                const std::array<double, 3> &normalSide, double widthMm,
                                double toleranceMm, int minNeighbors, int maxSamples,
                                qint64 maxChecks,
                                const std::vector<TargetBox> &exclusions,
                                const std::vector<int> &facePointIndices,
                                const std::shared_ptr<std::atomic_bool> &cancel) {
    LineBandResult result;
    result.widthMm = widthMm;
    if (sampledPoints.size() < 2) {
        result.error = QStringLiteral("带宽校验需要至少两个贴面采样点");
        return result;
    }
    if (!std::isfinite(widthMm) || widthMm <= 0.0 || widthMm > kMaxLineWidthMm ||
        !std::isfinite(toleranceMm) || toleranceMm < 0.01 || toleranceMm > 100.0 ||
        minNeighbors < 0 || minNeighbors > 64 || maxSamples < 1 || maxSamples > 100000 ||
        maxChecks <= 0 || !finite3(normalSide)) {
        result.error = QStringLiteral("带宽校验参数或预算非法");
        return result;
    }
    const double sideLength = std::sqrt(normalSide[0] * normalSide[0] + normalSide[1] * normalSide[1] +
                                        normalSide[2] * normalSide[2]);
    if (sideLength < 1e-9) {
        result.error = QStringLiteral("法向侧别不能为零向量");
        return result;
    }
    const std::array<double, 3> side{{normalSide[0] / sideLength, normalSide[1] / sideLength,
                                      normalSide[2] / sideLength}};
    const int total = qBound(0, cloud.validCount, int(cloud.xyz.size() / 3));
    TargetSpatialIndex::Options options;
    options.cellMm = qMax(toleranceMm, 0.5);
    options.maxPoints = qMin(total, kMaxTargetPoints);
    options.maxChecks = maxChecks;
    TargetSpatialIndex index;
    QString error;
    if (!index.build(cloud, {}, options, error, cancel)) {
        result.cancelled = cancel && cancel->load();
        result.error = error;
        return result;
    }

    // 所属面以点序号掩码约束；索引越界按越出所属面处理，不放宽检查。
    std::vector<unsigned char> faceMask;
    if (!facePointIndices.empty()) {
        if (facePointIndices.size() > size_t(kMaxTargetPoints)) {
            result.error = QStringLiteral("所属面支持点超过上限");
            return result;
        }
        faceMask.assign(size_t(total), 0);
        for (int id : facePointIndices)
            if (id >= 0 && id < total) faceMask[size_t(id)] = 1;
    }

    const size_t stride = std::max<size_t>(1, (sampledPoints.size() + size_t(maxSamples) - 1) /
                                                  size_t(maxSamples));
    std::vector<int> neighbors;
    const double halfWidth = widthMm * 0.5;
    const double normalRadius = qMax(toleranceMm, 1.0);
    for (size_t i = 0; i < sampledPoints.size(); i += stride) {
        if (cancel && cancel->load()) {
            result.cancelled = true;
            result.error = QStringLiteral("带宽校验已取消");
            return result;
        }
        const auto &center = sampledPoints[i];
        if (!index.queryRadius(center, normalRadius, neighbors, error, cancel)) {
            result.cancelled = cancel && cancel->load();
            result.error = error;
            return result;
        }
        // 取最近表面点估计局部法向；无支撑时计入不支持并在后续原因中体现。
        int nearest = -1;
        double nearestDistance = 1e30;
        for (int id : neighbors) {
            if (id < 0 || id >= total) continue;
            const float *p = cloud.xyz.data() + size_t(id) * 3;
            const double dx = double(p[0]) - center[0], dy = double(p[1]) - center[1],
                         dz = double(p[2]) - center[2];
            const double d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < nearestDistance) { nearestDistance = d2; nearest = id; }
        }
        std::array<double, 3> normal{{0, 0, 1}};
        if (nearest < 0 || !localNormal(cloud, nearest, neighbors, normal)) {
            ++result.unsupportedSamples;
            continue;
        }
        double dot = 0.0;
        for (int k = 0; k < 3; ++k) dot += normal[size_t(k)] * side[size_t(k)];
        if (dot < 0.0)
            for (int k = 0; k < 3; ++k) normal[size_t(k)] = -normal[size_t(k)];
        // 切向取邻接采样点方向并去除法向分量，得到表面内带宽方向。
        const auto &previous = sampledPoints[i == 0 ? i : i - 1];
        const size_t nextIndex = std::min(i + 1, sampledPoints.size() - 1);
        const auto &next = sampledPoints[nextIndex];
        std::array<double, 3> tangent{{next[0] - previous[0], next[1] - previous[1],
                                       next[2] - previous[2]}};
        double tangentDot = 0.0;
        for (int k = 0; k < 3; ++k) tangentDot += tangent[size_t(k)] * normal[size_t(k)];
        for (int k = 0; k < 3; ++k) tangent[size_t(k)] -= tangentDot * normal[size_t(k)];
        double tangentLength = std::sqrt(tangent[0] * tangent[0] + tangent[1] * tangent[1] +
                                         tangent[2] * tangent[2]);
        if (tangentLength < 1e-9) {
            ++result.unsupportedSamples;
            continue;
        }
        for (int k = 0; k < 3; ++k) tangent[size_t(k)] /= tangentLength;
        // binormal = normal × tangent，位于表面内且垂直于走向。
        const std::array<double, 3> binormal{{normal[1] * tangent[2] - normal[2] * tangent[1],
                                               normal[2] * tangent[0] - normal[0] * tangent[2],
                                               normal[0] * tangent[1] - normal[1] * tangent[0]}};
        ++result.checkedSamples;
        bool sampleOk = true;
        for (int sign = -1; sign <= 1; sign += 2) {
            const std::array<double, 3> edge{{center[0] + sign * binormal[0] * halfWidth,
                                              center[1] + sign * binormal[1] * halfWidth,
                                              center[2] + sign * binormal[2] * halfWidth}};
            bool supported = false;
            double best = 1e30;
            int bestId = -1;
            if (!index.queryRadius(edge, toleranceMm, neighbors, error, cancel)) {
                result.cancelled = cancel && cancel->load();
                result.error = error;
                return result;
            }
            for (int id : neighbors) {
                if (id < 0 || id >= total) continue;
                if (!faceMask.empty() && faceMask[size_t(id)] == 0) continue;
                const float *p = cloud.xyz.data() + size_t(id) * 3;
                const double dx = double(p[0]) - edge[0], dy = double(p[1]) - edge[1],
                             dz = double(p[2]) - edge[2];
                const double d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < best) { best = d2; bestId = id; }
            }
            if (bestId < 0) {
                // 有表面点但全在所属面之外时单独统计，便于说明原因。
                bool anySurface = false;
                for (int id : neighbors)
                    if (id >= 0 && id < total) { anySurface = true; break; }
                if (!faceMask.empty() && anySurface) ++result.outsideFaceSamples;
                else ++result.unsupportedSamples;
                sampleOk = false;
            } else {
                const float *p = cloud.xyz.data() + size_t(bestId) * 3;
                const std::array<double, 3> hit{{double(p[0]), double(p[1]), double(p[2])}};
                for (const auto &box : exclusions) {
                    if (box.contains(hit)) {
                        ++result.excludedSamples;
                        sampleOk = false;
                        break;
                    }
                }
                result.maxEdgeDistanceMm = std::max(result.maxEdgeDistanceMm, std::sqrt(best));
            }
            if (sign < 0) result.leftEdge.push_back(edge);
            else result.rightEdge.push_back(edge);
        }
        if (!sampleOk) continue;
    }
    if (result.checkedSamples == 0) {
        result.error = QStringLiteral("带宽校验没有可检查的采样点");
        return result;
    }
    result.ok = result.unsupportedSamples == 0 && result.outsideFaceSamples == 0 &&
                result.excludedSamples == 0;
    if (!result.ok) {
        QStringList reasons;
        if (result.unsupportedSamples > 0)
            reasons << QStringLiteral("带宽越出表面 %1 点").arg(result.unsupportedSamples);
        if (result.outsideFaceSamples > 0)
            reasons << QStringLiteral("带宽越出所属面 %1 点").arg(result.outsideFaceSamples);
        if (result.excludedSamples > 0)
            reasons << QStringLiteral("带宽落入禁磨区 %1 点").arg(result.excludedSamples);
        result.error = QStringLiteral("带宽未通过：%1；请减小线宽或调整所属面").arg(
            reasons.join(QStringLiteral("，")));
    }
    return result;
}

std::array<double, 3> grindingTransformPoint(const GeometryContext &context,
                                             const std::array<double, 3> &point,
                                             bool inverse) {
    const double a = context.pose[3] * M_PI / 180.0;
    const double b = context.pose[4] * M_PI / 180.0;
    const double c = context.pose[5] * M_PI / 180.0;
    const double ca = std::cos(a), sa = std::sin(a);
    const double cb = std::cos(b), sb = std::sin(b);
    const double cc = std::cos(c), sc = std::sin(c);
    const double r[3][3] = {{ca * cb, ca * sb * sc - sa * cc, ca * sb * cc + sa * sc},
                            {sa * cb, sa * sb * sc + ca * cc, sa * sb * cc - ca * sc},
                            {-sb, cb * sc, cb * cc}};
    std::array<double, 3> q = point, out{{0, 0, 0}};
    if (inverse)
        for (int i = 0; i < 3; ++i) q[size_t(i)] -= context.pose[size_t(i)];
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) out[size_t(i)] += (inverse ? r[j][i] : r[i][j]) * q[size_t(j)];
        if (!inverse) out[size_t(i)] += context.pose[size_t(i)];
    }
    return out;
}

std::array<double, 3> grindingTransformDirection(const GeometryContext &context,
                                                 const std::array<double, 3> &direction,
                                                 bool inverse) {
    const double a = context.pose[3] * M_PI / 180.0;
    const double b = context.pose[4] * M_PI / 180.0;
    const double c = context.pose[5] * M_PI / 180.0;
    const double ca = std::cos(a), sa = std::sin(a);
    const double cb = std::cos(b), sb = std::sin(b);
    const double cc = std::cos(c), sc = std::sin(c);
    const double r[3][3] = {{ca * cb, ca * sb * sc - sa * cc, ca * sb * cc + sa * sc},
                            {sa * cb, sa * sb * sc + ca * cc, sa * sb * cc - ca * sc},
                            {-sb, cb * sc, cb * cc}};
    std::array<double, 3> out{{0, 0, 0}};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            out[size_t(i)] += (inverse ? r[j][i] : r[i][j]) * direction[size_t(j)];
    return out;
}

bool FeatureLineRequest::validate(QString &error) const {
    if (featureType != QStringLiteral("parting_line") && featureType != QStringLiteral("burr_line")) {
        error = QStringLiteral("未知自动识别类型：仅支持 parting_line 或 burr_line");
        return false;
    }
    if (!rangeDefined && searchPointIndices.empty()) {
        error = QStringLiteral("缺少搜索范围：请定义来源坐标搜索框或复用已选面点集");
        return false;
    }
    if (rangeDefined) {
        for (int axis = 0; axis < 3; ++axis) {
            const double lo = rangeMin[size_t(axis)], hi = rangeMax[size_t(axis)];
            if (!std::isfinite(lo) || !std::isfinite(hi) || lo >= hi ||
                std::abs(lo) > 1e6 || std::abs(hi) > 1e6) {
                error = QStringLiteral("搜索范围非法：各轴下限必须小于上限且位于 ±1e6 mm 内");
                return false;
            }
        }
    }
    if (searchPointIndices.size() > size_t(kMaxFeaturePoints)) {
        error = QStringLiteral("搜索点集超过上限");
        return false;
    }
    for (int id : searchPointIndices)
        if (id < 0) { error = QStringLiteral("搜索点集包含负序号"); return false; }
    if (!std::isfinite(connectRadiusMm) || connectRadiusMm < 0.05 || connectRadiusMm > 50.0 ||
        !std::isfinite(ridgeRatio) || ridgeRatio < 1e-4 || ridgeRatio > 1.0 ||
        !std::isfinite(burrHeightMm) || burrHeightMm < 0.001 || burrHeightMm > 1e4 ||
        !std::isfinite(burrBaselineResidualMm) || burrBaselineResidualMm < 0.001 ||
        burrBaselineResidualMm > 1e4 ||
        !std::isfinite(minLineLengthMm) || minLineLengthMm < 0.1 || minLineLengthMm > 1e5 ||
        minSupportPoints < 3 || minSupportPoints > 100000 ||
        maxCandidates < 1 || maxCandidates > kMaxFeatureCandidates ||
        maxPoints < minSupportPoints || maxPoints > kMaxFeaturePoints ||
        maxChecks <= 0) {
        error = QStringLiteral("自动识别参数或预算非法");
        return false;
    }
    return true;
}

FeatureLineResult detectFeatureLines(const BackendPointCloud &cloud,
                                     const GeometryContext &context,
                                     const FeatureLineRequest &request,
                                     quint64 requestId,
                                     const std::shared_ptr<std::atomic_bool> &cancel) {
    FeatureLineResult result;
    result.requestId = requestId;
    result.featureType = request.featureType;
    result.algorithmVersion = QStringLiteral("feature-line-v1");
    QElapsedTimer timer;
    timer.start();
    QString error;
    if (!request.validate(error)) { result.error = error; return result; }
    if (!context.validate(error)) { result.error = QStringLiteral("目标上下文非法：") + error; return result; }
    const int total = qBound(0, cloud.validCount, int(cloud.xyz.size() / 3));
    result.inputPoints = total;
    if (total < request.minSupportPoints) {
        result.error = QStringLiteral("输入点云点数不足，无法自动识别");
        return result;
    }
    auto cloudPoint = [&cloud](int id) -> std::array<double, 3> {
        const float *p = cloud.xyz.data() + size_t(id) * 3;
        return {{double(p[0]), double(p[1]), double(p[2])}};
    };
    auto pointDistance = [](const std::array<double, 3> &a, const std::array<double, 3> &b) {
        const double dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };

    // 1) 独立搜索点集：选面点集优先；否则按来源坐标 AABB 过滤，不改写预处理 ROI。
    std::vector<int> search;
    if (!request.searchPointIndices.empty()) {
        std::vector<unsigned char> seen(size_t(total), 0);
        for (int id : request.searchPointIndices) {
            if (id < 0 || id >= total) {
                result.error = QStringLiteral("搜索点集序号超出当前点云范围");
                return result;
            }
            if (seen[size_t(id)]) continue;
            seen[size_t(id)] = 1;
            if (int(search.size()) >= request.maxPoints) {
                result.error = QStringLiteral("搜索点数超过上限 %1：请缩小选面或搜索范围").arg(request.maxPoints);
                return result;
            }
            search.push_back(id);
        }
    } else {
        for (int id = 0; id < total; ++id) {
            const std::array<double, 3> p = cloudPoint(id);
            bool inside = true;
            for (int axis = 0; axis < 3; ++axis)
                if (p[size_t(axis)] < request.rangeMin[size_t(axis)] ||
                    p[size_t(axis)] > request.rangeMax[size_t(axis)]) { inside = false; break; }
            if (!inside) continue;
            if (int(search.size()) >= request.maxPoints) {
                result.error = QStringLiteral("搜索点数超过上限 %1：请缩小搜索范围").arg(request.maxPoints);
                return result;
            }
            search.push_back(id);
        }
    }
    result.consideredPoints = int(search.size());
    if (int(search.size()) < request.minSupportPoints) {
        result.error = QStringLiteral("搜索范围内有效点不足（%1 < %2）")
                           .arg(search.size()).arg(request.minSupportPoints);
        return result;
    }

    // 2) 有界空间索引仅建立在搜索点集上。
    TargetSpatialIndex::Options options;
    options.cellMm = request.connectRadiusMm;
    options.maxPoints = qMin(total, kMaxTargetPoints);
    options.maxChecks = request.maxChecks;
    TargetSpatialIndex index;
    if (!index.build(cloud, search, options, error, cancel)) {
        result.cancelled = cancel && cancel->load();
        result.error = result.cancelled ? QStringLiteral("自动识别已取消")
                                        : QStringLiteral("自动识别（索引阶段）：") + error;
        result.checks = index.checks();
        result.elapsedMs = timer.nsecsElapsed() / 1e6;
        return result;
    }

    // 3) 局部几何证据筛选：两类目标使用独立的几何判据，不把突变直接称为缺陷。
    struct FeaturePoint { int cloudId; double strength; };
    std::vector<FeaturePoint> featurePoints;
    featurePoints.reserve(qMin(search.size(), size_t(100000)));
    std::vector<int> neighbors;
    std::vector<std::array<double, 3>> planePoints;
    constexpr double kCosTurn = 0.5; // 追踪最大转角 60°
    for (int id : search) {
        if (cancel && cancel->load()) {
            result.cancelled = true;
            result.error = QStringLiteral("自动识别已取消");
            result.checks = index.checks();
            result.elapsedMs = timer.nsecsElapsed() / 1e6;
            return result;
        }
        const std::array<double, 3> center = cloudPoint(id);
        if (!index.queryRadius(center, request.connectRadiusMm, neighbors, error, cancel)) {
            result.cancelled = cancel && cancel->load();
            result.error = result.cancelled ? QStringLiteral("自动识别已取消")
                                            : QStringLiteral("自动识别（特征筛选阶段）：") + error;
            result.checks = index.checks();
            result.elapsedMs = timer.nsecsElapsed() / 1e6;
            return result;
        }
        // 取最近 16 个邻点，构造稳定的局部平面估计。
        std::vector<std::pair<double, int>> near;
        near.reserve(neighbors.size());
        for (int nb : neighbors) {
            if (nb == id || nb < 0 || nb >= total) continue;
            near.emplace_back(pointDistance(center, cloudPoint(nb)), nb);
        }
        if (near.size() < 3) continue;
        std::sort(near.begin(), near.end());
        if (near.size() > 16) near.resize(16);
        if (request.featureType == QStringLiteral("parting_line")) {
            // 合模线：局部邻域非平面（折线/台阶/棱边）形成高残差脊线证据。
            planePoints.clear();
            planePoints.push_back(center);
            for (const auto &item : near) planePoints.push_back(cloudPoint(item.second));
            std::array<double, 3> normal{{0, 0, 1}}, centroid{{0, 0, 0}};
            double residual = 0.0;
            if (!jacobiPlane(planePoints, normal, centroid, residual)) continue;
            const double ridge = residual / request.connectRadiusMm;
            if (ridge >= request.ridgeRatio) {
                const double strength = qBound(0.0, ridge / (2.0 * request.ridgeRatio), 1.0);
                featurePoints.push_back({id, strength});
            }
        } else {
            // 毛刺线：先由邻点拟合基线平面，过滤离群点后重拟合，再检查中心点相对基线的突出高度。
            // 这样近旁的凸起线点不会把基线抬走，平面上细线凸起可保留为几何证据。
            planePoints.clear();
            for (const auto &item : near) planePoints.push_back(cloudPoint(item.second));
            std::array<double, 3> normal{{0, 0, 1}}, centroid{{0, 0, 0}};
            double residual = 0.0;
            if (!jacobiPlane(planePoints, normal, centroid, residual)) continue;
            planePoints.clear();
            for (const auto &item : near) {
                const auto p = cloudPoint(item.second);
                double offset = 0.0;
                for (int axis = 0; axis < 3; ++axis)
                    offset += (p[size_t(axis)] - centroid[size_t(axis)]) * normal[size_t(axis)];
                if (std::abs(offset) <= request.burrBaselineResidualMm) planePoints.push_back(p);
            }
            if (planePoints.size() < 3) continue;
            if (!jacobiPlane(planePoints, normal, centroid, residual)) continue;
            if (residual > request.burrBaselineResidualMm) continue;
            double height = 0.0;
            for (int axis = 0; axis < 3; ++axis)
                height += (center[size_t(axis)] - centroid[size_t(axis)]) * normal[size_t(axis)];
            height = std::abs(height);
            if (height >= request.burrHeightMm) {
                const double strength = qBound(0.0, height / (2.0 * request.burrHeightMm), 1.0);
                featurePoints.push_back({id, strength});
            }
        }
    }
    result.featurePoints = int(featurePoints.size());
    if (featurePoints.empty()) {
        result.ok = true;
        result.checks = index.checks();
        result.elapsedMs = timer.nsecsElapsed() / 1e6;
        return result;
    }

    // 4) 特征点邻接（限制每点边数），随后按邻接半径追踪有序链；不跨缺口。
    const size_t featureCount = featurePoints.size();
    std::unordered_map<int, int> featureLookup;
    featureLookup.reserve(featureCount * 2);
    for (size_t i = 0; i < featureCount; ++i) featureLookup[size_t(featurePoints[i].cloudId)] = int(i);
    std::vector<std::vector<int>> adjacency(featureCount);
    for (size_t i = 0; i < featureCount; ++i) {
        if (cancel && cancel->load()) {
            result.cancelled = true;
            result.error = QStringLiteral("自动识别已取消");
            result.checks = index.checks();
            result.elapsedMs = timer.nsecsElapsed() / 1e6;
            return result;
        }
        const std::array<double, 3> center = cloudPoint(featurePoints[i].cloudId);
        if (!index.queryRadius(center, request.connectRadiusMm, neighbors, error, cancel)) {
            result.cancelled = cancel && cancel->load();
            result.error = result.cancelled ? QStringLiteral("自动识别已取消")
                                            : QStringLiteral("自动识别（邻接追踪阶段）：") + error;
            result.checks = index.checks();
            result.elapsedMs = timer.nsecsElapsed() / 1e6;
            return result;
        }
        std::vector<std::pair<double, int>> hits;
        for (int nb : neighbors) {
            if (nb == featurePoints[i].cloudId) continue;
            const auto it = featureLookup.find(nb);
            if (it == featureLookup.end() || it->second == int(i)) continue;
            const double d = pointDistance(center, cloudPoint(nb));
            if (d > 1e-9 && d <= request.connectRadiusMm) hits.emplace_back(d, it->second);
        }
        std::sort(hits.begin(), hits.end());
        if (hits.size() > size_t(kMaxFeatureEdgesPerPoint)) hits.resize(size_t(kMaxFeatureEdgesPerPoint));
        adjacency[i].reserve(hits.size());
        for (const auto &item : hits) adjacency[i].push_back(item.second);
    }

    std::vector<unsigned char> used(featureCount, 0);
    std::vector<unsigned char> inComponent(featureCount, 0);
    std::vector<FeatureCandidate> candidates;
    int candidateIndex = 0;
    for (size_t seed = 0; seed < featureCount; ++seed) {
        if (used[seed]) continue;
        // 收集未使用的连通块，避免跨分支重复追踪。
        std::vector<int> component;
        std::vector<int> queue{int(seed)};
        inComponent[seed] = 1;
        bool attachedToUsed = false;
        for (size_t head = 0; head < queue.size(); ++head) {
            const int node = queue[head];
            component.push_back(node);
            for (int nb : adjacency[size_t(node)]) {
                if (used[size_t(nb)]) { attachedToUsed = true; continue; }
                if (!inComponent[size_t(nb)]) { inComponent[size_t(nb)] = 1; queue.push_back(nb); }
            }
        }
        for (int node : component) inComponent[size_t(node)] = 0;

        // 双扫近似直径端点作为追踪起点与初始方向。
        const int first = component.front();
        int endpointA = first;
        double bestDistance = -1.0;
        for (int node : component) {
            const double d = pointDistance(cloudPoint(featurePoints[size_t(first)].cloudId),
                                           cloudPoint(featurePoints[size_t(node)].cloudId));
            if (d > bestDistance) { bestDistance = d; endpointA = node; }
        }
        int endpointB = endpointA;
        bestDistance = -1.0;
        for (int node : component) {
            const double d = pointDistance(cloudPoint(featurePoints[size_t(endpointA)].cloudId),
                                           cloudPoint(featurePoints[size_t(node)].cloudId));
            if (d > bestDistance) { bestDistance = d; endpointB = node; }
        }
        const auto startPoint = cloudPoint(featurePoints[size_t(endpointB)].cloudId);
        const auto otherPoint = cloudPoint(featurePoints[size_t(endpointA)].cloudId);
        std::array<double, 3> direction{{otherPoint[0] - startPoint[0], otherPoint[1] - startPoint[1],
                                         otherPoint[2] - startPoint[2]}};
        double directionLength = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] +
                                           direction[2] * direction[2]);
        if (directionLength < 1e-9) { direction = {{1, 0, 0}}; directionLength = 1.0; }
        for (int axis = 0; axis < 3; ++axis) direction[size_t(axis)] /= directionLength;

        bool branchSeen = attachedToUsed;
        bool gapSeen = false;
        std::vector<int> chain;
        int current = endpointB;
        chain.push_back(current);
        used[size_t(current)] = 1;
        for (size_t step = 1; step < component.size(); ++step) {
            if (cancel && cancel->load()) {
                result.cancelled = true;
                result.error = QStringLiteral("自动识别已取消");
                result.checks = index.checks();
                result.elapsedMs = timer.nsecsElapsed() / 1e6;
                return result;
            }
            const auto currentPoint = cloudPoint(featurePoints[size_t(current)].cloudId);
            struct StepCandidate { int node; double dist; double dot; std::array<double, 3> unit; };
            std::vector<StepCandidate> viable;
            bool offAxisUnused = false;
            for (int nb : adjacency[size_t(current)]) {
                if (used[size_t(nb)]) continue;
                const auto nbPoint = cloudPoint(featurePoints[size_t(nb)].cloudId);
                const double d = pointDistance(currentPoint, nbPoint);
                if (d < 1e-9) continue;
                std::array<double, 3> unit{{(nbPoint[0] - currentPoint[0]) / d,
                                            (nbPoint[1] - currentPoint[1]) / d,
                                            (nbPoint[2] - currentPoint[2]) / d}};
                const double dot = unit[0] * direction[0] + unit[1] * direction[1] + unit[2] * direction[2];
                if (dot >= kCosTurn) viable.push_back({nb, d, dot, unit});
                else offAxisUnused = true;
            }
            if (offAxisUnused) branchSeen = true;
            if (viable.empty()) break;
            size_t bestIndex = 0;
            double bestScore = -1e9;
            for (size_t i = 0; i < viable.size(); ++i) {
                const double score = viable[i].dot - 0.02 * viable[i].dist / request.connectRadiusMm;
                if (score > bestScore) { bestScore = score; bestIndex = i; }
            }
            const auto best = viable[bestIndex];
            for (size_t i = 0; i < viable.size(); ++i) {
                if (i == bestIndex) continue;
                const double between = viable[i].unit[0] * best.unit[0] +
                                       viable[i].unit[1] * best.unit[1] +
                                       viable[i].unit[2] * best.unit[2];
                if (between < 0.707) branchSeen = true; // 支路方向差异明显，需明确选择。
            }
            current = best.node;
            used[size_t(current)] = 1;
            chain.push_back(current);
            for (int axis = 0; axis < 3; ++axis)
                direction[size_t(axis)] = 0.65 * direction[size_t(axis)] + 0.35 * best.unit[size_t(axis)];
            directionLength = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] +
                                        direction[2] * direction[2]);
            if (directionLength > 1e-9)
                for (int axis = 0; axis < 3; ++axis) direction[size_t(axis)] /= directionLength;
        }
        // 缺口证据：端点邻接半径外仍存在特征点，记录但不自动连接。
        {
            const auto endPoint = cloudPoint(featurePoints[size_t(current)].cloudId);
            if (index.queryRadius(endPoint, request.connectRadiusMm * 2.0, neighbors, error, cancel)) {
                for (int nb : neighbors) {
                    const auto it = featureLookup.find(nb);
                    if (it == featureLookup.end() || it->second == current) continue;
                    const double d = pointDistance(endPoint, cloudPoint(nb));
                    if (d > request.connectRadiusMm + 1e-9) { gapSeen = true; break; }
                }
            } else if (cancel && cancel->load()) {
                result.cancelled = true;
                result.error = QStringLiteral("自动识别已取消");
                result.checks = index.checks();
                result.elapsedMs = timer.nsecsElapsed() / 1e6;
                return result;
            }
        }
        if (int(chain.size()) < request.minSupportPoints) continue;
        std::vector<std::array<double, 3>> chainPoints;
        chainPoints.reserve(chain.size());
        double lengthMm = 0.0, maxGapMm = 0.0, strengthSum = 0.0;
        for (size_t i = 0; i < chain.size(); ++i) {
            chainPoints.push_back(cloudPoint(featurePoints[size_t(chain[i])].cloudId));
            strengthSum += featurePoints[size_t(chain[i])].strength;
            if (i > 0) {
                const double d = pointDistance(chainPoints[i], chainPoints[i - 1]);
                lengthMm += d;
                maxGapMm = std::max(maxGapMm, d);
            }
        }
        if (lengthMm < request.minLineLengthMm || chainPoints.size() < 2) continue;
        // 重采样控制点（保留首末）与有界证据点（各不超过 2000）。
        const double keepStep = qMax(0.25, request.connectRadiusMm * 0.5);
        std::vector<std::array<double, 3>> controlSource{chainPoints.front()};
        double accumulated = 0.0;
        for (size_t i = 1; i < chainPoints.size(); ++i) {
            accumulated += pointDistance(chainPoints[i], chainPoints[i - 1]);
            if (i + 1 == chainPoints.size() || accumulated >= keepStep) {
                controlSource.push_back(chainPoints[i]);
                accumulated = 0.0;
            }
        }
        constexpr size_t kMaxCandidatePoints = 2000;
        auto strideReduce = [](const std::vector<std::array<double, 3>> &points, size_t limit) {
            if (points.size() <= limit) return points;
            std::vector<std::array<double, 3>> reduced;
            reduced.reserve(limit);
            for (size_t i = 0; i < limit; ++i) {
                const size_t index = (limit == 1) ? 0 : (i * (points.size() - 1)) / (limit - 1);
                reduced.push_back(points[index]);
            }
            return reduced;
        };
        controlSource = strideReduce(controlSource, kMaxCandidatePoints);
        const auto evidenceSource = strideReduce(chainPoints, kMaxCandidatePoints);
        if (controlSource.size() < 2) continue;

        FeatureCandidate candidate;
        candidate.id = request.featureType + QLatin1Char('-') + QString::number(candidateIndex++);
        candidate.kind = GrindingTargetKind::Line;
        candidate.featureType = request.featureType;
        candidate.algorithmVersion = result.algorithmVersion;
        candidate.hasBranch = branchSeen;
        candidate.hasGap = gapSeen;
        candidate.lengthMm = lengthMm;
        candidate.maxGapMm = maxGapMm;
        candidate.supportPoints = int(chain.size());
        candidate.evidenceStrength = qBound(0.0, strengthSum / double(chain.size()), 1.0);
        const double straightness = lengthMm > 1e-9
            ? qBound(0.0, pointDistance(chainPoints.front(), chainPoints.back()) / lengthMm, 1.0)
            : 0.0;
        // 可解释的几何排序分：证据强度 + 平直度 + 连续性；不是缺陷概率。
        candidate.score = qBound(0.0, 0.55 * candidate.evidenceStrength + 0.25 * straightness +
                                          0.20 * (1.0 - qBound(0.0, maxGapMm / request.connectRadiusMm, 1.0)),
                                 1.0);
        candidate.controlPoints.reserve(controlSource.size());
        for (const auto &point : controlSource)
            candidate.controlPoints.push_back(grindingTransformPoint(context, point));
        candidate.evidencePoints.reserve(evidenceSource.size());
        for (const auto &point : evidenceSource)
            candidate.evidencePoints.push_back(grindingTransformPoint(context, point));
        if (!candidate.validate(error)) {
            result.error = QStringLiteral("自动识别候选生成非法：") + error;
            result.checks = index.checks();
            result.elapsedMs = timer.nsecsElapsed() / 1e6;
            return result;
        }
        candidates.push_back(std::move(candidate));
    }

    std::sort(candidates.begin(), candidates.end(),
              [](const FeatureCandidate &a, const FeatureCandidate &b) {
                  if (std::abs(a.score - b.score) > 1e-9) return a.score > b.score;
                  if (std::abs(a.lengthMm - b.lengthMm) > 1e-9) return a.lengthMm > b.lengthMm;
                  return a.id < b.id;
              });
    if (candidates.size() > size_t(request.maxCandidates)) {
        candidates.resize(size_t(request.maxCandidates));
        result.truncated = true;
    }
    result.candidates = std::move(candidates);
    result.ok = true;
    result.checks = index.checks();
    result.elapsedMs = timer.nsecsElapsed() / 1e6;
    return result;
}

size_t TargetSpatialIndex::CellHash::operator()(const CellKey &key) const {
    // 三个 32 位坐标混合成稳定哈希，避免相邻格退化到同一桶。
    quint64 h = quint64(quint32(key.x)) * 0x9E3779B185EBCA87ULL;
    h ^= quint64(quint32(key.y)) * 0xC2B2AE3D27D4EB4FULL;
    h ^= quint64(quint32(key.z)) * 0x165667B19E3779F9ULL;
    h ^= h >> 29;
    return size_t(h);
}

bool TargetSpatialIndex::build(const BackendPointCloud &cloud, const std::vector<int> &subset,
                               const Options &options, QString &error,
                               const std::shared_ptr<std::atomic_bool> &cancel) {
    m_points.clear();
    m_ids.clear();
    m_cells.clear();
    m_checks = 0;
    m_budgetExceeded = false;
    m_options = options;
    if (!std::isfinite(options.cellMm) || options.cellMm <= 0.0 || options.cellMm > 1000.0) {
        error = QStringLiteral("空间索引格边长非法");
        return false;
    }
    if (options.maxPoints <= 0 || options.maxPoints > kMaxTargetPoints) {
        error = QStringLiteral("空间索引点数上限非法");
        return false;
    }
    if (options.maxChecks <= 0 || options.maxChecks > 10000000000LL) {
        error = QStringLiteral("空间索引预算非法");
        return false;
    }
    const int total = qBound(0, cloud.validCount, int(cloud.xyz.size() / 3));
    const std::vector<int> indices = subset.empty() ? std::vector<int>() : subset;
    if (!indices.empty() && int(indices.size()) > options.maxPoints) {
        error = QStringLiteral("空间索引输入点数超过上限");
        return false;
    }
    const int count = indices.empty() ? total : int(indices.size());
    if (count <= 0) { error = QStringLiteral("空间索引输入为空"); return false; }
    if (count > options.maxPoints) { error = QStringLiteral("空间索引输入点数超过上限"); return false; }
    m_points.reserve(size_t(count));
    m_ids.reserve(size_t(count));
    m_cells.reserve(size_t(count) * 2 + 1);
    const double inverseCell = 1.0 / options.cellMm;
    for (int i = 0; i < count; ++i) {
        if ((i & 1023) == 0) {
            if (cancel && cancel->load()) { error = QStringLiteral("空间索引已取消"); return false; }
            if (m_checks > options.maxChecks) {
                m_budgetExceeded = true;
                error = QStringLiteral("空间索引建立超过工作预算");
                return false;
            }
        }
        const int id = indices.empty() ? i : indices[size_t(i)];
        if (id < 0 || id >= total) { error = QStringLiteral("空间索引点索引越界"); return false; }
        const float *p = cloud.xyz.data() + size_t(id) * 3;
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) continue;
        ++m_checks;
        m_points.push_back({{double(p[0]), double(p[1]), double(p[2])}});
        m_ids.push_back(id);
        const int index = int(m_points.size()) - 1;
        const CellKey key{int(std::floor(p[0] * inverseCell)), int(std::floor(p[1] * inverseCell)),
                          int(std::floor(p[2] * inverseCell))};
        m_cells[key].push_back(index);
    }
    if (m_points.empty()) { error = QStringLiteral("空间索引没有有限点"); return false; }
    return true;
}

bool TargetSpatialIndex::queryRadius(const std::array<double, 3> &center, double radiusMm,
                                     std::vector<int> &indices, QString &error,
                                     const std::shared_ptr<std::atomic_bool> &cancel) const {
    indices.clear();
    if (m_points.empty()) { error = QStringLiteral("空间索引尚未建立"); return false; }
    if (!finite3(center)) { error = QStringLiteral("查询中心包含非有限值"); return false; }
    if (!std::isfinite(radiusMm) || radiusMm <= 0.0 || radiusMm > 10000.0) {
        error = QStringLiteral("查询半径非法");
        return false;
    }
    const double inverseCell = 1.0 / m_options.cellMm;
    const double radiusSquared = radiusMm * radiusMm;
    const int rx = int(std::ceil(radiusMm * inverseCell));
    const double cellCount = std::pow(2.0 * rx + 1.0, 3.0);
    if (!std::isfinite(cellCount) || cellCount > 2000000.0) {
        error = QStringLiteral("查询半径相对格边长过大");
        return false;
    }
    const CellKey minKey{int(std::floor((center[0] - radiusMm) * inverseCell)),
                         int(std::floor((center[1] - radiusMm) * inverseCell)),
                         int(std::floor((center[2] - radiusMm) * inverseCell))};
    const CellKey maxKey{int(std::floor((center[0] + radiusMm) * inverseCell)),
                         int(std::floor((center[1] + radiusMm) * inverseCell)),
                         int(std::floor((center[2] + radiusMm) * inverseCell))};
    qint64 localChecks = 0;
    for (int x = minKey.x; x <= maxKey.x; ++x) {
        for (int y = minKey.y; y <= maxKey.y; ++y) {
            for (int z = minKey.z; z <= maxKey.z; ++z) {
                if ((localChecks & 1023) == 0) {
                    if (cancel && cancel->load()) { error = QStringLiteral("空间查询已取消"); return false; }
                    if (m_checks + localChecks > m_options.maxChecks) {
                        m_budgetExceeded = true;
                        error = QStringLiteral("空间查询超过工作预算");
                        return false;
                    }
                }
                const auto it = m_cells.find(CellKey{x, y, z});
                if (it == m_cells.end()) continue;
                for (int index : it->second) {
                    ++localChecks;
                    const auto &p = m_points[size_t(index)];
                    const double dx = p[0] - center[0], dy = p[1] - center[1], dz = p[2] - center[2];
                    if (dx * dx + dy * dy + dz * dz <= radiusSquared) indices.push_back(m_ids[size_t(index)]);
                }
            }
        }
    }
    m_checks += localChecks;
    return true;
}

} // namespace sanding_ui
