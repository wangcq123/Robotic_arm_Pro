#ifndef CAMERA_BACKEND_H
#define CAMERA_BACKEND_H

/**
 * @file camera_backend.h
 * @brief 相机后端抽象接口 — 多厂商（RVC / ALSON）可插拔
 *
 * 该接口将第三方相机 SDK（RVC::PointMap、ALSON::PointCloud 等）隔离在
 * 各自实现文件内，头文件不泄漏第三方符号。CameraController 只依赖该接口，
 * 通过 device.yaml 的 camera.vendor 由工厂创建具体后端。
 */
#include <QString>
#include <QVariantMap>
#include <memory>
#include <vector>
#include <cstdint>

namespace sanding_ui
{

    /**
     * @brief 与厂商无关的图像数据
     *
     * data 按行优先存储，channels==1 为灰度(mono8)，channels==3 为 BGR。
     */
    struct BackendImage
    {
        int width = 0;
        int height = 0;
        int channels = 0;
        std::vector<uint8_t> data;
        QString format; ///< "mono8" / "bgr8"
    };

    /**
     * @brief 与厂商无关的点云数据
     *
     * xyz 按行优先存储，x,y,z 交错，单位统一为毫米。
     * 无效点用非有限值（NaN/Inf）标记，validCount 为有效点数。
     */
    struct BackendPointCloud
    {
        int width = 0;
        int height = 0;
        std::vector<float> xyz;
        int validCount = 0;
    };

    /**
     * @brief 相机后端接口
     *
     * 所有方法不应在 UI 线程调用阻塞实现；CameraController 负责将调用
     * 放入后台线程（QtConcurrent）并回主线程更新状态。
     * 错误统一通过出参 err 返回可定位信息。
     */
    class ICameraBackend
    {
    public:
        virtual ~ICameraBackend() = default;

        /// @brief 返回厂商标识："rvc" / "alson"
        virtual QString vendor() const = 0;

        /// @brief 注入厂商相关配置（连接前调用）
        /// @param cfg 键值对：alson 使用 "heartbeat_ms"、"log_config"、"exposure_mode"
        virtual void setConfig(const QVariantMap &cfg) = 0;

        /// @brief SDK 初始化（幂等），失败返回 false 并填 err
        virtual bool init(QString &err) = 0;

        /// @brief 按 IP 建立连接（含发现设备），失败返回 false 并填 err
        virtual bool connect(const QString &ip, int port, QString &err) = 0;

        /// @brief 断开连接，释放资源
        virtual void disconnect() = 0;

        /// @brief 是否已连接
        virtual bool isConnected() const = 0;

        /// @brief 当前设备名称（连接成功后有效）
        virtual QString deviceName() const = 0;

        /// @brief 触发一次采集，输出图像与点云；失败返回 false 并填 err
        virtual bool capture(BackendImage &img, BackendPointCloud &pc, QString &err) = 0;

        /// @brief 设置曝光时间(us)，失败返回 false 并填 err
        virtual bool setExposure(int us, QString &err) = 0;

        /// @brief 设置增益，失败返回 false 并填 err
        virtual bool setGain(double g, QString &err) = 0;

        /// @brief 保存最近一次采集/加载的点云到文件，失败返回 false 并填 err
        virtual bool savePointCloud(const QString &path, QString &err) = 0;

        /// @brief 从文件加载点云到 pc，失败返回 false 并填 err
        virtual bool loadPointCloud(const QString &path, BackendPointCloud &pc, QString &err) = 0;
    };

    /**
     * @brief 依据厂商标识创建相机后端
     *
     * 支持 "rvc" 与 "alson"。当 ALSON SDK 未编译进工程时，
     * "alson" 会返回 nullptr，由调用方回退到 RVC。
     * @param vendor 厂商标识
     * @return 后端实例；不支持的厂商返回 nullptr
     */
    std::unique_ptr<ICameraBackend> createCameraBackend(const QString &vendor);

} // namespace sanding_ui

#endif // CAMERA_BACKEND_H
