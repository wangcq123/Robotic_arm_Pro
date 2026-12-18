# V1.30 机器人设备工程与通信适配

## Why

MachineController 与 RSI 独立运行进程已有模拟能力，真实设备型号、协议和工程版本尚需核对。 阶段目标是交付限定版本的设备适配档案及只读核对证据。

## What Changes

### In scope

- 冻结工程档案
- 核对反馈
- 验证故障隔离
- 核实工具事务

### Out of scope

本阶段不包含本次现场部署、运动授权及接触验证。

## Capabilities

### New Capabilities

- [kuka-engineering-handoff](specs/kuka-engineering-handoff/spec.md) 规定机器人设备工程与通信适配的可观察行为。

### Modified Capabilities

沿用 [kuka-noncontact-qualification](../../specs/kuka-noncontact-qualification/spec.md) 已发布约束，本提案仅增加集成要求。

## Impact

涉及控制柜工程备份、设备清单、选件与已评审协议的消费和结果失效。重点防范控制柜版本、授权、恢复资料或外部轴缺项时仍沿用既有结论。设备相关验证须分级授权，本文不授权部署或真实运动。 参见[阶段计划](../../roadmap.md)。
