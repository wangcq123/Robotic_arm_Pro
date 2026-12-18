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
| `PerceptionController` | `PerceptionController` | 感知 | 实际点云预处理与候选区域；配准待做 |
| `PlanningController` | `PlanningController` | 规划 | 离线路径/姿态/关节/联合预检；真实下发关闭 |
| `OfflineController` | `OfflineController` | 离线交互协调 | 参数/模型/碰撞/定时仿真/工程/驱动/执行/质量/验收离线面板 |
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
  仅计算 TCP 平移；结果显式标注 `orientationAvailable=false`，A/B/C 的占位 0 不作为工具方向。
- **手眼标定**：采集法兰位姿 `F`（基座→法兰）与标定板位姿 `T`（相机→标定板），
  由 `F X = Z T` 得 `A X = X B`，用 Tsai-Lenz 线性法求解 `X`（法兰→标定板），
  再取 `Z = F X T^{-1}` 均值得基座→相机；残差由 `Z^{-1} F X T^{-1}` 与单位阵偏差计算。
  法兰位姿经 `MachineController::flangePose()` 读取，标定板位姿经 `setTargetPose()` 配对。
- 样本门槛与误差阈值来自 `device.yaml` 的 `calibration` 段；手眼建议 10–15 组。
- 采集 `addSample()` 只接受 `MachineController::flangePose()` 的有效反馈；读取失败发出
  `NO_REAL_POSE` 并拒绝采样，不静默合成。离线演示只能走显式入口 `addDemoSample()`，
  来源记为 `synthetic`，并受同一最大样本数约束。
- 两类标定均支持手动输入完整 6 自由度位姿添加样本；手眼需同时输入标定板位姿，
  界面可一键读取当前法兰位姿，样本集合显示完整 6 自由度。`setTargetPose`/`clearTargetPose`
  发出状态信号，界面据此刷新待配对状态。
- 结果经 `QSaveFile` 原子写为本地 JSON；`hardwareValidated` 始终为 false；sampleData 逐项记录 synthetic/manual/feedback 来源。
- 应用：TCP 经 `MachineController::applyToolFrame()` 保存为 `$TOOL`（真实 EKI 下发待接线），
  工具负载经 `applyToolLoad()` 保存为 `$LOAD`（质量 kg + 质心 mm）；TCP 结果含接触点（球心）
  与半径，界面显示接触点及各样本到接触点距离，并显示姿态不可用说明。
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
  首页与标定页等多个加载任务通过互斥锁串行进入 OpenCASCADE，解析本身不阻塞 UI。
- 加载结果：所有资源加载回主线程后再触碰 QML/UI，禁止跨线程访问；
- Qt3D 上下文：App.qml 加载后设置 `PersistentOpenGLContext` + `PersistentSceneGraph`，
  避免页面切换/视口隐藏时出现 `Failed to make context current`；
- 首页启动创建三维视口，标定页首次显示才创建 Scene3D；创建后均常驻可隐藏。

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
├── include/sanding_ui/          # C++ 头文件（含 offline_pipeline/planning_ui_support/engineering_support/offline_controller）
├── sanding_ui/
│   ├── src/                     # C++ 源文件（含上述离线实现与控制器）
│   ├── qml/                     # App.qml + 组件 + 8 页面 + 对话框（含离线参数/模型/碰撞/仿真/质量/执行/工程/驱动/验收面板）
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
- 间距仅 4/8/12/16/24/32；顶栏 56、底栏 32、面板标题 36、标准控件 32、主控 36。
- `UiMetricsProvider` 读取 `ui.yaml` 的 `fontFamily`/`fontFamilyMono`，按安装字体回退；主程序设置应用默认字体。
- 动态数值使用等宽字体与 `TextMetrics` 固定宽度；Qt 5.15 无 `font.features`，`tnum` 以等宽回退实现。
- `ForceChart` 刷新由 `UiMetrics.curveRefreshHz` 驱动。
- 回归：`themeTokensAndContrast`、`qmlUsesDesignTokens`（裸色值/间距扫描）、`uiLayouts` 标准高度与三档布局。

## 9.2 工业控制台视觉与布局风格（2026-10-26 V1.13）

本节是 HMI 的风格基线，参考 `code_artifact.html` 的高密度工业控制台，并以当前 QML 实现为准。新增页面和组件应复用本节规则，而不是复制原型中的模拟业务。

### 9.2.1 设计原则

1. **任务优先**：三维工作区是首页视觉中心；设备、工艺和安全信息围绕它组织。
2. **高信息密度但不堆叠**：用卡片分区、对齐和明度差建立层级，不用多层霓虹边框填充空间。
3. **一眼识别状态**：正常为绿、离线/待机为琥珀、故障/急停为红；颜色不能作为唯一信息，必须同时有文字或符号。
4. **数据可信**：只展示控制器已有数据；无反馈显示 `--`、未连接、未配置或无有效反馈。演示曲线持续标明“演示/非实时传感器数据”。
5. **真实与演示分离**：禁止为了视觉效果虚构 PLC、存储、RSI 周期、硬件精度、在线率或运动完成状态。

### 9.2.2 色彩令牌

颜色只在 `ThemeProvider` 定义，QML 通过 `Theme.*` 只读引用，禁止新增裸 HEX。

| 令牌 | 色值 | 用途 |
|---|---|---|
| `bgCanvas` / `bgSlot` | `#070D17` | 窗口、视口、数值槽底层 |
| `bgCardTop` | `#0E1A2B` | 卡片与面板主背景 |
| `bgCardBottom` | `#0A1422` | 顶栏、导航和渐变终点 |
| `bgElevated` | `#162842` | 悬浮、悬停、图标槽 |
| `bgHudOverlay` | 90% 不透明蓝黑 | 三维视口悬浮工具层 |
| `primaryBlue` | `#00A8FF` | 主按钮、激活背景 |
| `primaryCyan` | `#00E5FF` | 当前步骤、关键读数、焦点 |
| `successGreen` | `#00E676` | 正常、就绪、有效反馈 |
| `warningAmber` | `#FFB300` | 离线、待机、演示和预警 |
| `dangerRed` | `#FF1744` | 故障、急停、联锁阻断 |
| `borderMuted` | `#1E3452` | 默认边框、网格和分割线 |
| `textTitle` | `#F0F6FC` | 标题和主要文字 |
| `textBody` | `#C4D9ED` | 正文和指标值 |
| `textLabel` | `#8B9EB7` | 辅助标签 |
| `textUnit` | `#6686A8` | 禁用、单位和弱提示 |

语义色的 Soft/Border 派生令牌继续用于弱底和边框。危险色不得用于装饰；正文与卡片背景的对比度保持 WCAG AA 4.5:1 以上。

