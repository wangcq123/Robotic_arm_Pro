# Proposal: 修复相机后端生命周期与并发访问

## Why

相机控制器在运行时切换品牌时存在 use-after-free 竞态：`setVendor` 调用 `disconnectCamera()`，但连接任务进行中 `disconnectCamera()` 会提前返回，随后仍重建并替换后端，而被后台任务引用的旧后端对象被销毁。此外采集、加载、保存可并发访问同一后端，参数修改也与采集并发写入，存在数据竞争。这些问题会在真实硬件操作中导致崩溃或设备状态错乱。

## What Changes

- 运行时切换品牌改为串行化：存在在途连接任务时等待其结束，或拒绝切换并给出明确提示。
- 同一后端的连接、采集、加载、保存操作互斥，冲突请求被拒绝或排队。
- 后端创建失败时显式发射错误；无可用后端时所有相机操作返回明确错误。
- 对曝光、增益、端口等输入做范围校验。

## Capabilities

### New Capabilities
- 无（本变更不引入新能力）

### Modified Capabilities
- `camera-acquisition`: 修改“运行时切换相机品牌”与“相机操作异步执行”的行为，新增“后端操作串行化”“后端创建失败显式报错”“相机参数输入校验”需求。

## Impact

- 代码：`sanding_ui/src/camera_controller.cpp`、`include/sanding_ui/camera_controller.h`，可能涉及 `camera_backend.h` 接口约定。
- 测试：`tests/tst_workflow.cpp` 的 `cameraVendorSelection` 需扩展并发与失败路径。
- 风险：切换品牌的用户操作可能由“立即生效”变为“等待或提示”，属可接受的可用性权衡。
