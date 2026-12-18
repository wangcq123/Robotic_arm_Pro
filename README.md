# 机械臂免示教打磨软件操作界面 (sanding_ui)

基于 Qt 5.15.15 + QML 的机械臂免示教打磨软件操作界面，实现设备监控、工件扫描、区域规划、轨迹仿真、打磨执行等完整业务流程。

## 技术栈

| 项目 | 版本/工具 |
|------|-----------|
| Qt | 5.15.15 |
| QML | QtQuick 2.15 / Controls 2.15 / Layouts 1.15 |
| 语言 | C++17 |
| 构建 | CMake 3.16+ |
| 编译器 | GCC 9.4.0 |
| 目标平台 | Ubuntu 20.04 |

## 项目结构

```
Robotic_arm_Pro/
├── CMakeLists.txt                  # CMake 构建文件
├── build/                          # 配置、数据及构建产物
│   ├── config/                     # YAML 配置文件
│   ├── data/                       # 点云等运行数据
│   └── sanding_ui                 # 编译生成的可执行文件
├── include/sanding_ui/             # C++ 头文件
│   ├── machine_controller.h        # 机械臂状态和 KUKA 通信
│   ├── config_loader.h             # 统一配置查找、优先级、校验与路径安全
│   ├── eki_protocol.h              # EKI 长度前缀帧与受限 XML 契约
│   ├── eki_session.h               # EKI 后台会话、反馈时效与操作确认
│   ├── eki_simulator.h             # EKI loopback 机器人模拟器（离线）
│   ├── camera_backend.h            # 相机后端接口（ICameraBackend）
│   ├── camera_backend_rvc.h        # RVC 相机后端
│   ├── camera_backend_alson.h      # ALSON 相机后端（SDK 可选）
│   ├── camera_controller.h         # 相机连接和点云采集（多厂商）
│   ├── perception_controller.h     # 点云处理和区域结果
│   ├── point_cloud_processing.h   # 点云纯计算、配置与 PLY/PCD IO
│   ├── grinding_target.h         # 打磨目标契约、可见拾取与有界空间索引
│   ├── planning_controller.h       # 工艺路径和运动规划
│   ├── force_controller.h          # 力数据和力控状态
│   ├── workflow_controller.h       # 七步流程协调、回退与保存
│   ├── calibration_controller.h    # 手眼/TCP 标定样本、计算与应用
│   ├── execution_controller.h      # 作业状态机和任务执行
│   ├── safety_controller.h         # 安全门、急停、报警和互锁
│   ├── rsi_trajectory_controller.h # RSI 连续轨迹协调（离线，默认关闭）
│   ├── joint_trajectory.h          # 六轴关节轨迹解析/校验/采样
│   ├── rsi_protocol.h              # RSI 周期报文编解码与设备档案
│   ├── rsi_session.h               # RSI UDP 会话状态机
│   ├── rsi_simulator.h             # loopback 模拟 KRC
│   ├── rsi_runtime_client.h        # 运行进程 IPC 客户端
│   ├── rsi_config_loader.h         # device.yaml RSI 配置读取
│   ├── recipe_manager.h            # 工艺配方管理
│   ├── task_manager.h              # 任务创建、保存和恢复
│   ├── logger.h                    # 系统日志和操作日志
│   ├── theme_provider.h            # 视觉主题配色单例
│   └── ui_metrics_provider.h       # 响应式缩放计算单例
├── sanding_ui/                     # UI 源码目录
│   ├── src/                        # C++ 源文件 (34个)
│   │   ├── main.cpp                # 入口，注册控制器和单例
│   │   ├── config_loader.cpp       # 配置查找、YAML 读取与优先级解析
│   │   ├── eki_*.cpp               # EKI 协议、会话与离线模拟器
│   │   └── *_controller.cpp        # 各控制器实现
│   ├── qml.qrc                     # Qt 资源文件
│   └── qml/                        # QML 界面文件
│   ├── App.qml                     # 主窗口，响应式布局
│   ├── components/                 # 可复用组件 (24个)
│   │   ├── TopStatusBar.qml        # 顶部状态栏
│   │   ├── SideNavigation.qml      # 左侧导航栏
│   │   ├── AlarmBar.qml            # 底部报警栏
│   │   ├── DeviceStatusCard.qml    # 设备状态卡片
│   │   ├── DeviceIndicator.qml     # 设备指示灯
│   │   ├── MetricCard.qml          # 指标数据卡片
│   │   ├── ParameterInput.qml      # 参数输入控件
│   │   ├── ProcessStepBar.qml      # 流程步骤条
│   │   ├── ForceChart.qml          # 力控曲线图
│   │   └── ConfirmDialog.qml       # 确认对话框
│   ├── pages/                      # 功能页面 (8个)
│   │   ├── DashboardPage.qml       # 首页总览
│   │   ├── CalibrationPage.qml     # 设备标定
│   │   ├── ScanPage.qml            # 工件扫描
│   │   ├── RegionPlanningPage.qml  # 区域规划
│   │   ├── SimulationPage.qml      # 轨迹仿真
│   │   ├── ExecutionPage.qml       # 打磨执行
│   │   ├── RecordPage.qml          # 记录维护
│   │   └── SettingsPage.qml        # 系统设置
│   └── dialogs/                    # 对话框 (5个)
│       ├── AlarmDialog.qml         # 报警详情
│       ├── RecipeDialog.qml        # 工艺配方
│       ├── TaskDialog.qml          # 新建任务
│       ├── NumericKeyboard.qml     # 数字键盘
│       └── CalibrationDialog.qml   # 手眼/TCP 标定步骤与结果
├── launch/                         # ROS 启动文件
│   └── sanding_ui.launch
├── resources/                      # 静态资源目录
    ├── icons/
    ├── images/
    └── fonts/
├── package.xml                     # ROS 包描述
└── README.md
```

## 相关文档

- `proposal.md`：项目提案（背景、目标、范围、里程碑、验收）
- `design.md`：系统设计（三层架构、数据流、线程、配置、安全）
- `tasks.md`：任务清单（已完成/待办/技术债）
- `AGENTS.md`：开发规范、架构边界、安全要求、关键实现要点
- `sanding_ui/代码说明.md`：代码级模块与实现说明
- `机械臂免示教打磨软件操作界面设计说明书_V1.0.md`：UI 设计说明书
- `openspec/config.yaml`、`openspec/changes/`：新需求的提案、设计、行为规格与任务拆解
- `openspec/changes/add-kuka-rsi-trajectory-control/`：KR C5 / KSS 9.2.2 RSI 连续轨迹方案（离线核心已实现，真实运动默认关闭，现场适配待确认）
- [设备标定与机械臂双协议控制开发说明](设备标定与机械臂双协议控制开发说明.md)：相机/机械臂标定分区、RSI/EKI 通信与按钮控制目标方案（2026-10-09）。对应 [OpenSpec change](openspec/changes/separate-calibration-and-add-dual-protocol-robot-control/proposal.md)：阶段3（四标签分区与 TCP/手眼独立标定会话）已软件实施并通过离线回归，其余任务（EKI 协议、安全许可、按钮接线与现场验证）仍待办，不代表当前已支持真实按钮控制。


## 界面布局

```
┌───────────────────────────────────────────────────────────────┐
│ 顶部状态栏：品牌、任务、系统标题、操作员与时间                │
├───────────────┬───────────────────────────────────────────────┤
│               │ 顶部横向七步向导：步骤、刷新、回退、重置      │
│ 左侧导航栏    ├───────────────────────────────────────────────┤
│ (8个页面)     │ 中央业务工作区：3D/点云/轨迹/曲线             │
├───────────────┴───────────────────────────────────────────────┤
│ 底部安全栏：阻断原因、安全门、急停、机器人通信、安全等级      │
└───────────────────────────────────────────────────────────────┘
```

## 设计特性

- **响应式布局**：1280×800 设计基准，支持 1024px ~ 1920px+ 多断点适配
- **统一缩放**：`UiMetrics.uiScale` 控制全局字体、图标、间距缩放
- **深色工业风格**：深色背景 + 高对比度文字 + 绿/黄/红状态色
- **8 页面导航**：首页总览 → 设备标定 → 工件扫描 → 区域规划 → 轨迹仿真 → 打磨执行 → 记录维护 → 系统设置
- **安全联锁**：安全门、急停、示教、通信、力值超限参与门禁；报警从 `alarm.yaml` 分级加载，确认只标记已读，条件恢复后显式复位；底部报警栏显示具体阻断原因
- **权限分级**：操作员 / 工艺工程师 / 系统管理员三级权限

## 视觉体系（V1.13）

采用高密度工业控制台风格：深海蓝黑基底、蓝/青主色、背景明度分层，荧光色仅用于激活态、核心读数和状态。
所有颜色、间距、控件高度与字体通过 `Theme` / `UiMetrics` 令牌引用，QML 不写裸 HEX。完整风格规范见 `design.md` 第 9.2 节。

| 令牌 | 色值 | 用途 |
|------|------|------|
| `bgCanvas` / `bgSlot` | `#070D17` | 窗口、视口、数值槽底层 |
| `bgCardTop` / `bgCardBottom` | `#0E1A2B` / `#0A1422` | 卡片、顶栏与导航 |
| `bgElevated` | `#162842` | 悬停与抬升层 |
| `primaryBlue` / `primaryCyan` | `#00A8FF` / `#00E5FF` | 主按钮、选中与核心读数 |
| `successGreen` | `#00E676` | 正常、就绪、有效反馈 |
| `warningAmber` | `#FFB300` | 离线、待机、演示与预警 |
| `dangerRed` | `#FF1744` | 急停、限位、错误 |
| `borderMuted` | `#1E3452` | 静默边框、分割线 |
| `textTitle` / `textBody` / `textLabel` / `textUnit` | `#F0F6FC` / `#C4D9ED` / `#8B9EB7` / `#6686A8` | 文字层级 |

- 间距仅使用 `4/8/12/16/24/32`；控件高度：顶栏 56、底栏 32、面板标题 36、标准控件 32、主控 36。
- 七步流程在中央顶部横向常驻；首页主区为 3D/四设备矩阵约 7:5，底部任务工艺/演示力控曲线约 5:7。
- 卡片与按钮最多两层实线结构；动态数值使用等宽字体；无数据来源的状态不显示。
- `ui.yaml` 可配置 `fontFamily` 与 `fontFamilyMono`，缺失时回退系统字体。

## 编译和运行

