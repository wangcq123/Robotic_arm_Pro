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
- 标准控件高度：顶栏 56、底栏 32、面板标题 `heightPanelHeader`、
  标准控件 `heightControl`、主控按钮 `heightControlPrimary`；同一行控件必须等高；
- 七步流程在中央顶部横向常驻；首页按 3D/设备矩阵与任务工艺/演示曲线分区；
  无反馈数据显示未连接/未配置/--，演示数据必须明确标识，完整风格见根目录 design.md 第 9.2 节；
- 卡片与按钮实线嵌套不超过两层，禁止用额外实线框实现光晕；
- 动态数值使用 `UiMetrics.fontFamilyMono`，并用 `TextMetrics` 或固定宽度防止位数变化抖动；
- 页面使用 Layout 管理主要布局；
- 禁止依赖大量固定坐标定位；
- 公共控件优先放入 components；
- 点云预览：左键或中键拖动、滚轮缩放、双击复位；仅在点云视图启用 MouseArea，拖动使用 preventStealing 防止滚动容器抢占，滚轮在 onWheel 中调用 CameraController.zoomPointCloud 并置 wheel.accepted = true 阻止区域页翻页；按下通知 beginPointCloudInteraction，释放/取消通知 endPointCloudInteraction，两页 Image 必须异步解码，不能在 QML 遍历或编码点云；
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
- 2026-10-26 V1.13：高密度工业控制台、顶部横向流程、首页 3D/设备/工艺看板、顶栏 56/底栏 32 与可信数据标识。

- 2026-11-06 V1.14.1：统一点云预览左/中键旋转、双击复位与滚动抓取保护，增加鼠标事件回归。

- 2026-11-06 V1.14.2：点云按下/释放交互画质与异步预览，图像/复位回归需等待 pointCloudPreviewBusy 结束。

- 2026-11-06 V1.14.3：点云 MouseArea 增加 onWheel 滚轮缩放并阻止滚动容器翻页，提示统一为拖动/滚轮/双击；复位同时恢复倍率。

- 2026-11-11 V1.15：区域规划采用五步处理与质量底栏，侧栏参数可收起；原始/处理/对比保持 source/mm 坐标，Shift 平移、框选 ROI 与预置视角经 C++ 完成；参数字段/开关复用 InspectionParamField/InspectionToggle。确认按钮必须同时满足质量门禁与工作流条件，不能沿用 workpieceLocated 作为质量通过。

- 2026-11-11 V1.15.1：区域流程改为降采样/裁剪/去噪/定位/法向/质检六步；首步独立编辑体素边长和显示实际点数，区域高级编辑器使用 stageProcessingMode，仅列剩余滤波算子；扫描页保留完整列表。

- 2026-11-12 V1.15.2：框选 ROI 必须由普通按钮触发，仅使用一次；释放时立即退出，取消、切页及输入不可用也清除模式。旋转/Shift 平移与后台 ROI 算法继续沿用现有接口。
