/**
 * @file camera_controller.cpp
 * @brief 相机控制器 — 采集、曝光控制实现
 */
#include "sanding_ui/camera_controller.h"
#include <QDateTime>
#include <QCoreApplication>
#include <QBuffer>
#include <QImage>
#include <QTimer>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QUrl>
#include <RVC/RVC.h>
#include <cmath>
#include <limits>

namespace sanding_ui
{

    static QString rvcErrorText(const QString &prefix)
    {
        return prefix + QString("（RVC错误码 %1：%2）")
                            .arg(RVC::GetLastError())
                            .arg(QString::fromLocal8Bit(RVC::GetLastErrorMessage()));
    }

    struct CameraController::CameraBackend
    {
        bool initialized = false;
        bool useX2 = false;
        RVC::Device device;
        RVC::X1 x1;
        RVC::X2 x2;
        RVC::CameraID imageCameraId = RVC::CameraID_Left;
        RVC::PointMap lastPointMap;
        QTimer captureTimer;
        QFutureWatcher<void> connectWatcher;
    };

    CameraController::CameraController(QObject *parent)
        : QObject(parent), m_backend(std::make_unique<CameraBackend>())
    {
        m_backend->captureTimer.setInterval(500);
        connect(&m_backend->captureTimer, &QTimer::timeout,
                this, &CameraController::triggerCapture);
    }

    CameraController::~CameraController()
    {
        if (m_backend->connectWatcher.isRunning())
            m_backend->connectWatcher.waitForFinished();
        disconnectCamera();
        if (m_backend->lastPointMap.IsValid())
            RVC::PointMap::Destroy(m_backend->lastPointMap);
        if (m_backend->initialized)
        {
            RVC::SystemShutdown();
            m_backend->initialized = false;
        }
    }

    /** @brief 获取相机状态 */
    QString CameraController::cameraState() const { return m_cameraState; }
    /** @brief 查询相机是否已连接 */
    bool CameraController::isConnected() const { return m_connected; }
    /** @brief 获取相机IP地址 */
    QString CameraController::ipAddress() const { return m_ipAddress; }
    /** @brief 获取曝光时间(us) */
    int CameraController::exposureTime() const { return m_exposureTime; }
    /** @brief 获取增益值 */
    double CameraController::gain() const { return m_gain; }
    /** @brief 获取点云点数 */
    int CameraController::pointCloudCount() const { return m_pointCloudCount; }
    /** @brief 获取上次采集时间 */
    QString CameraController::lastCaptureTime() const { return m_lastCaptureTime; }
    /** @brief 获取真实相机图像数据URL */
    QString CameraController::frameSource() const { return m_frameSource; }
    bool CameraController::isPointCloudView() const { return m_pointCloudView; }
    /** @brief 获取相机设备名称 */
    QString CameraController::deviceName() const { return m_deviceName; }

    /** @brief 设置曝光时间 */
    void CameraController::setExposureTime(int us)
    {
        if (m_exposureTime != us)
        {
            m_exposureTime = us;
            emit exposureTimeChanged();
        }
    }
    /** @brief 设置增益值 */
    void CameraController::setGain(double g)
    {
        if (m_gain != g)
        {
            m_gain = g;
            emit gainChanged();
        }
    }
    /** @brief 设置相机IP地址 */
    void CameraController::setIpAddress(const QString &ip)
    {
        const QString normalized = ip.trimmed();
        if (!normalized.isEmpty() && m_ipAddress != normalized)
        {
            m_ipAddress = normalized;
            emit ipAddressChanged();
        }
    }

    /** @brief 连接相机设备 */
    void CameraController::connectCamera()
    {
        if (m_connected || m_backend->connectWatcher.isRunning())
            return;

        m_cameraState = "CONNECTING";
        emit cameraStateChanged();

        m_backend->connectWatcher.setFuture(
            QtConcurrent::run(this, &CameraController::connectCameraBlocking));
    }

