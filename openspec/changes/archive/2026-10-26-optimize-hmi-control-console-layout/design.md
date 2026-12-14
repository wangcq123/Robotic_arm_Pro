# Design: HMI 工业控制台布局与视觉

## Current code

- `App.qml` 当前为顶栏、左导航、中央 StackLayout、右侧 ProcessStepBar、底部 AlarmBar。
- `DashboardPage.qml` 为六张设备卡、快捷操作和任务信息，没有三维主工作区或底部工艺看板。
- `ThemeProvider` 已集中管理颜色、间距和高度；`UiMetricsProvider` 负责缩放和字体。
- `Robot3DView` 已提供异步 STEP 模型和视角交互；`ForceChart` 是演示序列，并非传感器实时曲线。
- `tests/tst_workflow.cpp` 已覆盖主题令牌、QML 扫描、8 页面和三档布局。

## Decisions

### D1 全局结构

采用顶部 56px、底部 32px（设计基准，均乘 uiScale）、左侧导航、中央顶部横向步骤条。步骤条不再占用右侧整列，所有页面共享同一工作流状态。窄屏仅隐藏步骤副标题等非关键信息，不隐藏刷新、回退和重置。

### D2 首页信息架构

主区约 7:5：左侧复用 Robot3DView 和底部任务/自检入口，右侧为机械臂、相机、力控、主轴 2×2 卡片。底部约 5:7：任务与工艺摘要、明确标识的演示力控曲线。所有尺寸由 Layout 和 UiMetrics 计算，不使用大量固定坐标。

### D3 视觉令牌

参考原型采用 `bgCanvas #070D17`、`bgCardTop #0E1A2B`、`bgElevated #162842`、`primaryBlue #00A8FF`、`primaryCyan #00E5FF`、`successGreen #00E676`、`warningAmber #FFB300`、`dangerRed #FF1744`、`borderMuted #1E3452`。文字保持高对比层级，旧 Theme 属性继续映射。状态色仅表达状态，危险色不作装饰。

### D4 数据可信度

设备卡指标仅绑定已有属性：机器人协议/连接/反馈、相机厂商/点云、力值/限值、主轴配置和轨迹摘要。无有效数据使用 `--`、未配置或无有效反馈。ForceChart 标题持续标明演示，不增加实时采样表述。底部安全栏移除没有数据来源的网络、存储和 PLC 指示。

### D5 线程和生命周期

本变更不新增线程模型。STEP 仍由 QtConcurrent 后台加载并经现有机制回主线程；首页 Robot3DView 随页面栈保持实例，不改变 PersistentOpenGLContext/PersistentSceneGraph 设置。首页与标定页可同时持有 StepGeometry，后台任务通过互斥锁串行进入 OpenCASCADE，避免并发访问 OCC 全局状态；UI 线程不等待解析。

## Responsive strategy

- 1024×640：使用现有 narrowMode；缩短顶栏次要文本和步骤副标题，卡片保留主要状态与指标，所有操作保持可达。
- 1280×800：设计基准，完整呈现 7:5 主区与 5:7 底部看板。
- 1920×1080：按比例扩展，不增加重复面板，限制文本省略和数值抖动。

## Validation

- 更新主题令牌、顶/底栏高度和布局测试。
- 检查横向流程条位置、三个流程操作、首页四个主要区域和 8 页面切换。
- 运行标准 CMake 构建、全量 CTest、qmllint 和三档截图检查；关注 binding loop 与 OpenGL 错误。
- 完整风格规范同步到根目录 `design.md` 和现有视觉方案文档。
