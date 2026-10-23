# 机械臂免示教打磨系统 — 系统设计

> 版本 V1.0　|　日期 2026-08-10　|　状态：设计基线

## 1. 总体分层架构

系统分为三层，遵循严格边界（见 `AGENTS.md` 架构边界）：

```text
┌──────────────────────────────────────────────────────────────┐
│ QML 界面层（App.qml / components / pages / dialogs）          │
│   负责显示、输入、轻量交互；不得写设备通信/状态机/算法          │
└───────────────▲──────────────────────────────────────────────┘
                │ property / signal / slot / Q_INVOKABLE
┌───────────────┴──────────────────────────────────────────────┐
│ C++ 控制器层（*Controller / Manager）                         │
│   负责业务协调、状态维护、异步任务编排                          │
└───────────────▲──────────────────────────────────────────────┘
                │ QtConcurrent / QFutureWatcher / pimpl
┌───────────────┴──────────────────────────────────────────────┐
│ 能力后端：RVC SDK、海康 MVS、OpenCASCADE、KUKA/PLC/力控、ROS2  │
└──────────────────────────────────────────────────────────────┘
```

## 2. 控制器接入契约

`src/main.cpp` 实例化全部控制器后，通过 `QQmlContext::setContextProperty` 暴露给 QML：

| QML 名称 | C++ 类型 | 模块 | 成熟度 |
|---|---|---|---|
| `MachineController` | `MachineController` | 机器人 | 骨架 |
| `CameraController` | `CameraController` | 相机（RVC/ALSON 后端） | 真实 |
| `PerceptionController` | `PerceptionController` | 感知 | 骨架 |
| `PlanningController` | `PlanningController` | 规划 | 骨架 |
| `ForceController` | `ForceController` | 力控 | 骨架 |
| `ExecutionController` | `ExecutionController` | 执行 | 骨架 |
| `CalibrationController` | `CalibrationController` | 标定 | 真实（TCP 四点法 / 手眼 AX=XB） |
| `SafetyController` | `SafetyController` | 安全 | 演示软件联锁，真实 I/O 未接入 |
| `RecipeManager` | `RecipeManager` | 工艺配方 | 骨架 |
| `TaskManager` | `TaskManager` | 任务 | 骨架 |
| `Logger` | `Logger` | 日志 | 骨架 |
| `Theme` | `ThemeProvider` | 视觉主题 | QML 单例 |
| `UiMetrics` | `UiMetricsProvider` | 缩放 | QML 单例 |
| `SandingUi.Geometry 1.0` | `StepGeometry` | Qt3D 几何 | qmlRegisterType |

- 新增控制器必须在 `main.cpp` 注册，并同步 QML 调用名；
- Theme/UiMetrics 走 QML 单例（`singleton` / `create`）；
- StepGeometry 注册为可实例化 QML 类型。

## 3. 关键数据流

### 3.1 工件扫描 → 感知 → 规划 → 执行

```text
扫码/触发采集 → CameraController 采点云(PLY)
  → PerceptionController 滤波/工件定位/区域识别
  → PlanningController 工艺路径生成/轨迹统计
  → SimulationPage 仿真预检
  → ExecutionController 状态机下发执行
  → Robot 运动 + ForceController 力控 + SafetyController 联锁
  → RecordPage/Recipe/Task 保存与追溯
```

### 3.2 STEP 模型加载（异步）

```text
STEP 文件
  → 后台线程(QtConcurrent) OpenCASCADE 读取 Shape
  → BRepMesh_IncrementalMesh 三角化(4mm/0.5rad)
  → 计算三角面法线
  → 生成 position+normal 顶点缓冲
  → QFutureWatcher 回主线程更新 Qt3D QBuffer
  → GeometryRenderer 绘制
```

二进制缓存：`~/.cache/<org>/<app>/step_geometry/*.q3dcache`
校验因子：格式版本 + 源文件 SHA1 + 大小 + 最后修改时间 + 三角面数；任一不匹配自动重建。

### 3.3 相机（多厂商后端抽象）

`CameraController` 持有 `std::unique_ptr<ICameraBackend>`，由 `device.yaml` 的 `camera.vendor`
通过工厂创建，QML 契约不变；设备标定页可在运行时切换品牌（`vendor` 属性可写）：
切换前断开当前相机、加载对应厂商配置段并重建后端，选择经 QSettings 持久化，
下次启动优先于 device.yaml；仅列出当前编译包含的后端。

- 后端接口 `ICameraBackend`（`camera_backend.h`）隔离第三方符号，提供
  `init/connect/capture/setExposure/setGain/savePointCloud/loadPointCloud`；