```bash
# 本机已安装的 Qt 5.15.15；其他环境请改为对应安装目录。
cmake -S . -B build/qt515 \
  -DQt5_DIR=/home/wcq/anaconda3/envs/qt515/lib/cmake/Qt5 \
  -DCMAKE_PREFIX_PATH=/home/wcq/anaconda3/envs/qt515 \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build/qt515 -j4
./build/qt515/sanding_ui
ctest --test-dir build/qt515 --output-on-failure
```

## 前置依赖

```bash
# 以下是系统库参考；Ubuntu 20.04 自带的 Qt 5.12 不能用于本项目构建。
# Qt 5.15.15 需包含 Core/Gui/Qml/Quick/Concurrent/3DCore/3DRender/Test 和相应 QML 模块。
sudo apt-get install qtbase5-dev qtdeclarative5-dev
sudo apt-get install qml-module-qtquick-controls2 \
                     qml-module-qtquick-layouts \
                     qml-module-qtquick-window2 \
                     qml-module-qtquick-templates2
```

## C++ 控制层架构

所有控制器继承 `QObject`，通过 `QQmlContext::setContextProperty` 暴露给 QML：

| 类名 | 职责 | QML 访问名 |
|------|------|-----------|
| `ConfigLoader` / `ConfigDocument` | 配置查找、优先级解析、数值与路径校验（非 QML） | — |
| `EkiProtocol` / `EkiSession` | EKI 受限 XML、任务线程会话、操作确认（非 QML） | — |
| `MachineController` | 机械臂状态 / KUKA 通信 | `MachineController` |
| `CameraController` | 相机连接 / 点云采集（RVC/ALSON 后端） | `CameraController` |
| `PerceptionController` | 点云处理 / 区域结果 | `PerceptionController` |
| `PlanningController` | 工艺路径 / 运动规划 | `PlanningController` |
| `ForceController` | 力数据 / 力控状态 | `ForceController` |
| `ExecutionController` | 作业状态机 / 任务执行 | `ExecutionController` |
| `WorkflowController` | 七步流程协调 / 回退 / 演示结果保存 | `WorkflowController` |
| `CalibrationController` | 手眼标定（AX=XB）/ TCP 标定（四点法） | `CalibrationController` |
| `RsiTrajectoryController` | RSI 连续轨迹协调 / 运行进程 IPC / 真实许可（默认关闭） | `RsiTrajectoryController` |
| `SafetyController` | 安全门 / 急停 / 示教 / 通信 / 力值联锁与分级报警 | `SafetyController` |
| `RecipeManager` | 工艺配方管理 | `RecipeManager` |
| `TaskManager` | 任务创建 / 保存 / 恢复 | `TaskManager` |
| `Logger` | 系统日志 / 操作日志 | `Logger` |
| `ThemeProvider` | 视觉主题配色 | `Theme` |
| `UiMetricsProvider` | 缩放计算 | `UiMetrics` |

## 配置体系

配置文件位于 `build/config/`，是设备与界面参数的权威来源：

| 文件 | 内容 |
|------|------|
| `device.yaml` | `robot`（含 `eki` 双协议档案）、`camera`、`force_sensor`、`spindle`、`sanding`、`safety`、`calibration`、`rsi` |
| `ui.yaml` | 设计基准、缩放范围、主题、字体、等宽字体、点云点大小、轨迹线宽、曲线刷新频率 |
| `alarm.yaml` | 报警代码、等级、标题、处理建议（启动时加载） |

加载优先级固定为：

```
环境变量 > QSettings > YAML > 代码内置安全默认
```

- 配置缺失时使用内置默认并记录提示；显式提供但越界的值被拒绝，不会静默采用。
- 常用环境变量：`SANDING_CONFIG_DIR`、`SANDING_ROBOT_IP`、`SANDING_ROBOT_PORT`、
  `SANDING_FORCE_IP`、`SANDING_UI_DESIGN_WIDTH`、`SANDING_UI_POINT_SIZE`。
- QSettings 键示例：`device/robot/ip`、`device/force/max_force_n`、`ui/designWidth`。
- 配方名与任务 ID 仅允许字母、数字、下划线与连字符，防止路径穿越。

## 业务流程

```
设备自检 → 工件扫描 → 点云处理 → 打磨区域选择
→ 工艺参数配置 → 打磨轨迹生成 → 机器人运动预检
→ 仿真确认 → 真实打磨执行 → 数据保存与质量追溯
```

## 代码统计

- C++ 头文件: 32 个
- C++ 源文件: 34 个（含独立 `sanding_rsi_runtime` 运行进程与可选 ALSON 后端）
- QML 文件: 32 个
- 配置文件: 3 个（`ui.yaml` / `device.yaml` / `alarm.yaml`）
- 测试: `tests/tst_workflow.cpp`（流程、标定、配置、安全与界面集成）、`tests/tst_rsi.cpp`（RSI 离线核心与 loopback）、`tests/tst_eki.cpp`（EKI 协议/会话/模拟器）、`tests/tst_point_cloud.cpp`（真实点云预处理与 PLY/PCD IO）、`tests/tst_grinding_target.cpp`（目标契约、序列化与有界空间索引）

## 版本

V1.0 — 2026-08-04 — 初始版本，完整界面框架和 C++ 控制层骨架

## 七步操作流程（V1.13）

步骤 1–7 在中央工作区顶部横向常驻，全部 8 个页面共享同一状态，不再占用右侧独立流程栏。
点击已完成或当前步骤可定位对应页面，浏览页面不会改变完成状态。

1. 设备检查：读取安全状态及相机/点云准备情况。成功加载 PLY/PCD 也可进入离线流程；不会伪造设备连接。
2. 工件扫描：采集或加载有效点云后自动完成。连续预览停止后再继续后续步骤。
3. 区域确认：在“区域规划”页按降采样、裁剪、滤波、已知夹具定位、法向、质量检查六步处理。中央显示原始/处理/对比，右侧编辑当前步骤参数（可收起）及高级算子，底部显示真实质量指标。确认来源、夹具变换和参考面，必检通过后才允许交接当前离线结果。
4. 轨迹生成：生成成功后更新状态，进入仿真页。
5. 仿真预检：查看轨迹统计并确认“演示预览”；当前没有真实碰撞检测。
6. 打磨执行：确认后开始界面演示，支持暂停/继续、停止及手动结束演示。停止和退刀不表示完成。
7. 保存结果：在记录维护页保存 JSON；仅文件实际写入成功才完成，文件明确记录 `mode=demo`、`hardwareValidated=false`。

“刷新状态”重新检查现有状态，不重新采集，不恢复已撤销的确认。
“回退一步”撤销目标步及后续结果；“重新开始”二次确认后重置本轮流程，保留已保存文件。
采集/处理/执行中（含暂停）禁用回退和重新开始。新点云、工艺参数改变或任务切换会使相关后续结果失效。

参数入口：**设备标定 → 参数面板**。沿用只读展示，五项参数绑定当前控制器值；本次不修改速度或力值限制。
点云采集/加载、预处理、已知夹具坐标变换、PCA 法向与平面参考质量检查为真实软件计算；轨迹、预检和执行仍为演示，不能作为真实打磨验收结果。

## RSI 连续轨迹（离线核心）

`add-kuka-rsi-trajectory-control` 的离线部分已实现，真实运动默认关闭：

- 新增独立进程 `sanding_rsi_runtime`（`--server <name> --config device.yaml [--simulator]`），
  通过有限容量本地 IPC 接收 HMI 命令，在自己的线程用 UDP `RsiSession` 按有效周期采样执行。
- `JointTrajectory` 定义版本化六轴关节时间轨迹（模型/关节顺序/单位/工具与坐标版本/SHA-256），
  提供防越界解析、全段与插补段的位置/速度/加速度/jerk 校验及分段五次/三次/线性采样。
- `RsiProtocol` 做有限长度、有限深度、字段有限性与 IPOC 校验；重复/回退/超时/来源异常
  使会话失效并撤销许可；重复周期不推进、不补发、不追赶。
- `SafetyController` 新增与演示输入完全隔离的真实运动许可（来源/期限/会话绑定），
  演示状态不能构造真实许可；默认无真实输入，因此真实轨迹启动始终被拒绝。
- `device.yaml` 的 `rsi.enabled` 默认 `false`，仓库示例不含现场地址与真实限值；缺少运动限制时真实执行关闭。
- 运行进程 `--simulator` 使用 loopback 模拟 KRC，可离线验证周期请求/回复与停止确认。

离线回归

```bash
ctest --test-dir build/qt515-rsi --output-on-failure -R rsi
```

覆盖协议畸形/超大/重复 IPOC、轨迹非法值/越限/起点不匹配、会话超时、loopback 周期与停止确认。
离线测试不替代真实 KUKA、RSI 选件、现场安全回路与本文件第 6 节所述授权。

## EKI 离线核心（默认关闭）

`separate-calibration-and-add-dual-protocol-robot-control` 的阶段4已实现可离线验证部分：

- `eki_protocol`：TCP 流 4 字节大端长度前缀帧，受限 XML（禁止 DTD/实体、限制深度/长度），
  校验会话、序号、有限数值、轴序、操作 ID/状态、命令期限与工具参数。
- `eki_session`：QTcpSocket 与定时器全部在固定工作线程创建；主线程只接收队列信号。
  连接成功仅表会话建立，收到有效反馈才进入 `SYNCHRONIZED`；反馈超时进入 `STALE`。
- 操作契约：`REQUESTED → ACCEPTED → RUNNING → COMPLETED/STOPPED`；接受不等于完成。
  重复 ID 不再执行；命令确认超时锁定 `FAULT`，不自动重发；迟到确认被忽略。
- `MachineController`：真实 EKI 默认关闭（`robot.eki.enabled=false`）；启用时连接、
  反馈、使能/禁用/复位均以机器人反馈为准，不再本地伪造成功。
- `tests/tst_eki.cpp` 覆盖拆包/粘包、畸形 XML、错误会话、重复/迟到确认、停止优先、
  反馈超时、命令超时与配置校验；不替代真实 KUKA 现场验收。

## Qt Creator 与运行库

项目使用 `Qt 5.15.15 - Robotic arm` Kit，qmake 为 `/home/wcq/anaconda3/envs/qt515/bin/qmake`。
Release 推荐构建目录为 `build/qt515`，Debug 为 `build/qt515-debug`。旧 `build` 目录重新运行 CMake 时会自动刷新 Qt 组件路径。
CMake 精确检查 Qt 5.15.15 及组件版本。使用 Conda Qt 时，从同一安装目录链接 C++ 运行库，
并使用传递 RPATH 避免系统 FreeType 与 Conda HarfBuzz 混用。Qt3D 窗口要求 OpenGL 3.2 Core（默认 basic 渲染循环，避免 Scene3D 页面切换冻结）。
独立构建目录会复制既有 `build/resources`，保留标定 STEP 模型。

