#include "sanding_ui/planning_controller.h"
#include "sanding_ui/offline_pipeline.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QFile>
#include <QJsonDocument>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>
#include <cmath>

namespace sanding_ui {
namespace {
using CancelFlag = std::shared_ptr<std::atomic_bool>;

QVariantMap blocked(const QString &reason)
{
    return {{"ok", false}, {"error", reason}, {"hardwareValidated", false}};
}

// 进退刀的移动方向可能平行于法向，工具方向必须沿用相邻接触端的参考系。
bool appendSamples(const GrindingPathPlan &path, ToolPosePlanRequest &request, QStringList &types)
{
    const GrindingPathSegment *previous = nullptr;
    size_t nextIndex = 0;
    for (size_t i = 0; i < path.segments.size(); ++i) {
        const auto &seg = path.segments[i];
        if (seg.points.empty() || request.samples.size() + seg.points.size() > kMaxPathTotalPoints)
            return false;
        nextIndex = std::max(nextIndex, i + 1);
        while (nextIndex < path.segments.size() && path.segments[nextIndex].type != PathSegmentType::Contact)
            ++nextIndex;
        for (size_t j = 0; j < seg.points.size(); ++j) {
            const auto *reference = &seg;
            size_t index = j;
            if (seg.type != PathSegmentType::Contact) {
                if (seg.points.size() != 2) return false;
                if (seg.type == PathSegmentType::Approach ||
                    (seg.type == PathSegmentType::Transition && j == 1)) {
                    if (nextIndex == path.segments.size()) return false;
                    reference = &path.segments[nextIndex];
                    index = 0;
                } else {
                    if (!previous || previous->points.empty()) return false;
                    reference = previous;
                    index = previous->points.size() - 1;
                }
            }
            if (index >= reference->normals.size() || index >= reference->tangents.size()) return false;
            ToolPoseSample sample;
            sample.position = seg.points[j];
            sample.normal = reference->normals[index];
            sample.tangent = reference->tangents[index];
            sample.targetId = seg.targetId;
            sample.segmentIndex = seg.segmentIndex;
            sample.pointIndex = int(j);
            request.samples.push_back(sample);
            types.append(pathSegmentTypeName(seg.type));
        }
        if (seg.type == PathSegmentType::Contact) previous = &seg;
    }
    return previous != nullptr;
}

QVariantMap calculatePreview(const GrindingPathPlan &path, const QString &fileName, const CancelFlag &cancel)
{
    constexpr qint64 kMaxBytes = 8 * 1024 * 1024;
    QFile file(fileName);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly) || file.size() > kMaxBytes)
        return blocked(QStringLiteral("无法读取参数文件或超过 8 MiB"));
    const QByteArray bytes = file.read(kMaxBytes + 1);
    if (file.error() != QFile::NoError || bytes.size() > kMaxBytes || !file.atEnd())
        return blocked(QStringLiteral("参数文件读取失败"));
    const auto doc = QJsonDocument::fromJson(bytes);
    if (!doc.isObject()) return blocked(QStringLiteral("联合预检需要 JSON 对象"));
    auto config = doc.toVariant().toMap();
    ToolPosePlanRequest pose;
    JointPathSolveRequest joint;
    QString error;
    QVariantList issues;
    if (!RigidPose::fromVariant(config.value("baseToWorkpiece").toMap(), pose.baseToWorkpiece, error)
        || !RigidPose::fromVariant(config.value("tcpToFlange").toMap(), pose.tcpToFlange, error))
        return blocked(QStringLiteral("工件或工具变换错误：") + error);
    if (!ToolGeometryParameters::fromVariant(config.value("tool").toMap(), pose.tool, &issues)
        || !Kr210ModelProfile::fromVariant(config.value("profile").toMap(), joint.profile, &issues))
        return blocked(QStringLiteral("工具或运动学档案错误：") + issues.value(0).toMap().value("message").toString());
    pose.baseVersion = config.value("baseVersion").toString();
    bool residualOk = false, thresholdOk = false;
    pose.fixtureResidualMm = config.value("fixtureResidualMm").toDouble(&residualOk);
    pose.maxFixtureResidualMm = config.value("maxFixtureResidualMm").toDouble(&thresholdOk);
    if (!residualOk || !thresholdOk) return blocked(QStringLiteral("缺少定位残差或允许阈值"));
    const auto start = config.value("startJoints").toList();
    if (start.size() != kJointCount) return blocked(QStringLiteral("需要六轴起始构型"));
    for (int i = 0; i < kJointCount; ++i) {
        bool valid = false;
        const double q = start[i].toDouble(&valid);
        if (!valid || !std::isfinite(q) || q < joint.profile.minDeg[i] || q > joint.profile.maxDeg[i])
            return blocked(QStringLiteral("起始关节 A%1 无效或越限").arg(i+1));
        joint.startJoints[i] = q;
    }
    joint.hasStartJoints = true;
    pose.pathDigest = joint.pathDigest = grindingPathPlanDigest(path);
    QStringList types;
    if (!appendSamples(path, pose, types)) return blocked(QStringLiteral("路径段缺少接触参考系或超限"));
    config["segmentTypes"] = types;
    const auto poses = planGrindingToolPoses(pose, 0, cancel);
    if (!poses.ok || !poses.handoffAllowed || poses.poses.size() != pose.samples.size())
        return blocked(QStringLiteral("工具姿态：") + poses.error);
    if (cancel->load()) return {};
    joint.toolDigest = QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument::fromVariant(poses.toVariant()).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
    for (const auto &p : poses.poses) joint.baseToFlangeTargets.push_back(p.baseToFlange);
    const auto joints = planKr210JointPath(joint, 0, cancel);
    if (!joints.ok || joints.points.size() != poses.poses.size())
        return blocked(QStringLiteral("连续关节求解：") + joints.error);
    auto result = runOfflinePipeline(joints, joint.profile, poses, config, cancel);
    result["hardwareValidated"] = false;
    result["simulated"] = joint.profile.simulated;
    result["pathDigest"] = pose.pathDigest;
    result["configDigest"] = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    return result;
}
} // namespace

