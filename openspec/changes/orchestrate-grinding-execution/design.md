# V1.32 自动打磨执行闭环

## Context

ExecutionController 仍有演示流程，grinding_execution_loop 尚需与真实反馈和安全许可协调。 集成前置条件见[V1.29](../integrate-grinding-workflow-stages/proposal.md)、[V1.30](../adapt-kuka-controller-engineering/proposal.md)、[V1.31](../connect-force-spindle-drivers/proposal.md)。前置交付缺失时可使用明确标识的模拟输入评审接口。

## Goals / Non-Goals

输入为同版预检包、非接触验收、独立接触授权及新鲜反馈，输出为逐段执行记录与中断快照。排除无人值守恢复、绕过联锁或本次真实加工。

## Decisions

执行状态机绑定任务、操作号、轨迹摘要和唯一控制权。安全撤销优先于一般命令，实际完成证据驱动进度。中断快照原子保存并与当前设备核对。

1. **核验启动条件**。急停、门、通信、夹紧、力值或工具条件未知时，拒绝请求并列明条件，演示或非接触记录不能批准接触。
2. **推进多目标任务**。收到接受、重复、错序和完成反馈时，仅匹配当前操作的完成证据推进一次，最后目标已发送不算完成。
3. **处理工艺异常**。失触、超力、主轴异常或通信中断时，进入评审过的停止处理，未确认前持续锁定且不自动重发。
4. **恢复中断**。断电后重开任务时，展示最后确认段和实际设备差异，未重新核对、预检及授权不得续跑。

## Lifecycle

C++ 控制器协调，QML 仅负责交互和呈现。耗时离线处理使用 QtConcurrent 与 QFutureWatcher，按任务、来源版本与请求号提交。切页或切换任务取消相关显示请求，迟到结果丢弃。设备通信使用专用线程或独立进程，界面销毁不解除停止确认责任。

## Risks / Trade-offs

配置通过 ConfigLoader、QSettings 或受控档案解析并校验单位、范围与版本。缺少判据时保留未知状态。真实运动默认关闭，SafetyController 统一处理急停、门、通信、力值和短期许可，禁止从离线结果继承真实许可。本提案不调整设备限值。

## Migration Plan

旧结果缺少必要证据时只读展示并标明缺项。回退时停用新增入口，撤销派生确认，保留原始记录。

## Validation

逐项核对[任务](tasks.md)与[规格](specs/supervised-grinding-execution/spec.md)，记录输入版本、预期、实测、失败原因和复验范围。模拟回放、设备只读核对和现场结论分别留证，未执行项不得标为通过。
