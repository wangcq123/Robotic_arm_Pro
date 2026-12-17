# 免示教打磨开发计划 V1.16–V1.23

2026-12-17 · 规划基线 V1.15.19 · 八项变更均待开发。版本表示建议顺序，未承诺工期。此次仅新增提案、设计、任务和规格增量，不变更主规格或运行行为。

## 里程碑与交接

从已确认目标生成可复核几何，完成离线运动预检后分开验收非接触运动、接触加工和加工质量。每行的交付物也是下一阶段的输入之一。点击阶段进入提案，按任务编号对照规格。

|阶段|交付物|任务|行为规格|
|---|---|---|---|
|[V1.16 打磨工艺路径生成](changes/implement-grinding-process-path-planning/proposal.md)|工件局部接触路径|[任务清单](changes/implement-grinding-process-path-planning/tasks.md)|[grinding-process-path](changes/implement-grinding-process-path-planning/specs/grinding-process-path/spec.md)|
|[V1.17 工件定位与工具姿态](changes/establish-grinding-tool-poses/proposal.md)|基座系 TCP 与法兰位姿序列|[任务清单](changes/establish-grinding-tool-poses/tasks.md)|[grinding-tool-poses](changes/establish-grinding-tool-poses/specs/grinding-tool-poses/spec.md)|
|[V1.18 机械臂连续运动学](changes/solve-kr210-joint-paths/proposal.md)|未定时六轴路径|[任务清单](changes/solve-kr210-joint-paths/tasks.md)|[kr210-joint-path](changes/solve-kr210-joint-paths/specs/kr210-joint-path/spec.md)|
|[V1.19 碰撞检测与空行程避障](changes/validate-grinding-collisions/proposal.md)|经几何复核的关节路径|[任务清单](changes/validate-grinding-collisions/tasks.md)|[grinding-collision-check](changes/validate-grinding-collisions/specs/grinding-collision-check/spec.md)|
|[V1.20 轨迹定时与三维预检](changes/simulate-timed-grinding-trajectories/proposal.md)|带时间戳的离线预检包|[任务清单](changes/simulate-timed-grinding-trajectories/tasks.md)|[timed-grinding-preview](changes/simulate-timed-grinding-trajectories/specs/timed-grinding-preview/spec.md)|
|[V1.21 机器人非接触联调与验收](changes/qualify-kuka-noncontact-integration/proposal.md)|限定档案的非接触验收记录|[任务清单](changes/qualify-kuka-noncontact-integration/tasks.md)|[kuka-noncontact-qualification](changes/qualify-kuka-noncontact-integration/specs/kuka-noncontact-qualification/spec.md)|
|[V1.22 力控、主轴与任务执行](changes/integrate-force-spindle-execution/proposal.md)|可追溯的实际加工记录|[任务清单](changes/integrate-force-spindle-execution/tasks.md)|[grinding-execution-loop](changes/integrate-force-spindle-execution/specs/grinding-execution-loop/spec.md)|
|[V1.23 打磨后质检与生产追溯](changes/trace-grinding-inspection-results/proposal.md)|质量报告与待审核返修建议|[任务清单](changes/trace-grinding-inspection-results/tasks.md)|[grinding-inspection-trace](changes/trace-grinding-inspection-results/specs/grinding-inspection-trace/spec.md)|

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
