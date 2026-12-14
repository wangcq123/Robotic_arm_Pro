# 设计：区域规划页控制台化改版

## 1. 当前代码依据

- `sanding_ui/qml/pages/RegionPlanningPage.qml`：`ScrollView` 纵向排列 `PageHeader`、220 设计的点云卡、`PointCloudProcessingPanel`、`MetricCard` 行、统计文本、规划参数与确认按钮。
- `sanding_ui/qml/components/PointCloudProcessingPanel.qml`：工具栏 + 算子编辑器。
- `CameraController`：`frameSource`、`beginPointCloudInteraction`、`rotatePointCloud`、`zoomPointCloud`、`resetPointCloudView`、`pointCloudPointSize`、`showRawPointCloud`。
- `PerceptionController`：`inputSource`、`statistics`、`pipeline`、`operatorCatalog`、`statusMessage`、`filteredPointCount`、`coverageRatio`、`meanPointSpacing`。
- `tests/tst_workflow.cpp::uiLayouts`：三档尺寸下检查控件不溢出、旋转/缩放不改变视图状态与流程步骤。

## 2. 布局结构

```
PageHeader
RowLayout（fillHeight）
├── 左栏 TechCard（preferred = max(184, 16% 页宽)，min 176，max 232）
│   └── ScrollView：数据管理 / 分类显示 / 显示设置
├── 中央 TechCard（fillWidth + fillHeight，min 0）
│   ├── 工具栏：视图说明 + 原始点云 / 处理结果 / 确认候选区域
│   ├── 画布：Image + MouseArea + 浮动视角按钮 + HUD + 空状态提示
│   └── （无底部条，规划输出移至右栏）
└── 右栏 TechCard（preferred = max(292, 25% 页宽)，min 276，max 344）
    ├── 标签按钮：概览 / 处理
    └── StackLayout
        ├── 概览 ScrollView：数据概览（2×2 StatTile）/ 处理阶段 / 规划输出
        └── 处理 ScrollView：算子流水线 + 状态文本
```

## 3. 关键决策

- **三段式而非整页滚动**：中央视图用 `Layout.fillHeight` 占满剩余高度，避免点云预览被压到 220 设计像素。
- **右栏标签页**：算子编辑与统计都放右栏会超出 800 高度首屏；用“概览/处理”两页与参考图的“属性/处理/结果”一致，且算子编辑一键可达。
- **规划输出放右栏**：中央底部条在 1024 宽度下放不下 3 组指标 + 2 个按钮，移到概览标签页。
- **确认候选区域放中央工具栏**：这是区域确认流程的主操作，需常驻可见，因此固定在视图工具栏右侧。
- **指标块自绘 `StatTile`**：`MetricCard` 的数值使用固定 `TextMetrics` 宽度，在 2 列窄栏中会把单位挤出。`StatTile` 用布局伸缩 + 省略号，单位独立一行。
- **按钮宽度**：`RowLayout` 会压缩子项到最小宽度，中文标签按“字符数 × 字号 + 内边距”难以估算，因此卡片内操作按钮改为 `Layout.fillWidth` 等分，目录按钮改为 2 列 `GridLayout` 等分。
- **标签页与自动化检查**：页面暴露 `rightTab` 属性与 `regionPlanningPage` objectName，布局测试切换到“处理”标签后检查算子编辑区。

## 4. 数据口径

- 数据管理：来源（在线/离线/无）、点数、单位 mm。
- 分类显示：原始点云、处理结果、降采样后（`voxelCount`）。
- 数据概览：原始点数、处理点数、保留比例、邻域点间距。
- 处理阶段：有限点、ROI 内、去噪后、噪声剔除（`voxelCount - denoisedCount`）。
- 规划输出：轨迹长度、预计时间、路径类型、磨头直径（现有只读参数）。
- 全部来自控制器，未处理时显示“—”；不显示伪造的分类（地面/建筑/植被）统计。

## 5. 线程与生命周期

无变化：视图只读取控制器属性；旋转/缩放仍走 `beginPointCloudInteraction` / `endPointCloudInteraction` 与限频预览；标签切换只改变可见性，不触发采集、处理或运动。

## 6. 配置

不新增配置键。点大小仍受 `CameraController.pointCloudPointSize`（1–6 px）约束并由 UI 按钮调整。

## 7. 验证策略

- `tst_workflow::uiLayouts`：1024×640、1280×800、1920×1080 三档下区域页控件不越界、无省略截断的处理面板、旋转/缩放不改变视图位置与流程步骤。
- 目视：Xvfb 下截图核对三档布局（概览与处理两个标签）。
- 无 QML 警告（binding loop / ReferenceError / 类型错误）。

## 8. 开放问题

- 是否需要“结果”标签（导出、确认记录）目前未做，等待后续需求。
- 正交/前视/侧视需要相机预览后端支持，未实现。
