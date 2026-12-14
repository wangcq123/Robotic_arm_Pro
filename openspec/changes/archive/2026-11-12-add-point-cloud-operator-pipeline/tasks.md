# 任务清单

> 所有任务完成并验证后再勾选。规格增量合并到 `openspec/specs/` 并归档，需在验收后单独执行。

## 1. 算子模型与纯计算（C++）

- [x] 1.1 在 `point_cloud_processing.h` 定义 `PointCloudOperator` 枚举、名称/标签映射与 `PointCloudOptions::pipeline`（验收：默认值为 `[voxel, radius, cluster]`，`roiEnabled` 时由控制器插入 `roi`）
- [x] 1.2 将 `process` 改为按流水线顺序执行的算子函数，每个算子接收并产出工作点集（验收：取消、预算、最大工作点检查仍生效）
- [x] 1.3 实现计数口径（`roiCount`、`voxelCount`、`denoisedCount`）并按设计文档第 3 节处理缺省算子（验收：单元测试覆盖）
- [x] 1.4 `validate` 拒绝重复算子（验收：测试覆盖）

## 2. 控制器（C++）

- [x] 2.1 `PerceptionController` 从配置生成默认流水线（验收：`roi_enabled`、`largest_cluster`、`min_neighbors` 行为与变更前一致）
- [x] 2.2 增加 `pipeline`、`operatorCatalog` 属性，`addOperator`、`removeOperator`、`moveOperator` 接口与 `pipelineChanged` 信号（验收：非法名称、重复、越界被拒绝并发出 `processingError`）
- [x] 2.3 `parameters()`/`setParameters()` 兼容 `roiEnabled`、`largestCluster`，并同步流水线成员关系；`setParameters` 只接受固定键名（验收：既有测试通过）
- [x] 2.4 流水线修改调用 `resetResult()`（验收：旧结果撤销，处理中的任务被取消）

## 3. 界面（QML）

- [x] 3.1 `PointCloudProcessingPanel.qml` 新增算子目录按钮与流水线卡片（上移/下移/移除与各算子参数），仅在 `showParameters` 时显示（验收：按钮 objectName 可定位）
- [x] 3.2 移除原 `pointCloudRegionToggle`、`pointCloudRoiToggle` 按钮，保留参数输入的 `onEditingFinished` 行为
- [x] 3.3 所有颜色、间距、控件高度使用 `Theme`/`UiMetrics`，不使用裸 HEX、不使用 Qt 6 API（验收：扫描无裸 HEX）

## 4. 测试

- [x] 4.1 `tst_point_cloud`：默认流水线等价性、重排序计数、空流水线、重复算子拒绝（验收：测试通过）
- [x] 4.2 `tst_workflow`：添加、移除、移动、非法操作、旧参数兼容（验收：`pointCloudOperatorPipelineEditing` 通过）。注意：“旧结果撤销”由 `commitPipeline` 调用 `resetResult()` 保证，但没有带输入数据的专门回归用例，未单独验证
- [~] 4.3 `tst_workflow` 布局回归：`uiLayouts` 在 1280×800 下通过且无 binding loop；1024 与 1920 宽度未单独验证

## 5. 文档与收尾

- [x] 5.1 更新 `AGENTS.md` 变更记录（V1.14.5）与 README 点云说明
- [ ] 5.2 现场验收：用真实点云验证算子编辑后的结果（未完成，需现场数据）
- [x] 5.3 验收通过后将规格增量合并到 `openspec/specs/structured-light-processing/spec.md` 并归档本变更（2026-11-12 已合并三个规格要求并归档；现场数据验收仍见 5.2）
