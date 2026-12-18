# 机械臂免示教打磨系统 — 任务清单

> 版本 V1.0　|　日期 2026-08-10

> 新功能通过 `AGENTS.md` 规定的 OpenSpec change 拆分 proposal、design、行为规格和任务；提出需求后直接按该结构继续开发，除非用户明确要求先确认或只写文档。RSI 开发项已拆在 [add-kuka-rsi-trajectory-control/tasks.md](openspec/changes/add-kuka-rsi-trajectory-control/tasks.md)，目前因用户要求先确认方案而保持待办。

## 1. 已完成

| 模块 | 内容 |
|------|------|
| 界面框架 | 8 页面 + 导航、顶部状态栏、中央顶部横向七步流程、底部安全栏 |
| 控制器骨架 | machine/execution/planning/perception/force/recipe/task/logger/safety 状态与信号 |
| 视觉闭环 | CameraController（RVC SDK：枚举、开关、曝光、采集、PLY、预览） |
| 相机后端抽象 | ICameraBackend + RVC/ALSON 双后端（方案B），camera.vendor 配置切换，点云统一 BackendPointCloud；ALSON 后端在 SDK 找到时启用 |
| CAD 可视化 | StepGeometry + Robot3DView（异步解析、QBuffer、二进制缓存） |
| 响应式 | Theme / UiMetrics 单例，1280×800 基准缩放 |
| 构建集成 | CMake + AUTOMOC/AUTORCC + RVC/OCCT/海康链接 + ROS launch/package |

## 2. 待办（按优先级）

### P0 安全性（须在真实运动前完成）
- [ ] 按 OpenSpec 分阶段完成 KUKA RSI 通信、连续关节轨迹、安全联锁、机器人端适配与验收（见 change tasks）
- [x] 通信中断进入安全状态；心跳超时处理（软件联锁与真实输入时效已完成；真实 EKI/RSI 心跳待通信层）
- [ ] 急停、安全门 PLC I/O 接入与互锁（SafetyController 软件接口与门禁已完成，PLC I/O 适配待现场）
- [ ] 力控安全：力值上限、异常进入安全态（软件输入、报警与执行停止已完成，真实力传感器待接入）

### P1 硬件闭环
- [ ] 相机目标硬件验证（网卡配置、现场数据、固件匹配）；ALSON SDK 部署到 /opt/Alson 并实测单位/坐标系
- [x] 点云预处理：在线/离线 PLY/PCD、ROI/体素/半径去噪/最大连通候选区域、统计、预览与导出（V1.14，软件验证）
- [ ] 工件 CAD 配准、真实位姿与机器人坐标变换、表面法线及现场区域识别验收
- [ ] 运动规划：工艺路径生成、碰撞检测、轨迹仿真
- [ ] 力传感器实时采样与力控算法
- [ ] 执行反馈：状态、进度、暂停恢复、安全退刀

### P2 数据与追溯
- [x] 配置贯通：machine/force/planning/UI 等控制器已从 `build/config/*.yaml` 读取（V1.9，`alarm.yaml` 待安全联锁变更）
- [ ] 任务持久化与完整报告生成（TaskManager）
- [ ] 工艺配方 CRUD 完善（RecipeManager）
- [ ] 报警分级与记录导出（Logger / AlarmBar）

### P3 打磨质量
- [x] 手眼标定与 TCP 数学计算流程（TCP 四点法、手眼 Tsai-Lenz AX=XB 已实现；真实位姿接入待做）
- [ ] 打磨参数（速度/力/压力/进给）与工艺匹配验证
- [ ] 质量追溯：扫描-工件-配方-轨迹-力值关联存档

## 3. 技术债 / 待清理

- [x] `README.md` 统计更新为 14 头/13 源/28 QML（2026-09-09）
- [x] 控制器内置硬编码默认值（如 machine `192.168.1.100`）需改为配置读取；camera 已接入 device.yaml（V1.9 完成，默认未配置时拒绝连接）
- [ ] `machine_controller.cpp` 存在重复浮点注释

## 4. 依赖关系

```text
P0 安全联锁 ──► 允许真实运动
P1 硬件闭环 ──► 支撑打磨执行
P0 + P1 ──► P2 数据追溯 / P3 打磨质量
```

## 5. 更新约定

- 每完成一项，将该项从待办移至「已完成」，并同步 `AGENTS.md` 变更记录；
- 新增需求按 P0~P3 分级，注明依赖与验收标准。

## 6. 2026-09-09 V1.2

- [x] 七步操作流程常驻右侧，基于控制器结果更新状态。
- [x] 刷新、回退、重新开始及忙碌时禁用；输入变化撤销后续结果。
- [x] 全局参数和实时监控移除，参数在设备标定页只读展示。
- [x] 明确演示预览/执行模式，结果 JSON 成功落盘才完成第七步。
- [x] Qt 5.15.15、独立构建目录、同源运行库和响应式缩放修复。
- [x] 自动验证步骤门槛、回退、输入失效、保存失败及三档分辨率的页面布局。
- [ ] 演示流程对接真实感知、碰撞预检、执行反馈和完整打磨报告（依赖 P0/P1）。

变更记录：2026-09-09，V1.2，上述界面流程及 Qt 升级。

## 7. 2026-09-09 V1.2.1

- [x] 定位旧 build 缓存仍指向系统 Qt 5.12，而独立 qt515 构建正常。
- [x] 补充 Qt 5.15.15 查找入口，配置时刷新组件缓存并同步 qmake。
- [x] 模拟旧 Kit 的 /usr 前缀、qmake、Core/Gui 缓存验证配置成功。

变更记录：2026-09-09，V1.2.1，Qt Creator 旧构建入口修复。

## 8. 2026-09-10 V1.4

