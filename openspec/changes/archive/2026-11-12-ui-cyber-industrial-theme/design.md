# Design: 赛博工业暗黑风界面视觉体系

## Context

源码依据（2026-10-23 审计，可复核）：

- 令牌：颜色与尺寸来自 `include/sanding_ui/theme_provider.h` 的 `ThemeProvider`，以 `Theme` 上下文属性暴露给 QML；仓库中不存在 `Theme.qml`。
- 硬编码：`sanding_ui/qml` 中约 147 处十六进制色值，集中在 `MetricCard`、`TechCard`、`ExecutionPage`、`CalibrationPage`、`Robot3DView` 等文件。
- 层级：`TechCard` 与 `MetricCard` 为“光晕实线框 + 渐变主体（1px 边框）+ 顶部高光线”；`TechButton` 为“光晕框 + 渐变 + 高光边”。
- 字体：全项目无 `font.family` 与 `font.features`；`ui.yaml` 的 `fontFamily`（默认 `Noto Sans CJK SC`）已由 `UiMetricsProvider` 读取并以只读属性暴露，但 QML 未引用；`fontFamilyMono` 尚不存在。
- 间距与高度：`margins/spacing` 出现 2、6、10、18、350 等取值；控件高度有 38、40、64、36、44、50 等。
- 刷新：`UiMetrics.curveRefreshHz` 已读取并暴露，`ForceChart.refreshHz` 仅为只读绑定，无定时器使用。
- 设计依据：仓库根目录 `界面视觉优化方案.md`。

约束（来自 AGENTS.md）：QML 只负责显示；QtQuick 2.15 / Controls 2.15；新增 QML 必须登记 `qml.qrc`；不得硬编码设备参数；配置缺失使用安全默认。

## Goals / Non-Goals

Goals：
- 令牌单一来源并可被 QML 只读引用；
- 卡片与按钮的实线嵌套不超过两层；
- 间距、控件高度符合 8px 栅格与标准高度表；
- 数值读数等宽、防抖；
- 字体栈可配置，缺失时回退；
- 有自动化回归守住上述规则。

Non-Goals：见 proposal.md。特别是：不改变控制逻辑、不新增 `Theme.qml`、不重绘模型材质。

## Decisions

### D1 令牌位置：C++ ThemeProvider 为单一来源

在 `ThemeProvider` 新增只读属性，QML 继续通过 `Theme.xxx` 访问。理由：与既有 `Theme` 注册方式一致，无需修改 `qml.qrc` 与单例注册；颜色可在 C++ 侧与配置联动；便于 C++ 测试直接断言令牌值。

替代方案：新增 `Theme.qml` 单例。需要 `qmlRegisterSingletonType` 或 `qmlRegisterSingletonInstance`，并与旧 `Theme` 上下文属性并存，产生两套来源，不采用。

### D2 旧令牌兼容与迁移

保留旧属性（`bgMain`、`bgPanel1`、`bgPanel2`、`accent`、`statusNormal`、`statusWarning`、`statusFault`、`divider`、`textPrimary`、`textSecondary`、`textDisabled` 等），其值映射到新令牌（见 `界面视觉优化方案.md` 附录 A）。迁移按页面进行；所有旧属性在全部迁移完成后再标记为弃用，不在本变更中删除。

### D3 颜色令牌

采用方案给定的 HEX 值：背景 `bgCanvas #050A10`、`bgCardTop #0E1A2B`、`bgCardBottom #08111C`、`bgSlot #060D16`、`bgHudOverlay #B30A1624`；语义色 `primaryCyan #00E5FF`、`successGreen #00FF9D`、`warningAmber #FFB020`、`dangerRed #FF4D4F`、`borderMuted #162C46`；文字 `textTitle #E6F4FF`、`textBody #C4D9ED`、`textLabel #7A99B8`、`textUnit #4B6B8A`。每个语义色同时提供 15% 弱底与 45% 边框的派生令牌（ARGB），派生值在 C++ 中由主色计算，避免手工维护多份常量。

### D4 字体配置与回退（决策：采用推荐回退链）

- 界面字体复用既有键 `fontFamily`，仅新增 `fontFamilyMono`（避免两个语义相同的键并存）。`fontFamily` 默认值由 `Noto Sans CJK SC` 调整为推荐字体链首位 `HarmonyOS Sans SC`，回退列表保留 `Noto Sans CJK SC`、`Microsoft YaHei`；`fontFamilyMono` 默认 `JetBrains Mono`，回退 `Consolas`、`monospace`。默认值变化需在变更记录中说明。
- 由于 `QFont` 不接受逗号列表，实现时按顺序检查 `QFontDatabase::families()`，取第一个已安装字体；都不存在则使用 Qt 默认字体并记录一次提示。这是本变更的推荐实现，相比直接依赖 QML 的字体回退更可控。
- 字体检测与字体选择属于配置/渲染参数，由 `UiMetricsProvider` 完成并暴露 `fontFamily`、`fontFamilyMono` 只读属性，根 `ApplicationWindow.font.family` 由 QML 引用该属性。
- 字体解析放在 C++，符合“QML 只负责显示”。

### D5 字体特性 tnum 的验证策略

Qt 5.15 中 `font.features` 是否可用需在 P0 以最小样例验证（`QtQuick` `Text` 设置 `font.features: {"tnum": 1}`）。若不生效，回退方案为等宽字体 + 固定宽度容器（设计已要求），两者可同时使用。该验证结果记入 tasks 的 P0 验收。

### D6 控件高度与间距令牌

在 `ThemeProvider` 增加：`heightTopBar=48`、`heightStatusBar=56`、`heightPanelHeader=36`、`heightControl=32`、`heightControlPrimary=36`；间距 `space4/8/12/16/24/32`。这些值为设计基准像素，QML 使用时统一乘以 `UiMetrics.uiScale`，与现有缩放机制一致。

