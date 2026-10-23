# AGENTS.md

## 1. 项目说明

本项目为机械臂免示教打磨系统，包含：

- Qt 5.15.15 + QML 人机界面；
- KUKA KR210 机械臂控制；
- RVC 3D 相机及海康相机接入；
- 点云处理与打磨区域识别；
- 工艺路径和机械臂运动规划；
- 力控、安全联锁和打磨任务执行；
- OpenCASCADE STEP 模型解析；
- Qt3D 三维可视化；
- ROS2 foxy 系统集成。

目标平台为 Ubuntu 20.04，主要语言为 C++17。

## 2. 目录结构

```
Robotic_arm_Pro/
├── CMakeLists.txt            # 构建配置；禁原地构建；find RVC/OCCT
├── package.xml               # ROS 包描述
├── launch/
│   └── sanding_ui.launch     # ROS 启动文件
├── include/sanding_ui/       # C++ 头文件（30 个）
│   ├── machine_controller.h      # 机械臂状态/KUKA通信
│   ├── config_loader.h           # 统一配置查找/优先级/校验/路径白名单
│   ├── eki_protocol.h            # EKI 帧/受限 XML 契约
│   ├── eki_session.h             # EKI 工作线程会话/反馈时效/操作确认
│   ├── eki_simulator.h           # EKI loopback 模拟器
│   ├── camera_backend.h          # 相机后端接口（ICameraBackend / BackendImage / BackendPointCloud）
│   ├── camera_backend_rvc.h      # RVC 相机后端（GigE 结构光）
│   ├── camera_backend_alson.h    # ALSON 相机后端（A/C 系列，SDK 可选）
│   ├── camera_controller.h       # 相机连接/点云采集（多厂商）
│   ├── perception_controller.h   # 点云处理/区域结果
│   ├── planning_controller.h     # 工艺路径/运动规划
│   ├── force_controller.h        # 力数据/力控状态
│   ├── workflow_controller.h     # 七步流程协调、回退和演示结果保存
│   ├── calibration_controller.h  # 手眼标定/TCP标定样本采集、计算与应用
│   ├── execution_controller.h    # 作业状态机/任务执行
│   ├── safety_controller.h       # 安全门/急停/报警互锁（含真实运动许可）
│   ├── rsi_trajectory_controller.h # RSI 连续轨迹协调（默认关闭）
│   ├── joint_trajectory.h        # 六轴关节轨迹解析/校验/采样
│   ├── rsi_protocol.h            # RSI 周期报文编解码与设备档案
│   ├── rsi_session.h             # RSI UDP 会话状态机
│   ├── rsi_simulator.h           # loopback 模拟 KRC
│   ├── rsi_runtime_client.h      # 运行进程 IPC 客户端
│   ├── rsi_ipc.h                 # 本地 IPC 帧编解码
│   ├── rsi_config_loader.h       # device.yaml RSI 配置读取
│   ├── recipe_manager.h          # 工艺配方管理
│   ├── task_manager.h            # 任务创建/保存/恢复
│   ├── logger.h                  # 系统日志/操作日志
│   ├── theme_provider.h          # 视觉主题配色单例
│   ├── ui_metrics_provider.h     # 响应式缩放单例
│   └── step_geometry.h           # STEP→Qt3D 几何
├── sanding_ui/
│   ├── src/                  # C++ 源文件（29 个，含独立 RSI 运行进程；含 ALSON 时再 +1）
│   ├── qml/                  # QML 界面
│   │   ├── App.qml               # 主窗口，响应式布局
│   │   ├── components/           # 可复用组件（17 个）
│   │   ├── pages/                # 功能页面（8 个）
│   │   └── dialogs/              # 对话框（5 个）
│   ├── images/               # 图片资源
│   └── qml.qrc               # Qt 资源文件（新增 QML 必须登记）
├── build/                    # 配置、数据及构建产物
│   └── config/{ui,device,alarm}.yaml
└── README.md
```

