## ADDED Requirements

### Requirement: Wheel zoom of point cloud previews
系统 SHALL 在扫描页和区域规划页的点云预览中支持滚轮缩放，倍率有界且可复位；缩放仅改变显示投影，不改变点云数据、处理结果或流程确认，且滚轮在预览区域内不得驱动外层滚动视图。

#### Scenario: Zoom in and out
- **GIVEN** 扫描页或区域规划页显示原始或处理点云
- **WHEN** 用户在预览上向上或向下滚动滚轮
- **THEN** 显示按有界倍率放大或缩小的点云图像，倍率随事件更新并可经预览统计观察

#### Scenario: Zoom limits and invalid input
- **GIVEN** 点云预览已显示
- **WHEN** 用户持续同向滚动或提交非有限滚轮增量
- **THEN** 倍率不超过上下限，非有限输入被忽略，不产生异常图像或崩溃

#### Scenario: Reset restores the view
- **GIVEN** 视角已被旋转或缩放
- **WHEN** 用户在预览上双击复位
- **THEN** 方向与倍率同时恢复初始值，显示复位后的图像

#### Scenario: Scroll container
- **GIVEN** 区域规划页显示点云预览，且预览位于滚动容器内
- **WHEN** 用户在预览上滚动滚轮
- **THEN** 区域页滚动位置保持不变，图像按倍率变化，且流程确认与点云数据不变

#### Scenario: Two dimensional image
- **GIVEN** 当前显示二维相机图片而非点云预览
- **WHEN** 用户滚动滚轮
- **THEN** 不触发缩放，且流程确认与点云数据不变
