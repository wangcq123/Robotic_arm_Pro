# Camera Acquisition Specification

## Purpose

管理多厂商 3D 相机的品牌选择、连接、参数配置与点云/图像采集。通过统一后端接口隔离 RVC 与 ALSON SDK，支持运行时切换品牌，所有设备操作异步执行以避免阻塞界面。

## Requirements

### Requirement: 相机后端抽象

系统 SHALL 通过统一后端接口（ICameraBackend）访问相机，RVC 与 ALSON 各自封装为独立后端，控制器不得泄漏第三方 SDK 的符号与句柄。

#### Scenario: 按配置创建后端
- **GIVEN** `device.yaml` 中 `camera.vendor` 为 `rvc` 或 `alson`
- **WHEN** 相机控制器初始化
- **THEN** 系统创建对应品牌的后端实例，并对其他品牌不可见

#### Scenario: 未编译品牌不可用
- **GIVEN** 构建时未找到 ALSON SDK
- **WHEN** 查询可用相机品牌
- **THEN** 返回列表不包含 `alson`，选择该品牌时给出明确错误而非创建空后端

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

### Requirement: 相机操作异步执行

连接、断开、单帧/连续采集、点云加载与保存 SHALL 在后台线程执行，结果 SHALL 回到主线程更新属性并发射信号，期间界面不得阻塞。

#### Scenario: 后台连接
- **WHEN** 用户发起连接
- **THEN** 连接在后台执行，控制器状态先变为 CONNECTING，完成后在主线程变为 IDLE 或 ERROR

#### Scenario: 连续采集停止
- **GIVEN** 相机处于连续采集状态
- **WHEN** 用户停止连续采集
- **THEN** 采集定时器停止，状态回到 IDLE，且停止不被视为流程完成

### Requirement: 统一的点云与图像数据格式

系统 SHALL 以统一结构表示采集数据：点云为 float 类型的 XYZ 坐标（单位毫米），图像包含宽高、通道数与像素数据；跨后端不得改变该约定。

#### Scenario: 采集返回点云
- **GIVEN** 相机已连接
- **WHEN** 执行单帧采集
- **THEN** 返回的点云坐标单位为毫米，且有效点计数可查询

### Requirement: 相机参数配置

系统 SHALL 从相机品牌配置段读取 IP、端口、曝光时间与增益，并在用户修改曝光/增益时应用到当前后端。

#### Scenario: 加载品牌配置
- **GIVEN** `device.yaml` 中对应品牌段存在 `ip`、`port`、`exposure_us`、`gain`
- **WHEN** 加载品牌配置段
- **THEN** 控制器属性反映这些值，且后端配置同步更新

#### Scenario: 修改曝光时间
- **WHEN** 用户设置曝光时间
- **THEN** 新值写入品牌配置并应用到当前后端，随后发出曝光变更信号

### Requirement: 采集与连接错误处理

相机连接或采集失败时，系统 SHALL 发射包含错误码与可定位信息的错误信号，并将状态置为 ERROR；连续采集失败时 SHALL 自动停止采集。

#### Scenario: 连接失败
- **GIVEN** 后端初始化或连接返回失败
- **WHEN** 连接任务完成
- **THEN** 状态置为 ERROR 并发出 CAMERA_CONNECT_FAILED 错误

#### Scenario: 连续采集中途失败
- **GIVEN** 相机处于连续采集状态
- **WHEN** 某一帧采集失败
- **THEN** 系统停止连续采集、置为 ERROR 并发出错误信号

### Requirement: 点云预览与保存

系统 SHALL 提供点云预览并将采集或加载的点云保存为 PLY 文件；预览渲染不得阻塞主线程。

#### Scenario: 保存点云
- **GIVEN** 已获得有效点云
- **WHEN** 用户保存到目标路径
- **THEN** 系统生成 PLY 文件，路径非法时发出错误且不产生残留文件

#### Scenario: 加载 PLY 离线演示
- **GIVEN** 设备未连接
- **WHEN** 用户加载有效的 PLY 文件
- **THEN** 系统解析点云并可用于后续离线演示，且不伪造设备连接状态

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

系统 SHALL 校验相机 IP、端口、曝光时间与增益的合法性；非法输入 SHALL 被拒绝并发出错误，不得写入后端或持久化配置。

#### Scenario: 非法曝光时间
- **WHEN** 用户提交超出允许范围的曝光时间
- **THEN** 系统拒绝该值、发出错误并保留原有效值

#### Scenario: 非法端口
- **WHEN** 用户提交超出有效范围的端口
- **THEN** 系统拒绝该值并发出错误
