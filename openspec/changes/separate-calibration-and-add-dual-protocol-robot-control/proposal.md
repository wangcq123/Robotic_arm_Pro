# Proposal: 分离标定界面并增加机械臂双协议控制

## Why

当前设备标定页混合相机品牌、手眼、TCP 和模型，用户难以区分设备职责；机器人常规连接与使能为本地状态更新，未实现 EKI 通信。现有 RSI 离线核心具备复用价值，但停止确认和安全许可闭环仍需补齐。用户要求明确分开相机与机械臂标定，并在此页面通过 RSI / EKI 连接后使用按钮控制机器人。

本变更分阶段实施：阶段3（四标签分区与 TCP/手眼独立标定会话）已完成软件实施并通过离线构建/回归，其余阶段待办。本文描述目标行为，不能作为当前能力或现场运动授权。

## What Changes

- 设备标定页拆为相机标定、机械臂标定、机械臂控制、参数面板四个标签。
- 相机区域承载采集准备与手眼标定；机械臂区域承载 TCP 与负载，保存独立标定会话。
- 提供 RSI / EKI 独立通信与状态反馈，两者可同时监视，运动与参数写入统一互斥。
- 增加 A1–A6 有界正负步进、停止、条件支持的使能/禁用请求与复位；连接成功仍需真实安全许可才能运动。
- 实现反馈新鲜度、来源/版本配对、命令接受与执行确认、工具/负载读回。
- 补齐许可撤销跨进程传递、停止确认、通信看门狗与恢复不自动续跑。

## In Scope

- Qt 5.15.15 / C++17 现有架构中的界面与控制器扩展、异步 EKI 后端、RSI 核心复用。
- 主轴关闭、非接触场景的有限关节步进；RSI 短轨迹与 EKI 机器人端离散操作契约。
- 模拟器、协议/状态机/互斥/安全/布局测试及后续独立现场验收计划。
- 阶段3界面与独立标定会话软件实施；其余（EKI/RSI 通信、安全许可、按钮接线）仅完成文档与入口索引，不实施。

## Out of Scope

- 设备连接、机器人部署、真实运动；EKI/RSI 真实通信与按钮运动接线（阶段3 之外的软件目标）。
- 相机内参/畸变/深度标定新算法、机器人本体几何标定、自动移动采样。
- 按住连续点动、笛卡尔点动/在线 IK、接触打磨、主轴启动、安全认证。
- 未经现场工程确认的远程上电、运行模式切换与驱动使能。

## Capabilities

### New Capabilities

- `calibration-workspace`: 四标签布局、设备职责和独立标定状态。
- `robot-device-communication`: RSI/EKI 连接、能力、反馈、EKI 请求确认。
- `robot-manual-control`: 有界步进、控制所有权、停止与工具事务。
- `calibration-feedback-integrity`: 真实样本来源、时间/版本配对与结果状态。
- `calibration-motion-safety`: 标定操作许可、自动超时、跨进程撤销与停止边界。

### Modified Capabilities

- `device-configuration`: 双协议、按钮限值、安全期限与标定配对配置，协调既有配置 change。

## Impact

后续可能修改 CalibrationPage、CalibrationDialog、Machine/Calibration/Safety/RsiTrajectory 控制器、RSI runtime 与 IPC、main 注册、CMake/qrc、配置和测试；新增 EKI 协议后端与模拟测试。阶段3已修改 `CalibrationPage.qml`（四标签）、`CalibrationController`（TCP/手眼独立会话）、新增 `RobotConnectionCard.qml` 并登记 `qml.qrc`，同时更新 README 文档索引和文档变更记录；其余文件职责见 design。

## Relationship to Existing Specifications

复用 `add-kuka-rsi-trajectory-control` 的周期会话和轨迹模型，补齐其真实输入/停止前置项；不替代完整轨迹执行方案。现有手眼/TCP基线存在与当前源码不一致的描述，实施时须依据真实数学和来源政策协调相关 change，不能直接把全真实样本等同硬件验收。配置 change 的共享加载器可复用，任务归属需登记以免重复。七步演示与相机后端行为作为回归边界。

## Safety Impact

按钮步进直接影响运动。默认真实功能关闭，通信仅允许监视；真实运动需安全输入、现场档案、机器人就绪、限值、操作互斥及短期许可。许可撤销必须跨进程生效，机器人端承担已审查的看门狗/停止确认；软件停止不是物理急停。现场版本、时限、限制及试验范围未冻结时不得启用真实功能。
