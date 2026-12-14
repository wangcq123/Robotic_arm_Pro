# 设计

RegionPlanningPage.qml 的 InspectionToggle 持续修改 selectRoi，MouseArea.onReleased 仅提交后台选择，未退出模式。改为 ActionButton，点击设置 selectRoi=true，保持该属性为轻量视图交互状态。

释放时先保存本次是否框选，再清除 selectRoi 并结束预览交互，满足尺寸门限后沿用 CameraController.selectPointCloudRoi；后台仍在 QtConcurrent 中计算，当前输入版本判断和 PerceptionController 回填逻辑不变。取消、隐藏页面、输入变更及不可用状态清除模式；普通拖动和 Shift 平移不受影响。按钮高亮、十字光标和视图提示反馈当前状态。

测试在已有真实 App.qml 三档布局回归中点击按钮、框选、再次拖动，断言仅提交一次且随后恢复旋转；单击/小框、空区域失败、取消或页面切换不保留模式。对比原始快照、ROI 次数、视角和参数；完成后恢复原测试配置以保留后续断言。构建、CTest、qmllint 和 Qt Creator 构建目录同步，验证均为离线。
