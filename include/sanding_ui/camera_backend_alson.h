#ifndef CAMERA_BACKEND_ALSON_H
#define CAMERA_BACKEND_ALSON_H

/**
 * @file camera_backend_alson.h
 * @brief ALSON 3D 相机后端实现（A/C 系列）
 *
 * 内部以 pimpl 封装 ALSON SDK（Client / ClassicDeviceController /
 * DeviceParameterManager / PointCloud / AlsonMat），
 * 所有接口以 try/catch(ALSON::CommonException) 包裹，异常转为错误信息。
 * 仅当 CMake 找到 ALSON SDK 时该文件才被编译。
 */
#include "sanding_ui/camera_backend.h"

namespace sanding_ui
{

    class AlsonCameraBackend : public ICameraBackend
    {
    public:
        AlsonCameraBackend();
        ~AlsonCameraBackend() override;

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

#endif // CAMERA_BACKEND_ALSON_H
