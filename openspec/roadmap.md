# 免示教打磨开发计划 V1.16–V1.34

2026-12-17 · 规划基线 V1.15.19 · V1.16–V1.23 全部阶段已实施、主规格合并并归档（离线软件/记录/门禁验证；现场授权、真实设备接入与现场验收未执行，`hardwareValidated=false`）。版本表示建议顺序，未承诺工期。

## 第二轮集成计划 V1.24–V1.34

2026-12-18 · 本轮仅编写规划文档。版本是建议顺序，不表示已发布。V1.24 已有未完成的工作区草稿，端到端验收未通过。其余阶段按目标描述，已有局部工作不代表阶段完成。

|版本与提案|交付物|集成依赖|验收入口|
|---|---|---|---|
|[V1.24 离线规划数据链](changes/integrate-offline-grinding-pipeline/proposal.md)|从已确认批次到同源预检报告|V1.16–V1.20|[任务](changes/integrate-offline-grinding-pipeline/tasks.md) · [规格](changes/integrate-offline-grinding-pipeline/specs/offline-grinding-pipeline/spec.md)|
|[V1.25 工艺规划参数与操作界面](changes/configure-grinding-planning-ui/proposal.md)|版本化参数快照|V1.24|[任务](changes/configure-grinding-planning-ui/tasks.md) · [规格](changes/configure-grinding-planning-ui/specs/planning-parameter-panel/spec.md)|
|[V1.26 KR210 六轴三维运动模型](changes/animate-kr210-joint-model/proposal.md)|同时间戳的连杆及工具场景|V1.24|[任务](changes/animate-kr210-joint-model/tasks.md) · [规格](changes/animate-kr210-joint-model/specs/kr210-model-view/spec.md)|
|[V1.27 碰撞场景管理与避障界面](changes/manage-grinding-collision-scenes/proposal.md)|可复核的场景快照和避障差异|V1.24、V1.26|[任务](changes/manage-grinding-collision-scenes/tasks.md) · [规格](changes/manage-grinding-collision-scenes/specs/collision-scene-editor/spec.md)|
|[V1.28 定时轨迹仿真与预检界面](changes/present-timed-grinding-simulation/proposal.md)|可复现的离线仿真记录|V1.24、V1.26、V1.27|[任务](changes/present-timed-grinding-simulation/tasks.md) · [规格](changes/present-timed-grinding-simulation/specs/timed-simulation-console/spec.md)|
|[V1.29 七步工作流集成](changes/integrate-grinding-workflow-stages/proposal.md)|逐步状态、阻断原因与离线结果|V1.25、V1.28|[任务](changes/integrate-grinding-workflow-stages/tasks.md) · [规格](changes/integrate-grinding-workflow-stages/specs/offline-workflow-integration/spec.md)|
|[V1.30 机器人设备工程与通信适配](changes/adapt-kuka-controller-engineering/proposal.md)|限定版本的设备适配档案及只读核对证据|资料可并行准备|[任务](changes/adapt-kuka-controller-engineering/tasks.md) · [规格](changes/adapt-kuka-controller-engineering/specs/kuka-engineering-handoff/spec.md)|
|[V1.31 力传感器与主轴驱动](changes/connect-force-spindle-drivers/proposal.md)|带来源、单位、单调时间和健康状态的设备反馈|资料可并行准备|[任务](changes/connect-force-spindle-drivers/tasks.md) · [规格](changes/connect-force-spindle-drivers/specs/force-spindle-feedback/spec.md)|
|[V1.32 自动打磨执行闭环](changes/orchestrate-grinding-execution/proposal.md)|逐段执行记录与中断快照|V1.29、V1.30、V1.31|[任务](changes/orchestrate-grinding-execution/tasks.md) · [规格](changes/orchestrate-grinding-execution/specs/supervised-grinding-execution/spec.md)|
|[V1.33 质量检测与生产报告界面](changes/present-grinding-quality-reports/proposal.md)|可追溯的质量报告及待审返修草稿|V1.32|[任务](changes/present-grinding-quality-reports/tasks.md) · [规格](changes/present-grinding-quality-reports/specs/inspection-report-console/spec.md)|
|[V1.34 系统联调、性能与现场验收](changes/qualify-integrated-grinding-system/proposal.md)|分项验收矩阵、遗留风险和限定范围的发布结论|V1.29、V1.30、V1.31、V1.32、V1.33|[任务](changes/qualify-integrated-grinding-system/tasks.md) · [规格](changes/qualify-integrated-grinding-system/specs/integrated-grinding-acceptance/spec.md)|