    void CameraController::connectCameraBlocking()
    {

        if (!m_backend->initialized)
        {
            m_backend->initialized = RVC::SystemInit();
            if (!m_backend->initialized)
            {
                m_cameraState = "ERROR";
                emit cameraStateChanged();
                emit cameraError("RVC_INIT_FAILED", rvcErrorText("RVC SDK 初始化失败"));
                return;
            }
        }

        RVC::Device devices[16];
        size_t deviceCount = 0;
        RVC::SystemListDevices(devices, 16, &deviceCount, RVC::SystemListDeviceType::GigE);
        if (deviceCount == 0)
        {
            m_cameraState = "ERROR";
            emit cameraStateChanged();
            emit cameraError("CAMERA_NOT_FOUND", "RVC SDK 未发现 GigE 相机，请检查网卡地址和相机供电");
            return;
        }

        int selected = -1;
        for (size_t i = 0; i < deviceCount; ++i)
        {
            RVC::NetworkType networkType;
            char ip[64] = {};
            char mask[64] = {};
            char gateway[64] = {};
            int status = 0;
            if (devices[i].GetNetworkConfig(RVC::NetworkDevice_LightMachine,
                                            &networkType, ip, mask, gateway, &status) == 0 &&
                QString::fromLatin1(ip) == m_ipAddress)
            {
                selected = static_cast<int>(i);
                break;
            }
        }
        if (selected < 0 && deviceCount == 1)
            selected = 0;
        if (selected < 0)
        {
            m_cameraState = "ERROR";
            emit cameraStateChanged();
            emit cameraError("CAMERA_IP_NOT_FOUND", "未找到 IP 为 " + m_ipAddress + " 的如本相机");
            return;
        }

        m_backend->device = devices[selected];
        RVC::DeviceInfo info{};
        if (!m_backend->device.GetDeviceInfo(&info))
        {
            m_cameraState = "ERROR";
            emit cameraStateChanged();
            emit cameraError("DEVICE_INFO_FAILED", "无法读取如本相机设备信息");
            return;
        }
        if (!m_backend->device.IsFirmwareMatch())
        {
            m_cameraState = "ERROR";
            emit cameraStateChanged();
            emit cameraError("FIRMWARE_MISMATCH", "相机固件与当前 RVC SDK 不匹配，请使用 RVCManager 升级");
            return;
        }

        m_deviceName = QString::fromLocal8Bit(info.name) + "  SN:" + QString::fromLatin1(info.sn);
        emit deviceNameChanged();
        m_backend->useX2 = info.support_x2;
        m_backend->imageCameraId = info.support_extra ? RVC::CameraID_Extra
                                                      : RVC::CameraID_Left;
        if (m_backend->useX2)
        {
            m_backend->x2 = RVC::X2::Create(m_backend->device);
            m_backend->x2.Open();
            m_connected = m_backend->x2.IsOpen();
        }
        else if (info.support_x1)
        {
            m_backend->x1 = RVC::X1::Create(m_backend->device, RVC::CameraID_Left);
            m_backend->x1.Open();
            m_connected = m_backend->x1.IsOpen();
        }

        if (!m_connected)
        {
            m_cameraState = "ERROR";
            emit cameraStateChanged();
            emit cameraError("CAMERA_OPEN_FAILED", rvcErrorText("相机打开失败，若 RVCManager 正在运行请先关闭"));
            return;
        }

        m_cameraState = "IDLE";
        emit connectedChanged();
        emit cameraStateChanged();
    }

    /** @brief 断开相机设备 */
    void CameraController::disconnectCamera()
    {
        if (m_backend && m_backend->connectWatcher.isRunning())
            return;
        if (m_backend)
        {
            m_backend->captureTimer.stop();
            if (m_backend->useX2 && m_backend->x2.IsValid())
            {
                if (m_backend->x2.IsOpen())
                    m_backend->x2.Close();
                RVC::X2::Destroy(m_backend->x2);
            }
            else if (m_backend->x1.IsValid())
            {
                if (m_backend->x1.IsOpen())
                    m_backend->x1.Close();
                RVC::X1::Destroy(m_backend->x1);
            }
        }
        m_connected = false;
        m_cameraState = "IDLE";
        emit connectedChanged();
        emit cameraStateChanged();
    }

