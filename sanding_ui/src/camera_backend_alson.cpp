/**
 * @file camera_backend_alson.cpp
 * @brief ALSON 3D 相机后端实现 — 封装 ALSON SDK（发现/连接/采集/点云）
 *
 * 该文件仅在 CMake 找到 ALSON SDK 时编译。所有 ALSON 接口均以
 * try/catch(ALSON::CommonException) 包裹，异常转为可定位错误信息，
 * 禁止异常穿过 UI 线程。
 */
#include "sanding_ui/camera_backend_alson.h"

#include <alson/classic_client.h>
#include <QFileInfo>
#include <cmath>

namespace sanding_ui
{

    struct AlsonCameraBackend::Impl
    {
        bool logInit = false;
        bool connected = false;
        bool hasPointCloud = false;
        int heartbeatMs = 3000;
        QString logConfig;        ///< ALSON 日志配置文件路径
        QString exposureMode = "IMMUTABLE"; ///< AUTO / FLASH / IN_SCAN / IMMUTABLE
        int exposureUs = 0;       ///< 固定曝光时间(us)
        double gain = 1.0;
        ALSON::Client client;
        ALSON::ClassicDeviceController deviceController;
        ALSON::DeviceParameterManager parameterManager;
        ALSON::PointCloud lastPointCloud;
        QString deviceName;
    };

    AlsonCameraBackend::AlsonCameraBackend() : m_impl(std::make_unique<Impl>()) {}

    AlsonCameraBackend::~AlsonCameraBackend()
    {
        disconnect();
    }

    QString AlsonCameraBackend::vendor() const { return QStringLiteral("alson"); }

    void AlsonCameraBackend::setConfig(const QVariantMap &cfg)
    {
        if (cfg.contains("heartbeat_ms"))
            m_impl->heartbeatMs = cfg.value("heartbeat_ms").toInt();
        if (cfg.contains("log_config"))
            m_impl->logConfig = cfg.value("log_config").toString();
        if (cfg.contains("exposure_mode"))
            m_impl->exposureMode = cfg.value("exposure_mode").toString();
        if (cfg.contains("exposure_us"))
            m_impl->exposureUs = cfg.value("exposure_us").toInt();
        if (cfg.contains("gain"))
            m_impl->gain = cfg.value("gain").toDouble();
    }

    bool AlsonCameraBackend::init(QString &err)
    {
        if (m_impl->logInit)
            return true;
        try
        {
            if (!m_impl->logConfig.isEmpty())
                ALSON::Client::initLog(m_impl->logConfig.toStdString());
            m_impl->logInit = true;
            return true;
        }
        catch (ALSON::CommonException &e)
        {
            err = QString::fromLocal8Bit(e.getStackTrace().c_str());
            return false;
        }
    }

    bool AlsonCameraBackend::connect(const QString &ip, int port, QString &err)
    {
        try
        {
            if (!init(err))
                return false;

            const std::vector<ALSON::ServerInfo> serverInfoList = ALSON::Client::discovery();

            // 优先匹配配置 IP；若无匹配则用首个发现的设备。
            const ALSON::ServerInfo *target = nullptr;
            if (!serverInfoList.empty())
            {
                for (const auto &s : serverInfoList)
                {
                    if (s.getServerNetworkCardInfo().getIp() == ip.toStdString())
                    {
                        target = &s;
                        break;
                    }
                }
                if (!target)
                    target = &serverInfoList.front();
            }

            std::string connIp = ip.toStdString();
            int connPort = port;
            if (target)
            {
                connIp = target->getServerNetworkCardInfo().getIp();
                if (connPort <= 0)
                    connPort = target->getServerNetworkCardInfo().getBindPort();
            }
            if (connPort <= 0)
            {
                err = QStringLiteral("ALSON 相机端口无效，请检查 device.yaml camera.alson.port");
                return false;
            }

            m_impl->client.connect(connIp, connPort);
            if (!m_impl->client.isConnected())
            {
                err = QStringLiteral("ALSON 相机连接失败");
                return false;
            }
            m_impl->client.setHeartbeatTimeout(m_impl->heartbeatMs);

            m_impl->deviceController = m_impl->client.createDeviceController<ALSON::ClassicDeviceController>();
            m_impl->deviceController.open();
            m_impl->parameterManager = m_impl->client.createDeviceParameterManager();

            if (target)
            {
                const ALSON::DeviceInfo &di = target->getDeviceInfo();
                QString name = QString::fromStdString(di.getCustomDeviceName());
                if (name.isEmpty())
                    name = QString::fromStdString(di.getDeviceType());
                m_impl->deviceName = name + "  SN:" + QString::fromStdString(di.getDeviceSerialNumber());
            }
            else
            {
                m_impl->deviceName = QStringLiteral("ALSON ") + QString::fromStdString(connIp);
            }

            m_impl->connected = true;
            return true;
        }
        catch (ALSON::CommonException &e)
        {
            err = QString::fromLocal8Bit(e.getStackTrace().c_str());
            m_impl->connected = false;
            return false;
        }
    }

    void AlsonCameraBackend::disconnect()
    {
        try
        {
            if (m_impl->client.isConnected())
                m_impl->client.disconnect();
        }
        catch (const ALSON::CommonException &)
        {
            // 断连失败忽略，保持资源清理
        }
        m_impl->connected = false;
    }

    bool AlsonCameraBackend::isConnected() const { return m_impl->connected; }
    QString AlsonCameraBackend::deviceName() const { return m_impl->deviceName; }

