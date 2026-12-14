# 规划与实施检查记录

日期：2026-11-12。状态：规划已完成，P0 软件基础实施中；未归档、未合并主规格。

## 已交付

- proposal.md：问题、范围/非目标、必需功能、P0–P3 里程碑和风险。
- design.md：现有代码依据、交互、坐标/深度拾取、面与两种线方式、版本、线程/生命周期、质量、配置、保存与交接、验收矩阵。
- tasks.md：文档完成项、P0 实施进展与后续任务；P0.1/P0.2 因缺少现场样件保持未完成。
- specs/：grinding-target-selection、feature-line-extraction、structured-light-processing、workflow 四项能力增量。
- 运行时代码（P0 基础）：
  - `include/sanding_ui/grinding_target.h`、`sanding_ui/src/grinding_target.cpp`：几何上下文、拾取请求/结果、面/线目标、自动候选、确认批次的数据契约与序列化；点云 SHA-256 digest；T_workpiece_source 正反变换；有界空间索引与取消/预算。
  - `CameraController`：显示缓存保留处理点序号；最终渲染帧生成逐像素可见点 ID/深度缓冲并标记多深度层；后台拾取、帧/点云版本校验、忙时拒绝与迟到结果丢弃；`pointCloudFrameId` / `pointPicked` / `pointPickRejected` 对外属性与信号。
  - `build/config/ui.yaml`：拾取深度容差 `pointCloudPickDepthToleranceMm` 与缓冲像素上限 `pointCloudPickMaxPixels`，经统一配置优先级与范围校验加载。
- 测试：新增 `tests/tst_grinding_target.cpp`；`tests/tst_workflow.cpp` 增加 `pointCloudVisiblePick`、`planningSelectionToolState`，并在三档 `uiLayouts` 中验证工具入口与矩形释放回浏览；`tests/tst_point_cloud.cpp` 与 `tst_workflow` 增加由 `SANDING_SAMPLE_PCD` 控制的现场样件校验，不提交原始点云。

## P1.1 工具状态与轻量入口（2026-11-12）

- `PlanningController` 统一维护浏览/ROI/矩形选面/手动选线状态与互斥切换；面/线工具要求处理图层预览，原始图层或处理中不可用，输入/预览失效时自动退回浏览。
- `CameraController::selectVisiblePoints` 从最终帧深度/ID 缓冲选择矩形内可见前层点，校验帧与点云版本，返回数量、序号与包围盒，索引上限由 `ui.yaml` 的 `pointCloudSelectionMaxPoints` 控制；旧帧/忙时拒绝。
- `RegionPlanningPage` 新增工具行、提示、完成/撤销/取消；QML 按 `Image` 实际绘制尺寸（含留白）归一化坐标，DPR 不参与换算；矩形与 ROI 释放后回浏览，手动线点击持续添加控制点、完成才退出，双击不复位视角或重复加点。
- 回归：`planningSelectionToolState` 覆盖工具互斥、处理图层门禁、两点线草稿与完成、矩形异步统计；`uiLayouts` 在三档尺寸检查工具入口无溢出、线工具激活/取消、矩形释放回浏览并产生可见点草稿。

## P1.2 可见矩形/多边形选面与连通面分离（2026-11-12）

- `CameraController::selectVisiblePointsPolygon` 接受归一化顶点列表，校验数量、有限值、面积和边界，在最终帧深度/ID 缓冲上按像素中心做点在多边形内判断，只取可见前层；矩形/多边形共用同一有界去重与限量收集路径。
- `splitFaceComponents` 纯计算：用有界空间索引按邻接半径 BFS 拆分选点，返回每个连通面的真实点序号、包围盒和大小面标记；面数上限截断与工作预算失败均明确报告，不静默丢弃或合并。
- `PlanningController` 以选择结果对应的渲染帧点云（而非独立处理快照）建立连通面，避免把其他版本点序号套用到当前选区；异步分离，选择/工具变化使旧结果失效。配置新增 `faceConnectRadiusMm`、`faceMinComponentPoints`、`faceMaxComponents`。
- QML 新增多边形工具、顶点叠加、闭合/撤销入口；矩形/多边形均释放或闭合后回浏览，提示显示连通面数量与各面点数。
- 回归：`planningSelectionToolState` 覆盖矩形/多边形、原始图层门禁、连通面统计；`tst_grinding_target::faceComponentSplitSeparatesSurfaces` 覆盖双连通面+孤立点、小面标记、截断、预算与取消；三档 `uiLayouts` 覆盖多边形顶点累积、叠加可见、闭合与结果统计。

## P1.3 种子扩展、增选/减选与禁磨区（2026-11-12）

- `expandFaceSeed` 纯计算：以有界空间索引从种子点 BFS，邻接半径、局部 PCA 法向连续性（30° 默认）、法向支持数、边界质心比例、禁磨区、点数与检查预算共同决定停止；边界/折边/禁磨/截断分别计数并返回真实点序号。
- 组合方式 `replace/add/subtract/exclude`：添加/减去在草稿点集上合并或删除；禁磨区把选区三维包围盒记为有界排除区并从草稿移除，后续种子扩展继续排除；孔洞和无点区域不填充、不跨空连接。
- QML 新增种子工具、组合方式按钮、禁磨区计数与清除；种子点击经可见拾取后异步扩展，工具自动回浏览，结果提示边界/折边/禁磨数量。
- 回归：`seedExpansionStopsAtBoundaryEdgeAndExclusion` 覆盖平面全扩展、分离面边界、排除区、90°折边、取消与预算；`planningSelectionToolState` 覆盖种子扩展、减去/添加/禁磨区及禁磨区持续排除；三档 `uiLayouts` 覆盖组合按钮与种子入口。

