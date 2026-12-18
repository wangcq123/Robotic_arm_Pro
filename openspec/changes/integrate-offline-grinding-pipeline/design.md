## Context
PlanningController 提供 generateToolPoses、generateJointPath，WorkflowController 的确认仅面向演示。复用现有算法和目标版本。
## Decisions
从当前离线路径依次计算工具姿态和连续关节，按段关联目标及工具。读取有界场景与限值配置，后台先检查碰撞，必要时仅绕行空行程，复核结果后按周期定时，再检查最终插补并绑定报告。拒绝缺配置和过期结果。参数显式输入，不假定设备额定值。
## Lifecycle
QtConcurrent 与 QFutureWatcher 在主线程提交快照结果。取消、换任务或依赖变化丢弃旧结果。界面只发请求与显示，SafetyController 许可保持独立。
## Validation
以[参数快照](config.md)和[验收矩阵](acceptance.md)为准。起始构型至首个姿态、进刀、接触、退刀、转场均纳入检查。进退刀方向与法向平行时沿用相邻接触参考系，缺失时拒绝生成。有效绕行点必须原样进入定时与最终插补检查。报告绑定输入摘要及工艺、工具、场景、限值和算法版本。

离线样例验证成功、缺项、取消、重算、模拟隔离和演示兼容，运行 CTest 及三档布局。现场试验另行授权。
