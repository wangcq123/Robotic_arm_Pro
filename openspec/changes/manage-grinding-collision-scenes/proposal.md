# V1.27 碰撞场景管理与避障界面

## Why

grinding_collision_check 已支持版本化场景和绕行，工作台、夹具与工件缺少统一界面。 阶段目标是交付可复核的场景快照和避障差异。

## What Changes

### In scope

- 审核场景
- 定位违规区间
- 限定接触授权
- 对照绕行

### Out of scope

本阶段不包含现场安全距离认证和接触段自动改写。

## Capabilities

### New Capabilities

- [collision-scene-editor](specs/collision-scene-editor/spec.md) 规定碰撞场景管理与避障界面的可观察行为。

### Modified Capabilities

沿用 [grinding-collision-check](../../specs/grinding-collision-check/spec.md) 已发布约束，本提案仅增加集成要求。

## Impact

涉及基座系环境几何、工具、关节路径与接触规则的消费和结果失效。重点防范缺少夹具、工件或网格无效时仍沿用既有结论。本阶段仅面向离线软件，不产生运动许可。 参见[阶段计划](../../roadmap.md)。