- [x] 新增 `CalibrationController`：标定类型、步骤、样本数、误差、结果与状态属性。
- [x] TCP 四点法最小二乘球面拟合反算 TCP，误差由样本残差计算（真实数学）。
- [x] 手眼 Tsai-Lenz `AX=XB` 求解器，反算基座→相机，残差由齐次变换偏差计算（真实数学）。
- [x] `MachineController` 增加法兰位姿反馈 `flangePose`、`$TOOL` 接口 `applyToolFrame` 与 `$LOAD` 接口 `applyToolLoad`。
- [x] `addSample()` 读取法兰位姿，标定板位姿经 `setTargetPose()` 配对；无真实反馈时合成演示。
- [x] 手眼支持眼在手上/眼在手外（`mounting`），对话框可切换并显示机器人位姿。
- [x] 新增 `CalibrationDialog`：步骤、机器人位姿、采集数据集合、误差与采集/撤销/计算/保存/应用/重置。
- [x] TCP 显示接触点（球心）与各样本到接触点距离；可设置工具负载（质量/质心）并随 `$LOAD` 应用。
- [x] 两类标定支持手动输入完整 6 自由度位姿添加样本，样本集合显示完整 6 自由度；手眼可读取当前法兰位姿。
- [x] 手眼样本门槛 10–15（`device.yaml` `calibration.hand_eye` 的 min/max/threshold）。
- [x] 结果经 `QSaveFile` 原子写为本地 JSON；误差超阈值禁止应用。
- [x] 补充 TCP/手眼流程与求解器恢复测试；修复 `FilePickerDialog` 的 `parentFolder` 属性调用。
- [ ] 真实 EKI/RSI 位姿回传与 `$TOOL` 下发；手眼结果发布为 TF；相机标定板检测接入。

变更记录：2026-09-10，V1.4，设备标定 TCP/手眼真实数学与对话框。
V1.4.1：修复标定对话框首次打开时步骤面板塌缩/内容溢出，新增布局回归检查。

## 9. 2026-09-10 V1.5

- [x] `CameraController.vendor` 改为可写：切换时断开当前相机、加载对应厂商配置段并重建后端。
- [x] 新增 `availableVendors()` / `vendorName()`，仅列出当前编译包含的后端（rvc，ALSON 可选）。
- [x] 设备标定页新增相机品牌选择（切换前二次确认），显示当前品牌与连接状态。
- [x] 品牌选择经 QSettings 持久化，启动时优先于 device.yaml。
- [x] 新增 `cameraVendorSelection` 测试：不支持品牌被拒绝并保持当前品牌。
- [ ] 各品牌相机在目标硬件上的连接与采集验证（依赖现场设备）。

变更记录：2026-09-10，V1.5，相机品牌运行时切换。

## 10. 2026-09-28 V1.6 优先问题修复

- [x] TCP 完整位姿约束、带列主元 QR 求解及尖端 RMS，退化/不一致样本回归。
- [x] synthetic/manual/feedback 来源区分；hardwareValidated 恒 false。
- [x] 增删重置样本清除旧结果、接触点和 applied，有限值与手眼样本上限检查。
- [x] 相机单任务门闩、后台断开/释放、延后品牌切换、旧结果丢弃与参数快照。
- [x] ExecutionController 独立安全/预检门禁、ESTOP 保持、显式演示输入与非演示模式禁止。
- [x] RVC 整毫秒曝光、设备范围检查、2D/3D CaptureOptions 与错误传播。
- [x] 当前项目独立构建、离线回归及三档布局检查；测试配置与操作员 QSettings 隔离。
- [ ] RVC X1/X2 实机曝光、增益与单曝光模式验证；ALSON SDK 可用环境构建与设备验证。
- [ ] PLC/机器人/力传感器真实反馈、超时策略、alarm.yaml 完整报警定义接线与现场安全验收。

变更记录：2026-09-28，V1.6，修复六项优先问题；未启用真实运动、未调整工艺限值。

## 11. 2026-10-23 V1.9 配置集中化与基线整理

- [x] 提交 V1.8 当前开发基线，新增 `.gitignore`：忽略构建产物、本地 IDE 与 ALSON SDK 二进制，保留 `build/config`。
- [x] 新增 `ConfigLoader`/`ConfigDocument`：统一配置查找、YAML 读取、env > QSettings > YAML > 默认优先级。
- [x] `MachineController` 读取 `robot` 段（IP/端口/协议/心跳）；未配置时拒绝连接，不伪造在线状态。
- [x] `ForceController` 读取 `force_sensor` 段（地址、端口、目标力/最大力）并校验范围。
- [x] `PlanningController` 读取 `sanding`/`force_sensor`/`spindle` 段；执行页主轴转速改为配置值。
- [x] `UiMetricsProvider` 读取 `ui.yaml`；点云预览点大小接入配置。
- [x] 配方名/任务 ID 白名单校验，阻止路径穿越；数值范围校验失败保留原有效值或安全默认。
- [x] 新增配置优先级、非法值回退、UI 参数与名称白名单回归；`ctest` 全绿。
- [x] 核对并勾选 `enforce-calibration-sample-integrity` 与 `fix-camera-backend-lifecycle` 中已实现项。
- [ ] `alarm.yaml` 实际加载与安全输入接线（转入 `activate-safety-interlock`）。
- [ ] 真实 EKI/力传感器通信与现场验证（不在本次范围）。

## 12. 2026-10-23 V1.10 安全联锁接通

- [x] `SafetyController` 提供门/急停/示教/通信/力值独立输入接口与变更信号。
- [x] 通信中断、力值超限自动产生 `alarm.yaml` 配置报警；恢复后仍需显式复位。
- [x] 启动加载 `alarm.yaml` 分级定义；未知报警按 SEVERE，非法定义跳过并报错。
- [x] 报警确认仅标记已读，报警保持活动；条件恢复后 `resetAlarms()` 才清除。
- [x] `safetyLevel` 按最高活动报警等级计算；`safetyLevelLabel` 与 `safetyBlockReason` 暴露给 QML。
- [x] 工作流 `requireStep` 覆盖预检/执行/保存，阻断时显示具体安全原因。
- [x] 500ms 监视真实输入时效；超过 `safety.input_timeout_ms` 撤销真实运动许可。
- [x] 执行层主动急停通知安全控制器并锁存；安全联锁导致的停止不回写急停输入。
- [x] 新增安全配置/等级、输入原因、急停锁存、真实输入过期四项回归；`ctest` 全绿。
- [ ] PLC 安全 I/O、真实 EKI/RSI 心跳与现场安全验收（不在本次软件范围）。