## 3. 开发前强制检查

修改代码前必须：

1. 阅读本文件；
2. 阅读项目根目录 README.md；
3. 检查当前目录及父目录中的 AGENTS.md；
4. 阅读相关模块现有代码；
5. 检查 CMakeLists.txt、package.xml、launch 和 config；
6. 确认工作区中是否存在用户未提交的修改；
7. 不得覆盖与当前任务无关的修改。

禁止在未了解现有结构的情况下直接新增模块或更换框架。

## 3.1 OpenSpec 需求开发流程

- 新增功能、改变外部行为/接口、设备协议、配置、安全边界或跨模块数据流时，先在 `openspec/changes/<change-name>/` 建立 OpenSpec change，包含 `proposal.md`、`design.md`、`tasks.md` 和相应的 `specs/<capability>/spec.md`。
- `proposal.md` 写清问题、范围、非目标、受影响能力和风险；`design.md` 写清当前代码依据、架构决策、数据流、线程/生命周期、配置和验证策略；规格增量使用可观察的 GIVEN/WHEN/THEN 场景；任务拆为有验收条件的工作项。
- 用户提出开发需求后，按 OpenSpec 拆解并在同一工作任务中继续实施、验证和同步文档；OpenSpec 是开发过程的一部分，普通新需求不默认停在提案等待二次确认。
- 用户明确要求“先输出方案/确认后再开发”、只读分析或仅撰写文档时，严格遵循该边界；先交付可审查的 OpenSpec 文档，再等待用户对被要求暂停的代码开发明确确认。
- 实施过程中同步维护 `tasks.md`；规格描述目标行为，不能将未实现行为写成当前事实。完成前运行适当验证，并报告验证范围和限制。
- 任务验收后，将已实现的规格增量合并到 `openspec/specs/` 再归档 change；未实现任务不能勾选或提前归档。
- 不改变能力或可观察行为的简单文档、格式和维护工作可按现有规范直接完成。
- 涉及真实机器人运动的开发确认只授权软件工作，不自动构成机器人端部署、真实运动或现场试验授权，仍遵守本文件第 6 节。

## 4. 开发原则

- 优先修改现有模块，不重复创建功能相同的类；
- C++ 代码遵循 C++17；
- 类名使用 PascalCase；
- 函数和变量使用 lowerCamelCase；
- 常量使用 kPascalCase；
- 头文件放入 include/sanding_ui；
- 实现文件放入 sanding_ui/src；
- QML 公共组件放入 qml/components；
- 页面放入 qml/pages；
- 对话框放入 qml/dialogs；
- 中文编写业务注释；
- 不在代码中硬编码设备地址、路径和工艺参数；
- 可配置参数必须进入 config 或 QSettings；
- 新增 QML/资源文件必须在 qml.qrc 中登记，否则运行时不可用；
- 新增或修改功能时，必须同步更新相关文档，保持文档与实现一致：
  - proposal.md（目标/范围/里程碑变化时）；
  - design.md（架构、数据流、接口、线程、配置、安全变化时）；
  - tasks.md（新增/完成/延期/技术债变化时）；
  - README.md（项目结构、功能、编译说明变化时）；
  - 本文档 AGENTS.md（目录结构、开发原则、安全要求、关键实现要点变化时）；
  - 并在「变更记录」登记对应的日期、版本与改动要点。

## 5. 架构边界

- QML 只负责界面显示、输入和轻量交互；
- 设备通信、状态机和算法不得直接写在 QML 中；
- C++ Controller 负责业务协调；
- 相机、机械臂、力传感器通信不得阻塞 UI 线程；
- STEP 解析、点云处理和轨迹规划必须异步执行；
- QML 与 C++ 通过 property、signal、slot 和 Q_INVOKABLE 交互；
- 不允许跨模块直接访问内部成员；
- QML 通过 setContextProperty 暴露的控制器名（如 MachineController）访问 C++，
  新增控制器必须在 main.cpp 注册并同步 QML 调用名。

