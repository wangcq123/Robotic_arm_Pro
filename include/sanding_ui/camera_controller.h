#ifndef CAMERA_CONTROLLER_H
#define CAMERA_CONTROLLER_H

/**
 * @file camera_controller.h
 * @brief 相机控制器 — 3D相机连接、点云采集、曝光控制
 *
 * 对 QML 暴露厂商无关的接口。具体相机厂商（RVC / ALSON）由
 * device.yaml 的 camera.vendor 选择，通过 ICameraBackend 后端实现。
 */
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QTimer>
#include <QFutureWatcher>
#include <QElapsedTimer>
#include <QThreadPool>
#include <QSize>
#include <atomic>
#include <array>
#include <memory>
#include <functional>
#include "sanding_ui/camera_backend.h"

namespace sanding_ui
{

    /**
     * @brief 相机控制器类
     *
     * 管理与 3D 结构光相机的连接和点云采集，包括：
     * - 相机连接/断开
     * - 单帧触发采集和连续采集
     * - 曝光时间和增益调节
     * - 离线点云文件加载和保存
     */
    class CameraController : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(bool busy READ busy NOTIFY cameraStateChanged)
        Q_PROPERTY(bool parametersApplied READ parametersApplied NOTIFY cameraStateChanged)
        Q_PROPERTY(QString cameraState READ cameraState NOTIFY cameraStateChanged)
        Q_PROPERTY(bool connected READ isConnected NOTIFY connectedChanged)
        Q_PROPERTY(QString ipAddress READ ipAddress WRITE setIpAddress NOTIFY ipAddressChanged)
        Q_PROPERTY(int exposureTime READ exposureTime WRITE setExposureTime NOTIFY exposureTimeChanged)
        Q_PROPERTY(double gain READ gain WRITE setGain NOTIFY gainChanged)
        Q_PROPERTY(int pointCloudCount READ pointCloudCount NOTIFY pointCloudCountChanged)
        Q_PROPERTY(QString lastCaptureTime READ lastCaptureTime NOTIFY lastCaptureTimeChanged)
        Q_PROPERTY(QString frameSource READ frameSource NOTIFY frameSourceChanged)
        Q_PROPERTY(bool pointCloudView READ isPointCloudView NOTIFY pointCloudViewChanged)
        Q_PROPERTY(QString deviceName READ deviceName NOTIFY deviceNameChanged)
        Q_PROPERTY(QString vendor READ vendor WRITE setVendor NOTIFY vendorChanged)
        Q_PROPERTY(qreal pointCloudPointSize READ pointCloudPointSize WRITE setPointCloudPointSize NOTIFY pointCloudPointSizeChanged)
        Q_PROPERTY(QString pointCloudSource READ pointCloudSource NOTIFY pointCloudChanged)
        Q_PROPERTY(QString pointCloudUnit READ pointCloudUnit NOTIFY pointCloudChanged)
        Q_PROPERTY(QString offlineUnit READ offlineUnit WRITE setOfflineUnit NOTIFY offlineUnitChanged)
        Q_PROPERTY(bool pointCloudPreviewBusy READ pointCloudPreviewBusy NOTIFY pointCloudPreviewChanged)
        Q_PROPERTY(QVariantMap pointCloudPreviewStatistics READ pointCloudPreviewStatistics NOTIFY pointCloudPreviewChanged)
        Q_PROPERTY(quint64 pointCloudFrameId READ pointCloudFrameId NOTIFY pointCloudPickFrameChanged)
        Q_PROPERTY(bool pointCloudPickBusy READ pointCloudPickBusy NOTIFY pointCloudPickFrameChanged)
        Q_PROPERTY(QString pointCloudLayer READ pointCloudLayer NOTIFY pointCloudPickFrameChanged)
        Q_PROPERTY(bool pointCloudSelectionBusy READ pointCloudSelectionBusy NOTIFY pointCloudPickFrameChanged)

    public:
        using BackendFactory = std::function<std::unique_ptr<ICameraBackend>(const QString &)>;
        explicit CameraController(QObject *parent = nullptr);
        // 可注入无硬件后端，用于验证阻塞、失败与生命周期。
        CameraController(BackendFactory factory, QStringList vendors, QObject *parent = nullptr);
        bool busy() const { return m_busy; }
        bool parametersApplied() const { return m_parametersApplied; }
        ~CameraController() override;

