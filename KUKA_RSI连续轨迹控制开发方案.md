# KUKA RSI 连续轨迹控制方案索引

该需求按项目 OpenSpec 方式维护，完整提案、架构设计、可验证行为规格和逐阶段开发任务见：

- [Proposal：范围、非目标与风险](openspec/changes/add-kuka-rsi-trajectory-control/proposal.md)
- [Design：代码分析、架构决策与现场待确认项](openspec/changes/add-kuka-rsi-trajectory-control/design.md)
- [Tasks：P0–P6 阶段分解及验收清单](openspec/changes/add-kuka-rsi-trajectory-control/tasks.md)
- 规格增量：[`rsi-communication`](openspec/changes/add-kuka-rsi-trajectory-control/specs/rsi-communication/spec.md)、[`joint-trajectory`](openspec/changes/add-kuka-rsi-trajectory-control/specs/joint-trajectory/spec.md)、[`robot-motion-safety`](openspec/changes/add-kuka-rsi-trajectory-control/specs/robot-motion-safety/spec.md)、[`workflow`](openspec/changes/add-kuka-rsi-trajectory-control/specs/workflow/spec.md)、[`device-configuration`](openspec/changes/add-kuka-rsi-trajectory-control/specs/device-configuration/spec.md)

目标信息：KR C5、KSS 9.2.2、上位机连续轨迹控制。RSI 选件版本/授权、机器人系统产品全称、设备协议和现场安全输入仍待核实。

当前状态：离线核心（协议、轨迹、会话、独立运行进程与 loopback 模拟、真实许可隔离）**已实现并通过离线回归**；真实运动默认关闭，P0 现场确认、P5 机器人端工程与 P6 笛卡尔扩展尚未完成。现场 RSI 版本/授权、机器人系统产品全称、设备协议和安全输入仍需核实。后续以 change 目录中的文件作为唯一维护来源。
