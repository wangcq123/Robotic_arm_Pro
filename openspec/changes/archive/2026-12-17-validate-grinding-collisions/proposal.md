# V1.19 碰撞检测与空行程避障

## Why

StepGeometry 负责显示几何，WorkflowController 仍提示碰撞检测未接入。 本阶段拟交付经几何复核的关节路径，以[机械臂连续运动学](../solve-kr210-joint-paths/proposal.md)的交付物为前提。见[总计划](../../roadmap.md)。

## What Changes

### In scope

- 验证场景完整性
- 检测整段碰撞
- 限制工艺接触
- 重规划空行程
- 拒绝不确定结果

### Out of scope

不包含改变打磨接触意图或认证现场安全距离。

## Capabilities

### New Capabilities

- [grinding-collision-check](specs/grinding-collision-check/spec.md) 规定碰撞检测与空行程避障的可观察行为。

### Modified Capabilities

复用 [step-geometry](../../specs/step-geometry/spec.md) 的既有约束。本提案不修改已发布条款。

## Impact

涉及未定时六轴路径及其下游确认。主要风险是端点无干涉而中段自碰或碰到支架时仍采信结果，须按规格拒绝或标注不确定。目标为可测的离线计算，禁止发出设备指令或声明硬件验收。
