# AGENTS.md

## 1. 项目说明

本项目为机械臂免示教打磨系统，包含：

- Qt 5.12 + QML 人机界面；
- KUKA KR210 机械臂控制；
- RVC 3D 相机及海康相机接入；
- 点云处理与打磨区域识别；
- 工艺路径和机械臂运动规划；
- 力控、安全联锁和打磨任务执行；
- OpenCASCADE STEP 模型解析；
- Qt3D 三维可视化；
- ROS2 foxy 系统集成。

目标平台为 Ubuntu 20.04，主要语言为 C++17。

## 2. 开发前强制检查

修改代码前必须：

1. 阅读本文件；
2. 阅读项目根目录 README.md；
3. 检查当前目录及父目录中的 AGENTS.md；
4. 阅读相关模块现有代码；
5. 检查 CMakeLists.txt、package.xml、launch 和 config；
6. 确认工作区中是否存在用户未提交的修改；
7. 不得覆盖与当前任务无关的修改。

禁止在未了解现有结构的情况下直接新增模块或更换框架。

## 3. 开发原则

- 优先修改现有模块，不重复创建功能相同的类；
- C++ 代码遵循 C++17；
- 类名使用 PascalCase；
- 函数和变量使用 lowerCamelCase；
- 常量使用 kPascalCase；
- 头文件放入 include/sanding_ui；
- 实现文件放入 sanding_ui/src；
- QML 公共组件放入 qml/components；
- 页面放入 qml/pages；
- 对话框放入 qml/dialogs；
- 中文编写业务注释；
- 不在代码中硬编码设备地址、路径和工艺参数；
- 可配置参数必须进入 config 或 QSettings。

## 4. 架构边界

- QML 只负责界面显示、输入和轻量交互；
- 设备通信、状态机和算法不得直接写在 QML 中；
- C++ Controller 负责业务协调；
- 相机、机械臂、力传感器通信不得阻塞 UI 线程；
- STEP 解析、点云处理和轨迹规划必须异步执行；
- QML 与 C++ 通过 property、signal、slot 和 Q_INVOKABLE 交互；
- 不允许跨模块直接访问内部成员。

## 5. 安全要求

涉及机械臂真实运动时必须满足：

- 默认禁止自动执行真实运动；
- 仿真和真实执行必须具有明确模式标识；
- 急停、安全门、通信状态和力值限制必须参与联锁；
- 通信中断时进入安全状态；
- 不得绕过 SafetyController；
- 修改速度、加速度、力值或工作空间限制时必须明确说明；
- 未经确认不得自动发送机械臂运动指令。

## 6. 构建与验证

标准构建命令：

```bash
cmake -S . -B build \
  -DQt5_DIR=/usr/lib/x86_64-linux-gnu/cmake/Qt5 \
  -DCMAKE_BUILD_TYPE=Release

cmake --build build -j$(nproc)
```
