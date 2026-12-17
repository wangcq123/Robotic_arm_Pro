# V1.22 力控、主轴与任务执行

## Why

ForceController 连接与启停只更新状态，ExecutionController 进度仍由演示动作维护。 本阶段拟交付可追溯的实际加工记录，以[机器人非接触联调与验收](../qualify-kuka-noncontact-integration/proposal.md)的交付物为前提。见[总计划](../../roadmap.md)。

## What Changes

### In scope

- 接入力传感器
- 验证力控边界
- 核验主轴反馈
- 复核真实许可
- 按反馈执行
- 处理执行中断
- 独立验收接触加工

### Out of scope

不包含无人值守续跑、自动返修及未经审批的接触试验。

## Capabilities

### New Capabilities

- [grinding-execution-loop](specs/grinding-execution-loop/spec.md) 规定力控、主轴与任务执行的可观察行为。

### Modified Capabilities

复用 [safety-interlock](../../specs/safety-interlock/spec.md) 的既有约束。本提案不修改已发布条款。

## Impact

涉及限定档案的非接触验收记录及其下游确认。主要风险是模拟接触、失触、超力和补偿越界时仍采信结果，须按规格拒绝或标注不确定。包含未来现场验收计划，真实运动默认关闭，任何部署和试验均需独立授权。
