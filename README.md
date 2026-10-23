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
│   ├── src/                        # C++ 源文件 (26个)
│   │   ├── main.cpp                # 入口，注册控制器和单例
│   │   ├── config_loader.cpp       # 配置查找、YAML 读取与优先级解析
│   │   ├── eki_*.cpp               # EKI 协议、会话与离线模拟器
│   │   └── *_controller.cpp        # 各控制器实现
│   ├── qml.qrc                     # Qt 资源文件
│   └── qml/                        # QML 界面文件
│   ├── App.qml                     # 主窗口，响应式布局
│   ├── components/                 # 可复用组件 (16个)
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
│ 顶部状态栏：任务、设备、用户、时间                            │
├───────────────┬───────────────────────────────┬───────────────┤
│               │                               │               │
│ 左侧导航栏    │ 中央业务工作区                │ 右侧流程区    │
│ (8个页面)     │ 点云/轨迹/机器人/曲线         │ 步骤与回退    │
│               │                               │               │
├───────────────┴───────────────────────────────┴───────────────┤
│ 底部报警栏：报警代码、处理建议、系统状态                      │
└───────────────────────────────────────────────────────────────┘
```

## 设计特性

- **响应式布局**：1280×800 设计基准，支持 1024px ~ 1920px+ 多断点适配
- **统一缩放**：`UiMetrics.uiScale` 控制全局字体、图标、间距缩放
- **深色工业风格**：深色背景 + 高对比度文字 + 绿/黄/红状态色
- **8 页面导航**：首页总览 → 设备标定 → 工件扫描 → 区域规划 → 轨迹仿真 → 打磨执行 → 记录维护 → 系统设置
- **安全联锁**：安全门、急停、示教、通信、力值超限参与门禁；报警从 `alarm.yaml` 分级加载，确认只标记已读，条件恢复后显式复位；底部报警栏显示具体阻断原因
- **权限分级**：操作员 / 工艺工程师 / 系统管理员三级权限

## 视觉体系（V1.12）

采用赛博工业暗黑风：深海蓝黑基底、背景明度分层、荧光色仅用于激活态/核心读数/边角高光。
所有颜色、间距、控件高度与字体通过 `Theme` / `UiMetrics` 令牌引用，QML 不写裸 HEX。

| 令牌 | 色值 | 用途 |
|------|------|------|
| `bgCanvas` | `#050A10` | 窗口/视口底层 |
| `bgCardTop` / `bgCardBottom` | `#0E1A2B` / `#08111C` | 卡片渐变 |
| `bgSlot` | `#060D16` | 数值槽、输入框、日志 |
| `bgHudOverlay` | `#B30A1624` | 悬浮工具栏（70%） |
| `primaryCyan` | `#00E5FF` | 选中、主操作、指令读数 |
| `successGreen` | `#00FF9D` | 正常、就绪、实际值 |
| `warningAmber` | `#FFB020` | 预警、待机、未标定 |
| `dangerRed` | `#FF4D4F` | 急停、限位、错误 |
| `borderMuted` | `#162C46` | 静默边框、分割线 |
| `textTitle` / `textBody` / `textLabel` / `textUnit` | `#E6F4FF` / `#C4D9ED` / `#7A99B8` / `#4B6B8A` | 文字层级 |

- 间距仅使用 `4/8/12/16/24/32`；控件高度：顶栏 48、底栏 56、面板标题 36、标准控件 32、主控 36。
- 卡片与按钮最多两层实线结构，层级优先由背景明度差表达。
- 数值使用等宽字体与固定宽度容器；`ui.yaml` 可配置 `fontFamily` 与 `fontFamilyMono`，缺失时回退系统字体。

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

- C++ 头文件: 30 个
- C++ 源文件: 29 个（含独立 `sanding_rsi_runtime` 运行进程）
- QML 文件: 31 个
- 配置文件: 3 个（`ui.yaml` / `device.yaml` / `alarm.yaml`）
- 测试: `tests/tst_workflow.cpp`（流程、标定、配置、安全与界面集成）、`tests/tst_rsi.cpp`（RSI 离线核心与 loopback）、`tests/tst_eki.cpp`（EKI 协议/会话/模拟器）

## 版本

V1.0 — 2026-08-04 — 初始版本，完整界面框架和 C++ 控制层骨架

## 七步操作流程（V1.2）

右侧始终显示步骤 1–7：首页不再重复显示横向步骤条，原全局参数及实时监控已移除。
点击已完成或当前步骤可定位对应页面，浏览页面不会改变完成状态。

1. 设备检查：读取安全状态及相机/点云准备情况。成功加载 PLY 也可进入离线演示；不会伪造设备连接。
2. 工件扫描：采集或加载有效点云后自动完成。连续预览停止后再继续后续步骤。
3. 区域确认：在区域规划页点击“确认区域”，读取现有感知控制器结果。
4. 轨迹生成：生成成功后更新状态，进入仿真页。
5. 仿真预检：查看轨迹统计并确认“演示预览”；当前没有真实碰撞检测。
6. 打磨执行：确认后开始界面演示，支持暂停/继续、停止及手动结束演示。停止和退刀不表示完成。
7. 保存结果：在记录维护页保存 JSON；仅文件实际写入成功才完成，文件明确记录 `mode=demo`、`hardwareValidated=false`。

“刷新状态”重新检查现有状态，不重新采集，不恢复已撤销的确认。
“回退一步”撤销目标步及后续结果；“重新开始”二次确认后重置本轮流程，保留已保存文件。
采集/处理/执行中（含暂停）禁用回退和重新开始。新点云、工艺参数改变或任务切换会使相关后续结果失效。

参数入口：**设备标定 → 参数面板**。沿用只读展示，五项参数绑定当前控制器值；本次不修改速度或力值限制。
目前仅点云采集/加载是真实数据路径，区域处理、规划、预检和执行为演示，不能作为真实打磨验收结果。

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