若 Qt Creator 报“只找到 Qt 5.12.8”，先在“构建”菜单点击“运行 CMake”，再重新构建。
CMake 会补充当前用户 `anaconda3/envs/qt515`、`miniconda3/envs/qt515` 的查找路径，
并清除旧 Qt 组件路径缓存，统一 qmake；不会删除 `build/config`、数据或模型。
其他安装位置可在 CMake 配置中设置 `SANDING_QT_ROOT:PATH=<Qt 5.15.15 安装根目录>`，
也可通过同名环境变量指定。仍严格要求 Qt 5.15.15，不降级接受系统 Qt 5.12。

## 变更记录

| 日期 | 版本 | 内容 |
|------|------|------|
| 2026-09-09 | V1.2 | 七步流程右置、事件驱动状态、刷新/回退/重置及演示结果保存；参数移入设备标定；升级 Qt 5.15.15，增加流程和布局验证 |
| 2026-09-09 | V1.2.1 | 修复 Qt Creator 旧 Kit/旧构建目录只查找系统 Qt 的错误；自动刷新组件缓存并补充 Qt 5.15.15 查找入口 |
| 2026-09-10 | V1.4 | 新增 CalibrationController 与 CalibrationDialog：TCP 四点法（接触点/工具负载 $LOAD）、手眼 Tsai-Lenz AX=XB（眼在手上/眼在手外）、MachineController 法兰位姿与 $TOOL 接口，手眼采集 10–15 组 |
| 2026-09-10 | V1.4.1 | 修复标定对话框首次打开内容塌缩/步骤溢出；新增对话框布局回归检查 |
| 2026-09-10 | V1.4.2 | 标定支持手动输入完整 6 自由度位姿并添加样本，样本集合显示完整 6 自由度；法兰/标定板输入框对齐 |
| 2026-09-10 | V1.4.3 | 修复 TCP 标定输入面板高度不足导致输入框被裁切；布局回归检查覆盖 TCP/手眼模式 |
| 2026-09-10 | V1.4.4 | 修复标定输入框数值被垂直裁切（去除默认内边距并垂直居中） |
| 2026-09-10 | V1.5 | 设备标定页新增相机品牌运行时切换（仅列已编译后端，QSettings 持久化），适配不同品牌 3D 结构光相机 |

| 2026-09-28 | V1.6 | 修复 TCP 位姿约束与残差、标定来源/结果失效、相机串行生命周期、演示执行联锁及 RVC 曝光增益传递；增加离线回归，真实硬件仍待验收 |
| 2026-09-29 | 文档 | 新功能按 OpenSpec 管理提案、设计、可观察规格与实施任务；RSI change 仍待确认 |
| 2026-09-29 | V1.7 | 实现 KUKA RSI 连续轨迹离线核心：关节轨迹解析/校验/采样、受限 XML 协议、UDP 周期会话、独立 `sanding_rsi_runtime` 进程与 loopback 模拟、与演示隔离的真实运动许可；真实运动默认关闭，现场适配待确认 |

| 2026-10-09 | 文档 V0.1 | 新增设备标定分区与 RSI/EKI 按钮控制开发说明及 OpenSpec proposal/design/tasks、六份行为规格；仅文档，未实施或开展设备验证 |
| 2026-10-09 | V1.8 | 设备标定页拆为相机/机械臂标定/机械臂控制/参数四标签；CalibrationController 改为 TCP/手眼独立会话并支持设备变更失效；新增 `RobotConnectionCard` 并登记 qml.qrc；离线构建与 CTest 回归通过，真实运动/EKI/现场验证仍待办 |
| 2026-10-23 | V1.9 | 新增统一 `ConfigLoader`/`ConfigDocument`：env > QSettings > YAML > 默认，机器人/力传感器/主轴/工艺/UI 参数接线，数值与路径白名单校验；执行页主轴转速改读配置；新增配置回归测试 |
| 2026-10-23 | V1.10 | 接通安全联锁：门/急停/示教/通信/力值独立输入与信号，`alarm.yaml` 分级加载，未知报警 SEVERE 兜底，确认只读与显式复位；工作流门禁显示具体阻断原因；真实输入过期撤销许可；执行层急停经安全通道锁存；新增安全回归测试 |
| 2026-10-23 | V1.11 | 新增 EKI 离线核心（长度前缀帧、受限 XML、固定工作线程会话、loopback 模拟器）；操作 ID/接受/运行/完成/停止、重复拒绝、超时不重发；`MachineController` 接通 EKI 连接/反馈/使能请求，真实控制默认关闭；新增 `tst_eki` 与门面集成回归 |
| 2026-10-23 | V1.12 | 落地赛博工业暗黑风视觉体系：新色板/背景层级/语义色/间距/高度令牌，字体与等宽字体配置，卡片与按钮降为两层，全部 QML 裸色值替换为令牌，间距与标准高度回归；新增令牌、QML 扫描与三档布局断言 |
| 2026-10-26 | V1.13 | 按 HTML 参考原型优化工业控制台：横向七步向导、3D/四设备首页矩阵、任务工艺与演示曲线看板、真实安全状态底栏；完整风格文档并入 design.md；STEP 多视口后台加载串行进入 OCC |
| 2026-11-05 | V1.14 | 实现在线/离线结构光点云异步预处理、独立 PLY/PCD 读写、单位转换、ROI/体素/半径去噪/最大连通区域、真实统计、预览与导出；候选区域不代表配准，真实运动仍关闭 |
| 2026-11-06 | V1.14.1 | 修复扫描/区域页点云鼠标旋转：支持左键或中键拖动、双击复位，防止滚动容器抢占；补充真实鼠标事件、二维图片禁用及三档回归 |
| 2026-11-06 | V1.14.2 | 优化点云拖动：独立单线程后台预览、最新请求合并与限频、拖动轻量/松手细节恢复、显示缓存和直接像素写入；增加大点云性能及旧帧/清空/销毁回归 |
| 2026-12-14 | V1.15.11 | 校正标定样本真实性：采集仅接受真实法兰反馈、失败报错，新增显式“演示样本”入口；样本上限硬约束；TCP 结果标注姿态不可用；标定板位姿变更发状态信号 |
| 2026-12-14 | V1.15.12 | 打磨线 P1.8/P1.9：线宽/偏置/道数/所属面/法向侧别/方向属性与异步带宽沿表面校验（所属面、禁磨区、容差、有界可取消）；必填线宽缺失或带宽未通过仅保持草稿；新增纯计算/控制器/三档 QML 回归 |
| 2026-12-16 | V1.15.13 | 打磨目标 P3.1–P3.7：显式质量规则集 plane_reference/surface_geometry（无参考面不计算覆盖率、要求覆盖阻断、不自动切换规则）；目标局部质量与批次确认/规划接收端复核；有界原子目标文件保存/恢复（不保存或恢复确认）；编辑/规则变化撤销确认，撤销/重做不恢复；新增纯计算/文件 IO/控制器/接收端回归 |
| 2026-12-16 | V1.15.14 | 自动合模线/毛刺线 P2.1–P2.6：独立搜索范围/复用选面（不改写 ROI）、局部几何证据与有界追踪/分支拆分/缺口不架桥；候选审核（接受转草稿保留自动来源、排除、截取、手动编辑衔接）；异步取消/失效/不定进度；新增识别纯计算/控制器/布局回归 |
| 2026-12-17 | V1.15.15 | 双协议安全所有权与短期许可：单调时效与许可上限/续期绑定；RSI 跨进程续期/撤销/IPC 断开停止/复位重新准备；EKI STEP/SET_TOOL 许可与所有权门禁及撤销自动 STOP；模拟器重启清理停止标记；新增 RSI/EKI/控制器回归 |
| 2026-12-17 | V1.15.16 | RSI/EKI 停止确认与生命周期停止：模拟器停止确认注入验证未确认超时锁故障、确认后才完成；`notifyControlContextLost` 统一失焦/离开撤销与停止请求；App 窗口失焦/导航离开与控制标签切换阻止未确认离开并显示状态；新增停止确认超时与手动确认回归 |
| 2026-12-17 | V1.15.17 | 手动单轴步进与能力驱动控制：`robot.manual_control` 参数；RSI `stepJoint` 短轨迹校验/双击拒绝；EKI `requestEkiStep`/`requestEkiStop`/`ekiMotionBusy`；EKI 使能/禁用/复位按能力矩阵门禁与 QML 按钮；新增 RSI/EKI 步进与能力回归，`ctest` 5/5（125 通过、2 跳过） |
| 2026-12-17 | V1.15.18 | EKI 工具/负载事务与读回：反馈 `<Tool>` 读回契约与模拟器；工具确认且读回一致后生效；拒绝/超时/读回不符/断连锁 UNKNOWN 并阻止运动准备，显式读回恢复；标定应用在 EKI 连接时走事务；新增协议/事务回归，`ctest` 5/5（127 通过、2 跳过） |
| 2026-12-17 | V1.15.19 | 标定真实法兰来源/手眼配对与结果状态分离：法兰来源/会话/年龄追溯与过期拒绝，真实样本记录设备/工具/坐标版本/时间，手眼双方时间/设备/工具/坐标版本不匹配拒绝，手动/演示来源明示；`resultStatus` 与导出分离计算/保存/局部应用/设备确认/现场验收/来源且 `hardwareValidated=false` 恒定，EKI 设备确认要求工具事务 VERIFIED 且一致；QML 显示分离状态；新增回归，`ctest` 5/5（128 通过、2 跳过） |
| 2026-12-17 | V1.16 | 打磨工艺路径生成（roadmap V1.16）：新增纯离线 `grinding_path_planner`（路径契约/批次复核/工具参数定位/面边界凹边孔洞孤岛/往复扫描/弧长重采样/线偏置多道/禁磨全段+足迹/四类段与过渡参数/曲面贴合与法向/局部正交姿态/去重指标与覆盖/有界保存恢复/锁定顺序优化）；`PlanningController` 异步路径、同源摘要/版本失效、仅预览恢复、彩色叠加预览与 QML 路径面板；新增 `tst_grinding_path` 与控制器回归，`ctest` 6/6（146 通过、2 跳过）；`openspec` 主规格合并并归档 change；不含基座姿态/关节/碰撞/真实下发，`hardwareValidated=false` |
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

