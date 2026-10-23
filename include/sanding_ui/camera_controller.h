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
        /** @brief 恢复点云默认视角 */
        void resetPointCloudView();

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

        void loadDeviceConfig();
        /** @brief 读取指定厂商的配置段并刷新后端配置 */
        void loadVendorSection(const QString &vendor);
        /** @brief 依据厂商标识重建后端，成功返回 true */
        bool buildBackend(const QString &vendor);
        void applyConnectResult(const ConnectResult &r);
        void applyCaptureResult(const CaptureResult &r);
        void applyLoadResult(const LoadResult &r);
        void applySaveResult(const SaveResult &r, const QString &path);
        void renderPointCloudPreview();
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
        qreal m_pointCloudPointSize = 2.0;
        QString m_deviceName;
        QString m_pendingLoadName;     ///< 加载点云时待显示的文件名
        QString m_pendingSavePath;    ///< 保存点云时待发射的目标路径
        QVariantMap m_vendorConfig;   ///< 厂商相关配置（heartbeat/log/exposure_mode 等）

        std::unique_ptr<ICameraBackend> m_backend;
        BackendPointCloud m_lastPointCloud;   ///< 最近一次采集/加载的点云（用于预览与保存）
        QTimer m_captureTimer;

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