    bool AlsonCameraBackend::capture(BackendImage &img, BackendPointCloud &pc, QString &err)
    {
        try
        {
            if (!m_impl->connected)
            {
                err = QStringLiteral("相机未连接，无法采集");
                return false;
            }

            // 应用曝光模式（AUTO 时 exposureTime 不生效，故仅固定模式设置曝光/增益）
            if (!m_impl->exposureMode.isEmpty())
                m_impl->parameterManager.updateCurrentEnumerationValue(
                    "2dParameters.exposureMode", m_impl->exposureMode.toStdString());
            if (m_impl->exposureMode != QStringLiteral("AUTO"))
            {
                if (m_impl->exposureUs > 0)
                    m_impl->parameterManager.updateCurrentIntegerValue(
                        "2dParameters.exposureTime", m_impl->exposureUs);
                if (m_impl->gain > 0)
                    m_impl->parameterManager.updateCurrentIntegerValue(
                        "2dParameters.gain", static_cast<int>(m_impl->gain));
            }

            const ALSON::AlsonMat texture = m_impl->deviceController.grabTextureImage();
            ALSON::PointCloud pointCloud = m_impl->deviceController.grabPointCloud();

            img.width = texture.cols;
            img.height = texture.rows;
            if (texture.channels == 3)
            {
                img.channels = 3;
                img.format = QStringLiteral("bgr8");
                const uint8_t *ptr = texture.data();
                img.data.assign(ptr, ptr + static_cast<size_t>(texture.cols) * texture.rows * 3);
            }
            else if (texture.channels == 1)
            {
                img.channels = 1;
                img.format = QStringLiteral("mono8");
                const uint8_t *ptr = texture.data();
                img.data.assign(ptr, ptr + static_cast<size_t>(texture.cols) * texture.rows);
            }
            else
            {
                img.channels = 0;
            }

            const int total = pointCloud.width * pointCloud.height;
            pc.width = pointCloud.width;
            pc.height = pointCloud.height;
            pc.xyz.resize(static_cast<size_t>(total) * 3);
            int valid = 0;
            for (int row = 0; row < pointCloud.height; ++row)
            {
                for (int col = 0; col < pointCloud.width; ++col)
                {
                    const ALSON::PointXYZ &p = pointCloud.at<ALSON::PointXYZ>(col, row);
                    const int idx = row * pointCloud.width + col;
                    pc.xyz[idx * 3] = p.x;
                    pc.xyz[idx * 3 + 1] = p.y;
                    pc.xyz[idx * 3 + 2] = p.z;
                    if (std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z))
                        ++valid;
                }
            }
            pc.validCount = valid;

            m_impl->lastPointCloud = pointCloud;
            m_impl->hasPointCloud = true;
            return true;
        }
        catch (ALSON::CommonException &e)
        {
            err = QString::fromLocal8Bit(e.getStackTrace().c_str());
            return false;
        }
    }

    bool AlsonCameraBackend::setExposure(int us, QString &err)
    {
        try
        {
            if (!m_impl->connected)
            {
                err = QStringLiteral("相机未连接，无法设置曝光");
                return false;
            }
            m_impl->parameterManager.updateCurrentIntegerValue("2dParameters.exposureTime", us);
            return true;
        }
        catch (ALSON::CommonException &e)
        {
            err = QString::fromLocal8Bit(e.getStackTrace().c_str());
            return false;
        }
    }

    bool AlsonCameraBackend::setGain(double g, QString &err)
    {
        try
        {
            if (!m_impl->connected)
            {
                err = QStringLiteral("相机未连接，无法设置增益");
                return false;
            }
            m_impl->parameterManager.updateCurrentIntegerValue("2dParameters.gain", static_cast<int>(g));
            return true;
        }
        catch (ALSON::CommonException &e)
        {
            err = QString::fromLocal8Bit(e.getStackTrace().c_str());
            return false;
        }
    }

    bool AlsonCameraBackend::savePointCloud(const QString &path, QString &err)
    {
        if (!m_impl->hasPointCloud)
        {
            err = QStringLiteral("当前没有可保存的点云，请先触发采集");
            return false;
        }
        try
        {
            m_impl->lastPointCloud.save(path.toStdString());
            return true;
        }
        catch (ALSON::CommonException &e)
        {
            err = QString::fromLocal8Bit(e.getStackTrace().c_str());
            return false;
        }
    }

    bool AlsonCameraBackend::loadPointCloud(const QString &path, BackendPointCloud &pc, QString &err)
    {
        try
        {
            if (!QFileInfo::exists(path))
            {
                err = QStringLiteral("点云文件不存在：%1").arg(path);
                return false;
            }
            ALSON::PointCloud pointCloud = ALSON::PointCloud::load(path.toStdString());
            const int total = pointCloud.width * pointCloud.height;
            if (total <= 0)
            {
                err = QStringLiteral("ALSON 点云文件为空或无法解析");
                return false;
            }
            pc.width = pointCloud.width;
            pc.height = pointCloud.height;
            pc.xyz.resize(static_cast<size_t>(total) * 3);
            int valid = 0;
            for (int row = 0; row < pointCloud.height; ++row)
            {
                for (int col = 0; col < pointCloud.width; ++col)
                {
                    const ALSON::PointXYZ &p = pointCloud.at<ALSON::PointXYZ>(col, row);
                    const int idx = row * pointCloud.width + col;
                    pc.xyz[idx * 3] = p.x;
                    pc.xyz[idx * 3 + 1] = p.y;
                    pc.xyz[idx * 3 + 2] = p.z;
                    if (std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z))
                        ++valid;
                }
            }
            pc.validCount = valid;
            m_impl->lastPointCloud = pointCloud;
            m_impl->hasPointCloud = true;
            return true;
        }
        catch (ALSON::CommonException &e)
        {
            err = QString::fromLocal8Bit(e.getStackTrace().c_str());
            return false;
        }
    }

} // namespace sanding_ui