## 6. 安全要求（运动安全）

涉及机械臂真实运动时必须满足：

- 默认禁止自动执行真实运动；
- 仿真和真实执行必须具有明确模式标识；
- 急停、安全门、通信状态和力值限制必须参与联锁；
- 通信中断时进入安全状态；
- 不得绕过 SafetyController；
- 修改速度、加速度、力值或工作空间限制时必须明确说明；
- 未经确认不得自动发送机械臂运动指令。

## 7. 代码安全要求

- 不得在源码、配置文件、注释或日志中硬编码设备地址、密钥、口令和令牌；
  敏感参数必须进入 config 或环境变量，并加入 .gitignore；
- 打印日志不得输出敏感信息、完整路径或用户隐私数据；
- 对外部输入（文件路径、网络数据包、用户输入、命令行参数）必须校验后再使用，
  不得把未受信内容直接拼接到系统命令执行；
- 对 RVC、OpenCASCADE 等第三方 SDK 的返回值/错误码必须检查，
  失败时给出可定位的错误信息并进入安全状态；
- 反序列化、文件缓存、点云/网格数据读取需做大小和合法性校验，防缓冲区越界；
- 机械臂/力控等通信报文需要完整性或合法性检查，不信任单包数据；
- 涉及真实运动的关键路径必须有 SafetyController 参与，不得绕过；
- 新增网络端口或接口前需确认列入 config 明确配置，并避免与既有端口冲突。

## 8. 关键实现要点

- 控制器接入方式：main.cpp 实例化全部控制器后通过
  `QQmlContext::setContextProperty` 暴露给 QML；Theme/UiMetrics 走 QML 单例；
  StepGeometry 用 `qmlRegisterType` 注册为可实例化类型。
- Qt3D 上下文：App.qml 加载后为 QQuickWindow 设置
  `PersistentOpenGLContext` 与 `PersistentSceneGraph`，避免页面切换或视口隐藏时
  出现 "Failed to make context current"。
- 相机（camera_controller.cpp）：目前唯一接真实硬件模块。pimpl 后端抽象为
  `ICameraBackend`（camera_backend.h），由 device.yaml 的 camera.vendor 选择，
  并可在设备标定页运行时切换品牌（`CameraController.vendor`，仅列出已编译后端，
  切换前断开当前相机并加载对应配置段，选择持久化到 QSettings）：
  - RVC 后端（camera_backend_rvc.cpp）封装 RVC SDK（SystemInit/枚举 GigE、X1/X2 创建），
    支持曝光、增益、单帧/连续采集、PLY 加载与点云预览渲染；
  - ALSON 后端（camera_backend_alson.cpp，SDK 可选）封装 ALSON SDK
    （initLog/discovery/connect/ClassicDeviceController/ParameterManager），
    以 try/catch(ALSON::CommonException) 包裹，异常转错误信息；
    SDK 库位于 resources/alson/lib（从 AlsonViewer AppImage 抽取），
    头文件 alson/classic_client.h 需放置于 resources/alson/include；
  - 连接/采集/加载/保存/断开使用单个 QtConcurrent 任务门闩串行执行，
    品牌切换等当前操作结束后后台关闭并销毁旧后端，旧结果丢弃；正常断开不阻塞 UI。
    RVC 以设备范围校验后的整毫秒曝光与增益填入 X1/X2 CaptureOptions（2D/3D、单曝光）；
    parametersApplied 仅在参数与采集成功后为 true，设备生效仍需现场验证。
  - QtConcurrent::run + QFutureWatcher 后台执行，
    结果回主线程更新属性并发射 cameraError/captureCompleted 等信号；
  - 点云统一为 BackendPointCloud（float XYZ，毫米），图像统一为 BackendImage。
