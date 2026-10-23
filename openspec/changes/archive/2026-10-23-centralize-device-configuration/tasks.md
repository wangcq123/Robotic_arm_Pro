# Tasks

## 1. 统一配置加载

- [x] 1.1 抽取共享的配置文件查找与 YAML 读取工具，消除 `camera_controller` 与 `calibration_controller` 的重复实现
- [x] 1.2 实现优先级 env > QSettings > YAML > 默认，并提供带默认值与校验的读取函数
- [x] 1.3 配置缺失或非法时记录可定位提示

## 2. 设备参数接线

- [x] 2.1 `MachineController` 从 `device.yaml` 的 `robot` 段读取地址与端口，移除硬编码
- [x] 2.2 `ForceController` 读取力传感器参数与力值限制
- [x] 2.3 `PlanningController`/执行页读取并显示主轴转速等工艺参数
- [x] 2.4 确认相机与标定仍读取各自配置段且行为不变

## 3. 界面参数接线

- [x] 3.1 `UiMetricsProvider` 从 `ui.yaml` 读取设计基准与缩放范围
- [x] 3.2 点云点大小、轨迹线宽、曲线刷新频率等接入配置或明确保留默认
- [x] 3.3 确认 QML 缩放绑定与响应式布局不回归

## 4. 输入与路径安全

- [x] 4.1 对配方名、任务名做白名单校验，阻止路径穿越
- [x] 4.2 对端口、力值、转速等做范围校验
- [x] 4.3 校验失败发出错误且不产生越界写入

## 5. 验证与文档

- [x] 5.1 新增配置优先级、缺失回退与非法输入的测试
- [x] 5.2 构建并运行 `ctest`
- [x] 5.3 同步更新 `AGENTS.md`、`README.md`、`design.md` 并登记变更记录

## 验证记录（2026-10-23）

- 新增 `ConfigDocument` / `ConfigLoader`（`include/sanding_ui/config_loader.h`、`sanding_ui/src/config_loader.cpp`）。
- `tests/tst_workflow.cpp` 新增 `configPriorityAndDeviceParameters`、`configValidationAndFallback`、`configUiMetricsAndNameWhitelist`。
- `cmake --build build/stage3 -j4` 通过；`ctest --test-dir build/stage3 --output-on-failure` 全部通过（workflow、rsi）。
- 真实 EKI/力传感器通信仍不在本变更范围内；本次仅验证配置读取与校验。
