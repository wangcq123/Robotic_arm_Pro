# V1.15.1 首步降采样验证（2026-11-11）

## 修改范围

- `point_cloud_processing.h` / `point_cloud_inspection.cpp`：六阶段及固定首步体素质心降采样，后续不重复。
- `perception_controller.h/.cpp` / `perception_inspection.cpp`：六阶段缓存、参数失效、计数、预览、配方/标定/质检与不可变交接索引。
- `RegionPlanningPage.qml` / `PointCloudProcessingPanel.qml` / `PointCloudOperatorEditor.qml`：独立首步、参数和真实统计；区域高级列表仅展示剩余滤波算子，扫描页保留完整列表。
- `workflow_controller.cpp`：区域确认提示同步六步。
- 两个点云/工作流测试文件、README/AGENTS/design/proposal/tasks/代码说明及 OpenSpec；device.yaml 仅补充现有 voxel_mm 注释，不更改默认值或设备配置。

## 实现与回归证据

1. 8 个输入点在 4 个体素内降为 4 个质心（第一个 X=0.5）；随后 ROI 从 X=0.6 开始，得到 3 点。该结果与先裁剪再降采样不同，证明实际顺序已调整。
2. 原始输入仍为 8 点；通用列表重排、移除体素后首步仍计算体素质心。滤波阶段不再体素化，即使构造上游冻结后改变调用参数的测试也不重复降采样。
3. 输入点数 8 超过工作点上限 4，首步降至 4 后可继续；保留既有资源预算和最少点数验证。
4. 控制器首步可单独运行，立即提供实际输出及预览快照；ROI 变化保留降采样缓存，去噪参数及高级滤波算子编辑保留降采样/ROI，体素变化撤销全部下游。
5. 既有定位、法向、配方、质检、取消、输入/标定失效和规划交接回归随六步索引同步通过；8 万点连续六阶段约 2.67 秒，UI 定时器响应 267 次；仅为本机离线记录。

## 执行与检查

- build/pointcloud 完整构建与 build/stage3 的 sanding_ui 构建通过，Qt Creator 启动使用当前工作区的新界面。
- 完整 CTest：workflow、point_cloud、rsi、eki 4/4 通过（QtTest 记录分别 50/21/11/13，含初始化/清理），无跳过。日志 `/tmp/region-ctest.log`；明细 `build/pointcloud/Testing/Temporary/LastTest.log`。
- qmllint 检查三个 QML 文件通过；git diff --check 与 OpenSpec strict 校验通过。
- 三档真实 App.qml/Xvfb 检查：1024×640、1280×800、1920×1080，六步按钮可读、降采样字段/点数可见、体素输入框完整位于滚动视口内、主操作可达，视图/鼠标与高级编辑器回归；日志 `/tmp/region-ui.log`，截图 `/tmp/region-ui-screenshots/{1024,1280,1920}-page3.png`。

## 运行

```bash
cmake --build build/pointcloud -j4
ctest --test-dir build/pointcloud --output-on-failure
./build/stage3/sanding_ui
```

进入区域规划第1步“降采样”，确认来源、编辑体素边长（mm），可取消“继续执行后续步骤”只运行首步。边长越大通常保留点越少；若各点原本落在不同体素内，点数可能保持不变。

全部为离线软件验证，无真实设备连接、部署或运动。

规格已合入 structured-light-processing/workflow 主规格，软件任务全部完成并归档；此前其他变更与未提交修改保持原有状态，未执行 Git 提交或推送。
