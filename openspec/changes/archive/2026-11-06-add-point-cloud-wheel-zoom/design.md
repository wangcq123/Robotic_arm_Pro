# Context

`ScanPage` 和 `RegionPlanningPage` 的预览 MouseArea 只处理左/中键按下、位移和双击，调用 `CameraController.rotatePointCloud` / `resetPointCloudView`。`CameraController` 以 `m_pointCloudYaw` / `m_pointCloudPitch` 保存视角，预览由单线程后台任务 `buildPointCloudPreview` 投影并用固定包围球拟合（`scale = 0.46 * min(w,h) / radius`），没有缩放状态。区域页外层是 ScrollView，滚轮默认用于翻页。Qt 5.15.15 的 `QQuickMouseArea` 提供 `wheel(QQuickWheelEvent *)` 信号，`Robot3DView.qml` 已用 `onWheel` 做 3D 视图缩放。Qt 5.15 的 QtTest 没有 `mouseWheel`，QML 回归需直接向窗口发送 `QWheelEvent`。

# Decisions

- 复用现有 `CameraController` 视角状态与后台预览管线，不新增模块、线程或设备接口。
- 新增 `Q_INVOKABLE void zoomPointCloud(double wheelDelta)`：按 `angleDelta.y` 符号乘固定步进 1.15（向上放大、向下缩小），限幅 `[0.2, 8.0]`；非有限值、非点云视图、无预览点云时忽略；倍率未变化时不提交重绘。
- `m_pointCloudZoom` 与 yaw/pitch 同属视角状态：新点云加载/预览切换处与 yaw/pitch 一起复位为 1.0，`resetPointCloudView()` 复位为 1.0；`pointCloudPreviewStatistics()` 暴露 `zoom` 供回归和诊断。
- 预览渲染把 `zoom` 透传到 `buildPointCloudPreview`，`scale = 0.46 * min(w,h) / radius * zoom`；缓存只保存归一化点，与倍率无关，缩放无需重建缓存；`PreviewResult` 携带 `zoom`，在 `finishPointCloudPreview` 记录已渲染倍率。
- 连续滚轮沿用现有 `m_previewPending` 合并与 `m_previewFps` 限频；若当前处于拖动交互（`m_previewInteractive`），缩放自动复用轻量预览，松手后由既有 `endPointCloudInteraction` 恢复较细预览；不新增定时器或状态机。
- QML 两页 MouseArea 增加 `onWheel`：仅在 `pointCloudView` 时调用 `zoomPointCloud`，并置 `wheel.accepted = true` 阻止 ScrollView 翻页；提示统一为"左键或中键拖动旋转 · 滚轮缩放 · 双击复位"。
- 缩放仅改变显示投影，不代表真实测量、定位或机器人运动；真实运动仍默认关闭。

# Validation

- C++ 单元回归：放大/缩小改变 `frameSource` 与统计 `zoom`、上下限饱和后不再变化、复位回到初始图像、非有限输入忽略、原始/处理快照与流程确认不变。
- 真实 QML 页面回归：对两页发送 `QWheelEvent`，验证图像变化、区域页 `contentY` 不变、原始/处理快照不变、二维相机图片下不缩放；三档布局回归 + qmllint + 构建 + CTest；不访问真实设备。
- 说明验证边界：仅软件显示行为，现场设备与真实运动未验收。
