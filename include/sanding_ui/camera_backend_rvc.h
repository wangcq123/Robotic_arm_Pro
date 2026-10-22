#ifndef CAMERA_BACKEND_RVC_H
#define CAMERA_BACKEND_RVC_H

/**
 * @file camera_backend_rvc.h
 * @brief RVC 相机后端实现（GigE 结构光相机）
 *
 * 内部以 pimpl 封装 RVC SDK（Device / X1 / X2 / PointMap），
 * 避免头文件泄漏第三方符号。
 */
#include "sanding_ui/camera_backend.h"

namespace sanding_ui
{

    class RvcCameraBackend : public ICameraBackend
    {
    public:
        RvcCameraBackend();
        ~RvcCameraBackend() override;

        QString vendor() const override;
        void setConfig(const QVariantMap &cfg) override;
        bool init(QString &err) override;
        bool connect(const QString &ip, int port, QString &err) override;
        void disconnect() override;
        bool isConnected() const override;
        QString deviceName() const override;
        bool capture(BackendImage &img, BackendPointCloud &pc, QString &err) override;
        bool setExposure(int us, QString &err) override;
        bool setGain(double g, QString &err) override;
        bool savePointCloud(const QString &path, QString &err) override;
        bool loadPointCloud(const QString &path, BackendPointCloud &pc, QString &err) override;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };

} // namespace sanding_ui

#endif // CAMERA_BACKEND_RVC_H
