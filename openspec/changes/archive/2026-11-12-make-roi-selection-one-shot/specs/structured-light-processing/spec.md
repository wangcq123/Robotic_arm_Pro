## ADDED Requirements

### Requirement: 一次性 ROI 框选入口
系统 SHALL 用普通按钮触发一次 ROI 框选；鼠标释放后立即恢复拖动调节，不等待后台结果。

#### Scenario: 框选后拖动
- GIVEN 有有效点云且允许交互
- WHEN 点击框选按钮并拖出矩形后松开
- THEN 提交一次 ROI 请求并退出框选；再次拖动旋转视图，Shift 拖动平移，不重复提交 ROI。

#### Scenario: 无效操作或取消
- GIVEN 框选按钮已触发
- WHEN 单击、框过小、交互取消、离开页面或输入变为不可用
- THEN 退出框选并恢复普通拖动；无有效矩形时不提交 ROI，后台选择失败也不自动重新进入框选。
