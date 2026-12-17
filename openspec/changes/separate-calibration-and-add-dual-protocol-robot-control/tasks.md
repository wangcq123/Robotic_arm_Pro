# Tasks

状态：阶段3（四标签与独立标定会话）已完成软件实施并通过离线构建/回归；其余任务待办。文档检查结果不替代软件或硬件验收。每项实现任务须在验收成立后才勾选；未完成前不归档、不合入基线。

## 1. 文档交付

- [x] 1.1 编写根目录开发说明、proposal、design、规格和带验收条件的任务。
- [x] 1.2 执行 OpenSpec 严格校验与文档链接检查，记录本次仅文档范围（2026-10-09，strict校验通过，6份行为规格齐全，后续实施任务未勾选）。

## 2. 设备契约与配置（软件实施后开展）

- [ ] 2.1 核实控制器/系统/机器人与 RSI/EKI 版本、授权、机器人端工程；验收：版本档案与待确认项逐一有记录。
- [ ] 2.2 冻结 EKI 传输角色、帧边界、字段、ID去重和接受/运行/完成/停止契约；验收：模拟器与机器人工程使用同版本契约。
- [ ] 2.3 冻结 RSI 修正语义、周期、终点/停止信号；验收：误差与停止期限有机器人端来源。
- [ ] 2.4 冻结真实安全源、限值、工具/基座约定、使能能力与停止策略；验收：缺项真实功能关闭。
- [ ] 2.5 定义配置 schema、共享查找与本地忽略规则；验收：范围/单位/缺项拒绝与安装位置查找测试通过，不修改既有限值而无说明。

## 3. 界面与标定会话

- [x] 3.1 四标签分区与公共面板；验收：相机、TCP、控制、只读参数各有入口，导航不产生设备动作。
- [x] 3.2 两类独立会话与摘要；验收：交替采样/计算/保存不覆盖另一类型，相关设备变更使依赖结果失效。
- [x] 3.3 协议连接卡、反馈、能力与禁止原因；验收：已连接但无许可时按钮禁用，实际状态不随点击伪造。
- [x] 3.4 注册新增QML资源并验证布局；验收：1024/1280×800/1920无裁切、binding loop，停止可达，原相机与模型切换正常。

> 阶段3验证（2026-10-09）：新增 `RobotConnectionCard.qml` 并登记 `qml.qrc`；`CalibrationPage.qml` 拆为相机标定/机械臂标定/机械臂控制/参数面板四标签；`CalibrationController` 维护 TCP 与手眼独立会话并提供摘要/失效接口。独立 `build/stage3` 配置构建通过，`ctest` 全绿（workflow 21 项含新增 `calibrationSessionsAreIndependent` 与四标签计数断言、rsi 1 项），`qmllint` 无语法错误，1024/1280×800/1920 无 binding loop 警告。控制标签的关节步进/使能按钮仍按能力保持禁用，实际运动接线见 6.x；真实运动与现场验收仍待办。

## 4. EKI 与 RSI 通信

- [x] 4.1 EKI 有界编解码与模拟器；验收：畸形/超大/非法数/错误版本/拆包粘包/错误来源/旧会话被拒绝。
- [x] 4.2 EKI后台会话与主线程快照；验收：握手、心跳超时、断开、取消/销毁不阻塞UI，端口冲突可定位。
- [x] 4.3 EKI操作ID、接受/拒绝与完成确认；验收：重复不执行，非幂等超时不自动重发，迟到确认不改新操作。
- [ ] 4.4 RSI监视与来源快照接线；验收：绑定不算连接，反馈停止后自动失效，模拟器不作为真实来源。
- [x] 4.5 真实停止/终点信号适配；验收：最后目标发送或仅停止请求均不能完成，机器人确认后才报告完成。（离线 loopback 证据：运行进程在最后目标发送后保持 PendingStop，机器人未确认停止时超时进入 STOP_UNCONFIRMED 且不报告完成；手动确认停止后才发出 completed；`tst_rsi::runtimeStopConfirmTimeoutAndManualConfirm`。仍未接入真实机器人停止/终点字段，待 6.x/8.x 现场验收。）

## 5. 安全与操作所有权