## V1.6 修复验证与运行

当前为演示执行：安全状态由明确的模拟输入初始化，真实运动始终禁止。
TCP 使用完整位姿求解及尖端位置 RMS；手动/反馈/合成来源分开，标定结果始终未经硬件验收。
采样变更撤销旧结果；相机 SDK 操作串行，切换/断开异步完成并清除旧点云。
RVC 曝光要求整毫秒（界面输入 us），曝光/增益经范围检查后用于下一次 2D/3D 单曝光采集。
扫描页区分“参数待采集验证”和“参数已用于采集”；后者不代表测量精度验收。

本工作区原 `build/qt515` 缓存指向旧项目；使用新的独立目录，不删除旧配置与数据：

```bash
cmake -S . -B build/qt515-priority-fixes \
  -DSANDING_QT_ROOT=/home/wcq/anaconda3/envs/qt515 \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build/qt515-priority-fixes -j4
ctest --test-dir build/qt515-priority-fixes --output-on-failure
./build/qt515-priority-fixes/sanding_ui
```

回归覆盖退化/不一致 TCP、已知 TCP 恢复、样本来源与变更失效、演示联锁与急停保持、
可控相机后端的在途切换/串行化/参数失败，以及 1024/1280/1920 布局。
离线测试不替代真实相机、KUKA、PLC、力控或运动安全验收；ALSON SDK 缺失时不构建其后端。

## 标定样本真实性（V1.15.11，2026-12-14）

- “采集样本”只接受 `MachineController` 的有效法兰位姿反馈；读取失败时明确报错并拒绝采样，
  不再静默使用合成数据，界面不会出现看似真实的已采样记录。
- 离线演示必须使用标定对话框中的“演示样本”按钮（显式入口），样本来源标记为合成（非真实）；
  演示样本与真实样本共用最大样本数约束，手眼达到上限后拒绝继续添加。
- “手动输入”样本保持手动来源并标记为非真实；以上非真实来源都不会使结果成为硬件验证结果，
  结果仍为 `mode=demo`、`hardwareValidated=false`。
- TCP 四点法只解位置：结果显式标注“姿态不可用”，不把 A/B/C 的占位 0 当作真实工具方向；
  标定对话框与机械臂标定标签均显示该说明。
- 标定板待配对位姿（`setTargetPose`/`clearTargetPose`）变化会发出状态信号，界面可据此刷新。
- 回归：`tst_workflow.cpp` 新增 `calibrationSampleSourceAndLimits`，覆盖缺失位姿报错、
  显式演示来源、样本上限拒绝与位姿信号；离线采集用例改用显式演示入口。
  验证范围为软件离线，未接入真实相机与 KUKA。

## 双协议安全所有权与短期许可（V1.15.15，2026-12-17）

- 真实运动许可使用单调时钟判断时效；`device.yaml` 的 `safety.permit_max_ms`（默认 10000 ms）限制短期许可上限。真实输入停更超过 `input_timeout_ms` 自动锁定并撤销许可；演示来源、缺少会话/档案绑定或超长许可均拒绝。
- 许可续期 `renewRealMotionPermit` 仅允许同一来源、会话与档案且真实安全输入仍新鲜时延长，失效输入不能续期。
- 唯一运动操作所有权：RSI 启动与 EKI `STEP`/`SET_TOOL` 共用同一所有权；冲突请求被拒绝并说明当前所有者，不排队；停止请求优先且不受所有权阻断。
- RSI：控制器按短期许可运行并用新鲜输入半周期续期；许可/输入变化或报警时向独立 `sanding_rsi_runtime` 发送跨进程 `revoke` 请求停止，以机器人停止确认后进入停止态；IPC 客户端断开时运行进程立即请求停止并保持 `PendingStop`；复位后回到 `LOADED` 需重新准备与新许可，不自动续跑。
- EKI：`MachineController` 关联 `SafetyController` 后 `STEP`/`SET_TOOL` 要求真实许可与唯一所有权；许可撤销/输入失效自动发送 `STOP` 并等待操作终态确认，停止/完成/拒绝/断开释放所有权。
- 停止确认与生命周期（V1.15.16）：运行进程在最后目标发送后仍须等待机器人停止确认；仅模拟器可注入 `sim_set_auto_stop_confirm`/`sim_confirm_stop` 验证未确认时超时锁定 `STOP_UNCONFIRMED` 且不报告完成，确认后才报告完成。`RsiTrajectoryController::notifyControlContextLost` 统一处理窗口失焦、导航离开与控制标签切换：撤销许可、跨进程请求停止并保持未确认状态；`App.qml` 与 `CalibrationPage.qml` 在运行未确认时阻止离开并显示状态提示。
- 回归：`tst_rsi::runtimePermitRenewRevokeAndDisconnect`（许可续期绑定、跨进程撤销、复位不自动续跑、IPC 断开停止）、`runtimeStopConfirmTimeoutAndManualConfirm`（最后目标/手动停止确认、超时锁故障、复位重新准备）、`tst_workflow::rsiControllerOwnershipPermitAndRevocation`（所有权、短期许可、撤销停止、失焦离开停止）、`machineEkiMotionOwnershipAndPermitGate`（EKI 许可/所有权门禁与撤销 STOP）以及 `rsiRealMotionPermitGating` 扩展。仍为离线 loopback，未替代现场机器人端工程与真实运动验收。

## 手动单轴步进与能力驱动控制（V1.15.17，2026-12-17）

- `device.yaml` 新增 `robot.manual_control`（`step_deg`、`step_duration_ms`、`max_velocity_deg_s`、`max_acceleration_deg_s2`，默认 1° / 500 ms / 5°/s / 10°/s²）；越界或格式非法在 RSI 配置加载时拒绝，EKI 经 ConfigLoader 范围校验并记录回退。
- RSI 单轴步进（`RsiTrajectoryController.stepJoint`）：取新鲜实际关节反馈为起点，构造有限两点关节短轨迹并复用 `TrajectoryValidator`（起点、软限位、速度、插补限值）；缺少反馈/许可、非法关节或方向、超限均拒绝且不残留所有权；单操作异步 `load→prepare→start`，处理中 `stepPending` 再次点击返回 `STEP_BUSY` 不排队；完成事件标记 `manualStep/axis/direction`，成功/拒绝/故障后释放所有权。
- EKI 单轴步进（`MachineController.requestEkiStep`）：要求机器人端声明 `step` 能力、真实许可与唯一所有权，命令含关节/带符号位移/最大速度/最大加速度；已有挂起请求返回 `EKI_BUSY` 不排队；处理中 `ekiMotionBusy`；`requestEkiStop` 允许停止优先且幂等。
- 能力驱动使能/禁用/复位：`MachineController.ekiSupports(step/enable/disable/reset/tool)` 读取机器人反馈能力矩阵；`enableRobot/disableRobot/resetAlarm` 未声明能力或已有挂起命令时拒绝且不发送命令，结果仅由机器人操作终态更新。QML 控制标签新增 EKI 连接/断开与能力说明、停止（RSI/EKI）、请求使能/请求禁用/EKI 复位报警，A1–A6 ± 按钮按当前通道与许可可用；无能力时禁用并说明原因。
- 回归：`machineEkiCapabilityAndStepDispatch`（EKI STEP 全链路、双击/并发拒绝、非法参数、能力关闭全部拒绝且不发命令）、`rsiControllerAxisStepBoundsAndDoubleClick`（无反馈/无许可/非法参数/双击拒绝/正反向两步/软限位拒绝）及原 EKI 使能/禁用回归；`ctest` 5/5（125 通过、2 跳过）。仍为离线 loopback/注入反馈，真实机器人能力与执行契约待现场。

## EKI 工具/负载事务与读回（V1.15.18，2026-12-17）

- EKI 周期反馈新增可选 `<Tool>` 读回节点（`X/Y/Z/A/B/C`、`Mass`、`CogX/CogY/CogZ`、`Version`）；协议校验有限值、范围、缺字段与重复节点；缺失视为无有效读回。
- `MachineController.requestToolTransaction(...)` 提交单次 `SET_TOOL`（含工具位姿与负载），要求真实许可、唯一所有权、机器人端 `tool` 能力且无挂起操作；模拟器在完成后按参数更新读回并递增 `tool-rev-N`。
- 仅在机器人操作 `COMPLETED` 且周期读回与请求一致（≤1e-3）时更新 `toolFrame/toolLoad/toolVersion` 并标记 `VERIFIED`。机器人拒绝、指令超时、读回不一致/缺失或会话断开统一进入 `UNKNOWN`：保持旧值不冒充生效，阻止新的工具写入以及 RSI/EKI 运动准备；`acknowledgeToolReadback()` 仅能用当前有效周期读回显式恢复（无有效读回时拒绝）。
- 设备标定页 TCP“应用”在 EKI 已同步时改走工具事务，未接受则报错且不本地假成功；离线未连接保持原演示骨架并标注演示。控制标签显示工具事务状态、工具版本与未知告警。
- 回归：`tst_eki::protocolToolReadbackValidation`（读回编解码/缺字段/重复/越界）与 `tst_workflow::machineEkiToolTransactionReadbackAndUnknownLock`（确认读回生效、读回不符/机器人拒绝/反馈中断超时转未知、未知阻断 EKI/RSI 运动准备、显式恢复）；`ctest` 5/5（127 通过、2 跳过）。仍为离线 loopback，真实 EKI 机器人端工具槽位/读回与现场验收待确认。

## 轨迹定时与三维预检（V1.20，2026-12-17）

- 新增 `include/sanding_ui/timed_grinding_preview.h`、`sanding_ui/src/timed_grinding_preview.cpp`（纯离线，不含实机下发）：
  - `planTimedTrajectory` 按设备周期量化时间轴、校验运动限值与工艺速度目标，输出严格递增采样、速度偏差、总工时及按约束/轴的拒绝问题。
  - `runTimedPreflight` 复核离散点与插补中间量（位置/速度/加速度/加加速度）及全段碰撞（复用 V1.19），逐项记录轴、时间区间、约束或对象对/段号；任一失败/场景不完整/环境变化不导出通过结论。
  - `TimedTrajectoryPlayer` 播放/暂停/拖动/单步/倍率均按同一时间戳采样关节、段映射与工具位姿，原始摘要不变。
  - `createTimedPreflightReport`/`validateTimedPreflightReport` 绑定轨迹/工具/场景/限值/算法摘要，变更时报告失效并列出新旧摘要差异；演示/离线报告恒定不可用于实机。
  - `TimedPreviewRequestGate` 在切换任务/关闭页面/新请求时取消旧请求，迟到结果不能刷新新任务。