- RVC 后端（`camera_backend_rvc.cpp`）：SystemInit / 枚举 GigE / X1/X2 / 固件校验；
- ALSON 后端（`camera_backend_alson.cpp`，SDK 可选）：initLog / discovery / connect /
  ClassicDeviceController / ParameterManager，异常转错误码；
- 点云统一为 `BackendPointCloud`（float XYZ，毫米），图像统一为 `BackendImage`；
- 连接/采集/加载/保存经 `QtConcurrent::run` + `QFutureWatcher` 后台执行，
  主线程更新属性并发射 `cameraError`/`captureCompleted`；
- 错误统一经 `cameraError(code, message)` 上报；ALSON 异常不穿过 UI 线程。

### 3.4 标定（TCP / 手眼）

`CalibrationController` 维护 TCP 与手眼两类独立会话（各自样本/结果/应用状态与失效原因），
标签切换或交替采样不覆盖另一类；设备/版本变更经 `invalidateSession(type, reason)` 与
`notifyDeviceChanged(device, reason)` 使依赖结果失效（工具→TCP，相机/基座等→两类）。
两类标定步骤统一为「准备 → 采样 → 计算 → 应用」，由 `CalibrationDialog` 调用，不直接操作设备：

- **TCP 标定**：按完整位姿约束 `R_i·TCP+p_i=c` 求 TCP 平移与接触点，使用带列主元
  Householder QR 拒绝秩不足/近退化姿态；误差为各样本工具尖端位置的三维 RMS（毫米）。
  仅计算 TCP 平移；输出 A/B/C=0 是演示工具方向占位，不是方向标定结果。
- **手眼标定**：采集法兰位姿 `F`（基座→法兰）与标定板位姿 `T`（相机→标定板），
  由 `F X = Z T` 得 `A X = X B`，用 Tsai-Lenz 线性法求解 `X`（法兰→标定板），
  再取 `Z = F X T^{-1}` 均值得基座→相机；残差由 `Z^{-1} F X T^{-1}` 与单位阵偏差计算。
  法兰位姿经 `MachineController::flangePose()` 读取，标定板位姿经 `setTargetPose()` 配对。
- 样本门槛与误差阈值来自 `device.yaml` 的 `calibration` 段；手眼建议 10–15 组。
- 两类标定均支持手动输入完整 6 自由度位姿添加样本；手眼需同时输入标定板位姿，
  界面可一键读取当前法兰位姿，样本集合显示完整 6 自由度。
- 结果经 `QSaveFile` 原子写为本地 JSON；`hardwareValidated` 始终为 false；sampleData 逐项记录 synthetic/manual/feedback 来源。
- 应用：TCP 经 `MachineController::applyToolFrame()` 保存为 `$TOOL`（真实 EKI 下发待接线），
  工具负载经 `applyToolLoad()` 保存为 `$LOAD`（质量 kg + 质心 mm）；TCP 结果含接触点（球心）
  与半径，界面显示接触点及各样本到接触点距离。
  手眼结果发射 `calibrationApplied`，真实 TF 发布待接线。

### 3.5 EKI 连接与操作确认

`MachineController` 作为机器人业务门面，EKI 仅负责传输/编解码/确认：

- 传输为 TCP 流 + 4 字节大端长度前缀；`EkiFramer` 处理拆包/粘包并限制单帧与缓冲。
- `EkiProtocol` 解析受限 XML（禁 DTD/实体、限深/限长），校验会话、序号、轴序、
  有限数值、操作 ID/状态、命令期限与工具参数；未知字段不参与控制。
- `EkiSession` 在固定工作线程创建 socket 与定时器，主线程只接收队列信号；
  TCP 建立只进入 `WAITING_PEER`，收到有效反馈才 `SYNCHRONIZED`；反馈停止进入 `STALE`。
- 操作状态 `REQUESTED → ACCEPTED → RUNNING → COMPLETED/STOPPED`；接受不代表完成。
  重复 ID 拒绝、迟到确认忽略、命令超时锁 `FAULT` 且不自动重发；停止请求优先。
- `robot.eki.enabled` 默认 false；连接、反馈、使能/禁用/复位均以机器人反馈为准。
  双协议运动所有权、按钮步进、工具读回事务与真实停止/终点映射仍待后续阶段。

## 4. 线程与生命周期

- 相机：单个 operation watcher 和主线程 busy 门闩覆盖任务启动到结果应用；每次只允许一个 SDK 操作。
  断开/切换停止连续采集，标记关闭意图，在途操作结束后丢弃旧结果并后台释放后端。
  正常断开不调用 waitForFinished；仅对象析构等待在途任务，SDK 永久不返回时退出仍可能等待。
  参数在主线程保存为期望值，后台采集前设置、检查返回值；厂商品牌与配置段同步恢复。
