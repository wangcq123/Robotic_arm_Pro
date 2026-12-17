# V1.18 机械臂连续运动学

## Why

JointTrajectory 已支持关节采样与限值检查，缺少从接触姿态到连续构型的求解。 本阶段拟交付未定时六轴路径，以[工件定位与工具姿态](../establish-grinding-tool-poses/proposal.md)的交付物为前提。见[总计划](../../roadmap.md)。

## What Changes

### In scope

- 冻结设备模型
- 校核正解
- 筛选多组逆解
- 检测奇异和翻腕
- 检查起点

### Out of scope

不包含自动避障、时间参数化及发送关节指令。

## Capabilities

### New Capabilities

- [kr210-joint-path](specs/kr210-joint-path/spec.md) 规定机械臂连续运动学的可观察行为。

### Modified Capabilities

复用 [tcp-calibration](../../specs/tcp-calibration/spec.md) 的既有约束。本提案不修改已发布条款。

## Impact

涉及基座系 TCP 与法兰位姿序列及其下游确认。主要风险是提供独立参考关节与法兰位姿时仍采信结果，须按规格拒绝或标注不确定。目标为可测的离线计算，禁止发出设备指令或声明硬件验收。