- 回归 `tst_timed_preview` 7 项；`ctest` 13/13（196 通过、2 跳过）。当前为纯离线模块，未接入控制器/界面或实机下发。

## 机器人非接触联调与验收（V1.21，2026-12-17）

- 新增 `include/sanding_ui/kuka_noncontact_qualification.h`、`sanding_ui/src/kuka_noncontact_qualification.cpp`（纯离线记录/门禁，不执行现场操作）：
  - 冻结联调资料逐项检查型号/控制柜/选件/工程备份/恢复证据/协议适配记录及版本评审；缺项或仅模拟资料阻止升级。
  - 只读反馈核对轴序、单位、坐标、法兰来源与年龄，记录偏差和过期行为，运动命令下发数恒为 0。
  - 互斥/停止时序证据检查许可撤销、停止请求/确认、未确认保持锁定、重连不续跑、双通道竞争拒绝且无运动命令并生成摘要。
  - 周期性能按批准压力时长计算 p95/p99/最大回复时延与迟到/丢包比例，缺数据/缺阈值/超标不通过。
  - 现场试验门禁要求当次授权、主轴关闭证据、专用无接触预检（不得含接触段）与安全许可；非接触结论需全部前置证据和签署信息，恒定不批准接触加工/生产放行。
- 回归 `tst_kuka_qualification` 7 项；`ctest` 13/13（196 通过、2 跳过）。真实设备资料、现场授权/只读/压力测试/签署未执行，`hardwareValidated=false`。

## 力控、主轴与任务执行（V1.22，2026-12-17）

- 新增 `include/sanding_ui/grinding_execution_loop.h`、`sanding_ui/src/grinding_execution_loop.cpp`（纯离线）：
  - 六维力处理报告原始/补偿量、单位与年龄，支持零点/重力/坐标补偿；断线/坏帧/过期/单位错误失效数据不再以零力替代。
  - 力控包络报告跟踪偏差，失触/超力/补偿越界/反馈非法触发批准停止策略并锁定，停止策略未批准拒绝。
  - 主轴反馈未达目标/过期/驱动报警禁止进入接触段并显示目标/实际差值与原因。
  - 真实许可对急停/门/夹紧/通信/力值/工具/主轴任一未知拒绝启动，运行中失效撤销许可进入故障；复位不自动启动。
  - 任务进度仅接受当前任务/操作/段号匹配的接受与带完成证据的完成反馈推进并记录实际段号/工艺数据；中断恢复显示最后确认段与设备差异，需停止确认、工件/实际状态核对、同版重新预检与新授权，不自动续跑；接触加工验收独立记录通过范围或失败原因，缺证据不标生产可用。
- 回归 `tst_grinding_execution_loop` 9 项；`ctest` 13/13（196 通过、2 跳过）。未接入真实力传感器/主轴/机器人执行，`hardwareValidated=false`。

## 打磨后质检与生产追溯（V1.23，2026-12-17）

- 新增 `include/sanding_ui/grinding_inspection_trace.h`、`sanding_ui/src/grinding_inspection_trace.cpp`（纯离线）：
  - `matchRescanPair` 对前后工件标识/扫描有效性/基准区配准残差/坐标版本失配逐项拒绝合格判定。
  - `buildDeviationMap` 按参考面输出有符号偏差正负方向、超差面积、未知/遮挡面积、覆盖率；缺测/遮挡不计作合格，缺参考/公差/单位错误阻断。
  - `evaluateInspectionCapability` 在只有前后点云而无公差/有效参考时仅输出变化量与不可判定原因，不宣称尺寸或粗糙度合格；无粗糙度计量不宣称粗糙度合格。
  - `ProductionEvidenceRecord`/`saveProductionEvidenceFile`/`loadProductionEvidenceFile` 原子保存并重开生产证据，绑定工件/配方/工具/标定/轨迹/报警版本、实际耗时与检验结论，缺字段/摘要篡改/写失败不返回成功。
  - `acceptReworkSuggestion` 在余量满足评审条件、操作员确认且原报告摘要匹配时生成关联原任务的新草稿，保留原报告并要求重新目标确认/预检，不自动执行。
- 回归 `tst_grinding_inspection_trace` 6 项；`ctest` 13/13（196 通过、2 跳过）。独立计量样件验收、真实生产证据来源与执行接线待现场，`hardwareValidated=false`。

## 碰撞检测与空行程避障（V1.19，2026-12-17）

- 新增 `include/sanding_ui/grinding_collision_check.h`、`sanding_ui/src/grinding_collision_check.cpp`（纯离线几何，不发送机器人指令）：
  - `CollisionScene` 冻结单位 `mm`/坐标系 `base`/几何版本、机器人连杆/基座/工具有效面/主轴外壳几何及夹具/工件/支架/环境对象（Box/Sphere/Capsule/Mesh）；缺夹具、缺工件、单位/坐标系/版本/机器人几何缺失、重复对象、网格损坏/越界/退化逐项列出并拒绝，未知空间不会标记通过。
  - `checkMotionCollisions` 按关节变化与 `sampleStepDeg` 保守细分相邻航点并正解，计算机器人连杆/工具/主轴与场景对象及自碰最小间距；记录 `objectA/objectB/code/segmentIndex/pathIndexStart/pathIndexEnd/minimumClearanceMm` 与全局最小间距证据并阻断。
  - 授权工艺接触：仅 `tool_effective` 与目标工件在两端均为匹配 `contact` 段且存在显式授权规则且穿透不超容差时允许；主轴外壳碰工件报 `SPINDLE_INTERFERENCE`，越界/非接触/目标不符报 `UNAUTHORIZED_TOOL_CONTACT`。
  - `avoidMotionCollisions` 全段预检后仅重规划非接触空行程，通过关节空间候选绕行点全段碰撞复核并插入必要 `isVia` 点，保持接触航点顺序/关节/段映射不变，复核关节连续性与正解回代及全段碰撞；接触段碰撞拒绝改道；环境摘要变化、取消、超预算、无解/无绕行空间均拒绝且 `waypoints` 为空、禁止直连端点回退。
- 验证：`tests/tst_grinding_collision.cpp` 7 项通过；`ctest` 9/9（167 通过、2 跳过），`qmllint` 通过。限制：当前为纯离线模块接口，尚未接入控制流程/界面；真实场景网格与安全距离认证、V1.20 定时预检/真实下发/现场验收待后续，`hardwareValidated=false`。

## KR210 连续运动学（V1.18，2026-12-17）

- 新增 `include/sanding_ui/kr210_kinematics.h` / `sanding_ui/src/kr210_kinematics.cpp`（纯离线，不发送机器人指令）：
  - `Kr210ModelProfile` 冻结型号、外部轴配置、单位、标准 DH 连杆、轴符号、软限位及残差/步长/奇异/容差阈值；缺项逐条列出并阻断求解。支持有界原子 JSON 文件读写与确定性摘要；`simulated=true` 档案仅离线验证（正解可校核但不放行、关节路径 `handoffAllowed=false`、交接拒绝 `OFFLINE_ONLY`）。
  - `forwardKinematics` 输出各连杆、法兰与可选工具位姿；`calibrateForwardKinematics` 对独立参考关节/法兰/工具分别报告位置与旋转最大残差及最差样本，任一超档案标准不可放行。
  - `solveInverseKinematics` 使用几何雅可比与阻尼最小二乘多种子求解多组逆解，保留轴序、构型、软/硬限位、奇异/翻腕、可操作度与回代误差；`planKr210JointPath` 连续跨段筛选起始构型与关节步长约束，保留每点候选与原段映射。无解/越限/奇异/腕部跳变/不连续分别报 `UNREACHABLE`/`JOINT_LIMIT`/`SINGULARITY`/`WRIST_JUMP`/`NO_CONTINUOUS_SOLUTION` 并定位首个异常索引，失败不输出截断路径；取消/预算耗尽同样清空结果。
  - 关节路径绑定 `modelDigest/startSnapshotDigest/toolDigest/pathDigest`；`checkKr210JointPathHandoff` 在模型、起始关节快照、工具或路径输入变化时拒绝旧路径，列出 `invalidatedDependencies` 并说明需重新求解的依赖。
- `PlanningController` 新增 `jointPathPlan/jointPathBusy/jointPathAvailable/jointPathStatus/jointPathIssues/jointPathMetrics/jointPathHandoffAllowed/jointPathStartConfigured/kinematicProfileLoaded` 与 `setKinematicProfile/loadKinematicProfileFile/setJointStartConfiguration/generateJointPath/cancelJointPathPlanning/invalidateJointPath/checkJointPathHandoff`，后台 `QtConcurrent::run + QFutureWatcher` 求解；工具位姿/档案/起始构型变化撤销旧结果。
- 验证：`tests/tst_kr210_kinematics.cpp` 7 项（模型冻结/文件、正解分别残差与模拟档案、多逆解/回代、连续路径与交接重算依赖、首异常段无截断/腕部/奇异/取消/预算）及 `tst_workflow::grindingPathPlanningControllerFlow` V1.18 段；`ctest` 8/8（160 通过、2 跳过），`qmllint` 通过。限制：实际 KR210 子型号/零位/DH 现场冻结、避障(V1.19)、定时预检(V1.20)、真实下发与现场验收待后续，`hardwareValidated=false`。

## 工件定位与工具姿态（V1.17，2026-12-17）

- 新增 `include/sanding_ui/grinding_tool_poses.h` / `sanding_ui/src/grinding_tool_poses.cpp`（纯离线，不含机器人指令/现场验收）：
  - `RigidPose` 统一以 `fromFrame→toFrame`、单位 `mm`、有限正交旋转（det=+1）表示；方向、单位或坐标系不合法直接拒绝。`validateCoordinateChain` 分别回放眼在手外与眼在手上链，校验合成 `camera→base`、独立基准点误差与正反变换往返误差，并覆盖非零旋转夹具。
  - `reviewCalibrationPoseSources` 列出来源缺失/失配：手眼/法兰/相机目标/夹具/TCP 缺失、四点法仅位置时 `TCP_ORIENTATION_MISSING` 并明确禁止零旋转补齐、手眼误差超限、相机与法兰时间差超过阈值、眼在手上采集法兰缺失/时间失配。
  - `planGrindingToolPoses` 按接触点/法向/切向、倾角、工具偏置、磨损补偿与磨损版本计算基座系 TCP 与法兰位姿序列；`solveToolContactPoint` 从独立已知法兰姿态反算接触点，超配方阈值报 `CONTACT_INVERSE_ERROR`（带段号）；连续四元数检查相邻实际旋转跳变，超限报 `POSE_JUMP`（带段号/目标/角度）；支持取消与预算耗尽且失败不返回部分批次。
  - `convertInternalToControlCabinet` 使用显式 `KUKA_ABC_ZYX` 约定完成内部四元数→控制柜角→回算实际旋转误差；缺约定、未知约定或奇异边界拒绝；`checkPoseSequenceContinuity` 处理符号连续与 ±180° 表示边界。
  - `WorkpiecePoseMonitor` 监测夹具定位残差、基座版本与位姿变化，越限/变更即失效并要求重新定位，`canReuse` 拒绝历史路径复用。
