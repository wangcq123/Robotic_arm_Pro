# V1.23 打磨后质检与生产追溯

## Why

WorkflowController 现有结果为演示 JSON，不能证明真实加工质量。 本阶段拟交付质量报告与待审核返修建议，以[力控、主轴与任务执行](../integrate-force-spindle-execution/proposal.md)的交付物为前提。见[总计划](../../roadmap.md)。

## What Changes

### In scope

- 匹配复扫数据
- 生成偏差图
- 区分检测能力
- 保存生产证据
- 复核返修建议

### Out of scope

不包含自动启动返修和未经计量验证的粗糙度结论。

## Capabilities

### New Capabilities

- [grinding-inspection-trace](specs/grinding-inspection-trace/spec.md) 规定打磨后质检与生产追溯的可观察行为。

### Modified Capabilities

复用 [workflow](../../specs/workflow/spec.md) 的既有约束。本提案不修改已发布条款。

## Impact

涉及可追溯的实际加工记录及其下游确认。主要风险是已知过磨、欠磨及遮挡的独立样件时仍采信结果，须按规格拒绝或标注不确定。仅处理检验数据，返修建议没有运动权限。