## 13. 2026-10-23 V1.11 EKI 离线核心

- [x] 新增 `eki_protocol`：长度前缀帧、受限度 XML、命令/反馈字段与数值校验。
- [x] 新增 `eki_session`：固定工作线程 socket/定时器、握手、反馈超时、操作 ID 与确认。
- [x] 新增 `eki_simulator`：loopback 反馈、重复 ID 去重、接受/运行/完成/停止与迟到确认注入。
- [x] `MachineController` 接通 EKI：连接/反馈/使能/禁用/复位以机器人反馈为准，真实控制默认关闭。
- [x] 新增 `tests/tst_eki.cpp`（12 项）与 `tst_workflow` 门面集成回归；`ctest` 3/3 通过。
- [ ] 双协议运动所有权、按钮步进、工具读回事务、真实停止/终点映射。
- [ ] RSI 法兰来源与标定配对、页面生命周期停止、现场只读联调与授权试验。

## 14. 2026-10-23 V1.12 赛博工业暗黑风视觉体系

- [x] `ThemeProvider` 新增背景层级、语义发光色（含 15%/45% 派生）、文字层级、间距与控件高度令牌；旧属性保留映射。
- [x] `ui.yaml` 新增 `fontFamilyMono`；`UiMetricsProvider` 做安装字体回退，主程序设置应用默认字体。
- [x] 卡片、指标卡、按钮、参数输入降为最多两层实线结构；移除光晕实线框。
- [x] 全部 QML 裸 HEX 替换为 `Theme` 令牌；间距归一为 4/8/12/16/24/32。
- [x] 顶栏 48、底栏 56、面板标题 36、标准控件 32、主控 36；三档分辨率布局回归通过。
- [x] 动态数值使用等宽字体与固定宽度；`ForceChart` 刷新由 `curveRefreshHz` 驱动。
- [x] 新增 `themeTokensAndContrast`、`qmlUsesDesignTokens` 与标准高度断言；`ctest` 3/3 通过。
- [ ] 基线截图未在改造前留存；4.4 既有 QML `toFixed` 未迁移到 C++ 格式化属性。

## 15. 2026-10-26 V1.13 工业控制台界面优化

- [x] 七步流程从右侧栏迁移到中央顶部横向步骤条，保留刷新、回退、重置和原工作流门禁。
- [x] 首页改为 3D 工作区、四设备 2×2 遥测矩阵、任务工艺与演示力控看板。
- [x] 设备卡只绑定已有控制器指标，底部安全栏移除无数据来源的网络/存储/PLC 状态。
- [x] 参考原型更新深蓝工业色板，顶栏 56、底栏 32；完整风格规范写入 `design.md` 第 9.2 节。
- [x] 首页与标定页多视口 STEP 后台加载串行进入 OCC，修复并发解析退出崩溃。
- [x] 完成全量 CTest、qmllint 与三档截图验收；归档 `optimize-hmi-control-console-layout`。

## V1.14 结构光点云处理验收（2026-11-05）

- [x] 在线相机和离线 PLY/PCD 共用毫米点云处理，离线不初始化 SDK。
- [x] 有界异步 ROI、体素、半径去噪、连通区域与实际统计；最新帧/取消/参数变化不发布旧结果。
- [x] 深色参数面板、原始/处理预览、PLY/PCD 导出；区域就绪不等于 CAD 配准或真实运动许可。
- [x] 独立 build/pointcloud 构建、CTest 4/4（77 项 QtTest 结果，0 跳过）、qmllint、Xvfb 三档布局与开关状态可见性验证。
- [x] 主规格合并及变更归档：`openspec/specs/structured-light-processing/spec.md`、`openspec/changes/archive/2026-11-05-process-structured-light-point-clouds/validation.md`。

现场真实相机单位/坐标、滤波参数、背景干扰与工件效果仍需独立验收，未执行真实设备操作。

## V1.14.1 点云鼠标旋转修复（2026-11-06）

- [x] 复现旧实现左键拖动不更新图像；两页修复为左/中键拖动与双击复位，区域滚动不抢占拖动。
- [x] 真实鼠标事件覆盖两页、原始/处理结果与三档尺寸，验证图像变化/复位、悬停、二维图片禁用和快照/流程不变。
- [x] 独立 pointcloud 完整构建与 CTest 4/4，Xvfb 鼠标/布局测试、qmllint、OpenSpec 和 diff 检查通过；Qt Creator 的 stage3 程序同步重建。
- [x] 主规格已合并，变更归档至 `openspec/changes/archive/2026-11-06-fix-point-cloud-mouse-rotation/`。未操作真实设备。

## V1.14.2 点云拖动性能（2026-11-06）

- [x] 复现 60 万点、60 次旋转逐帧同步重绘：主线程约 9.1 秒；记录优化前日志。
- [x] 专用单线程后台缓存/投影/像素写入/编码，最新请求合并并限频；拖动轻量、松手细节恢复，显示采样不改变实际数据。
- [x] 旧帧/复位/替换/二维图片/清空/析构与配置回归，实际数据摘要及源释放验证通过。
- [x] pointcloud 完整构建、stage3 程序同步构建、CTest 4/4（79 项结果、0 跳过）、qmllint、三档真实鼠标与图像就绪/截图检查通过。
- [x] 主规格已合并，归档 `openspec/changes/archive/2026-11-06-optimize-point-cloud-drag-rendering/`，性能与验证边界详见 validation.md。

## V1.14.3 点云滚轮缩放（2026-11-06）

