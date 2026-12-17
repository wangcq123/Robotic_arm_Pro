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
├── include/sanding_ui/       # C++ 头文件（32 个）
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
│   ├── point_cloud_processing.h   # 点云纯计算、配置与 PLY/PCD IO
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
│   ├── src/                  # C++ 源文件（34 个，含独立 RSI 运行进程与可选 ALSON 后端）
│   ├── qml/                  # QML 界面
│   │   ├── App.qml               # 主窗口，响应式布局
│   │   ├── components/           # 可复用组件（24 个）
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

本节只保留开发必须遵守的约定和能力边界；算法、接口及历史实现细节查阅 `design.md`、`sanding_ui/代码说明.md` 和对应 OpenSpec 文档。

- **控制器与线程**：控制器在 `main.cpp` 注册到 QML；Theme/UiMetrics 使用单例，StepGeometry 注册为 QML 类型。耗时任务后台执行，结果经 QFutureWatcher 回主线程；取消或版本变化后不得提交旧结果。
- **Qt 与三维视图**：统一 Qt 5.15.15，使用独立构建目录和 OpenGL 3.2 Core/basic 渲染循环；保留 Qt3D 上下文与场景图，OpenCASCADE 加载串行执行，避免页面切换冻结或并发访问。
- **相机**：通过 ICameraBackend 接入 RVC/可选 ALSON，品牌由配置或设备标定页选择。连接、采集、文件操作和后端销毁串行异步执行；切换品牌丢弃旧结果。点云统一为毫米 XYZ，离线文件处理不初始化 SDK。
- **配置与视觉**：ConfigLoader 按环境变量 > QSettings > YAML > 默认值解析并校验；配置位于 `build/config/`。界面使用 Theme/UiMetrics，禁止裸 HEX；间距、控件尺寸和字体遵循 `design.md` 第 9.2 节，演示指标须明确标识。
- **安全与通信**：SafetyController 统一联锁，输入未知/过期或异常时撤销许可，恢复后须显式复位；未知报警按严重级处理，确认报警不等于解除。真实输入时效与短期许可使用单调时钟（`safety.permit_max_ms`），续期须同绑定且输入新鲜；RSI/EKI 运动与工具写入共用唯一所有权（冲突拒绝不排队，停止优先）。RSI/EKI 已有离线核心，真实控制默认关闭；命令接受与最后目标发送均不等于完成，跨进程 `revoke`/许可撤销/失焦/离开/断开会请求停止并等待机器人停止确认，未确认前阻止离开且不显示已停止，故障/断开不自动重发或续跑；复位后须重新准备与新许可。手动单轴步进参数位于 `robot.manual_control`；RSI/EKI 步进均单次只接受一个有限操作、不连发不排队，EKI 使能与步进按机器人能力矩阵门禁。EKI 工具/负载写入为单事务：机器人确认且读回一致才生效，拒绝/超时/读回不符/断连锁工具未知并禁止运动准备，需显式读回恢复。现场适配仍待验收。
- **工作流与标定**：七步流程由 WorkflowController 协调，刷新不重复动作，回退撤销后续确认，忙碌时禁止回退/重置；保存成功以实际落盘为准。TCP/手眼会话独立，设备变化使依赖标定失效；切换标定标签不触发设备操作，参数面板保持只读。采集只接受真实新鲜法兰反馈（拒绝关节/演示/手动来源与过期反馈），读取失败必须报错，演示数据只能经显式入口添加；手眼配对校验相机/法兰时间差及会话内设备/工具/坐标版本一致性，手动样本明示来源；TCP 四点法结果显式标注姿态不可用。结果状态分离计算/保存/局部应用/设备确认/现场验收与来源，`hardwareValidated`/`fieldAccepted` 恒为 false，EKI 设备确认需工具事务 VERIFIED 且一致，现场验收以独立记录表达。
- **工艺路径（V1.16）**：`grinding_path_planner` 纯离线输出工件局部接触路径与进退刀/转场，消费已确认面/线批次，逐项阻断未确认/演示/未审核候选/失效批次；工具/过渡参数、面边界、往复扫描、线偏置多道、全段禁磨与工具足迹、曲面贴合/稀疏带/法向、局部正交姿态、真实指标与覆盖均有回归；未定时 `timeKnown=false` 不显示固定工时；结果仅 `workpiece` 毫米且 `hardwareValidated=false`，不含基座姿态/关节可达性/碰撞避障/真实下发。`PlanningController` 后台规划按请求号丢弃旧结果，目标/参数/输入变化撤销结果与下游确认；保存/恢复需同源批次摘要且仅恢复离线预览；颜色叠加与路径摘要分离；配置在 `sanding.path_*`/`effective_width_mm`/`edge_margin_mm`/`path_passes`。
- **工件定位与工具姿态（V1.17）**：`grinding_tool_poses` 以 `fromFrame→toFrame`/mm/正交旋转显式变换做双安装坐标链正反/基准点校验、标定来源缺失/时间失配/四点法缺姿态复核（禁止零旋转补齐）、工具倾角/偏置/磨损补偿与反算接触点及姿态跳变段号、显式约定控制柜角往返实际旋转误差/奇异拒绝、工件残差/基座版本监测；`PlanningController` 异步工具位姿绑定路径摘要与工件定位，路径/标定/定位变化撤销结果，`WorkflowController` 撤销步骤 3+ 下游确认；结果仅离线 `hardwareValidated=false`，不含多视角/CAD 配准/机器人下发。
- **点云与交互**：复用 BackendPointCloud 和有界纯计算，不引入 PCL。预览后台限频并只保留最新请求，显示抽样及旋转/平移/缩放不改变实际点云；二维图片不启用点云交互。ROI 为一次性按钮，释放、取消、切页或输入不可用后恢复拖动。
- **区域确认**：顺序固定为降采样→裁剪→去噪→定位→法向→质检，下游复用有效缓存。确认使用 canConfirmPlanning/confirmPlanningInput 及不可变版本输入，规划接收端再次核验；输入、参数、任务或标定变化撤销依赖确认。配方规则缺失不得放行，平面质检不代表任意曲面覆盖或自动 CAD 配准。
- **打磨目标进度**：P0 基础、P1.1–P1.9 与 P3.1–P3.7 已实施：互斥选面/选线工具、可见矩形/多边形/种子选面、连通面分离、增减选、禁磨区、目标对象化/列表编辑/撤销重做、平面网格面积与边界估计、手动线控制点编辑及整段贴面校验、线宽/方向/所属面/法向侧别/偏置/道数与带宽沿表面校验；显式质量规则集 `plane_reference`/`surface_geometry`（无参考面不计算覆盖率，要求覆盖时阻断）；目标局部质量按规则评估；非空有效目标批次不可变确认与规划接收端复核；有界原子目标文件保存/恢复（不保存或恢复确认与运动许可）。禁磨线与带宽结论绑定线宽，必填缺失或带宽未通过只保留草稿；任何目标编辑或规则变化撤销确认，撤销/重做不恢复确认。自动合模线/毛刺线候选（P2.1–P2.6）已实施：`detectFeatureLines` 局部几何证据（PCA 脊线 / 邻域基线突出高度）、独立搜索范围（AABB/复用选面，不改写 ROI）、有界追踪/分支拆分/缺口不架桥，控制器异步识别/取消/失效与候选审核（接受转线草稿保留自动来源/排除/截取/手动编辑衔接）。P2.7 独立标注样件验收、P0 标注验收数据与全量验收后的主规格合并/归档仍待实施，详见活动 change `plan-grinding-surface-and-line-selection`。
- **实现与验收边界**：相机、STEP、标定数学和点云处理已有实际实现；真实工艺轨迹、力控及执行闭环仍待接入。演示预检/轨迹/执行不代表真实运动验收，结果保持 `hardwareValidated=false`，不得绕过第 6 节要求。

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
| 2026-10-26 | V1.13 | 参考 HTML 优化为高密度工业控制台：横向七步向导、首页 3D/四设备矩阵、任务工艺/演示曲线看板与安全底栏；顶栏 56/底栏 32；完整风格规范并入 design.md；多视口 STEP 加载串行进入 OCC |
| 2026-11-05 | V1.14 | 实现在线/离线结构光点云异步预处理、独立 PLY/PCD 读写、单位转换、ROI/体素/半径去噪/最大连通区域、真实统计、预览与导出；候选区域不代表配准，真实运动仍关闭 |
| 2026-11-06 | V1.14.1 | 修复扫描/区域页点云鼠标旋转：支持左键或中键拖动、双击复位，防止滚动容器抢占；补充真实鼠标事件、二维图片禁用及三档回归 |
| 2026-11-06 | V1.14.2 | 优化点云拖动：独立单线程后台预览、最新请求合并与限频、拖动轻量/松手细节恢复、显示缓存和直接像素写入；增加大点云性能及旧帧/清空/销毁回归 |
| 2026-11-06 | V1.14.3 | 点云预览新增滚轮缩放：有界倍率、双击复位同时恢复倍率，区域页滚轮不翻页、二维图片不缩放；补充 C++ 与真实滚轮事件回归 |
| 2026-11-09 | V1.14.4 | 修复相机销毁后 PerceptionController 仍访问相机的悬空指针；邻域检查预算改为去噪/聚类/间距统计各阶段独立计算，默认 `max_neighbor_checks` 提高到 3×10⁸，结果暴露 `neighborChecks`；补充预算与相机销毁回归 |
| 2026-11-09 | V1.14.5 | 点云处理拆解为 ROI 裁剪、体素降采样、半径去噪、最大连通区域四个可排序算子，流水线按列表执行并校验不重复；区域页新增算子目录按钮与流水线卡片（上移/下移/移除/参数），`roiEnabled`/`largestCluster` 兼容保留；新增 `PointCloudParamField` 组件；对应 OpenSpec change `add-point-cloud-operator-pipeline` |
| 2026-11-11 | V1.14.6 | 区域规划页改为三段式控制台：左栏数据管理与显示控制、中央自适应点云视图（含原始/处理/确认与浮动缩放复位）、右栏“概览/处理”标签（数据概览、处理阶段、算子流水线与规划输出）；新增 `PanelSectionHeader`、`ProcessingStatBar`、`PointCloudOperatorEditor` 组件，`PointCloudProcessingPanel` 支持隐藏工具栏；布局回归覆盖三档分辨率与标签切换；对应 OpenSpec change `redesign-region-planning-console` |
| 2026-11-11 | V1.15 | 区域规划新增五步点云处理、统计去噪、已知夹具变换、PCA 法向、平面参考质量及配方规则；版本化不可变规划交接与失效门禁，共享坐标对比/平移/视角/ROI 框选；真实运动仍关闭，对应 `complete-region-point-cloud-workflow` |
| 2026-11-11 | V1.15.1 | 区域规划新增独立首步体素降采样，六步执行顺序及阶段缓存/参数失效同步；滤波不重复体素化，高级算子按页面区分固定步骤；新增顺序/限额/缓存和六步布局回归 |
| 2026-11-12 | V1.15.2 | ROI 框选改为一次性按钮，松开/取消后自动恢复拖动；切页/输入变化撤销模式，补充三档真实鼠标交互回归 |
| 2026-11-12 | V1.15.3 | OpenSpec 归档整理：点云算子流水线、相机后端生命周期、区域规划三段式布局、赛博工业视觉规格增量合入主规格（新增 `ui-design-system`/`ui-layout-grid` 能力），四个 change 移入 archive；未改运行时代码，现场验收与专项测试遗留项保留 |
| 2026-11-12 | V1.15.4 | 打磨面/线选取 P0 基础：新增目标数据契约（上下文/面/线/候选/确认批次）、点云摘要与坐标变换、有界空间索引；预览增加显示点序号映射与深度/ID 拾取缓冲，后台可见前层拾取并拒绝旧帧；新增 `tst_grinding_target` 与 `pointCloudVisiblePick` 回归，`ctest` 5/5；并用外部 135.8 万有效点样件验证加载/预处理/索引/拾取（`SANDING_SAMPLE_PCD` 可选，入库不含原始数据）；选面/选线 UI、自动识别、质量规则与交接仍待实施 |
| 2026-11-12 | V1.15.5 | 打磨面/线 P1.1：`PlanningController` 统一互斥的浏览/ROI/矩形选面/手动选线状态与可用性，原始图层禁用面/线；`CameraController` 新增可见矩形选点（深度/ID 缓冲、前层、帧版本、索引上限）；区域页新增工具行、提示、完成/撤销/取消，按实际绘制矩形归一化坐标；新增 `planningSelectionToolState` 与三档 QML 工具/矩形回归，`ctest` 5/5；目标对象化、多边形/种子扩展与线贴面待续 |
| 2026-11-12 | V1.15.6 | 打磨面/线 P1.2：新增可见多边形选点、QML 顶点叠加与闭合/撤销；`splitFaceComponents` 用有界索引把选点拆分为连通面（真实点序号、包围盒、小面标记、截断/预算/取消），绑定选择帧点云并异步执行；新增连通面配置项与纯计算/QML 回归，`ctest` 5/5；目标对象化、孔洞/禁磨区与面积待续 |
| 2026-11-12 | V1.15.7 | 打磨面/线 P1.3：新增有界种子扩展（半径、PCA 法向、边界比例、禁磨区、点数/预算停止并分类报告）；支持替换/添加/减去/禁磨区组合与三维排除盒；QML 增加种子入口、组合方式和禁磨区计数/清除；新增纯计算与控制器/QML 回归，`ctest` 5/5；目标对象化、面积与线贴面待续 |
| 2026-11-12 | V1.15.8 | 打磨面/线 P1.4：选面/线草稿对象化为目标，新增多目标列表、选择、重命名、启停、排序、复制、删除、清空与有界撤销/重做；目标绑定几何上下文/点云摘要，点云/参数/标定变化标记待更新；右栏新增“打磨目标”标签；新增控制器与三档 QML 回归，`ctest` 5/5；面积、线贴面与批次交接待续 |
| 2026-11-12 | V1.15.9 | 打磨面/线 P1.5–P1.7：平面拟合+占据网格面积/边界估计（孔洞不填充、曲面显示待计算）；手动线控制点选择/插点/移点/删除/反向/开闭合，编辑使旧校验失效；`fitSurfaceLine` 弦长采样投影检查支持/法向/禁磨区/间隙，跨孔与异常分类失败；新增纯计算/控制器/QML 回归，`ctest` 5/5；线宽/方向/所属面与批次交接待续 |
| 2026-11-13 | V1.15.10 | 区域规划页布局调整：点云显示改为左侧正方形自适应视图，六步导航保留顶部；右侧改为“步骤/算子/操作/目标”四标签，工具、组合、显示开关、线编辑集中到“操作”标签，参数/目标在右侧滚动查看；三档分辨率与鼠标回归通过，未改处理算法 |
| 2026-11-12 | 规划记录（P0 基础已实施） | 完成打磨面、手动打磨线及自动合模线/毛刺线功能规划；两种线方式均为必做。OpenSpec `plan-grinding-surface-and-line-selection` 保持活动，P0 契约/拾取/索引已实施，P0.1/P0.2 现场样件、P1–P3 待办；未合并主规格、未归档 |
| 2026-11-12 | 文档维护 | 简化第 8 节关键实现要点，保留核心约定、能力状态与安全边界，详细实现改为文档索引；未改运行时代码 |
| 2026-12-14 | V1.15.11 | 校正标定样本真实性：`addSample` 仅接受真实法兰反馈、失败发出 `NO_REAL_POSE`，新增显式 `addDemoSample` 演示入口；样本上限硬约束；TCP 结果新增 `orientationAvailable/orientationNote` 并显式显示姿态不可用；`setTargetPose`/`clearTargetPose` 发状态信号；新增 `calibrationSampleSourceAndLimits` 回归；`enforce-calibration-sample-integrity` 完成并归档 |
| 2026-12-14 | V1.15.12 | 打磨线 P1.8/P1.9：目标新增线宽/偏置/道数/所属面/法向侧别/方向属性与 `validateLineBand` 带宽沿表面校验（所属面掩码、禁磨区、容差、有界可取消）；控制器异步校验并按线宽/侧别/采样数丢弃迟到结果；必填线宽缺失或带宽未通过仅保持草稿；QML 目标页新增线工艺编辑器；新增纯计算、控制器与三档布局回归，`ctest` 5/5 |
| 2026-12-16 | V1.15.13 | 打磨目标 P3.1–P3.7：新增显式质量规则集 `plane_reference`/`surface_geometry`（无参考面不计算覆盖率，要求覆盖阻断放行，设备配置/配方可配）；按规则评估目标局部质量；任何目标编辑/规则变化撤销确认，撤销/重做不恢复，仅规则变化且几何一致可显式重评；有界原子目标文件保存/恢复（拒绝已确认对象，恢复不确认）；非空有效启用目标批次不可变确认与规划接收端/轨迹入口复核；新增纯计算、文件 IO、控制器与接收端回归，`ctest` 5/5（115 通过、2 跳过） |
| 2026-12-16 | V1.15.14 | 自动合模线/毛刺线 P2.1–P2.6：`FeatureLineRequest/FeatureLineResult` 与 `detectFeatureLines` 实现独立搜索范围（来源 AABB/复用选面，不改写 ROI）、局部 PCA 脊线/邻域基线突出高度几何证据、有界邻接追踪、分支拆分与缺口不架桥、几何排序分与 `feature-line-v1`；控制器异步识别/取消/失效与候选审核（接受转线草稿保留 `auto`/`candidateId`、排除、截取、手动编辑衔接）；`ui.yaml` 新增识别参数；新增纯计算、控制器与布局回归，`ctest` 5/5（119 通过、2 跳过） |
| 2026-12-17 | V1.15.15 | 双协议安全所有权与短期许可：SafetyController 单调时效、`safety.permit_max_ms`、续期绑定与唯一运动所有权；RSI 控制器短期许可续期、跨进程 `revoke`、IPC 断开运行进程请求停止、复位后重新准备；运行进程 `permit_renew`/`revoke`；EKI `STEP`/`SET_TOOL` 真实许可与所有权门禁、撤销自动 `STOP` 等待确认；`RsiSimulator` 重启清理停止标记；新增 RSI/EKI/控制器回归，`ctest` 5/5（122 通过、2 跳过） |
| 2026-12-17 | V1.15.16 | RSI/EKI 停止确认与生命周期停止：运行进程模拟器停止确认注入（`sim_set_auto_stop_confirm`/`sim_confirm_stop`）验证最后目标未确认超时锁 `STOP_UNCONFIRMED`、确认后才完成；`RsiTrajectoryController::notifyControlContextLost` 统一失焦/离开撤销与跨进程停止请求；`App.qml` 窗口失焦/导航离开与控制标签切换阻止未确认离开并显示状态；新增停止确认超时与手动确认回归，`ctest` 5/5（123 通过、2 跳过） |
| 2026-12-17 | V1.15.17 | 手动单轴步进与能力驱动控制：`robot.manual_control` 参数；RSI `stepJoint` 从新鲜反馈构造/校验短轨迹、`STEP_BUSY` 双击拒绝、完成标记与所有权释放；EKI `requestEkiStep`/`requestEkiStop`/`ekiMotionBusy` 及能力矩阵门禁使能/禁用/复位；QML EKI 连接/能力、停止、使能/禁用/EKI 复位与 A1–A6 ± 通道路由；新增 RSI/EKI 步进与能力回归，`ctest` 5/5（125 通过、2 跳过） |
| 2026-12-17 | V1.15.18 | EKI 工具/负载事务与读回：反馈 `<Tool>` 契约与模拟器读回；`requestToolTransaction` 仅确认+读回一致后更新工具/版本；拒绝/超时/读回不符/断连锁 UNKNOWN 并阻止 EKI/RSI 运动准备与重复写入，显式读回恢复；标定应用在 EKI 连接时走事务；新增协议与事务回归，`ctest` 5/5（127 通过、2 跳过） |
| 2026-12-17 | V1.15.19 | 标定真实法兰来源/手眼配对与结果状态分离：法兰来源/会话/年龄追溯与过期拒绝，真实样本记录设备/工具/坐标版本/时间，手眼时间/设备/工具/坐标版本不匹配拒绝，手动/演示来源明示；`resultStatus`/导出分离计算/保存/局部应用/设备确认/现场验收/来源且 `hardwareValidated=false` 恒定，EKI 确认需事务 VERIFIED 且一致；QML 显示分离状态；新增回归，`ctest` 5/5（128 通过、2 跳过） |
| 2026-12-17 | V1.16 | 打磨工艺路径生成（roadmap V1.16）：新增 `grinding_path_planner` 纯离线模块（路径契约、批次复核、工具参数定位、面边界凹边/孔洞/孤岛、往复扫描与指定起点/方向、弧长重采样、线偏置多道/越界自交拒绝、全段禁磨+工具足迹、四类段/过渡参数、曲面贴合/法向/稀疏带、局部正交姿态、去重指标/覆盖、有界保存恢复、锁定顺序优化）；`PlanningController` 异步路径/过期结果丢弃/仅预览恢复/彩色叠加/顺序优化；QML 路径面板与未定工时显示未知；`build/config/device.yaml` 新增路径配置；`tst_grinding_path` 17 项与控制器回归，`ctest` 6/6（146 通过、2 跳过），qmllint/OpenSpec 通过；规格已合并主规格并归档，不含基座姿态/关节/避障/真实下发 |
| 2026-12-17 | V1.17 | 工件定位与工具姿态（roadmap V1.17）：新增 `grinding_tool_poses` 纯离线模块（`RigidPose` 方向/单位/正交校验、双安装坐标链正反变换与基准点误差、标定来源缺失/时间失配/四点法缺姿态不零旋转补齐、工具几何倾角/偏置/磨损补偿与反算接触点及姿态跳变段号、显式约定控制柜姿态往返实际旋转误差与奇异边界/连续四元数、工件移动残差/基座版本监测与历史复用拒绝）；`PlanningController` 异步工具位姿/同源置信/过期结果丢弃/工件定位与标定失效；Workflow 撤销下游确认；新增 `tst_grinding_tool_poses` 7 项与控制器回归，`ctest` 7/7（153 通过、2 跳过）；主规格合并并归档；不含多视角/CAD 配准/真实下发，`hardwareValidated=false` |

> 更新约定：新增/修改代码后，在本表追加一行，记录日期、版本与改动要点。

## 11. 相关文档

- `openspec/changes/plan-grinding-surface-and-line-selection/`：打磨面/线功能规划，手动与自动均需要；P0 基础已实施，其余待办

- `README.md`：项目与编译说明
- `openspec/config.yaml` 与 `openspec/changes/`：功能提案、设计、行为规格和开发任务；RSI 方案见 `openspec/changes/add-kuka-rsi-trajectory-control/`
- `proposal.md`：项目提案（背景、目标、范围、里程碑、验收）
- `design.md`：系统设计（三层架构、数据流、线程、配置、安全）
- `tasks.md`：任务清单（已完成/待办/技术债）
- `sanding_ui/代码说明.md`：代码级模块与实现说明
- `机械臂免示教打磨软件操作界面设计说明书_V1.0.md`：UI 设计说明书
