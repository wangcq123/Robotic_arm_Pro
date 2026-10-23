# Tasks

## 1. 样本来源标记

- [x] 1.1 将手动输入样本（TCP 与手眼）标记为 `realPose=false`
- [x] 1.2 复核 `hardwareValidated` 推导仅依赖真实样本
- [x] 1.3 结果 JSON 的 `mode` 与 `hardwareValidated` 与样本来源一致

## 2. 移除静默合成

- [ ] 2.1 `addSample` 在读取法兰位姿失败时发出 `calibrationError` 并拒绝采样
- [ ] 2.2 如需演示样本，改为显式入口并标记为非真实
- [ ] 2.3 `setTargetPose`/`clearTargetPose` 变更时发出状态信号

## 3. 数量与姿态

- [x] 3.1 达到 `maxSamples` 时拒绝新增样本并提示
- [x] 3.2 TCP 四点法姿态不可解时标注为不可用，不再静默置零
- [ ] 3.3 界面显示与结果结构同步支持姿态不可用

## 4. 验证与文档

- [x] 4.1 更新 `tests/tst_workflow.cpp::calibrationManualInput` 断言，手动样本不得使 `hardwareValidated` 为 true
- [ ] 4.2 新增样本上限与读取失败报错的测试
- [x] 4.3 构建并运行 `ctest`
- [ ] 4.4 同步更新 `AGENTS.md`、`README.md`、`design.md` 并登记变更记录

## 状态备注（2026-10-23 核对）

- 已实现项经代码与现有回归核对；`addSample` 在无真实法兰反馈时仍会生成合成演示样本（2.1/2.2 未完成），
  `setTargetPose`/`clearTargetPose` 尚未发射状态信号（2.3 未完成），样本上限与读取失败专项测试仍待补（4.2）。
