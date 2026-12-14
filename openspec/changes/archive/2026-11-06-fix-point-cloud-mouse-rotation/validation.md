# 点云鼠标旋转修复验证（2026-11-06）

## 复现与修复

先仅增加鼠标事件回归与页面对象标识，在原有仅中键实现上运行 uiLayouts，扫描页左键拖动触发断言失败：`page 2 button 1 did not rotate`。日志 `/tmp/pointcloud-mouse-before.log`。

修复两页 MouseArea 的接受按钮、pressed 判断、preventStealing 和点云启用条件；提示和光标统一。未修改 C++ 点云算法、视角变换数学、采集或安全模块。

## 验证结果

- 当前 checkout：`/home/wcq/Rob_arm_Pro_New`。build/pointcloud 和 Qt Creator 采用的 build/stage3 的 CMAKE_HOME_DIRECTORY 均指向当前 checkout，Qt 组件均为 5.15.15。
- `cmake --build build/pointcloud -j4` 通过。
- `cmake --build build/stage3 --target sanding_ui -j4` 通过，同步更新 Qt Creator 的程序。
- `ctest --test-dir build/pointcloud --output-on-failure`：4/4 组通过；workflow 38、point_cloud 15、rsi 11、eki 13 项 QtTest 结果，0 失败、0 跳过。
- 扩展 uiLayouts 在真实 App.qml 上发送鼠标按下、四次移动、释放、双击及悬停事件；覆盖扫描/区域页、原始/处理点云、左键/中键、1024×640/1280×800/1920×1080。比较实际 PNG 图像变化和复位结果，并确认区域滚动位置、输入/输出快照和流程确认不变。
- 注入返回二维灰度图的模拟相机，验证两页禁用旋转，拖动不改变二维图像。测试不访问实际相机。
- Xvfb/xcb 虚拟显示下 uiLayouts：3 项结果通过，0 失败、0 跳过；原有布局/控件状态/无 binding loop 断言全部通过。
- qmllint、git diff --check、OpenSpec change 严格校验通过。规格已合入 structured-light-processing。

最终日志：`/tmp/pointcloud-ctest-final.log`、`/tmp/pointcloud-ui-visual.log`；截图：`/tmp/pointcloud-ui-screenshots/`。

## 边界

没有终止或重启操作者的应用，没有连接真实相机或发送运动指令。操作系统鼠标驱动及现场输入设备需由操作者重启更新后的程序验证。测试使用 Qt 事件及模拟相机；RSI/EKI 仅为 loopback 回归。
