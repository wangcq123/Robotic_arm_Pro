/**
 * @file camera_controller.cpp
 * @brief 相机控制器 — 连接/采集/曝光控制（多厂商后端）
 *
 * 依据 device.yaml 的 camera.vendor 选择 RVC 或 ALSON 后端。
 * 连接、采集、点云加载/保存均在后台线程执行，结果回主线程更新属性。
 */
#include "sanding_ui/camera_controller.h"
#include "sanding_ui/camera_backend_rvc.h"
#include "sanding_ui/config_loader.h"
#include "sanding_ui/point_cloud_processing.h"
#include "sanding_ui/grinding_target.h"
#ifdef SANDING_UI_HAS_ALSON
#include "sanding_ui/camera_backend_alson.h"
#endif

#include <QDateTime>
#include <QCoreApplication>
#include <QBuffer>
#include <QPainter>
#include <QImage>
#include <QDir>
#include <QFileInfo>
#include <QHostAddress>
#include <QSettings>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>
#include <QtMath>
#include <cmath>
#include <limits>
#include <array>
#include <algorithm>
#include <stdexcept>

namespace sanding_ui
{

    namespace
    {
    // 滚轮缩放固定步进与有界范围，避免无限放大导致图像全被裁剪或缩小到不可见。
    constexpr double kPointCloudZoomStep = 1.15;
    constexpr double kPointCloudZoomMin = 0.2;
    constexpr double kPointCloudZoomMax = 8.0;
    } // namespace

    struct CameraController::PreviewData {
        std::shared_ptr<const BackendPointCloud> source;
        std::vector<std::array<double, 3>> points;
        std::vector<int> ids; ///< points 对应的处理点序号，拾取/叠加不得使用显示下标代替。
        std::array<double, 3> center{{0,0,0}};
        double radius = 1.0;
        int limit = 0;
    };

    struct CameraController::PickFrame {
        quint64 frameId = 0;
        quint64 cloudRevision = 0;
        QString layer = QStringLiteral("raw");
        std::shared_ptr<const BackendPointCloud> cloud;
        int width = 0, height = 0;
        std::vector<quint32> ids;    ///< 0xFFFFFFFF 为空；最高位表示存在多个深度层。
        std::vector<float> depth;    ///< 每像素最前层的旋转后 z，用于层间判定。
    };

    // ── 后端工厂 ────────────────────────────────
    std::unique_ptr<ICameraBackend> createCameraBackend(const QString &vendor)
    {
        const QString v = vendor.trimmed().toLower();
        if (v == QStringLiteral("rvc"))
            return std::make_unique<RvcCameraBackend>();
#ifdef SANDING_UI_HAS_ALSON
        if (v == QStringLiteral("alson"))
            return std::make_unique<AlsonCameraBackend>();
#endif
        return nullptr;
    }

    // ── 构造/析构 ───────────────────────────────
    static QStringList compiledVendors() {
        QStringList vendors{"rvc"};
#ifdef SANDING_UI_HAS_ALSON
        vendors << "alson";
#endif
        return vendors;
    }

    CameraController::CameraController(QObject *parent)
        : CameraController(createCameraBackend, compiledVendors(), parent) {}

    CameraController::CameraController(BackendFactory factory, QStringList vendors, QObject *parent)
        : QObject(parent), m_backendFactory(std::move(factory)), m_availableVendors(std::move(vendors))
    {
        m_captureTimer.setInterval(500);
        connect(&m_captureTimer, &QTimer::timeout, this, &CameraController::triggerCapture);
        connect(&m_operationWatcher, &QFutureWatcher<OperationResult>::finished,
                this, &CameraController::finishOperation);
        m_previewClock.start();
        m_previewPool.setMaxThreadCount(1); // 预览不排在相机、处理或 STEP 的全局任务队列之后。
        m_previewTimer.setSingleShot(true);
        m_previewTimer.setTimerType(Qt::PreciseTimer);
        connect(&m_previewTimer, &QTimer::timeout, this, &CameraController::startPointCloudPreview);
        connect(&m_previewWatcher, &QFutureWatcher<std::shared_ptr<PreviewResult>>::finished,
                this, &CameraController::finishPointCloudPreview);
        connect(&m_pickWatcher, &QFutureWatcher<QVariantMap>::finished,
                this, &CameraController::finishPointCloudPick);
        connect(&m_regionWatcher, &QFutureWatcher<QVariantMap>::finished,
                this, &CameraController::finishVisiblePointsSelection);
        connect(&m_roiWatcher,&QFutureWatcher<QVariantMap>::finished,this,[this]{
            m_roiRunning=false;
            if(m_roiRevision!=m_cloudRevision)return;
            const auto bounds=m_roiWatcher.result();
            if(bounds.isEmpty())emit cameraError("ROI_EMPTY","框选至少需要三个有效点，请调整视角和范围");
            else emit pointCloudRoiSelected(bounds);
        });
        loadPointCloudPreviewConfiguration();
        loadDeviceConfig();
        const QString saved = QSettings().value("camera/vendor").toString();
        if (m_availableVendors.contains(saved)) m_vendor = saved;
        if (!m_availableVendors.contains(m_vendor)) m_vendor = m_availableVendors.value(0);
        loadVendorSection(m_vendor); // 持久化品牌必须与配置段一致。
        buildBackend(m_vendor);
    }

    CameraController::~CameraController()
    {
        m_roiWatcher.waitForFinished();
        m_captureTimer.stop();
        invalidatePointCloudPreview(true);
        m_previewWatcher.waitForFinished();
        // 仅在对象销毁时等待，保证后台任务不再访问 this；正常断开不等待 UI。
        m_operationWatcher.waitForFinished();
        m_pickWatcher.waitForFinished();
        m_regionWatcher.waitForFinished();
        if (m_backend) m_backend->disconnect();
    }

    bool CameraController::requireIdle() {
        if (!m_busy && !m_disconnectRequested) {
            if (m_backend) return true;
            emit cameraError("CAMERA_BACKEND_UNAVAILABLE", "相机后端未创建，请重新选择品牌");
            return false;
        }
        emit cameraError("CAMERA_BUSY", "相机正在处理操作，请等待完成");
        return false;
    }

    void CameraController::runOperation(Operation operation, const QString &state,
                                        std::function<OperationResult()> work) {
        m_busy = true;
        m_operation = operation;
        m_cameraState = state;
        // 先登记后台任务，再发信号，避免信号重入提前销毁后端。
        m_operationWatcher.setFuture(QtConcurrent::run([work]() {
            try { return work(); }
            catch (const std::exception &) {
                OperationResult r; r.error = "相机后台操作异常"; return r;
            }
            catch (...) {
                OperationResult r; r.error = "相机后台操作发生未知异常"; return r;
            }
        }));
        emit cameraStateChanged();
    }

    void CameraController::clearCloud() {
        invalidatePointCloudPreview(true);
        m_previewCache.reset();
        m_compareCloud.reset(); m_overlay.reset();
        m_cloudSnapshot.reset(); m_previewCloud.reset(); m_cloudSource.clear();
        ++m_cloudRevision;
        m_pointCloudCount = 0;
        m_frameSource.clear();
        m_lastCaptureTime.clear();
        m_pointCloudView = false;
        emit pointCloudCountChanged();
        emit frameSourceChanged();
        emit lastCaptureTimeChanged();
        emit pointCloudViewChanged();
        emit pointCloudChanged();
    }

    void CameraController::publishCloud(const BackendPointCloud &cloud, const QString &source) {
        invalidatePointCloudPreview();
        m_previewCache.reset(); m_compareCloud.reset(); m_overlay.reset();
        m_cloudSnapshot = std::make_shared<const BackendPointCloud>(cloud);
        m_previewCloud = m_cloudSnapshot;
        m_cloudTimestamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        m_cloudSource = source; m_cloudUnit = source == "offline" ? m_offlineUnit : "mm";
        ++m_cloudRevision;
        emit pointCloudChanged();
    }

    void CameraController::setOfflineUnit(const QString &unit) {
        if ((unit != "mm" && unit != "m") || m_busy || unit == m_offlineUnit) return;
        m_offlineUnit = unit;
        emit offlineUnitChanged();
    }