## P1.4 目标对象化与多目标编辑（2026-11-12）

- 选面草稿按连通面生成独立 `GrindingTarget` 面目标；手动线草稿生成线目标（线宽未配置保持草稿）。目标绑定几何上下文、点云摘要、来源方式与顺序。
- `targets/selectedTarget/targetCount` 暴露摘要；支持重命名、启用/禁用、上移/下移、复制、删除、清空和选择；撤销/重做使用有界快照，只恢复编辑内容，不恢复任何确认。
- 点云/处理参数/标定变化把已有目标标记为 `STALE`，禁用目标明显标识；目标摘要保留点数、线长、面积占位与质量状态。
- QML 右栏新增“打磨目标”标签：提交面/线草稿、目标列表、当前目标重命名、排序/复制/删除、撤销/重做/清空及启用开关。
- 回归：`planningSelectionToolState` 覆盖提交、重命名、复制、排序、启停、删除、撤销/重做、线目标与标定失效；三档 `uiLayouts` 覆盖目标标签、提交、列表、复制/撤销/删除与清空。

## P1.5–P1.7 面积、手动线编辑与贴面校验（2026-11-12）

- `estimateFaceArea`：平面 PCA 拟合 + 有界占据网格，面积 = 占据格数 × 格面积；内部空洞不计入。残差超阈值返回 `unavailable_curved`，不伪造曲面面积；边界格数与边界采样点随连通面计算。目标保存面积、方法、边界格数，QML 显示面积或“待计算”。
- 手动线编辑：控制点列表与选择，插点/移点/删除/反向/开闭合；相邻重复点拒绝，闭合线少于三点不能删除或闭合；双击不复位或重复加点；任何编辑使旧贴面校验失效。
- `fitSurfaceLine`：沿控制点弦长采样并投影到表面，检查邻域支持、PCA 法向连续性、禁磨区、最大间隙与预算；跨孔/无支持/法向突变/间隙超限分类失败，不自动架桥。完成操作异步校验；失败保留草稿并禁止交接，通过后保存有序采样点与长度。
- 回归：`faceAreaEstimatePreservesHoles` 覆盖平面面积、孔洞不填充、曲面不可用；`lineFitRequiresWholeSegmentSupport` 覆盖整段支持、跨孔、禁磨区与取消；`planningSelectionToolState` 覆盖面积/边界、插点/移点/反向/闭合、贴面校验与线目标；三档 `uiLayouts` 覆盖线编辑器入口与布局。

## 现场样件校验（SAMPLE-20260612-01）

详见 `samples.md`。单件铸造件 + 带孔夹具平板 PCD（1440×1080，1,555,200 点，1,358,420 有效点，推断 mm、相机 source 坐标）。本地实测：

- 加载约 83–90 ms；六步预处理（体素 2 mm、半径 3 mm、最大连通区域）约 482–496 ms，最终 102,438 点，邻域检查 20,678,666 次；
- 空间索引建库 7.3–7.4 ms，50 次 5 mm 半径查询 1,297 命中；
- 960×720 预览中心拾取约 50.6 ms，返回 `hit` 且存在多深度层标记。

该样件覆盖曲面、孔洞、锐边、夹具与分型线候选，但缺人工标注的合模线/毛刺线正样本、正常边/夹具负样本、双层遮挡真值和独立验收批次，因此 P0.1 仍未完成；所有数据仅用于软件验证，不构成识别精度或现场验收。

## 验证结果

| 项目 | 结果与含义 |
|---|---|
| `openspec validate plan-grinding-surface-and-line-selection --strict` | 通过，仅表明 OpenSpec 文档结构合法 |
| 独立构建目录 `build/grinding_p0` | `sanding_ui`、`tst_workflow`、`tst_grinding_target` 构建通过 |
| `ctest` | 5/5 通过（workflow、point_cloud、grinding_target、rsi、eki） |
| 现场样件可选回归 | 设置 `SANDING_SAMPLE_PCD` 后 5/5 通过；加载、预处理、索引与 960×720 预览拾取均在真实 135.8 万有效点样件上完成 |
| 可见拾取回归 | 前后双层只返回最前层并标记歧义；图像留白返回 blank；视图更新后旧帧 ID 被拒绝；结果点序号可回查原始处理点 |
| 契约回归 | 坐标系/单位/digest/有限值/数量上限、重复支持点、线开闭合最少点、重复末点、批次状态/质量/启用/硬件标记校验 |
| 空间索引回归 | 半径查询返回正确原始序号；预算不足明确失败；取消不产生索引；超大半径相对格边长被拒绝 |
| 合成基准（开发机 i7-11850H，Qt 5.15.15 Release） | 49 万点建索引 23.7 ms；100 次 8 mm 半径查询 1.18 ms；累计检查 603724 次。仅为合成数据，不代表现场点云或目标机。 |

## 未完成与限制

- P0.1/P0.2 缺人工标注的合模线/毛刺线正样本、正常边/夹具负样本、双层遮挡真值与独立验收批次，未伪造指标。
- 选面草稿尚未对象化为可编辑目标；种子扩展、增选/减选、孔洞/禁磨区、面积依据、手动线贴面/整段校验仍待实现。
- 选面/线目标目前为草稿，面积未计算；撤销/重做恢复编辑快照，目标版本失效后的历史恢复仍需 P3.3 按当前上下文复核。
- 曲面质量规则、目标文件落盘、自动合模线/毛刺线识别、确认批次交接均未实现。
- 现有去噪邻域预算问题未在本轮修复；本轮未启动程序、未操作真实设备、未验证真实运动或现场识别精度。