- `PlanningController` 新增 `toolPosePlan/toolPoseBusy/toolPoseAvailable/toolPoseStatus/toolPoseIssues/toolPoseMetrics/toolPoseHandoffAllowed/workpiecePoseValid/workpiecePoseReason` 与 `generateToolPoses/cancelToolPosePlanning/invalidateToolPoses/setWorkpiecePose/setToolPoseTcpToFlange/setToolPoseLimits`，后台 `QtConcurrent::run` 先校验路径可交接/工件定位有效，完成按活动请求号提交，路径/目标/参数/标定或工件定位变化撤销结果与下游确认；`WorkflowController` 接收 `workpiecePoseInvalidated` 撤销步骤 3+ 并提示重新定位。`build/config/device.yaml` 新增 `sanding.tool_pose_*` 与 `workpiece_max_residual_mm` 配置。
- 验证：`tests/tst_grinding_tool_poses.cpp` 7 项与 `tst_workflow::grindingPathPlanningControllerFlow` V1.17 段；`ctest` 7/7（153 通过、2 跳过），`qmllint` 通过。限制：不含自动多视角采集、通用 CAD 配准、真实夹具来源/基座版本设备写入、真实机器人下发与现场验收，`hardwareValidated=false`。

## 打磨工艺路径生成（V1.16，2026-12-17）

- 新增 `include/sanding_ui/grinding_path_planner.h` / `sanding_ui/src/grinding_path_planner.cpp`：纯离线几何/契约计算，统一工件坐标系毫米，不依赖相机 SDK、QML 或设备通信，不生成基座位姿、关节路径或运动许可。
- 路径契约：`GrindingPathPlan`/`GrindingPathSegment` 每段含批次摘要、目标、段号、类型（`approach/contact/retract/transition`）、`workpiece` 坐标系、毫米点列、单位法向/切向、接触局部正交 X/Y/Z 轴、`processRef=recipeId@version` 与版本；`validate()` 拒绝非有限值、非单位向量、非正交姿态、越界/畸形段和批次摘要不一致。
- 批次与工具参数：`reviewTargetBatchForPathPlanning` 逐项阻断空/失效/未确认/演示/未审核自动候选/缺少所属面或带宽的批次；`PathToolParameters` 校验工具直径、有效宽度、边距、道数、重叠率 `[0,1)` 与配方版本，并定位字段；名义道距 = 有效宽度 ×（1-重叠率）。
- 几何能力：面加工域网格提取外轮廓/内孔/凹边/孤岛（各自编号，不能闭合报 `BOUNDARY_GAP`）；按指定方向/起点生成交替往复扫描，换向段检查允许域；弧长重采样保留开线端点/尾段与闭线接缝连续无零长段；线目标按所属面局部法向偏置多道并记录方向/实际偏移，越界、退化或自交拒绝整批；禁磨区对全段及工具足迹做盒相交并记录违规区间；进退刀/转场显式分型，目标间/域外转场标记待避障，缺少有效过渡参数阻断；曲面接触点检查最近偏差/邻点下限/局部法向夹角，报告最大偏差与缺失位置并拆分去除跨空补线；切向退化定位失败点。
- 指标与预览：按段累计点数/接触与空行长度；覆盖面覆盖率按工具有效足迹并集与目标面积去重计算（另报线有效弧长覆盖），分母无效标未知；未定时 `timeKnown=false`、`estimatedTimeSec=-1`，界面显示未知而非固定工时。`CameraController::setPointCloudColoredOverlay` 支持分色叠加：接触绿、进退刀黄、域内换向橙、待避障转场紫、问题段/问题位置红、法向蓝；旋转/平移/缩放不改变路径摘要。
- 保存/恢复与顺序：`saveGrindingPathFile/loadGrindingPathFile` 有界原子读写并完整契约校验；控制器恢复要求当前确认批次与批次摘要/点云/标定/任务版本一致，否则拒绝且不替换当前数据；同源恢复只恢复离线预览并 `handoffAllowed=false`。`GrindingTarget.orderLocked` 支持锁定相对次序，`optimizeTargetOrder` 比较转场长度差，采纳后更新顺序并重新生成校验全部过渡。
- 控制器与配置：`PlanningController` 新增 `generateTrajectory` 真实路径异步分支（无启用目标时保留明确 `demo` 模式）、`pathPlan/pathPlanStatus/pathPlanMode/pathPlanMetrics/pathPlanIssues/pathTimeKnown`、路径工具/边距/道数属性、取消、保存/恢复、顺序优化/采纳、锁定与扫描方向/起点接口；目标/参数/输入变化与切流调用递增请求号、取消并丢弃旧结果；`WorkflowController` 仅在本阶段路径可交接时推进，恢复预览与阻断结果不确认预检。`build/config/device.yaml` 新增 `sanding.effective_width_mm/edge_margin_mm/path_passes/path_recipe_id/path_recipe_version/path_approach_mm/path_retract_mm/path_clearance_mm/path_boundary_cell_mm/path_resample_step_mm/path_surface_tolerance_mm/path_normal_neighbor_radius_mm/path_max_normal_angle_deg/path_min_neighbors/path_snap_tolerance_mm/path_max_checks`，经 ConfigLoader/QSettings/环境变量覆盖与范围校验。
- 界面：区域规划页“目标”标签新增离线路径面板（生成/取消、保存/恢复、顺序优化/采纳、状态、指标、问题摘要、顺序建议与离线边界提示）；轨迹仿真页在未定时显示 `--`。离线路径面板纳入三档布局回归。
- 验证：新增 `tests/tst_grinding_path.cpp`（17 项纯离线回归：契约、批次、参数、边界、往复/起点、道距/残差、重采样、线偏置/自交、禁磨/足迹、四类段/过渡参数、稀疏带/法向突变、曲面贴合、局部帧、保存/篡改、锁定顺序、验收集/取消/预算）及 `tst_workflow::grindingPathPlanningControllerFlow`（异步生成/预览摘要稳定/保存恢复仅预览/跨版本拒绝/顺序采纳重验/规划中编辑丢弃旧结果）；`ctest` 6/6（146 通过、2 跳过），`qmllint` 与 `openspec validate --all --strict` 通过。限制：不含基座位姿、关节可达性/碰撞避障、轨迹定时、真实机器人下发与现场验收，`hardwareValidated=false`。

## 标定真实法兰来源、手眼配对与结果状态分离（V1.15.19，2026-12-17）

- `MachineController` 记录法兰位姿来源、会话号与单调接收时间，`flangePose` 附带 `source/sessionId/ageMs`；EKI 反馈以 `eki` 来源和会话号更新，RSI 关节反馈不冒充法兰。`flangeAgeMs/flangeFresh` 供采样时效判断。
- `CalibrationController.addSample` 拒绝关节/合成/手动/演示/模拟来源以及超过 `calibration.hand_eye.flange_max_age_ms`（默认 2000 ms，可由环境变量 `SANDING_CALIBRATION_FLANGE_MAX_AGE_MS` 或 QSettings `calibration/flangeMaxAgeMs` 覆盖）的过期法兰。真实样本记录 `deviceSource/sessionId/toolVersion/capturedAtMs/flangeAgeMs/coordinateVersion`，手眼样本另记 `targetSource/targetSessionId/targetSkewMs`。
- 手眼配对要求目标位姿采集时间有效且与采样时间差不超过 `calibration.hand_eye.pair_max_skew_ms`（默认 500 ms，环境变量 `SANDING_CALIBRATION_PAIR_MAX_SKEW_MS` / QSettings `calibration/pairMaxSkewMs`）；同一会话内的真实样本必须保持设备来源、工具版本（以及手眼的相机来源/坐标版本）一致，不一致以 `DEVICE_SOURCE_MISMATCH`/`TOOL_VERSION_MISMATCH`/`COORDINATE_VERSION_MISMATCH`/`TARGET_SOURCE_INVALID`/`PAIR_SKEW`/`STALE_FLANGE` 拒绝。`setTargetPoseMeta(source, sessionId, coordinateVersion)` 设置目标元数据；手动/演示样本明确标注 `manual`/`synthetic`。
- 结果状态分离：`resultStatus` 与导出 JSON 记录 `computed/saved/localApplied/deviceConfirmed/fieldAccepted/source/hardwareValidated/mode/deviceState/toolVersion`。`saved` 仅在文件原子写入成功后置真；`deviceConfirmed` 仅当 TCP 结果已应用、EKI 工具事务为 `VERIFIED` 且工具位姿/负载与结果一致；`fieldAccepted` 与 `hardwareValidated` 恒为 false，不因全真实样本或非模拟器模式变真，现场验收以独立记录表达。
- QML 结果卡显示来源及计算/保存/应用/设备确认/现场验收分离状态；设备标定页保留 TCP 姿态不可用说明。
- 回归：`calibrationTraceabilityPairingAndStatus`（关节拒绝、过期拒绝、元数据记录、时间偏差/来源/坐标版本不匹配拒绝、手动/演示来源、离线演示保存导出状态）与 EKI 事务回归内的工具版本变化拒绝、设备确认分离；`ctest` 5/5（128 通过、2 跳过）。真实设备来源配对与现场验收记录流程仍待现场确认。

## 在线与离线结构光点云处理（V1.14）

