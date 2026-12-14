# 验证记录（2026-11-05）

## 环境与构建

- 当前 checkout：`/home/wcq/Rob_arm_Pro_New`，独立 `build/pointcloud/CMakeCache.txt` 的 CMAKE_HOME_DIRECTORY 已确认指向此处。
- Qt 5.15.15、C++17、Release；未使用指向旧 checkout 的 build/qt515 缓存。
- `cmake -S . -B build/pointcloud -DSANDING_QT_ROOT=/home/wcq/anaconda3/envs/qt515 -DCMAKE_BUILD_TYPE=Release` 成功。
- `cmake --build build/pointcloud -j4` 成功。

## 自动化结果

最终 `ctest --test-dir build/pointcloud --output-on-failure`：4/4 组通过，0 失败。

| 组 | QtTest 通过数（含初始化和清理） | 失败 | 跳过 |
|---|---:|---:|---:|
| workflow | 38 | 0 | 0 |
| point_cloud | 15 | 0 | 0 |
| rsi | 11 | 0 | 0 |
| eki | 13 | 0 | 0 |

点云测试覆盖噪声/无效点、ROI、体素质心、连通区域、预算/取消、ASCII/二进制 PLY/PCD、大小端、字段重排、单位转换、畸形/截断/超限及保存重读。工作流新增模拟在线/离线一致性、9 万点后台处理及事件循环响应、最新帧替换、输入限额配置、无后端离线加载、异步导出、取消/新输入丢弃旧结果与取消后恢复流程。

初次沙箱测试因本机 socket 绑定被禁止导致现有 RSI/EKI loopback 测试失败；经授权在沙箱外重跑后全部通过，未连接真实设备。

## 界面与规格

- qmllint：PointCloudProcessingPanel、ScanPage、RegionPlanningPage 全部通过。
- 三档布局：1024×640、1280×800、1920×1080；新增面板横向边界、扫描操作可达、ROI 展开、开关文字不截断及 QML warnings 检查通过。
- Xvfb/xcb 软件渲染复查：uiLayouts 通过，无跳过，人工查看扫描/区域页截图确认深色输入可读。窗口尺寸变化的断言等待响应式绑定完成，避免 XCB 异步事件造成误报。
- 截图：`/tmp/pointcloud-ui-screenshots/`；日志：`/tmp/pointcloud-ctest-final.log`、`/tmp/pointcloud-ui-visual.log`。
- 系统缺少配置中的 HarmonyOS Sans SC / JetBrains Mono，按已有策略回退 Noto Sans CJK SC / DejaVu Sans Mono，未出现 binding loop。
- OpenSpec change 严格校验、git diff --check 通过；已合并主规格并归档。

## 验证边界

在线通路使用注入的模拟相机后端；RSI/EKI 仅使用 loopback。未执行真实相机连接/采集、机器人运动、力控或现场验收。处理结果是相机坐标系毫米 XYZ 和几何候选区域，不是 CAD 配准、机器人定位或可执行打磨轨迹。暂不支持 PCD binary_compressed、PLY 顶点 list 属性；颜色和强度不进入处理输出。