- STEP 解析：`QtConcurrent::run` 后台执行，`QFutureWatcher` 回主线程更新；
- 加载结果：所有资源加载回主线程后再触碰 QML/UI，禁止跨线程访问；
- Qt3D 上下文：App.qml 加载后设置 `PersistentOpenGLContext` + `PersistentSceneGraph`，
  避免页面切换/视口隐藏时出现 `Failed to make context current`；
- 标定页首次显示才创建 Scene3D，创建后常驻可隐藏。

## 5. 配置体系

配置文件位于 `build/config/*.yaml`：

| 文件 | 内容 |
|------|------|
| `ui.yaml` | 主题、语言、字体与等宽字体、设计基准、缩放范围、窗口、3D 渲染、启动项 |
| `device.yaml` | 机器人（含 `robot.eki`）、相机、力传感器、主轴、工艺（sanding）、安全（safety）、标定、RSI |
| `alarm.yaml` | 报警代码、等级、标题、详情与处理建议（`SafetyController` 启动加载） |

约束：设备地址、端口、工艺参数一律进 config/QSettings；禁止在代码硬编码。

实现（V1.9）：`ConfigLoader`/`ConfigDocument` 统一文件查找与读取，优先级为
环境变量 > QSettings > YAML > 内置安全默认。`MachineController` 读取 `robot` 段
（地址、端口、协议、心跳），`ForceController` 读取 `force_sensor`（地址、端口、
目标/最大力），`PlanningController` 读取 `sanding`、`force_sensor` 与 `spindle`，
`CalibrationController` 读取 `calibration`，`CameraController` 读取 `camera`，
`UiMetricsProvider` 读取 `ui.yaml`。数值读取带范围校验，非法值拒绝并记录提示；
配方名与任务 ID 采用白名单。`alarm.yaml` 由 `SafetyController` 启动加载，未知报警按
SEVERE 处理；`device.yaml` 的 `safety` 段配置真实输入时效与报警代码。

## 6. 安全设计

### 6.1 运动安全（联锁）

- 默认禁止自动执行真实运动；仿真/真实须有明确模式标识；
- 急停、安全门、通信状态、力值限制参与联锁，通信中断进入安全态；
- 不得绕过 `SafetyController`；关键路径必须由它参与；
- 修改速度/加速度/力值/工作空间限制需明确说明并确认。

实现（V1.10）：安全门、急停、示教、通信、力值提供独立输入接口；通信中断与力值超限
自动产生配置报警；`alarm.yaml` 分级加载，未知报警按 SEVERE 兜底；确认仅标记已读，
条件恢复后显式复位才清除；工作流关键步骤统一经 `requireStep` 校验并显示
`safetyBlockReason`；真实输入超过 `safety.input_timeout_ms` 未更新即过期并撤销许可；
执行层主动急停通知安全控制器，安全联锁导致的停止不回写急停输入。

### 6.2 代码安全

- 不在源码/配置/注释/日志硬编码地址、密钥、口令、令牌；敏感参数入 config/环境变量并加入 `.gitignore`；
- 日志脱敏，不打印敏感信息、完整路径、用户隐私；
- 外部输入（文件路径、网络包、用户输入、命令行参数）校验后再用，不拼接进系统命令；
- 检查 RVC/OpenCASCADE 第三方返回值，失败给可定位错误并进入安全态；
- 反序列化/缓存/点云/网格读取做大小与合法校验，防缓冲区越界；
- 通信报文做完整性/合法性校验，不信任单包数据；
- 新端口/接口先列入 config，避免端口冲突。

## 7. 目录结构

```text
Robotic_arm_Pro/
├── CMakeLists.txt / package.xml / launch/sanding_ui.launch
├── include/sanding_ui/          # 14 个 C++ 头文件
├── sanding_ui/
│   ├── src/                     # 13 个 C++ 源文件
│   ├── qml/                     # App.qml + 15 组件 + 8 页面 + 4 对话框
│   ├── images/  ·  qml.qrc
├── build/config/{ui,device,alarm}.yaml
├── README.md / AGENTS.md
├── proposal.md / tasks.md
└── 机械臂免示教打磨软件操作界面设计说明书_V1.0.md
```

## 8. 相关文档

- `AGENTS.md`：开发规范、架构边界、安全要求、关键实现要点
- `proposal.md`：立项背景、目标、范围、里程碑、验收
- `tasks.md`：任务清单
- `sanding_ui/代码说明.md`：代码级模块与实现说明

