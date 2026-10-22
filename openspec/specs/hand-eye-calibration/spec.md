# Hand-Eye Calibration Specification

## Purpose

通过采集机械臂法兰位姿与标定板位姿样本，使用 Tsai-Lenz 方法求解手眼变换矩阵，支持眼在手上（求解法兰到相机）与眼在手外（求解基座到相机）两种安装方式。

## Requirements

### Requirement: 手眼安装方式

系统 SHALL 支持两种安装方式：眼在手上（相机随法兰运动，求解法兰到相机变换）与眼在手外（相机固定，求解基座到相机变换），安装方式 SHALL 从 `device.yaml` 的 `calibration.hand_eye.mounting` 读取。

#### Scenario: 眼在手上求解
- **GIVEN** 安装方式为眼在手上
- **WHEN** 采集满足数量要求的样本并求解
- **THEN** 结果表示法兰到相机的变换，并在界面展示误差指标

#### Scenario: 眼在手外求解
- **GIVEN** 安装方式为眼在手外
- **WHEN** 采集满足数量要求的样本并求解
- **THEN** 结果表示基座到相机的变换，并在界面展示误差指标

### Requirement: 样本数量与完整位姿

系统 SHALL 从配置读取最少与最多样本数（默认 10 至 15），每个样本 SHALL 包含机械臂法兰的完整 6 自由度位姿；手眼样本另需标定板的完整 6 自由度位姿。

#### Scenario: 样本不足
- **GIVEN** 已采集样本数少于配置的最少样本数
- **WHEN** 用户请求计算
- **THEN** 系统拒绝计算并提示所需最少样本数

#### Scenario: 缺少标定板位姿
- **GIVEN** 未设置标定板位姿
- **WHEN** 用户请求添加手眼样本
- **THEN** 系统拒绝采样并发出错误，不生成样本

### Requirement: 标定结果有效性标记

系统 SHALL 在结果中标注数据来源。仅当全部样本均来自真实设备反馈时，`hardwareValidated` 才 SHALL 为 true；只要包含非真实样本，结果 SHALL 标记为演示模式（`mode=demo`）。

#### Scenario: 全部样本真实
- **GIVEN** 所有手眼样本的法兰位姿与标定板位姿均来自真实设备反馈
- **WHEN** 计算并导出结果
- **THEN** `hardwareValidated` 为 true

#### Scenario: 包含非真实样本
- **GIVEN** 任一样本来自手动输入而非设备反馈
- **WHEN** 计算并导出结果
- **THEN** 结果标记为演示模式且 `hardwareValidated` 为 false

### Requirement: 应用手眼结果

系统 SHALL 在应用手眼结果时更新界面指标并发出结果信号。当前版本 SHALL NOT 发布真实的机器人坐标系变换（TF）。

#### Scenario: 应用结果
- **GIVEN** 已成功求解手眼变换
- **WHEN** 用户点击应用
- **THEN** 界面更新标定指标并发出应用信号，且不向机器人发布真实 TF
