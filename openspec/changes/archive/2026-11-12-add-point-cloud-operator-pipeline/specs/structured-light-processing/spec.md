## ADDED Requirements

### Requirement: Ordered operator pipeline

系统 SHALL 将点云处理表示为有序算子流水线，算子包括 `roi`（ROI 裁剪）、`voxel`（体素降采样）、`radius`（半径去噪）与 `cluster`（最大连通区域）。每个算子 SHALL 最多出现一次，并 SHALL 按列表顺序作用于当前工作点集。有限值清理、最少区域点门限与统计 SHALL 保持为固定步骤，不作为可编辑算子。

#### Scenario: Default pipeline matches previous behavior

- **GIVEN** 配置中 `roi_enabled=false`、`largest_cluster=true`、`min_neighbors=2`
- **WHEN** 用户处理同一点云
- **THEN** 流水线为 `voxel → radius → cluster`，结果点数、保留率与间距与变更前一致

#### Scenario: Reordered pipeline

- **GIVEN** 流水线被调整为 `cluster` 先于 `voxel`
- **WHEN** 处理完成
- **THEN** 计数口径按算子实际顺序计算，且结果标记为该流水线的输出

#### Scenario: Empty pipeline

- **GIVEN** 流水线为空
- **WHEN** 处理完成
- **THEN** 仅执行有限值清理与最少区域点门限，结果仍需满足门限，否则失败

### Requirement: Operator editing by buttons

点云处理面板 SHALL 提供算子编辑区域：目录中未加入流水线的算子以按钮添加；已加入的算子 SHALL 可上移、下移与移除，并在其卡片内编辑参数。流水线修改 SHALL 使旧处理结果失效。

#### Scenario: Add and remove operator

- **GIVEN** 流水线不包含 `roi`
- **WHEN** 用户点击 `+ ROI 裁剪` 按钮
- **THEN** `roi` 加入流水线，目录中的对应按钮消失，旧结果被撤销

#### Scenario: Reject invalid operator changes

- **GIVEN** 流水线已包含 `voxel`
- **WHEN** 调用添加 `voxel`、移除未加入的算子或上移第一位算子
- **THEN** 操作被拒绝，流水线顺序与参数保持不变，并显示可理解的提示

#### Scenario: Operator parameter validation

- **GIVEN** 某算子卡片中的参数输入超出范围或不是有限数值
- **WHEN** 用户确认输入
- **THEN** 参数被拒绝，原值保留，并显示错误提示

### Requirement: Backward-compatible switches

系统 SHALL 保留 `roiEnabled` 与 `largestCluster` 参数的读取与设置接口，其值 SHALL 由流水线中是否包含对应算子决定，以兼容既有调用方。

#### Scenario: Legacy switch sets pipeline membership

- **GIVEN** 流水线不包含 `cluster`
- **WHEN** 调用 `setParameters({largestCluster: true})`
- **THEN** `cluster` 加入流水线末尾（`roi` 加入时则位于最前），且 `parameters().largestCluster` 为 true