### 9.2.3 字体、数字与图标

- 中文/界面字体使用 `UiMetrics.fontFamily`，数据、时间、协议状态和动态数值使用 `UiMetrics.fontFamilyMono`。
- 面板标题 12–15px、正文/按钮 12–14px、辅助信息 11px、页面主标题 18–20px，均乘 `UiMetrics.uiScale`。
- 动态数值采用等宽字体和固定或省略容器，避免位数变化推动相邻控件。
- 图标用于辅助识别，不替代设备名、状态或危险操作文字。

### 9.2.4 间距、圆角和控件

- 间距只使用 `4/8/12/16/24/32`；主区间距和页面边距为 12，卡片内边距为 12，紧凑组件间距为 4 或 8。
- 卡片圆角 6、按钮圆角 4、状态胶囊使用半高圆角；边框默认 1px。
- 顶栏 56、底栏 32、面板标题 36、标准控件 32、主控 36；同一行控件等高。
- 主按钮使用 `primaryBlue` 实色高亮，次按钮使用弱底和边框；禁用态降低透明度并保留可辨识文字。
- 卡片与按钮实线嵌套不超过两层，优先用背景明度差而非光晕描边表达层级。

### 9.2.5 全局信息架构

```text
┌──────────────────── 顶部 56：品牌 / 任务 / 标题 / 操作员与时间 ────────────────────┐
├──────────┬──────────────────────────────────────────────────────────────────────┤
│ 左侧导航 │ 横向七步向导：完成 / 当前 / 不可用 + 刷新 / 回退 / 重新开始            │
│ 8 个模块 ├──────────────────────────────────────────────────────────────────────┤
│          │ 中央业务页面 StackLayout                                              │
├──────────┴──────────────────────────────────────────────────────────────────────┤
│ 底部 32：演示/阻断原因 + 安全门 / 急停 / 机器人通信 / 安全等级                     │
└──────────────────────────────────────────────────────────────────────────────────┘
```

- 七步流程只在中央顶部出现一次，不再使用右侧常驻重复栏；所有页面共享同一 `WorkflowController.steps`。
- 点击步骤只调用既有工作流导航；刷新不重放设备动作，回退撤销下游结果，重新开始仍需二次确认。
- 底栏优先显示联锁阻断原因；不再显示没有数据来源的网络、存储或 PLC 指示。

### 9.2.6 首页布局

- 主区约为 **7:5**：左侧 `Robot3DView` 三维工作区和任务/自检工具栏，右侧机械臂、相机、力控、主轴 2×2 状态矩阵。
- 底部约为 **5:7**，基准高度 200：左侧任务、配方、力值、轨迹与执行进度，右侧演示力控曲线。
- 设备卡由图标、设备名、高对比状态胶囊和 2×2 指标组成。安全门和急停合并到底栏，不重复占用大卡片。
- 首页新建任务使用 `TaskDialog`，自检使用 `WorkflowController.checkDevices()`；不增加回 Home、模拟报警或硬件运动入口。

### 9.2.7 响应式规则

- **1280×800** 为设计基准；所有尺寸乘以 `UiMetrics.uiScale`，主要区域使用 Layout 和比例分配。
- **1024×640**：导航收窄为图标，顶栏隐藏工件副行和英文副标题，步骤隐藏副状态并缩短操作文字；主要按钮、状态和安全信息保持可见。
- **1920×1080**：区域按比例扩展，不通过复制面板填补空间；长文本省略，数值不抖动。
- 三档尺寸均需满足：无遮挡、无越界、无裁切主操作、无 binding loop，页面切换无 OpenGL 资源错误。

### 9.2.8 三维与验证边界

首页和标定页可同时持有 Qt3D 视口；STEP 仍在后台线程加载，多个加载任务经互斥串行进入 OpenCASCADE，避免并发访问 OCC 全局状态，UI 线程不等待解析。`PersistentOpenGLContext` 与 `PersistentSceneGraph` 保持启用。

