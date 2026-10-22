#ifndef RSI_CONFIG_LOADER_H
#define RSI_CONFIG_LOADER_H

/**
 * @file rsi_config_loader.h
 * @brief 从 device.yaml 读取 RSI 设备档案、通信参数与六轴运动限制。
 *
 * 仓库示例不包含真实地址与限值；缺少必需限值时真实执行保持关闭。
 */

#include <QString>

#include "sanding_ui/joint_trajectory.h"
#include "sanding_ui/rsi_protocol.h"

namespace sanding_ui
{

class RsiConfigLoader
{
public:
    /** @brief 读取 device.yaml 的 rsi 段；返回 false 并给出可定位错误 */
    static bool load(const QString &path, RsiConfig &config, MotionLimits &limits,
                     TrajectoryConfig &trajectoryConfig, QString &error);

    /** @brief 查找仓库/运行目录中的 device.yaml */
    static QString defaultDeviceConfigPath();
};

} // namespace sanding_ui

#endif // RSI_CONFIG_LOADER_H
