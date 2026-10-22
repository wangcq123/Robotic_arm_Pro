# Proposal: 接通安全联锁

## Why

当前 `SafetyController` 是空实现：监视定时器为空 lambda，没有任何路径可设置安全门、急停、示教或报警状态，`newAlarm` 从未发射，`alarm.yaml` 从未加载。这导致 `WorkflowController::safetyReady()` 恒为 true，所有安全门禁形同虚设。虽然当前系统尚未实现真实运动下发，但安全联锁是接入真实机械臂前必须建立的前置条件。

## What Changes

- 为安全控制器提供真实的安全状态输入（安全门、急停、示教模式）与报警管理，并从 `alarm.yaml` 加载报警定义。
- 工作流门禁真正依赖安全状态：安全未就绪时禁止推进关键步骤、必要时回退，并在急停时停止执行。
- 将机械臂通信状态与力值超限纳入安全判断；通信中断进入安全状态。

## Capabilities

### New Capabilities
- `safety-interlock`: 安全状态采集、报警管理与工作流/执行联锁。

### Modified Capabilities
- 无（本变更通过新能力描述联锁行为；工作流现有“预检与执行为演示”规格保持为真，直到真实运动接入）

## Impact

- 代码：`sanding_ui/src/safety_controller.cpp`、`include/sanding_ui/safety_controller.h`、`sanding_ui/src/workflow_controller.cpp`、`sanding_ui/src/execution_controller.cpp`、`main.cpp`、`build/config/alarm.yaml`。
- 测试：新增安全状态与门禁的单测，并确认现有工作流测试不回归。
- 安全影响：本变更建立联锁框架但 SHALL NOT 启用真实运动下发；真实运动接入仍需独立变更与确认。