自动化覆盖主题令牌、裸色/间距扫描、横向流程栏、首页四区域、全部 8 页面、标定对话框和三档布局。截图只用于视觉验收，不作为真实硬件或运动能力证明。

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
| 2026-10-26 | V1.13 | 参考 HTML 原型重构工业控制台：全局横向七步向导、首页 3D/设备矩阵与任务工艺/演示曲线看板；新增完整风格规范，STEP 多视口加载串行进入 OCC |
| 2026-12-14 | V1.15.11 | 校正标定样本真实性：`addSample` 仅接受真实法兰反馈、失败显式报错，新增显式演示入口 `addDemoSample`；样本上限硬约束；TCP 结果标注姿态不可用；标定板位姿变更发状态信号 |
| 2026-12-14 | V1.15.12 | 打磨线 P1.8/P1.9：线宽/偏置/道数/所属面/法向侧别/方向属性与异步带宽沿表面校验；必填线宽缺失或带宽未通过仅保持草稿；新增纯计算、控制器与三档 QML 回归 |
| 2026-12-16 | V1.15.13 | 打磨目标 P3.1–P3.7：显式质量规则集 plane_reference/surface_geometry 与无参考面覆盖率状态；目标局部质量按规则评估；有界原子目标文件保存/恢复；非空有效目标批次确认与规划接收端复核；目标编辑/规则变化撤销确认且撤销/重做不恢复；新增纯计算、文件 IO、控制器与接收端回归 |
| 2026-12-16 | V1.15.14 | 自动合模线/毛刺线 P2.1–P2.6：`detectFeatureLines` 局部几何证据、独立搜索范围/选面复用、有界邻接追踪、分支拆分与缺口不架桥；候选列表审核（接受转线草稿保留自动来源、排除、截取）、异步识别/取消/失效与不定进度；`ui.yaml` 新增识别参数；新增纯计算、控制器与布局回归 |
| 2026-12-17 | V1.15.15 | 双协议安全所有权与短期许可：SafetyController 单调时效/短期许可上限/安全续期与唯一运动所有权；RSI 跨进程许可续期与撤销、IPC 断开请求停止、复位后重新准备；EKI STEP/SET_TOOL 许可与所有权门禁及撤销自动 STOP；模拟器重启清理停止标记；新增 RSI/EKI/控制器回归 |
| 2026-12-17 | V1.15.16 | RSI/EKI 生命周期停止与停止确认：运行进程模拟器停止确认注入验证未确认超时锁故障与确认后才完成；控制器 `notifyControlContextLost` 统一失焦/离开撤销与停止请求；App 窗口失焦/导航离开与控制标签切换阻止未确认离开并显示状态；新增停止确认超时与手动确认回归 |
| 2026-12-17 | V1.15.17 | 双协议单轴步进与能力驱动控制：`robot.manual_control` 参数；RSI `stepJoint` 单轴短轨迹/软限位/速度校验/双击拒绝；EKI `requestEkiStep`/`ekiMotionBusy`/`requestEkiStop`；EKI 使能/禁用/复位按机器人能力矩阵门禁与 QML 停止/EKI 复位按钮；新增 RSI/EKI 步进与能力回归，`ctest` 5/5（125 通过、2 跳过） |
| 2026-12-17 | V1.15.18 | EKI 工具/负载事务与读回：反馈 `<Tool>` 读回契约与模拟器应用/覆盖；`requestToolTransaction` 仅确认且读回一致后生效，失败/超时/读回不符/断连锁 UNKNOWN 并阻止 RSI/EKI 运动准备，显式读回恢复；标定应用在 EKI 连接时走事务；新增协议与事务回归，`ctest` 5/5（127 通过、2 跳过） |
| 2026-12-17 | V1.15.19 | 标定真实法兰来源/手眼配对与结果状态分离：法兰来源/会话/年龄追溯与过期拒绝，真实样本记录设备/工具/坐标版本/时间，手眼时间偏差及设备/工具/坐标版本不匹配拒绝，手动/演示来源明示；`resultStatus`/导出分离计算/保存/局部应用/设备确认/现场验收/来源且 `hardwareValidated=false` 恒定，EKI 确认需工具事务 VERIFIED 且一致；QML 结果卡显示分离状态；新增来源/配对/状态回归，`ctest` 5/5（128 通过、2 跳过） |
| 2026-12-17 | V1.16 | 打磨工艺路径生成：新增 `grinding_path_planner` 纯离线模块与 `tst_grinding_path`；`PlanningController` 异步分支（无目标明确 demo）、请求号/取消丢弃旧结果、路径工具/扫描方向/起点配置、彩色叠加预览、保存/恢复仅预览、锁定顺序优化；`WorkflowController` 阻断恢复预览与不可交接路径；QML 路径面板/未知工时；主规格合并归档；`ctest` 6/6（146 通过、2 跳过） |
| 2026-12-17 | V1.17 | 工件定位与工具姿态（roadmap V1.17）：新增 `grinding_tool_poses` 纯离线模块（`RigidPose` 方向/单位/正交校验、双安装坐标链正反变换与基准点误差、标定来源缺失/时间失配/四点法缺姿态不零旋转补齐、工具几何倾角/偏置/磨损补偿与反算接触点及姿态跳变段号、显式约定控制柜姿态往返实际旋转误差与奇异边界/连续四元数、工件移动残差/基座版本监测与历史复用拒绝）；`PlanningController` 异步工具位姿/同源置信/过期结果丢弃/工件定位与标定失效；Workflow 撤销下游确认；新增 `tst_grinding_tool_poses` 7 项与控制器回归，`ctest` 7/7（153 通过、2 跳过）；主规格合并并归档；不含多视角/CAD 配准/真实下发，`hardwareValidated=false` |
| 2026-12-17 | V1.18 | KR210 连续运动学（roadmap V1.18）：新增 `kr210_kinematics` 纯离线模块（冻结 DH 模型档案缺项阻断/有界原子文件、各连杆/法兰/工具正解与位置/旋转残差分别报告、数值几何雅可比多组逆解及轴序/构型/回代误差/限位/奇异标记、连续路径按起始构型跨段筛选、不可达/软限位/奇异/腕部跳变/不连续标记首个异常段且不输出截断路径、模型/工具/路径/起始快照摘要与交接拒绝重算依赖）；`PlanningController` 异步关节路径、档案/起始构型/取消/失效/交接检查；新增 `tst_kr210_kinematics` 7 项与控制器回归，`ctest` 8/8（160 通过、2 跳过）；主规格合并归档；不含避障/定时/真实下发，`hardwareValidated=false` |
| 2026-12-17 | V1.19 | 碰撞检测与空行程避障（roadmap V1.19）：新增 `grinding_collision_check` 纯离线模块（版本化场景/机器人几何与网格合法性校验缺项列出、未知空间不通过；保守细分插值全段碰撞与自碰、盒/球/胶囊/网格最小间距证据/对象对/段号/违规区间；授权工具接触与主轴外壳/越界异常干涉；空行程绕行点搜索保持接触轨迹并重验连续性与全段碰撞；环境变更/预算/无解/取消拒绝且禁止直连端点回退）；新增 `tst_grinding_collision` 7 项，`ctest` 9/9（167 通过、2 跳过）；主规格合并归档；不含现场安全距离认证/真实下发，`hardwareValidated=false` |
| 2026-12-17 | V1.20 | 轨迹定时与三维预检（roadmap V1.20）：新增 `timed_grinding_preview` 纯离线模块（设备周期量化时间轴/工艺速度偏差与总工时/约束拒绝、离散点+插补中间量限值与全段碰撞最终预检、轴/时间区间/约束/对象对证据、只读定时播放器同时间戳联动且摘要不变、预检报告绑定摘要与新旧差异失效/演示不可用于实机、预览请求门控取消旧请求且迟到结果不刷新）；新增 `tst_timed_preview` 7 项，`ctest` 13/13（196 通过、2 跳过）；主规格合并归档；不含实机下发，`hardwareValidated=false` |
| 2026-12-17 | V1.21 | 机器人非接触联调与验收（roadmap V1.21）：新增 `kuka_noncontact_qualification` 纯离线模块（联调资料缺项/版本/评审冻结、只读反馈偏差/过期且无运动下发、互斥/停止时序/未确认锁定/重连不续跑/竞争拒绝证据、周期性能分位/迟到丢包阈值评估、现场试验授权/主轴关闭/专用无接触预检门禁、非接触结论签署记录且不批准接触加工）；新增 `tst_kuka_qualification` 7 项，`ctest` 13/13（196 通过、2 跳过）；主规格合并归档；现场授权/试验未执行，`hardwareValidated=false` |
| 2026-12-17 | V1.22 | 力控、主轴与任务执行（roadmap V1.22）：新增 `grinding_execution_loop` 纯离线模块（六维力零点/重力/坐标补偿及失效不作为零力、力控包络跟踪/失触/超力/补偿越界停止并锁定、主轴反馈过期/未达/报警禁止接触、真实许可未知拒绝/失效撤销故障/复位不自动启动、按反馈匹配当前操作推进并记录段号工艺数据、中断恢复显示段差异并要求工件核对/重新预检/新授权且不自动续跑、全证据不齐不标生产可用的独立接触验收记录）；新增 `tst_grinding_execution_loop` 9 项，`ctest` 13/13（196 通过、2 跳过）；主规格合并归档；未接入真实设备，`hardwareValidated=false` |
| 2026-12-17 | V1.23 | 打磨后质检与生产追溯（roadmap V1.23）：新增 `grinding_inspection_trace` 纯离线模块（前后工件/基准区残差匹配拒绝、参考面偏差图正负方向/超差面积/遮挡未知区不计合格、检测能力区分不虚报尺寸/粗糙度、生产证据原子保存重开与摘要/字段校验、返修建议条件评审生成关联原任务草稿且保留原报告/需重新确认预检/不自动执行）；新增 `tst_grinding_inspection_trace` 6 项，`ctest` 13/13（196 通过、2 跳过）；主规格合并归档；独立计量样件验收/真实执行待现场，`hardwareValidated=false` |
| 2026-12-18 | V1.24 | 离线规划数据链（roadmap V1.24）：修复确认批次任务号绑定与定时预检崩溃；`PlanningController` 离线联合预检串联姿态/关节/碰撞/避障/定时/最终预检，旧结果取消与依赖失效；`SimulationPage` 可输入参数、查看阻断/报告；`WorkflowController` 区分演示与离线预检、离线结果禁止进入设备执行并支持离线结果保存与失败重试；新增 `tst_offline_pipeline`、控制器与布局回归；A01–A08 现场/独立样件证据仍待复验，未归档，`hardwareValidated=false` |
| 2026-12-18 | V1.25 | 工艺规划参数与操作界面（roadmap V1.25）：新增 `planning_ui_support` 与 `OfflineController` 参数快照接口、来源核对/文件上限与字段校验/原子应用差异与报告撤销/恢复不带确认许可；`SimulationPage` 参数快照面板与 `tst_workflow` 控制器回归 |
| 2026-12-18 | V1.26 | KR210 六轴三维运动模型（roadmap V1.26）：新增模型绑定校验/同帧关节法兰 TCP/关节层级校核/迟到加载隔离接口与 `SimulationPage` 模型面板，绑定与坐标标识缺失阻断，`hardwareValidated=false` |
| 2026-12-18 | V1.27 | 碰撞场景管理与避障界面（roadmap V1.27）：新增场景缺项审核、违规对象/段号/区间/最小间距定位、接触授权差异与绕行对照/采纳接口及 `SimulationPage` 碰撞面板；无解禁止直连 |
| 2026-12-18 | V1.28 | 定时轨迹仿真与预检界面（roadmap V1.28）：新增 `TimedSimulationConsole` 与 `OfflineController` 播放/暂停/单步/定位/倍率/阶段分色/问题定位/报告差异失效/关闭清空接口及 `TimedSimulationPanel`；未知工时留空、不可用于实机 |
| 2026-12-18 | V1.29 | 七步工作流集成（roadmap V1.29）：正式规划在无启用目标或仅恢复预览时阻断并说明原因，演示需显式 `generateDemoTrajectory` 且不记为正式完成；离线预检确认仅允许查看/保存，保存失败不标完成，重试成功后记录模式/版本/摘要；任务切换与忙碌回退/刷新回归 |
| 2026-12-18 | V1.30 | 机器人设备工程与通信适配（roadmap V1.30）：新增 `engineering_support` 与 `OfflineController` 工程档案缺项/模拟拒绝、只读反馈单位方向年龄来源差异且零运动、工具事务读回未知锁定与显式恢复门禁；`SettingsPage` 工程适配面板；现场部署/只读联调未执行 |
| 2026-12-18 | V1.31 | 力传感器与主轴驱动（roadmap V1.31）：新增 `ForceDriverSession`/`SpindleDriverSession` 与 `OfflineController` 回放接口，覆盖六维力残差/重复补偿/过期标定/伪连接/旧会话/断开不自动重启，主轴设定与实测分离、未达/过期/报警阻断；`SettingsPage` 驱动会话面板 |
| 2026-12-18 | V1.32 | 自动打磨执行闭环（roadmap V1.32）：新增 `SupervisedExecutionState` 与 `OfflineController` 启动门禁/反馈推进/异常停止锁定不自动重发/原子中断快照/恢复需核对重检新授权接口；`ExecutionPage` 监督执行面板；未接真实设备 |
| 2026-12-18 | V1.33 | 质量检测与生产报告界面（roadmap V1.33）：新增 `QualityConsoleState` 与 `OfflineController` 复扫关联/偏差图例与未知区单列/历史报告查询重开与损坏报错/返修草稿接口；`RecordPage` 质量面板；独立计量样件验收待现场 |
| 2026-12-18 | V1.34 | 系统联调、性能与现场验收（roadmap V1.34）：新增 `engineering_support` 合模线/毛刺线样本独立性、目标机性能逐项阈值、分级验收矩阵与发布范围失效/复验清单接口及 `SettingsPage` 验收面板；现场只读/非接触/接触/计量未执行，软件验证不等于现场通过 |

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

