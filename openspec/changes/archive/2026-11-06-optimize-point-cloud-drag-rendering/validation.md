# 点云拖动性能验证（2026-11-06）

## 复现与性能对比

测试输入为 60 万点合成曲面，连续调用 60 次旋转。旧实现的回归断言因逐次同步重绘失败，作为优化前证据保留；优化后该断言通过。

| 观察项 | 优化前 | 最终实现 |
|---|---:|---:|
| 60 次请求的主线程提交耗时 | 9095.35 ms | 0.006172 ms |
| 突发提交中同步发布的图像 | 60 张 | 0 张（后台合并后发布） |
| 拖动预览后台生成耗时 | 未分离 | 20.7625 ms，5 万显示点 |
| 松手较细预览后台生成耗时 | 未分离 | 59.4496 ms，50 万显示点 |

提交耗时仅统计姿态累计与调度，不包含后台绘图/PNG/Base64、QML 解码或屏幕显示延迟。后台帧计时包含投影/绘图/编码，缓存已准备；不是机器人/相机现场性能保证。500 ms 持续输入及末次排空期间观察到 16 次发布，并验证启动频率上限及持续更新；不能直接将此数换算为固定屏幕帧率。

## 构建和自动化

- `build/pointcloud`、`build/stage3` 的 CMAKE_HOME_DIRECTORY 均已确认指向 `/home/wcq/Rob_arm_Pro_New`，Qt 5.15.15。
- `cmake --build build/pointcloud -j4`：通过。
- `cmake --build build/stage3 --target sanding_ui -j4`：通过，同步更新 Qt Creator 程序。
- CTest：4/4 组通过，workflow 40、point_cloud 15、rsi 11、eki 13 项 QtTest 结果（含初始化和清理），总计 79，失败 0、跳过 0。
- 新增回归覆盖：突发请求不逐次同步绘图、最新姿态、连续更新与限频、显示点数上限、主线程心跳、松手细节恢复、复位阻断旧帧、新输入替换、实际点云摘要不变、二维图片/断开不被旧帧覆盖、清空释放源数据、活动任务析构及配置交叉范围/非法回退。
- 真实页面鼠标测试更新为等待后台最终帧；覆盖左/中键、原始/处理点云、双击、悬停、滚动抓取及二维图片禁用。
- qmllint、git diff --check、OpenSpec change 严格校验通过。

## 视觉复查

Xvfb/xcb 软件渲染下 uiLayouts：3 项结果通过，0 失败、0 跳过。检查 1024×640、1280×800、1920×1080；无 binding loop、操作控件无溢出，输入切换后等待实际 Image.source 和 Image.Ready，截图前再等待一帧。人工查看扫描/区域页，确认截图显示正确点云而非上一张二维图片。

系统缺少配置中的两种字体，按已有策略回退 Noto Sans CJK SC / DejaVu Sans Mono。

## 记录与边界

- 优化前：`/tmp/pointcloud-drag-before.log`。
- 最终回归：`/tmp/pointcloud-ctest-final.log`、`build/pointcloud/Testing/Temporary/LastTest.log`。
- 视觉：`/tmp/pointcloud-ui-visual.log`、`/tmp/pointcloud-ui-screenshots/`。
- 点云仅对显示采样；实际处理/统计/导出使用原始或处理的完整快照，校验摘要保持一致。
- 未终止操作者程序、连接真实相机或发送运动指令；在线回归使用模拟后端，RSI/EKI 仅为 loopback。