- STEP 解析（step_geometry.cpp）：QtConcurrent::run 后台加载，避免阻塞 UI；
  BRepMesh_IncrementalMesh 三角化并生成法线；按源文件 SHA1 + 版本 + 大小 + 时间戳
  做二进制缓存（*.q3dcache），命中则跳过解析。
- 异步资源加载：加载结果经 QFutureWatcher 回主线程，避免跨线程访问 QML/UI。
- 控制器成熟度：camera、step_geometry、calibration 数学为真实实现；machine 已提供
  `flangePose`/`applyToolFrame` 接口与 EKI 离线连接/反馈/使能请求（真实 EKI 默认关闭，
  机器人确认后才更新状态）；planning/perception/force/recipe/task/logger 仍为骨架/模拟，
  真实 KUKA 运动、力控与工艺执行仍待现场对接。
  safety/execution 已建立软件联锁：默认未知且禁止，main 显式选择演示输入；
  启动/恢复需安全门、急停、示教、通信、力值、严重报警和演示预检共同允许。
  门/急停/示教/通信/力值可经独立接口更新；通信中断与力值超限自动产生配置报警；
  `alarm.yaml` 启动加载并分级，未知报警按 SEVERE 兜底；确认只标记已读，条件恢复后
  才允许显式复位。真实输入超过 `safety.input_timeout_ms` 未更新即视为过期并撤销真实许可。
  异常锁定 ESTOP，输入恢复后仍需显式重置与重新预检，非演示模式始终禁止执行。
- 配置贯通现状：`build/config/{ui,device,alarm}.yaml` 已存在；`ConfigLoader`/
  `ConfigDocument`（config_loader.h/.cpp）提供 env > QSettings > YAML > 默认真实优先级、
  数值范围校验、名称白名单与配置文件大小上限。machine（robot 段）、force
  （force_sensor 段）、planning（sanding/force_sensor/spindle 段）、calibration、
  camera 与 UiMetrics（ui.yaml）均已接线；`alarm.yaml` 由 `SafetyController` 启动加载，
  未知或非法定义使用安全默认。配置缺失使用内置默认并记录提示，非法值拒绝且不写越界值；
  RVC/ALSON 段语义保持不变。

- 视觉体系（V1.12）：`ThemeProvider` 统一颜色、背景层级、语义发光色、文字层级、间距与控件高度；
  `UiMetricsProvider` 读取 `ui.yaml` 的 `fontFamily`/`fontFamilyMono` 并做安装字体回退，主程序设置应用默认字体。
  QML 只读引用 `Theme.*`/`UiMetrics.*`，禁止裸 HEX；间距仅 4/8/12/16/24/32；卡片与按钮实线层数不超过 2；
  动态数值使用等宽字体与固定宽度，`ForceChart` 刷新由 `curveRefreshHz` 驱动。
- RSI 连续轨迹（离线核心，真实运动默认关闭）：新增独立进程 `sanding_rsi_runtime`
  与静态库 `sanding_rsi_core`。`JointTrajectory`/`TrajectoryValidator`/`TrajectorySampler`
  为纯计算（版本化 JSON、NaN/时间/单位/模型校验、全段与插补段位置/速度/加速度/jerk、
  分段五次/三次/线性采样且每周期最多推进一次）；`RsiProtocol` 做有限长度/深度 XML
  编解码与 IPOC 校验；`RsiSession` 管理绑定/来源校验/重复回退/超时故障与回退不自动续跑；
  `RsiSimulator` 为 loopback 模拟 KRC；`RsiRuntimeClient` 用有界长度前缀 IPC 与运行进程
  通信。HMI 侧 `RsiTrajectoryController` 协调导入/准备/启动/停止/复位，默认 `demo`，
  真实模式要求 `SafetyController` 授予绑定来源/期限/会话的真实许可；演示输入不能构造许可。
  真实运动完成仅由运行进程按机器人终点/停止确认报告，和 `finishDemo()`、演示预检与演示
  JSON 完全隔离。device.yaml `rsi` 段默认 `enabled:false` 且不含现场地址/真实限值；
  缺项时真实执行关闭。运行进程与单元测试用 `--simulator`/`RsiSimulator` 离线验证。
  现场 RSI 版本、修正语义、安全输入来源与机器人端工程仍待核实（P0/P5/P6 未完成）。