双协议安全所有权与短期许可（V1.15.15，离线软件）：

- `SafetyController` 的真实输入时效与许可期限使用单调 `QElapsedTimer`；`safety.permit_max_ms` 限制短期许可上限；新增 `renewRealMotionPermit`（仅同来源/会话/档案且真实输入新鲜时可续期）与唯一运动所有权（`acquireMotionOwnership/releaseMotionOwnership`，冲突返回 `OWNERSHIP_BUSY` 不排队，停止请求不经过所有权拒绝）。
- `RsiTrajectoryController` 以短期许可启动并按半周期续期，监听许可/输入变化向运行进程发送跨进程 `revoke`，停止确认前不报告已停止；准备/启动检查所有权，结束/故障/断开/复位/退出释放。
- 运行进程新增 `permit_renew`（仅续期仍有效且同绑定的许可）与 `revoke`（失效许可并按停止流程请求停止）；IPC 客户端断开时运行中立即请求停止并保持 `PendingStop` 至机器人确认；复位后回到 `LOADED` 必须重新准备与新许可，不自动续跑；`RsiSimulator` 重启清理停止请求/确认标记。
- `MachineController` 可关联 `SafetyController`：EKI `STEP`/`SET_TOOL` 要求真实许可与唯一所有权，许可撤销/输入失效时自动发送 `STOP` 并等待操作终态确认；`STOP` 优先不受所有权阻断。

- 运行进程新增仅模拟器可用的停止确认注入命令（`sim_set_auto_stop_confirm`/`sim_confirm_stop`）：用于验证最后目标发送后未获机器人停止确认时保持 `PendingStop`、超时锁定 `STOP_UNCONFIRMED` 且不报告完成，机器人确认后才报告完成；`RsiTrajectoryController::notifyControlContextLost` 统一处理失焦/离开（撤销许可、跨进程请求停止、未确认前不宣称已停止）；`App.qml` 监听窗口失焦与导航离开、`CalibrationPage` 监听控制标签离开，运行未确认时阻止离开并显示状态提示。