1. 打开“工件扫描”，点击“单位：毫米/米”切换离线读取单位（默认毫米，米仅在加载时乘 1000），加载 `.ply` / `.pcd`；离线读写不初始化或连接相机。在线时连接已配置相机，触发采集；连续采集可开启“自动处理”（默认关闭）。
2. 点击“处理点云”，或进入“区域规划”设置处理算子与参数。算子目录提供 ROI 裁剪、体素降采样、半径去噪、最大连通区域四个按钮，点击加入流水线；每个算子卡片可上移、下移、移除并编辑其参数（区域最少点数为全局门限）。流水线与参数修改立即撤销旧结果及后续演示确认；界面修改仅作用本次会话（重启后恢复 `build/config/device.yaml` 的 `perception` 段默认流水线）。
3. 查看实际处理点数、点数保留比例、邻域最近点距、中心和轴对齐包围盒。保留比例 = 最终点数 / 输入 XYZ 点数（包括无效点），不是表面覆盖率；点间距至多抽样 2048 点，统计配置邻域内最近邻，未找到邻居时显示“—”。
4. 使用“原始点云 / 处理结果”切换预览，左键或中键拖动旋转，双击左键或中键复位；“保存结果”选择本地 `.ply` / `.pcd` 文件，保存的是处理结果毫米 XYZ；“保存点云”保存原始有限点。
5. 按下文 V1.15.1 完成六步质量检查并确认规划输入后可继续已有演示流程；轨迹、碰撞预检、力控与真实执行仍未由本功能实现。不自动连接相机或发送运动指令。

格式：PLY 支持 ASCII、binary_little_endian、binary_big_endian 标量顶点；PCD 支持 ASCII、未压缩 binary 与字段重排，忽略颜色/强度等额外字段。不支持 PCD binary_compressed、PLY 顶点 list 属性，错误时明确提示并撤销旧数据。PLY 顶点必须在其他非空数据元素之前，后续面片不参与处理。

限额：默认文件上限 256 MiB（max_file_mb 可调整至 512），默认输入上限 200 万点（max_input_points 可调整至 500 万，在线/离线共用），默认降采样工作点上限 50 万、每个邻域阶段（去噪、连通、间距统计）的检查预算各 3 亿次；越限明确失败，可通过增大体素或缩小 ROI/邻域减少工作量。最大连通区域是几何候选，会受夹具/背景影响；尚无背景平面剔除、自动 CAD 配准或真实标定 TF 应用；V1.15 新增 PCA 法向与显式已知夹具变换，需按实际数据调整 ROI。

本次使用独立目录，避免既有旧 checkout 缓存：

```bash
cmake -S . -B build/pointcloud -DSANDING_QT_ROOT=/home/wcq/anaconda3/envs/qt515 -DCMAKE_BUILD_TYPE=Release
cmake --build build/pointcloud -j4
ctest --test-dir build/pointcloud --output-on-failure
./build/pointcloud/sanding_ui
```

## 打磨面/打磨线选取基础（V1.15.12，实施中）

本版本完成 OpenSpec change `plan-grinding-surface-and-line-selection` 的 P0 与 P1.1–P1.9，**尚未实现自动合模线/毛刺线识别；面/线目标仍为草稿或就绪态，不能用于真实交接**：

- 新增目标数据契约：几何上下文、面/线目标、自动候选、确认批次均校验坐标系（workpiece/mm）、有限值、数量上限、版本与点云摘要；
- 点云预览缓存保留显示点到处理点序号映射，最终帧生成逐像素可见点深度/ID 缓冲并标记多层；`CameraController::pickPointCloud` 在后台按渲染帧版本拾取，返回可见前层点序号、位置和歧义标记，旧帧或视图变化后的结果被拒绝；
- 新增有界空间索引（点数、检查预算、取消、非法半径拒绝），为后续种子扩展与自动识别复用；
- 区域规划页新增工具行：浏览 / 框选 ROI / 矩形选面 / 多边形选面 / 种子选面 / 手动选线，以及完成、撤销、取消；工具互斥，面/线仅在“处理后”图层可用。矩形和 ROI 松开后回到浏览；多边形逐点闭合；种子点在有界邻域内扩展；手动选线每次点击添加控制点，显式完成才退出；
- 矩形/多边形选面通过深度/ID 缓冲只取可见前层点，返回点数、序号和包围盒；选点按空间邻接拆分为连通面，提示面数与各面点数，不合并包围盒或凸包，小面只标记不丢弃；QML 按图像实际绘制尺寸（含留白）归一化坐标，DPR 不参与换算；
- 选面组合支持替换/添加/减去/禁磨区；种子扩展在边界、折边、禁磨区和点数/预算上限停止并分类提示；禁磨区为三维排除盒，不改变原始点云；
- 右栏“打磨目标”标签可把选面草稿按连通面提交为独立目标、把手动线提交为线目标；支持列表选择、重命名、启用/禁用、排序、复制、删除、清空和撤销/重做。点云/参数/标定变化会把已有目标标记为待更新；撤销/重做不恢复确认；
- 区域规划页采用左侧正方形点云显示、右侧“步骤/算子/操作/目标”控制台：六步按钮保留顶部导航，工具、组合、显示开关与线编辑集中在“操作”标签，参数和目标在右侧滚动查看；
- 面目标显示平面网格估计面积、方法与边界格数；平面残差超阈值时显示“面积待计算”，不套用包围盒或点数；
- 手动线支持控制点选择、插点/移点/删除、反向、开闭合；点击“完成”异步执行整段贴面校验，检查表面支持、法向连续性、禁磨区与间隙，跨孔/跨空不会自动架桥；失败保留草稿并禁止交接；
- 线目标工艺属性：线宽、法向偏置、打磨道数、所属面（可选）、法向侧别（+Z/-Z）与方向；设置后立即生效并进入撤销事务，线宽/侧别/所属面变化使旧带宽结论失效；
- “校验带宽”按当前线宽在表面内偏移采样点两侧边缘，检查容差内表面支持、所属面点集与禁磨区，异步执行且结果按线宽/侧别/采样数校验迟到；线宽必填缺失或带宽未通过时目标保持草稿，通过后才显示就绪（仍需批次确认）；
- 拾取与选择参数位于 `ui.yaml` 的 `pointCloudPickDepthToleranceMm`、`pointCloudPickMaxPixels`、`pointCloudSelectionMaxPoints`、`faceConnectRadiusMm`、`faceMinComponentPoints`、`faceMaxComponents`、`faceAreaCellMm`、`faceAreaMaxResidualMm`、`faceSeedMaxNormalDeg`、`faceSeedMinNeighbors`、`faceSeedBoundaryRatio`、`faceSeedMaxPoints`、`lineSampleStepMm`、`lineMaxProjectionMm`、`lineMaxGapMm`、`lineMaxNormalDeg`、`lineMinNeighbors`、`lineWidthMinMm`、`lineWidthMaxMm`、`lineWidthRequired`、`lineBandToleranceMm`、`lineBandMaxSamples`；
- 显式质量规则集：`plane_reference`（默认，工件 XY 平面参考网格与平面 RMS）与 `surface_geometry`（无参考面曲面局部几何；无参考面时不计算覆盖率，显示“无参考面，未计算”；规则要求参考覆盖但缺少参考面时阻止放行，不自动切换规则或放宽阈值）。`device.yaml` 的 `inspection.rule_type/require_coverage`、配方 `ruleType/requireCoverage` 与区域页规则按钮同步；目标局部质量按当前规则评估；
- 目标批次：任意目标编辑、规则变化或数据/标定/任务变化均撤销已确认批次；撤销/重做不恢复确认。“确认目标批次”要求非空、全部启用目标就绪，任一启用目标无效阻断整批；区域确认/轨迹生成入口复核已确认批次仍对应当前点云、处理、标定、任务与规则；
- 目标文件：“保存目标/恢复目标”使用版本化有界 JSON（`QSaveFile` 原子写入、默认 8 MiB 上限由 `targetFileMaxBytes` 配置）；文件不保存已确认对象或运动许可；恢复后不自动确认/就绪，与当前数据不匹配的目标标记待更新且不能确认，损坏或超限文件失败且不破坏当前目标；
- 自动识别（P2.1–P2.6）：目标页“自动识别”区选择合模线/毛刺线，设置来源坐标搜索范围（mm）或复用所选面点集（仅约束识别，不改写预处理 ROI）；两链路分别以局部平面残差脊线和邻域基线突出高度作为几何证据，异步产生有界待审核候选（含长度、支持点数、证据强度、分支/缺口标记、0..1 几何排序分与 `feature-line-v1`）。纯平面等无候选时不生成示例线；缺口不跨接；分支拆分为独立候选并标记；候选可逐条截取、排除或“接受”转为线草稿（保留 `source=auto`/`candidateId`，可继续手动编辑，仍须整段贴面、线宽与带宽校验及批次确认）。识别期间可取消，范围/类型/数据/标定变化清除旧候选并丢弃迟到结果；忙时显示不定进度；
- 回归：`tst_grinding_target`（含带宽、目标文件 IO、自动识别证据/分支/缺口/上限）、`tst_point_cloud`（含曲面规则不套用平面指标）、`tst_workflow::pointCloudVisiblePick`、`planningSelectionToolState`、`grindingTargetConfirmRuleAndHandoff`、`featureLineRecognitionReviewAndInvalidation` 与三档 `uiLayouts`；设置 `SANDING_SAMPLE_PCD` 时还会用外部样件验证加载、预处理、索引与预览拾取，样件不纳入版本库。

P2.7 独立标注样件验收（检出/误报/距离/连续性/修正量/耗时）与 P0 标注验收数据仍未完成；真实正常锐边/夹具负样本误报未测量，合成数据结果不代表现场识别率；目标“就绪”只表示几何、工艺必填属性与局部质量通过，不代表真实交接；无启用目标时保留既有演示区域确认路径（严格非空目标集合门禁待全量验收收口）。区域确认和轨迹生成仍使用既有质量门禁与演示路径，面/线几何与确认批次不转换为 TCP 路径，真实运动保持关闭。

测试中的在线输入来自模拟相机后端；RSI/EKI 测试仅使用 loopback。真实结构光相机单位、噪声参数和现场数据处理效果需另外验收。

软件验证记录见 [V1.14 点云验证记录](openspec/changes/archive/2026-11-05-process-structured-light-point-clouds/validation.md)。

### 点云鼠标操作修正（V1.14.1）

扫描页和区域规划页均支持左键/中键按住拖动旋转、滚轮缩放、双击复位；区域页在点云预览内拖动或滚动不会触发页面滚动。只有显示点云时才启用这些交互，二维相机图片不接受该操作；操作不改变原始/处理点云数据或流程确认。

Qt Creator 当前构建入口为 `build/stage3`，本次已同步构建；重新启动 `./build/stage3/sanding_ui` 即可使用，也可使用独立验证目录 `./build/pointcloud/sanding_ui`。

### 点云拖动性能（V1.14.2）