- [x] CameraController 新增有界倍率、统计字段与预览投影倍率；复位/离线加载恢复 1.0 倍，非法增量与饱和不提交重绘。
- [x] 两页 MouseArea 接受滚轮并阻止区域页翻页，统一操作提示；二维相机图片不缩放。
- [x] C++ 缩放/限幅/复位/数据摘要回归，真实 QWheelEvent 验证两页、原始/处理点云、滚动位置、流程确认与二维图片禁用。
- [x] 独立构建目录完整构建、CTest 4/4、qmllint 与三档页面回归通过；主规格合并并归档变更。未操作真实设备，真实运动仍关闭。


## V1.15 区域规划五步处理（2026-11-11）

- [x] 建立 OpenSpec `complete-region-point-cloud-workflow`，按用户指定在区域规划实施。
- [x] 五步真实离线计算：ROI、统计去噪、已知夹具变换、PCA 法向、平面参考面积网格/残差/法向门禁。
- [x] 配方质检规则、来源确认、阶段缓存、取消/迟到结果拒绝、输入/参数/任务/标定失效。
- [x] 不可变规划输入、接收端复核；扫描页旧预处理成功不能直接确认区域。
- [x] 五步布局、共享坐标原始/处理/对比、图层、点径/箭头间隔、平移/视角和后台 ROI 框选。
- [x] 本次构建、完整 CTest 4/4、三档布局和截图及 OpenSpec 主规格合并归档；验证记录见 `openspec/changes/archive/2026-11-11-complete-region-point-cloud-workflow/validation.md`。

现场相机、已知夹具测量精度、非平面参考、自动模板匹配及真实机器人执行另行验收，未包含在软件完成项内。


## V1.15.1 首步降采样（2026-11-11）

- [x] 六步区域流程，固定首步质心降采样，工作点上限在降采样后验证。
- [x] 首步参数/输入输出统计与预览；后续不重复体素化；ROI/滤波保留有效上游缓存。
- [x] 质检、配方、标定、预览与交接索引同步，原有未提交修改保留。
- [x] 完整构建/CTest 4/4、三档布局（含体素输入框完整可见）、Qt Creator 构建；规格已合入主规格并归档 `2026-11-11-add-initial-point-cloud-downsampling`。


## V1.15.2 ROI 单次框选（2026-11-12）

- [x] 普通框选按钮，释放时恢复拖动；取消、切页与输入不可用清除模式。
- [x] 三档真实鼠标、无效框/取消/后台失败/重复拖动回归、完整构建和 CTest 4/4。
- [x] 文档、主规格合并与 OpenSpec 归档：`2026-11-12-make-roi-selection-one-shot`。


## 打磨面/线选取（2026-11-12，实施中）

- [x] 静态核对现有基础，建立选面、手动线、自动合模线/毛刺线的 OpenSpec 提案、设计、规格增量和验收计划。
- [x] P0 软件基础：目标契约/校验/序列化、点云摘要与工件坐标变换、有界空间索引、预览深度/ID 缓冲、后台可见前层拾取与旧帧拒绝；`tst_grinding_target` 与 `pointCloudVisiblePick` 通过，`ctest` 5/5。
- [ ] P0 现场基线：代表样件、人工标注、正负样本与验收阈值；目标机内存/交互延迟测量。
- [x] P1.1 工具状态与入口：互斥浏览/ROI/矩形选面/手动选线、处理图层门禁、可见矩形选点、线点草稿与完成/撤销/取消；三档布局与 QML 鼠标回归通过。
- [x] P1.2 选面与连通面：矩形/多边形可见前层选点、多边形顶点叠加与闭合、连通面拆分/小面提示/截断；三档 QML 与纯计算回归通过。
- [x] P1.3 种子与组合：有界种子扩展（边界/折边/禁磨/上限分类）、替换/添加/减去/禁磨区、三维排除盒与 QML 入口；纯计算、控制器与三档 QML 回归通过。
- [x] P1.4 目标对象化：面/线草稿提交为独立目标，列表选择/命名/启停/排序/复制/删除/清空与撤销/重做；目标绑定几何上下文，输入/标定变化标记待更新；三档 QML 目标标签回归通过。
- [x] P1.5–P1.7 面积/边界、手动线编辑与贴面校验：平面网格面积与孔洞保持、曲面待计算；控制点插/移/删/反向/开闭合；整段支持/法向/禁磨区/间隙校验，跨孔分类失败。
- [x] P1.8–P1.9 线工艺属性与带宽校验：线宽/偏置/道数/所属面/法向侧别/方向，异步带宽沿表面校验（所属面掩码、禁磨区、容差、有界可取消）；必填线宽缺失或带宽未通过仅保持草稿；纯计算/控制器/三档布局回归通过。
- [ ] P2：合模线和毛刺线自动候选、分支处理、人工修正与独立样件验收。
- [ ] P3：显式质量规则、真实保存恢复、确认交接与完整软件验证。

详细单次会话任务见 [OpenSpec tasks](openspec/changes/plan-grinding-surface-and-line-selection/tasks.md)。P1 和 P2 均必须完成；选面/选线页面、自动识别、质量规则与批次交接尚未实现，未实现任务不勾选、不合入主规格、不归档。


## V1.15.3 OpenSpec 归档整理（2026-11-12）

- [x] 核对 8 个未归档 change 的任务勾选、代码实现与主规格同步状态，区分软件完成项与现场/测试遗留项。
- [x] 主规格合并：点云算子流水线、相机后端生命周期、区域规划三段式布局、赛博工业视觉体系；新增 `ui-design-system` 与 `ui-layout-grid` 两个能力规格。
- [x] `openspec validate --specs` 11/11 通过。
- [x] 归档至 `openspec/changes/archive/2026-11-12-add-point-cloud-operator-pipeline`、`2026-11-12-fix-camera-backend-lifecycle`、`2026-11-12-redesign-region-planning-console`、`2026-11-12-ui-cyber-industrial-theme`。
- [x] 保留未完成项：相机后端工厂失败专项测试、真实点云现场验收、视觉基线截图与代码审查记录。
- [ ] 仍待开发或现场验证：`enforce-calibration-sample-integrity`、`separate-calibration-and-add-dual-protocol-robot-control`、`add-kuka-rsi-trajectory-control`、`plan-grinding-surface-and-line-selection`。
- [x] 未修改运行时代码、未操作真实设备。


