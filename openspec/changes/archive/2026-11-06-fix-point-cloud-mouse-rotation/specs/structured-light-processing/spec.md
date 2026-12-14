## ADDED Requirements

### Requirement: Mouse rotation of point cloud previews
系统 SHALL 在扫描页和区域规划页的点云预览中支持左键或中键拖动旋转、双击复位；拖动不被外层滚动视图接管，操作仅改变视角。

#### Scenario: Rotate raw and processed clouds
- **GIVEN** 扫描页或区域规划页显示原始或处理点云
- **WHEN** 用户按住左键或中键并拖动
- **THEN** 显示旋转后的点云图像，区域页滚动位置保持不变，点云数据和流程确认不变

#### Scenario: Reset the view
- **GIVEN** 点云视角已被拖动改变
- **WHEN** 用户在预览上双击左键或中键
- **THEN** 视角恢复初始方向

#### Scenario: Hover or two dimensional image
- **GIVEN** 用户没有按下鼠标，或当前显示二维相机图片
- **WHEN** 鼠标在预览范围移动
- **THEN** 不触发点云旋转
