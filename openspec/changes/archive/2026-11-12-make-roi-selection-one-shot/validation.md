# V1.15.2 ROI 单次按钮验证（2026-11-12）

## 修改文件

实现仅修改 `sanding_ui/qml/pages/RegionPlanningPage.qml`，真实事件回归位于 `tests/tst_workflow.cpp`。同步 README/AGENTS、QML 子目录 AGENTS、design/proposal/tasks、代码说明与本次 OpenSpec；后台 C++ ROI 计算、设备配置和六步算法未更改。

## 行为验证

- 普通按钮（checkable=false），点击高亮并使用十字光标，只为下一次框选启用模式。
- 三档实际 App.qml 中点击按钮、拖出有效矩形，释放后立即 selectRoi=false、恢复 OpenHandCursor，后台仅发出一次 pointCloudRoiSelected。
- 随后左键和中键拖动都改变 yaw，ROI 请求次数和参数保持不变，原始点云快照不变。
- 单击、2px 小框和真实 ungrabMouse 取消均退出模式且不提交额外 ROI。
- 空区域在后台报告 ROI_EMPTY 时，界面在释放阶段已退出框选，不重新进入模式。
- 开始处理导致输入不可交互、切换页面都会撤销已开启的框选；随后重新点击按钮可再次框选。
- 恢复测试参数后重新跑六步质量检查，原有视图、布局与后续回归继续通过。

## 运行结果

- `cmake --build build/pointcloud -j4`：完整构建通过。
- `ctest --test-dir build/pointcloud --output-on-failure`：workflow/point_cloud/rsi/eki 4/4 通过；仅本地模拟器。
- Xvfb 的 uiLayouts：1024×640、1280×800、1920×1080 三档通过，无 QML binding loop/ReferenceError/类型错误。字体缺失按现有机制正常回退。
- qmllint、git diff --check、OpenSpec strict 校验通过。
- `cmake --build build/stage3 --target sanding_ui -j4`：Qt Creator 当前构建同步完成；两份 CMake cache 的源码目录均为当前 Rob_arm_Pro_New。
- 日志 `/tmp/region-ctest.log`、`/tmp/region-ui.log`；截图 `/tmp/region-ui-screenshots/{1024,1280,1920}-page3.png`。

## 使用

从项目根目录运行 `./build/stage3/sanding_ui`，进入区域规划，点击“框选 ROI”并拖动选框；松开后下一次拖动直接调节视图。所有检查为离线软件验证，未连接真实设备或发送运动指令。保留已有未提交修改，未提交/推送 Git。
