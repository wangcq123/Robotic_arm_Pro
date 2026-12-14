# 软件验证记录（2026-11-11，V1.15）

## 环境与范围

Ubuntu 20.04，Qt 5.15.15，当前 Rob_arm_Pro_New 源码。build/pointcloud 和 Qt Creator 的 build/stage3 两个 CMAKE_HOME_DIRECTORY 均已核对为当前项目。全程未连接真实相机、机器人或发送运动指令；RSI/EKI 仅使用本地 loopback 模拟器。

## 验证结果

- build/pointcloud 完整构建通过；build/stage3 的 sanding_ui 同步构建通过。
- 完整 CTest：workflow、point_cloud、rsi、eki 四组通过（QtTest 记录分别 49/20/11/13，包含初始化/清理），无失败或跳过。最终日志为 /tmp/region-ctest.log；QtTest 明细为 build/pointcloud/Testing/Temporary/LastTest.log。
- Xvfb 真实 App.qml 三档 1024×640、1280×800、1920×1080 布局与鼠标回归通过，包含五步参数切换、收起参数、底部质量/确认可达，原始/处理视图、旋转/滚轮/复位与二维图片禁用。处理结束保留操作员选择的原始模式。
- Xvfb 日志无 binding loop / ReferenceError / 类型错误。HarmonyOS Sans SC 和 JetBrains Mono 未安装，按原有回退机制使用 Noto Sans CJK SC / DejaVu Sans Mono；不是界面错误。
- qmllint 检查区域页和两个新增组件通过；git diff --check 通过；OpenSpec strict 校验通过。
- 新增算法回归：完整平面覆盖与变换往返、法向方向、退化邻域、真实统计离群点剔除、缺少来源/夹具/参考面的 PENDING、质量失败、取消与预算。
- 新增集成回归：预处理成功不能放行、阈值变化复用法向缓存、非法字段撤销下游、标定/新输入/取消拒绝旧结果、配方规则有效/缺失/删除、规划端复核、视角/对比不改变版本、ROI 框选回填。
- 8 万点纯平面全五步处理：单独回归约 2.51 秒，处理期间 UI 定时器执行 251 次并反复旋转与切换原始/对比；输入快照和输入版本保持不变，质量通过。此数值仅为本机一次离线记录，不作为现场吞吐或帧率承诺。

沙箱最初禁止本地 socket 和 Xvfb 显示，相关模拟器/界面检查在获得权限后于沙箱外重跑；最终结果没有跳过失败用例。

## 本次修改文件

- 页面/组件：`sanding_ui/qml/pages/RegionPlanningPage.qml`、`components/InspectionParamField.qml`、`components/InspectionToggle.qml`、`sanding_ui/qml.qrc`。
- 点云与预览：`include/sanding_ui/{point_cloud_processing,perception_controller,camera_controller}.h`、`sanding_ui/src/{point_cloud_inspection,perception_inspection,perception_controller,camera_controller}.cpp`。
- 交接/接线：`include/sanding_ui/planning_controller.h`、`sanding_ui/src/{planning_controller,workflow_controller,main,recipe_manager}.cpp`。
- 构建/配置/回归：`CMakeLists.txt`、`build/config/device.yaml`、`tests/tst_point_cloud.cpp`、`tests/tst_workflow.cpp`。
- 文档：`README.md`、`AGENTS.md`、`sanding_ui/qml/AGENTS.md`、`proposal.md`、`design.md`、`tasks.md`、`sanding_ui/代码说明.md` 及本次 OpenSpec 变更/主规格。

原有其他未提交修改保留；未提交或推送 Git。

## 可复现命令

```bash
cmake -S . -B build/pointcloud -DSANDING_QT_ROOT="$HOME/anaconda3/envs/qt515" -DCMAKE_BUILD_TYPE=Release
cmake --build build/pointcloud -j4
ctest --test-dir build/pointcloud --output-on-failure
xvfb-run -a -s '-screen 0 1920x1080x24' env QT_QPA_PLATFORM=xcb QT_QUICK_BACKEND=software LIBGL_ALWAYS_SOFTWARE=1 SANDING_TEST_SCREENSHOTS=/tmp/region-ui-screenshots build/pointcloud/tst_workflow uiLayouts
```

截图：/tmp/region-ui-screenshots/{1024,1280,1920}-page3.png，另有高级算子标签 -page3-pipeline.png。这些截图使用实际生成的离线点云，质量阈值在测试中显式给定，数值由算法计算。

## 未包含的现场能力

- 自动模板/CAD 配准、任意曲面面积覆盖率、真实手眼 TF 或 ROS 消息发布。
- RVC 现场采集质量、夹具测量/坐标链正确性、现场配方阈值整定。
- 机器人规划、碰撞检测、力控、真实运动与安全认证；结果保持 hardwareValidated=false，后续轨迹/预检仍明确为演示。


## OpenSpec 收尾

本次增量已合入 `openspec/specs/structured-light-processing/spec.md` 与 `openspec/specs/workflow/spec.md`，全部软件任务完成后归档到本目录。原有 `redesign-region-planning-console`、`add-point-cloud-operator-pipeline` 等未完成/待现场验收变更保留，未修改其完成状态。
