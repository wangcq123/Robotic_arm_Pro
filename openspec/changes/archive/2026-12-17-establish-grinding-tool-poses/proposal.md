# V1.17 工件定位与工具姿态

## Why

CalibrationController 已区分样本来源与设备确认，四点法无法单独确定工具姿态。 本阶段拟交付基座系 TCP 与法兰位姿序列，以[打磨工艺路径生成](../implement-grinding-process-path-planning/proposal.md)的交付物为前提。见[总计划](../../roadmap.md)。

## What Changes

### In scope

- 验证坐标链
- 核验标定来源
- 补偿工具几何
- 验证姿态转换
- 监测工件移动

### Out of scope

不包含自动多视角采集和通用 CAD 配准。

## Capabilities

### New Capabilities

- [grinding-tool-poses](specs/grinding-tool-poses/spec.md) 规定工件定位与工具姿态的可观察行为。

### Modified Capabilities

复用 [hand-eye-calibration](../../specs/hand-eye-calibration/spec.md) 的既有约束。本提案不修改已发布条款。

## Impact

涉及工件局部接触路径及其下游确认。主要风险是相机与法兰时间不匹配或仅有四点位置时仍采信结果，须按规格拒绝或标注不确定。目标为可测的离线计算，禁止发出设备指令或声明硬件验收。
