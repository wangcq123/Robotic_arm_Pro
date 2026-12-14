# 验证记录：校正标定样本真实性与上限

日期：2026-12-14
范围：软件离线验证。未连接真实相机、KUKA 控制器、PLC 或力传感器。

## 构建

```bash
cmake -S . -B build/qt515-verify \
  -DQt5_DIR=/home/wcq/anaconda3/envs/qt515/lib/cmake/Qt5 \
  -DCMAKE_PREFIX_PATH=/home/wcq/anaconda3/envs/qt515 \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build/qt515-verify -j4
```

结果：全部目标构建成功，无编译错误。仅有 Conda 目录遮蔽系统 `libEGL`/`libGL` 的既有告警。

## 自动化测试

```bash
ctest --test-dir build/qt515-verify --output-on-failure
```

结果：5/5 通过，110 个用例通过、2 个跳过（未提供 `SANDING_SAMPLE_PCD` 现场样件）。

| 测试 | 结果 |
|---|---|
| `workflow` | 53 通过，1 跳过 |
| `point_cloud` | 21 通过，1 跳过 |
| `grinding_target` | 13 通过 |
| `rsi` | 11 通过 |
| `eki` | 13 通过 |

新增与调整的用例：

- `calibrationSampleSourceAndLimits`：无有效法兰位姿时 `addSample()` 发出 `NO_REAL_POSE`
  且样本数为 0；`addDemoSample()` 生成的样本来源为 `synthetic` 且 `real=false`；
  手眼会话达到 `maxSamples` 后拒绝添加并发出 `TOO_MANY_SAMPLES`；
  `setTargetPose`/`clearTargetPose` 发出 `stateChanged`，重复清除不重复发信号。
- `calibrationTcpFlow`：TCP 结果断言 `orientationAvailable=false` 且 `orientationNote` 非空。
- 离线采集用例改为显式 `addDemoSample()`；真实反馈路径（`MachineController` 位姿）
  仍使用 `addSample()` 并保持来源 `feedback`。

## 界面检查

- `qmllint` 检查修改后的 `CalibrationDialog.qml`、`CalibrationPage.qml`：无语法错误；
  `Theme`/`UiMetrics` 等上下文属性未定义告警属预期。
- 三档分辨率（1024/1280/1920）布局回归随 `workflow` 测试通过，标定对话框步骤面板与
  输入面板高度检查保持通过。

## 限制

- 未验证真实 EKI/RSI 法兰位姿回传、真实相机标定板检测、`$TOOL`/`$LOAD` 下发。
- 结果仍为 `mode=demo`、`hardwareValidated=false`，不代表硬件验收。