        /** @brief 获取相机状态 */
        QString cameraState() const;
        /** @brief 查询相机是否已连接 */
        bool isConnected() const;
        /** @brief 获取相机IP地址 */
        QString ipAddress() const;
        /** @brief 获取曝光时间(us) */
        int exposureTime() const;
        /** @brief 获取增益值 */
        double gain() const;
        /** @brief 获取点云点数 */
        int pointCloudCount() const;
        /** @brief 获取上次采集时间 */
        QString lastCaptureTime() const;
        /** @brief 获取用于QML显示的真实相机图像 */
        QString frameSource() const;
        /** @brief 当前是否正在显示可旋转的点云预览 */
        bool isPointCloudView() const;
        /** @brief 获取SDK发现的设备名称 */
        QString deviceName() const;
        /** @brief 当前相机厂商标识："rvc" / "alson" */
        QString vendor() const;
        /** @brief 点云预览点大小（像素，来自 ui.yaml） */
        qreal pointCloudPointSize() const { return m_pointCloudPointSize; }
        /** @brief 当前编译可用的相机厂商标识列表 */
        Q_INVOKABLE QStringList availableVendors() const;
        /** @brief 厂商标识对应的显示名称 */
        Q_INVOKABLE QString vendorName(const QString &vendor) const;
        std::shared_ptr<const BackendPointCloud> pointCloudSnapshot() const { return m_cloudSnapshot; }
        /** @brief 返回指定渲染帧对应的预览点云；帧已失效时为空。 */
        std::shared_ptr<const BackendPointCloud> pointCloudForFrame(quint64 frameId) const;
        quint64 pointCloudRevision() const { return m_cloudRevision; }
        QString pointCloudSource() const { return m_cloudSource; }
        QString pointCloudTimestamp() const { return m_cloudTimestamp; }
        QString pointCloudUnit() const { return m_cloudUnit; }
        QString offlineUnit() const { return m_offlineUnit; }
        void setOfflineUnit(const QString &unit);
        void setInspectionPreview(const QString &mode, std::shared_ptr<const BackendPointCloud> raw,
                                  std::shared_ptr<const BackendPointCloud> processed);
        void setPointCloudOverlay(std::vector<std::array<double, 6>> lines);
        /** @brief 分色叠加线：每条为 x1,y1,z1,x2,y2,z2,r,g,b（0..1），用于路径分型/法向/问题显示。 */
        void setPointCloudColoredOverlay(std::vector<std::array<double, 9>> lines);
        Q_INVOKABLE void setPointCloudViewport(int width, int height);
        Q_INVOKABLE void selectPointCloudRoi(double x1, double y1, double x2, double y2);
        /** @brief 在最近发布的渲染帧上拾取可见点；坐标为该帧图像内容矩形内的归一化值。 */
        Q_INVOKABLE quint64 pickPointCloud(double u, double v, quint64 frameId);
        /** @brief 选取矩形内可见前层点；返回请求号，结果经 visiblePointsSelected 回主线程。 */
        Q_INVOKABLE quint64 selectVisiblePoints(double u1, double v1, double u2, double v2, quint64 frameId);
        /** @brief 选取多边形内可见前层点；polygon 为 [u1,v1,u2,v2,...] 归一化顶点。 */
        Q_INVOKABLE quint64 selectVisiblePointsPolygon(const QVariantList &polygon, quint64 frameId);
        Q_INVOKABLE void panPointCloud(double dx, double dy);
        Q_INVOKABLE void setPointCloudView(const QString &view);
        void setPreviewPointCloud(std::shared_ptr<const BackendPointCloud> cloud, const QString &layer = QString());
        Q_INVOKABLE void showRawPointCloud();
        bool pointCloudPreviewBusy() const;
        QVariantMap pointCloudPreviewStatistics() const;
        quint64 pointCloudFrameId() const { return m_pointCloudFrameId; }
        bool pointCloudPickBusy() const { return m_pickBusy; }
        QString pointCloudLayer() const { return m_previewLayer; }
        bool pointCloudSelectionBusy() const { return m_regionBusy; }

        /** @brief 设置曝光时间 */
        void setExposureTime(int us);
        /** @brief 设置增益值 */
        void setGain(double g);
        /** @brief 设置相机IP地址 */
        void setIpAddress(const QString &ip);
        /** @brief 切换相机品牌：断开当前相机并重建后端，选择持久化到 QSettings */
        void setVendor(const QString &vendor);
        /** @brief 设置点云预览点大小（1-6 像素），非法值拒绝 */
        void setPointCloudPointSize(qreal size);

