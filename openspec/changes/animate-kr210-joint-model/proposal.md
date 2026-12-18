# V1.26 KR210 六轴三维运动模型

## Why

StepGeometry 支持 STEP 显示，kr210_kinematics 输出连杆位姿，缺少逐轴模型联动。 阶段目标是交付同时间戳的连杆及工具场景。

## What Changes

### In scope

- 检查模型绑定
- 校核关节层级
- 同步工具坐标
- 隔离迟到模型

### Out of scope

本阶段不包含控制真实关节或用显示网格替代碰撞认证。

## Capabilities

### New Capabilities

- [kr210-model-view](specs/kr210-model-view/spec.md) 规定KR210 六轴三维运动模型的可观察行为。

### Modified Capabilities

沿用 [kr210-joint-path](../../specs/kr210-joint-path/spec.md) 已发布约束，本提案仅增加集成要求。

## Impact

涉及经核对的机器人档案、连杆模型、工具变换与关节样本的消费和结果失效。重点防范缺少连杆、单位或零位约定时仍沿用既有结论。本阶段仅面向离线软件，不产生运动许可。 参见[阶段计划](../../roadmap.md)。
