# 机械臂免示教打磨软件操作界面 (sanding_ui)

基于 Qt 5.12 + QML 的机械臂免示教打磨软件操作界面，实现设备监控、工件扫描、区域规划、轨迹仿真、打磨执行等完整业务流程。

## 技术栈

| 项目 | 版本/工具 |
|------|-----------|
| Qt | 5.12.8 |
| QML | QtQuick 2.12 / Controls 2.5 / Layouts 1.12 |
| 语言 | C++17 |
| 构建 | CMake 3.16+ |
| 编译器 | GCC 9.4.0 |
| 目标平台 | Ubuntu 20.04 |

## 项目结构

```
Robotic_arm_Pro/
├── CMakeLists.txt                  # CMake 构建文件
├── build/                          # 配置、数据及构建产物
│   ├── config/                     # YAML 配置文件
│   ├── data/                       # 点云等运行数据
│   └── sanding_ui                 # 编译生成的可执行文件
├── include/sanding_ui/             # C++ 头文件 (12个)
│   ├── machine_controller.h        # 机械臂状态和 KUKA 通信
│   ├── camera_controller.h         # 相机连接和点云采集
│   ├── perception_controller.h     # 点云处理和区域结果
│   ├── planning_controller.h       # 工艺路径和运动规划
│   ├── force_controller.h          # 力数据和力控状态
│   ├── execution_controller.h      # 作业状态机和任务执行
│   ├── safety_controller.h         # 安全门、急停、报警和互锁
│   ├── recipe_manager.h            # 工艺配方管理
│   ├── task_manager.h              # 任务创建、保存和恢复
│   ├── logger.h                    # 系统日志和操作日志
│   ├── theme_provider.h            # 视觉主题配色单例
│   └── ui_metrics_provider.h       # 响应式缩放计算单例
├── sanding_ui/                     # UI 源码目录
│   ├── src/                        # C++ 源文件 (11个)
│   │   ├── main.cpp                # 入口，注册控制器和单例
│   │   └── *_controller.cpp        # 各控制器实现
│   ├── qml.qrc                     # Qt 资源文件
│   └── qml/                        # QML 界面文件
│   ├── App.qml                     # 主窗口，响应式布局
│   ├── components/                 # 可复用组件 (10个)
│   │   ├── TopStatusBar.qml        # 顶部状态栏
│   │   ├── SideNavigation.qml      # 左侧导航栏
│   │   ├── AlarmBar.qml            # 底部报警栏
│   │   ├── DeviceStatusCard.qml    # 设备状态卡片
│   │   ├── DeviceIndicator.qml     # 设备指示灯
│   │   ├── MetricCard.qml          # 指标数据卡片
│   │   ├── ParameterInput.qml      # 参数输入控件
│   │   ├── ProcessStepBar.qml      # 流程步骤条
│   │   ├── ForceChart.qml          # 力控曲线图
│   │   └── ConfirmDialog.qml       # 确认对话框
│   ├── pages/                      # 功能页面 (8个)
│   │   ├── DashboardPage.qml       # 首页总览
│   │   ├── CalibrationPage.qml     # 设备标定
│   │   ├── ScanPage.qml            # 工件扫描
│   │   ├── RegionPlanningPage.qml  # 区域规划
│   │   ├── SimulationPage.qml      # 轨迹仿真
│   │   ├── ExecutionPage.qml       # 打磨执行
│   │   ├── RecordPage.qml          # 记录维护
│   │   └── SettingsPage.qml        # 系统设置
│   └── dialogs/                    # 对话框 (4个)
│       ├── AlarmDialog.qml         # 报警详情
│       ├── RecipeDialog.qml        # 工艺配方
│       ├── TaskDialog.qml          # 新建任务
│       └── NumericKeyboard.qml     # 数字键盘
├── launch/                         # ROS 启动文件
│   └── sanding_ui.launch
├── resources/                      # 静态资源目录
    ├── icons/
    ├── images/
    └── fonts/
├── package.xml                     # ROS 包描述
└── README.md
```

## 界面布局