    public slots:
        /** @brief 连接相机设备 */
        void connectCamera();
        /** @brief 断开相机设备 */
        void disconnectCamera();
        /** @brief 触发单帧采集，更新时间戳和点数 */
        void triggerCapture();
        /** @brief 切换至连续采集模式 */
        void startContinuousCapture();
        /** @brief 停止连续采集 */
        void stopContinuousCapture();
        /** @brief 从PCD/PLY文件加载点云 */
        void loadPointCloud(const QString &filePath);
        /** @brief 保存点云到文件 */
        void savePointCloud(const QString &filePath);
        /** @brief 按给定增量旋转当前点云预览（角度制） */
        void rotatePointCloud(double yawDelta, double pitchDelta);
        /** @brief 按滚轮增量有界缩放当前点云预览，仅改变显示投影 */
        void zoomPointCloud(double wheelDelta);
        /** @brief 恢复点云默认视角与倍率 */
        void resetPointCloudView();
        /** @brief 交互期间使用轻量预览，结束后恢复较细预览；不修改点云。 */
        void beginPointCloudInteraction();
        void endPointCloudInteraction();

    signals:
        void cameraStateChanged();
        void connectedChanged();
        void ipAddressChanged();
        void exposureTimeChanged();
        void gainChanged();
        void pointCloudCountChanged();
        void lastCaptureTimeChanged();
        void captureCompleted();
        void frameSourceChanged();
        void pointCloudViewChanged();
        void deviceNameChanged();
        void vendorChanged();
        void pointCloudPointSizeChanged();
        void pointCloudSaved(const QString &filePath);
        void cameraError(const QString &code, const QString &message);
        void pointCloudChanged();
        void offlineUnitChanged();
        void pointCloudPreviewChanged();
        void pointCloudPreviewError(const QString &message);
        void pointCloudRoiSelected(const QVariantMap &bounds);
        void pointPicked(const QVariantMap &result);
        void pointPickRejected(const QString &code, const QString &message);
        void visiblePointsSelected(const QVariantMap &result);
        void visiblePointsSelectionRejected(const QString &code, const QString &message);
        void pointCloudPickFrameChanged();

    private:
        enum class Operation { Connect, Capture, Load, Save, Disconnect };
        struct OperationResult {
            bool ok = false;
            QString error;
            QString deviceName;
            BackendImage image;
            BackendPointCloud cloud;
        };
        using ConnectResult = OperationResult;
        using CaptureResult = OperationResult;
        using LoadResult = OperationResult;
        using SaveResult = OperationResult;
        bool requireIdle();
        void runOperation(Operation operation, const QString &state,
                          std::function<OperationResult()> work);
        void finishOperation();
        void beginDisconnect();
        void clearCloud();
        void publishCloud(const BackendPointCloud &cloud, const QString &source);

        void loadDeviceConfig();
        /** @brief 读取指定厂商的配置段并刷新后端配置 */
        void loadVendorSection(const QString &vendor);
        /** @brief 依据厂商标识重建后端，成功返回 true */
        bool buildBackend(const QString &vendor);
        void applyConnectResult(const ConnectResult &r);
        void applyCaptureResult(const CaptureResult &r);
        void applyLoadResult(const LoadResult &r);
        void applySaveResult(const SaveResult &r, const QString &path);
        struct PreviewData;
        struct PickFrame;
        struct PreviewResult {
            std::shared_ptr<const PreviewData> cache;
            std::shared_ptr<PickFrame> pickFrame;
            QString frameSource;
            QString error;
            quint64 epoch = 0;
            double yaw = 0, pitch = 0, zoom = 1.0, renderMs = 0;
            int drawnPoints = 0;
            bool interactive = false;
        };
        static std::shared_ptr<PreviewResult> buildPointCloudPreview(
            std::shared_ptr<const BackendPointCloud> cloud,
            std::shared_ptr<const PreviewData> cache, int cacheLimit, int drawLimit,
            double yaw, double pitch, double zoom, qreal pointSize, bool interactive,
            quint64 epoch, const std::shared_ptr<std::atomic_bool> &cancel,
            std::shared_ptr<const BackendPointCloud> fit, std::shared_ptr<const BackendPointCloud> compare,
            std::shared_ptr<const std::vector<std::array<double, 9>>> overlay, double panX, double panY, QSize viewport,
            double pickDepthToleranceMm, int maxPickPixels);
        void loadPointCloudPreviewConfiguration();
        void renderPointCloudPreview();
        void startPointCloudPreview();
        void finishPointCloudPreview();
        void finishPointCloudPick();
        void finishVisiblePointsSelection();
        static QVariantMap collectVisibleSelection(
            const std::shared_ptr<PickFrame> &frame, quint64 requestId,
            int x0, int x1, int y0, int y1, int maxPoints,
            const std::function<bool(int, int)> &inside);
        void invalidatePointCloudPreview(bool resetInteraction = false);
        void setFrameSourceFromImage(const BackendImage &img);

