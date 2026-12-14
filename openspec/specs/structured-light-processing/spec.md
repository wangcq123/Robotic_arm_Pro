# structured-light-processing Specification

## Purpose

定义在线结构光相机与离线 PLY/PCD 点云共享的毫米预处理、输入时效、取消、候选区域统计、预览和导出行为；保持与机器人定位及真实运动的边界。

## Requirements

### Requirement: Common offline and online input
系统 SHALL 对在线相机帧与离线 PLY/PCD 使用相同毫米点云处理流程，明确显示来源；离线读取不得连接或初始化相机。

#### Scenario: Offline file with explicit units
- **GIVEN** 合法 PLY/PCD 文件，单位默认毫米
- **WHEN** 用户加载文件，或显式选择米
- **THEN** XYZ 按字段名解析并转换为毫米，且相机连接状态不被伪造

#### Scenario: Invalid file
- **GIVEN** 文件超限、截断、维度不符或包含不支持的编码
- **WHEN** 用户加载
- **THEN** 显示错误并撤销旧处理结果，不继续使用旧区域

### Requirement: Actual bounded asynchronous processing
系统 SHALL 在后台进行有限值清理、ROI、体素降采样、半径去噪与可选最大连通区域提取，并提供实际点数、保留比例、邻域点间距、中心、包围盒和耗时。候选区域不得称为真实机器人定位。

#### Scenario: Noisy cloud
- **GIVEN** 包含密集区域、离群点及非有限值的点云
- **WHEN** 用户处理
- **THEN** 按配置输出实际过滤结果，指标来源于该结果，界面保持响应

#### Scenario: Empty result or exhausted budget
- **GIVEN** 输入不足、过滤为空或邻域工作量超过预算
- **WHEN** 处理结束
- **THEN** 显示失败且不确认区域

### Requirement: Latest input and cancellation
系统 SHALL 同时只运行一个处理任务，停止、输入/参数改变后不得发布旧任务结果；在线自动处理仅保留最新帧。

#### Scenario: Replace input while busy
- **GIVEN** 旧输入正在处理且自动处理已开启
- **WHEN** 新输入到达或用户停止
- **THEN** 旧结果被丢弃，新输入至多保留一份；用户停止后不自动重启

### Requirement: Preview and export
系统 SHALL 允许切换原始/处理点云预览并导出处理结果为 PLY/PCD；新输入或参数改变撤销后续演示确认，处理不自动发起运动。

#### Scenario: Export filtered result
- **GIVEN** 当前输入处理成功
- **WHEN** 用户导出结果
- **THEN** 仅成功原子落盘后报告成功，重读得到相同毫米 XYZ

### Requirement: Mouse rotation of point cloud previews
系统 SHALL 在扫描页和区域规划页的点云预览中支持左键或中键拖动旋转、双击复位；拖动不被外层滚动视图接管，操作仅改变视角。

#### Scenario: Rotate raw and processed clouds
- **GIVEN** 扫描页或区域规划页显示原始或处理点云
- **WHEN** 用户按住左键或中键并拖动
- **THEN** 显示旋转后的点云图像，区域页滚动位置保持不变，点云数据和流程确认不变

#### Scenario: Reset the view
- **GIVEN** 点云视角已被拖动改变
- **WHEN** 用户在预览上双击左键或中键
- **THEN** 视角恢复初始方向

#### Scenario: Hover or two dimensional image
- **GIVEN** 用户没有按下鼠标，或当前显示二维相机图片
- **WHEN** 鼠标在预览范围移动
- **THEN** 不触发点云旋转

### Requirement: Wheel zoom of point cloud previews
系统 SHALL 在扫描页和区域规划页的点云预览中支持滚轮缩放，倍率有界且可复位；缩放仅改变显示投影，不改变点云数据、处理结果或流程确认，且滚轮在预览区域内不得驱动外层滚动视图。

#### Scenario: Zoom in and out
- **GIVEN** 扫描页或区域规划页显示原始或处理点云
- **WHEN** 用户在预览上向上或向下滚动滚轮
- **THEN** 显示按有界倍率放大或缩小的点云图像，倍率随事件更新并可经预览统计观察

#### Scenario: Zoom limits and invalid input
- **GIVEN** 点云预览已显示
- **WHEN** 用户持续同向滚动或提交非有限滚轮增量
- **THEN** 倍率不超过上下限，非有限输入被忽略，不产生异常图像或崩溃

#### Scenario: Reset restores the view
- **GIVEN** 视角已被旋转或缩放
- **WHEN** 用户在预览上双击复位
- **THEN** 方向与倍率同时恢复初始值，显示复位后的图像

#### Scenario: Scroll container
- **GIVEN** 区域规划页显示点云预览，且预览位于滚动容器内
- **WHEN** 用户在预览上滚动滚轮
- **THEN** 区域页滚动位置保持不变，图像按倍率变化，且流程确认与点云数据不变

#### Scenario: Two dimensional image
- **GIVEN** 当前显示二维相机图片而非点云预览
- **WHEN** 用户滚动滚轮
- **THEN** 不触发缩放，且流程确认与点云数据不变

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

### Requirement: 六步区域处理
系统 SHALL 在区域规划提供六个有序步骤：降采样、区域裁剪、滤波去噪、已知夹具定位、表面法向和质量检查；真实数据与示例明确区分。

#### Scenario: 首步独立降采样
- GIVEN 已确认单位/来源且有有效点云
- WHEN 仅执行第1步
- THEN 按体素边长计算质心降采样并展示实际输入/输出点数，裁剪及其余阶段尚未执行，原始点云不变。