    /** @brief 触发单帧点云采集，更新采集时间和点云计数 */
    /** @brief 触发单帧采集，更新时间戳和点数 */
    void CameraController::triggerCapture()
    {
        if (!m_connected)
            return;
        m_cameraState = "CAPTURING";
        emit cameraStateChanged();

        const bool captured = m_backend->useX2 ? m_backend->x2.Capture()
                                               : m_backend->x1.Capture();
        if (!captured)
        {
            m_backend->captureTimer.stop();
            m_cameraState = "ERROR";
            emit cameraStateChanged();
            emit cameraError("CAPTURE_FAILED", rvcErrorText("真实图像和点云采集失败"));
            return;
        }

        RVC::Image image;
        RVC::PointMap pointMap;
        if (m_backend->useX2)
        {
            image = m_backend->x2.GetImage(m_backend->imageCameraId);
            pointMap = m_backend->x2.GetPointMap();
        }
        else
        {
            image = m_backend->x1.GetImage();
            pointMap = m_backend->x1.GetPointMap();
        }

        if (image.IsValid())
        {
            const RVC::Size size = image.GetSize();
            QImage frame;
            if (image.GetType() == RVC::ImageType::Mono8)
            {
                frame = QImage(image.GetDataConstPtr(), size.width, size.height,
                               size.width, QImage::Format_Grayscale8)
                            .copy();
            }
            else
            {
                frame = QImage(image.GetDataConstPtr(), size.width, size.height,
                               size.width * 3, QImage::Format_RGB888)
                            .copy();
                if (image.GetType() == RVC::ImageType::BGR8)
                    frame = frame.rgbSwapped();
            }
            QByteArray png;
            QBuffer buffer(&png);
            buffer.open(QIODevice::WriteOnly);
            frame.save(&buffer, "PNG");
            m_frameSource = "data:image/png;base64," + QString::fromLatin1(png.toBase64());
            if (m_pointCloudView)
            {
                m_pointCloudView = false;
                emit pointCloudViewChanged();
            }
            emit frameSourceChanged();
        }

        int validPoints = 0;
        if (pointMap.IsValid())
        {
            const RVC::Size size = pointMap.GetSize();
            const double *points = pointMap.GetPointDataConstPtr();
            const int total = size.width * size.height;
            for (int i = 0; i < total; ++i)
            {
                const double z = points[i * 3 + 2];
                if (std::isfinite(z) && std::abs(z) > 1e-9)
                    ++validPoints;
            }
            if (m_backend->lastPointMap.IsValid())
                RVC::PointMap::Destroy(m_backend->lastPointMap);
            m_backend->lastPointMap = pointMap.Clone();
        }
        m_lastCaptureTime = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss");
        m_pointCloudCount = validPoints;
        m_cameraState = m_backend->captureTimer.isActive() ? "CONTINUOUS" : "IDLE";
        emit lastCaptureTimeChanged();
        emit pointCloudCountChanged();
        emit cameraStateChanged();
        emit captureCompleted();
    }