```
┌───────────────────────────────────────────────────────────────┐
│ 顶部状态栏：任务、设备、用户、时间                            │
├───────────────┬───────────────────────────────┬───────────────┤
│               │                               │               │
│ 左侧导航栏    │ 中央业务工作区                │ 右侧参数区    │
│ (8个页面)     │ 点云/轨迹/机器人/曲线         │ 参数与操作    │
│               │                               │               │
├───────────────┴───────────────────────────────┴───────────────┤
│ 底部报警栏：报警代码、处理建议、系统状态                      │
└───────────────────────────────────────────────────────────────┘
```

## 设计特性

- **响应式布局**：1280×800 设计基准，支持 1024px ~ 1920px+ 多断点适配
- **统一缩放**：`UiMetrics.uiScale` 控制全局字体、图标、间距缩放
- **深色工业风格**：深色背景 + 高对比度文字 + 绿/黄/红状态色
- **8 页面导航**：首页总览 → 设备标定 → 工件扫描 → 区域规划 → 轨迹仿真 → 打磨执行 → 记录维护 → 系统设置
- **安全联锁**：安全门、急停、力值超限等报警分级（信息/提示/警告/严重/紧急）
- **权限分级**：操作员 / 工艺工程师 / 系统管理员三级权限

## 配色方案

| 用途 | 色值 |
|------|------|
| 主背景 | `#10151B` |
| 一级面板 | `#19212A` |
| 二级面板 | `#222C36` |
| 分隔线 | `#34414D` |
| 主操作色 | `#00AEEF` |
| 正常状态 | `#2BCB7A` |
| 警告状态 | `#F2B84B` |
| 故障状态 | `#F04444` |
| 主要文字 | `#EDF3F7` |
| 次要文字 | `#9EABB7` |
| 禁用文字 | `#596571` |

## 编译和运行

```bash
cd build
cmake -S .. -B . \
      -DQt5_DIR=/usr/lib/x86_64-linux-gnu/cmake/Qt5 \
      -DCMAKE_BUILD_TYPE=Release
cmake --build . -j$(nproc)
./sanding_ui
```

## 前置依赖

```bash
sudo apt-get install qtbase5-dev qtdeclarative5-dev
sudo apt-get install qml-module-qtquick-controls2 \
                     qml-module-qtquick-layouts \
                     qml-module-qtquick-window2 \
                     qml-module-qtquick-templates2
```

## C++ 控制层架构

所有控制器继承 `QObject`，通过 `QQmlContext::setContextProperty` 暴露给 QML：

| 类名 | 职责 | QML 访问名 |
|------|------|-----------|
| `MachineController` | 机械臂状态 / KUKA 通信 | `MachineController` |
| `CameraController` | 相机连接 / 点云采集 | `CameraController` |
| `PerceptionController` | 点云处理 / 区域结果 | `PerceptionController` |
| `PlanningController` | 工艺路径 / 运动规划 | `PlanningController` |
| `ForceController` | 力数据 / 力控状态 | `ForceController` |
| `ExecutionController` | 作业状态机 / 任务执行 | `ExecutionController` |
| `SafetyController` | 安全门 / 急停 / 报警 | `SafetyController` |
| `RecipeManager` | 工艺配方管理 | `RecipeManager` |
| `TaskManager` | 任务创建 / 保存 / 恢复 | `TaskManager` |
| `Logger` | 系统日志 / 操作日志 | `Logger` |
| `ThemeProvider` | 视觉主题配色 | `Theme` |
| `UiMetricsProvider` | 缩放计算 | `UiMetrics` |

## 业务流程

```
设备自检 → 工件扫描 → 点云处理 → 打磨区域选择
→ 工艺参数配置 → 打磨轨迹生成 → 机器人运动预检
→ 仿真确认 → 真实打磨执行 → 数据保存与质量追溯
```

## 代码统计

- C++ 头文件: 12 个
- C++ 源文件: 11 个
- QML 文件: 22 个
- 配置文件: 3 个
- **总代码行数: ~2600**

## 版本

V1.0 — 2026-08-04 — 初始版本，完整界面框架和 C++ 控制层骨架
