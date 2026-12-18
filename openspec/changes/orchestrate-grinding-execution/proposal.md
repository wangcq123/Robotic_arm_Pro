# V1.32 自动打磨执行闭环

## Why

ExecutionController 仍有演示流程，grinding_execution_loop 尚需与真实反馈和安全许可协调。 阶段目标是交付逐段执行记录与中断快照。

## What Changes

### In scope

- 核验启动条件
- 推进多目标任务
- 处理工艺异常
- 恢复中断

### Out of scope

本阶段不包含无人值守恢复、绕过联锁或本次真实加工。

## Capabilities

### New Capabilities

- [supervised-grinding-execution](specs/supervised-grinding-execution/spec.md) 规定自动打磨执行闭环的可观察行为。

### Modified Capabilities

沿用 [grinding-execution-loop](../../specs/grinding-execution-loop/spec.md) 已发布约束，本提案仅增加集成要求。

## Impact

涉及同版预检包、非接触验收、独立接触授权及新鲜反馈的消费和结果失效。重点防范急停、门、通信、夹紧、力值或工具条件未知时仍沿用既有结论。设备相关验证须分级授权，本文不授权部署或真实运动。 参见[阶段计划](../../roadmap.md)。
