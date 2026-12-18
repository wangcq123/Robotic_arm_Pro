# V1.28 定时轨迹仿真与预检界面

## Context

timed_grinding_preview 提供播放器与报告，仿真页缺少同一时间轴上的模型、曲线和问题定位。 集成前置条件见[V1.24](../integrate-offline-grinding-pipeline/proposal.md)、[V1.26](../animate-kr210-joint-model/proposal.md)、[V1.27](../manage-grinding-collision-scenes/proposal.md)。前置交付缺失时可使用明确标识的模拟输入评审接口。

## Goals / Non-Goals

输入为最终定时轨迹、碰撞场景、模型与报告，输出为可复现的离线仿真记录。排除驱动设备或发放运动许可。

## Decisions

以轨迹时间为唯一采样基准，复用 TimedTrajectoryPlayer。显示抽样与完整预检序列分离，报告绑定最终轨迹、工具、场景和限值摘要。

1. **联动播放**。载入已复核路径时，同一时间对应相同模型、关节曲线与段号，轨迹摘要不变。
2. **区分工艺阶段**。路径含进退刀与绕行时，分色及文字标明段类型，显示实际定时结果，未知工时留空。
3. **定位失败**。最终插补越限或碰撞时，跳至违规时间并展示约束、轴或对象对，不能确认通过。
4. **撤销旧报告**。工具、限值或场景版本改变时，说明摘要差异，关闭页面后旧请求不刷新界面。

## Lifecycle

C++ 控制器协调，QML 仅负责交互和呈现。耗时离线处理使用 QtConcurrent 与 QFutureWatcher，按任务、来源版本与请求号提交。切页或切换任务取消相关显示请求，迟到结果丢弃。设备通信使用专用线程或独立进程，界面销毁不解除停止确认责任。

## Risks / Trade-offs

配置通过 ConfigLoader、QSettings 或受控档案解析并校验单位、范围与版本。缺少判据时保留未知状态。真实运动默认关闭，SafetyController 统一处理急停、门、通信、力值和短期许可，禁止从离线结果继承真实许可。本提案不调整设备限值。

## Migration Plan

旧结果缺少必要证据时只读展示并标明缺项。回退时停用新增入口，撤销派生确认，保留原始记录。

## Validation

逐项核对[任务](tasks.md)与[规格](specs/timed-simulation-console/spec.md)，记录输入版本、预期、实测、失败原因和复验范围。界面按三档宽度验证，预览和交互不得改变规划数据。
