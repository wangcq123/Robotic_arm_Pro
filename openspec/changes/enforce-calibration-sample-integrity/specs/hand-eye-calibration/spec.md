# Delta for Hand-Eye Calibration

## MODIFIED Requirements

### Requirement: 标定结果有效性标记

系统 SHALL 在结果中标注数据来源。仅当全部样本均来自真实设备反馈时，`hardwareValidated` 才 SHALL 为 true；手动输入的样本 SHALL 标记为非真实来源，且只要包含任一手动或合成样本，结果 SHALL 标记为演示模式（`mode=demo`）且 `hardwareValidated` 为 false。

#### Scenario: 全部样本真实
- **GIVEN** 所有手眼样本的法兰位姿与标定板位姿均来自真实设备反馈
- **WHEN** 计算并导出结果
- **THEN** `hardwareValidated` 为 true

#### Scenario: 包含非真实样本
- **GIVEN** 任一样本来自手动输入或合成而非设备反馈
- **WHEN** 计算并导出结果
- **THEN** 结果标记为演示模式且 `hardwareValidated` 为 false

#### Scenario: 混合来源样本
- **GIVEN** 部分样本来自真实反馈、部分来自手动输入
- **WHEN** 计算并导出结果
- **THEN** `hardwareValidated` 为 false

## ADDED Requirements

### Requirement: 样本数量上限

系统 SHALL 按配置强制执行手眼样本的最大数量；达到上限后 SHALL 拒绝继续添加样本并给出提示。

#### Scenario: 超过最大样本数
- **GIVEN** 已采集样本数等于配置的最大样本数
- **WHEN** 用户继续添加样本
- **THEN** 系统拒绝添加并提示已达到上限

### Requirement: 真实位姿缺失时显式报错

系统 SHALL 在读取机械臂法兰位姿失败时发出错误并拒绝生成样本；系统 SHALL NOT 静默使用合成数据替代真实位姿。

#### Scenario: 读取位姿失败
- **GIVEN** 机械臂未连接或位姿不可用
- **WHEN** 用户请求采集手眼样本
- **THEN** 系统发出错误且不生成样本，界面不显示已采样