#### Scenario: 阶段执行与依赖
- GIVEN 已确认单位、来源坐标和有效输入
- WHEN 选择一个阶段执行
- THEN 有有效上游产物才开始；支持继续后续步骤，显示运行/成功/失败/待检查/待更新状态，裁剪读取降采样结果，滤波不重复降采样。

#### Scenario: 依赖失效与取消
- GIVEN 已有处理结果
- WHEN 输入/计算参数/标定变化或取消
- THEN 依赖结果和确认失效，迟到结果无法提交；体素变化使全部处理步骤失效；ROI变化保留降采样缓存，滤波变化保留降采样及裁剪缓存；只改显示不影响结果，只改质量规则复用几何。

### Requirement: 可解释的离线质量
系统 SHALL 计算真实点数、点距、法向有效率及指定平面参考区域的面积网格覆盖率；无参考面 SHALL 显示待定义参考面并阻止确认。

#### Scenario: 已知夹具和参考面
- GIVEN 操作员确认的 T_workpiece_source 和平面参考区域/容差/规则
- WHEN 处理完成
- THEN 显示平面残差、覆盖率、缺失格及法向有效率；规则未通过时阻止确认，定位明确标为已知夹具，非自动 CAD 配准。

#### Scenario: 配方规则不可用
- GIVEN 操作员加载、保存变更或删除质检配方
- WHEN 规则缺项或非法
- THEN 质量显示待检查且不能确认；有效规则或显式恢复配置默认规则后需要重新检查，复用有效上游几何。

#### Scenario: 非法字段撤销放行
- GIVEN 当前质量已通过
- WHEN 提交非法 ROI、滤波或质量参数
- THEN 保留最后的合法参数并就地提示，撤销依赖质量和规划交接，不能沿用之前的放行。

### Requirement: 版本一致的规划交接
系统 SHALL 仅交接质量通过、坐标单位明确、版本当前的不可变离线结果；接收端再次核验。

#### Scenario: 旧结果拒绝
- GIVEN 已交接结果
- WHEN 加载新输入、修改参数或标定变化
- THEN 规划输入立即无效，轨迹确认撤销，需要重新检查确认，真实运动许可保持关闭。

### Requirement: 一致坐标预览
系统 SHALL 支持原始/处理/对比、旋转/平移/缩放、等轴/俯视/正视、复位及可用结果图层。

#### Scenario: 显示隔离
- GIVEN 有效计算结果
- WHEN 修改视角、点大小或图层
- THEN 图像更新但结果和质量版本保持不变；两份点云使用同一拟合坐标与视角。


#### Scenario: 框选 ROI 同步
- GIVEN 有有效原始点云
- WHEN 操作员在视图框选范围
- THEN 在后台生成来源坐标系的三维包围盒并回填数值，输入变化时旧框选不提交；处理完成后保留操作员选择的原始/处理/对比模式。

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

### Requirement: Ordered operator pipeline

系统 SHALL 将点云处理表示为有序算子流水线，算子包括 ROI 裁剪、体素降采样、半径去噪与最大连通区域。每个算子 SHALL 最多出现一次，并 SHALL 按列表顺序作用于当前工作点集。有限值清理、最少区域点门限与统计 SHALL 保持为固定步骤，不作为可编辑算子。

#### Scenario: Default pipeline matches previous behavior
- **GIVEN** 配置中 ROI 关闭、最大连通区域开启、最少邻域点数为 2
- **WHEN** 用户处理同一点云
- **THEN** 流水线为体素降采样 → 半径去噪 → 最大连通区域，结果点数、保留率与间距与变更前一致

#### Scenario: Reordered pipeline
- **GIVEN** 流水线被调整为最大连通区域先于体素降采样
- **WHEN** 处理完成
- **THEN** 计数口径按算子实际顺序计算，且结果标记为该流水线的输出

#### Scenario: Empty pipeline
- **GIVEN** 流水线为空
- **WHEN** 处理完成
- **THEN** 仅执行有限值清理与最少区域点门限，结果仍需满足门限，否则失败

### Requirement: Operator editing by buttons

点云处理面板 SHALL 提供算子编辑区域：目录中未加入流水线的算子以按钮添加；已加入的算子 SHALL 可上移、下移与移除，并在其卡片内编辑参数。流水线修改 SHALL 使旧处理结果失效。

#### Scenario: Add and remove operator
- **GIVEN** 流水线不包含 ROI 裁剪
- **WHEN** 用户点击“+ ROI 裁剪”按钮
- **THEN** ROI 裁剪加入流水线，目录中的对应按钮消失，旧结果被撤销

#### Scenario: Reject invalid operator changes
- **GIVEN** 流水线已包含体素降采样
- **WHEN** 调用添加重复算子、移除未加入的算子或上移第一位算子
- **THEN** 操作被拒绝，流水线顺序与参数保持不变，并显示可理解的提示

#### Scenario: Operator parameter validation
- **GIVEN** 某算子卡片中的参数输入超出范围或不是有限数值
- **WHEN** 用户确认输入
- **THEN** 参数被拒绝，原值保留，并显示错误提示

### Requirement: Backward-compatible switches

系统 SHALL 保留 ROI 开关与最大连通区域开关的读取与设置接口，其值 SHALL 由流水线中是否包含对应算子决定，以兼容既有调用方。

#### Scenario: Legacy switch sets pipeline membership
- **GIVEN** 流水线不包含最大连通区域
- **WHEN** 调用设置接口开启最大连通区域
- **THEN** 该算子加入流水线末尾（ROI 加入时则位于最前），且读取该开关为开启