- [x] 5.1 新鲜真实输入、单调期限与默认禁止；验收：一次安全更新后停更会自动锁定，演示不能授权。`SafetyController` 真实输入时效与许可期限改用单调 `QElapsedTimer`（不再受墙钟影响）；新增 `permit_max_ms`（`safety.permit_max_ms`，默认 10000 ms，可配置 100–600000）拒绝超长许可；真实输入停更超过 `input_timeout_ms` 自动锁定并撤销许可；演示/无效来源/缺少绑定会话或档案均拒绝授予；回归 `rsiRealMotionPermitGating` 覆盖停更自动锁定、单调过期与拒绝超长许可。
- [x] 5.2 短期操作许可与跨进程撤销；验收：RSI运行中撤销在批准期限内停止，EKI路径同样阻断，失效输入不能续期。新增 `renewRealMotionPermit`（同一来源/会话/档案且真实输入仍新鲜才可续期，失效输入不能续期）；运行进程新增 `permit_renew`（只延长仍有效且同绑定的许可）与 `revoke`（立即失效并按停止流程请求停止）；`RsiTrajectoryController` 以短期许可启动并按半周期用新鲜输入续期，监听 `SafetyController` 许可/输入信号向运行进程发送跨进程撤销，停止确认前不显示已停止；`MachineController` 关联安全控制器后 EKI `STEP`/`SET_TOOL` 要求真实许可，许可撤销/输入失效时自动发送 EKI `STOP` 并等待操作终态确认；回归 `rsiControllerOwnershipPermitAndRevocation`、`runtimePermitRenewRevokeAndDisconnect`、`machineEkiMotionOwnershipAndPermitGate` 覆盖续期绑定、失效不续期、RSI/EKI 跨进程撤销与停止确认。
- [x] 5.3 双协议/任务/工具写入互斥；验收：同时申请仅一个被接受，停止优先，不积压运动请求。`SafetyController` 新增唯一运动所有权（`acquireMotionOwnership/releaseMotionOwnership`，冲突返回 `OWNERSHIP_BUSY` 并报告当前所有者，不排队；停止接口不经过所有权拒绝）；RSI 准备时检查、启动时获取并在停止确认/完成/故障/断开/复位/退出释放；EKI `STEP`/`SET_TOOL` 发送经所有权校验，完成/拒绝/超时/断开释放，`STOP` 优先不受阻断；回归覆盖两方向冲突、停止优先与操作结束后释放。
- [x] 5.4 停止未确认与恢复策略；验收：超时锁故障、禁止自动重发/续跑，复位后仍需新预检与授权。运行进程保持 PendingStop 直到机器人确认；新增模拟器停止确认注入命令（`sim_set_auto_stop_confirm`/`sim_confirm_stop`）验证停止未确认超时锁定 `STOP_UNCONFIRMED`、不自动重发/续跑，复位后回到 `LOADED`、必须重新准备与新许可（`NOT_PREPARED`）；`RsiSimulator` 重启清理停止标记；回归 `runtimeStopConfirmTimeoutAndManualConfirm`、`runtimePermitRenewRevokeAndDisconnect`、`rsiControllerOwnershipPermitAndRevocation`。真实机器人端看门狗/停止确认仍待现场 6.x/8.x 验收。
- [x] 5.5 失焦、页面离开、断开、退出与IPC中断；验收：停止/看门狗生效且未确认不显示已停止。IPC 客户端断开时运行进程立即失效许可、运行中请求停止并保持 PendingStop 直到确认；控制器析构发送停止/撤销许可/释放所有权；新增 `notifyControlContextLost` 统一处理失焦/离开：撤销许可、请求运行进程停止并保持未确认状态，`App.qml` 监听窗口失焦与导航离开、`CalibrationPage` 监听控制标签离开，运行未确认时阻止离开并显示状态；状态联动 `notifyControlContextLost` 经 `rsiControllerOwnershipPermitAndRevocation` 覆盖，IPC 断开经 `runtimePermitRenewRevokeAndDisconnect` 覆盖。真实窗口管理器失焦与机器人端看门狗仍待现场验证。

## 6. 按钮与标定数据接线

