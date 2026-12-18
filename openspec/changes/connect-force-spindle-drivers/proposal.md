# V1.31 力传感器与主轴驱动

## Why

ForceController 连接和启停仍维护界面状态，离线力控计算缺少实测输入。 阶段目标是交付带来源、单位、单调时间和健康状态的设备反馈。

## What Changes

### In scope

- 验证力数据
- 拒绝伪连接
- 校验主轴状态
- 隔离生命周期

### Out of scope

本阶段不包含自动启动主轴、改变工艺限值或接触试验。

## Capabilities

### New Capabilities

- [force-spindle-feedback](specs/force-spindle-feedback/spec.md) 规定力传感器与主轴驱动的可观察行为。

### Modified Capabilities

沿用 [grinding-execution-loop](../../specs/grinding-execution-loop/spec.md) 已发布约束，本提案仅增加集成要求。

## Impact

涉及厂商协议、标定、设备能力与受控限值的消费和结果失效。重点防范回放已知载荷与力矩样本时仍沿用既有结论。设备相关验证须分级授权，本文不授权部署或真实运动。 参见[阶段计划](../../roadmap.md)。
