## Why

当前界面功能完整，但视觉体系存在四类问题：

- 颜色分散：`sanding_ui/qml` 中存在约 147 处硬编码十六进制色值，与 C++ `ThemeProvider` 令牌并存，主题无法统一切换；
- 层级靠描边堆叠：`TechCard`、`MetricCard`、`TechButton` 等由 3 层结构组成（光晕框、渐变主体、边框/高光），实线框嵌套超过两层；
- 排版缺少规范：全项目未设置 `font.family`，`ui.yaml` 中的 `fontFamily` 已读取但未使用；动态数值未启用等宽数字（`tnum`），刷新时会抖动；
- 尺寸随意：间距取值（2、6、10、18 等）与控件高度（38、40、64 等）不符合 8px 栅格，同一行控件高度存在不一致风险。

依据 `界面视觉优化方案.md` 的审计与方案，本变更建立“赛博工业暗黑风”视觉体系：令牌集中、组件降层、栅格与字体落地、数据防抖。

## What Changes

- 在 `ThemeProvider`（C++ 单一来源，QML 通过 `Theme` 只读引用）中增加新色板、背景层级、语义发光色、文字层级、字体栈、间距模数与控件高度令牌；保留旧属性以兼容既有调用。
- `ui.yaml` 增加 `fontFamily` 与 `fontFamilyMono` 配置，由 `ThemeProvider` 读取并应用到窗口根字体；字体缺失时回退系统字体并记录一次提示。
- 将 `TechCard`、`MetricCard`、`TechButton`、`ParameterInput` 改为最多两层实线结构，统一引用令牌。
- 页面与公共组件中的硬编码色值替换为令牌；间距仅使用 4、8、12、16、24、32；标准控件 32px，主控/模式按钮 36px，同一水平行控件高度一致。
- 动态数值（坐标、角度、转速、计时器）启用 `font.features: {"tnum": 1}` 与等宽字体，并固定宽度容器；`ForceChart` 的刷新频率由 `UiMetrics.curveRefreshHz` 驱动。
- 扩展既有 `uiLayouts` 回归，增加令牌与栅格的自动化检查。

## Non-Goals

- 不改变任何控制器行为、安全联锁、按钮语义、标定与执行逻辑。
- 不新增 `Theme.qml` 单例文件（方案已决定以 C++ `ThemeProvider` 为单一来源）。
- 不改变 QtQuick 2.15 / Controls 2.15 技术版本，不引入 Qt 6 API。
- 不重绘 3D 模型材质；`Robot3DView` 的模型原色作为模型参数单独归类，不纳入 UI 令牌。
- 不引入新的页面或业务功能，不调整七步流程结构。

## Capabilities

### New Capabilities

- `ui-design-system`：设计令牌（颜色、背景层级、语义发光色、字体与排版、间距与控件高度）的定义、配置来源与引用规则。
- `ui-layout-grid`：8px 栅格、控件标准高度、卡片层级上限、数值防抖与等宽显示、以及视觉回归检查要求。

### Modified Capabilities

- 无。`device-configuration` 仅新增 `ui.yaml` 字体键，其既有规格（缺失回退、非法值拒绝）原样适用，在设计文档中说明，不修改主规格。

## Impact

- 代码（实施阶段）：`include/sanding_ui/theme_provider.h`、`sanding_ui/src/ui_metrics_provider.cpp`（读取字体配置）、`sanding_ui/src/main.cpp`（根字体应用）、`sanding_ui/qml/components/*`、`sanding_ui/qml/pages/*`、`sanding_ui/qml/dialogs/*`、`tests/tst_workflow.cpp`。
- 配置：`build/config/ui.yaml` 新增字体键。
- 文档：`README.md`、`AGENTS.md`、`design.md`、`tasks.md`、`sanding_ui/代码说明.md` 与变更记录。
- 视觉风险：全部 8 个页面与公共组件会被修改，需按阶段提交并逐阶段截图对比。
- 运行环境风险：目标机器需安装 `HarmonyOS Sans SC`、`Microsoft YaHei` 或 `JetBrains Mono` 之一，否则回退显示不同。

## Risks

- `font.features` 在 Qt 5.15 中的支持需在 P0 以最小样例验证；不支持时回退为等宽字体加固定宽度容器。
- 32px 标准按钮在 1024 宽度下可能偏紧，需在 P1 截图确认，必要时仅调整窗口断点而不改令牌。
- 降层后卡片的层级感完全依赖背景明度差，需在对比度检查中确认正文满足 WCAG AA 4.5:1。

## Safety Impact

本变更仅调整视觉呈现。急停、安全门、示教、通信与力值状态的显示颜色语义保持不变（危险色仍表示故障/急停），不改变任何联锁判断或运动授权路径。