void PlanningController::invalidateOfflinePreview()
{
    if (!m_previewCancel && m_previewResult.isEmpty()) return;
    if (m_previewCancel) m_previewCancel->store(true);
    m_previewCancel.reset();
    m_previewResult.clear();
    m_previewStatus = QStringLiteral("依赖已更改，请重新预检");
    emit offlinePreviewChanged();
}

void PlanningController::cancelOfflinePreview()
{
    if (!m_previewCancel) return;
    m_previewCancel->store(true);
    m_previewStatus = QStringLiteral("正在取消离线预检");
    emit offlinePreviewChanged();
}

bool PlanningController::runOfflinePreview(const QString &fileUrl)
{
    if (offlinePreviewBusy()) return false;
    QString reason;
    const QUrl url(fileUrl);
    if (!url.isLocalFile() || !url.host().isEmpty() || !url.path().endsWith(".json", Qt::CaseInsensitive))
        reason = QStringLiteral("请选择本地 JSON 参数文件");
    else if (m_pathPlanMode != "planned" || !m_hasPathPlan || !m_pathPlan.handoffAllowed ||
             m_pathPlan.restoredForPreviewOnly || !planningInputValid() || !acceptedBundleValid(reason))
        reason = QStringLiteral("需要当前确认批次生成的离线路径。") + reason;
    if (!reason.isEmpty()) {
        m_previewStatus = reason;
        m_previewResult = blocked(reason);
        emit offlinePreviewChanged();
        return false;
    }

    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_previewCancel = cancel;
    m_previewResult.clear();
    m_previewStatus = QStringLiteral("离线计算工具姿态、关节路径、避障和定时预检…");
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(this, &QObject::destroyed, watcher, [cancel] { cancel->store(true); });
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, cancel] {
        watcher->deleteLater();
        if (cancel != m_previewCancel) return;
        m_previewCancel.reset();
        m_previewResult = cancel->load() ? blocked(QStringLiteral("已取消离线预检")) : watcher->result();
        m_previewStatus = m_previewResult.value("ok").toBool()
            ? QStringLiteral("离线检查完成，未验证硬件") : m_previewResult.value("error").toString();
        emit offlinePreviewChanged();
    });
    watcher->setFuture(QtConcurrent::run(calculatePreview, m_pathPlan, url.toLocalFile(), cancel));
    emit offlinePreviewChanged();
    return true;
}
} // namespace sanding_ui
