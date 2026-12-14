# 任务清单

> 完成并验证后再勾选；规格合并与归档在验收后单独执行。

## 1. 布局

- [x] 1.1 区域规划页改为左/中/右三段式，中央视图占满剩余高度（验收：三档宽度下截图核对）
- [x] 1.2 左栏：数据管理、分类显示、显示设置（含点大小 +/- 与视图状态）
- [x] 1.3 中央：工具栏（原始/处理/确认候选区域）、画布、浮动缩放/复位、HUD 与空状态
- [x] 1.4 右栏：概览 / 处理两个标签；概览含数据概览、处理阶段、规划输出；处理含算子流水线

## 2. 组件

- [x] 2.1 新增 `PanelSectionHeader`（分区标题）
- [x] 2.2 新增 `ProcessingStatBar`（比例条，未就绪显示占位）
- [x] 2.3 新增 `PointCloudOperatorEditor`，从 `PointCloudProcessingPanel` 抽出，支持可选内部滚动
- [x] 2.4 `PointCloudProcessingPanel` 增加 `showToolbar`，供区域页复用为编辑器容器
- [x] 2.5 全部新组件登记到 `qml.qrc`

## 3. 修正

- [x] 3.1 卡片操作按钮与目录按钮改为等分宽度，修正 1024 下中文标签被省略
- [x] 3.2 指标块改为自绘 `StatTile`，修正窄栏单位溢出
- [x] 3.3 噪声剔除口径改为 `voxelCount - denoisedCount`，不再复用间距样本数

## 4. 测试与验证

- [x] 4.1 `tst_workflow::uiLayouts` 适配标签页（切换 `rightTab` 后检查算子编辑区），三档尺寸全部通过
- [x] 4.2 旋转/缩放断言改为“视图控件位置不变”，不再依赖已移除的外层滚动容器
- [x] 4.3 Xvfb 截图核对 1024/1280/1920 的概览与处理标签
- [x] 4.4 无 QML 警告（binding loop / ReferenceError / 类型错误）

## 5. 文档

- [x] 5.1 `AGENTS.md` 变更记录（V1.14.6）与组件数量
- [x] 5.2 `README.md` 区域规划页说明
- [ ] 5.3 现场验收（真实点云、真实分辨率显示器）

> 2026-11-12 归档：布局规格增量已合并到 `openspec/specs/ui-control-console/spec.md`，本目录移入 `archive/`；
> 5.3 现场验收仍待办，不视为已完成。
