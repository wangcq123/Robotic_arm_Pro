# V1.29 七步工作流集成

## Why

WorkflowController 同时处理演示和离线结果，多个入口的完成条件需要统一。 阶段目标是交付逐步状态、阻断原因与离线结果。

## What Changes

### In scope

- 区分演示入口
- 确认预检
- 处理回退
- 保存证据

### Out of scope

本阶段不包含替代执行控制器或依据离线报告开启真实执行。

## Capabilities

### New Capabilities

- [offline-workflow-integration](specs/offline-workflow-integration/spec.md) 规定七步工作流集成的可观察行为。

### Modified Capabilities

沿用 [workflow](../../specs/workflow/spec.md) 已发布约束，本提案仅增加集成要求。

## Impact

涉及当前任务、确认批次和同源预检报告的消费和结果失效。重点防范无启用目标或只有恢复预览时仍沿用既有结论。本阶段仅面向离线软件，不产生运动许可。 参见[阶段计划](../../roadmap.md)。
