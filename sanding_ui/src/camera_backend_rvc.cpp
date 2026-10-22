/**
 * @file camera_backend_rvc.cpp
 * @brief RVC 相机后端实现 — 封装 RVC SDK（枚举/开关/采集/点云）
 */
#include "sanding_ui/camera_backend_rvc.h"
#include <RVC/RVC.h>
#include <QFileInfo>
#include <QFile>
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

    struct RvcCameraBackend::Impl
    {
        bool initialized = false;
        bool connected = false;
        bool useX2 = false;
        RVC::Device device;
        RVC::X1 x1;
        RVC::X2 x2;
        RVC::CameraID imageCameraId = RVC::CameraID_Left;
        RVC::PointMap lastPointMap;
        QString deviceName;
        int exposureUs = 0;
        double gain = 0.0;
    };

    RvcCameraBackend::RvcCameraBackend() : m_impl(std::make_unique<Impl>()) {}

    RvcCameraBackend::~RvcCameraBackend()
    {
        disconnect();
        if (m_impl->lastPointMap.IsValid())
            RVC::PointMap::Destroy(m_impl->lastPointMap);
        if (m_impl->initialized)
        {
            RVC::SystemShutdown();
            m_impl->initialized = false;
        }
    }

    QString RvcCameraBackend::vendor() const { return QStringLiteral("rvc"); }
    void RvcCameraBackend::setConfig(const QVariantMap &cfg) {
        m_impl->exposureUs = cfg.value("exposure_us").toInt();
        m_impl->gain = cfg.value("gain").toDouble();
    }

    bool RvcCameraBackend::init(QString &err)
    {
        if (m_impl->initialized)
            return true;
        m_impl->initialized = RVC::SystemInit();
        if (!m_impl->initialized)
        {
            err = rvcErrorText("RVC SDK 初始化失败");
            return false;
        }
        return true;
    }

    bool RvcCameraBackend::connect(const QString &ip, int, QString &err)
    {
        if (!init(err))
            return false;

        RVC::Device devices[16];
        size_t deviceCount = 0;
        RVC::SystemListDevices(devices, 16, &deviceCount, RVC::SystemListDeviceType::GigE);
        if (deviceCount == 0)
        {
            err = QStringLiteral("RVC SDK 未发现 GigE 相机，请检查网卡地址和相机供电");
            return false;
        }

        int selected = -1;
        for (size_t i = 0; i < deviceCount; ++i)
        {
            RVC::NetworkType networkType;
            char devIp[64] = {};
            char mask[64] = {};
            char gateway[64] = {};
            int status = 0;
            if (devices[i].GetNetworkConfig(RVC::NetworkDevice_LightMachine,
                                            &networkType, devIp, mask, gateway, &status) == 0 &&
                QString::fromLatin1(devIp) == ip)
            {
                selected = static_cast<int>(i);
                break;
            }
        }
        if (selected < 0 && deviceCount == 1)
            selected = 0;
        if (selected < 0)
        {
            err = QStringLiteral("未找到 IP 为 %1 的 RVC 相机").arg(ip);
            return false;
        }

        m_impl->device = devices[selected];
        RVC::DeviceInfo info{};
        if (!m_impl->device.GetDeviceInfo(&info))
        {
            err = QStringLiteral("无法读取 RVC 相机设备信息");
            return false;
        }
        if (!m_impl->device.IsFirmwareMatch())
        {
            err = QStringLiteral("RVC 相机固件与当前 SDK 不匹配，请使用 RVCManager 升级");
            return false;
        }

        m_impl->deviceName = QString::fromLocal8Bit(info.name) + "  SN:" + QString::fromLatin1(info.sn);
        m_impl->useX2 = info.support_x2;
        m_impl->imageCameraId = info.support_extra ? RVC::CameraID_Extra : RVC::CameraID_Left;
        if (m_impl->useX2)
        {
            m_impl->x2 = RVC::X2::Create(m_impl->device);
            m_impl->x2.Open();
            m_impl->connected = m_impl->x2.IsOpen();
        }
        else if (info.support_x1)
        {
            m_impl->x1 = RVC::X1::Create(m_impl->device, RVC::CameraID_Left);
            m_impl->x1.Open();
            m_impl->connected = m_impl->x1.IsOpen();
        }

        if (!m_impl->connected)
        {
            err = rvcErrorText("相机打开失败，若 RVCManager 正在运行请先关闭");
            return false;
        }
        return true;
    }

    void RvcCameraBackend::disconnect()
    {
        if (m_impl->useX2 && m_impl->x2.IsValid())
        {
            if (m_impl->x2.IsOpen())
                m_impl->x2.Close();
            RVC::X2::Destroy(m_impl->x2);
        }
        else if (m_impl->x1.IsValid())
        {
            if (m_impl->x1.IsOpen())
                m_impl->x1.Close();
            RVC::X1::Destroy(m_impl->x1);
        }
        m_impl->connected = false;
    }

    bool RvcCameraBackend::isConnected() const { return m_impl->connected; }
    QString RvcCameraBackend::deviceName() const { return m_impl->deviceName; }

    bool RvcCameraBackend::capture(BackendImage &img, BackendPointCloud &pc, QString &err)
    {
        if (!m_impl->connected)
        {
            err = QStringLiteral("相机未连接，无法采集");
            return false;
        }

        if (!setExposure(m_impl->exposureUs, err) || !setGain(m_impl->gain, err)) return false;
        bool captured = false;
        // 保留设备其他采集参数；本界面使用单曝光模式，同时设置 2D/3D。
        if (m_impl->useX2) {
            RVC::X2::CaptureOptions options;
            if (!m_impl->x2.LoadCaptureOptionParameters(options)) {
                err = rvcErrorText("无法读取 X2 采集参数"); return false;
            }
            options.exposure_time_2d = options.exposure_time_3d = m_impl->exposureUs / 1000;
            options.gain_2d = options.gain_3d = static_cast<float>(m_impl->gain);
            options.hdr_exposure_times = 0;
            captured = m_impl->x2.Capture(options);
        } else {
            RVC::X1::CaptureOptions options;
            if (!m_impl->x1.LoadCaptureOptionParameters(options)) {
                err = rvcErrorText("无法读取 X1 采集参数"); return false;
            }
            options.exposure_time_2d = options.exposure_time_3d = m_impl->exposureUs / 1000;
            options.gain_2d = options.gain_3d = static_cast<float>(m_impl->gain);
            options.hdr_exposure_times = 0;
            captured = m_impl->x1.Capture(options);
        }
        if (!captured)
        {
            err = rvcErrorText("真实图像和点云采集失败");
            return false;
        }

        RVC::Image image;
        RVC::PointMap pointMap;
        if (m_impl->useX2)
        {
            image = m_impl->x2.GetImage(m_impl->imageCameraId);
            pointMap = m_impl->x2.GetPointMap();
        }
        else
        {
            image = m_impl->x1.GetImage();
            pointMap = m_impl->x1.GetPointMap();
        }

        if (image.IsValid())
        {
            const RVC::Size size = image.GetSize();
            img.width = size.width;
            img.height = size.height;
            if (image.GetType() == RVC::ImageType::Mono8)
            {
                img.channels = 1;
                img.format = QStringLiteral("mono8");
                const uint8_t *ptr = image.GetDataConstPtr();
                img.data.assign(ptr, ptr + size.width * size.height);
            }
            else
            {
                img.channels = 3;
                img.format = QStringLiteral("bgr8");
                const uint8_t *ptr = image.GetDataConstPtr();
                img.data.assign(ptr, ptr + size.width * size.height * 3);
            }
        }

        if (pointMap.IsValid())
        {
            const RVC::Size size = pointMap.GetSize();
            pc.width = size.width;
            pc.height = size.height;
            const double *points = pointMap.GetPointDataConstPtr();
            const int total = size.width * size.height;
            pc.xyz.resize(static_cast<size_t>(total) * 3);
            int valid = 0;
            for (int i = 0; i < total; ++i)
            {
                const double x = points[i * 3];
                const double y = points[i * 3 + 1];
                const double z = points[i * 3 + 2];
                pc.xyz[i * 3] = static_cast<float>(x);
                pc.xyz[i * 3 + 1] = static_cast<float>(y);
                pc.xyz[i * 3 + 2] = static_cast<float>(z);
                if (std::isfinite(z) && std::abs(z) > 1e-9)
                    ++valid;
            }
            pc.validCount = valid;

            if (m_impl->lastPointMap.IsValid())
                RVC::PointMap::Destroy(m_impl->lastPointMap);
            m_impl->lastPointMap = pointMap.Clone();
        }
        else
        {
            pc.validCount = 0;
        }
        return true;
    }

    bool RvcCameraBackend::setExposure(int us, QString &err) {
        if (!m_impl->connected || us < 1000 || us % 1000 != 0) {
            err = "RVC 曝光需在连接后设置，且必须为 1000 us 的正整数倍"; return false;
        }
        int minimum = 0, maximum = 0;
        const bool ok = m_impl->useX2 ? m_impl->x2.GetExposureTimeRange(&minimum, &maximum)
                                     : m_impl->x1.GetExposureTimeRange(&minimum, &maximum);
        if (!ok) { err = rvcErrorText("无法查询曝光范围"); return false; }
        if (us / 1000 < minimum || us / 1000 > maximum) {
            err = "曝光超过设备允许范围"; return false;
        }
        m_impl->exposureUs = us;
        return true; // 经范围校验的参数，将传入下一次 Capture(options)。
    }
    bool RvcCameraBackend::setGain(double gain, QString &err) {
        if (!m_impl->connected || !std::isfinite(gain) || gain < 0.0) {
            err = "RVC 增益需在连接后设置，且必须为非负有限值"; return false;
        }
        float minimum = 0, maximum = 0;
        const bool ok = m_impl->useX2 ? m_impl->x2.GetGainRange(&minimum, &maximum)
                                     : m_impl->x1.GetGainRange(&minimum, &maximum);
        if (!ok) { err = rvcErrorText("无法查询增益范围"); return false; }
        if (gain < minimum || gain > maximum) { err = "增益超过设备允许范围"; return false; }
        m_impl->gain = gain;
        return true;
    }

    bool RvcCameraBackend::savePointCloud(const QString &path, QString &err)
    {
        if (!m_impl->lastPointMap.IsValid())
        {
            err = QStringLiteral("当前没有可保存的点云，请先触发采集");
            return false;
        }
        const QString target = QFileInfo(path).absoluteFilePath();
        if (!m_impl->lastPointMap.Save(target.toLocal8Bit().constData(),
                                        RVC::PointMapUnit::Millimeter, true))
        {
            err = QStringLiteral("保存点云失败：%1；").arg(target) + rvcErrorText(QString());
            return false;
        }
        return true;
    }

    bool RvcCameraBackend::loadPointCloud(const QString &path, BackendPointCloud &pc, QString &err)
    {
        const QString localPath = QFileInfo(path).absoluteFilePath();
        if (!QFileInfo::exists(localPath))
        {
            err = QStringLiteral("点云文件不存在：%1").arg(localPath);
            return false;
        }
        const QString suffix = QFileInfo(localPath).suffix().toLower();
        if (suffix != "ply")
        {
            err = QStringLiteral("当前支持加载 RVC 导出的 PLY 点云文件");
            return false;
        }

        QFile file(localPath);
        if (!file.open(QIODevice::ReadOnly))
        {
            err = QStringLiteral("无法读取点云文件：%1").arg(localPath);
            return false;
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
            err = QStringLiteral("PLY 文件缺少有效的顶点数量");
            return false;
        }

        RVC::PointMap pointMap = RVC::PointMap::CreateFromFile(
            localPath.toLocal8Bit().constData(), RVC::Size(vertexCount, 1),
            RVC::PointMapUnit::Millimeter);
        if (!pointMap.IsValid())
        {
            err = QStringLiteral("RVC SDK 无法解析该 PLY 点云文件");
            return false;
        }

        const double *points = pointMap.GetPointDataConstPtr();
        pc.width = vertexCount;
        pc.height = 1;
        pc.xyz.resize(static_cast<size_t>(vertexCount) * 3);
        int valid = 0;
        for (int i = 0; i < vertexCount; ++i)
        {
            const float x = static_cast<float>(points[i * 3]);
            const float y = static_cast<float>(points[i * 3 + 1]);
            const float z = static_cast<float>(points[i * 3 + 2]);
            pc.xyz[i * 3] = x;
            pc.xyz[i * 3 + 1] = y;
            pc.xyz[i * 3 + 2] = z;
            if (std::isfinite(x) && std::isfinite(y) && std::isfinite(z))
                ++valid;
        }
        pc.validCount = valid;
        if (valid == 0)
        {
            err = QStringLiteral("点云文件中没有有效 XYZ 数据");
            return false;
        }

        if (m_impl->lastPointMap.IsValid())
            RVC::PointMap::Destroy(m_impl->lastPointMap);
        m_impl->lastPointMap = pointMap;
        return true;
    }

} // namespace sanding_ui
