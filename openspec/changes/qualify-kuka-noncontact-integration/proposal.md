# V1.21 机器人非接触联调与验收

## Why

MachineController、RsiTrajectoryController 和 SafetyController 已有离线控制权与停止机制，机器人端契约仍待核实。 本阶段拟交付限定档案的非接触验收记录，以[轨迹定时与三维预检](../simulate-timed-grinding-trajectories/proposal.md)的交付物为前提。见[总计划](../../roadmap.md)。

## What Changes

### In scope

- 冻结联调资料
- 只读核对反馈
- 验证互斥及停止
- 评估周期性能
- 限制现场试验
- 签署非接触结论

### Out of scope

不包含接触打磨、主轴运行和本次部署授权。

## Capabilities

### New Capabilities

- [kuka-noncontact-qualification](specs/kuka-noncontact-qualification/spec.md) 规定机器人非接触联调与验收的可观察行为。

### Modified Capabilities

复用 [safety-interlock](../../specs/safety-interlock/spec.md) 的既有约束。本提案不修改已发布条款。

## Impact

涉及带时间戳的离线预检包及其下游确认。主要风险是现场只读联调单独获准时仍采信结果，须按规格拒绝或标注不确定。包含未来现场验收计划，真实运动默认关闭，任何部署和试验均需独立授权。
