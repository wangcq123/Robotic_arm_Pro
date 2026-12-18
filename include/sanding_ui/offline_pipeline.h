#pragma once

#include "sanding_ui/kr210_kinematics.h"

namespace sanding_ui {

// 只消费当前规划快照，不读取设备或授予执行许可。
QVariantMap runOfflinePipeline(const Kr210JointPathResult &path,
                               const Kr210ModelProfile &profile,
                               const GrindingToolPosePlan &poses,
                               const QVariantMap &config,
                               const std::shared_ptr<std::atomic_bool> &cancel);

} // namespace sanding_ui
