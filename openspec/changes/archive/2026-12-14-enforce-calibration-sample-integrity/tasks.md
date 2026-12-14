# Tasks

## 1. 样本来源标记

- [x] 1.1 将手动输入样本（TCP 与手眼）标记为 `realPose=false`
- [x] 1.2 复核 `hardwareValidated` 推导仅依赖真实样本
- [x] 1.3 结果 JSON 的 `mode` 与 `hardwareValidated` 与样本来源一致

## 2. 移除静默合成

- [x] 2.1 `addSample` 在读取法兰位姿失败时发出 `calibrationError` 并拒绝采样
- [x] 2.2 如需演示样本，改为显式入口并标记为非真实
- [x] 2.3 `setTargetPose`/`clearTargetPose` 变更时发出状态信号

## 3. 数量与姿态

- [x] 3.1 达到 `maxSamples` 时拒绝新增样本并提示
- [x] 3.2 TCP 四点法姿态不可解时标注为不可用，不再静默置零
- [x] 3.3 界面显示与结果结构同步支持姿态不可用

## 4. 验证与文档

- [x] 4.1 更新 `tests/tst_workflow.cpp::calibrationManualInput` 断言，手动样本不得使 `hardwareValidated` 为 true
- [x] 4.2 新增样本上限与读取失败报错的测试
- [x] 4.3 构建并运行 `ctest`
- [x] 4.4 同步更新 `AGENTS.md`、`README.md`、`design.md` 并登记变更记录

## 实施备注（2026-12-14）

- `addSample()` 仅接受 `MachineController::flangePose()` 的有效反馈；读取失败发出 `NO_REAL_POSE`
  并拒绝采样，不再回退到合成样本。离线演示改由显式入口 `addDemoSample()` 提供，
  样本来源记为 `synthetic`，`real=false`。
- `addDemoSample()` 与真实采样共用 `validateSample()`，受手眼最大样本数约束；
  被拒绝时不改变已有样本与提示。
- `setTargetPose`/`clearTargetPose` 发出 `stateChanged`，新增只读属性 `targetPoseAvailable`；
  重复清除不重复发信号。
- TCP 结果新增 `orientationAvailable=false` 与 `orientationNote`，并新增只读属性
  `tcpOrientationNote`；`CalibrationDialog` 与 `CalibrationPage` 显示姿态不可用，
  不再把 A/B/C 的占位 0 当作真实姿态。
- 回归：`WorkflowTest::calibrationSampleSourceAndLimits` 覆盖缺失位姿报错、显式演示来源、
  样本上限拒绝与标定板位姿信号；`calibrationTcpFlow` 增加姿态不可用断言。
  构建与 CTest 见同目录 `validation.md`。