- 手动单轴步进（V1.15.17）：`device.yaml` 新增 `robot.manual_control`（`step_deg/step_duration_ms/max_velocity_deg_s/max_acceleration_deg_s2`，RSI 配置加载越界即拒绝，EKI 走 ConfigLoader 校验）。`RsiTrajectoryController::stepJoint(axis,direction)` 以新鲜关节反馈为起点生成两点线性短轨迹，复用 `TrajectoryValidator` 校验起点/关节软限位/速度，异步 `load→prepare→start` 单操作状态机，`stepPending` 与 `STEP_BUSY` 拒绝双击不排队，完成结果标记 `manualStep`。`MachineController::requestEkiStep` 生成有界 `STEP` 命令，要求 `step` 能力、真实许可与唯一所有权，处理中 `ekiMotionBusy`，`requestEkiStop` 停止优先且幂等；`enableRobot/disableRobot/resetAlarm` 按机器人反馈能力矩阵门禁，`ekiSupports` 供 QML 绑定使能/禁用/EKI 复位按钮与能力说明。QML 控制标签按当前通道（RSI 模式与 rsi 反馈源或 EKI 同步）路由 A1–A6 ± 按钮，并新增停止/EKI 复位报警入口。

- EKI 工具/负载事务与读回（V1.15.18）：EKI 反馈 `<Tool>` 可选读回（位姿/质量/质心/版本，范围与重复校验）；`requestToolTransaction` 经真实许可与唯一所有权提交 SET_TOOL，仅机器人确认且周期读回与请求一致后更新工具/负载/版本；拒绝、超时、读回不符或断连进入 UNKNOWN（保留旧值、不宣称生效、阻止新工具写入与 RSI/EKI 运动准备），需显式 `acknowledgeToolReadback` 以有效读回恢复。`CalibrationController::apply` 在 EKI 连接时走该事务，离线保持本地演示骨架；QML 显示工具事务状态/版本/未知告警。

- 标定追溯、配对与状态分离（V1.15.19）：`MachineController` 记录法兰来源/会话/单调年龄并在 `flangePose` 暴露；`CalibrationController::addSample` 拒绝关节/合成/手动/演示来源与过期反馈（`calibration.hand_eye.flange_max_age_ms`），真实样本记录设备、会话、工具版本、坐标版本、采集时间与法兰年龄；手眼配对校验目标时间戳与容差（`calibration.hand_eye.pair_max_skew_ms`）及会话内设备/工具/坐标版本一致性，`setTargetPoseMeta` 设置相机来源/会话/坐标版本，手动/演示样本显式标记来源。`resultStatus`、`saved`、`deviceConfirmed`、`resultSource` 分别表达计算/保存/局部应用/设备确认/现场验收/来源；导出 JSON 记录来源并保持 `fieldAccepted=false`、`hardwareValidated=false`；TCP 设备确认仅当结果已应用、EKI 工具事务 `VERIFIED` 且工具位姿/负载一致；QML 结果卡显示分离状态。新增 `calibrationTraceabilityPairingAndStatus` 与 EKI 事务工具版本一致性回归。

未完成：现场 RSI 版本/修正语义/安全输入来源核实、机器人端工程、目标机时序与真实运动试验（P0/P5/P6）；真实设备配对与现场验收记录/阶段 6 现场验收仍待实施。

## 打磨工艺路径生成（V1.16，2026-12-17）

输入为已确认的目标批次（`ConfirmedTargetBundle`）与非空处理点云；输出为工件局部坐标（`workpiece`，mm）的离线接触路径及显式 `approach/contact/retract/transition` 段，不含基座位姿、KR210 关节逆解/可达性、碰撞避障或机器人下发，`hardwareValidated=false`。

- **纯离线模块**：`grinding_path_planner` 提供契约与算法。批次复核逐项列出阻断原因（空/失效/未确认/演示/未审核候选/线缺面或带宽/上下文不一致）；工具参数（工具直径、有效宽度、边距、道数、重叠率 `[0,1)`、配方 ID/版本）非法时定位字段，合法值随 `processRef=recipeId@version` 写入每段。
- **几何流水线**：面目标投影到工件拟合平面网格，连通分量 + 有向边追踪提取外轮廓/内孔/孤岛（独立编号，未闭合报 `BOUNDARY_GAP`）；按指定方向/起点以名义道距 = 有效宽度 ×(1-重叠率) 生成交替往复扫描，换向段检查允许域；线目标弧长重采样（开线保留端点/尾段、闭线接缝连续无零长段）后沿所属面局部法向偏置多道，记录道次/方向/实际偏移，越界、退化或自交拒绝整批；全段及工具足迹与禁磨盒相交记录 `FORBIDDEN_ZONE` 与样本区间；进退刀与转场显式分型，目标间/域外转场标记待避障，过渡参数非法阻断；接触点通过有界空间索引检查最近支持偏差、邻点下限与局部 PCA 法向夹角，报告 `SURFACE_GAP/SURFACE_SPARSE/NORMAL_DISCONTINUITY` 最大偏差与位置并拆分去除不支持点（不跨空补线）；局部正交参考系 Z=法向、X=去法向分量前进方向、Y=Z×X，切向退化定位失败点。
- **指标与预览**：按段累计点数/接触与空行长度；面覆盖率按有效足迹并集覆盖网格单元/目标面积去重统计，线另报有效弧长覆盖，分母无效保持未知；未定时 `timeKnown=false`、`estimatedTimeSec=-1`，界面不显示固定工时。`CameraController::setPointCloudColoredOverlay` 支持分色叠加（接触/进退/换向/待避障/问题/法向），旋转缩放平移只重投影，不改变路径摘要。
- **控制器与线程**：`PlanningController::generateTrajectory` 在存在启用目标时要求 `acceptedBundleValid`，构建 `PathPlanningRequest`（配置 `sanding.effective_width_mm/edge_margin_mm/path_passes/path_*` 经 ConfigLoader 范围校验），使用 `QtConcurrent::run` + `QFutureWatcher<GrindingPathPlan>` 提交；请求号+取消令牌保证目标/输入/参数变化或清空时旧结果丢弃；成功且 `handoffAllowed` 才发布指标并推进工作流，问题结果保留用于预览/定位但不交接；无启用目标保留明确 `demo` 数值。保存/恢复需当前确认批次仍有效且批次摘要/点云/标定/任务版本一致，恢复标记 `restoredForPreviewOnly=true`、`handoffAllowed=false` 仅离线预览，不恢复确认/运动许可；`WorkflowController` 拒绝确认恢复预览或存在阻断项的路径。
- **顺序优化与配置**：`GrindingTarget.orderLocked` 持久化锁定约束；`optimizeTargetOrder` 在锁定相对次序下比较转场长度，控制器采纳后更新目标与确认批次顺序并重新生成校验全部过渡。`device.yaml` 新增路径工具/过渡/网格/贴合/预算参数，保持离线默认安全。
- **验证**：`tests/tst_grinding_path.cpp` 17 项纯离线回归与 `tst_workflow::grindingPathPlanningControllerFlow`（异步生成、预览摘要稳定、保存恢复仅预览、跨版本拒绝、顺序采纳重验、规划中编辑丢弃旧结果）；`ctest` 6/6（146 通过、2 跳过），`qmllint` 通过。未决项：基座系姿态与关节逆解（V1.17/V1.18）、碰撞避障（V1.19）、定时与三维预检（V1.20）、真实机器人非接触/接触加工与现场验收（V1.21+）仍待后续阶段。

