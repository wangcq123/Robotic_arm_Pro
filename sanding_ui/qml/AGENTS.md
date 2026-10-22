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
- 使用 Theme 统一管理颜色；
- 禁止在页面中重复硬编码主题色；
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
