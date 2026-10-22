/**
 * @file camera_controller.cpp
 * @brief 相机控制器 — 连接/采集/曝光控制（多厂商后端）
 *
 * 依据 device.yaml 的 camera.vendor 选择 RVC 或 ALSON 后端。
 * 连接、采集、点云加载/保存均在后台线程执行，结果回主线程更新属性。
 */
#include "sanding_ui/camera_controller.h"
#include "sanding_ui/camera_backend_rvc.h"
#ifdef SANDING_UI_HAS_ALSON
#include "sanding_ui/camera_backend_alson.h"
#endif

#include <QDateTime>
#include <QCoreApplication>
#include <QBuffer>
#include <QImage>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>
#include <yaml-cpp/yaml.h>
#include <cmath>
#include <limits>

namespace sanding_ui
{

    // ── 配置文件查找 ─────────────────────────────
    static QString findConfigFile(const QString &name)
    {
        const QStringList candidates = {
            QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("../config/") + name),
            QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("config/") + name),
            QDir::current().absoluteFilePath(QStringLiteral("build/config/") + name),
            QDir::current().absoluteFilePath(QStringLiteral("config/") + name),
        };
        for (const QString &c : candidates)
            if (QFileInfo::exists(c))
                return c;
        return {};
    }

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
        loadDeviceConfig();
        const QString saved = QSettings().value("camera/vendor").toString();
        if (m_availableVendors.contains(saved)) m_vendor = saved;
        if (!m_availableVendors.contains(m_vendor)) m_vendor = m_availableVendors.value(0);
        loadVendorSection(m_vendor); // 持久化品牌必须与配置段一致。
        buildBackend(m_vendor);
    }

    CameraController::~CameraController()
    {
        m_captureTimer.stop();
        // 仅在对象销毁时等待，保证后台任务不再访问 this；正常断开不等待 UI。
        m_operationWatcher.waitForFinished();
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
        m_lastPointCloud = {};
        m_pointCloudCount = 0;
        m_frameSource.clear();
        m_lastCaptureTime.clear();
        m_pointCloudView = false;
        emit pointCloudCountChanged();
        emit frameSourceChanged();
        emit lastCaptureTimeChanged();
        emit pointCloudViewChanged();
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
        const QString path = findConfigFile(QStringLiteral("device.yaml"));
        if (path.isEmpty())
            return;
        try
        {
            const YAML::Node root = YAML::LoadFile(path.toStdString());
            if (!root["camera"])
                return;
            const YAML::Node cam = root["camera"];
            if (cam["vendor"])
                m_vendor = QString::fromStdString(cam["vendor"].as<std::string>());
        }
        catch (const std::exception &e)
        {
            qWarning().noquote() << "无法解析 device.yaml:" << e.what();
            return;
        }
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
        const QString path = findConfigFile(QStringLiteral("device.yaml"));
        if (path.isEmpty())
            return;
        try
        {
            const YAML::Node root = YAML::LoadFile(path.toStdString());
            const YAML::Node cam = root["camera"];
            if (!cam)
                return;
            const YAML::Node section = cam[vendor.toStdString()];
            if (!section)
                return;

            m_vendorConfig.clear();
            if (section["ip"])
                m_ipAddress = QString::fromStdString(section["ip"].as<std::string>());
            if (section["port"])
                m_port = section["port"].as<int>();
            if (section["exposure_us"])
                m_exposureTime = section["exposure_us"].as<int>();
            if (section["gain"])
                m_gain = section["gain"].as<double>();

            if (section["heartbeat_ms"])
                m_vendorConfig[QStringLiteral("heartbeat_ms")] = section["heartbeat_ms"].as<int>();
            if (section["log_config"])
                m_vendorConfig[QStringLiteral("log_config")] = QString::fromStdString(section["log_config"].as<std::string>());
            if (section["exposure_mode"])
                m_vendorConfig[QStringLiteral("exposure_mode")] = QString::fromStdString(section["exposure_mode"].as<std::string>());
            if (section["exposure_us"])
                m_vendorConfig[QStringLiteral("exposure_us")] = section["exposure_us"].as<int>();
            if (section["gain"])
                m_vendorConfig[QStringLiteral("gain")] = section["gain"].as<double>();
        }
        catch (const std::exception &e)
        {
            qWarning().noquote() << "无法解析 device.yaml 厂商段:" << e.what();
        }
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
        if (!normalized.isEmpty() && m_ipAddress != normalized)
        {
            m_ipAddress = normalized;
            emit ipAddressChanged();
        }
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
        if (!r.ok)
        {
            m_captureTimer.stop();
            m_cameraState = QStringLiteral("ERROR");
            emit cameraStateChanged();
            emit cameraError(QStringLiteral("CAPTURE_FAILED"), r.error);
            return;
        }

        m_lastPointCloud = r.cloud;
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
        if (!requireIdle() || !m_backend) return;
        m_captureTimer.stop();
        const QString localPath = QUrl(filePath).isLocalFile() ? QUrl(filePath).toLocalFile() : filePath;
        m_pendingLoadName = QFileInfo(localPath).fileName();
        runOperation(Operation::Load, "LOADING", [this, localPath]() {
            OperationResult r;
            r.ok = m_backend->init(r.error) && m_backend->loadPointCloud(localPath, r.cloud, r.error);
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
        m_lastPointCloud = r.cloud;
        m_pointCloudCount = r.cloud.validCount;
        m_pointCloudYaw = 0.0;
        m_pointCloudPitch = 0.0;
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
        if (!requireIdle() || !m_backend)
            return;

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
        runOperation(Operation::Save, "SAVING", [this, targetPath]() {
            OperationResult r;
            r.ok = m_backend->savePointCloud(targetPath, r.error);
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
        if (!m_pointCloudView || m_lastPointCloud.xyz.empty())
            return;
        m_pointCloudYaw += yawDelta;
        m_pointCloudPitch = qBound(-89.0, m_pointCloudPitch + pitchDelta, 89.0);
        renderPointCloudPreview();
    }

    void CameraController::resetPointCloudView()
    {
        if (!m_pointCloudView || m_lastPointCloud.xyz.empty())
            return;
        m_pointCloudYaw = 0.0;
        m_pointCloudPitch = 0.0;
        renderPointCloudPreview();
    }

    void CameraController::setFrameSourceFromImage(const BackendImage &img)
    {
        if (img.width <= 0 || img.height <= 0 || img.data.empty())
            return;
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

    void CameraController::renderPointCloudPreview()
    {
        const int total = m_lastPointCloud.width * m_lastPointCloud.height;
        if (total <= 0 || m_lastPointCloud.xyz.empty())
            return;

        const float *points = m_lastPointCloud.xyz.data();
        const int stride = std::max(1, total / 500000);
        const double yaw = m_pointCloudYaw * M_PI / 180.0;
        const double pitch = m_pointCloudPitch * M_PI / 180.0;
        const double cy = std::cos(yaw), sy = std::sin(yaw);
        const double cp = std::cos(pitch), sp = std::sin(pitch);

        double centerX = 0.0, centerY = 0.0, centerZ = 0.0;
        int valid = 0;
        for (int i = 0; i < total; i += stride)
        {
            const float x = points[i * 3], y = points[i * 3 + 1], z = points[i * 3 + 2];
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
        preview.fill(QColor(QStringLiteral("#10151B")));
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
        m_frameSource = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
        emit frameSourceChanged();
    }

} // namespace sanding_ui
