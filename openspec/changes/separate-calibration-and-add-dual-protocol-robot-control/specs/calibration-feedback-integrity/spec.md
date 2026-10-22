# Calibration Feedback Integrity Specification

## ADDED Requirements

### Requirement: 真实标定样本可追溯

系统 SHALL 对真实样本记录设备、协议、会话、时间、单位、坐标与工具/基座版本；真实采样仅使用有效新鲜法兰位姿，不得把关节反馈直接解释为法兰位姿。

#### Scenario: 只有RSI关节反馈
- **GIVEN** 系统没有经确认的法兰位姿来源
- **WHEN** 用户请求真实TCP或手眼采样
- **THEN** 拒绝真实采样并说明缺少法兰反馈，显式手动输入仍标记手动来源

### Requirement: 跨设备与跨协议时间配对

系统 SHALL 对相机/机器人及跨协议样本验证时间偏差、设备、工具和坐标版本；不匹配时禁止标为真实配对样本。

#### Scenario: 反馈不同步
- **GIVEN** 相机目标位姿与机器人法兰位姿时间差超过配置容差或版本不同
- **WHEN** 用户采集手眼样本
- **THEN** 拒绝该真实配对并给出原因，不静默合成或使用旧反馈

### Requirement: 结果与现场验收分离

系统 SHALL 分别呈现计算、保存、局部应用、设备确认与现场验收状态；导出 SHALL 记录来源且保持hardwareValidated=false，现场验收以独立记录表达。

#### Scenario: 全部反馈真实且软件校验通过
- **GIVEN** 所有样本来自有效设备反馈并且计算通过
- **WHEN** 用户保存或应用结果
- **THEN** 记录真实来源与软件结果，不自动宣称现场验收，不因样本来源或非模拟器模式将hardwareValidated设为true