    void CameraController::setPreviewPointCloud(std::shared_ptr<const BackendPointCloud> cloud, const QString &layer) {
        if (!layer.isEmpty() && (layer == QStringLiteral("raw") || layer == QStringLiteral("processed")))
            m_previewLayer = layer;
        if (cloud == m_previewCloud && m_pointCloudView) return;
        invalidatePointCloudPreview();
        m_previewCloud = std::move(cloud);
        if (m_previewCache && m_previewCache->source != m_previewCloud) m_previewCache.reset();
        if (!m_previewCloud || m_previewCloud->xyz.empty()) return;
        m_pointCloudView = true;
        emit pointCloudViewChanged();
        renderPointCloudPreview();
    }

    void CameraController::showRawPointCloud() { m_compareCloud.reset(); m_overlay.reset(); m_previewLayer=QStringLiteral("raw"); setPreviewPointCloud(m_cloudSnapshot); renderPointCloudPreview(); }
    std::shared_ptr<const BackendPointCloud> CameraController::pointCloudForFrame(quint64 frameId) const {
        if (!m_pickFrame || m_pickFrame->frameId != frameId) return {};
        return m_pickFrame->cloud;
    }
    void CameraController::setPointCloudViewport(int width,int height) {
        if(width<=0||height<=0)return;
        const QSize viewport(qBound(160,width,1920),qBound(120,height,1080));
        if(viewport==m_previewViewport)return;
        m_previewViewport=viewport;renderPointCloudPreview();
    }
    void CameraController::selectPointCloudRoi(double x1,double y1,double x2,double y2) {
        if(!m_cloudSnapshot||!m_previewCache||m_roiRunning||m_busy)return;
        for(double v:{x1,y1,x2,y2})if(!std::isfinite(v)||v<0||v>1)return;
        const auto cloud=m_cloudSnapshot;const auto cache=m_previewCache;
        const auto viewport=m_previewViewport;const double zoom=m_pointCloudZoom,panX=m_pointCloudPanX,panY=m_pointCloudPanY;
        const double yaw=m_pointCloudYaw*M_PI/180,pitch=m_pointCloudPitch*M_PI/180;
        m_roiRevision=m_cloudRevision;m_roiRunning=true;
        m_roiWatcher.setFuture(QtConcurrent::run([cloud,cache,viewport,zoom,panX,panY,yaw,pitch,x1,y1,x2,y2]{
            std::array<double,3> min{{1e30,1e30,1e30}},max{{-1e30,-1e30,-1e30}};
            const double scale=.46*std::min(viewport.width(),viewport.height())/cache->radius*zoom;
            int selected=0;
            for(size_t i=0;i<cloud->xyz.size();i+=3){const float *p=cloud->xyz.data()+i;if(!std::isfinite(p[0])||!std::isfinite(p[1])||!std::isfinite(p[2]))continue;
                const double x=p[0]-cache->center[0],y=p[1]-cache->center[1],z=p[2]-cache->center[2];
                const double rx=std::cos(yaw)*x+std::sin(yaw)*z,rz=-std::sin(yaw)*x+std::cos(yaw)*z;
                const double sx=.5+panX+rx*scale/viewport.width(),sy=.5+panY-(std::cos(pitch)*y-std::sin(pitch)*rz)*scale/viewport.height();
                if(sx<std::min(x1,x2)||sx>std::max(x1,x2)||sy<std::min(y1,y2)||sy>std::max(y1,y2))continue;
                ++selected;for(int a=0;a<3;++a){min[a]=std::min(min[a],double(p[a]));max[a]=std::max(max[a],double(p[a]));}
            }
            QVariantMap bounds;if(selected<3)return bounds;
            bounds["roiEnabled"]=true;
            for(int a=0;a<3;++a){if(min[a]==max[a]){min[a]-=.001;max[a]+=.001;}const QString axis(QChar('X'+a));bounds["roiMin"+axis]=min[a];bounds["roiMax"+axis]=max[a];}
            return bounds;
        }));
    }
    quint64 CameraController::pickPointCloud(double u, double v, quint64 frameId) {
        if (!m_pointCloudView || !m_pickFrame || m_pickFrame->ids.empty()) {
            emit pointPickRejected(QStringLiteral("PICK_NOT_READY"),
                                   QStringLiteral("点云拾取帧尚未就绪，请等待预览完成"));
            return 0;
        }
        if (m_pickFrame->frameId != frameId) {
            emit pointPickRejected(QStringLiteral("PICK_STALE_FRAME"),
                                   QStringLiteral("视图或数据已变化，旧拾取请求不再对应当前画面"));
            return 0;
        }
        if (m_pickBusy) {
            emit pointPickRejected(QStringLiteral("PICK_BUSY"), QStringLiteral("上一次拾取尚未完成"));
            return 0;
        }
        PickRequest request;
        request.requestId = ++m_pickRequestId;
        request.frameId = frameId;
        request.cloudRevision = m_pickFrame->cloudRevision;
        request.layer = m_previewLayer;
        request.u = u;
        request.v = v;
        QString error;
        if (!request.validate(error)) {
            emit pointPickRejected(QStringLiteral("PICK_INVALID_REQUEST"), error);
            return 0;
        }
        const auto frame = m_pickFrame;
        m_pickBusy = true;
        emit pointCloudPickFrameChanged();
        m_pickWatcher.setFuture(QtConcurrent::run([frame, request]() {
            PickResult result;
            result.requestId = request.requestId;
            result.frameId = request.frameId;
            result.cloudRevision = request.cloudRevision;
            const int width = frame->width, height = frame->height;
            const int x = qBound(0, int(request.u * double(width)), width - 1);
            const int y = qBound(0, int(request.v * double(height)), height - 1);
            const quint32 cell = frame->ids[size_t(y) * size_t(width) + size_t(x)];
            if (cell == 0xFFFFFFFFu) {
                result.status = QStringLiteral("blank");
                result.message = QStringLiteral("该位置没有可见点云表面");
                return result.toVariant();
            }
            const bool ambiguous = (cell & 0x80000000u) != 0;
            const quint32 index = cell & 0x7FFFFFFFu;
            const int count = qMin(frame->cloud ? frame->cloud->validCount : 0,
                                   frame->cloud ? int(frame->cloud->xyz.size() / 3) : 0);
            if (!frame->cloud || int(index) >= count) {
                result.status = QStringLiteral("invalid");
                result.message = QStringLiteral("拾取点索引超出当前处理点集");
                return result.toVariant();
            }
            result.ok = true;
            result.status = QStringLiteral("hit");
            result.pointIndex = int(index);
            const float *p = frame->cloud->xyz.data() + size_t(index) * 3;
            result.position = {{double(p[0]), double(p[1]), double(p[2])}};
            result.ambiguous = ambiguous;
            result.message = ambiguous ? QStringLiteral("该位置存在多个深度层，已选择最前层")
                                       : QString();
            return result.toVariant();
        }));
        return request.requestId;
    }
    quint64 CameraController::selectVisiblePoints(double u1, double v1, double u2, double v2,
                                                   quint64 frameId) {
        if (!m_pointCloudView || !m_pickFrame || m_pickFrame->ids.empty()) {
            emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_NOT_READY"),
                                                QStringLiteral("点云拾取帧尚未就绪，请等待预览完成"));
            return 0;
        }
        if (m_pickFrame->frameId != frameId) {
            emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_STALE_FRAME"),
                                                QStringLiteral("视图或数据已变化，请重新框选"));
            return 0;
        }
        if (m_regionBusy) {
            emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_BUSY"),
                                                QStringLiteral("上一次区域选择尚未完成"));
            return 0;
        }
        for (double value : {u1, v1, u2, v2}) {
            if (!std::isfinite(value) || value < 0.0 || value > 1.0) {
                emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_INVALID"),
                                                    QStringLiteral("框选坐标超出图像内容矩形"));
                return 0;
            }
        }
        const auto frame = m_pickFrame;
        const int x0 = qBound(0, int(std::floor(std::min(u1, u2) * frame->width)), frame->width - 1);
        const int x1 = qBound(0, int(std::ceil(std::max(u1, u2) * frame->width)) - 1, frame->width - 1);
        const int y0 = qBound(0, int(std::floor(std::min(v1, v2) * frame->height)), frame->height - 1);
        const int y1 = qBound(0, int(std::ceil(std::max(v1, v2) * frame->height)) - 1, frame->height - 1);
        if (x1 - x0 < 1 || y1 - y0 < 1) {
            emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_TOO_SMALL"),
                                                QStringLiteral("框选范围过小，请拖出更大的矩形"));
            return 0;
        }
        const quint64 requestId = ++m_regionRequestId;
        const int maxPoints = m_selectionMaxPoints;
        m_regionBusy = true;
        emit pointCloudPickFrameChanged();
        m_regionWatcher.setFuture(QtConcurrent::run([frame, requestId, x0, x1, y0, y1, maxPoints]() {
            return collectVisibleSelection(frame, requestId, x0, x1, y0, y1, maxPoints,
                                           [](int, int) { return true; });
        }));
        return requestId;
    }
    quint64 CameraController::selectVisiblePointsPolygon(const QVariantList &polygon, quint64 frameId) {
        if (!m_pointCloudView || !m_pickFrame || m_pickFrame->ids.empty()) {
            emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_NOT_READY"),
                                                QStringLiteral("点云拾取帧尚未就绪，请等待预览完成"));
            return 0;
        }
        if (m_pickFrame->frameId != frameId) {
            emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_STALE_FRAME"),
                                                QStringLiteral("视图或数据已变化，请重新绘制多边形"));
            return 0;
        }
        if (m_regionBusy) {
            emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_BUSY"),
                                                QStringLiteral("上一次区域选择尚未完成"));
            return 0;
        }
        if (polygon.size() < 6 || polygon.size() > 512 || polygon.size() % 2 != 0) {
            emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_INVALID_POLYGON"),
                                                QStringLiteral("多边形至少需要三个顶点且不超过 256 个"));
            return 0;
        }
        std::vector<QPointF> vertices;
        vertices.reserve(size_t(polygon.size() / 2));
        for (int i = 0; i < polygon.size(); i += 2) {
            bool okU = false, okV = false;
            const double u = polygon.at(i).toDouble(&okU);
            const double v = polygon.at(i + 1).toDouble(&okV);
            if (!okU || !okV || !std::isfinite(u) || !std::isfinite(v) || u < 0.0 || u > 1.0 ||
                v < 0.0 || v > 1.0) {
                emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_INVALID_POLYGON"),
                                                    QStringLiteral("多边形顶点必须位于图像内容矩形内"));
                return 0;
            }
            vertices.emplace_back(u * m_pickFrame->width, v * m_pickFrame->height);
        }
        double area = 0.0;
        for (size_t i = 0; i < vertices.size(); ++i) {
            const QPointF &a = vertices[i];
            const QPointF &b = vertices[(i + 1) % vertices.size()];
            area += a.x() * b.y() - b.x() * a.y();
        }
        if (std::abs(area) < 4.0) {
            emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_TOO_SMALL"),
                                                QStringLiteral("多边形面积过小，请绘制更大的选区"));
            return 0;
        }
        const auto frame = m_pickFrame;
        double minX = vertices.front().x(), maxX = minX, minY = vertices.front().y(), maxY = minY;
        for (const auto &vertex : vertices) {
            minX = std::min(minX, vertex.x()); maxX = std::max(maxX, vertex.x());
            minY = std::min(minY, vertex.y()); maxY = std::max(maxY, vertex.y());
        }
        const int x0 = qBound(0, int(std::floor(minX)), frame->width - 1);
        const int x1 = qBound(0, int(std::ceil(maxX)), frame->width - 1);
        const int y0 = qBound(0, int(std::floor(minY)), frame->height - 1);
        const int y1 = qBound(0, int(std::ceil(maxY)), frame->height - 1);
        if (x1 - x0 < 1 || y1 - y0 < 1) {
            emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_TOO_SMALL"),
                                                QStringLiteral("多边形范围过小，请绘制更大的选区"));
            return 0;
        }
        const quint64 requestId = ++m_regionRequestId;
        const int maxPoints = m_selectionMaxPoints;
        m_regionBusy = true;
        emit pointCloudPickFrameChanged();
        m_regionWatcher.setFuture(QtConcurrent::run(
            [frame, requestId, x0, x1, y0, y1, maxPoints, vertices]() {
                return collectVisibleSelection(
                    frame, requestId, x0, x1, y0, y1, maxPoints,
                    [vertices](int x, int y) {
                        const double px = x + 0.5, py = y + 0.5;
                        bool inside = false;
                        for (size_t i = 0, j = vertices.size() - 1; i < vertices.size(); j = i++) {
                            const double xi = vertices[i].x(), yi = vertices[i].y();
                            const double xj = vertices[j].x(), yj = vertices[j].y();
                            if (((yi > py) != (yj > py)) &&
                                (px < (xj - xi) * (py - yi) / (yj - yi) + xi))
                                inside = !inside;
                        }
                        return inside;
                    });
            }));
        return requestId;
    }
    QVariantMap CameraController::collectVisibleSelection(
        const std::shared_ptr<PickFrame> &frame, quint64 requestId,
        int x0, int x1, int y0, int y1, int maxPoints,
        const std::function<bool(int, int)> &inside) {
        std::vector<int> selected;
        selected.reserve(size_t(std::min<qint64>(qint64(x1 - x0 + 1) * qint64(y1 - y0 + 1), 1000000)));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                if (!inside(x, y)) continue;
                const quint32 cell = frame->ids[size_t(y) * size_t(frame->width) + size_t(x)];
                if (cell == 0xFFFFFFFFu) continue;
                selected.push_back(int(cell & 0x7FFFFFFFu));
                if (selected.size() >= 4000000u) break;
            }
            if (selected.size() >= 4000000u) break;
        }
        std::sort(selected.begin(), selected.end());
        selected.erase(std::unique(selected.begin(), selected.end()), selected.end());
        QVariantMap result;
        result.insert(QStringLiteral("requestId"), QVariant::fromValue<qulonglong>(requestId));
        result.insert(QStringLiteral("frameId"), QVariant::fromValue<qulonglong>(frame->frameId));
        result.insert(QStringLiteral("cloudRevision"), QVariant::fromValue<qulonglong>(frame->cloudRevision));
        result.insert(QStringLiteral("layer"), frame->layer);
        result.insert(QStringLiteral("count"), int(selected.size()));
        if (selected.empty()) {
            result.insert(QStringLiteral("ok"), false);
            result.insert(QStringLiteral("status"), QStringLiteral("empty"));
            result.insert(QStringLiteral("message"), QStringLiteral("选区范围内没有可见点云表面"));
            return result;
        }
        const int returned = qMin(int(selected.size()), maxPoints);
        QVariantList indices;
        indices.reserve(returned);
        std::array<double, 3> min{{1e30, 1e30, 1e30}}, max{{-1e30, -1e30, -1e30}};
        const int count = qMin(frame->cloud ? frame->cloud->validCount : 0,
                               frame->cloud ? int(frame->cloud->xyz.size() / 3) : 0);
        for (int i = 0; i < returned; ++i) {
            const int index = selected[size_t(i)];
            if (index < 0 || index >= count) continue;
            indices.push_back(index);
            const float *p = frame->cloud->xyz.data() + size_t(index) * 3;
            for (int a = 0; a < 3; ++a) {
                min[size_t(a)] = std::min(min[size_t(a)], double(p[a]));
                max[size_t(a)] = std::max(max[size_t(a)], double(p[a]));
            }
        }
        result.insert(QStringLiteral("ok"), true);
        result.insert(QStringLiteral("status"), QStringLiteral("selected"));
        result.insert(QStringLiteral("truncated"), int(selected.size()) > returned);
        result.insert(QStringLiteral("returnedCount"), int(indices.size()));
        result.insert(QStringLiteral("pointIndices"), indices);
        result.insert(QStringLiteral("min"), QVariantList{min[0], min[1], min[2]});
        result.insert(QStringLiteral("max"), QVariantList{max[0], max[1], max[2]});
        return result;
    }
    void CameraController::finishPointCloudPick() {
        const QVariantMap result = m_pickWatcher.result();
        m_pickBusy = false;
        const quint64 requestId = result.value(QStringLiteral("requestId")).toULongLong();
        const quint64 frameId = result.value(QStringLiteral("frameId")).toULongLong();
        if (requestId != m_pickRequestId) {
            emit pointCloudPickFrameChanged();
            return;
        }
        if (!m_pickFrame || m_pickFrame->frameId != frameId) {
            emit pointPickRejected(QStringLiteral("PICK_STALE_FRAME"),
                                   QStringLiteral("拾取完成时画面已变化，结果已丢弃"));
            emit pointCloudPickFrameChanged();
            return;
        }
        emit pointPicked(result);
        emit pointCloudPickFrameChanged();
    }
    void CameraController::finishVisiblePointsSelection() {
        const QVariantMap result = m_regionWatcher.result();
        m_regionBusy = false;
        const quint64 requestId = result.value(QStringLiteral("requestId")).toULongLong();
        const quint64 frameId = result.value(QStringLiteral("frameId")).toULongLong();
        if (requestId != m_regionRequestId) {
            emit pointCloudPickFrameChanged();
            return;
        }
        if (!m_pickFrame || m_pickFrame->frameId != frameId) {
            emit visiblePointsSelectionRejected(QStringLiteral("SELECTION_STALE_FRAME"),
                                                QStringLiteral("区域选择完成时画面已变化，结果已丢弃"));
            emit pointCloudPickFrameChanged();
            return;
        }
        emit visiblePointsSelected(result);
        emit pointCloudPickFrameChanged();
    }
    void CameraController::setInspectionPreview(const QString &mode, std::shared_ptr<const BackendPointCloud> raw,
                                                std::shared_ptr<const BackendPointCloud> processed) {
        m_compareCloud = mode == "compare" && processed ? raw : nullptr;
        m_previewLayer = mode == "raw" || !processed ? QStringLiteral("raw") : QStringLiteral("processed");
        setPreviewPointCloud(mode == "raw" || !processed ? raw : processed);
        renderPointCloudPreview();
    }
    void CameraController::setPointCloudOverlay(std::vector<std::array<double,6>> lines) {
        if (lines.size() > 20000) lines.resize(20000);
        std::vector<std::array<double,9>> colored;
        colored.reserve(lines.size());
        for (const auto &l : lines) colored.push_back({{l[0],l[1],l[2],l[3],l[4],l[5],245.0/255.0,185.0/255.0,70.0/255.0}});
        setPointCloudColoredOverlay(std::move(colored));
    }
    void CameraController::setPointCloudColoredOverlay(std::vector<std::array<double,9>> lines) {
        if (lines.size() > 40000) lines.resize(40000);
        m_overlay = std::make_shared<const std::vector<std::array<double,9>>>(std::move(lines)); renderPointCloudPreview();
    }
    void CameraController::panPointCloud(double dx, double dy) {
        if (!m_pointCloudView || !std::isfinite(dx) || !std::isfinite(dy)) return;
        m_pointCloudPanX=qBound(-2.0,m_pointCloudPanX+dx,2.0);m_pointCloudPanY=qBound(-2.0,m_pointCloudPanY+dy,2.0);renderPointCloudPreview();
    }
    void CameraController::setPointCloudView(const QString &view) {
        if (!m_pointCloudView) return;
        if(view=="iso"){m_pointCloudYaw=35;m_pointCloudPitch=30;}
        else if(view=="top"){m_pointCloudYaw=0;m_pointCloudPitch=0;}
        else if(view=="front"){m_pointCloudYaw=0;m_pointCloudPitch=89;}
        else return;
        renderPointCloudPreview();
    }

    void CameraController::finishOperation() {
        const auto result = m_operationWatcher.result();
        const auto operation = m_operation;
        // busy 覆盖后台已完成但主线程尚未接收结果的窗口。
        if (operation != Operation::Disconnect && m_disconnectRequested) {
            beginDisconnect(); // 丢弃关闭前的旧帧/连接结果，不重新显示为已连接。
            return;
        }
        if (operation == Operation::Disconnect) {
            m_connected = false;
            m_parametersApplied = false;
            m_deviceName.clear();
            clearCloud();
            const QString vendor = m_pendingVendor.isEmpty() ? m_vendor : m_pendingVendor;
            const bool switching = vendor != m_vendor;
            bool restored = false;
            if (result.ok) {
                loadVendorSection(vendor);
                restored = buildBackend(vendor);
            }
            m_pendingVendor.clear();
            m_disconnectRequested = false;
            m_busy = false;
            m_cameraState = restored ? "IDLE" : "ERROR";
            if (switching && restored) {
                QSettings().setValue("camera/vendor", m_vendor);
                emit vendorChanged();
                emit ipAddressChanged(); emit exposureTimeChanged(); emit gainChanged();
            }
            emit connectedChanged(); emit deviceNameChanged(); emit cameraStateChanged();
            if (!result.ok) emit cameraError("CAMERA_DISCONNECT_FAILED", result.error);
            return;
        }
        m_busy = false;
        m_cameraState = m_captureTimer.isActive() ? "CONTINUOUS" : "IDLE";
        switch (operation) {
        case Operation::Connect: applyConnectResult(result); break;
        case Operation::Capture:
            m_parametersApplied = result.ok;
            applyCaptureResult(result); break;
        case Operation::Load: applyLoadResult(result); break;
        case Operation::Save: applySaveResult(result, m_pendingSavePath); break;
        case Operation::Disconnect: break;
        }
        emit cameraStateChanged();
    }

    void CameraController::beginDisconnect() {
        runOperation(Operation::Disconnect, "DISCONNECTING", [this]() {
            OperationResult r;
            if (m_backend) { m_backend->disconnect(); m_backend.reset(); }
            r.ok = true;
            return r;
        });
    }

    // ── 配置加载 ────────────────────────────────
    void CameraController::loadDeviceConfig()
    {
        QString error;
        const ConfigDocument document = ConfigLoader::load(QStringLiteral("device.yaml"), &error);
        if (!document.isLoaded())
        {
            if (!error.isEmpty())
                qWarning().noquote() << "[config] device.yaml:" << error;
            return;
        }
        const QSettings settings;
        m_maxCloudPoints = ConfigLoader::resolveInt(QString(), settings,
            QStringLiteral("perception/max_input_points"), document,
            QStringLiteral("perception.max_input_points"), 2000000, 3, 5000000);
        const int maxFileMb = ConfigLoader::resolveInt(QString(), settings,
            QStringLiteral("perception/max_file_mb"), document,
            QStringLiteral("perception.max_file_mb"), 256, 1, 512);
        m_maxCloudFileBytes = qint64(maxFileMb) * 1024 * 1024;
        const QString vendor = document.stringValue(QStringLiteral("camera.vendor"), m_vendor)
                                   .trimmed().toLower();
        if (!vendor.isEmpty())
            m_vendor = vendor;
        else
            qWarning().noquote() << "[config] camera.vendor 为空，保留当前品牌";
        loadVendorSection(m_vendor);
    }

    /** @brief 读取指定厂商的 camera.<vendor> 配置段并刷新后端配置 */
    void CameraController::loadVendorSection(const QString &vendor)
    {
        m_vendorConfig.clear();
        m_ipAddress.clear();
        m_port = 0;
        m_exposureTime = 0;
        m_gain = 0.0;

        QString error;
        const ConfigDocument document = ConfigLoader::load(QStringLiteral("device.yaml"), &error);
        if (!document.isLoaded())
        {
            if (!error.isEmpty())
                qWarning().noquote() << "[config] device.yaml:" << error;
            return;
        }

        const QString prefix = QStringLiteral("camera.") + vendor + QLatin1Char('.');
        QString ip = document.stringValue(prefix + QStringLiteral("ip"), QString()).trimmed();
        if (!ip.isEmpty())
        {
            QHostAddress address;
            if (!address.setAddress(ip))
            {
                qWarning().noquote() << "[config] camera 地址非法，保持未配置";
                emit cameraError(QStringLiteral("INVALID_CAMERA_CONFIG"),
                                 QStringLiteral("相机地址不是有效的 IPv4/IPv6 地址"));
                ip.clear();
            }
        }
        m_ipAddress = ip;
        m_port = document.intValue(prefix + QStringLiteral("port"), 0, 0, 65535);
        m_exposureTime = document.intValue(prefix + QStringLiteral("exposure_us"), 0, 0, 10000000);
        m_gain = document.doubleValue(prefix + QStringLiteral("gain"), 0.0, 0.0, 1000.0);

        if (document.contains(prefix + QStringLiteral("heartbeat_ms")))
            m_vendorConfig[QStringLiteral("heartbeat_ms")] =
                document.intValue(prefix + QStringLiteral("heartbeat_ms"), 3000, 10, 600000);
        const QString logConfig = document.stringValue(prefix + QStringLiteral("log_config"), QString());
        if (!logConfig.isEmpty())
            m_vendorConfig[QStringLiteral("log_config")] = logConfig;
        const QString exposureMode = document.stringValue(prefix + QStringLiteral("exposure_mode"), QString());
        if (!exposureMode.isEmpty())
            m_vendorConfig[QStringLiteral("exposure_mode")] = exposureMode;
        if (document.contains(prefix + QStringLiteral("exposure_us")))
            m_vendorConfig[QStringLiteral("exposure_us")] = m_exposureTime;
        if (document.contains(prefix + QStringLiteral("gain")))
            m_vendorConfig[QStringLiteral("gain")] = m_gain;
    }

    /** @brief 依据厂商标识重建后端，成功返回 true */
    bool CameraController::buildBackend(const QString &vendor)
    {
        m_backend = m_backendFactory(vendor);
        if (!m_backend) {
            emit cameraError("CAMERA_BACKEND_UNAVAILABLE", "无法创建相机后端");
            return false;
        }
        m_vendor = m_backend->vendor();
        m_backend->setConfig(m_vendorConfig);
        return true;
    }

    // ── 属性读取 ────────────────────────────────
    QString CameraController::cameraState() const { return m_cameraState; }
    bool CameraController::isConnected() const { return m_connected; }
    QString CameraController::ipAddress() const { return m_ipAddress; }
    int CameraController::exposureTime() const { return m_exposureTime; }
    double CameraController::gain() const { return m_gain; }
    int CameraController::pointCloudCount() const { return m_pointCloudCount; }
    QString CameraController::lastCaptureTime() const { return m_lastCaptureTime; }
    QString CameraController::frameSource() const { return m_frameSource; }
    bool CameraController::isPointCloudView() const { return m_pointCloudView; }
    QString CameraController::deviceName() const { return m_deviceName; }
    QString CameraController::vendor() const { return m_vendor; }

    QStringList CameraController::availableVendors() const { return m_availableVendors; }

    QString CameraController::vendorName(const QString &vendor) const
    {
        const QString v = vendor.trimmed().toLower();
        if (v == QStringLiteral("rvc"))
            return QStringLiteral("RVC");
        if (v == QStringLiteral("alson"))
            return QStringLiteral("ALSON");
        return vendor;
    }

    /** @brief 切换相机品牌：断开当前相机、加载对应配置并重建后端 */
    void CameraController::setVendor(const QString &vendor)
    {
        const QString v = vendor.trimmed().toLower();
        if (v == m_vendor && m_pendingVendor.isEmpty()) return;
        if (!m_availableVendors.contains(v)) {
            emit cameraError("CAMERA_VENDOR_UNAVAILABLE", "当前版本未包含该品牌相机后端");
            return;
        }
        m_pendingVendor = v;
        disconnectCamera(); // 连接/采集结束后串行关闭，再重建；不释放仍在使用的后端。
    }

    // ── 属性写入 ────────────────────────────────
    void CameraController::setExposureTime(int us)
    {
        if (!requireIdle()) return;
        if (us <= 0 || (m_vendor == "rvc" && (us < 1000 || us % 1000 != 0))) {
            emit cameraError("INVALID_EXPOSURE", "曝光必须为正；RVC 仅支持整毫秒，请输入 1000 us 的整数倍");
            return;
        }
        if (m_exposureTime == us) return;
        m_exposureTime = us;
        m_vendorConfig["exposure_us"] = us;
        m_parametersApplied = false;
        emit exposureTimeChanged(); emit cameraStateChanged();
    }

    void CameraController::setGain(double g)
    {
        if (!requireIdle()) return;
        if (!std::isfinite(g) || g < 0.0 || g > std::numeric_limits<float>::max()) {
            emit cameraError("INVALID_GAIN", "增益必须为非负有限值"); return;
        }
        if (m_gain == g) return;
        m_gain = g;
        m_vendorConfig["gain"] = g;
        m_parametersApplied = false;
        emit gainChanged(); emit cameraStateChanged();
    }

    void CameraController::setIpAddress(const QString &ip)
    {
        if (!requireIdle() || m_connected) return;
        const QString normalized = ip.trimmed();
        if (!normalized.isEmpty())
        {
            QHostAddress address;
            if (!address.setAddress(normalized))
            {
                emit cameraError(QStringLiteral("INVALID_IP"),
                                 QStringLiteral("相机地址不是有效的 IPv4/IPv6 地址"));
                return;
            }
        }
        if (m_ipAddress != normalized)
        {
            m_ipAddress = normalized;
            emit ipAddressChanged();
        }
    }

    void CameraController::setPointCloudPointSize(qreal size)
    {
        if (!std::isfinite(static_cast<double>(size)) || size < 1.0 || size > 6.0)
        {
            emit cameraError(QStringLiteral("INVALID_POINT_SIZE"),
                             QStringLiteral("点云点大小必须在 1-6 像素之间"));
            return;
        }
        if (m_pointCloudPointSize == size)
            return;
        invalidatePointCloudPreview();
        m_pointCloudPointSize = size;
        emit pointCloudPointSizeChanged();
        if (m_pointCloudView)
            renderPointCloudPreview();
    }

    // ── 连接/断开 ───────────────────────────────
    void CameraController::connectCamera()
    {
        if (!requireIdle() || m_connected || !m_backend) return;
        const auto config = m_vendorConfig;
        const auto ip = m_ipAddress;
        const auto port = m_port;
        runOperation(Operation::Connect, "CONNECTING", [this, config, ip, port]() {
            OperationResult r;
            m_backend->setConfig(config);
            r.ok = m_backend->init(r.error) && m_backend->connect(ip, port, r.error);
            if (r.ok) r.deviceName = m_backend->deviceName();
            else m_backend->disconnect();
            return r;
        });
    }

    void CameraController::applyConnectResult(const ConnectResult &r)
    {
        if (!r.ok)
        {
            m_cameraState = QStringLiteral("ERROR");
            emit cameraStateChanged();
            emit cameraError(QStringLiteral("CAMERA_CONNECT_FAILED"), r.error);
            return;
        }
        m_connected = true;
        m_deviceName = r.deviceName;
        m_cameraState = QStringLiteral("IDLE");
        emit connectedChanged();
        emit deviceNameChanged();
        emit cameraStateChanged();
    }

    void CameraController::disconnectCamera()
    {
        m_captureTimer.stop();
        clearCloud();
        m_disconnectRequested = true;
        m_parametersApplied = false;
        if (m_busy) {
            m_cameraState = "DISCONNECTING";
            emit cameraStateChanged();
            return;
        }
        beginDisconnect();
    }

    // ── 采集 ───────────────────────────────────
    void CameraController::triggerCapture()
    {
        if (!m_connected || m_busy || m_disconnectRequested || !m_backend) return;
        const int exposure = m_exposureTime;
        const double gain = m_gain;
        runOperation(Operation::Capture, m_captureTimer.isActive() ? "CONTINUOUS" : "CAPTURING",
                     [this, exposure, gain]() {
            OperationResult r;
            // 参数失败即停止采集，不能把未采用的参数报告为成功。
            r.ok = m_backend->setExposure(exposure, r.error)
                && m_backend->setGain(gain, r.error)
                && m_backend->capture(r.image, r.cloud, r.error);
            return r;
        });
    }

    void CameraController::applyCaptureResult(const CaptureResult &r)
    {
        if (!r.ok || r.cloud.xyz.empty() || r.cloud.xyz.size() % 3
            || r.cloud.xyz.size() / 3 > size_t(m_maxCloudPoints) || r.cloud.width <= 0 || r.cloud.height <= 0
            || quint64(r.cloud.width) * quint64(r.cloud.height) != r.cloud.xyz.size() / 3)
        {
            clearCloud();
            m_captureTimer.stop();
            m_cameraState = QStringLiteral("ERROR");
            emit cameraStateChanged();
            m_parametersApplied = false;
            emit cameraError(QStringLiteral("CAPTURE_FAILED"), r.error.isEmpty() ? QStringLiteral("采集点云为空、维度错误或点数超限") : r.error);
            return;
        }

        publishCloud(r.cloud, QStringLiteral("online"));
        m_pointCloudCount = r.cloud.validCount;

        if (r.image.channels > 0 && !r.image.data.empty())
        {
            setFrameSourceFromImage(r.image);
            if (m_pointCloudView)
            {
                m_pointCloudView = false;
                emit pointCloudViewChanged();
            }
        }

        if (r.image.data.empty()) {
            m_pointCloudView = true;
            emit pointCloudViewChanged();
            renderPointCloudPreview();
        }
        m_lastCaptureTime = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        m_cameraState = m_captureTimer.isActive() ? QStringLiteral("CONTINUOUS") : QStringLiteral("IDLE");
        emit lastCaptureTimeChanged();
        emit pointCloudCountChanged();
        emit cameraStateChanged();
        emit captureCompleted();
    }

    // ── 连续采集 ────────────────────────────────
    void CameraController::startContinuousCapture()
    {
        if (!requireIdle() || !m_connected) return;
        m_captureTimer.start();
        m_cameraState = "CONTINUOUS";
        emit cameraStateChanged();
    }

    void CameraController::stopContinuousCapture()
    {
        m_captureTimer.stop();
        if (!m_busy) m_cameraState = "IDLE";
        else if (m_operation == Operation::Capture && !m_disconnectRequested) m_cameraState = "CAPTURING";
        emit cameraStateChanged();
    }

    // ── 点云加载/保存 ───────────────────────────
    void CameraController::loadPointCloud(const QString &filePath)
    {
        if (m_busy || m_disconnectRequested) { emit cameraError("CAMERA_BUSY", "相机正在处理操作，请等待完成"); return; }
        m_captureTimer.stop();
        clearCloud();
        const QUrl url(filePath);
        if (!url.scheme().isEmpty() && !url.isLocalFile()) { emit cameraError("POINT_CLOUD_LOAD_FAILED", "请选择本地点云文件"); return; }
        const QString localPath = url.isLocalFile() ? url.toLocalFile() : filePath;
        m_pendingLoadName = QFileInfo(localPath).fileName();
        const double scale = m_offlineUnit == "m" ? 1000.0 : 1.0;
        const int maxPoints = m_maxCloudPoints;
        const qint64 maxBytes = m_maxCloudFileBytes;
        runOperation(Operation::Load, "LOADING", [localPath, scale, maxPoints, maxBytes]() {
            OperationResult r;
            r.ok = PointCloudIO::load(localPath, r.cloud, r.error, scale, maxPoints, maxBytes);
            return r;
        });
    }

    void CameraController::applyLoadResult(const LoadResult &r)
    {
        if (!r.ok)
        {
            emit cameraError(QStringLiteral("POINT_CLOUD_LOAD_FAILED"), r.error);
            return;
        }
        publishCloud(r.cloud, QStringLiteral("offline"));
        m_pointCloudCount = r.cloud.validCount;
        m_pointCloudYaw = 0.0;
        m_pointCloudPitch = 0.0;
        m_pointCloudZoom = 1.0; m_pointCloudPanX = m_pointCloudPanY = 0;
        if (!m_pointCloudView)
        {
            m_pointCloudView = true;
            emit pointCloudViewChanged();
        }
        renderPointCloudPreview();
        m_lastCaptureTime = QStringLiteral("文件：") + m_pendingLoadName;
        emit pointCloudCountChanged();
        emit lastCaptureTimeChanged();
        emit captureCompleted();
    }

    void CameraController::savePointCloud(const QString &filePath)
    {
        if (m_busy || m_disconnectRequested) { emit cameraError("CAMERA_BUSY", "相机正在处理操作，请等待完成"); return; }
        if (!m_cloudSnapshot) { emit cameraError("NO_POINT_CLOUD", "没有可保存的点云"); return; }

        QString targetPath = filePath;
        if (targetPath.isEmpty())
        {
            // 可执行文件位于 build/，点云统一保存到 build/data/。
            QDir dataDir(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("data")));
            if (!dataDir.exists() && !QDir().mkpath(dataDir.absolutePath()))
            {
                emit cameraError(QStringLiteral("DATA_DIR_FAILED"),
                                 QStringLiteral("无法创建数据目录：%1").arg(dataDir.absolutePath()));
                return;
            }
            const QString fileName = QStringLiteral("pointcloud_") +
                                     QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz")) + ".ply";
            targetPath = dataDir.filePath(fileName);
        }
        else
        {
            targetPath = QUrl(targetPath).isLocalFile() ? QUrl(targetPath).toLocalFile() : targetPath;
        }

        m_pendingSavePath = QFileInfo(targetPath).absoluteFilePath();
        const auto snapshot = m_cloudSnapshot;
        runOperation(Operation::Save, "SAVING", [snapshot, targetPath]() {
            OperationResult r;
            r.ok = PointCloudIO::save(targetPath, *snapshot, r.error);
            return r;
        });
    }

    void CameraController::applySaveResult(const SaveResult &r, const QString &path)
    {
        if (!r.ok)
        {
            emit cameraError(QStringLiteral("POINT_CLOUD_SAVE_FAILED"), r.error);
            return;
        }
        emit pointCloudSaved(path);
    }

    // ── 点云预览 ────────────────────────────────
    void CameraController::rotatePointCloud(double yawDelta, double pitchDelta)
    {
        if (!m_pointCloudView || !m_previewCloud || m_previewCloud->xyz.empty())
            return;
        if (!std::isfinite(yawDelta) || !std::isfinite(pitchDelta)) return;
        m_pointCloudYaw = std::fmod(m_pointCloudYaw + yawDelta, 360.0);
        m_pointCloudPitch = qBound(-89.0, m_pointCloudPitch + pitchDelta, 89.0);
        renderPointCloudPreview();
    }

    void CameraController::zoomPointCloud(double wheelDelta)
    {
        if (!m_pointCloudView || !m_previewCloud || m_previewCloud->xyz.empty())
            return;
        if (!std::isfinite(wheelDelta) || wheelDelta == 0.0) return;
        const double factor = wheelDelta > 0.0 ? kPointCloudZoomStep : 1.0 / kPointCloudZoomStep;
        const double zoom = qBound(kPointCloudZoomMin, m_pointCloudZoom * factor, kPointCloudZoomMax);
        if (qFuzzyCompare(zoom, m_pointCloudZoom)) return;
        m_pointCloudZoom = zoom;
        renderPointCloudPreview();
    }

    void CameraController::resetPointCloudView()
    {
        if (!m_pointCloudView || !m_previewCloud || m_previewCloud->xyz.empty())
            return;
        invalidatePointCloudPreview(true);
        m_pointCloudYaw = 0.0;
        m_pointCloudPitch = 0.0;
        m_pointCloudZoom = 1.0; m_pointCloudPanX = m_pointCloudPanY = 0;
        renderPointCloudPreview();
    }

    void CameraController::setFrameSourceFromImage(const BackendImage &img)
    {
        if (img.width <= 0 || img.height <= 0 || img.data.empty())
            return;
        invalidatePointCloudPreview(true);
        QImage frame;
        if (img.channels == 1)
        {
            frame = QImage(const_cast<uint8_t *>(img.data.data()), img.width, img.height,
                           img.width, QImage::Format_Grayscale8)
                        .copy();
        }
        else if (img.channels == 3)
        {
            frame = QImage(const_cast<uint8_t *>(img.data.data()), img.width, img.height,
                           img.width * 3, QImage::Format_RGB888)
                        .copy();
            if (img.format == QStringLiteral("bgr8"))
                frame = frame.rgbSwapped();
        }
        else
        {
            return;
        }
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        frame.save(&buffer, "PNG");
        m_frameSource = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
        emit frameSourceChanged();
    }

    bool CameraController::pointCloudPreviewBusy() const {
        return m_previewRunning || m_previewPending || m_previewTimer.isActive();
    }

    QVariantMap CameraController::pointCloudPreviewStatistics() const {
        return {{"mode", m_previewCloud == m_cloudSnapshot ? "raw" : m_compareCloud ? "compare" : "processed"},
                {"jobs", QVariant::fromValue<qulonglong>(m_previewJobs)},
                {"frames", QVariant::fromValue<qulonglong>(m_previewFrames)},
                {"running", int(m_previewRunning)}, {"pending", int(m_previewPending)},
                {"interactive", m_previewInteractive}, {"renderedPoints", m_renderedPreviewPoints},
                {"maxPoints", m_previewMaxPoints}, {"dragMaxPoints", m_dragMaxPoints},
                {"refreshHz", m_previewFps}, {"renderMs", m_previewRenderMs},
                {"panX", m_pointCloudPanX}, {"panY", m_pointCloudPanY}, {"yaw", m_renderedYaw}, {"pitch", m_renderedPitch}, {"zoom", m_renderedZoom}};
    }

    void CameraController::loadPointCloudPreviewConfiguration() {
        const auto doc = ConfigLoader::load(QStringLiteral("ui.yaml"));
        const QSettings settings;
        m_previewFps = ConfigLoader::resolveInt(QStringLiteral("SANDING_POINT_CLOUD_PREVIEW_FPS"), settings,
            QStringLiteral("ui/pointCloudPreviewFps"), doc, QStringLiteral("pointCloudPreviewFps"), 30, 5, 60);
        m_previewMaxPoints = ConfigLoader::resolveInt(QStringLiteral("SANDING_POINT_CLOUD_PREVIEW_MAX_POINTS"), settings,
            QStringLiteral("ui/pointCloudPreviewMaxPoints"), doc, QStringLiteral("pointCloudPreviewMaxPoints"), 500000, 1000, 1000000);
        m_dragMaxPoints = ConfigLoader::resolveInt(QStringLiteral("SANDING_POINT_CLOUD_DRAG_MAX_POINTS"), settings,
            QStringLiteral("ui/pointCloudDragMaxPoints"), doc, QStringLiteral("pointCloudDragMaxPoints"),
            qMin(50000, m_previewMaxPoints), 1000, m_previewMaxPoints);
        m_pickDepthToleranceMm = ConfigLoader::resolveDouble(QStringLiteral("SANDING_POINT_CLOUD_PICK_DEPTH_TOLERANCE_MM"),
            settings, QStringLiteral("ui/pointCloudPickDepthToleranceMm"), doc,
            QStringLiteral("pointCloudPickDepthToleranceMm"), 2.0, 0.01, 100.0);
        m_pickMaxPixels = ConfigLoader::resolveInt(QStringLiteral("SANDING_POINT_CLOUD_PICK_MAX_PIXELS"), settings,
            QStringLiteral("ui/pointCloudPickMaxPixels"), doc, QStringLiteral("pointCloudPickMaxPixels"),
            4000000, 10000, 16000000);
        m_selectionMaxPoints = ConfigLoader::resolveInt(QStringLiteral("SANDING_POINT_CLOUD_SELECTION_MAX_POINTS"), settings,
            QStringLiteral("ui/pointCloudSelectionMaxPoints"), doc, QStringLiteral("pointCloudSelectionMaxPoints"),
            200000, 1000, 500000);
    }

    void CameraController::invalidatePointCloudPreview(bool resetInteraction) {
        ++m_previewEpoch;
        if (m_previewCancel) m_previewCancel->store(true);
        m_previewTimer.stop();
        m_previewPending = false;
        m_pickFrame.reset();
        ++m_pickRequestId;
        if (m_pickBusy) { m_pickBusy = false; }
        ++m_regionRequestId;
        if (m_regionBusy) { m_regionBusy = false; }
        if (resetInteraction) m_previewInteractive = false;
        emit pointCloudPickFrameChanged();
        emit pointCloudPreviewChanged();
    }

    void CameraController::beginPointCloudInteraction() {
        if (!m_pointCloudView || !m_previewCloud || m_previewInteractive) return;
        invalidatePointCloudPreview();
        m_previewInteractive = true;
        renderPointCloudPreview();
    }

    void CameraController::endPointCloudInteraction() {
        if (!m_previewInteractive) return;
        invalidatePointCloudPreview(true);
        renderPointCloudPreview();
    }

    // 鼠标事件仅更新待绘状态，计算和编码由独立后台任务完成。
    void CameraController::renderPointCloudPreview() {
        if (!m_pointCloudView || !m_previewCloud || m_previewCloud->xyz.empty()) return;
        const bool wasPending = m_previewPending;
        m_previewPending = true;
        if (!m_previewRunning && !m_previewTimer.isActive()) {
            const int interval = (1000 + m_previewFps - 1) / m_previewFps;
            const qint64 wait = qMax<qint64>(0, interval - (m_previewClock.elapsed() - m_lastPreviewStartMs));
            m_previewTimer.start(int(wait));
        }
        if (!wasPending) emit pointCloudPreviewChanged();
    }

    void CameraController::startPointCloudPreview() {
        if (m_previewRunning || !m_previewPending || !m_pointCloudView || !m_previewCloud) return;
        m_previewRunning = true;
        m_previewPending = false;
        m_lastPreviewStartMs = m_previewClock.elapsed();
        ++m_previewJobs;
        m_previewCancel = std::make_shared<std::atomic_bool>(false);
        const auto cloud = m_previewCloud;
        const auto cache = m_previewCache;
        const auto cancel = m_previewCancel;
        const int cacheLimit = m_previewMaxPoints;
        const int drawLimit = m_previewInteractive ? m_dragMaxPoints : m_previewMaxPoints;
        const double yaw = m_pointCloudYaw, pitch = m_pointCloudPitch, zoom = m_pointCloudZoom;
        const qreal pointSize = m_pointCloudPointSize;
        const bool interactive = m_previewInteractive;
        const quint64 epoch = m_previewEpoch;
        const auto fit = m_cloudSnapshot, compare = m_compareCloud;
        const auto overlay = m_overlay; const double panX=m_pointCloudPanX, panY=m_pointCloudPanY; const QSize viewport=m_previewViewport;
        const quint64 cloudRevision = m_cloudRevision ? m_cloudRevision : 1;
        const double pickTolerance = m_pickDepthToleranceMm;
        const int pickMaxPixels = m_pickMaxPixels;
        m_previewWatcher.setFuture(QtConcurrent::run(&m_previewPool, [cloud, cache, cancel, cacheLimit, drawLimit, yaw, pitch, zoom, pointSize, interactive, epoch, fit, compare, overlay, panX, panY, viewport, cloudRevision, pickTolerance, pickMaxPixels] {
            auto result = buildPointCloudPreview(cloud, cache, cacheLimit, drawLimit, yaw, pitch, zoom, pointSize, interactive, epoch, cancel, fit, compare, overlay, panX, panY, viewport, pickTolerance, pickMaxPixels);
            if (result->pickFrame) result->pickFrame->cloudRevision = cloudRevision;
            return result;
        }));
        emit pointCloudPreviewChanged();
    }

    void CameraController::finishPointCloudPreview() {
        const auto result = m_previewWatcher.result();
        m_previewRunning = false;
        auto cache = std::move(result->cache); // 取走结果负载，避免已结束的 QFuture 长期持有旧点云。
        if (cache && cache->source == m_previewCloud && cache->limit == m_previewMaxPoints)
            m_previewCache = std::move(cache);
        if (result->epoch == m_previewEpoch && m_pointCloudView && !m_previewCancel->load()) {
            if (!result->frameSource.isEmpty()) {
                m_frameSource = result->frameSource;
                m_renderedPreviewPoints = result->drawnPoints;
                m_previewRenderMs = result->renderMs;
                m_renderedYaw = result->yaw; m_renderedPitch = result->pitch;
                m_renderedZoom = result->zoom;
                ++m_previewFrames;
                // 只有成功发布的最终帧才可被拾取；拖动轻量帧保留旧拾取帧待失效处理。
                if (result->pickFrame) {
                    result->pickFrame->frameId = ++m_pointCloudFrameId;
                    result->pickFrame->layer = m_previewLayer;
                    m_pickFrame = std::move(result->pickFrame);
                }
                emit pointCloudPickFrameChanged();
                emit frameSourceChanged();
            } else if (!result->error.isEmpty()) {
                m_frameSource.clear();
                emit frameSourceChanged();
                emit pointCloudPreviewError(result->error);
            }
        }
        result->frameSource.clear();
        emit pointCloudPreviewChanged();
        if (m_previewPending) renderPointCloudPreview();
    }

    std::shared_ptr<CameraController::PreviewResult> CameraController::buildPointCloudPreview(
        std::shared_ptr<const BackendPointCloud> cloud, std::shared_ptr<const PreviewData> cache,
        int cacheLimit, int drawLimit, double yaw, double pitch, double zoom, qreal pointSize,
        bool interactive, quint64 epoch, const std::shared_ptr<std::atomic_bool> &cancel,
        std::shared_ptr<const BackendPointCloud> fit, std::shared_ptr<const BackendPointCloud> compare,
        std::shared_ptr<const std::vector<std::array<double,9>>> overlay, double panX, double panY, QSize viewport,
        double pickDepthToleranceMm, int maxPickPixels)
    {
        auto result = std::make_shared<PreviewResult>();
        result->epoch = epoch; result->yaw = yaw; result->pitch = pitch;
        result->zoom = zoom; result->interactive = interactive;
        QElapsedTimer elapsed; elapsed.start();
        const auto checkCancelled = [&cancel] { if (cancel->load()) throw std::runtime_error("cancelled"); };
        try {
            checkCancelled();
            if (!cloud || cloud->xyz.empty() || cloud->xyz.size() % 3 || cloud->xyz.size() / 3 > 5000000)
                throw std::runtime_error("invalid cloud");
            if (!cache || cache->source != cloud || cache->limit != cacheLimit) {
                auto prepared = std::make_shared<PreviewData>();
                prepared->source = cloud; prepared->limit = cacheLimit;
                if (!fit) fit = cloud;
                const int total = int(fit->xyz.size() / 3);
                std::array<double, 3> center{{0, 0, 0}};
                int finite = 0;
                for (int i = 0; i < total; ++i) {
                    if ((i & 1023) == 0) checkCancelled();
                    const float *p = fit->xyz.data() + size_t(i) * 3;
                    if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) continue;
                    for (int k = 0; k < 3; ++k) center[size_t(k)] += p[k];
                    ++finite;
                }
                if (!finite) throw std::runtime_error("no finite points");
                for (double &v : center) v /= finite;
                prepared->center=center;
                double radiusSquared=0;
                for(size_t i=0;i<fit->xyz.size();i+=3){if((i&1023)==0)checkCancelled();double r2=0;bool valid=true;for(int a=0;a<3;++a){const double v=fit->xyz[i+a]-center[a];valid=valid&&std::isfinite(v);r2+=v*v;}if(valid)radiusSquared=std::max(radiusSquared,r2);}
                const int count=int(cloud->xyz.size()/3),stride=std::max(1,(count+cacheLimit-1)/cacheLimit);
                prepared->points.reserve(size_t(std::min(count,cacheLimit)));
                prepared->ids.reserve(size_t(std::min(count,cacheLimit)));
                for(int i=0;i<count;i+=stride){if((i&1023)==0)checkCancelled();const float *p=cloud->xyz.data()+size_t(i)*3;if(!std::isfinite(p[0])||!std::isfinite(p[1])||!std::isfinite(p[2]))continue;prepared->points.push_back({{p[0]-center[0],p[1]-center[1],p[2]-center[2]}});prepared->ids.push_back(i);}
                prepared->radius=std::max(std::sqrt(radiusSquared),1e-9);
                cache = prepared;
            }
            result->cache = cache;
            checkCancelled();
            const int count = qMin(int(cache->points.size()), drawLimit);
            const double yawRad = yaw * M_PI / 180.0, pitchRad = pitch * M_PI / 180.0;
            const double cy = std::cos(yawRad), sy = std::sin(yawRad), cp = std::cos(pitchRad), sp = std::sin(pitchRad);
            std::vector<std::array<double, 3>> projected;
            projected.reserve(size_t(count));
            double minZ = std::numeric_limits<double>::max(), maxZ = std::numeric_limits<double>::lowest();
            for (int i = 0; i < count; ++i) {
                if ((i & 1023) == 0) checkCancelled();
                const auto &p = cache->points[size_t(qint64(i) * qint64(cache->points.size()) / count)];
                const double x = cy * p[0] + sy * p[2], z = -sy * p[0] + cy * p[2];
                const std::array<double, 3> rotated{{x, cp * p[1] - sp * z, sp * p[1] + cp * z}};
                minZ = std::min(minZ, rotated[2]); maxZ = std::max(maxZ, rotated[2]);
                projected.push_back(rotated);
            }
            // 固定包围球拟合，旋转时不再根据每帧包围盒改变缩放。
            const QSize imageSize = interactive ? QSize(qMax(1,viewport.width()*2/3),qMax(1,viewport.height()*2/3)) : viewport;
            QImage image(imageSize, QImage::Format_RGB32);
            if (image.isNull()) throw std::runtime_error("image allocation failed");
            image.fill(qRgb(16, 21, 27));
            const double scale = 0.46 * qMin(image.width(), image.height()) / cache->radius * zoom;
            const double zRange = std::max(maxZ - minZ, 1e-9);
            const int pixels = qBound(1, qRound(pointSize * image.width() / 960.0), 6);
            const int offset = (pixels - 1) / 2;
            std::array<QRgb, 256> palette;
            for (int i = 0; i < 256; ++i) palette[size_t(i)] = qRgb(0, 100 + i / 2, 255 - i / 3);
            // 可见拾取缓冲：每像素保留最前点及其深度，最高位标记存在多个深度层。
            std::shared_ptr<PickFrame> pickFrame;
            if (!interactive && pickDepthToleranceMm > 0.0 &&
                qint64(image.width()) * qint64(image.height()) <= qint64(maxPickPixels) &&
                cache->ids.size() == cache->points.size()) {
                pickFrame = std::make_shared<PickFrame>();
                pickFrame->width = image.width();
                pickFrame->height = image.height();
                pickFrame->cloud = cloud;
                pickFrame->ids.assign(size_t(image.width()) * size_t(image.height()), 0xFFFFFFFFu);
                pickFrame->depth.assign(size_t(image.width()) * size_t(image.height()),
                                        -std::numeric_limits<float>::infinity());
            }
            for (int i = 0; i < count; ++i) {
                if ((i & 1023) == 0) checkCancelled();
                const size_t sourceIndex = size_t(qint64(i) * qint64(cache->points.size()) / count);
                const auto &p = projected[size_t(i)];
                const double screenX=image.width()*(0.5+panX)+p[0]*scale,screenY=image.height()*(0.5+panY)-p[1]*scale;
                if(screenX<0||screenX>=image.width()||screenY<0||screenY>=image.height())continue;
                const int x=int(screenX),y=int(screenY);
                const int depth = qBound(0, int((p[2] - minZ) / zRange * 255), 255);
                const QRgb color = palette[size_t(depth)];
                const int left = qMax(0, x - offset), right = qMin(image.width(), x - offset + pixels);
                for (int row = qMax(0, y - offset); row < qMin(image.height(), y - offset + pixels); ++row) {
                    auto *line = reinterpret_cast<QRgb *>(image.scanLine(row));
                    std::fill(line + left, line + right, color);
                    if (pickFrame) {
                        const quint32 pointId = quint32(cache->ids[sourceIndex]) & 0x7FFFFFFFu;
                        for (int column = left; column < right; ++column) {
                            const size_t cell = size_t(row) * size_t(image.width()) + size_t(column);
                            quint32 &slot = pickFrame->ids[cell];
                            const double nearDepth = pickFrame->depth[cell];
                            if (slot == 0xFFFFFFFFu) {
                                slot = pointId;
                                pickFrame->depth[cell] = float(p[2]);
                            } else if (p[2] > nearDepth + pickDepthToleranceMm) {
                                slot = pointId | 0x80000000u;
                                pickFrame->depth[cell] = float(p[2]);
                            } else if (p[2] > nearDepth) {
                                pickFrame->depth[cell] = float(p[2]);
                                if ((slot & 0x80000000u) == 0) slot = pointId;
                            } else if (nearDepth - p[2] > pickDepthToleranceMm) {
                                slot |= 0x80000000u;
                            }
                        }
                    }
                }
            }
            result->pickFrame = std::move(pickFrame);
            // 图层采用同一 source 坐标投影，显示参数不参与计算版本。
            const auto screen=[&](double x,double y,double z){x-=cache->center[0];y-=cache->center[1];z-=cache->center[2];const double rx=cy*x+sy*z,rz=-sy*x+cy*z;return QPointF(image.width()*(0.5+panX)+rx*scale,image.height()*(0.5+panY)-(cp*y-sp*rz)*scale);};
            {
                QPainter painter(&image);
                if(compare){painter.setPen(QColor(130,145,155,110));const size_t stride=std::max<size_t>(1,(compare->xyz.size()/3+drawLimit-1)/drawLimit);for(size_t i=0;i<compare->xyz.size()/3;i+=stride){if((i&1023)==0)checkCancelled();const auto *p=compare->xyz.data()+i*3;if(std::isfinite(p[0])&&std::isfinite(p[1])&&std::isfinite(p[2]))painter.drawPoint(screen(p[0],p[1],p[2]));}}
                if(overlay)for(size_t i=0;i<overlay->size();++i){if((i&255)==0)checkCancelled();const auto &l=overlay->at(i);painter.setPen(QColor::fromRgbF(qBound(0.0,l[6],1.0),qBound(0.0,l[7],1.0),qBound(0.0,l[8],1.0)));painter.drawLine(screen(l[0],l[1],l[2]),screen(l[3],l[4],l[5]));}
            }
            checkCancelled();
            QByteArray png; QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly);
            if (!image.save(&buffer, "PNG")) throw std::runtime_error("image encoding failed");
            checkCancelled();
            result->frameSource = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
            result->drawnPoints = count;
        } catch (...) {
            if (!cancel->load()) result->error = QStringLiteral("点云预览生成失败，请检查点云或显示资源");
        }
        result->renderMs = elapsed.nsecsElapsed() / 1000000.0;
        return result;
    }

} // namespace sanding_ui
