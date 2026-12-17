# V1.17 工件定位与工具姿态

## Context

CalibrationController 已区分样本来源与设备确认，四点法无法单独确定工具姿态。 依赖[打磨工艺路径生成](../implement-grinding-process-path-planning/proposal.md)。上游未完成时只允许使用标识清晰的离线夹具数据验证接口。

## Goals / Non-Goals

输入为工件局部接触路径，输出为基座系 TCP 与法兰位姿序列。不包含自动多视角采集和通用 CAD 配准。

## Decisions

固定夹具先行。统一用 T_A_B 将 B 映到 A，T_base_tcp = T_base_work × T_work_contact × T_contact_tcp，法兰再右乘工具变换的逆。眼在手上使用采集时法兰，眼在手外使用固定外参。内部用单位四元数保持相邻符号连续，仅在边界转换控制柜角度。

数据流按[任务](tasks.md)中的业务顺序组织。输入快照携带任务、来源、单位和依赖版本。成功结果绑定输入摘要，失败记录具体阶段、对象与原因。上游修改即撤销依赖确认，历史证据保留原版本，禁止复用旧通过状态。

## Lifecycle

C++ 控制器协调，QML 只展示和提交请求。耗时离线计算用 QtConcurrent::run 和 QFutureWatcher 回到主线程，按请求号与依赖版本提交。切换任务或销毁时取消并丢弃迟到结果。设备通信保持在专用线程或独立进程，周期控制不进入通用线程池。

## Risks / Trade-offs

路径跨角度表示边界时需覆盖“验证姿态转换”场景。配置沿用 ConfigLoader、QSettings 和受控配方，校验单位、范围和版本。缺少判定依据时不放行。真实运动默认关闭，SafetyController 统一核验急停、门、通信与力值，未知或过期即撤销许可。本文不改变设备限值。

## Migration Plan

保留原演示入口的明确标识，新增结果使用独立版本；旧文件缺关键字段时只读查看或拒绝。回退时禁用新入口并使下游确认失效，不自动降级为演示成功。

## Validation

逐条执行[行为规格](specs/grinding-tool-poses/spec.md)，以输入快照、预期值、实际值及拒绝原因形成证据。离线回归不构成现场验收。 阈值来源与交接条件见[总计划](../../roadmap.md)。
