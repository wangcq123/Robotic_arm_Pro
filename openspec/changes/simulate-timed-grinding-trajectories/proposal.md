# V1.20 轨迹定时与三维预检

## Why

JointTrajectory 与 Qt3D 已有采样和显示基础，工作流预检仍为演示。 本阶段拟交付带时间戳的离线预检包，以[碰撞检测与空行程避障](../validate-grinding-collisions/proposal.md)的交付物为前提。见[总计划](../../roadmap.md)。

## What Changes

### In scope

- 生成时间轴
- 复核插补段
- 联动三维模型
- 生成预检报告
- 检验程序退出

### Out of scope

不包含实机下发及现场验收。

## Capabilities

### New Capabilities

- [timed-grinding-preview](specs/timed-grinding-preview/spec.md) 规定轨迹定时与三维预检的可观察行为。

### Modified Capabilities

复用 [workflow](../../specs/workflow/spec.md) 的既有约束。本提案不修改已发布条款。

## Impact

涉及经几何复核的关节路径及其下游确认。主要风险是离散点合格而插补中途越限或碰撞时仍采信结果，须按规格拒绝或标注不确定。目标为可测的离线计算，禁止发出设备指令或声明硬件验收。
