## ADDED Requirements

### Requirement: Common offline and online input
系统 SHALL 对在线相机帧与离线 PLY/PCD 使用相同毫米点云处理流程，明确显示来源；离线读取不得连接或初始化相机。

#### Scenario: Offline file with explicit units
- **GIVEN** 合法 PLY/PCD 文件，单位默认毫米
- **WHEN** 用户加载文件，或显式选择米
- **THEN** XYZ 按字段名解析并转换为毫米，且相机连接状态不被伪造

#### Scenario: Invalid file
- **GIVEN** 文件超限、截断、维度不符或包含不支持的编码
- **WHEN** 用户加载
- **THEN** 显示错误并撤销旧处理结果，不继续使用旧区域

### Requirement: Actual bounded asynchronous processing
系统 SHALL 在后台进行有限值清理、ROI、体素降采样、半径去噪与可选最大连通区域提取，并提供实际点数、保留比例、邻域点间距、中心、包围盒和耗时。候选区域不得称为真实机器人定位。

#### Scenario: Noisy cloud
- **GIVEN** 包含密集区域、离群点及非有限值的点云
- **WHEN** 用户处理
- **THEN** 按配置输出实际过滤结果，指标来源于该结果，界面保持响应

#### Scenario: Empty result or exhausted budget
- **GIVEN** 输入不足、过滤为空或邻域工作量超过预算
- **WHEN** 处理结束
- **THEN** 显示失败且不确认区域

### Requirement: Latest input and cancellation
系统 SHALL 同时只运行一个处理任务，停止、输入/参数改变后不得发布旧任务结果；在线自动处理仅保留最新帧。

#### Scenario: Replace input while busy
- **GIVEN** 旧输入正在处理且自动处理已开启
- **WHEN** 新输入到达或用户停止
- **THEN** 旧结果被丢弃，新输入至多保留一份；用户停止后不自动重启

### Requirement: Preview and export
系统 SHALL 允许切换原始/处理点云预览并导出处理结果为 PLY/PCD；新输入或参数改变撤销后续演示确认，处理不自动发起运动。

#### Scenario: Export filtered result
- **GIVEN** 当前输入处理成功
- **WHEN** 用户导出结果
- **THEN** 仅成功原子落盘后报告成功，重读得到相同毫米 XYZ
