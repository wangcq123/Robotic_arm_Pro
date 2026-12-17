# V1.22 力控、主轴与任务执行

## 7. 开发与验收

编号对应[规格](specs/grinding-execution-loop/spec.md)。离线控制/记录逻辑已实施并通过专项回归；未接入真实设备或执行真实运动。

- [x] 7.1 接入力传感器。`processForceFrame` 处理六维载荷零点/重力/坐标补偿并报告原始与补偿量、单位与时延；断线/坏帧/非有限/单位错误/过期失效时 `valid=false` 且补偿量为 NaN（不以零力替代）。回归 `forceSensorProcessing`。
- [x] 7.2 验证力控边界。`evaluateForceControl` 报告跟踪偏差；失触、超力、补偿越界、跟踪超差、无效反馈触发批准停止策略并锁定，停止策略未批准时拒绝/锁定。回归 `forceControlEnvelopeStopsAndLocks`。
- [x] 7.3 核验主轴反馈。`checkSpindleForContact` 在实际转速未达、反馈过期、驱动报警、单位/转速非法时禁止进入接触段，报告目标/实际差值及原因；正常新鲜达标才允许。回归 `spindleFeedbackGatesContact`。
- [x] 7.4 复核真实许可。`requestRealStart/validateRealRunning/resetRealPermit` 对急停/门/夹紧/通信/力值/工具/主轴任一未知或不满足及预检未通过拒绝启动；运行中失效撤销许可进入故障并要求停止；复位不自动启动，需重新显式申请。回归 `realPermitReviewAndFault`。
- [x] 7.5 按反馈执行。`applyJobFeedback` 仅接受当前任务/操作/段号匹配的接受与带完成证据的完成反馈推进进度，记录实际段号与工艺数据；重复接受/重复反馈/错序/错任务/无完成证据/拒绝均忽略不推进。回归 `jobProgressMatchingFeedback`。
- [x] 7.6 处理执行中断。`recoverExecutionAfterInterruption` 显示最后确认段与设备报告差异，要求停止确认、实际状态与工件核对、同版重新预检及新当次授权；不满足阻止继续，齐备也仅要求人工显式恢复且 `autoResumed=false`。回归 `interruptionRecoveryNotAutoResume`。
- [x] 7.7 独立验收接触加工。`signContactAcceptance` 要求独立非接触记录、当次授权、接触试验与异常停止证据、人员/日期/范围；缺证据不标生产可用，跟踪超差或异常停止独立记录失败原因，通过范围记录 `productionReady` 且 `hardwareValidated=false`。回归 `contactAcceptanceIndependentRecord`。

## 回归与交付

- [x] 7.8 新增 `tests/tst_grinding_execution_loop.cpp` 9 项覆盖力处理/力控停止、主轴门禁、真实许可故障复位、反馈推进、中断恢复、接触验收独立性；`ctest` 13/13（196 通过、2 跳过），`qmllint` 既有界面检查通过；离线逻辑不等于真实力控/主轴/接触加工验收。
- [x] 7.9 同步文档并合并主规格 `openspec/specs/grinding-execution-loop/`、归档 change；未决项：真实力传感器/主轴/机器人执行接线与现场接触验收（需独立授权与安全评审），当前未执行真实运动保持默认关闭、`hardwareValidated=false`。