- EKI 离线核心（项目自定义业务契约，非厂商标准）：`eki_protocol` 做 4 字节大端长度前缀帧、
  受限 XML（禁 DTD/实体、限长/深度）、会话/序号/有限数/轴序/操作 ID/期限校验；
  `eki_session` 在工作线程创建 socket 与定时器，主线程只收队列信号，首帧有效反馈才
  `SYNCHRONIZED`，反馈超时 `STALE`；`eki_simulator` 提供 loopback 机器人与重复 ID 去重。
  操作状态 `REQUESTED → ACCEPTED → RUNNING → COMPLETED/STOPPED`，接受不等于完成；
  重复/迟到确认被忽略，命令超时锁 `FAULT` 且不自动重发。`MachineController` 默认关闭真实
  EKI（`robot.eki.enabled=false`），启用后连接/反馈/使能/禁用/复位均以机器人反馈为准。
  双协议运动所有权、按钮步进、工具读回事务、真实停止/终点映射与现场验收仍待完成。
- 操作流程：`WorkflowController` 协调七步状态，通过控制器信号更新，QML 仅显示和发起操作。
  右侧常驻纵向步骤；刷新不重复动作，回退撤销目标及后续确认；忙碌时禁止回退/重置。
  预检和执行明确为演示，不代表真实运动联锁；JSON 结果明确标记演示，仅在成功落盘后完成。
- 参数面板：位于设备标定标签页，保持只读、绑定控制器值；全局实时监控已移除。
- 设备标定分区（阶段3）：`CalibrationPage` 固定四标签——相机标定（品牌/采集准备/手眼，含
  `Robot3DView`）、机械臂标定（TCP/工具负载/法兰位姿）、机械臂控制（RSI/EKI 连接卡与
  有界步进）、参数面板（只读）；切换标签只切换展示，不连接、不采样、不运动。控制标签经
  `RobotConnectionCard`（qml/components，已在 qml.qrc 登记）只读展示连接状态、反馈、能力与
  禁止原因，运动/使能按钮按能力保持禁用，真实运动接线见后续任务。
- 标定：`CalibrationController` 对 TCP 与手眼维护两类独立会话（各自样本/结果/应用/失效原因），
  标签切换或交替采样不覆盖另一类；结果摘要经 `tcpSampleCount/handEyeSampleCount`、
  `tcpResultReady/handEyeResultReady`、`tcpApplied/handEyeApplied`、`tcpResultSummary/
  handEyeResultSummary`、`tcpInvalidReason/handEyeInvalidReason` 暴露；设备/版本变更经
  `invalidateSession(type, reason)` 与 `notifyDeviceChanged(device, reason)` 使依赖结果失效
  （工具→TCP，相机/基座等共同依赖→两类），步骤为准备→采样→计算→应用。
  手眼支持两种安装方式（`mounting`）：眼在手上（相机随法兰，解 `法兰→相机`）与
  眼在手外（相机固定，解 `基座→相机`），均由 Tsai-Lenz 求解 `AX=XB`（真实数学）。
  法兰位姿经 `MachineController::flangePose()` 读取，标定板位姿经 `setTargetPose()` 配对；
  手眼建议采集 10–15 组（device.yaml `calibration.hand_eye` 段配置 mounting/min/max/threshold）。
  TCP 对话框显示接触点（球心）与各样本到接触点距离，并可设置工具负载（质量/质心，写入 `$LOAD`）。
  两类标定均支持手动输入完整 6 自由度（X/Y/Z/A/B/C）位姿并添加样本，样本集合显示完整 6 自由度；
  手眼另需输入标定板 6 自由度位姿，可一键读取当前法兰位姿。
  `CalibrationDialog` 显示机器人当前位姿与采集数据集合，样本标记真实/演示来源。
  结果 JSON 标记 `mode=demo`；`hardwareValidated` 始终为 false，现场验收以独立记录表达。
  `apply()` 将 TCP 经 `MachineController::applyToolFrame()` 保存为 `$TOOL`（真实下发待 EKI 接线），
  手眼变换仅更新界面指标并发射信号，尚未发布真实 TF。页面经 `CalibrationDialog` 调用。
