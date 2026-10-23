## 四、QML 子目录专项规则

`sanding_ui/qml/AGENTS.md` 只写界面专项要求：

```markdown
# QML 开发规则

本文件适用于 sanding_ui/qml 目录。

## 技术版本

- QtQuick 2.15
- QtQuick.Controls 2.15
- QtQuick.Layouts 1.15
- Qt 5.15.15

不得使用 Qt 6 或高于 Qt 5.15 的 QML API。

## 界面规范

- 设计基准为 1280×800；
- 使用 UiMetrics 实现响应式缩放，表达式直接引用 `UiMetrics.uiScale` 保持响应式绑定；
- 使用 Theme 统一管理颜色；禁止在 QML 中书写裸 HEX（三维模型材质参数除外，须使用模型令牌）；
- 背景层级使用 `bgCanvas/bgCardTop/bgCardBottom/bgSlot/bgHudOverlay`；
- 语义色仅用于激活态、核心读数与边角高光；不得用危险色做装饰；
- 间距、内边距仅使用 `Theme.space4/8/12/16/24/32`；
- 标准控件高度：顶栏 `Theme.heightTopBar`、底栏 `heightStatusBar`、面板标题 `heightPanelHeader`、
  标准控件 `heightControl`、主控按钮 `heightControlPrimary`；同一行控件必须等高；
- 卡片与按钮实线嵌套不超过两层，禁止用额外实线框实现光晕；
- 动态数值使用 `UiMetrics.fontFamilyMono`，并用 `TextMetrics` 或固定宽度防止位数变化抖动；
- 页面使用 Layout 管理主要布局；
- 禁止依赖大量固定坐标定位；
- 公共控件优先放入 components；
- 页面不得直接操作机械臂、相机或力传感器；
- 危险操作必须使用 ConfirmDialog 二次确认。

## 验证要求

修改后检查：

- 1280×800 下无遮挡、无溢出；
- 1024px 和 1920px 宽度下布局正常；
- QML 控制台无 binding loop；
- 页面切换无资源销毁或 OpenGL 错误；
- 禁用、报警、离线状态具有明确视觉反馈。
```

## 变更记录

- 2026-09-09 V1.2：QtQuick/Controls 2.15、Layouts 1.15；流程常驻右侧，参数面板位于设备标定。
- 2026-10-23 V1.12：赛博工业暗黑风令牌、8px 栅格、标准控件高度、两层实线、等宽数值与 `tnum` 回退。
