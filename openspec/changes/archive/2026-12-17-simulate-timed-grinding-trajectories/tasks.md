# V1.20 轨迹定时与三维预检

## 5. 开发与验收

编号对应[规格](specs/timed-grinding-preview/spec.md)。离线软件项已实施并通过专项回归；不含实机下发或现场验收。

- [x] 5.1 生成时间轴。`planTimedTrajectory` 校验任务/路径/工具/限值档案上下文、设备周期、航点与软限位，按运动限值与工艺目标速度计算并量化为周期整数倍，要求时间严格递增；报告工艺速度偏差、总工时与限值问题，超出偏差容差/最大总工时/非法周期或速度时拒绝并定位约束。回归 `timelineGenerationAndRejects`。
- [x] 5.2 复核插补段。`runTimedPreflight` 先校离散点（位置/有限性），再按 `interpolationCheckSamples` 复核插补中间量（位置、速度、加速度、加加速度）及全段碰撞（复用 `grinding_collision_check`），问题记录轴、时间区间、约束或对象对/段号，任一失败 `preflightPassed/exportAllowed/handoffAllowed=false`；场景不完整或环境摘要变化不通过并拒绝 `hardwareValidated=true`。回归 `preflightMidInterpolationViolation`。
- [x] 5.3 联动三维模型。`TimedTrajectoryPlayer` 载入不可变定时路径，按时间戳统一采样关节、段映射与可选正解工具位姿；播放/暂停/拖动/单步/倍率仅改变时间映射，不修改原始路径摘要。回归 `playerLinkedAndReadOnly`。
- [x] 5.4 生成预检报告。`createTimedPreflightReport` 绑定轨迹/工具/场景/限值/算法摘要并生成完整性摘要；`validateTimedPreflightReport` 在工具或轨迹等摘要变化时判 `REPORT_STALE` 并列出新旧摘要差异，校验报告篡改；演示/离线预检恒定 `usableForRealMachine=false`（演示明确 `DEMO_PREFLIGHT_NOT_FOR_REAL`，不能用于实机）。回归 `reportInvalidationAndDemoIsolation`。
- [x] 5.5 检验程序退出。`TimedPreviewRequestGate` 绑定任务/代次/请求号与取消标志；切换任务/关闭页面/同任务新请求取消旧请求，迟到结果 `accepts=false` 不刷新新任务/计数。回归 `cancelAndLateResultIsolation`。

## 回归与交付

- [x] 5.6 新增 `tests/tst_timed_preview.cpp` 7 项（时间轴/速度偏差/工时拒绝、插补中途超速与碰撞证据、场景/环境/伪造拒绝、播放联动与摘要稳定、报告失效差异与演示隔离、任务切换/关闭页面取消与迟到隔离）；`ctest` 13/13（196 通过、2 跳过），`qmllint` 既有界面检查通过；离线结果不等于实机预检验收。
- [x] 5.7 同步 README、design、tasks、代码说明、AGENTS，主规格合并至 `openspec/specs/timed-grinding-preview/` 并归档；未决项：控制器/流程/界面接线（当前纯离线模块）、真实机器人下发与现场授权验收保持 `hardwareValidated=false`。
