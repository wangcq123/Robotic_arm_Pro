# V1.17 工件定位与工具姿态

## 2. 开发与验收

编号对应[规格](specs/grinding-tool-poses/spec.md)。离线软件项已实施并通过专项回归；不含自动多视角采集、通用 CAD 配准、真实机器人指令或现场验收。

- [x] 2.1 验证坐标链。以“独立已知点与非零旋转夹具”为用例，验收时正反变换与基准点误差在已批准阈值内，单位或变换方向缺失时拒绝。`RigidPose` 强制 `fromFrame→toFrame`、单位 `mm`、有限正交旋转（det=+1）与平移；`validateCoordinateChain` 分别回放 `eye_to_hand`（camera→base 固定外参）与 `eye_in_hand`（采集时 flange→base + camera→flange 手眼外参），校验合成 camera→base、工件系独立基准点经夹具正变换与相机观测映射误差、正反变换往返误差，超过阈值拒绝并报告误差，缺失单位/方向/采集法兰位姿或方向不衔接在 `validate()` 拒绝。回归 `coordinateChainBothMountings`。
- [x] 2.2 核验标定来源。相机与法兰时间不匹配或仅有四点位置时，在“申请完整位姿”场景中列出缺失姿态或失配来源，禁止用零旋转补齐。`reviewCalibrationPoseSources` 逐项列出 `HAND_EYE_MISSING`、`WORKPIECE_POSE_MISSING`、`FLANGE_POSE_MISSING`、`CAMERA_TARGET_MISSING`、`TCP_ORIENTATION_MISSING`（四点法仅位置明确提示禁止零旋转补齐）、手眼误差超限、`CAMERA_FLANGE_TIME_MISMATCH`、采集法兰缺失/时间失配等，结果 `complete=false` 且不构造补齐姿态。回归 `calibrationSourceReviewNoZeroFill`。
- [x] 2.3 补偿工具几何。已知接触点、倾角、工具偏置和磨损版本时，在“计算连续姿态并反算接触点”场景中反算误差符合配方，姿态突变超限时给出段号。`ToolGeometryParameters` 校验倾角/工具偏置/磨损（磨损版本必填）/配方/阈值/角约定；`planGrindingToolPoses` 构造接触局部系、倾斜工具轴与磨损后有效长度，按 `T_base_tcp = T_base_work × T_work_contact × T_contact_tcp` 输出基座系 TCP，法兰按 `baseToFlange = baseToTcp × inverse(tcpToFlange)` 计算；`solveToolContactPoint` 从已知法兰姿态反算接触点并比较误差，超阈值报 `CONTACT_INVERSE_ERROR`（带段号）；四元数连续化比较相邻实际旋转跳变，超限报 `POSE_JUMP`（带段号/目标/角度）；支持取消与预算耗尽且不返回部分批次。回归 `toolGeometryCompensationAndJumps`（正常反算→独立法兰偏差 1 mm 定位段 2→45° 突变定位段 7→非法参数定位字段→夹具残差阻断→取消耗尽）。
- [x] 2.4 验证姿态转换。路径跨角度表示边界时，在“往返转换控制柜姿态与内部姿态”场景中比较实际旋转误差，拒绝无约定或不可消解的跳变。`convertInternalToControlCabinet` 要求显式约定（`KUKA_ABC_ZYX`），内部单位四元数→ABC 角→回算四元数比较实际旋转误差（阈值校验）；缺约定/未知约定/不支持或奇异边界（B≈±90°）拒绝并报告 `ORIENTATION_GIMBAL_UNRESOLVED`；`checkPoseSequenceContinuity` 处理四元数符号连续与 ±180° 等价（179°→-179° 实际旋转 20°），超阈值定位索引。回归 `orientationConversionAndContinuity`。
- [x] 2.5 监测工件移动。夹具定位残差越限或基座版本改变时，在“复用历史路径”场景中撤销位姿及后续确认，要求重新定位。`WorkpiecePoseMonitor` 记录有效位姿/基座版本/残差阈值与版本号；更新残差越限、基座版本变化、位姿平移/旋转变化超阈值均失效并给出重新定位原因；`canReuse` 拒绝残差越限/版本变化/定位变化的历史复用。`PlanningController::setWorkpiecePose/generateToolPoses` 绑定当前工件位姿、残差与基座版本，路径结果变化/标定状态变化/工作表失效撤销工具位姿结果并发出 `workpiecePoseInvalidated`；`WorkflowController` 接收后撤销步骤 3+ 下游确认并要求重新定位。回归 `workpieceMoveMonitorAndReuse` 与控制器集成测试。

## 回归与交付

- [x] 2.6 逐项添加正常、边界和失败回归，覆盖取消、旧版本和下游阻断，记录预期与实测差异。新增 `tests/tst_grinding_tool_poses.cpp` 7 项专项（双安装坐标链/来源零旋转与时间失配/工具补偿与跳变/姿态边界与奇异/工件移动复用）与 `tst_workflow::grindingPathPlanningControllerFlow` 的 V1.17 段（非法残差/有效定位/异步工具位姿/同源复用/残差越限撤销/基座版本变化/计算中旧结果丢弃/标定变化失效）；`ctest` 7/7（153 通过、2 跳过——缺 `SANDING_SAMPLE_PCD`），`qmllint` 既有界面检查通过；离线/模拟器验证不等于现场验收。
- [x] 2.7 同步 README、design、tasks、代码说明及 AGENTS 变更记录，附验收证据和未决项。已同步根文档与 roadmap，主规格增量合并至 `openspec/specs/grinding-tool-poses/` 并归档本 change。未决项：自动多视角补扫、通用 CAD 配准、真实现场夹具定位/基座版本来源与机器人下发/现场验收属后续或独立阶段，本阶段保持 `hardwareValidated=false`、真实运动默认关闭。
