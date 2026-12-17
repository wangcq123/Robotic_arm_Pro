# V1.16 打磨工艺路径生成

## Why

PlanningController::generateTrajectory 校验后仍返回固定点数、长度和时间。 本阶段拟交付工件局部接触路径，以[打磨目标选择](../plan-grinding-surface-and-line-selection/tasks.md)的交付物为前提。见[总计划](../../roadmap.md)。

## What Changes

### In scope

- 定义路径契约
- 复核批次
- 校验工具参数
- 提取边界
- 生成往复路径
- 验证道距
- 重采样打磨线
- 生成偏置多道线
- 检查整段禁磨区
- 区分进退与转场
- 验证曲面贴合
- 建立局部姿态参考
- 预览路径
- 计算真实指标
- 撤销过期结果
- 保存与恢复
- 优化多目标顺序
- 建立离线验收集

### Out of scope

不包含基座系姿态求解、关节可达性和机器人下发。

## Capabilities

### New Capabilities

- [grinding-process-path](specs/grinding-process-path/spec.md) 规定打磨工艺路径生成的可观察行为。

### Modified Capabilities

复用 [structured-light-processing](../../specs/structured-light-processing/spec.md) 的既有约束。本提案不修改已发布条款。

## Impact

涉及已确认的面线批次及其下游确认。主要风险是批次为空、失效或包含未经审核的候选时仍采信结果，须按规格拒绝或标注不确定。目标为可测的离线计算，禁止发出设备指令或声明硬件验收。