## 工件定位与工具姿态（V1.17，2026-12-17）

- 纯离线模块 `grinding_tool_poses`：所有变换以 `RigidPose`（`fromFrame→toFrame`、`mm`、有限正交旋转 det=+1）显式表达；坐标链验证分别支持 `eye_to_hand` 固定外参与 `eye_in_hand` 采集时法兰+手眼外参，校验独立基准点误差与正反往返误差，缺单位/方向拒绝；标定来源复核列出手眼/法兰/相机目标/夹具/TCP 缺失、时间失配、误差超限与四点法仅位置 `TCP_ORIENTATION_MISSING`，不零旋转补齐；工具几何按倾角/工具偏置/磨损版本构造接触系工具变换，计算 `T_base_tcp = T_base_work × T_work_contact × T_contact_tcp` 与 `T_base_flange = T_base_tcp × inverse(T_tcp_flange)`，反算接触点误差超限报 `CONTACT_INVERSE_ERROR`，相邻实际旋转跳变超限报 `POSE_JUMP` 并带段号；控制柜角转换要求显式 `KUKA_ABC_ZYX` 约定并比较往返实际旋转误差，奇异边界拒绝；`WorkpiecePoseMonitor` 监测残差/基座版本/定位变化并在越限时失效与拒绝历史复用。
- 控制器/工作流：`PlanningController::generateToolPoses` 在路径可交接且工件定位有效时后台异步计算，结果绑定路径摘要与基座版本，路径/目标/参数/标定或工件定位变化撤销工具位姿与下游；`setWorkpiecePose` 经监测更新，越限/基座版本变更发出 `workpiecePoseInvalidated`，`WorkflowController` 撤销步骤 3+ 并提示重新定位。配置项 `sanding.tool_pose_*` 与 `workpiece_max_residual_mm` 由 ConfigLoader 校验。验证：`tst_grinding_tool_poses` 7 项 + 控制器集成，`ctest` 7/7（153 通过、2 跳过）。未决项：自动多视角/CAD 配准、现场夹具与基座版本来源、真实机器人下发/验收仍待后续阶段。

## KR210 连续运动学（V1.18，2026-12-17）

- 纯离线模块 `kr210_kinematics`：`Kr210ModelProfile` 冻结机器人型号、外部轴配置、单位 `mm_deg`、六轴 DH 连杆、轴符号、软限位与残差/连续性/奇异/容差阈值；缺项逐项阻断，标准化校验与有界原子 JSON 读写；模拟档案仅可离线验证，模型 `approved=false`、路径 `handoffAllowed=false`、交接拒绝 `OFFLINE_ONLY`。`forwardKinematics` 输出各连杆/法兰/工具位姿；`calibrateForwardKinematics` 对独立参考关节/法兰/工具分别报告最大位置与旋转残差、最差样本与超限问题，任一超档案标准不放行。`solveInverseKinematics` 以几何雅可比+阻尼最小二乘确定性多种子求解多组解，回代复核容差并保留轴序/构型/限位/奇异/翻腕/误差；`planKr210JointPath` 逐点保留候选与原段映射，按起始构型、软限位、最大关节步长和小步长评分跨段选择，失败按无解/越限/奇异/腕部跳变/不连续定位首个异常索引并清空路径（不截断/不跳点），取消与预算耗尽同样清空。结果以模型摘要、起始关节快照摘要、工具摘要、路径摘要绑定；`checkKr210JointPathHandoff` 在任一依赖变化时拒绝并列出重算依赖。
- 控制器/验证：`PlanningController` 新增档案加载、起始构型、异步关节路径生成、取消/失效与交接检查，工具位姿/档案/起始构型变化撤销结果；`tst_kr210_kinematics` 7 项与 `tst_workflow::grindingPathPlanningControllerFlow` V1.18 段通过，`ctest` 8/8（160 通过、2 跳过）。未决项：实际 KR210 型号/零位/DH 与工厂档案现场冻结、自动避障(V1.19)、定时参数化(V1.20)、真实机器人下发/现场验收仍待后续，`hardwareValidated=false`。

## 碰撞检测与空行程避障（V1.19，2026-12-17）

- 纯离线模块 `grinding_collision_check`：`CollisionScene` 显式单位 `mm`/坐标系 `base`/几何版本、机器人连杆/基座/工具/主轴几何与夹具/工件/支架/环境对象（盒/球/胶囊/网格）；完整性校验列出缺项并拒绝网格损坏/越界/退化，未知空间 `sceneComplete=false` 不通过。`checkMotionCollisions` 对相邻航点按关节步长和 `sampleStepDeg` 保守细分插值，正解机器人胶囊并与对象及非相邻连杆做最小间距计算；违规证据含对象对、段号、路径索引区间、最小间距与类型；仅授权 `contact` 段指定工具-工件且容差内接触放行，主轴外壳碰工件/越界或非接触接触/自碰阻断。
- `avoidMotionCollisions` 在非接触空行程搜索并插入必要绕行点，逐候选全段碰撞复核，保持接触轨迹不变并重验关节连续性/限位/正解回代与全段碰撞；接触段碰撞拒绝改道；环境摘要变化、取消、预算耗尽、无可行路径均失败且不回退直连端点。当前为纯离线模块接口，未接入控制器/界面；现场安全距离认证与真实下发仍待后续。验证：`tst_grinding_collision` 7 项，`ctest` 9/9（167 通过、2 跳过）。

## 轨迹定时与三维预检（V1.20，2026-12-17）
- `timed_grinding_preview` 纯离线：`planTimedTrajectory` 周期量化/限值与工艺速度偏差/总工时；`runTimedPreflight` 离散+插补位置/速度/加速度/加加速度与全段碰撞并记录轴/时间/约束/对象对；`TimedTrajectoryPlayer` 只读同时间戳采样；预检报告绑定摘要并检测新旧差异，演示/离线不可用于实机；请求门切换任务/关闭页面取消旧请求并拒绝迟到结果。`tst_timed_preview` 7 项。

