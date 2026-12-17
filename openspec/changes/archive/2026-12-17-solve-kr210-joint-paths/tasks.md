# V1.18 机械臂连续运动学

## 3. 开发与验收

编号对应[规格](specs/kr210-joint-path/spec.md)。离线软件项已实施并通过专项回归；不含自动避障、时间参数化、机器人下发或现场验收。

- [x] 3.1 冻结设备模型。以“机器人型号或外部轴配置不明”为用例，验收时阻断求解并列出缺项，模拟档案只允许离线验证。`Kr210ModelProfile` 冻结 `profileId/robotModel/externalAxesConfig/units=mm_deg/六轴 DH 连杆/轴符号/软限位/残差与连续性阈值`，全部参数来自档案而非硬编码；`validate` 对缺型号(`MODEL_ROBOT_MISSING`)、缺外部轴配置(`MODEL_EXTERNAL_AXES_MISSING`)、缺/非法连杆参数、限位倒置/非法、阈值缺失逐项列出 `{field,code,message}`；`fromVariant`/有界原子文件 `save/loadKr210ModelProfileFile` 校验 schema/字段/大小；`simulated=true` 档案正解可校核但 `approved=false/offlineOnly=true`，关节路径 `handoffAllowed=false` 且交接拒绝 `OFFLINE_ONLY`。回归 `modelFreezeValidationAndFile`、`continuousPathAndHandoffDependencies`、`firstFailureNoTruncatedSuccess`。
- [x] 3.2 校核正解。以“提供独立参考关节与法兰位姿”为用例，验收时分别报告位置和旋转残差，任一超过档案标准则模型不可放行。`forwardKinematics` 按标准 DH 计算各连杆(索引 0..5)、法兰与可选工具位姿；`calibrateForwardKinematics` 对独立参考关节/法兰/工具位姿逐点比较并分别报告 `maxPositionResidualMm`/`maxRotationResidualDeg`（及工具最大残差）、`worstSample` 与超限问题；任一超过档案标准则 `ok=false/approved=false`，模拟档案仅离线校核不放行。回归 `forwardKinematicsAndCalibration`（零位 DH 独立参考、位置超限、旋转超限、工具参考超限、模拟档案）。
- [x] 3.3 筛选多组逆解。以“存在多解与指定起始构型”为用例，验收时保留轴序、构型和回代误差，所有点满足软限位与连续性约束。`solveInverseKinematics` 用几何雅可比+阻尼最小二乘从确定性多种子求解多组解，按关节距离去重并保留每组 `joints/axisOrder/configuration/withinLimits/withinSoftLimits/singular/wristFlip/manipulability/positionErrorMm/rotationErrorDeg/score`，以正解回代核对容差；`planKr210JointPath` 逐点保留候选及原段映射，以起始构型/上一点为种子、以软限位和最大关节步长筛选最小步长候选，结果保留每点候选与选定解。回归 `inverseKinematicsMultiSolutionsAndErrors`（多解分离、轴序/构型/回代误差、不可达/取消/预算）与 `continuousPathAndHandoffDependencies`（六点连续、每点软限位/步长/回代误差、候选保留）。
- [x] 3.4 检测奇异和翻腕。以“样例含奇异邻域、不可达点或腕部跳变”为用例，验收时标记首个异常段及原因，不跳点或输出截断成功路径。连续求解对无逆解报 `UNREACHABLE`、仅越软限位报 `JOINT_LIMIT`、仅奇异邻域（腕部阈值/可操作度）报 `SINGULARITY`、腕部关节跳变超限报 `WRIST_JUMP`、其他不连续报 `NO_CONTINUOUS_SOLUTION`；失败记录首个 `failedIndex/segmentIndex` 与原因，清空 `points` 不输出截断路径；取消/预算耗尽同样清空结果。回归 `firstFailureNoTruncatedSuccess`（第 0/第 1 点不可达定位与无截断、腕部跳变、奇异邻域、取消、预算、模型缺项阻断）。
- [x] 3.5 检查起点。以“求解后工具或起始关节快照变化”为用例，验收时拒绝旧路径并说明需重算的依赖。`Kr210JointPathResult` 绑定 `modelDigest/startSnapshotDigest/toolDigest/pathDigest`；`checkKr210JointPathHandoff` 比较当前模型摘要、起始关节快照、工具位姿摘要与路径输入摘要，任一变化返回 `JOINT_PATH_STALE` 并列出 `invalidatedDependencies`（设备模型档案/起始关节构型/工具位姿版本/工艺路径输入），说明“需重新求解依赖”；未求解/模拟档案/不可交接/契约非法均拒绝。`PlanningController` 新增异步关节路径、模型档案加载、起始构型、取消/失效、交接检查接口，工具位姿/起始构型变化撤销旧结果。回归 `continuousPathAndHandoffDependencies` 与 `tst_workflow::grindingPathPlanningControllerFlow` V1.18 段。

## 回归与交付

- [x] 3.6 逐项添加正常、边界和失败回归，覆盖取消、旧版本和下游阻断，记录预期与实测差异。新增 `tests/tst_kr210_kinematics.cpp` 7 项专项（模型冻结/文件、正解与分别残差、多组逆解/回代、连续路径/交接依赖、首异常段无截断/奇异/腕部/取消/预算）与 `tst_workflow::grindingPathPlanningControllerFlow` V1.18 段（档案加载、起始构型、异步连续路径、交接检查、起始快照变化撤销与旧结果拒绝）；`ctest` 8/8（160 通过、2 跳过——缺 `SANDING_SAMPLE_PCD`），`qmllint` 既有界面检查通过；离线计算不等于现场验收。
- [x] 3.7 同步 README、design、tasks、代码说明及 AGENTS 变更记录，附验收证据和未决项。主规格增量已合并至 `openspec/specs/kr210-joint-path/spec.md` 并归档；未决项：真实 KR210 子型号/零位/实际 DH 与工厂档案冻结、自动避障(V1.19)、时间参数化(V1.20)、真实机器人下发/现场验收仍待后续，保持 `hardwareValidated=false`。