## V1.15.10 区域规划布局（2026-11-13）

- [x] 点云显示改为左侧正方形自适应视图，按可用宽高取最小边长，预览/鼠标/叠加层同步。
- [x] 右侧改为“步骤/算子/操作/目标”四标签；工具、组合、显示开关、缩放与线编辑集中到“操作”，参数/目标在右侧滚动查看。
- [x] 三档分辨率、ROI/选面/选线/目标/参数鼠标回归通过；未修改处理算法或设备行为。


## V1.15.11 标定样本真实性（2026-12-14）

- [x] `addSample` 仅接受 `MachineController` 有效法兰反馈；读取失败发出 `NO_REAL_POSE` 并拒绝采样，移除静默合成回退。
- [x] 新增显式 `addDemoSample` 演示入口，样本来源 `synthetic`、`real=false`，受手眼最大样本数约束；标定对话框新增“演示样本”按钮。
- [x] `setTargetPose`/`clearTargetPose` 发出状态信号，新增只读 `targetPoseAvailable`；重复清除不重复发信号。
- [x] TCP 结果标注 `orientationAvailable=false`/`orientationNote`，新增 `tcpOrientationNote`，对话框与机械臂标定标签显示姿态不可用。
- [x] 新增 `calibrationSampleSourceAndLimits` 回归，`calibrationTcpFlow` 增加姿态断言；离线采集用例改用显式演示入口。
- [x] 规格增量合入 `openspec/specs/hand-eye-calibration`、`tcp-calibration`，change 归档至 `2026-12-14-enforce-calibration-sample-integrity`。
- [ ] 真实 EKI/RSI 法兰位姿回传、相机标定板检测与 `$TOOL`/`$LOAD` 下发仍待现场接线。


## V1.15.12 打磨线工艺属性与带宽（2026-12-14）

- [x] 目标数据契约新增线宽/偏置/道数/所属面/法向侧别/方向与带宽结论字段及一致性校验、序列化。
- [x] 新增 `validateLineBand` 纯计算：按局部法向与切向构造表面内带宽，检查容差内支持、所属面点集与禁磨区，采样有界可取消。
- [x] 控制器新增线属性设置接口与撤销事务；线宽/侧别/所属面变化使旧带宽结论失效；带宽异步执行并丢弃迟到结果。
- [x] 必填线宽缺失或带宽未通过时线目标保持草稿，通过后进入就绪（仍需批次确认）；删除所属面解除绑定。
- [x] QML 目标页新增线工艺属性编辑器与带宽校验入口；`ui.yaml` 新增线宽范围/必填与带宽容差/采样数配置。
- [x] 新增 `lineBandValidationChecksWholeWidth`、属性序列化/方向变换断言、控制器带宽流程与三档布局回归；`ctest` 5/5（112 通过、2 跳过）。
- [ ] P2 自动合模线/毛刺线（依赖 P0.1/P0.2 人工标注样件）与 P3 质量/保存/交接仍待实施。


## V1.15.13 打磨目标质量规则、确认批次与文件恢复（2026-12-16）

- [x] 显式质量规则集 `plane_reference`/`surface_geometry` 与 `requireCoverage`；无参考面不计算覆盖率，要求覆盖阻断放行，未知规则拒绝；设备配置与配方可配，缺省保持平面参考语义。
- [x] 目标局部质量按当前规则评估；规则与数据/标定/任务版本变化撤销确认；仅几何一致的目标可从待更新转草稿重评。
- [x] 非空有效启用目标批次不可变确认（离线、`hardwareValidated=false`）；任一启用目标无效阻断整批；规划接收端与轨迹入口复核当前批次。
- [x] 目标编辑/撤销/重做不恢复确认；流程控制器在目标/批次变化时撤销区域与后续演示确认。
- [x] 有界原子目标文件保存/恢复（默认 8 MiB 上限，拒绝已确认对象，恢复不确认，不匹配待更新，失败不破坏当前目标）。
- [x] QML 目标页新增校验/确认批次/保存/恢复入口与状态；仿真页与文档明确面线几何不冒充 TCP 路径。
- [x] 新增规则纯计算、文件 IO、控制器确认流程与三档 QML 回归；`ctest` 5/5（115 通过、2 跳过），`qmllint` 与 OpenSpec 校验通过。
- [ ] P2 自动合模线/毛刺线、P0 标注验收数据与全量验收后的主规格合并/归档；无启用目标时保留既有演示区域确认路径（严格非空门禁待全量验收收口）。


## V1.15.14 自动合模线/毛刺线候选 P2.1–P2.6（2026-12-16）

- [x] 独立搜索范围（来源坐标 AABB 或复用选面点集，不改写预处理 ROI）与合模线/毛刺线类型；缺失/非法依据明确失败；参数进入 `ui.yaml`。
- [x] 合模线局部 PCA 脊线证据、毛刺线邻域基线重拟合突出高度证据；输出证据强度、支持点数、几何排序分与 `feature-line-v1`，纯平面无候选不生成示例线。
- [x] 有界邻接追踪、分支拆分并标记、缺口不跨接；接受候选进入线草稿自动整段贴面校验，可手动编辑并保留 `source=auto`/`candidateId`。
- [x] 候选审核状态（接受/排除/截取）；异步识别、不定进度、取消与范围/类型/数据/标定失效，迟到结果不发布。
- [x] 新增纯计算、控制器与三档布局回归；`ctest` 5/5（119 通过、2 跳过），`qmllint` 与 OpenSpec 校验通过。
- [ ] P2.7 独立标注样件检出/误报/距离/连续性/修正量/耗时验收（阻塞：P0.1/P0.2 现场标注数据与工艺容差未登记）；真实正常锐边/夹具负样本误报未测量。


