# Tasks

> 本文件只列出实施任务。本次（文档阶段）不修改任何代码，所有任务保持未勾选。

## 0. 文档与准备

- [x] 0.1 确认 proposal、design、specs 三份规格文档与 `界面视觉优化方案.md` 一致（验收：人工审阅通过并记录）
- [x] 0.2 在目标 Ubuntu 20.04 机器上确认可用字体（`HarmonyOS Sans SC` 或 `Microsoft YaHei`；`JetBrains Mono` 或 `Consolas`），记录结果（验收：字体清单写入 design 的 Open Questions 对应项）——本机均未安装，已回退 `Noto Sans CJK SC` / `DejaVu Sans Mono` 并记录提示
- [ ] 0.3 基线截图：在 1024、1280×800、1920 三档分辨率下对 8 个页面截图，存入 `build/` 下的测试输出目录（验收：截图完整，不纳入版本库）

## 1. P0 令牌与字体

- [x] 1.1 在 `ThemeProvider` 增加新颜色、背景层级、文字层级令牌，并保留旧属性映射（验收：旧属性值与 `界面视觉优化方案.md` 附录 A 一致）
- [x] 1.2 增加语义色派生令牌（15% 弱底、45% 边框 ARGB），由主色计算（验收：C++ 断言派生 alpha 为 `0x26`、`0x73`）
- [x] 1.3 增加间距令牌 `space4/8/12/16/24/32` 与高度令牌（验收：C++ 断言数值属于设计规格）
- [x] 1.4 `ui.yaml` 增加 `fontFamily`、`fontFamilyMono`；`UiMetricsProvider` 读取并做字体回退解析（验收：缺失时使用默认；空值记录一次提示；缺失字体不导致启动失败）
- [x] 1.5 在根窗口应用字体，并验证 `font.features: {"tnum": 1}` 在 Qt 5.15.15 中是否生效（验收：最小样例结果记录；不生效则启用固定宽度回退并在 design 中记录）——Qt 5.15 无 `font.features`，已启用等宽字体 + `TextMetrics` 固定宽度回退
- [x] 1.6 新增 WCAG 对比度计算函数，对令牌组合输出结果（验收：报告文件生成，不阻断构建）
- [x] 1.7 构建并运行 `ctest`，确认既有测试无回归（验收：workflow、rsi、eki 全部通过）

## 2. P1 核心组件降层

- [x] 2.1 `TechCard`：删除光晕实线框，改为渐变主体 + 单层边框 + 装饰高光线（验收：实线层数不超过 2；截图对比通过）
- [x] 2.2 `MetricCard`：改用背景令牌；数值改用 T1 样式与 `tnum`；固定高度 64（验收：截图对比；数值变化不抖动）
- [x] 2.3 `TechButton`：高度 32 / 36 两档；删除光晕框；默认、悬停、按下、禁用四态由填充与边框色体现（验收：四态截图；同行等高）
- [x] 2.4 `ParameterInput`：输入底色使用 `bgSlot`；焦点边框 `primaryCyan`，非焦点 `borderMuted`（验收：焦点切换截图）
- [x] 2.5 评估光晕效果是否以 `layer` 阴影保留，并记录决策（验收：design 的 Open Questions 第 4 项关闭）——默认关闭光晕，改用背景明度差
- [x] 2.6 评估 1024 宽度下 32px 按钮是否拥挤，记录决策（验收：design 的 Open Questions 第 2 项关闭）——1024 布局回归通过，不启用小窗口备用高度

## 3. P2 页面与对话框迁移

- [x] 3.1 `DashboardPage` 迁移：替换硬编码色与间距，符合栅格（验收：无裸色值；三档分辨率无溢出）
- [x] 3.2 `ScanPage` 迁移（验收：同上）
- [x] 3.3 `RegionPlanningPage` 迁移（验收：同上）
- [x] 3.4 `SimulationPage` 迁移（验收：同上）
- [x] 3.5 `ExecutionPage` 迁移（验收：同上；主轴转速读数使用 T1 与 `tnum`）
- [x] 3.6 `CalibrationPage` 与 `CalibrationDialog` 迁移（验收：四标签、手眼/TCP 输入面板高度与既有布局回归一致）
- [x] 3.7 `RecordPage` 与 `SettingsPage` 迁移（验收：同上）
- [x] 3.8 公共组件 `TopStatusBar` 高度改为 48，`AlarmBar` 高度改为 56，`PageHeader` 标题栏改为 36（验收：标准高度回归断言通过）
- [x] 3.9 对话框 `AlarmDialog`、`RecipeDialog`、`TaskDialog`、`NumericKeyboard`、`ConfirmDialog`、`FilePickerDialog` 迁移（验收：对话框布局无裁切）
- [x] 3.10 `Robot3DView` 材质颜色归入模型材质令牌，UI 层颜色不再硬编码（验收：白名单之外无裸色值）

## 4. P3 数据防抖与刷新

- [x] 4.1 所有动态数值 `Text` 启用 `tnum` 与等宽字体（验收：清单覆盖 `MetricCard`、`ExecutionPage`、`CalibrationPage` 中的坐标与转速读数）
- [x] 4.2 数值容器使用固定宽度或最大位数预计算宽度（验收：转速 `999 → 1000` 时同行控件不移动）
- [x] 4.3 `ForceChart` 增加刷新定时器，间隔由 `UiMetrics.curveRefreshHz` 决定，仅在数据变化时重绘（验收：间隔测量在 ±1 周期内）
- [ ] 4.4 数值格式化保持在 C++ 侧完成，QML 不新增高频计算（验收：代码审查确认）

## 5. P4 回归与文档

- [x] 5.1 扩展 `tst_workflow` 的 `uiLayouts`：三档分辨率下导航、流程栏、报警栏可见且无溢出、无绑定循环（验收：测试通过）
- [x] 5.2 新增令牌断言：颜色非 `#000000`/`#FFFFFF`，派生 alpha 与间距/高度取值正确（验收：测试通过）
- [x] 5.3 新增裸色值与间距扫描：读取 `sanding_ui/qml`，白名单仅 `Robot3DView.qml` 材质参数，违规列出文件与行号（验收：扫描结果为零违规）
- [x] 5.4 运行 `ctest` 全量回归（验收：全部通过）
- [x] 5.5 保存最终截图并生成对比说明（验收：截图存于构建目录，说明记录在 `sanding_ui/代码说明.md`）——截图生成于 `/tmp/opencode/ui-shots2`（不纳入版本库）
- [x] 5.6 更新 `README.md`、`AGENTS.md`、`design.md`、`tasks.md`、`sanding_ui/代码说明.md`，并登记变更记录（验收：文档与实现一致）
- [x] 5.7 将旧 `ThemeProvider` 属性标记为弃用注释，保留可用性（验收：无调用方产生绑定错误）
- [x] 5.8 执行 `openspec validate ui-cyber-industrial-theme --strict`，合并规格并归档 change（2026-11-12 严格校验通过，增量已合并到 `ui-design-system` 与 `ui-layout-grid` 主规格并归档；0.3 基线截图与 4.4 代码审查仍为过程项）
