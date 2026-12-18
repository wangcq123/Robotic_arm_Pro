# V1.34 系统联调、性能与现场验收

## Context

已有离线测试和验收记录结构，目标机压力数据、独立样件与现场签署仍不齐全。 集成前置条件见[V1.29](../integrate-grinding-workflow-stages/proposal.md)、[V1.30](../adapt-kuka-controller-engineering/proposal.md)、[V1.31](../connect-force-spindle-drivers/proposal.md)、[V1.32](../orchestrate-grinding-execution/proposal.md)、[V1.33](../present-grinding-quality-reports/proposal.md)。前置交付缺失时可使用明确标识的模拟输入评审接口。

## Goals / Non-Goals

输入为各阶段版本清单、测试集、现场审批与独立测量结果，输出为分项验收矩阵、遗留风险和限定范围的发布结论。排除统一放行全部设备、自动部署或代签验收。

## Decisions

按离线、只读、非接触、接触、独立计量分层。每项保留评审阈值、环境、版本、证据位置、责任角色和结论，版本变化触发受影响项复验。

1. **核对样本独立性**。正负样本未标注或与调参批次重叠时，标记不可验收，分别保留检出、误报、距离、连续性和修正量。
2. **评估目标机性能**。冻结点数、压力负载和测量时长时，与事先批准的阈值逐项对照，缺项或超标不通过。
3. **分级验收**。只有软件测试或非接触记录时，保留独立未验收状态，现场试验要求当次授权。
4. **审查发布范围**。更换工程、设备或工具版本时，列出失效条目和待复验清单，未解除阻断不得发布对应能力。

## Lifecycle

C++ 控制器协调，QML 仅负责交互和呈现。耗时离线处理使用 QtConcurrent 与 QFutureWatcher，按任务、来源版本与请求号提交。切页或切换任务取消相关显示请求，迟到结果丢弃。设备通信使用专用线程或独立进程，界面销毁不解除停止确认责任。

## Risks / Trade-offs

配置通过 ConfigLoader、QSettings 或受控档案解析并校验单位、范围与版本。缺少判据时保留未知状态。真实运动默认关闭，SafetyController 统一处理急停、门、通信、力值和短期许可，禁止从离线结果继承真实许可。本提案不调整设备限值。

## Migration Plan

旧结果缺少必要证据时只读展示并标明缺项。回退时停用新增入口，撤销派生确认，保留原始记录。

## Validation

逐项核对[任务](tasks.md)与[规格](specs/integrated-grinding-acceptance/spec.md)，记录输入版本、预期、实测、失败原因和复验范围。模拟回放、设备只读核对和现场结论分别留证，未执行项不得标为通过。
