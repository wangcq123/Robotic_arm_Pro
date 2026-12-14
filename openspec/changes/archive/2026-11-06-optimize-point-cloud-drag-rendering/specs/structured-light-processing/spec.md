## ADDED Requirements

### Requirement: Bounded background interaction previews
系统 SHALL 在后台生成点云交互预览；连续鼠标事件只保留最新待绘姿态，严格限制显示点数和刷新提交频率，不改变实际输入、处理或导出点云。

#### Scenario: Burst of drag input
- **GIVEN** 大点云正在显示
- **WHEN** 连续提交大量拖动事件
- **THEN** 主线程不逐次重绘或编码，后台同时至多一个任务及一个最新待绘状态，界面事件循环保持响应

#### Scenario: Release the drag
- **GIVEN** 拖动期间使用有限点数的轻量预览
- **WHEN** 用户释放鼠标或取消拖动
- **THEN** 最终显示最新姿态的较细预览，旧轻量图像不能覆盖该结果，完整数据保持不变

#### Scenario: Reset or replace input
- **GIVEN** 旧点云或旧姿态的图像仍在生成
- **WHEN** 用户复位、切换点云、清空输入或显示二维相机图片
- **THEN** 旧图像不得覆盖当前输入或复位结果；不存在无限排队或析构后访问
