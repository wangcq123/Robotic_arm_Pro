# Delta for TCP Calibration

## MODIFIED Requirements

### Requirement: 应用 TCP 结果

系统 SHALL 在应用 TCP 结果时通过 `MachineController` 写入工具坐标系（`$TOOL`）。当前版本中写入仅更新控制器内存状态，真实下发 SHALL 待 EKI 接线后实现。结果 SHALL 标注数据来源与有效性：手动输入的样本 SHALL 标记为非真实来源，仅当全部样本来自真实设备反馈时 `hardwareValidated` 才 SHALL 为 true。四点法无法解出的姿态 SHALL NOT 被静默置零并当作真实姿态呈现。

#### Scenario: 应用标定
- **GIVEN** 已成功拟合 TCP
- **WHEN** 用户点击应用
- **THEN** 控制器记录工具坐标系与负载并发出变更信号

#### Scenario: 结果来源标记
- **GIVEN** TCP 结果由样本计算得到
- **WHEN** 导出结果
- **THEN** 结果标注数据来源与有效性，非全部真实样本时标记为演示模式

#### Scenario: 手动样本的结果标记
- **GIVEN** TCP 样本中存在手动输入的法兰位姿
- **WHEN** 导出结果
- **THEN** 结果标记为演示模式且 `hardwareValidated` 为 false

#### Scenario: 姿态不可解
- **GIVEN** 四点法只能解出接触点位置而无法解出姿态
- **WHEN** 生成结果
- **THEN** 系统明确标注姿态为不可用，而非以零姿态冒充真实结果
