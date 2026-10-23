# Design: 接通安全联锁

## Context

`safety_controller.h` 已定义状态量（`m_safetyDoorClosed`、`m_estopReleased`、`m_teachModeActive`、`m_activeAlarms`、`m_safetyLevel`）与信号，但没有任何写入路径；500ms 监视定时器为空。`WorkflowController::safetyReady()` 直接拼接默认值，因而恒为 true。`ExecutionController::emergencyStop()` 只改字符串，不通知安全控制器。`alarm.yaml` 已存在但无人读取。

本变更遵循 AGENTS.md 第 6 节：急停、安全门、通信状态与力值必须参与联锁，不得绕过 SafetyController。

## Goals / Non-Goals

**Goals:**
- 让安全状态可被真实设置并有来源。
- 从配置加载报警定义并管理活动报警。
- 让工作流与执行真正依赖安全状态。

**Non-Goals:**
- 不实现机械臂 EKI/RSI 通信本身（通信状态由外部接口喂养）。
- 不启用真实运动下发；本变更只建立联锁。
- 不实现力传感器的真实数据采集，只定义力值输入与联锁接口。

## Decisions

### Decision: 安全状态由显式接口设置
为门、急停、示教、通信、力值提供 setter/slot，并统一在变更时发出信号。状态来源（硬件 IO、通信层或演示）由调用方负责，安全控制器不假设具体硬件。

替代方案：在安全控制器内部直接读取硬件。可使控制器承担过多职责且难以测试，不采用。

### Decision: 报警定义从 alarm.yaml 加载
启动时解析报警定义到内存映射，用于校验代码、提供等级与建议。加载失败应报错并使用安全默认（按未知报警处理为较高等级），不得静默。

### Decision: 联锁集中在 safetyReady 与门禁入口
`WorkflowController` 通过 `SafetyController` 查询就绪状态，所有关键步骤入口统一校验。执行控制器的急停/退刀调用安全控制器，形成闭环。

替代方案：在各处分散判断。容易遗漏且违反“不得绕过 SafetyController”，不采用。

### Decision: 报警确认与复位分离
确认仅标记已读，报警保持活动并继续参与门禁；只有安全条件恢复后显式复位才清除报警。
相比“确认即移除”，该策略避免操作员在危险条件仍存在时通过确认恢复执行。

### Decision: 通信中断与力超限进入安全状态
由外部通信层在中断时调用安全控制器进入安全状态；力值超限由力控输入触发报警。二者都表现为 `safetyReady()==false`，从而阻断推进。

### Decision: 真实输入时效
真实状态通道记录最近一次新鲜输入时间；超过配置期限未更新时视为过期，撤销真实运动许可并记录提示。
演示通道不参与时效判断，避免离线测试依赖定时喂入。

## Risks / Trade-offs

- 引入门禁后，演示流程可能在安全未就绪时被拒绝，需保证默认安全状态与测试初始化正确。
- 状态来源未定时，接口需要清晰文档，避免各控制器各自维护一份状态。
- 报警等级与恢复策略需与 `alarm.yaml` 定义一致，防止“确认后仍阻断”或“严重报警被误清除”。
