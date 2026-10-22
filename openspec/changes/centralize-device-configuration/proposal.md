# Proposal: 集中设备与界面配置

## Why

AGENTS.md 要求“可配置参数必须进入 config 或 QSettings，不得硬编码设备地址、路径和工艺参数”，但当前只有相机与标定段真正读取了 `device.yaml`；机器人连接地址仍硬编码 `192.168.1.100:54600`，力传感器与主轴段无人读取，`ui.yaml` 与 `alarm.yaml` 完全未被加载，界面中还存在主轴转速、模型路径等硬编码。这导致配置与实际行为不一致，现场改参必须重新编译。

## What Changes

- 统一配置加载路径与优先级（环境变量 > QSettings > YAML > 安全默认），并抽取重复的配置查找逻辑。
- 机器人、力传感器、主轴参数从 `device.yaml` 读取，移除硬编码地址与参数。
- UI/渲染参数从 `ui.yaml` 读取，替换界面中的硬编码转速、缩放基准与渲染参数。
- 对配置与用户文件路径做合法性校验，防止非法值与路径穿越。

## Capabilities

### New Capabilities
- `device-configuration`: 统一的配置加载、优先级、校验与路径安全。

### Modified Capabilities
- 无（相机与标定现有行为保持不变，仅复用统一加载工具）

## Impact

- 代码：`main.cpp`、`machine_controller.*`、`force_controller.*`、`planning_controller.*`、`ui_metrics_provider.h`、`camera_controller.cpp`、`calibration_controller.cpp`、`recipe_manager.cpp`。
- 配置：`build/config/{device,ui,alarm}.yaml` 成为权威来源。
- 测试：新增配置加载与非法输入的测试。
- 风险：读取配置失败时的默认值需与现状一致，避免现场行为突变。