- [x] 6.1 RSI关节单轴短轨迹步进；验收：新鲜起点、有限位移/时长与完整限制校验，双击只接受一次。`RsiTrajectoryController::stepJoint(axis,direction)` 从 `MachineController` 新鲜六轴反馈取起点，按 `robot.manual_control`（`step_deg/step_duration_ms/max_velocity_deg_s/max_acceleration_deg_s2`，越界加载失败）生成两点关节线性短轨迹并复用 `TrajectoryValidator` 校验起点/软限位/速度，缺少反馈、无许可、非法关节/方向与超限均拒绝且不残留所有权；异步 `load→prepare→start` 单操作状态机，`stepPending` 与 `STEP_BUSY` 拒绝双击/连发不排队；完成事件标记 `manualStep/axis/direction/trajectory` 并释放所有权/撤销许可；`loadTrajectory/prepareTrajectory/startTrajectory` 在步进期间拒绝。回归 `rsiControllerAxisStepBoundsAndDoubleClick` 覆盖无反馈/无许可/非法参数/双击拒绝/正反向两步/软限位拒绝。仍为 loopback 模拟器与注入反馈，真实机器人反馈/现场验收待 8.x。
- [x] 6.2 EKI正/负向离散步进；验收：机器人端接受/运行/完成/停止模拟全链路，目标越限拒绝。`MachineController::requestEkiStep(axis,direction)` 生成有界 `STEP` 命令（`joint`、带符号 `delta_deg` 取自 `robot.manual_control.step_deg`、`max_velocity_deg_s`、`max_acceleration_deg_s2`），要求真实许可与唯一所有权、机器人端声明 `step` 能力；已有挂起操作时返回 `EKI_BUSY` 不排队，非法关节/方向拒绝；处理中 `ekiMotionBusy`，完成/拒绝/超时/断开按既有所有权与许可规则释放；`requestEkiStop` 允许停止优先且幂等。回归 `machineEkiCapabilityAndStepDispatch` 覆盖模拟器 STEP 接受→运行→完成、双击/并发拒绝、非法参数与能力关闭。真实 EKI 机器人端执行契约待现场。
- [x] 6.3 能力驱动使能/禁用请求及报警复位；验收：不支持禁用，支持也须机器人状态确认且不自动启动运动。新增 `ekiSupports(capability)`（step/enable/disable/reset/tool）与能力矩阵驱动判断：`enableRobot/disableRobot/resetAlarm` 必须先由机器人反馈声明对应能力且无挂起命令，否则发出 `EKI_CAPABILITY_MISSING`/`EKI_BUSY` 且不发送命令；结果仅由 `operationUpdated` 终态更新 `robotState`/报错；QML 使能/禁用/EKI 复位按钮按连接与能力绑定并在运动/工具请求等待时禁用，EKI 卡片显示能力矩阵并支持连接/断开（仅同步会话，不代表就绪/许可）。回归 `machineEkiConnectionAndEnable` 与 `machineEkiCapabilityAndStepDispatch` 覆盖默认能力成功路径与能力关闭全部拒绝；RSI 远程使能未声明保持禁用。
- [x] 6.4 真实法兰来源与手眼配对；验收：关节不冒充法兰，时间/设备/工具不匹配拒绝，手动样本明示来源。`MachineController` 法兰位姿记录来源、会话号与单调接收时间，`flangePose` 附带 `source/sessionId/ageMs`，新增 `flangeSource/flangeSessionId/flangeAgeMs/flangeFresh`；EKI 反馈以 `eki` 来源和会话号写入，RSI 关节反馈不写法兰。`CalibrationController::addSample` 拒绝关节/合成/手动/演示/模拟来源与过期法兰（`calibration.hand_eye.flange_max_age_ms`，默认 2000 ms，可经环境变量/`QSettings calibration/flangeMaxAgeMs` 覆盖），真实样本记录 `deviceSource/sessionId/toolVersion/capturedAtMs/flangeAgeMs/coordinateVersion/targetSource/targetSessionId/targetSkewMs`。手眼配对要求目标位姿带采集时间戳且与采样时间差不超过 `calibration.hand_eye.pair_max_skew_ms`（默认 500 ms），目标/机器人来源、工具版本与坐标版本须与会话已有真实样本一致，否则以 `DEVICE_SOURCE_MISMATCH`/`TOOL_VERSION_MISMATCH`/`COORDINATE_VERSION_MISMATCH`/`TARGET_SOURCE_INVALID`/`PAIR_SKEW`/`STALE_FLANGE` 拒绝；`setTargetPoseMeta` 设置目标来源/会话/坐标版本，手动与演示样本明确标记 `manual`/`synthetic` 来源。回归 `calibrationTraceabilityPairingAndStatus` 覆盖关节拒绝、过期拒绝、时间偏差/来源/坐标版本/工具版本不匹配拒绝与元数据记录；真实设备来源与现场配对验收待确认。
- [x] 6.5 EKI工具/负载事务与读回；验收：停止/确认/读回一致后生效，部分失败锁工具未知并禁止运动准备。EKI 反馈新增可选 `<Tool>`（X/Y/Z/A/B/C/Mass/CogX/Y/Z/Version，有限范围与长度校验、禁止重复/缺字段）读回契约，模拟器在 SET_TOOL 完成后按参数更新读回并递增 `tool-rev-N`（可关闭自动应用或覆盖读回用于故障注入）。`MachineController::requestToolTransaction` 校验数值范围、`tool` 能力、无挂起操作且工具状态非未知，经 `sendEkiCommand` 提交单次 SET_TOOL 并持有唯一所有权/真实许可；仅在操作 COMPLETED 且周期读回与请求一致（≤1e-3）时更新 `toolFrame/toolLoad/toolVersion`（状态 VERIFIED），拒绝/超时/未知/读回不一致均进入 UNKNOWN，保持旧值不冒充生效并拒绝新写入与 STEP；会话断开/故障同样转 UNKNOWN；`acknowledgeToolReadback` 仅以当前有效读回显式恢复。工具未知阻止 EKI 步进及 RSI 准备/启动/步进。`CalibrationController::apply` 在 EKI 已连接时改走工具事务，未接受则报错不本地假成功；离线未连接保持演示骨架。QML 控制状态显示工具事务状态、工具版本与未知告警。回归 `protocolToolReadbackValidation`（读回编解码/缺字段/重复/越界）与 `machineEkiToolTransactionReadbackAndUnknownLock`（成功确认读回生效、读回不符/机器人拒绝/反馈中断超时转未知、未知时 EKI/RSI 运动准备阻断、无读回不能恢复、显式读回恢复）；仍为 loopback 模拟器，真实 EKI 机器人端工具事务与现场验收待确认。
- [x] 6.6 来源、结果与验收状态；验收：局部应用/设备确认/现场验收分别记录，hardwareValidated不因非模拟器或全真实样本变true。新增 `CalibrationController.saved/deviceConfirmed/resultSource/resultStatus`：`resultStatus` 分离 `computed/saved/localApplied/deviceConfirmed/fieldAccepted/source/hardwareValidated/mode/deviceState/toolVersion`；`saved` 仅在 JSON 原子写入提交成功后置真，结果失效/清空复位；导出快照合并状态并将来源标为 `device_feedback/manual_input/synthetic_demo/mixed_*`，`fieldAccepted=false`、`hardwareValidated=false` 恒定，不因非模拟器或全真实样本变真；`deviceConfirmed` 仅当 TCP 结果已应用、EKI 工具事务 `VERIFIED` 且工具位姿/负载与结果一致；`apply` 在 EKI 连接时提交事务但局部应用与设备确认保持分离；QML 结果卡显示来源/计算/保存/应用/设备确认/现场验收分离状态；现场验收由独立记录表达，软件不自动宣称。回归 `calibrationTraceabilityPairingAndStatus` 与 `machineEkiToolTransactionReadbackAndUnknownLock` 覆盖离线演示/手动/保存导出字段与 EKI 设备确认；真实现场验收记录流程待现场。

## 7. 软件验证与同步

- [ ] 7.1 完成EKI、RSI、许可撤销、互斥、退出及工具故障注入；验收：各场景有可复现自动测试证据，无静默跳过必需端到端检查。
- [x] 7.2 独立CMake构建与CTest及相机/数学/七步流程回归；验收：最终改动后运行完成，记录环境/命令/失败与限制。
- [x] 7.3 同步README、AGENTS、根proposal/design/tasks、代码说明与变更记录；验收：当前事实与目标行为一致，旧change任务归属清楚。（已随 V1.15.11–V1.15.16 同步 README/AGENTS/design/tasks/代码说明与双协议/RSI change 任务备注；未实施项保持待办。）

## 8. 现场验证（分别授权）

- [ ] 8.1 机器人端工程审查、备份、部署与恢复验证；验收：匹配版本、校验和与看门狗/停止策略记录完整。
- [ ] 8.2 只读联调；验收：两协议反馈来源/单位/坐标/版本/期限一致，未下发运动。
- [ ] 8.3 非接触、主轴关闭的限范围按钮试验；验收：当次授权、联锁、误差与停止时限证据齐全。
- [ ] 8.4 完成验收后合并已实现规格并归档；验收：未实施项仍待办，不将软件测试代替现场证据。