    /** @brief 切换至连续采集模式 */
    void CameraController::startContinuousCapture()
    {
        if (!m_connected)
            return;
        m_backend->captureTimer.start();
        m_cameraState = "CONTINUOUS";
        emit cameraStateChanged();
    }
    /** @brief 停止连续采集 */
    void CameraController::stopContinuousCapture()
    {
        m_backend->captureTimer.stop();
        m_cameraState = "IDLE";
        emit cameraStateChanged();
    }
    /** @brief 从PCD/PLY文件加载点云 */
    void CameraController::loadPointCloud(const QString &filePath)
    {
        if (m_backend->connectWatcher.isRunning())
        {
            emit cameraError("CAMERA_BUSY", "相机正在连接，请连接完成后再加载点云");
            return;
        }
        if (!m_backend->initialized)
        {
            m_backend->initialized = RVC::SystemInit();
            if (!m_backend->initialized)
            {
                emit cameraError("RVC_INIT_FAILED", rvcErrorText("加载点云前初始化 RVC SDK 失败"));
                return;
            }
        }

        QString localPath = QUrl(filePath).isLocalFile() ? QUrl(filePath).toLocalFile() : filePath;
        localPath = QFileInfo(localPath).absoluteFilePath();
        if (!QFileInfo::exists(localPath))
        {
            emit cameraError("POINT_CLOUD_NOT_FOUND", "点云文件不存在：" + localPath);
            return;
        }

        const QString suffix = QFileInfo(localPath).suffix().toLower();
        if (suffix != "ply")
        {
            emit cameraError("POINT_CLOUD_FORMAT", "当前支持加载如本相机导出的 PLY 点云文件");
            return;
        }

        QFile file(localPath);
        if (!file.open(QIODevice::ReadOnly))
        {
            emit cameraError("POINT_CLOUD_LOAD_FAILED", "无法读取点云文件：" + localPath);
            return;
        }
        int vertexCount = 0;
        while (!file.atEnd())
        {
            const QByteArray line = file.readLine().trimmed();
            if (line.startsWith("element vertex "))
                vertexCount = line.mid(15).toInt();
            if (line == "end_header")
                break;
        }
        file.close();
        if (vertexCount <= 0)
        {
            emit cameraError("POINT_CLOUD_HEADER", "PLY 文件缺少有效的顶点数量");
            return;
        }

        RVC::PointMap pointMap = RVC::PointMap::CreateFromFile(
            localPath.toLocal8Bit().constData(), RVC::Size(vertexCount, 1),
            RVC::PointMapUnit::Millimeter);
        if (!pointMap.IsValid())
        {
            emit cameraError("POINT_CLOUD_LOAD_FAILED", "RVC SDK 无法解析该 PLY 点云文件");
            return;
        }
        const double *points = pointMap.GetPointDataConstPtr();
        double minX = std::numeric_limits<double>::max();
        double maxX = std::numeric_limits<double>::lowest();
        double minY = std::numeric_limits<double>::max();
        double maxY = std::numeric_limits<double>::lowest();
        double minZ = std::numeric_limits<double>::max();
        double maxZ = std::numeric_limits<double>::lowest();
        int valid = 0;
        for (int i = 0; i < vertexCount; ++i)
        {
            const double x = points[i * 3];
            const double y = points[i * 3 + 1];
            const double z = points[i * 3 + 2];
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
                continue;
            minX = std::min(minX, x);
            maxX = std::max(maxX, x);
            minY = std::min(minY, y);
            maxY = std::max(maxY, y);
            minZ = std::min(minZ, z);
            maxZ = std::max(maxZ, z);
            ++valid;
        }
        if (valid == 0)
        {
            emit cameraError("POINT_CLOUD_EMPTY", "点云文件中没有有效 XYZ 数据");
            return;
        }

        if (m_backend->lastPointMap.IsValid())
            RVC::PointMap::Destroy(m_backend->lastPointMap);
        m_backend->lastPointMap = pointMap;
        m_pointCloudYaw = 0.0;
        m_pointCloudPitch = 0.0;
        if (!m_pointCloudView)
        {
            m_pointCloudView = true;
            emit pointCloudViewChanged();
        }
        renderPointCloudPreview();
        m_pointCloudCount = valid;
        m_lastCaptureTime = "文件：" + QFileInfo(localPath).fileName();
        emit pointCloudCountChanged();
        emit lastCaptureTimeChanged();
        emit captureCompleted();
    }

    void CameraController::rotatePointCloud(double yawDelta, double pitchDelta)
    {
        if (!m_pointCloudView || !m_backend->lastPointMap.IsValid())
            return;
        m_pointCloudYaw += yawDelta;
        m_pointCloudPitch = qBound(-89.0, m_pointCloudPitch + pitchDelta, 89.0);
        renderPointCloudPreview();
    }

    void CameraController::resetPointCloudView()
    {
        if (!m_pointCloudView || !m_backend->lastPointMap.IsValid())
            return;
        m_pointCloudYaw = 0.0;
        m_pointCloudPitch = 0.0;
        renderPointCloudPreview();
    }

