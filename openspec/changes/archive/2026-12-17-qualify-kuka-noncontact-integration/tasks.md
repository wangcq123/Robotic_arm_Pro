# V1.21 机器人非接触联调与验收

## 6. 开发与验收

编号对应[规格](specs/kuka-noncontact-qualification/spec.md)。离线记录/门禁逻辑已实施并通过专项回归；现场授权与试验未执行。

- [x] 6.1 冻结联调资料。`validateIntegrationDossier` 校验机器人型号与控制柜/选件/工程备份/恢复证据/协议适配记录逐项存在、版本、评审与通过结论；缺项或仅模拟资料阻断升级现场试验阶段并逐项列出。回归 `dossierFreezeAndMissing`。
- [x] 6.2 只读核对反馈。`verifyReadOnlyFeedback` 要求单独只读授权，核对轴序/单位/坐标/法兰来源偏差并记录到期反馈行为，期间运动命令下发数恒为 0；尝试运动命令拒绝。回归 `readOnlyFeedbackNoMotion`。
- [x] 6.3 验证互斥及停止。`verifyOwnershipStopEvidence` 按时间戳整理断网/失焦/退出/许可过期/双通道竞争事件，验证许可撤销、停止请求、停止确认、未确认保持锁定、重连不续跑、冲突拒绝且无运动命令，输出时序摘要与问题。回归 `ownershipStopAndContention`。
- [x] 6.4 评估周期性能。`evaluateCyclePerformance` 要求压力测试覆盖批准时长，计算回复时延 p95/p99/最大值与迟到/丢包比例，缺数据/缺冻结阈值或任一超标不通过。回归 `cyclePerformanceAndFieldTrialGate`。
- [x] 6.5 限制现场试验。`restrictFieldTrial` 对缺少当次授权、主轴关闭证据、专用无接触预检、接触段混入或安全许可未就绪逐项拒绝下发并列明原因；全部齐备仅输出离线决策，`hardwareValidated=false`。回归 `cyclePerformanceAndFieldTrialGate`。
- [x] 6.6 签署非接触结论。`signNoncontactConclusion` 要求资料/只读/互斥停止/周期性能/实际试验记录与人员、日期、范围、结论齐备，生成带摘要的离线非接触记录，恒定 `contactMachiningApproved=false`、`productionReleaseApproved=false`、`hardwareValidated=false`，请求批准接触加工时拒绝。回归 `signConclusionCannotApproveContact`。

## 回归与交付

- [x] 6.7 新增 `tests/tst_kuka_qualification.cpp` 7 项覆盖资料冻结、只读反馈/过期/禁止运动、停止未确认锁定与双通道竞争、周期性能、现场试验门禁、结论签署与接触加工隔离；`ctest` 13/13（196 通过、2 跳过），`qmllint` 既有界面检查通过；离线记录不等于现场签署/授权。
- [x] 6.8 同步文档并合并主规格 `openspec/specs/kuka-noncontact-qualification/`、归档 change；未决项：真实设备资料冻结、现场只读/停止/性能压力测试与授权签署由现场独立执行，本阶段未执行也不声明已完成，保持 `hardwareValidated=false`。