        QString m_cameraState = "IDLE";
        bool m_connected = false;
        QString m_vendor = "rvc";
        QString m_ipAddress = "192.168.11.10";
        int m_port = 0;
        int m_exposureTime = 20000;
        double m_gain = 1.0;
        int m_pointCloudCount = 0;
        QString m_lastCaptureTime;
        QString m_frameSource;
        bool m_pointCloudView = false;
        double m_pointCloudYaw = 0.0;
        double m_pointCloudPitch = 0.0;
        QSize m_previewViewport{960,720};
        QFutureWatcher<QVariantMap> m_roiWatcher;
        quint64 m_roiRevision = 0;
        bool m_roiRunning = false;
        double m_pointCloudZoom = 1.0, m_pointCloudPanX = 0, m_pointCloudPanY = 0;
        std::shared_ptr<const BackendPointCloud> m_compareCloud;
        std::shared_ptr<const std::vector<std::array<double, 9>>> m_overlay;
        qreal m_pointCloudPointSize = 2.0;
        QString m_deviceName;
        QString m_pendingLoadName;     ///< 加载点云时待显示的文件名
        QString m_pendingSavePath;    ///< 保存点云时待发射的目标路径
        QVariantMap m_vendorConfig;   ///< 厂商相关配置（heartbeat/log/exposure_mode 等）

        std::unique_ptr<ICameraBackend> m_backend;
        std::shared_ptr<const BackendPointCloud> m_cloudSnapshot;
        std::shared_ptr<const BackendPointCloud> m_previewCloud;
        quint64 m_cloudRevision = 0;
        quint64 m_pointCloudFrameId = 0;
        std::shared_ptr<PickFrame> m_pickFrame;
        QFutureWatcher<QVariantMap> m_pickWatcher;
        quint64 m_pickRequestId = 0;
        bool m_pickBusy = false;
        QFutureWatcher<QVariantMap> m_regionWatcher;
        quint64 m_regionRequestId = 0;
        bool m_regionBusy = false;
        double m_pickDepthToleranceMm = 2.0;
        int m_pickMaxPixels = 4000000;
        int m_selectionMaxPoints = 200000;
        QString m_cloudSource;
        QString m_previewLayer = QStringLiteral("raw");
        QString m_offlineUnit = "mm", m_cloudUnit = "mm", m_cloudTimestamp;
        int m_maxCloudPoints = 2000000;
        qint64 m_maxCloudFileBytes = 256LL * 1024 * 1024;
        QTimer m_captureTimer;
        QTimer m_previewTimer;
        QElapsedTimer m_previewClock;
        QThreadPool m_previewPool;
        QFutureWatcher<std::shared_ptr<PreviewResult>> m_previewWatcher;
        std::shared_ptr<const PreviewData> m_previewCache;
        std::shared_ptr<std::atomic_bool> m_previewCancel;
        quint64 m_previewEpoch = 0, m_previewJobs = 0, m_previewFrames = 0;
        qint64 m_lastPreviewStartMs = -1000000;
        int m_previewFps = 30, m_previewMaxPoints = 500000, m_dragMaxPoints = 50000;
        int m_renderedPreviewPoints = 0;
        double m_previewRenderMs = 0, m_renderedYaw = 0, m_renderedPitch = 0, m_renderedZoom = 1.0;
        bool m_previewRunning = false, m_previewPending = false;
        bool m_previewInteractive = false;

        BackendFactory m_backendFactory;
        QStringList m_availableVendors;
        QFutureWatcher<OperationResult> m_operationWatcher;
        Operation m_operation = Operation::Disconnect;
        bool m_busy = false;
        bool m_disconnectRequested = false;
        bool m_parametersApplied = false;
        QString m_pendingVendor;
    };

} // namespace sanding_ui

#endif // CAMERA_CONTROLLER_H