### 并行工作与历史待办

|工作线|可并行开始|交接条件|
|---|---|---|
|离线计算|V1.24 固定样件、异常复现与快照契约|[验收矩阵](changes/integrate-offline-grinding-pipeline/acceptance.md)通过后，才将报告作为下游通过依据|
|交互与模型|V1.25 参数草稿、V1.26 模型标定和 V1.27 场景清单可使用模拟输入分别设计|V1.28 用同一时间轴核验最终采样，V1.29 统一七步状态和演示隔离|
|设备与工艺|V1.30 和 V1.31 并行整理控制柜、传感器、主轴档案及离线回放|V1.32 需先核对适配证据和独立授权，现场试验分级进行|
|样件与追溯|提前建立标注与测量基准，V1.33 可用模拟记录评审界面|V1.34 用独立批次和实际证据签署限定范围的结论|

- [选面选线](changes/plan-grinding-surface-and-line-selection/tasks.md) 的 P0.1、P0.2 和 P2.7 对应 V1.33–V1.34 的独立样本与验收。P0.7 归入目标机性能核验，P3.8 依赖 V1.29 严格区分非空正式规划和演示。原任务保留。
- [RSI](changes/add-kuka-rsi-trajectory-control/tasks.md) 的档案冻结、故障注入、机器人端工程及分级现场试验由 V1.30、V1.32、V1.34 引用，笛卡尔路径扩展与 V1.24、V1.28 交叉核对。
- [双协议控制](changes/separate-calibration-and-add-dual-protocol-robot-control/tasks.md) 的协议契约、监视来源、工具事务、许可和现场验证在 V1.30、V1.32 中复用同版本证据，不替原变更勾选。

### 验收原则

各阶段锁定输入版本、参考值、阈值来源、实际结果、偏差与复验范围。离线回归、现场只读、非接触、接触和计量检验分开评审。设备工程备份与恢复、身份核对和当次授权须独立留证。现阶段不承诺工期或设备性能，不更改运动限值。实施后按项目规则完成构建、CTest、适用的三档界面验证与文档同步。只有已验收阶段才合入主规格并归档。

## 第一轮里程碑与交接

从已确认目标生成可复核几何，完成离线运动预检后分开验收非接触运动、接触加工和加工质量。每行的交付物也是下一阶段的输入之一。点击阶段进入提案，按任务编号对照规格。

|阶段|交付物|任务|行为规格|
|---|---|---|---|
|[V1.16 打磨工艺路径生成（已实施归档）](specs/grinding-process-path/spec.md)|工件局部接触路径|已归档（离线验证，`hardwareValidated=false`）|[grinding-process-path](specs/grinding-process-path/spec.md)|
|[V1.17 工件定位与工具姿态（已实施归档）](specs/grinding-tool-poses/spec.md)|基座系 TCP 与法兰位姿序列|已归档（离线验证，`hardwareValidated=false`）|[grinding-tool-poses](specs/grinding-tool-poses/spec.md)|
|[V1.18 机械臂连续运动学（已实施归档）](specs/kr210-joint-path/spec.md)|未定时六轴路径|已归档（离线验证，`hardwareValidated=false`）|[kr210-joint-path](specs/kr210-joint-path/spec.md)|
|[V1.19 碰撞检测与空行程避障（已实施归档）](specs/grinding-collision-check/spec.md)|经几何复核的关节路径|已归档（离线验证，`hardwareValidated=false`；待控制器接入）|[grinding-collision-check](specs/grinding-collision-check/spec.md)|
|[V1.20 轨迹定时与三维预检（已实施归档）](specs/timed-grinding-preview/spec.md)|带时间戳的离线预检包|已归档（离线验证，`hardwareValidated=false`）|[timed-grinding-preview](specs/timed-grinding-preview/spec.md)|
|[V1.21 机器人非接触联调与验收（已实施归档）](specs/kuka-noncontact-qualification/spec.md)|限定档案的非接触验收记录|已归档（离线记录/门禁，现场未执行）|[kuka-noncontact-qualification](specs/kuka-noncontact-qualification/spec.md)|
|[V1.22 力控、主轴与任务执行（已实施归档）](specs/grinding-execution-loop/spec.md)|可追溯的实际加工记录|已归档（离线逻辑，未接真实设备）|[grinding-execution-loop](specs/grinding-execution-loop/spec.md)|
|[V1.23 打磨后质检与生产追溯（已实施归档）](specs/grinding-inspection-trace/spec.md)|质量报告与待审核返修建议|已归档（离线逻辑，独立计量验收待现场）|[grinding-inspection-trace](specs/grinding-inspection-trace/spec.md)|

