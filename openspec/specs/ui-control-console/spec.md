# ui-control-console Specification

## Purpose
定义机械臂免示教打磨 HMI 的工业控制台信息层级、可信数据展示、响应式布局和共享视觉规范，确保八个子页面使用一致的工作流与安全状态呈现。

## Requirements

### Requirement: Global console layout

The HMI SHALL present a shared horizontal seven-step workflow above the central page area and SHALL NOT duplicate it in a permanent right column.

#### Scenario: Navigate all modules

- **GIVEN** any of the eight business pages is visible
- **WHEN** the operator views the workflow or switches pages
- **THEN** the same workflow state and its refresh, back and restart controls remain visible
- **AND** the workflow panel stays inside the central content area

### Requirement: Dashboard information hierarchy

The dashboard SHALL prioritize the 3D workspace, four device status cards, task/process summary and force chart using the reference console hierarchy.

#### Scenario: Display dashboard

- **WHEN** the operator opens the dashboard
- **THEN** a 3D robot workspace and a two-by-two device matrix are visible
- **AND** task/process summary and force chart are visible below them
- **AND** safety-door and emergency-stop states are presented in the global safety bar rather than duplicate large cards

### Requirement: Trustworthy telemetry presentation

The console SHALL display only data exposed by existing controllers and SHALL clearly identify demonstration content.

#### Scenario: Missing hardware feedback

- **GIVEN** a device has no valid feedback
- **WHEN** its status card is displayed
- **THEN** the card shows an unavailable, disconnected or unconfigured state instead of invented online telemetry

#### Scenario: Demonstration force chart

- **WHEN** the demonstration force chart is visible
- **THEN** its title identifies it as demonstration content and not live sensor sampling

### Requirement: Responsive console behavior

The console SHALL remain usable at 1024×640, 1280×800 and 1920×1080.

#### Scenario: Resize the window

- **WHEN** the window is resized to any supported validation size
- **THEN** primary navigation, workflow actions and global safety information remain visible
- **AND** dashboard regions and workflow controls do not overflow their containers
- **AND** page switches produce no binding-loop or OpenGL resource errors

### Requirement: Centralized visual style

Colors, spacing and standard control heights SHALL use shared design tokens and the style rules SHALL be recorded in the system design documentation.

#### Scenario: Review or extend the interface

- **WHEN** a developer adds or modifies a console component
- **THEN** the design documentation provides color, typography, spacing, layout, responsive and safety-state rules
- **AND** QML components use Theme and UiMetrics rather than new hard-coded color values

### Requirement: Three-pane region planning layout

区域规划页 SHALL 采用三段式布局：左栏展示数据源与显示控制，中央展示点云视图，右栏展示数据概览与算子流水线。中央视图 SHALL 占据剩余高度并随窗口缩放，不得使用固定像素高度把点云预览压缩到无法观察。

#### Scenario: Layout at each supported width

- **GIVEN** 窗口宽度为 1024、1280 或 1920
- **WHEN** 用户打开区域规划页
- **THEN** 三栏均完整显示，控件不超出内容区，点云视图高度大于页面剩余高度的一半

#### Scenario: No fabricated classification

- **GIVEN** 尚未加载或处理点云
- **WHEN** 区域规划页渲染
- **THEN** 所有统计显示占位符“—”或提示文本，不显示编造的分类或比例数值

### Requirement: Overview and processing tabs

右栏 SHALL 提供“概览”与“处理”两个标签：“概览”展示数据概览、处理阶段与规划输出；“处理”展示算子流水线与状态。切换标签 SHALL 只改变可见内容，不触发采集、处理或机械臂动作。

#### Scenario: Operator editing reachable

- **GIVEN** 右栏处于“概览”标签
- **WHEN** 用户点击“处理”
- **THEN** 显示算子目录与流水线卡片，可添加、上移、下移、移除算子并编辑参数

#### Scenario: Tab switch has no side effects

- **GIVEN** 点云已处理完成且流程处于区域确认步骤
- **WHEN** 用户在两标签间来回切换
- **THEN** 处理结果快照、统计值与流程步骤保持不变

### Requirement: Persistent view controls

中央视图 SHALL 常驻提供原始点云 / 处理结果切换与“确认候选区域”操作，并保留拖动旋转、滚轮缩放、双击复位与点大小调整。

#### Scenario: Controls remain visible at narrow width

- **GIVEN** 窗口宽度为 1024
- **WHEN** 区域规划页渲染
- **THEN** 工具栏按钮文字完整显示，不被省略号截断
