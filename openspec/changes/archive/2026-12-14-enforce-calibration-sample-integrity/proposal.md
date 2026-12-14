# Proposal: 校正标定样本真实性与上限

## Why

标定设计以 `mode=demo` 与 `hardwareValidated` 区分演示与真实数据，但手动输入的样本被标记为真实来源（`realPose=true`），使 `hardwareValidated` 可被手填数字伪造成 true；当读取机械臂位姿失败时还会静默合成样本，掩盖“设备未接入”的事实；样本数量上限也未真正限制。这会使标定结果的可信度标注失真。

## What Changes

- 手动输入的样本 SHALL 标记为非真实来源，不能使 `hardwareValidated` 为 true。
- 读取真实位姿失败时 SHALL 报错，不再静默合成样本。
- 强制最少/最多样本数量，超过上限拒绝采样。
- 四点法无法解出姿态时不得将姿态静默置零并当作真实结果。

## Capabilities

### New Capabilities
- 无

### Modified Capabilities
- `hand-eye-calibration`: 修改“标定结果有效性标记”，新增“样本数量上限”与“真实位姿缺失时显式报错”需求。
- `tcp-calibration`: 修改“应用 TCP 结果”中的结果来源标记，明确手动样本与固定姿态的真实性限制。

## Impact

- 代码：`sanding_ui/src/calibration_controller.cpp`、`include/sanding_ui/calibration_controller.h`。
- 测试：`tests/tst_workflow.cpp` 的 `calibrationManualInput` 断言需按新的真实性规则调整（手动样本不得导致 `hardwareValidated=true`）。
- 兼容性：以手填样本获得“已验证”结果的用法将被有意禁止。