## 阶段决策与退出条件

- V1.16 先完成 1.1–1.6 平面样例，再完成 1.7–1.12 面线与曲面检查，最后完成 1.13–1.18 预览、统计、恢复及验收。1.16、1.17 为 P1 增强，其余为 P0。可先评审 P0，未完成增强不勾选、不归档。接触参考轴只表达工件局部方向。
- V1.17–V1.19 依次验收坐标残差、连续关节解与整段碰撞。用同一工件和工具版本贯穿验证。避障改变关节路径时须回到运动学复核。
- V1.20 是离线里程碑。预览、报告与后续提交引用同一最终采样序列。插补或平滑改变几何后重新校验。预检通过只表示具备进一步审查条件。
- V1.21 仅验收专用非接触试验。V1.22 另需完整加工包、独立工艺和安全评审、当次授权及接触验收。软件完成、设备确认、现场验收单独记录，离线结果保持 `hardwareValidated=false`。
- V1.23 用独立测量样件复核质量判定。每份报告可追溯原始证据，缺测或出处不明不能签为合格。

## 现有变更与并行准备

|已有工作|沿用范围|本计划承担的增量|
|---|---|---|
|[面线选择](changes/plan-grinding-surface-and-line-selection/tasks.md)|候选审核、质量规则、确认批次、样本标注和性能基准|V1.16 消费批次并验证路径覆盖，自动识别精度仍在原变更验收|
|[RSI 轨迹](changes/add-kuka-rsi-trajectory-control/tasks.md)|第 1–6 节设备档案、协议、运行时、故障注入和机器人端工程|第 7 节由 V1.16–V1.20 细化规划算法，V1.21 引用非接触证据，V1.22 独立验证接触工艺|
|[双协议控制](changes/separate-calibration-and-add-dual-protocol-robot-control/tasks.md)|设备能力、法兰与工具读回、许可互斥、停止及现场适配|V1.17 消费标定证据，V1.21 核对协议与整机记录，V1.22 校验执行反馈|

第一阶段即可并行收集独立工件样件、实际 KR210 型号与控制柜工程资料、夹具及工具模型、传感器和主轴接口资料。资料不足时允许模拟开发，不能用模拟值填充现场档案。复用同版本证据并保留原任务编号，不替原变更勾选。

ROS2 Foxy 集成、多视角自动补扫、通用 CAD 配准与新增缺陷类别作为独立后续议题，不作为固定夹具首版的前置条件。

## 验收与变更控制

1. 每阶段开发前冻结测试输入、参考值、单位、判定阈值、来源版本和评审人。几何公差来自工件及配方，轴限值和周期来自核实的设备档案，接触力与主轴范围来自批准的工艺及设备资料。当前不指定未经确认的数值。
2. 保存任务、工件、输入摘要、工具、坐标、配方、模型、算法版本、测试环境、预期和实测结果。按依赖撤销旧确认，取消、超限、损坏文件及迟到结果不得生成成功证据。
3. 实施时使用独立构建目录，运行 `cmake --build build/qt515 -j4` 和 `ctest --test-dir build/qt515 --output-on-failure`，覆盖 tests/tst_workflow.cpp 和阶段专项用例。涉及 QML 时检查 qmllint、1024 宽、1280×800、1920 宽布局与绑定循环。记录跳过项及其影响。
4. 现场前单独确认人员授权、工程备份与恢复、真实安全输入及停止证据。通信中断撤销许可，停止未确认保持锁定，禁止自动重发或续跑。设备部署、只读联调、非接触试验和接触试验分别记录范围。
5. 文档审查运行 `openspec validate --all --strict`。仅在相应阶段全部验收后合并规格增量并归档。文档校验不代表软件或现场通过。
