# V1.25 工艺规划参数与操作界面

## Why

RegionPlanningPage 已有路径生成入口，SimulationPage 草稿仅选择文件，工具和起始构型缺少统一复核。 阶段目标是交付版本化参数快照。

## What Changes

### In scope

- 核对坐标与来源
- 校验参数文件
- 应用并撤销
- 恢复与显示

### Out of scope

本阶段不包含修改设备参数或向控制柜写入。

## Capabilities

### New Capabilities

- [planning-parameter-panel](specs/planning-parameter-panel/spec.md) 规定工艺规划参数与操作界面的可观察行为。

### Modified Capabilities

沿用 [grinding-tool-poses](../../specs/grinding-tool-poses/spec.md) 已发布约束，本提案仅增加集成要求。

## Impact

涉及确认批次、配方、标定及设备档案的消费和结果失效。重点防范手眼时间不匹配或四点法仅得位置时仍沿用既有结论。本阶段仅面向离线软件，不产生运动许可。 参见[阶段计划](../../roadmap.md)。