## 9. 七步操作流程与 Qt 升级（2026-09-09 V1.2）

`WorkflowController` 在 main.cpp 注册，订阅 Camera/Perception/Planning/Execution/Safety/Task 的信号。
`steps/currentStep/message/busy/canGoBack` 向 QML 提供只读状态，`pageRequested` 负责定位业务页面。
步骤完成取决于有效点云、处理结果、生成结果、显式演示确认、执行演示完成事件和 JSON 提交成功，
不取决于当前浏览页面。返回已完成页面只导航；回退撤销目标及下游状态，清除相应感知/轨迹结果。
刷新重新校验已确认的数据，不重放硬件操作、不将旧点云恢复为已确认扫描。
参数变化清除轨迹及后续确认，新采集清除区域及后续确认，任务变化重置流程。

预检确认和执行仅为演示路径；`finishDemoExecution` 是手动结束演示接口，不作为真实机器人反馈。
SafetyController 状态异常使流程确认失效；真实 KUKA、PLC 和力控闭环仍属待办。
演示结果采用 QSaveFile 原子写入，仅接受本地文件 URL，失败不更新完成状态；不包含操作员隐私或路径。

参数移入 CalibrationPage 的可滚动标签页，模型实例保留；不新增参数默认值或真实写入设备行为。
Qt 5.15.15 精确版本检查、同环境 C++/字体运行库、OpenGL 3.2 Core（默认 basic 渲染循环，避免 Scene3D 页面切换冻结） 和独立资源复制保证升级后的构建路径。
QML 缩放直接引用 `UiMetrics.uiScale`，避免仅调用 C++ scaled() 时尺寸变化未触发绑定更新。

Qt 查找修复（V1.2.1）：在 find_package 前清除 `Qt5<组件>_DIR` 缓存，
由选中的 Qt5Config 重新定位全部组件，避免旧 Core/Gui 等优先命中系统版本。
通过 `SANDING_QT_ROOT`（CMake 缓存/环境变量）指定安装根目录；额外搜索当前 Conda 环境及用户的 qt515 环境。
配置成功后将 `QT_QMAKE_EXECUTABLE` 同步为 `Qt5::qmake`，保留精确版本检查。

## 9.1 视觉设计体系（2026-10-23 V1.12）

- `ThemeProvider` 为颜色、背景层级、语义发光色、文字层级、间距与控件高度的单一来源；旧属性保留并映射，QML 不写裸 HEX。
- 背景层级：`bgCanvas` → `bgCardTop/Bottom` → `bgSlot` → `bgHudOverlay`，层级优先由明度差表达。
- 语义色：`primaryCyan`、`successGreen`、`warningAmber`、`dangerRed`，各自派生 15% 弱底与 45% 边框。
- 卡片与按钮最多两层实线结构；装饰高光/角标为无边框元素，不计入实线层数。
- 间距仅 4/8/12/16/24/32；顶栏 48、底栏 56、面板标题 36、标准控件 32、主控 36。
- `UiMetricsProvider` 读取 `ui.yaml` 的 `fontFamily`/`fontFamilyMono`，按安装字体回退；主程序设置应用默认字体。
- 动态数值使用等宽字体与 `TextMetrics` 固定宽度；Qt 5.15 无 `font.features`，`tnum` 以等宽回退实现。
- `ForceChart` 刷新由 `UiMetrics.curveRefreshHz` 驱动。
- 回归：`themeTokensAndContrast`、`qmlUsesDesignTokens`（裸色值/间距扫描）、`uiLayouts` 标准高度与三档布局。

## 变更记录

| 日期 | 版本 | 内容 |
|------|------|------|
| 2026-09-09 | V1.2 | 新增 WorkflowController 状态协调与七步交互；参数入口迁移；Qt 5.15.15 和运行依赖调整 |
| 2026-09-09 | V1.2.1 | Qt 安装目录查找、组件缓存刷新及 qmake 一致性修复 |
| 2026-09-10 | V1.4 | 新增 CalibrationController 与 CalibrationDialog：TCP 四点法（接触点/工具负载）、手眼 Tsai-Lenz AX=XB（眼在手上/外）、MachineController 法兰位姿/$TOOL/$LOAD 接口、样本门槛 10–15 |
| 2026-09-10 | V1.4.2 | 标定支持手动输入完整 6 自由度位姿（手眼含标定板）并显示完整 6 自由度样本集合 |
| 2026-09-10 | V1.5 | 相机品牌运行时切换：CameraController.vendor 可写，断开并重建后端、加载厂商配置、QSettings 持久化；设备标定页选择 UI |