    void CameraController::renderPointCloudPreview()
    {
        if (!m_backend->lastPointMap.IsValid())
            return;

        const RVC::Size size = m_backend->lastPointMap.GetSize();
        const int total = size.width * size.height;
        const double *points = m_backend->lastPointMap.GetPointDataConstPtr();
        const int stride = std::max(1, total / 500000);
        const double yaw = m_pointCloudYaw * M_PI / 180.0;
        const double pitch = m_pointCloudPitch * M_PI / 180.0;
        const double cy = std::cos(yaw), sy = std::sin(yaw);
        const double cp = std::cos(pitch), sp = std::sin(pitch);

        double centerX = 0.0, centerY = 0.0, centerZ = 0.0;
        int valid = 0;
        for (int i = 0; i < total; i += stride)
        {
            const double x = points[i * 3], y = points[i * 3 + 1], z = points[i * 3 + 2];
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
                continue;
            centerX += x;
            centerY += y;
            centerZ += z;
            ++valid;
        }
        if (valid == 0)
            return;
        centerX /= valid;
        centerY /= valid;
        centerZ /= valid;

        double minX = std::numeric_limits<double>::max(), maxX = std::numeric_limits<double>::lowest();
        double minY = std::numeric_limits<double>::max(), maxY = std::numeric_limits<double>::lowest();
        double minZ = std::numeric_limits<double>::max(), maxZ = std::numeric_limits<double>::lowest();
        auto rotated = [&](int i, double &rx, double &ry, double &rz)
        {
            const double x = points[i * 3] - centerX;
            const double y = points[i * 3 + 1] - centerY;
            const double z = points[i * 3 + 2] - centerZ;
            const double x1 = cy * x + sy * z;
            const double z1 = -sy * x + cy * z;
            rx = x1;
            ry = cp * y - sp * z1;
            rz = sp * y + cp * z1;
        };
        for (int i = 0; i < total; i += stride)
        {
            if (!std::isfinite(points[i * 3]) || !std::isfinite(points[i * 3 + 1]) ||
                !std::isfinite(points[i * 3 + 2]))
                continue;
            double x, y, z;
            rotated(i, x, y, z);
            minX = std::min(minX, x);
            maxX = std::max(maxX, x);
            minY = std::min(minY, y);
            maxY = std::max(maxY, y);
            minZ = std::min(minZ, z);
            maxZ = std::max(maxZ, z);
        }

        QImage preview(960, 720, QImage::Format_RGB32);
        preview.fill(QColor("#10151B"));
        const double rangeX = std::max(maxX - minX, 1e-9);
        const double rangeY = std::max(maxY - minY, 1e-9);
        const double rangeZ = std::max(maxZ - minZ, 1e-9);
        const double scale = std::min(900.0 / rangeX, 660.0 / rangeY);
        const double midX = (minX + maxX) * 0.5;
        const double midY = (minY + maxY) * 0.5;
        for (int i = 0; i < total; i += stride)
        {
            if (!std::isfinite(points[i * 3]) || !std::isfinite(points[i * 3 + 1]) ||
                !std::isfinite(points[i * 3 + 2]))
                continue;
            double x, y, z;
            rotated(i, x, y, z);
            const int imageX = qBound(0, static_cast<int>(480.0 + (x - midX) * scale), 959);
            const int imageY = qBound(0, static_cast<int>(360.0 - (y - midY) * scale), 719);
            const int depth = qBound(0, static_cast<int>((z - minZ) / rangeZ * 255.0), 255);
            preview.setPixelColor(imageX, imageY, QColor(0, 100 + depth / 2, 255 - depth / 3));
        }

        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        preview.save(&buffer, "PNG");
        m_frameSource = "data:image/png;base64," + QString::fromLatin1(png.toBase64());
        emit frameSourceChanged();
    }
    /** @brief 保存点云到文件 */
    void CameraController::savePointCloud(const QString &filePath)
    {
        if (!m_backend->lastPointMap.IsValid())
        {
            emit cameraError("NO_POINT_CLOUD", "当前没有可保存的点云，请先触发采集");
            return;
        }

        QString targetPath = filePath;
        if (targetPath.isEmpty())
        {
            // 可执行文件位于 build/，点云统一保存到 build/data/，
            // 不再受从 Qt Creator、终端或 launch 启动时工作目录不同的影响。
            QDir dataDir(QDir(QCoreApplication::applicationDirPath()).filePath("data"));
            if (!dataDir.exists() && !QDir().mkpath(dataDir.absolutePath()))
            {
                emit cameraError("DATA_DIR_FAILED", "无法创建数据目录：" + dataDir.absolutePath());
                return;
            }
            const QString fileName = "pointcloud_" +
                                     QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz") + ".ply";
            targetPath = dataDir.filePath(fileName);
        }
        else
        {
            targetPath = QUrl(targetPath).isLocalFile() ? QUrl(targetPath).toLocalFile() : targetPath;
        }

        if (!m_backend->lastPointMap.Save(targetPath.toLocal8Bit().constData(),
                                          RVC::PointMapUnit::Millimeter, true))
        {
            emit cameraError("POINT_CLOUD_SAVE_FAILED",
                             "保存点云失败：" + targetPath + "；" + rvcErrorText(""));
            return;
        }
        emit pointCloudSaved(QFileInfo(targetPath).absoluteFilePath());
    }

} // namespace sanding_ui
