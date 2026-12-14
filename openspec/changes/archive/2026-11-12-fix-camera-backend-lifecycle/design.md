# Design: 修复相机后端生命周期与并发访问

## Context

`CameraController` 以 `std::unique_ptr<ICameraBackend> m_backend` 持有后端，并通过 `QtConcurrent::run` + `QFutureWatcher` 异步执行连接、采集、加载、保存。当前实现存在两类问题：

- `setVendor()` 先调用 `disconnectCamera()`，后者在 `m_connectWatcher.isRunning()` 时直接返回；`setVendor()` 随后仍调用 `buildBackend()` 替换 `m_backend`，而连接 lambda 仍捕获 `this` 并使用旧后端。
- 加载/保存只检查自身 watcher，不检查采集 watcher；参数修改在 UI 线程写后端配置，与采集线程并发。

## Goals / Non-Goals

**Goals:**
- 消除后端替换的 use-after-free 与多 watcher 并发访问。
- 后端创建失败与无后端时显式报错。
- 对关键相机参数做输入校验。

**Non-Goals:**
- 不实现 RVC 曝光/增益的 SDK 真实下发（现有 stub 保持，另行提案）。
- 不改动相机后端抽象接口的设计方向。
- 不引入真实机械臂或安全相关行为。

## Decisions

### Decision: 用统一的“操作中”门闩保护后端
引入一个操作状态/互斥（如 `QMutex` 保护 `m_backend` 的使用与替换，或统一的忙碌标志），所有引用 `m_backend` 的后台 lambda 在进入前获取保护，替换后端前确保无在途任务。相比分散检查各 watcher，统一门闩更不易遗漏。

替代方案：逐个补全 watcher 检查。缺点是新操作类型增加时容易再次遗漏。

### Decision: 品牌切换采用“等待或拒绝”
`setVendor` 在检测到在途任务时，选择等待其结束或拒绝切换，而不是静默继续。等待可能短暂阻塞 UI，故优先采用等待并配合状态提示，或直接拒绝并提示用户稍后重试。

替代方案：异步排队切换。实现更复杂，收益有限，暂不采用。

### Decision: 参数校验在控制器入口完成
在 `setExposureTime`、`setGain`、`setIpAddress`、`setPort` 等 setter 中校验范围，非法值不写入成员也不持久化。

## Risks / Trade-offs

- 加锁范围若过大可能影响采集吞吐；应将锁的粒度限制在后端引用与替换，而非整个采集过程。
- 品牌切换由立即生效改为等待/拒绝，可能影响既有操作习惯，需要在界面给出清晰反馈。
- `setVendor` 与连接任务的等待存在死锁风险，需避免在持锁时等待后台任务。