| 2026-09-28 | V1.6 | 修复 TCP 位姿约束与残差、标定来源/结果失效、相机串行生命周期、演示执行联锁及 RVC 曝光增益传递；增加离线回归，真实硬件仍待验收 |
| 2026-10-09 | V1.8 | 设备标定页拆为相机/机械臂标定/机械臂控制/参数四标签；CalibrationController 改为 TCP/手眼独立会话并支持设备变更失效；新增 RobotConnectionCard；对应 OpenSpec change 阶段3，EKI/安全/现场验证待办 |
| 2026-10-23 | V1.12 | 赛博工业暗黑风视觉体系：令牌集中、组件降层、8px 栅格、字体回退、数值防抖与 QML 扫描回归 |

## V1.6 联锁与数据可信度

- SafetyController 默认 UNKNOWN，只有 main 显式 setDemoMode(true) 才初始化模拟安全输入。
  updateInputs 接收安全门/急停/示教/通信与力值及上限；非有限力值或非法上限均阻断。
  executionAllowed 还要求无活动报警；确认报警不清除它，复位需输入恢复。
- ExecutionController 独立检查 safety 与演示预检授权；start/resume/finish/retract 都有状态门禁。
  联锁丢失将 RUNNING/PAUSED 锁定 ESTOP，普通 stop/resume 不能解除；流程重新开始执行显式复位，
  并撤销原预检。真实模式始终禁止，本次没有接入 PLC、KUKA 或力传感器通信。
- 未调整既有速度、加速度、力值或工作空间限值；只拒绝非有限/非正速度倍率等非法输入。
- 标定样本变动清除旧计算、接触点和 applied；输入拒绝 NaN/Inf，手眼数量受 maxSamples 约束。
  合成样本仍为既有演示入口，不作为真实反馈；sampleData 中来源不用于推导硬件验收。
- RVC 曝光 UI 单位 us，SDK 为整数 ms：拒绝非 1000 us 整数倍；按设备范围查询校验曝光和增益，
  传入 CaptureOptions 的 2D/3D 参数，单曝光（hdr_exposure_times=0）；参数/采集失败均不报告成功。
  断开与品牌切换清除旧点云，防止显示与后端保存数据不一致。

## 10. OpenSpec 功能增量：KUKA RSI 连续轨迹控制

机器人通信、轨迹规划及执行此前未接入真实 KUKA。KR C5 / KSS 9.2.2 的连续轨迹方案按 OpenSpec 拆分到 [change 目录](openspec/changes/add-kuka-rsi-trajectory-control/)，包含 proposal、design、行为规格和阶段任务。

离线核心（2026-09-29 实现，真实运动默认关闭）：

- 新增静态库 `sanding_rsi_core`（`joint_trajectory` / `rsi_protocol` / `rsi_session` / `rsi_simulator` / `rsi_config_loader` / `rsi_runtime_client` / `rsi_ipc`）与独立进程 `sanding_rsi_runtime`。
- `JointTrajectory` 以版本化 JSON（机器人/关节顺序/单位/工具与坐标版本/SHA-256）描述六轴关节时间轨迹；解析拒绝 NaN/Inf、时间倒序、超限点数与内容校验不符；`TrajectoryValidator` 校验全段与插补段位置/速度/加速度/jerk 与起点容差；`TrajectorySampler` 做分段五次/三次/线性插值。
- `RsiProtocol` 做有限长度/深度 XML 编解码、来源/字段/数值/IPOC 校验；`RsiSession` 管理绑定、同步、重复/回退/超时故障与指标；每个有效周期最多推进一次采样，不补发不追赶。
- `RsiSimulator` 为 loopback 模拟 KRC，`--simulator` 可在无硬件下验证周期请求/回复与停止确认。
- HMI 侧 `RsiTrajectoryController` 协调导入/准备/启动/停止/复位，默认 `demo`；`SafetyController` 新增与演示输入隔离的真实运动许可（来源/期限/会话绑定），演示输入不能构造许可。真实轨迹完成只由运行进程按机器人终点/停止确认报告，与 `finishDemo()` 和演示结果 JSON 完全隔离。
- `device.yaml` 新增 `rsi` 段，默认 `enabled:false` 且不含现场地址与真实限值；缺项或档案不匹配时真实执行关闭。
- 回归：`tests/tst_rsi.cpp` 覆盖协议/轨迹/校验/采样/会话超时/重复 IPOC/loopback 端到端与配置读取；`tests/tst_workflow.cpp` 增加真实许可门禁。

未完成：现场 RSI 版本/修正语义/安全输入来源核实、机器人端工程、目标机时序与真实运动试验（P0/P5/P6）。