## V1.15.15 双协议安全所有权与短期许可（2026-12-17）

- [x] `SafetyController` 真实输入时效与许可期限改单调时钟；新增 `safety.permit_max_ms` 上限与 `renewRealMotionPermit`（同绑定且输入新鲜才可续期）。
- [x] 新增唯一运动所有权（冲突拒绝不排队、停止优先），RSI 准备/启动检查并在结束/故障/断开/复位/退出释放，EKI `STEP`/`SET_TOOL` 同受许可与所有权门禁。
- [x] RSI 控制器短期许可半周期续期、监听许可/输入变化跨进程 `revoke`；运行进程新增 `permit_renew`/`revoke`，IPC 断开运行中请求停止且不宣称已停止；复位后必须重新准备与新许可。
- [x] EKI 许可撤销/输入失效自动发送 `STOP` 并等待操作终态确认；会话断开/故障撤销许可与所有权；`RsiSimulator` 重启清理停止标记。
- [x] 新增 `runtimePermitRenewRevokeAndDisconnect`、`rsiControllerOwnershipPermitAndRevocation`、`machineEkiMotionOwnershipAndPermitGate` 与许可门禁扩展回归；`ctest` 5/5（122 通过、2 跳过）。
- [ ] 停止永不确认注入与看门狗端到端测试、窗口失焦/页面离开停止 QML 接线、EKI 工具/负载读回事务与现场授权验收仍待实施。


## V1.15.16 RSI 停止确认与生命周期停止（2026-12-17）

- [x] 运行进程新增仅模拟器可用的停止确认注入命令；验证最后目标/停止请求未获机器人确认时保持 PendingStop、超时锁 STOP_UNCONFIRMED 且不报告完成，手动确认后才报告完成。
- [x] `RsiTrajectoryController::notifyControlContextLost` 统一失焦/离开：撤销真实许可、跨进程请求停止、设置未确认状态说明；运行中未确认停止前不显示已停止。
- [x] QML 生命周期接线：`App.qml` 窗口失焦与导航离开调用停止方法，运行未确认时阻止离开并显示状态提示；`CalibrationPage.qml` 控制标签离开同样阻止并显示错误状态。
- [x] 新增 `runtimeStopConfirmTimeoutAndManualConfirm` 与控制器失焦停止回归；`ctest` 5/5（123 通过、2 跳过），QML 令牌/三档布局与 `qmllint` 通过。
- [ ] 真实窗口管理器失焦/机器人端看门狗与现场验收、EKI 工具/负载读回事务（6.5）与阶段 6 控件接线仍待实施。


## V1.15.17 手动单轴步进与能力驱动控制（2026-12-17）

- [x] `robot.manual_control` 步进参数（步长/时长/最大速度/最大加速度）进入 device.yaml 与 RSI/EKI 配置加载校验。
- [x] RSI `stepJoint`：新鲜实际关节反馈起点、两点短轨迹 Validator 校验、软限位/速度拒绝、异步 load→prepare→start、`STEP_BUSY` 不排队、完成结果标记与所有权/许可释放。
- [x] EKI `requestEkiStep`/`requestEkiStop`/`ekiMotionBusy` 与能力矩阵门禁：未声明 step/enable/disable/reset 或已有挂起命令时拒绝且不发命令；停止优先幂等。
- [x] QML 控制页：EKI 连接/断开与能力展示、停止（RSI/EKI）、请求使能/禁用/EKI 复位按能力绑定、A1–A6 ± 按当前通道与许可使能。
- [x] 新增 `rsiControllerAxisStepBoundsAndDoubleClick`、`machineEkiCapabilityAndStepDispatch` 回归；`ctest` 5/5（125 通过、2 跳过），qmllint/OpenSpec 校验通过。
- [ ] 真实机器人反馈/EKI 机器人端执行契约、工具/负载读回事务（6.5）、真实法兰来源与配对（6.4）、结果/验收状态（6.6）与现场验收仍待实施。


## V1.15.18 EKI 工具/负载事务与读回（2026-12-17）

- [x] EKI 反馈 `<Tool>` 读回契约（位姿/质量/质心/版本）与范围/重复/缺字段校验；模拟器 SET_TOOL 完成后应用参数并递增工具版本，支持读回覆盖与关闭自动应用。
- [x] `MachineController.requestToolTransaction` 单事务提交 SET_TOOL，需真实许可/唯一所有权/`tool` 能力/无挂起；仅 COMPLETED 且读回一致时更新工具/负载/版本（VERIFIED）。
- [x] 拒绝/超时/读回不符/断连/命令拒绝转工具 `UNKNOWN`（保留旧值不冒充生效），阻止新写入与 RSI/EKI 运动准备；`acknowledgeToolReadback` 仅用有效读回显式恢复。
- [x] `CalibrationController::apply` 在 EKI 已同步时走工具事务，未接受报错；离线未连接保持演示骨架；QML 显示工具事务/版本/未知告警。
- [x] 新增 `protocolToolReadbackValidation`、`machineEkiToolTransactionReadbackAndUnknownLock` 回归；`ctest` 5/5（127 通过、2 跳过），qmllint/OpenSpec 校验通过。
- [ ] 真实 EKI 机器人端工具槽位与读回契约、6.4 真实法兰配对、6.6 结果/验收状态分离与现场验收仍待实施。


## V1.15.19 标定真实法兰来源、手眼配对与结果状态分离（2026-12-17）

