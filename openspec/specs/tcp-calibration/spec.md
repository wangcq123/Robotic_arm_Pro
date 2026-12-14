# TCP Calibration Specification

## Purpose

通过四点法采集工具尖端接触同一点的多个机械臂位姿，拟合出工具中心点（TCP）接触点，并支持工具负载设置与结果应用。

## Requirements

### Requirement: TCP 四点法拟合

系统 SHALL 支持手动输入或读取至少四个完整的 6 自由度法兰位姿作为样本，通过球面拟合并求解接触点，同时给出各样本到接触点的距离作为残差指标。

#### Scenario: 拟合接触点
- **GIVEN** 已提供不少于配置最少数量的样本
- **WHEN** 用户请求计算
- **THEN** 系统返回接触点坐标以及各样本到接触点的距离

#### Scenario: 样本不足
- **GIVEN** 样本数少于配置的最少数量
- **WHEN** 用户请求计算
- **THEN** 系统拒绝计算并提示所需最少样本数

### Requirement: 工具负载设置

系统 SHALL 支持设置工具质量与质心，并将其作为工具负载随 TCP 标定应用。

#### Scenario: 设置工具负载
- **WHEN** 用户填写工具质量与质心并应用标定
- **THEN** 工具负载随 TCP 结果一并提交给机械臂控制器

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
