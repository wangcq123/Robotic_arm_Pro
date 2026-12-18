# V1.28 定时轨迹仿真与预检界面

## Why

timed_grinding_preview 提供播放器与报告，仿真页缺少同一时间轴上的模型、曲线和问题定位。 阶段目标是交付可复现的离线仿真记录。

## What Changes

### In scope

- 联动播放
- 区分工艺阶段
- 定位失败
- 撤销旧报告

### Out of scope

本阶段不包含驱动设备或发放运动许可。

## Capabilities

### New Capabilities

- [timed-simulation-console](specs/timed-simulation-console/spec.md) 规定定时轨迹仿真与预检界面的可观察行为。

### Modified Capabilities

沿用 [timed-grinding-preview](../../specs/timed-grinding-preview/spec.md) 已发布约束，本提案仅增加集成要求。

## Impact

涉及最终定时轨迹、碰撞场景、模型与报告的消费和结果失效。重点防范载入已复核路径时仍沿用既有结论。本阶段仅面向离线软件，不产生运动许可。 参见[阶段计划](../../roadmap.md)。
