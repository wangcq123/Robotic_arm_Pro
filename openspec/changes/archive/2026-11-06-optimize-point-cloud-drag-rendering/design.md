# Context

CameraController::renderPointCloudPreview 当前同步做中心、边界和绘图三轮遍历，按 floor(total/500000) 采样后调用 setPixelColor，并在主线程生成 data URL。两个页面每个 positionChanged 都直接调用。相机操作已有独立 QFutureWatcher 门闩，预览应与设备任务分离。

# Decisions

1. 仍复用 CameraController 与现有 Image/data URL，不引入新框架或图像提供器。预览使用自己的 QTimer、单线程 QThreadPool、QFutureWatcher 和不可变共享显示缓存，避免在全局相机/处理/STEP 队列后排队，后台任务不捕获 Controller。
2. 缓存按输入快照创建，后台校验有限点、计算中心和固定包围球，严格限制缓存点数；数据版本匹配才复用。投影与像素写入使用 QRgb/scanLine，编码在同一后台任务完成。
3. 鼠标事件仅累计最新姿态并请求刷新；同时最多一个工作任务和一个待绘状态。定时器限制启动频率，避免每个事件都启动任务。持续拖动允许发布同一代已完成帧，之后处理最新姿态，避免饥饿。
4. begin/endPointCloudInteraction 控制交互画质；拖动上限默认 5 万点、640×480，停止后最多 50 万显示点、960×720。实际点云、处理统计和导出不变。ui.yaml 配置帧率及两个点数上限，校验范围与交叉约束。
5. 数据切换、画质切换、点大小改变、复位和二维图片使旧任务失效并设置协作取消令牌；释放和复位必须最终显示最新完整预览。清空/析构停止定时器、取消任务，析构等待后台结束。
6. 图像仍通过 frameSource 更新。两页都启用 Image 异步解码。只暴露 C++/Qt 属性用于等待预览就绪及验证统计，不将内部性能细节放入产品流程。

# Validation

先记录旧实现 60 万点连续请求耗时与重绘次数。增加大点云突发请求/主线程心跳、点数限制、最新姿态、复位/释放、原始/处理切换、二维图像与销毁回归；更新真实鼠标测试为等待后台最终帧。当前 checkout 的 pointcloud 完整构建/CTest、Qt Creator stage3 程序构建、qmllint、Xvfb 三档回归；不连接设备或运动。
