# 点云滚轮缩放验证（2026-11-06）

## 背景与范围

历史实现的点云预览只支持左/中键拖动旋转与双击复位，V1.14.1 提案把缩放列为非目标，区域页滚轮由 ScrollView 用于翻页。本次补齐有界滚轮缩放，仅改变显示投影；不访问真实结构光相机、不执行真实机器人运动。

## 构建与自动化

- 新配置独立验证目录 `build/verify-wheel-zoom`（Qt 5.15.15）；原 `build/qt515` 的 CMakeCache 仍指向旧路径 `/home/wcq/Robotic_arm_Pro`，未用于本次验证。
- `cmake --build build/verify-wheel-zoom -j4`：通过（sanding_ui、tst_workflow、tst_rsi、tst_eki、sanding_rsi_runtime）。
- `ctest --test-dir build/verify-wheel-zoom --output-on-failure`：4/4 组通过（workflow 30.38 s、point_cloud、rsi、eki），失败 0。
- 单独运行 `tst_workflow pointCloudWheelZoom`：PASS；`uiLayouts` 中三档尺寸（1024×640 / 1280×800 / 1920×1080）真实页面回归通过，QML 引擎 warnings 断言为空。
- `qmllint` 检查 ScanPage.qml、RegionPlanningPage.qml：语法通过（Theme/UiMetrics 等上下文属性告警按既有约定忽略）。
- 同步重建用户常用入口：`cmake --build build/stage3 --target sanding_ui -j4`、`cmake --build build/pointcloud --target sanding_ui -j4`：通过。

## 新增回归

- C++ `pointCloudWheelZoom`：向上/向下滚轮改变 frameSource 与已渲染 zoom 统计；0、NaN、Inf 增量不提交帧；连续同向滚动在 8.0 / 0.2 饱和，饱和后不再发布新帧；复位恢复 1.0 倍与初始图像；原始点云 SHA256 摘要不变。
- 真实 QML `uiLayouts`：向两页发送 `QWheelEvent`（Qt 5.15 的 QtTest 未提供 mouseWheel），覆盖扫描/区域页、原始/处理点云；验证图像随倍率变化、区域页 contentY 不变、原始/处理快照与流程步骤不变、双击复位恢复倍率与图像；二维相机图片下滚轮不改变预览或倍率。

## 边界

- 验证使用 offscreen/software 渲染后端与模拟相机后端，不代表真实设备上的点云单位、噪声或交互手感。
- 滚轮缩放只作用于预览投影，不代表测量、CAD 配准或机器人定位；真实运动默认关闭，未进行现场验收。