- Qt 版本：精确使用 5.15.15，各组件同源，独立构建目录；OpenGL 3.2 Core（默认 basic 渲染循环，避免 Scene3D 页面切换冻结）。
  CMake 支持 `SANDING_QT_ROOT` 配置和当前用户 qt515 环境查找；配置时刷新 Qt 组件缓存并统一 qmake。
  QML 缩放表达式直接引用 `UiMetrics.uiScale`，确保窗口变化能触发重新计算。

## 9. 构建与验证

标准构建命令：

```bash
cmake -S . -B build/qt515 \
  -DQt5_DIR=/home/wcq/anaconda3/envs/qt515/lib/cmake/Qt5 \
  -DCMAKE_PREFIX_PATH=/home/wcq/anaconda3/envs/qt515 \
  -DCMAKE_BUILD_TYPE=Release

cmake --build build/qt515 -j4
ctest --test-dir build/qt515 --output-on-failure
```

- 禁止在源码根目录原地构建（CMakeLists.txt 会 FATAL_ERROR）；
- QML 修改后可先用 qmllint 检查语法（Theme/UiMetrics 等上下文属性会被报为未定义，
  属预期，应忽略该类 warning）；
- 修改后需验证 1280×800 布局无遮挡溢出，1024/1920 宽度下正常，无 binding loop。

## 10. 变更记录

| 日期 | 版本 | 说明 |
|------|------|------|
| 2026-08-10 | V1.0 | 初始版本，完整界面框架与 C++ 控制层骨架 |
| 2026-08-10 | V1.1 | 补充目录结构/代码安全要求/关键实现要点；新增 proposal/design/tasks 文档 |
| 2026-09-09 | V1.2 | 七步操作流程右置及状态协调；参数移入设备标定；升级 Qt 5.15.15，增加流程和布局测试 |
| 2026-09-09 | V1.2.1 | 修复旧 Qt Creator 构建入口的 Qt 查找与混合组件缓存，保留配置和数据 |
| 2026-09-09 | V1.3 | 相机后端抽象（方案B）：新增 ICameraBackend + RVC/ALSON 双后端，按 camera.vendor 切换；ALSON 后端在 SDK 找到时启用 |
| 2026-09-10 | V1.4 | 新增 CalibrationController 与 CalibrationDialog：TCP 四点法拟合、手眼 Tsai-Lenz AX=XB 求解（眼在手上/眼在手外）、MachineController 法兰位姿与 $TOOL 接口，样本门槛 10–15（device.yaml calibration 段）；对话框显示机器人位姿与采集数据集合，TCP 显示接触点并设置工具负载（$LOAD）；修复 FilePickerDialog parentFolder 属性调用 |
| 2026-09-10 | V1.4.1 | 修复标定对话框首次打开时内容塌缩/步骤溢出（中部面板给定高度并填充）；新增对话框布局回归检查 |
| 2026-09-10 | V1.4.2 | 标定对话框支持手动输入完整 6 自由度位姿并添加样本（手眼含标定板位姿、可读取当前法兰位姿），样本集合显示完整 6 自由度；固定法兰/标定板标签宽度使两行输入框对齐 |
| 2026-09-10 | V1.4.3 | 修复 TCP 标定输入面板高度不足导致输入框被下边框裁切（改为按内容自适应高度）；布局回归检查覆盖 TCP/手眼两种模式 |
| 2026-09-10 | V1.4.4 | 修复标定输入框数值被垂直裁切（去除 TextField 默认上下内边距并垂直居中） |
| 2026-09-10 | V1.5 | 设备标定页新增相机品牌运行时切换（CameraController.vendor，仅列已编译后端，切换前断开并加载对应配置，QSettings 持久化），适配不同品牌 3D 结构光相机 |

