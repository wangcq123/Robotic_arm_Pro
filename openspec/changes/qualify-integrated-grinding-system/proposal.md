# V1.34 系统联调、性能与现场验收

## Why

已有离线测试和验收记录结构，目标机压力数据、独立样件与现场签署仍不齐全。 阶段目标是交付分项验收矩阵、遗留风险和限定范围的发布结论。

## What Changes

### In scope

- 核对样本独立性
- 评估目标机性能
- 分级验收
- 审查发布范围

### Out of scope

本阶段不包含统一放行全部设备、自动部署或代签验收。

## Capabilities

### New Capabilities

- [integrated-grinding-acceptance](specs/integrated-grinding-acceptance/spec.md) 规定系统联调、性能与现场验收的可观察行为。

### Modified Capabilities

沿用 [safety-interlock](../../specs/safety-interlock/spec.md) 已发布约束，本提案仅增加集成要求。

## Impact

涉及各阶段版本清单、测试集、现场审批与独立测量结果的消费和结果失效。重点防范正负样本未标注或与调参批次重叠时仍沿用既有结论。设备相关验证须分级授权，本文不授权部署或真实运动。 参见[阶段计划](../../roadmap.md)。