鼠标移动只累计最新视角；预览在独立单线程池中投影、绘图及编码，连续请求按刷新上限合并，不排队回放历史鼠标事件。预览默认 960×720；区域页随画布尺寸适配，拖动时宽高各取较细预览的 2/3，松手/取消后恢复较细预览。固定包围球拟合避免旋转时自动缩放抖动。原始/处理点云和导出数据不受显示采样影响。

`build/config/ui.yaml` 可配置：

| 参数 | 默认值 | 范围与作用 |
|---|---:|---|
| pointCloudPreviewFps | 30 | 5–60，连续重绘的启动频率上限，非保证帧率 |
| pointCloudPreviewMaxPoints | 500000 | 1000–1000000，静止显示缓存点数上限 |
| pointCloudDragMaxPoints | 50000 | 1000–静止上限，拖动显示点数上限 |

按 env > QSettings > YAML > 默认读取；环境变量分别为 `SANDING_POINT_CLOUD_PREVIEW_FPS`、`SANDING_POINT_CLOUD_PREVIEW_MAX_POINTS`、`SANDING_POINT_CLOUD_DRAG_MAX_POINTS`，QSettings 键为 `ui/` 加上述参数名。非法值安全回退；修改后重启。设备性能不足时可适当降低拖动点数或刷新上限。

首次载入/切换点云会在后台准备显示缓存；松手、复位、清空或切换二维相机图片会撤销旧任务的发布资格，旧帧不会覆盖最终视图。二维相机图片的采集通路保持原有行为。

优化前后数据及验证范围见 [V1.14.2 拖动性能验证记录](openspec/changes/archive/2026-11-06-optimize-point-cloud-drag-rendering/validation.md)。

### 点云滚轮缩放（V1.14.3）

在点云预览上向上/向下滚动滚轮即可放大/缩小，倍率有界（0.2–8.0，每档 1.15 倍），双击复位同时恢复默认方向与 1.0 倍。滚轮事件由预览的 MouseArea 接受，区域规划页不会因此翻页；二维相机图片不响应缩放。缩放只改变后台预览的投影倍率，复用现有限频、合并与拖动轻量预览机制，不改变实际点云、处理结果、导出数据或流程确认。`pointCloudPreviewStatistics()` 的 `zoom` 字段可用于诊断与回归。


## 区域规划六步点云流程（V1.15.1，2026-11-11）

本页按所提供的点云处理示意图组织，但入口采用用户指定的“区域规划”，工件扫描仍负责在线连接、采集和连续预览。进入区域页不会自动连接设备。

1. **降采样**：导入前选择“源单位 mm/m”，导入 PLY/PCD（选择单位只影响下一次导入）。确认来源坐标标识和源单位，内部继续使用项目统一的毫米。设置体素边长（`perception.voxel_mm`，mm），首步固定按体素内有限点的质心降采样，可单独运行并查看实际输入/输出点数、预览或导出。原始快照保持不变；即使扫描页通用列表移除或重排体素算子，区域规划仍先降采样。降采样后仍超过工作点数限制时明确失败，需增大体素。
2. **区域裁剪**：在降采样结果上裁剪。可输入 ROI 数值；也可点击“框选 ROI”按钮后拖出一次矩形，后台选择投影范围内的原始点，生成来源坐标系的三维轴对齐包围盒并回填六个边界。松开鼠标即退出框选，后续拖动自动恢复旋转；再次框选需重新点击按钮。单击、小框、取消或离开页面也会退出框选。框选包含投影范围内的前后点，不做遮挡剔除；旋转时包围盒可能含框选轮廓以外的点。
3. **滤波去噪**：配置统计滤波的 K 邻点/标准差倍数，以及半径去噪参数。高级算子只编辑半径去噪、最大连通区域等剩余滤波算子，统计去噪在这些算子后执行，可取消勾选；此步骤不重复体素化或裁剪。实际最近邻点距至多抽样 2048 点；统计去噪开启时在最终点集重新计算。
4. **工件定位**：输入已知夹具 `T_workpiece_source` 的 XYZ（mm）/ABC（度），旋转为 `Rz(A)Ry(B)Rx(C)`，再显式确认方向。它将来源坐标转换为工件坐标，不是自动匹配，不调用真实手眼 TF 或机器人运动。
5. **表面法向**：在工件坐标系用半径内最多 K 邻点的 PCA 估计法向，朝向 +Z 或 -Z；共线、孤立或近似各向同性邻域标记无效。箭头间隔、点径、视角和图层仅影响显示。
6. **质量检查**：定义工件坐标系 XY 平面矩形参考区域、Z、网格边长上限和容差。参考区域均分为等面积网格；有距离参考平面不超过容差的观测点即认为该格被覆盖。覆盖率为已覆盖格面积 / 总参考面积，与点数保留率不同，且不适用于任意 CAD 曲面。平面 RMS 使用 XY 参考范围内全部处理点；无参考面或无有效规则显示待检查。覆盖率、法向有效比例、至少一个有效法向和 RMS 必须通过才可确认。

默认质检阈值从 `build/config/device.yaml` 的 `inspection` 段读取，仅为离线初始规则，现场需整定。现有配方页加载的 JSON 可以包含：

```json
{"inspection":{"ruleId":"plane-v1","minCoverage":0.95,"minNormalRatio":0.9,"maxResidualMm":1.0,"toleranceMm":1.0}}
```

质量页可加载当前配方规则或恢复配置默认规则。缺项、非法规则、配方保存变更或删除撤销放行；参考几何和阈值都可在本次会话调整，结果保存其完整快照和版本。配方读取上限为 1 MiB。

“开始处理”支持仅本步骤或继续后续步骤；必须有有效上游结果。修改体素边长撤销全部六步结果；修改 ROI 保留降采样缓存；修改滤波保留降采样和裁剪缓存；仅修改质检规则会复用定位和法向缓存。取消立即撤销提交资格，后台完成后显示已取消；输入、ROI/滤波参数、任务或标定变化使依赖结果及交接失效。原始/处理/对比共用来源坐标和原始包围球；左/中键拖动旋转、Shift 拖动平移、滚轮缩放，等轴/俯视/正视与复位均可用。点击“框选 ROI”按钮后的下一次拖动用于选框，松开后恢复旋转；Shift 拖动平移规则保持不变。

确认得到不可变的离线规划输入（原始引用、结果、法向、缺失格采样、ROI、变换、规则、任务/输入/参数/标定/请求版本和时间）；规划端每次生成演示轨迹前再次核验。界面仍明确演示流程，`hardwareValidated=false`，不会生成真实机器人路径或自动运动。自动模板配准、任意 CAD 曲面覆盖、真实 ROS 发布、相机现场与机器人验收不在本次软件验证内。

构建和启动使用上面的 `build/pointcloud` 命令。修改文件、验证范围与限制见 [首步降采样修改与验证记录](openspec/changes/archive/2026-11-11-add-initial-point-cloud-downsampling/validation.md)。


### V1.15.1 更新（2026-11-11）
首步降采样已独立，六步顺序固定为降采样→裁剪→去噪→定位→法向→质检；既有扫描页通用预处理不受此固定顺序约束。本次修改和验证见 [OpenSpec 归档](openspec/changes/archive/2026-11-11-add-initial-point-cloud-downsampling/validation.md)。


### V1.15.2 ROI 单次框选（2026-11-12）
“框选 ROI”改为普通按钮。点击后以高亮/十字光标提示本次框选，鼠标释放即恢复普通拖动，不等待后台回填；无效框、取消、切页或输入不可用不残留框选模式。修改与验证见 [ROI 单次框选验证记录](openspec/changes/archive/2026-11-12-make-roi-selection-one-shot/validation.md)。


### 打磨面与打磨线选取（实施中，2026-12-16）

OpenSpec change `plan-grinding-surface-and-line-selection` 已完成 P0 基础与 P1.1–P1.9、P2.1–P2.6、P3.1–P3.7：可见表面/矩形/多边形/种子选面、连通面分离与增减选、禁磨区、目标对象化与撤销重做、平面面积估计、手动线控制点编辑与整段贴面校验、线宽/偏置/道数/所属面/法向侧别/方向及带宽沿表面校验；显式质量规则集（平面参考/曲面几何，无参考面不计算覆盖率）、目标局部质量、有界原子目标文件保存/恢复、非空有效目标批次确认与规划接收端复核；合模线/毛刺线自动候选（几何证据、独立搜索范围、分支拆分/缺口不架桥、候选审核与手动编辑衔接、异步取消/失效）。P2.7 标注样件误报/检出验收与 P0.1/P0.2 现场数据仍待实施。

详见 [功能提案](openspec/changes/plan-grinding-surface-and-line-selection/proposal.md)、[交互及技术设计](openspec/changes/plan-grinding-surface-and-line-selection/design.md)、[分阶段任务与验收](openspec/changes/plan-grinding-surface-and-line-selection/tasks.md)。主规格尚未合并，变更未归档；真实运动保持关闭。


## 第二轮离线集成与界面（V1.24–V1.34，2026-12-18）

- 新增 `planning_ui_support`（参数快照/来源核对、模型绑定与层级、碰撞场景审核/违规定位/授权差异/绕行对照、定时仿真控制台）与 `engineering_support`（工程档案/只读反馈/工具事务、力与主轴驱动会话、监督执行状态机、质量报告/返修、样本独立性与目标机性能/分级验收/发布范围）。
- 新增 `OfflineController`（`main.cpp` 注册为 QML `OfflineController`）统一协调上述离线能力；`SimulationPage` 增加离线预检/参数快照/六轴模型/碰撞场景/定时仿真标签，`RecordPage` 质量面板，`ExecutionPage` 监督执行面板，`SettingsPage` 工程适配/驱动会话/系统验收标签；所有新增 QML 已登记 `qml.qrc`。
- `WorkflowController` 区分正式规划与独立演示入口：无启用目标或仅恢复预览时阻断正式规划，演示须显式 `generateDemoTrajectory`，离线预检确认仅查看/保存，保存失败不标记完成，重试成功后记录模式/版本/摘要；离线结果禁止进入设备执行。
- 验证：`ctest` 16/16 通过（含 `tst_offline_pipeline`、`tst_planning_ui_support`、`tst_engineering_support` 与 `tst_workflow` 新增控制器/流程/三档布局回归），`openspec validate --all --strict` 33 项通过，`qmllint` 无语法错误；现场授权、真实设备、只读/非接触/接触/独立计量验收未执行，V1.24–V1.34 OpenSpec 变更保持活动，不合并主规格或归档，`hardwareValidated=false`。