- [x] `MachineController` 法兰位姿追溯来源/会话/单调年龄（`flangePose` 附带 `source/sessionId/ageMs`、`flangeAgeMs/flangeFresh`）；EKI 反馈标记 `eki` 来源与会话号，RSI 关节反馈不写法兰。
- [x] `CalibrationController::addSample` 拒绝关节/合成/手动/演示/模拟来源及过期法兰（`calibration.hand_eye.flange_max_age_ms`）；真实样本记录设备/会话/工具版本/坐标版本/采集时间/法兰年龄。
- [x] 手眼配对校验目标时间戳与 `calibration.hand_eye.pair_max_skew_ms`，校验会话内设备来源、工具版本、相机来源与坐标版本一致（`setTargetPoseMeta` 可设置目标元数据）；手动/演示样本明确来源。
- [x] 结果状态分离：`saved/deviceConfirmed/resultSource/resultStatus` 与导出 JSON 分离计算/保存/局部应用/设备确认/现场验收/来源，`fieldAccepted` 与 `hardwareValidated` 恒 false；EKI 设备确认要求工具事务 VERIFIED 且工具/负载一致；QML 显示分离状态。
- [x] 新增 `calibrationTraceabilityPairingAndStatus` 与 EKI 工具版本一致性/设备确认回归；`ctest` 5/5（128 通过、2 跳过），qmllint/OpenSpec 校验通过。
- [ ] 真实设备来源配对、现场验收独立记录流程与现场验收仍待实施。


## V1.16 打磨工艺路径生成（roadmap V1.16，2026-12-17）

- [x] 新增纯离线 `grinding_path_planner` 契约与算法：路径段/计划校验与序列化、批次逐项复核、工具参数字段定位与配方引用、面边界外轮廓/内孔/凹边/孤岛与缺口报告、指定方向/起点往复扫描与允许域换向、名义道距与边缘残余、开/闭线弧长重采样、线偏置多道/越界/退化自交拒绝、全段禁磨与工具足迹违规区间、四类段与过渡参数阻断、曲面贴合偏差/稀疏带/法向突变不跨空补线、局部正交姿态与退化定位、去重覆盖率/弧长覆盖与未知工时、有界原子保存/同源恢复校验、锁定顺序转场优化。
- [x] `PlanningController` 接入异步离线路径规划、请求号/取消丢弃过期结果、目标/参数/输入变化与切流撤销下游确认、路径工具/扫描方向/起点接口、保存/恢复仅离线预览、顺序优化采纳重验、分色叠加预览（`CameraController::setPointCloudColoredOverlay`）；`WorkflowController` 按路径可交接状态推进并阻止恢复预览确认。
- [x] QML 目标页离线路径面板（生成/取消、保存/恢复、顺序优化/采纳、状态/指标/问题/建议/边界说明）；轨迹仿真页未定时显示 `--`；配置 `build/config/device.yaml` 新增 `sanding.effective_width_mm/edge_margin_mm/path_passes/path_*`。
- [x] 测试：新增 `tst_grinding_path` 17 项与 `tst_workflow::grindingPathPlanningControllerFlow`；`ctest` 6/6（146 通过、2 跳过）；`qmllint`、`openspec validate --all --strict` 通过。
- [x] 文档同步并合并主规格 `openspec/specs/grinding-process-path/spec.md`、归档 change。
- [ ] 后续阶段：V1.17 工件定位/工具姿态、V1.18 KR210 连续运动学、V1.19 碰撞避障、V1.20 定时预检、V1.21–V1.23 现场相关与非接触/接触验收（roadmap 独立 change）。


## V1.17 工件定位与工具姿态（roadmap V1.17，2026-12-17）

- [x] 新增 `grinding_tool_poses` 纯离线模块：`RigidPose` 方向/单位/正交校验、双安装坐标链正反变换与独立基准点误差、标定来源（手眼/法兰/相机/夹具/TCP）缺失与时间失配/四点法缺姿态不零旋转补齐、工具几何倾角/偏置/磨损版本补偿与反算接触点误差/姿态跳变段号、控制柜角显式约定往返实际旋转误差/奇异边界/四元数连续、工件移动残差/基座版本监测与历史复用拒绝。
- [x] `PlanningController` 接入异步工具位姿生成：路径摘要/工件定位/基座版本绑定、请求号+取消丢弃旧结果、路径/标定/定位变化撤销结果、工件定位监测与残差越限/基座版本变化要求重新定位；`WorkflowController` 接收 `workpiecePoseInvalidated` 撤销步骤 3+ 下游确认；`build/config/device.yaml` 新增 `sanding.tool_pose_*` 与 `workpiece_max_residual_mm`。
- [x] 测试：新增 `tst_grinding_tool_poses` 7 项与 `tst_workflow::grindingPathPlanningControllerFlow` V1.17 段（残差/基座版本失效、工具位姿生成与复用、标定变化、计算中丢弃旧结果）；`ctest` 7/7（153 通过、2 跳过），`qmllint` 通过。
- [x] 文档同步并合并主规格 `openspec/specs/grinding-tool-poses/spec.md`、归档 change。
- [ ] 后续阶段：V1.18 KR210 连续运动学、V1.19 碰撞避障、V1.20 轨迹定时三维预检、V1.21–V1.23 现场相关/力控主轴执行/质检追溯；自动多视角与通用 CAD 配准保持独立后续议题。


## V1.18 KR210 连续运动学（roadmap V1.18，2026-12-17）

- [x] 新增 `kr210_kinematics` 纯离线模块：冻结设备模型档案校验（型号/外部轴/DH/限位/阈值缺项阻断）、有界原子档案读写/摘要、模拟档案仅离线验证、各连杆/法兰/工具正解与独立参考位置/旋转残差分别报告及放行判定、几何雅可比多组逆解（轴序/构型/软硬限位/奇异翻腕/回代误差）、连续路径按起始构型与步长跨段筛选并保留候选、不可达/越限/奇异/腕部跳变/不连续首个异常索引定位且无截断成功路径、模型/起始关节/工具/路径摘要绑定与交接重算依赖拒绝。
- [x] `PlanningController` 接入运动学档案/起始构型/异步关节路径/取消与失效/交接检查，工具位姿与依赖变化撤销旧结果；`tst_workflow::grindingPathPlanningControllerFlow` V1.18 段覆盖控制器流程与旧快照拒绝。
- [x] 测试：新增 `tst_kr210_kinematics` 7 项与控制器回归；`ctest` 8/8（160 通过、2 跳过），`qmllint` 与 `openspec validate --all --strict` 通过。
- [x] 文档同步并合并主规格 `openspec/specs/kr210-joint-path/spec.md`、归档 change。
- [ ] 后续阶段：V1.19 碰撞检测与避障、V1.20 轨迹定时与三维预检、V1.21–V1.23 现场相关/力控主轴执行/质检追溯；真实 KR210 档案冻结与现场验收待后续。


