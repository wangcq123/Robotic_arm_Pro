# 设计：点云处理算子流水线

## 1. 当前代码依据

- `sanding_ui/src/point_cloud_processing.cpp`：`PointCloudProcessing::process` 固定执行：有限值清理 → ROI（`roiEnabled`）→ 体素降采样 → 半径去噪（`minNeighbors>0`）→ 最大连通区域（`largestCluster`）→ 最少区域点门限 → 统计（中心、包围盒、间距、保留率）。
- `include/sanding_ui/point_cloud_processing.h`：`PointCloudOptions` 以布尔开关与参数表达流程。
- `sanding_ui/src/perception_controller.cpp`：`setParameters`/`parameters` 以 `roiEnabled`、`largestCluster` 等键暴露开关；`loadConfiguration` 从 `device.yaml` 的 `perception` 段读取。
- `sanding_ui/qml/components/PointCloudProcessingPanel.qml`：用固定的参数输入框与开关按钮表达流程，ROI 参数仅在开启时显示。

## 2. 流程拆解

| 序号 | 步骤 | 类型 | 输入 | 输出 | 核心算法 | 主要参数 | 复杂度 |
|---|---|---|---|---|---|---|---|
| 0 | 输入与有限值清理 | 固定前置 | 相机快照或离线文件（mm） | 有限 XYZ 点集 | 逐点检查 `isfinite` 与 `|v|≤1e7` | 无 | O(n) |
| 1 | ROI 裁剪 | **算子 `roi`** | 点集 | 盒内点集 | 轴对齐盒判定 | roiMin/roiMax（X/Y/Z） | O(n) |
| 2 | 体素降采样 | **算子 `voxel`** | 点集 | 体素质心 | 哈希体素键，质心平均 | voxelMm、maxWorkingPoints | O(n) 平均 |
| 3 | 半径去噪 | **算子 `radius`** | 点集 | 邻居数 ≥ 阈值的点 | 空间哈希网格，半径内邻居计数，提前停止 | radiusMm、minNeighbors、maxNeighborChecks | 近似 O(n·k) |
| 4 | 最大连通区域 | **算子 `cluster`** | 点集 | 最大连通分量 | 空间哈希网格 + BFS 标记连通分量，保留最大者，按输入顺序排序 | clusterRadiusMm | 近似 O(n·k) |
| 5 | 最少区域点门限 | 固定后置 | 结果点集 | 成功/失败 | 计数比较 | minRegionPoints | O(1) |
| 6 | 统计（非过滤） | 固定后置 | 结果点集 | 中心、包围盒、保留率、间距 | 求和/极值；间距为最近邻距离均值（均匀抽样至 2048 点） | 无 | O(n) + 抽样邻域查询 |

说明：
- 步骤 0 只做数据有效性检查，不作为算子出现在流水线中，以保证原始点数与有限点数的统计口径不变。
- 步骤 5、6 是结果门限与统计，不改变点集，不作为可编辑算子。
- 间距统计使用 `radiusMm` 等网格参数的最大值建网格，是诊断指标，不是表面覆盖率。

## 3. 算子模型

- 算子类型枚举 `PointCloudOperator { Roi, Voxel, RadiusDenoise, LargestCluster }`，外部名称为 `roi`、`voxel`、`radius`、`cluster`，中文标签由 C++ 提供。
- `PointCloudOptions::pipeline` 为有序列表，默认 `[Voxel, RadiusDenoise, LargestCluster]`；`roiEnabled` 为 true 时默认在最前插入 `Roi`。
- 约束：列表中同一算子最多出现一次；允许为空（仅有限值清理与门限统计）；顺序任意，但每个算子作用于当前工作点集：
  - `roi` 作用于当前点（原始有限点，或若之前已体素化则作用于质心）；
  - `voxel` 把当前点集按体素键合并为质心；
  - `radius`、`cluster` 作用于当前点集。
- 工作点集在流水线中以 `std::vector<Point>` 传递，每个算子接收并产出新点集；取消、预算与最大工作点检查在每个算子内部保持。

### 计数口径

- `roiCount`：`roi` 之后的点数；无 `roi` 时等于有限点数。
- `voxelCount`：`voxel` 之后的点数；无 `voxel` 时等于 `roiCount`。
- `denoisedCount`：`radius` 之后的点数；无 `radius` 时等于 `voxelCount`。
- `retention`：最终点数 / 原始点数，与现有语义一致。

