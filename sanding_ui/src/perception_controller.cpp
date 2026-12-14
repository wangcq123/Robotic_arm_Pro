#include "sanding_ui/perception_controller.h"
#include "sanding_ui/camera_controller.h"
#include "sanding_ui/config_loader.h"
#include <QSettings>
#include <QTimer>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>

namespace sanding_ui {
PerceptionController::PerceptionController(QObject *parent) : QObject(parent) {
    loadConfiguration();
    connect(&m_inspectionWorker, &QFutureWatcher<std::shared_ptr<const PointCloudInspectionResult>>::finished, this, &PerceptionController::finishInspection);
    connect(&m_worker, &QFutureWatcher<PointCloudResult>::finished, this, &PerceptionController::finishProcessing);
    connect(&m_exportWorker, &QFutureWatcher<QString>::finished, this, [this] {
        m_exporting = false;
        const QString error = m_exportWorker.result();
        emit processingStateChanged();
        if (error.isEmpty()) emit pointCloudSaved(m_exportPath);
        else emit processingError("EXPORT_FAILED", error);
    });
}
PerceptionController::~PerceptionController() {
    if (m_cancel) m_cancel->store(true);
    if (m_inspectionCancel) m_inspectionCancel->store(true);
    m_inspectionWorker.waitForFinished();
    m_worker.waitForFinished(); m_exportWorker.waitForFinished();
}
void PerceptionController::loadConfiguration(const QString &path) {
    ConfigDocument doc;
    if (path.isEmpty()) doc = ConfigLoader::load("device.yaml");
    else { QString error; doc.loadFile(path, &error); }
    const QSettings settings;
    PointCloudOptions o;
    auto number = [&](const QString &key, double fallback, double min, double max) {
        return ConfigLoader::resolveDouble(QString(), settings, "perception/" + key, doc, "perception." + key, fallback, min, max);
    };
    auto integer = [&](const QString &key, int fallback, int min, int max) {
        return ConfigLoader::resolveInt(QString(), settings, "perception/" + key, doc, "perception." + key, fallback, min, max);
    };
    o.maxInputPoints = integer("max_input_points", o.maxInputPoints, 3, 5000000);
    o.maxWorkingPoints = integer("max_working_points", qMin(o.maxWorkingPoints, o.maxInputPoints), 3, o.maxInputPoints);
    o.maxNeighborChecks = integer("max_neighbor_checks", int(o.maxNeighborChecks), 1, 1000000000);
    o.voxelMm = number("voxel_mm", o.voxelMm, 0.001, 10000);
    o.radiusMm = number("radius_mm", o.radiusMm, 0.001, 10000);
    o.clusterRadiusMm = number("cluster_radius_mm", o.clusterRadiusMm, 0.001, 10000);
    o.minNeighbors = integer("min_neighbors", o.minNeighbors, 0, 1000);
    o.minRegionPoints = integer("min_region_points", o.minRegionPoints, 3, o.maxWorkingPoints);
    const bool largestCluster = ConfigLoader::resolveBool(QString(), settings, "perception/largest_cluster", doc, "perception.largest_cluster", true);
    const bool roiEnabled = ConfigLoader::resolveBool(QString(), settings, "perception/roi_enabled", doc, "perception.roi_enabled", false);
    // 配置开关只用于生成初始流水线，之后以流水线成员关系为准。
    o.pipeline.clear();
    if (roiEnabled) o.pipeline.push_back(PointCloudOperator::Roi);
    o.pipeline.push_back(PointCloudOperator::Voxel);
    if (o.minNeighbors > 0) o.pipeline.push_back(PointCloudOperator::RadiusDenoise);
    if (largestCluster) o.pipeline.push_back(PointCloudOperator::LargestCluster);
    for (int i = 0; i < 3; ++i) {
        const QString axis(QChar('x' + i));
        o.roiMin[size_t(i)] = number("roi_min_" + axis, o.roiMin[size_t(i)], -1e7, 1e7);
        o.roiMax[size_t(i)] = number("roi_max_" + axis, o.roiMax[size_t(i)], -1e7, 1e7);
    }
    QString error;
    if (!o.validate(error)) { emit processingError("INVALID_CONFIG", error); return; }
    loadInspectionConfiguration(path);
    ++m_parametersRevision;
    m_options = o; resetResult(); emit parametersChanged(); emit pipelineChanged();
}
void PerceptionController::setCameraController(CameraController *camera) {
    if (m_camera == camera) return;
    if (m_camera) disconnect(m_camera, nullptr, this, nullptr);
    m_camera = camera;
    if (camera) {
        connect(camera, &CameraController::cameraError, this, [this](const QString &, const QString &detail) {
            m_message = detail; emit processingStateChanged();
        });
        connect(camera, &CameraController::pointCloudRoiSelected, this, [this](const QVariantMap &bounds) { setParameters(bounds); });
        connect(camera, &CameraController::pointCloudChanged, this, &PerceptionController::syncInput);
        connect(camera, &CameraController::cameraStateChanged, this, [this] {
            if (m_camera && (m_camera->cameraState() == "LOADING" || m_camera->cameraState() == "CAPTURING" || m_camera->cameraState() == "DISCONNECTING")) invalidateInspection(0);
            emit inspectionChanged();
        });
        connect(camera, &CameraController::captureCompleted, this, [this] {
            if (m_auto && m_source == "online" && m_input) { m_requested = true; scheduleLatest(); }
        }, Qt::QueuedConnection);
        // destroyed 在派生类析构后发出，必须先清空指针，不能再调用相机接口。
        connect(camera, &QObject::destroyed, this, [this] { m_camera = nullptr; syncInput(); });
    }
    syncInput();
}
void PerceptionController::syncInput() {
    m_inspection.sourceConfirmed = false; m_inspection.fixtureConfirmed = false;
    m_input = m_camera ? m_camera->pointCloudSnapshot() : nullptr;
    m_source = m_camera ? m_camera->pointCloudSource() : QString();
    resetResult(); emit inputChanged();
}
void PerceptionController::notifyResult() {
    emit rawPointCountChanged(); emit filteredPointCountChanged(); emit coverageRatioChanged();
    emit meanPointSpacingChanged(); emit workpieceLocatedChanged(); emit processingTimeMsChanged();
    emit statisticsChanged(); emit processingStateChanged();
}
void PerceptionController::resetResult() { resetPreprocessingResult(0); }
void PerceptionController::resetPreprocessingResult(int inspectionFrom) {
    invalidateInspection(inspectionFrom);
    ++m_revision; m_requested = false;
    if (m_cancel) m_cancel->store(true);
    const bool hadOutput = bool(m_output);
    m_result = {}; m_output.reset(); m_state = "IDLE";
    if (hadOutput && m_camera && m_input) m_camera->showRawPointCloud();
    m_message = m_input ? QStringLiteral("输入已就绪，单位 mm；请处理点云") : QStringLiteral("请加载离线点云或采集在线点云");
    notifyResult();
    emit inspectionChanged(); // 通用结果清空后，预览可恢复到仍有效的上游阶段。
}
void PerceptionController::scheduleLatest() {
    QTimer::singleShot(0, this, [this] { if (m_requested && !m_running) startProcessing(); });
}
void PerceptionController::setAutoProcess(bool enabled) {
    if (m_auto == enabled) return;
    m_auto = enabled; emit autoProcessChanged();
    if (!enabled) { m_requested = false; return; }
    if (m_source == "online" && m_input) { m_requested = true; scheduleLatest(); }
}
void PerceptionController::startProcessing() {
    if (!m_input) { emit processingError("NO_INPUT", "请先加载或采集点云"); return; }
    if (m_result.ok && !m_running) { emit processingCompleted(); return; }
    if (busy()) { if (m_running) m_requested = true; return; }
    m_requested = false; m_running = true; m_activeRevision = m_revision;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    const auto input = m_input; const auto options = m_options; const auto cancel = m_cancel;
    m_state = "PROCESSING"; m_message = "正在处理点云…";
    m_worker.setFuture(QtConcurrent::run([input, options, cancel] { return PointCloudProcessing::process(*input, options, cancel); }));
    emit processingStateChanged();
}
void PerceptionController::finishProcessing() {
    m_running = false;
    const auto result = m_worker.result();
    if (m_activeRevision == m_revision && !result.cancelled) {
        m_result = result;
        m_state = result.ok ? "COMPLETED" : "ERROR";
        m_message = result.ok ? QStringLiteral("点云处理完成：%1 点；候选区域不代表 CAD 配准或机器人定位").arg(result.cloud.validCount) : result.error;
        if (result.ok) m_output = std::make_shared<const BackendPointCloud>(result.cloud);
        notifyResult();
        if (result.ok) { showProcessedPointCloud(); emit processingCompleted(); }
        else emit processingError("PROCESSING_FAILED", result.error);
    } else emit processingStateChanged();
    if (m_requested) scheduleLatest();
}
void PerceptionController::stopProcessing() {
    if (m_auto) { m_auto = false; emit autoProcessChanged(); }
    const bool inspectionRunning = m_inspectionRunning;
    if (inspectionRunning) {
        invalidateInspection(qMax(0, m_inspectionStage));
        m_stageStates[size_t(m_inspectionStage)] = "CANCELLING";
        m_message = "正在取消处理…";
        emit inspectionChanged(); emit processingStateChanged();
    } else {
        resetResult();
        m_message = "处理已停止，旧结果已撤销"; emit processingStateChanged();
    }
}
void PerceptionController::showProcessedPointCloud() { if (m_camera && m_output) m_camera->setPreviewPointCloud(m_output, QStringLiteral("processed")); }
void PerceptionController::saveProcessedPointCloud(const QString &fileUrl) {
    if (!m_output || m_exporting) { emit processingError("EXPORT_BLOCKED", "没有当前处理结果或正在保存"); return; }
    const QUrl url(fileUrl);
    if (!url.isLocalFile()) { emit processingError("INVALID_PATH", "请选择本地 PLY / PCD 文件"); return; }
    m_exportPath = url.toLocalFile();
    const QString path = m_exportPath; const auto snapshot = m_output;
    m_exporting = true;
    m_exportWorker.setFuture(QtConcurrent::run([path, snapshot] {
        QString error;
        try { PointCloudIO::save(path, *snapshot, error); }
        catch (...) { error = "保存点云时资源不足"; }
        return error;
    }));
    emit processingStateChanged();
}
QVariantMap PerceptionController::parameters() const {
    QVariantMap p{{"voxelMm", m_options.voxelMm}, {"radiusMm", m_options.radiusMm},
        {"minNeighbors", m_options.minNeighbors}, {"clusterRadiusMm", m_options.clusterRadiusMm},
        {"largestCluster", m_options.hasOperator(PointCloudOperator::LargestCluster)}, {"minRegionPoints", m_options.minRegionPoints},
        {"roiEnabled", m_options.hasOperator(PointCloudOperator::Roi)}};
    for (int i = 0; i < 3; ++i) { const QString axis(QChar('X' + i)); p["roiMin" + axis] = m_options.roiMin[size_t(i)]; p["roiMax" + axis] = m_options.roiMax[size_t(i)]; }
    return p;
}
bool PerceptionController::setParameters(const QVariantMap &values) {
    auto o = m_options;
    const auto allowed = parameters();
    for (auto it = values.begin(); it != values.end(); ++it) if (!allowed.contains(it.key())) { emit processingError("INVALID_PARAMETER", "未知点云参数"); return false; }
    bool valid = true;
    auto number = [&](const QString &name, double &v) {
        if (!values.contains(name)) return;
        bool ok; const double n = values[name].toDouble(&ok);
        if (!ok || !std::isfinite(n)) valid = false; else v = n;
    };
    auto integer = [&](const QString &name, int &v) {
        if (!values.contains(name)) return;
        double n = v; number(name, n);
        if (n < 0 || n > 10000000 || std::floor(n) != n) valid = false; else v = int(n);
    };
    auto boolean = [&](const QString &name, bool &v) {
        if (!values.contains(name)) return;
        if (values[name].type() != QVariant::Bool) valid = false; else v = values[name].toBool();
    };
    number("voxelMm", o.voxelMm); number("radiusMm", o.radiusMm); number("clusterRadiusMm", o.clusterRadiusMm);
    integer("minNeighbors", o.minNeighbors); integer("minRegionPoints", o.minRegionPoints);
    auto membership = [&](const QString &name, PointCloudOperator op) {
        if (!values.contains(name)) return;
        if (values[name].type() != QVariant::Bool) { valid = false; return; }
        const bool on = values[name].toBool();
        auto &p = o.pipeline;
        const auto found = std::find(p.begin(), p.end(), op);
        if (on && found == p.end()) {
            // ROI 作为前置裁剪；其余算子加入到流水线末尾。
            if (op == PointCloudOperator::Roi) p.insert(p.begin(), op); else p.push_back(op);
        } else if (!on && found != p.end()) {
            p.erase(found);
        }
    };
    membership("largestCluster", PointCloudOperator::LargestCluster); membership("roiEnabled", PointCloudOperator::Roi);
    for (int i = 0; i < 3; ++i) { const QString axis(QChar('X' + i)); number("roiMin" + axis, o.roiMin[size_t(i)]); number("roiMax" + axis, o.roiMax[size_t(i)]); }
    QString error;
    if (!valid || !o.validate(error)) {
        int from = 2;
        for (auto it=values.begin();it!=values.end();++it) {
            if(it.key()=="voxelMm") from=0;
            else if(it.key().startsWith("roi")) from=qMin(from,1);
        }
        resetPreprocessingResult(from);
        m_message = error.isEmpty() ? QStringLiteral("参数必须为合法有限数值") : error;
        emit processingError("INVALID_PARAMETER", m_message); emit processingStateChanged(); return false; }
    const bool pipelineChangedNow = o.pipeline != m_options.pipeline;
    int from = 2;
    for (auto it=values.begin();it!=values.end();++it) {
        if(it.key()=="voxelMm") from=0;
        else if(it.key().startsWith("roi")) from=qMin(from,1);
    }
    ++m_parametersRevision;
    m_options = o; resetPreprocessingResult(from); emit parametersChanged();
    if (pipelineChangedNow) emit pipelineChanged();
    return true;
}

QVariantList PerceptionController::pipeline() const {
    QVariantList list;
    for (size_t i = 0; i < m_options.pipeline.size(); ++i) {
        const auto op = m_options.pipeline[i];
        list.append(QVariantMap{{"name", pointCloudOperatorName(op)}, {"label", pointCloudOperatorLabel(op)}, {"index", int(i)}});
    }
    return list;
}

QVariantList PerceptionController::operatorCatalog() const {
    QVariantList list;
    for (const auto op : pointCloudOperatorCatalog())
        list.append(QVariantMap{{"name", pointCloudOperatorName(op)}, {"label", pointCloudOperatorLabel(op)}});
    return list;
}

bool PerceptionController::addOperator(const QString &name) {
    PointCloudOperator op;
    if (!pointCloudOperatorFromName(name, op)) { emit processingError("INVALID_OPERATOR", "未知算子"); return false; }
    if (m_options.hasOperator(op)) { emit processingError("INVALID_OPERATOR", "该算子已在流水线中"); return false; }
    auto candidate = m_options;
    if (op == PointCloudOperator::Roi) candidate.pipeline.insert(candidate.pipeline.begin(), op);
    else candidate.pipeline.push_back(op);
    return commitPipeline(candidate);
}

bool PerceptionController::removeOperator(const QString &name) {
    PointCloudOperator op;
    if (!pointCloudOperatorFromName(name, op) || !m_options.hasOperator(op)) {
        emit processingError("INVALID_OPERATOR", "流水线中没有该算子");
        return false;
    }
    auto candidate = m_options;
    candidate.pipeline.erase(std::find(candidate.pipeline.begin(), candidate.pipeline.end(), op));
    return commitPipeline(candidate);
}

bool PerceptionController::moveOperator(const QString &name, int delta) {
    PointCloudOperator op;
    if (!pointCloudOperatorFromName(name, op) || !m_options.hasOperator(op)) {
        emit processingError("INVALID_OPERATOR", "流水线中没有该算子");
        return false;
    }
    auto &current = m_options.pipeline;
    const int from = int(std::find(current.begin(), current.end(), op) - current.begin());
    const int to = from + delta;
    if (delta == 0 || to < 0 || to >= int(current.size())) {
        emit processingError("INVALID_OPERATOR", "已在流水线边界，无法移动");
        return false;
    }
    auto candidate = m_options;
    std::swap(candidate.pipeline[size_t(from)], candidate.pipeline[size_t(to)]);
    return commitPipeline(candidate);
}

bool PerceptionController::commitPipeline(const PointCloudOptions &candidate) {
    QString error;
    if (!candidate.validate(error)) { emit processingError("INVALID_OPERATOR", error); return false; }
    ++m_parametersRevision;
    const int from = candidate.hasOperator(PointCloudOperator::Roi) == m_options.hasOperator(PointCloudOperator::Roi) ? 2 : 1;
    m_options = candidate;
    resetPreprocessingResult(from);
    emit pipelineChanged();
    emit parametersChanged();
    return true;
}
QVariantMap PerceptionController::statistics() const {
    QVariantMap s{{"finiteCount", m_result.finiteCount}, {"roiCount", m_result.roiCount},
        {"voxelCount", m_result.voxelCount}, {"denoisedCount", m_result.denoisedCount}, {"spacingSamples", m_result.spacingSamples}};
    if (m_result.ok) for (int i = 0; i < 3; ++i) {
        const QString axis(QChar('X' + i)); s["center" + axis] = m_result.center[size_t(i)];
        s["min" + axis] = m_result.min[size_t(i)]; s["max" + axis] = m_result.max[size_t(i)];
    }
    return s;
}
} // namespace sanding_ui
