# STEP Geometry Specification

## Purpose

在后台异步解析 STEP 模型，生成带法线的三角网格供 Qt3D 显示，并使用基于文件指纹的二进制缓存避免重复解析。

## Requirements

### Requirement: 异步解析 STEP

系统 SHALL 在后台线程解析 STEP 文件，解析期间不得阻塞界面；解析完成后 SHALL 在主线程更新几何并发出完成信号。

#### Scenario: 加载模型
- **WHEN** 用户选择 STEP 文件
- **THEN** 系统在后台解析并三角化，完成后在主线程提供可渲染的网格

#### Scenario: 解析失败
- **GIVEN** 文件不存在或无法读取
- **WHEN** 发起解析
- **THEN** 系统发出包含可定位信息的错误，且不产生部分渲染状态

### Requirement: 三角化与法线

系统 SHALL 使用 OpenCASCADE 对模型进行三角化，并为生成的网格计算法线，以便正确渲染。

#### Scenario: 生成可渲染网格
- **WHEN** STEP 解析成功
- **THEN** 输出包含三角面片与顶点法线的网格数据

### Requirement: 二进制缓存

系统 SHALL 以源文件 SHA1、版本、文件大小与时间戳作为缓存键生成缓存文件；缓存命中时 SHALL 跳过解析直接加载，缓存读取 SHALL 做长度与边界校验。

#### Scenario: 缓存命中
- **GIVEN** 同一源文件与版本此前已解析并缓存
- **WHEN** 再次加载该文件
- **THEN** 系统从缓存读取网格而不再调用 OpenCASCADE 解析

#### Scenario: 缓存损坏
- **GIVEN** 缓存文件长度或版本与当前源文件不匹配
- **WHEN** 尝试加载缓存
- **THEN** 系统判定缓存无效并重新解析源文件

### Requirement: 加载中切换模型

系统 SHALL 处理解析进行期间用户选择新模型的情况；新的加载请求不得被静默丢弃，最终界面 SHALL 显示用户最后选择的模型。

#### Scenario: 解析期间选择新文件
- **GIVEN** 一个解析任务正在进行
- **WHEN** 用户选择另一个 STEP 文件
- **THEN** 系统最终加载并显示用户最后选择的文件，而不是保留旧模型或丢失新请求
