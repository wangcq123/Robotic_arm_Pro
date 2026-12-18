# V1.33 质量检测与生产报告界面

## Why

grinding_inspection_trace 已有偏差和追溯逻辑，缺少复扫关联与历史报告界面。 阶段目标是交付可追溯的质量报告及待审返修草稿。

## What Changes

### In scope

- 核对复扫
- 显示偏差
- 追溯记录
- 创建返修草稿

### Out of scope

本阶段不包含自动返修与未经计量验证的粗糙度声明。

## Capabilities

### New Capabilities

- [inspection-report-console](specs/inspection-report-console/spec.md) 规定质量检测与生产报告界面的可观察行为。

### Modified Capabilities

沿用 [grinding-inspection-trace](../../specs/grinding-inspection-trace/spec.md) 已发布约束，本提案仅增加集成要求。

## Impact

涉及实际加工记录、前后扫描、参考面与检测规则的消费和结果失效。重点防范工件标识不符或配准残差越限时仍沿用既有结论。设备相关验证须分级授权，本文不授权部署或真实运动。 参见[阶段计划](../../roadmap.md)。
