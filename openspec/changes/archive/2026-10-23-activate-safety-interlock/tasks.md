# Tasks

## 1. 安全状态输入

- [x] 1.1 为安全门、急停、示教模式提供设置接口并在变更时发出信号
- [x] 1.2 为机械臂通信状态与力值提供输入接口
- [x] 1.3 移除空监视定时器或将监视逻辑实现为真实检查

## 2. 报警管理

- [x] 2.1 启动时从 `build/config/alarm.yaml` 加载报警定义（代码、等级、建议）
- [x] 2.2 实现报警添加/确认与活动报警列表维护
- [x] 2.3 发射 `newAlarm`，并依据最高等级更新 `safetyLevel`
- [x] 2.4 报警定义缺失或非法时给出明确错误并采用安全默认

## 3. 工作流与执行联锁

- [x] 3.1 `safetyReady()` 纳入门、急停、严重报警、通信状态与力值
- [x] 3.2 关键步骤门禁统一经 `SafetyController` 校验，覆盖预检、执行与保存
- [x] 3.3 安全未就绪时给出明确原因并阻止推进
- [x] 3.4 急停使执行进入安全停止并通知 `SafetyController`；退刀不算完成

## 4. 验证与文档

- [x] 4.1 新增安全门/急停/报警/力超限/通信中断的门禁单测
- [x] 4.2 确认现有 `tests/tst_workflow.cpp` 不回归（含 `emergencyAndPointCloudSaveError`）
- [x] 4.3 构建并运行 `ctest`
- [x] 4.4 同步更新 `AGENTS.md`、`design.md`、`README.md` 并登记变更记录

## 验证记录（2026-10-23）

- `SafetyController` 支持门/急停/示教/通信/力值独立输入、500ms 时效监视、
  `alarm.yaml` 分级定义、未知报警 SEVERE 兜底、确认只读与显式复位。
- 安全门禁覆盖 `WorkflowController::requireStep` 的预检、执行与保存入口；
  阻断原因经 `safetyBlockReason` 显示在底部报警栏。
- 执行层主动急停经 `reportEmergencyStop` 进入安全通道；安全联锁导致的停止不回写急停输入。
- 新增 `safetyAlarmConfigurationAndLevels`、`safetyInputsAndBlockReasons`、
  `safetyEstopNotifiesAndLatches`、`safetyRealInputFreshness`。
- `cmake --build build/stage3 -j4` 通过；`ctest` 全部通过（workflow、rsi）。
- 本变更不启用真实 PLC、EKI/RSI 或力传感器通信，不改变真实运动默认禁止策略。