## V1.19 碰撞检测与空行程避障（roadmap V1.19，2026-12-17）

- [x] 新增 `grinding_collision_check` 纯离线模块：版本化场景/机器人几何/网格合法性校验与缺项列举、未知空间不通过；保守细分插值全段碰撞与自碰最小间距证据（对象对/段号/违规区间）；授权工具接触仅指定工艺接触容差内通过，主轴外壳/越界/非接触异常干涉阻断；非接触空行程绕行点搜索保持接触轨迹并重验连续性/正解回代/全段碰撞；环境摘要变化、取消、预算耗尽、无解均失败且禁止直连端点回退。
- [x] 测试：新增 `tst_grinding_collision` 7 项；`ctest` 9/9（167 通过、2 跳过），`qmllint` 既有界面检查通过。
- [x] 文档同步并合并主规格 `openspec/specs/grinding-collision-check/spec.md`、归档 change。
- [ ] 未决：控制器/流程/界面接入、真实场景网格与安全距离现场冻结、V1.20 轨迹定时与三维预检、V1.21–V1.23 现场相关/力控主轴执行/质检追溯；保持 `hardwareValidated=false`。


## V1.20–V1.23 轨迹定时/非接触验收/力控主轴执行/质检追溯（roadmap V1.20–V1.23，2026-12-17）

- [x] V1.20 `timed_grinding_preview`：时间轴周期量化与工艺速度偏差/总工时、离散+插补中间量+全段碰撞预检（轴/时间/约束/对象对）、只读定时播放器同时间戳与摘要稳定、预检报告摘要差异失效与演示不可用于实机、预览请求门控取消/迟到隔离；`tst_timed_preview` 7 项。
- [x] V1.21 `kuka_noncontact_qualification`：联调资料冻结缺项、只读反馈偏差/过期/无运动、互斥与停止时序/未确认锁定/重连不续跑/竞争拒绝、周期性能阈值、现场试验授权/主轴关闭/专用无接触预检门禁、非接触结论签署且不批准接触加工；`tst_kuka_qualification` 7 项。
- [x] V1.22 `grinding_execution_loop`：六维力补偿/失效非零力、力控包络失触/超力/补偿越界停止锁定、主轴反馈门禁、真实许可故障复位不自动启动、反馈匹配推进、中断恢复不自动续跑、独立接触验收；`tst_grinding_execution_loop` 9 项。
- [x] V1.23 `grinding_inspection_trace`：复扫失配拒绝、偏差图正负方向/超差/未知不计合格、能力区分、生产证据原子保存/重开/摘要、返修建议关联草稿不自动执行；`tst_grinding_inspection_trace` 6 项。
- [x] 全部新增模块回归；`ctest` 13/13（196 通过、2 跳过），`qmllint` 与 `openspec validate --all --strict` 通过；主规格均合并并归档；四阶段均为纯离线模块，未接入控制器/界面或真实设备，保持 `hardwareValidated=false`。
- [ ] 后续现场事项：真实设备档案/联调资料冻结与授权、只读/停止/性能压力试验、真实力传感器/主轴/机器人执行接入、独立计量样件验收、现场签署与授权验收（独立执行，不以软件测试替代）。


## V1.24–V1.34 第二轮离线集成与界面（roadmap V1.24–V1.34，2026-12-18）

- [x] V1.24 离线规划数据链：修复确认批次任务号绑定与定时预检崩溃；离线联合预检、取消/失效、工作流模式隔离与离线结果保存/失败重试；`SimulationPage` 离线入口；`tst_offline_pipeline` 与控制器/布局回归。A01–A08 固定独立样件与现场证据保持待办，未归档。
- [x] V1.25 参数快照/来源核对/文件上限与字段校验/原子应用差异与报告撤销/恢复不带确认许可；`planning_ui_support`、`OfflineController` 与参数面板。
- [x] V1.26 模型绑定校验/同帧关节法兰 TCP/关节层级校核/迟到模型隔离；模型面板。
- [x] V1.27 碰撞场景缺项审核/违规对象段号区间最小间距定位/接触授权差异/绕行对照与采纳；碰撞面板。
- [x] V1.28 定时仿真同时间轴播放/阶段分色/未知工时/问题定位/报告差异撤销/关闭清空；定时仿真面板。
- [x] V1.29 七步工作流：无启用目标或仅恢复预览阻断正式规划，演示显式选择；离线预检仅查看/保存，保存失败不标完成；忙碌/任务切换回归。
- [x] V1.30 工程档案缺项/模拟拒绝、只读反馈差异零运动、工具事务未知锁定/显式恢复；工程适配面板。现场部署/只读联调待授权。
- [x] V1.31 力/主轴回放会话：六维力残差/重复补偿/过期标定/伪连接/旧会话/断开不自动重启，主轴设定实测分离/未达过期报警阻断；驱动会话面板。
- [x] V1.32 监督执行：启动门禁/反馈推进/异常停止锁定不自动重发/原子中断快照/恢复需核对重检新授权；监督执行面板。
- [x] V1.33 质量报告：复扫匹配/偏差图例未知区单列/历史查询重开/损坏报错/返修草稿；质量面板。
- [x] V1.34 验收矩阵：样本独立性/目标机性能逐项阈值/分级验收/发布范围失效复验清单；验收面板。
- [x] 构建与回归：`cmake --build build/qt515-verify -j4`、`ctest` 16/16、`openspec validate --all --strict` 33 项通过，三档 QML 布局/令牌扫描与 `qmllint` 通过。
- [ ] 真实设备授权、现场只读/非接触/接触/独立计量验收与 V1.24–V1.34 主规格合并/归档（未获授权且证据不足，保持待办）。
