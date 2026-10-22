# Design: 集中设备与界面配置

## Context

配置查找逻辑目前在 `camera_controller.cpp` 与 `calibration_controller.cpp` 中逐字重复；`device.yaml` 的 `robot`、`force_sensor`、`spindle` 段和 `ui.yaml`、`alarm.yaml` 均无人读取。`MachineController` 头文件中硬编码 `192.168.1.100:54600`，`RecipeManager` 直接把名称拼进路径。

现有约束：参数进 config 或 QSettings；不硬编码设备地址、路径与工艺参数；外部输入必须校验。

## Goals / Non-Goals

**Goals:**
- 提供单一配置加载入口与明确的优先级。
- 让机器人、力控、主轴、UI 参数真正来自配置。
- 对配置与路径输入做校验，消除路径穿越。

**Non-Goals:**
- 不实现真实机械臂、力传感器或主轴通信。
- 不改变相机/标定的既有配置段语义。
- 不强求热重载；配置在启动或显式刷新时加载。

## Decisions

### Decision: 抽取统一的配置工具
将重复的 `findConfigFile` 与 YAML 读取抽取为共享工具（如配置加载器），并提供带默认值与校验的读取函数。相比在多个控制器各写一遍，集中后可统一错误处理与优先级。

### Decision: 优先级 env > QSettings > YAML > 默认
一致地应用于所有参数，避免不同模块各自为政。安全默认值在配置缺失时使用，并记录提示。

替代方案：只读 YAML。无法覆盖现场临时调整与用户选择持久化，不采用。

### Decision: 名称白名单
配方名、任务名只允许字母、数字、下划线与连字符，拼接前校验。相比仅做 `..` 过滤，白名单更可靠。

### Decision: 界面参数容错
`ui.yaml` 在原型/离屏测试环境可能缺失，此时回退到内置默认，保证 QML 加载测试仍可运行。

## Risks / Trade-offs

- 默认值与现状不一致会导致现场行为突变，需要逐项比对现有硬编码常量。
- 抽取工具时若引入单例或全局状态，可能影响测试隔离；优先使用无状态纯函数。
- `ui.yaml` 接线涉及 `UiMetricsProvider` 与 `App.qml`，需确保缩放绑定仍可响应窗口变化。
