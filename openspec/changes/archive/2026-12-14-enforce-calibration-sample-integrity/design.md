# Design: 校正标定样本真实性与上限

## Context

`CalibrationController` 中 `addManualSample` 与 `addManualHandEyeSample` 将样本 `realPose` 置为 true；`hardwareValidated` 由样本 `realPose` 的与运算得到，因此手填数字即可得到“已验证”结果。`addSample` 在 `readMachinePose` 失败时调用 `appendSyntheticSample()`，静默使用固定真值合成样本。`m_handEyeMaxSamples` 仅用于显示。TCP 结果姿态固定为 0。

## Goals / Non-Goals

**Goals:**
- 让样本来源标记与实际来源一致。
- 真实位姿不可用时显式失败。
- 强制执行样本数量界限。
- 不再用零姿态冒充真实姿态。

**Non-Goals:**
- 不改变 Tsai-Lenz 与四点法的数学实现。
- 不接入真实机器人位姿通信（仅定义失败行为）。
- 不移除演示样本能力，只要求其被正确标记。

## Decisions

### Decision: 区分“演示样本”与“真实样本”
手动输入样本保留可用的演示价值，但 `realPose` 设为 false，并据此推导 `hardwareValidated`。这样界面仍可演示，但可信度标注真实。

### Decision: 真实位姿读取失败即报错
移除 `addSample` 中失败路径的合成回退；改为发出 `calibrationError` 并返回失败。合成样本如仍需要，只能通过显式的“演示样本”入口添加并标记为非真实。

### Decision: 数量上限硬约束
`addSample`/`addManualSample`/`addManualHandEyeSample` 在达到最大样本数时拒绝新增并提示。

### Decision: 姿态不可解显式标注
四点法解出的接触点用于 TCP 位置；姿态字段改为可选/不可用标记，而不是默认为 0 并作为真实姿态提交。

## Risks / Trade-offs

- 现有测试 `calibrationManualInput` 依赖手动样本导致 `hardwareValidated=true`，需要同步更新断言——这是预期的行为纠正。
- 移除合成回退后，离线环境无法通过“采集”获得样本，用户需改用显式演示样本入口，交互需相应提示。
- 姿态不可用标记需要结果 JSON 结构与界面同步调整，涉及 `CalibrationDialog` 显示。