现有 `TopStatusBar`（86）、`AlarmBar`（36）、`TechButton`（38）等与标准不一致，迁移时改为令牌引用，并在 P1/P2 截图确认。

### D7 卡片与按钮降层

- `TechCard`：删除光晕实线框；保留渐变主体（1px 边框，颜色由状态决定）；顶部高光线保留为装饰线（不计入实线框层数，但颜色使用 `primaryCyan` 45% 或 `borderMuted`）。结构变为 1 层实线 + 1 条装饰线。
- `MetricCard`：同上，数值改用 T1 + `tnum`。
- `TechButton`：删除外层光晕框；默认 `bgSlot` 底 + `borderMuted` 边框；激活 `primaryCyan` 15% 底 + 45% 边框；危险操作 `dangerRed`。实线层数 1。
- 光晕效果如需保留，只能通过 `DropShadow`/`layer` 或透明度渐变实现，不再新增实线框。该选择应在 P1 截图评估；若视觉不足，可在 `ThemeProvider` 增加 `glowEnabled` 开关，默认关闭。

### D8 数据防抖

- 所有动态数值的 `Text` 启用 `font.features: {"tnum": 1}` 与 `font.family: Theme.fontMono`；
- 承载数值的容器使用固定宽度：宽度由“最大位数 × 单字符宽度”计算，单字符宽度通过 `TextMetrics` 在 QML 中计算一次；
- 实时值的刷新频率：`ForceChart` 增加 `Timer`，`interval = 1000 / UiMetrics.curveRefreshHz`，仅在数据源存在时触发 `requestPaint()`。当前静态演示数据下，定时器仅在数据变化时请求重绘，避免无意义重绘。

### D9 回归检查

- C++ 侧：在 `tst_workflow` 中新增令牌断言（颜色非纯黑/纯白、派生透明度值正确、字体回退顺序）。
- QML 侧：在 `uiLayouts` 中增加间距与高度断言；裸色值与间距扫描通过 `tests` 中的脚本式检查完成（读取 `sanding_ui/qml` 文件，列出违规文件与行号），白名单文件为 `Robot3DView.qml`。
- 对比度：实现一个纯 C++ 的 WCAG 对比度计算函数，对令牌组合输出结果记录，作为报告而非阻断。

### D10 分阶段与可回滚

按 P0→P4 分阶段提交：P0 令牌与字体；P1 四个核心组件；P2 页面与对话框迁移；P3 数据防抖与刷新；P4 回归与截图记录。每阶段结束运行 `ctest` 并保存截图到 `build/` 下的测试输出目录（不纳入版本库）。

## Data Flow

```
ui.yaml (fontFamily / fontFamilyMono / curveRefreshHz)
   → UiMetricsProvider（读取、校验范围、字体回退解析）
   → ThemeProvider（令牌派生：弱底/边框 ARGB、间距、高度）
   → QML 组件（只读引用 Theme.xxx / UiMetrics.xxx）
   → 视觉渲染；数据防抖由 QML 固定宽度 + tnum 完成
```

## Threading / Lifecycle

令牌与字体解析在主线程、应用启动时完成，属于纯计算，不涉及异步。字体数据库查询 `QFontDatabase::families()` 在启动时一次完成，结果缓存；不在 QML 绑定中反复调用。

## Configuration

`ui.yaml` 新增键：`fontFamilyMono`（字符串，可缺省）；`fontFamily` 为既有键，默认值调整见 D4。`curveRefreshHz` 既有键继续使用，并在 `ForceChart` 中生效。新增键的范围与空值处理沿用 `ConfigLoader` 规则：缺失使用默认、空值视为非法并回退、记录一次提示。

## Risks / Trade-offs

- 降层后层级感完全依赖明度差，对比不足时会显得平淡；需要 P1 截图确认，必要时微调 `bgCardTop/bgCardBottom` 的差值，而不是重新加回描边。
- 32px 标准按钮在 1024 宽度下可能拥挤；若确认过窄，仅允许在 `ThemeProvider` 中为小窗口提供备用高度（需单独记录决策），不得在页面内写死数值。
- 字体缺失时视觉与设计稿不一致，需在目标机器上安装字体或接受回退；本变更不打包字体文件，以避免许可与体积问题。
- 迁移期间旧令牌与新令牌并存，短期内会增加审查成本；通过迁移清单（tasks）与 CI 扫描降低遗漏。

## Migration Plan

1. P0：新增令牌与字体解析，旧属性映射保留；验证 `font.features`。
2. P1：`TechCard`、`MetricCard`、`TechButton`、`ParameterInput` 改为新结构，逐个截图。
3. P2：页面迁移，按 `DashboardPage → ScanPage → RegionPlanningPage → SimulationPage → ExecutionPage → CalibrationPage → RecordPage → SettingsPage` 顺序，每页一次提交。
4. P3：`ForceChart` 刷新定时器与数值 `tnum`/固定宽度。
5. P4：回归断言、对比度报告、最终截图存档；旧属性标记弃用但不删除。

回滚：每阶段独立提交，回滚某一阶段不影响其他阶段的令牌定义（令牌仅新增，不删除旧值）。

## Open Questions（已按推荐方案决策，需你确认）

1. 字体文件是否随应用打包？本设计决定不打包，依赖目标机器安装（见 D4、Risks）。
2. 32px 标准按钮在 1024 宽度是否采用小窗口备用高度？本设计暂不采用，待 P1 截图决定。
3. `Robot3DView` 橙色材质保留为模型参数（已在 Non-Goals 中确定）。
4. 光晕效果是否保留为 `layer` 阴影？本设计默认关闭，待 P1 评估。