## 非接触联调与验收（V1.21，2026-12-17）
- `kuka_noncontact_qualification` 纯离线记录：联调资料冻结缺项阻断、只读反馈偏差/过期/无运动命令、互斥与停止时序（未确认锁定/重连不续跑/竞争拒绝）、周期性能 p95/p99/最大/迟到丢包阈值、现场试验门禁、非接触结论签署且禁止批准接触加工。`tst_kuka_qualification` 7 项。

## 力控、主轴与任务执行（V1.22，2026-12-17）
- `grinding_execution_loop` 纯离线：力传感器零点/重力/坐标补偿与失效非零力；力控跟踪/失触/超力/补偿/策略门禁与停止锁定；主轴转速/时效/报警门禁；真实许可全条件未知拒绝/运行失效故障/复位不自动启动；反馈仅当前操作完成证据推进；中断恢复显示差异且需重新预检/授权不自动续跑；独立接触验收范围/失败记录。`tst_grinding_execution_loop` 9 项。

## 打磨后质检与生产追溯（V1.23，2026-12-17）
- `grinding_inspection_trace` 纯离线：前后扫描匹配拒绝、参考面偏差图（正负方向/超差面积/未知遮挡不计合格）、能力区分不宣称尺寸/粗糙度、生产证据原子文件保存重开与摘要/字段校验、返修建议生成关联草稿且保留原报告/重新确认预检/不自动执行。`tst_grinding_inspection_trace` 6 项。

## 结构光点云处理（V1.14，2026-11-05）

相机 SDK 采集 / PointCloudIO 离线读取 → CameraController 不可变原始快照与版本 → PerceptionController 参数副本及取消令牌 → QtConcurrent 点云处理 → QFutureWatcher 校验版本 → 主线程发布统计/处理快照 → 原始/处理预览与异步原子导出。

处理依次执行有限值清理、ROI、体素质心降采样、半径邻居数量过滤、可选最大欧氏连通区域；空间哈希限定邻域，工作点/邻域检查预算防止密集输入退化。点数、中心和包围盒来自实际数据，点间距为至多 2048 点的邻域最近距离均值。坐标统一毫米；离线米转换仅在载入时执行，不重复转换在线 SDK 数据。

单处理任务不访问 Controller/QML；输入替换或取消原子设置令牌并增加版本，旧结果不得发布。在线自动处理通过主线程队列在相机事件与工作流失效完成后请求最新帧，避免无限任务队列；用户停止同时关闭自动处理。析构等待后台结束，导出捕获不可变结果快照。工作流等待实际异步区域处理，取消不会留下 pending 锁死。

配置由 device.yaml `perception` 段和既有 QSettings 解析；运行中调整经范围与 ROI 交叉校验，失效旧结果与下游演示确认。PointCloudProcessingPanel 在扫描/区域页复用，QML 仅输入、显示与调用 Controller。覆盖率旧属性保留兼容，语义改为点数保留比例，界面不宣称实际覆盖面积。此阶段不估计工件位姿、不转换机器人坐标、不生成真实轨迹、不改变安全联锁。

### 点云预览鼠标交互修正（V1.14.1，2026-11-06）

扫描与区域页统一接受左键/中键，只有按下时才向现有 CameraController 提交旋转增量；二维相机图片禁用交互。区域页保留滚动容器，但点云 MouseArea 使用 preventStealing 避免旋转拖动被滚动接管。双击恢复现有初始视角，不变更任何点云处理参数、输入/输出快照或工作流确认。

回归在真实 App.qml 页面发出鼠标按下、连续移动、释放和双击事件，比较实际 PNG 数据源，而非只调用后端方法；覆盖两页、三档尺寸、原始/处理结果、左/中键及不按键移动，并通过模拟相机图片检查禁用条件。Qt Creator 的 stage3 与独立 pointcloud 构建目录均指向当前 checkout，修复后同步构建，不访问旧 checkout 或连接真实设备。

### 点云交互预览性能（V1.14.2，2026-11-06）

鼠标增量 → CameraController 最新姿态 → QTimer 刷新限频 → 专用单线程 QThreadPool → 不可变显示缓存/投影/QRgb 缓冲写入/PNG 与 Base64 → QFutureWatcher 检查代次 → frameSource → QML Image 异步解码。预览与相机操作使用独立任务门闩，避免排在全局 STEP、采集与处理队列之后。

输入缓存先在后台扫描有限点并计算中心，再均匀选取严格不超过静止上限的显示样本，记录固定包围球；旋转期间复用缓存，不重新扫描输入。拖动只绘制最多 5 万显示点和 640×480 图像，释放后最多 50 万点、960×720。像素使用 scanLine/QRgb 与预计算色表，不逐点创建 QColor。范围拟合固定，不随每帧投影包围盒缩放。

连续同一代姿态更新只保留一个待绘状态，允许显示已完成中间帧避免饥饿。数据/画质/点大小/复位/二维图像变更递增代次并取消旧任务；只接受当前代图像。释放或取消拖动最终显示最新较细姿态。清空/析构停止定时器并协作取消，析构等待后台任务；接收结果时移出共享负载，防止 QFuture 长期持有旧点云。

刷新上限与显示点数配置位于 ui.yaml，使用统一优先级与范围校验。pointCloudPreviewBusy / pointCloudPreviewStatistics 是就绪与测试诊断属性，不参与安全许可或工艺流程。完整输入、处理、统计和导出不变。主线程不做点云预览投影或编码；保留现有二维相机图片通路。

### 点云滚轮缩放（V1.14.3，2026-11-06）

滚轮事件 → QML MouseArea.onWheel（仅 pointCloudView）→ CameraController.zoomPointCloud(angleDelta.y) → m_pointCloudZoom（步进 1.15，限幅 0.2–8.0）→ renderPointCloudPreview 复用 QTimer 限频与最新待绘合并 → 后台 buildPointCloudPreview 将倍率乘入固定拟合 scale → PNG/Base64 → frameSource → QML Image 异步解码。缓存只保存归一化点，与倍率无关，缩放无需重建缓存。

`wheel.accepted = true` 阻止区域页 ScrollView 把滚轮当作翻页；二维相机图片时 MouseArea 禁用，滚轮既不缩放也不改变预览。非有限增量、零增量和饱和后的重复滚动被忽略，不提交重绘。复位与离线加载恢复 1.0 倍，`pointCloudPreviewStatistics().zoom` 暴露已渲染倍率供回归。拖动交互期间的缩放自动复用轻量预览，松手后由既有结束流程恢复较细预览，不新增定时器或线程。

