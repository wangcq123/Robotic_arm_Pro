# Delta for Camera Acquisition

## MODIFIED Requirements

### Requirement: 运行时切换相机品牌

系统 SHALL 支持在设备标定页运行时切换相机品牌，切换前 SHALL 断开当前相机并加载对应品牌配置段，选择结果 SHALL 持久化到 QSettings，且品牌优先级高于 `device.yaml`。切换 SHALL 与在途相机任务串行化：存在在途连接、采集、加载或保存任务时，系统 SHALL 先等待其结束，或拒绝本次切换并给出明确提示；系统 SHALL NOT 在后台任务仍引用旧后端时销毁该后端。

#### Scenario: 切换已编译品牌
- **GIVEN** 当前品牌为 `rvc`，目标 `alson` 已编译且未被选中，且无在途任务
- **WHEN** 用户选择 `alson`
- **THEN** 系统断开当前相机、加载 ALSON 配置段、重建后端并发出品牌变更信号

#### Scenario: 切换时存在在途连接
- **GIVEN** 连接任务仍在执行，当前品牌为 `rvc`
- **WHEN** 用户选择 `alson`
- **THEN** 系统等待连接任务结束后再断连并切换，或拒绝切换并提示稍后重试，且不会发生崩溃或悬垂访问

#### Scenario: 切换后旧任务结束
- **GIVEN** 品牌已从 `rvc` 切换为 `alson`
- **WHEN** 此前在途的任务完成回调返回
- **THEN** 系统不访问已销毁的旧后端，状态保持一致

#### Scenario: 选择未编译品牌
- **GIVEN** 目标品牌后端未编译
- **WHEN** 用户尝试切换
- **THEN** 系统拒绝切换并发出 CAMERA_VENDOR_UNAVAILABLE 错误

## ADDED Requirements

### Requirement: 后端操作串行化

系统 SHALL 保证同一相机后端的连接、断开、采集、点云加载与点云保存操作互斥执行；任一操作进行中时，SHALL NOT 对同一后端并发发起另一操作，冲突请求 SHALL 被拒绝或排队等待。相机参数（曝光、增益）的修改 SHALL 与正在进行的采集安全隔离。

#### Scenario: 采集中禁止加载或保存
- **GIVEN** 相机正在采集
- **WHEN** 用户请求加载或保存点云
- **THEN** 系统拒绝该请求或排队执行，且不同时访问同一后端

#### Scenario: 参数修改与采集并发
- **GIVEN** 相机正在连续采集
- **WHEN** 用户修改曝光或增益
- **THEN** 参数修改不会与采集线程产生数据竞争，后端状态保持一致

### Requirement: 后端创建失败显式报错

系统 SHALL 在相机后端创建失败时发射包含可定位信息的错误信号；当不存在可用后端时，任何相机操作 SHALL 返回明确错误，不得静默失效。

#### Scenario: 后端创建失败
- **GIVEN** 所选品牌后端无法创建
- **WHEN** 用户发起连接或采集
- **THEN** 系统发出明确错误并保持未连接状态，而不是静默无响应

### Requirement: 相机参数输入校验

系统 SHALL 校验相机 IP、端口、曝光时间与增益的合法性；非法输入 SHALL 被拒绝并发出发射错误，不得写入后端或持久化配置。

#### Scenario: 非法曝光时间
- **WHEN** 用户提交超出允许范围的曝光时间
- **THEN** 系统拒绝该值、发出错误并保留原有效值

#### Scenario: 非法端口
- **WHEN** 用户提交超出有效范围的端口
- **THEN** 系统拒绝该值并发出错误