| 2026-09-28 | V1.6 | 修复 TCP 位姿约束与残差、标定来源/结果失效、相机串行生命周期、演示执行联锁及 RVC 曝光增益传递；增加离线回归，真实硬件仍待验收 |
| 2026-09-29 | V1.6.1 | 明确 OpenSpec 变更撰写、拆解、实施、验证与归档流程，并保留用户要求先确认时的暂停边界 |
| 2026-09-29 | V1.7 | 实现 KUKA RSI 连续轨迹离线核心（关节轨迹/受限协议/UDP 会话/独立运行进程与 loopback 模拟/真实许可隔离）；真实运动默认关闭，现场适配与机器人端工程待确认 |
| 2026-10-09 | V1.8 | 设备标定页拆为相机/机械臂标定/机械臂控制/参数四标签；CalibrationController 改为 TCP 与手眼独立会话并提供摘要与 `invalidateSession`/`notifyDeviceChanged` 失效接口；新增 `RobotConnectionCard` 并登记 qml.qrc；对应 OpenSpec change `separate-calibration-and-add-dual-protocol-robot-control` 阶段3，EKI/安全/按钮接线与现场验证仍待办 |
| 2026-10-23 | V1.9 | 建立 V1.8 开发基线提交与 `.gitignore`（忽略构建产物、本地 IDE 与厂商 SDK 二进制，保留 build/config）；新增统一 `ConfigLoader`/`ConfigDocument`，接通机器人/力传感器/主轴/工艺/UI 参数并校验范围与路径；新增配置优先级、回退与白名单回归；`centralize-device-configuration` 完成并归档 |
| 2026-10-23 | V1.10 | 接通安全联锁：门/急停/示教/通信/力值独立输入，`alarm.yaml` 分级加载与未知报警 SEVERE 兜底，确认只读/显式复位，真实输入时效监视与许可撤销，工作流阻断原因显示，执行层急停安全通道锁存；新增四项安全回归；`activate-safety-interlock` 完成并归档 |
| 2026-10-23 | V1.11 | 新增 EKI 离线核心：长度前缀帧/受限 XML、固定工作线程会话、loopback 模拟器、操作 ID 与接受/运行/完成/停止确认、重复拒绝与超时不重发；`MachineController` 接通 EKI 连接/反馈/使能请求，真实控制默认关闭；新增 `tst_eki` 与门面集成回归 |
| 2026-10-23 | V1.12 | 落地赛博工业暗黑风视觉体系：`Theme` 新增背景层级/语义色/间距/高度/字体令牌，卡片与按钮降为两层，QML 裸色值全部替换，间距仅用 4/8/12/16/24/32，顶栏 48/底栏 56/标准控件 32；新增令牌、QML 扫描与三档布局回归 |

> 更新约定：新增/修改代码后，在本表追加一行，记录日期、版本与改动要点。

## 11. 相关文档

- `README.md`：项目与编译说明
- `openspec/config.yaml` 与 `openspec/changes/`：功能提案、设计、行为规格和开发任务；RSI 方案见 `openspec/changes/add-kuka-rsi-trajectory-control/`
- `proposal.md`：项目提案（背景、目标、范围、里程碑、验收）
- `design.md`：系统设计（三层架构、数据流、线程、配置、安全）
- `tasks.md`：任务清单（已完成/待办/技术债）
- `sanding_ui/代码说明.md`：代码级模块与实现说明
- `机械臂免示教打磨软件操作界面设计说明书_V1.0.md`：UI 设计说明书
