# Context

`ScanPage` 和 `RegionPlanningPage` 的 MouseArea 均限定 Qt.MiddleButton。前者仅在 pointCloudView 时启用；后者没有该条件且嵌在 ScrollView 内，没有 preventStealing。旋转调用 CameraController.rotatePointCloud，已有后端会重绘 PNG 预览。

# Decisions

- 复用现有两处 MouseArea 和 C++ 预览接口，不新增设备或算法模块。
- 接受 LeftButton | MiddleButton，onPositionChanged 仅在 pressed 时提交两帧坐标增量，启用 preventStealing。
- 两页都以 pointCloudView 限定启用，使用按下/释放光标和相同操作提示。
- 旋转与复位只操作视角；不改变点云快照、处理状态、流程确认或文件数据。
- 在现有真实 QML 页面测试中发送按下、移动、释放和双击事件；比较实际 frameSource，验证三档尺寸、原始/处理结果以及区域滚动位置。后台处理与生命周期保持现有实现。

# Validation

先用左键拖动测试复现旧实现不更新图像，再修正并验证左/中键、双击、悬停及滚动抓取。执行当前 checkout 的构建、CTest、qmllint 和 Xvfb 页面回归，不访问真实设备。