## 4. 兼容性

- 默认流水线下结果与当前实现完全一致，`tst_point_cloud` 中的既有期望值保持不变。
- `PerceptionController::parameters()` 仍输出 `roiEnabled`、`largestCluster`，但其值由流水线成员关系派生。
- `setParameters({roiEnabled|largestCluster})` 通过加入或移除流水线中对应算子实现，保持既有测试调用有效。
- `device.yaml` 的 `roi_enabled`、`largest_cluster`、`min_neighbors` 仍用于生成初始流水线；`min_neighbors=0` 时 `radius` 算子存在但不改变点集。

## 5. 控制器与接口

`PerceptionController` 新增（均在主线程，改变流水线后使旧结果失效并重新处理需要用户触发）：

- `Q_PROPERTY(QVariantList pipeline READ pipeline NOTIFY pipelineChanged)`：每项为 `{name, label, index}`。
- `Q_PROPERTY(QVariantList operatorCatalog READ operatorCatalog CONSTANT)`：全部可用算子 `{name, label}`。
- `Q_INVOKABLE bool addOperator(const QString &name)`：名称非法或已存在时返回 false 并发出 `processingError("INVALID_OPERATOR", …)`。
- `Q_INVOKABLE bool removeOperator(const QString &name)`。
- `Q_INVOKABLE bool moveOperator(const QString &name, int delta)`：越界时返回 false，不改变顺序。

修改流水线调用 `resetResult()`，与参数修改语义一致：取消进行中的任务，清空旧结果。

## 6. 线程与生命周期

- 流水线编辑只在主线程修改 `PointCloudOptions`；启动处理时复制当前选项到后台任务，与现有模式一致。
- 不增加线程或全局状态；取消与 revision 机制不变。

## 7. 配置

- 不新增配置键；`device.yaml` 的 `perception` 段保持不变，仅作为初始流水线来源。
- 用户编辑的流水线仅保存在内存中，重启后回到配置默认值（非目标已说明）。

## 8. QML 界面

- 在 `PointCloudProcessingPanel.qml` 内新增“算子流水线”区域（仅 `showParameters` 为 true 时可见，即区域规划页）：
  - 目录按钮行：为目录中未加入流水线的算子显示 `+ 名称` 按钮（objectName `pointCloudAddOp_<name>`）。
  - 流水线卡片列表：每个算子一张卡片（`bgSlot` 背景，按 8px 间距），显示序号与名称，包含 `↑`、`↓`、`移除` 按钮，以及该算子的参数输入框：
    - `roi`：X/Y/Z 的 min/max 六个输入框；
    - `voxel`：体素 mm；
    - `radius`：去噪半径 mm、最少邻居；
    - `cluster`：连通半径 mm。
  - 结果门限 `最少区域点` 保留为全局参数输入。
- 原有 `pointCloudRegionToggle`、`pointCloudRoiToggle` 按钮由算子的添加与移除替代；`pointCloudRoiToggle` 的布局回归检查随之更新。
- 颜色、间距、控件高度全部使用 `Theme`/`UiMetrics` 令牌，不书写裸 HEX，不使用 Qt 6 API。

## 9. 安全与运动边界

- 本变更只处理点云数据，不涉及机械臂运动、力控或安全联锁，不改变 `SafetyController` 的任何逻辑。
- 结果仍标注为候选区域，不代表 CAD 配准或机器人定位。

## 10. 验证策略

- C++：
  - 默认流水线结果与既有期望值一致（现有 `tst_point_cloud`）；
  - 不同顺序的流水线（如 `cluster` 先于 `voxel`）给出可预期的计数；
  - 重复算子、非法名称、越界移动被拒绝；
  - 空流水线仅做有限值清理与门限统计；
  - 取消与预算在新算子内仍生效。
- Workflow：
  - 添加/移除/移动算子通过 `PerceptionController` 接口；修改后旧结果撤销；
  - 区域页 QML 布局在 1280×800 下无溢出（沿用现有布局回归检查，并扩展到算子卡片）；
  - 1024 与 1920 宽度下正常显示。
- 手工：本地仅能离线验证，真实相机点云的效果仍需现场验收。

## 11. 开放问题

- 是否需要持久化用户流水线到 QSettings（当前决定不做，等待需求确认）。
- 是否需要每个算子实例的独立参数（当前每个算子只能出现一次）。