回归分两层：C++ 直接调用缩放接口验证倍率、图像、上下限、非法输入、复位与原始数据摘要；真实 QML 页面发送 QWheelEvent 验证两页、原始/处理点云、区域滚动位置、流程确认与二维图片禁用。缩放仅作用于显示投影，不代表测量、配准或真实运动，真实运动仍默认关闭。


### 区域规划六步处理与离线交接（V1.15.1，2026-11-11）

区域规划改为六步导航、中央点云/右侧参数、底部质量与确认；高级列表保留原有算子编辑。ScanPage 继续作为在线采集入口。所有图层和预置视角用 source/mm 显示，定位后的点只在后台计算中保留 workpiece 坐标；预览复用定位前快照，法向仅反旋转再投影。显示不修改计算版本。

PointCloudInspectionOptions/Result 和 inspectPointCloudStage 是无设备纯计算。体素质心降采样固定在第0阶段、可选 ROI 位于第1阶段，半径/连通区域在第2阶段沿列表相对顺序，统计滤波采用精确 KNN 树；PCA 使用对称协方差 Jacobi 分解并拒绝退化邻域。夹具变换明确为 T_workpiece_source = Rz(A)Ry(B)Rx(C)+XYZ。质量只覆盖已定义的工件 XY 平面矩形，按等面积占据网格计量，平面 RMS 不等于 CAD 配准残差。规则从 YAML 或配方 inspection 对象加载；缺项/非法/删除规则均撤销交接。

PerceptionController 采用独立 QFutureWatcher 的单任务阶段计算，禁止和旧预处理并行。每个请求携带不可变输入、参数与上游缓存；取消和失效递增 revision，完成回调比较后再发布。更改参数按阶段撤销下游；体素/ROI/滤波分别从第0/1/2阶段失效，定位/法向/质检为第3/4/5阶段；仅质检改变复用几何。任务、相机新输入、标定状态/品牌变更撤销依赖结果。PointCloudPlanningInput 固定原始引用、结果/法向/缺失格采样、ROI、变换、规则和任务/输入/参数/标定/请求版本及时间；PlanningController 每次使用时调用感知的同一当前有效性判断。

ROI 按钮仅启用一次框选。释放时先清除界面模式，再提交有效矩形；取消、切页、输入变化或不可用时同样退出，后续拖动恢复旋转/Shift 平移。框选任务捕获原始点云和投影视角，在 QtConcurrent 中选择投影范围内点并产生 source 轴对齐 ROI；只提交当前输入版本。预览仍使用专用单线程池；区域页图像大小跟随画布，拖动取 2/3 尺寸，固定原始包围球统一原始/处理/对比。没有真实 ROS 消息、TF 发布或设备控制副作用。软件测试不等同于现场验收。


## 打磨目标选择设计增量（实施中，2026-11-12 起）

[打磨面/线设计](openspec/changes/plan-grinding-surface-and-line-selection/design.md) 描述深度/ID 拾取、workpiece/mm 目标、面孔洞/禁磨区、手动贴面线、合模线/毛刺线自动候选与人工审核、显式平面/曲面质量规则、版本化目标批次及有界后台计算。优先扩展现有控制器，QML 只负责输入与展示。

已实现：可见拾取与多层拒绝、矩形/多边形/种子选面与连通面拆分、禁磨区、目标对象化与撤销重做、平面面积估计、手动线控制点编辑与整段贴面校验、线工艺属性（线宽/偏置/道数/所属面/法向侧别/方向）与带宽沿表面校验。带宽用采样点局部法向与切向在表面内偏移，检查两侧边缘支持、所属面与禁磨区；线宽必填缺失或带宽未通过时目标保持草稿，通过后进入就绪态。显式质量规则集（`plane_reference` / `surface_geometry`）区分平面参考覆盖率与无参考面曲面局部检查；目标局部质量按当前规则评估，规则/数据/标定变化撤销确认。支持非空有效目标批次的不可变确认与规划接收端复核、有界原子目标文件保存/恢复（不保存或恢复确认与运动许可）。

已实现自动候选（P2.1–P2.6）：`FeatureLineRequest/FeatureLineResult` 与 `detectFeatureLines` 支持合模线/毛刺线两类独立几何证据（局部 PCA 残差脊线 / 邻域基线突出高度）、独立搜索范围（来源坐标 AABB 或复用选面点集，不改写预处理 ROI）、有界邻接追踪、分支拆分与缺口不架桥、几何排序分与 `feature-line-v1` 算法版本；控制器异步识别、取消/失效与候选审核（接受转线草稿并保留自动来源、排除、截取、手动编辑衔接）。

尚未实现：P2.7 独立标注样件验收（依赖 P0.1/P0.2 数据）；真实正常锐边/夹具负样本误报与耗时未测量；无启用目标时仍保留既有演示区域确认路径（严格非空门禁待全量验收收口）；规划器仍为演示固定统计，不把面/线几何转为 TCP 路径，真实运动关闭。


## 第二轮离线集成与界面（V1.24–V1.34，2026-12-18）

- `PlanningController` 通过 `runOfflinePreview` 串联工具姿态、连续关节路径、碰撞避障、定时与最终插补预检；`calculatePreview` 校验参数文件上限/字段/场景/接触授权，取消与依赖变化丢弃旧结果。修复 `buildGeometryContext` 任务号取自已接受输入导致的确认批次自失效（改用感知当前任务号），并修复定时预检 `QVariantList::toList()` 崩溃。
- `planning_ui_support` / `engineering_support` 为纯离线支持层：参数快照（来源缺失/零旋转禁止、文件校验保留原快照、原子应用差异与报告撤销、恢复不带确认/许可）；模型绑定/同帧关节法兰 TCP/层级校核/迟到加载门；碰撞场景审核/违规定位/授权差异/绕行对照与采纳；定时仿真阶段分色/同时间轴播放/问题定位/报告差异/关闭清空；工程档案与只读反馈零运动、工具事务未知锁定/恢复；力与主轴回放会话残差/伪连接/过期/报警/旧会话隔离；监督执行启动门禁/反馈推进/异常停止锁定不重发/原子快照/恢复核对；质量复扫/偏差图例与未知区单列/历史报告/返修草稿；验收样本独立性/目标机性能/分级验收/发布范围失效。
- `OfflineController` 暴露上述接口并持有当前状态；`SimulationPage`、`RecordPage`、`ExecutionPage`、`SettingsPage` 通过 QML 面板调用，不直接操作设备或计算。`WorkflowController` 正式规划阻断无目标/恢复预览，演示须显式选择；离线预检确认与保存分离，保存失败不标完成，离线结果不进入执行。全部结果 `hardwareValidated=false`，现场授权与真实设备验收保持待办。
