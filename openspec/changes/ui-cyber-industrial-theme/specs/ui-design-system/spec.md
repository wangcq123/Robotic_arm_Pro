## ADDED Requirements

### Requirement: 设计令牌单一来源

界面颜色、背景层级、语义发光色、文字层级、字体栈、间距模数与控件高度 SHALL 由 C++ `ThemeProvider` 统一定义，并以只读属性暴露给 QML。QML 组件 SHALL 通过 `Theme` 引用令牌，SHALL NOT 直接书写十六进制色值（设备三维模型材质参数除外）。

#### Scenario: 组件引用令牌

- **GIVEN** 一个页面或公共组件需要绘制背景或文字
- **WHEN** 开发者设置其颜色
- **THEN** 颜色来自 `Theme` 令牌属性，而不是内联的 `#RRGGBB` 字面量

#### Scenario: 模型材质例外

- **GIVEN** `Robot3DView` 需要设置机器人模型的漫反射与高光颜色
- **WHEN** 颜色被设置
- **THEN** 颜色来自独立的模型材质令牌，并与 UI 令牌分组管理

#### Scenario: 禁用纯黑与纯白

- **GIVEN** 任意界面背景、面板或文字
- **WHEN** 渲染该元素
- **THEN** 其颜色不得为 `#000000` 或 `#FFFFFF`

### Requirement: 背景层级分界

界面 SHALL 通过背景明度差区分层级，包括底层画布、卡片渐变顶色与底色、内凹数据槽、以及半透明悬浮层。同一层级的内容 SHALL 使用同一层级令牌。

#### Scenario: 数值槽内凹

- **GIVEN** 一个用于显示数值、代码或日志的区域
- **WHEN** 该区域渲染
- **THEN** 其背景使用内凹槽位令牌，明度低于所在卡片

#### Scenario: 悬浮工具栏

- **GIVEN** 工具栏悬浮于 3D 或视觉视口之上
- **WHEN** 工具栏渲染
- **THEN** 其背景使用悬浮层令牌，透明度约为 70%

### Requirement: 语义发光色用途约束

荧光点缀色 SHALL 仅用于激活态、核心读数与边角高光，并按语义分组：主控科技青用于选中与指令读数，安全翠绿用于正常与实际值，警示琥珀用于预警与待机，危险珊瑚红用于急停与故障。危险色 SHALL NOT 用于非故障的装饰。

#### Scenario: 故障语义保持

- **GIVEN** 急停被按下或存在限位报警
- **WHEN** 对应状态显示
- **THEN** 使用危险色令牌，且与联锁判断结果一致

#### Scenario: 装饰不占用语义色

- **GIVEN** 面板顶部的装饰性高光线
- **WHEN** 其颜色被设置
- **THEN** 使用主控科技青或边框静默令牌，不使用危险色或警示色

### Requirement: 字体与排版层级

界面 SHALL 定义中文字体栈与等宽数据字体栈，并按五个层级（核心大数、面板主标题、正文与按钮、辅助标签、单位与弱提示）设置字号、字重与颜色令牌。字体配置 SHALL 来自 `ui.yaml` 的 `fontFamily` 与 `fontFamilyMono`。

#### Scenario: 字体配置生效

- **GIVEN** `ui.yaml` 指定了 `fontFamily` 与 `fontFamilyMono`
- **WHEN** 应用启动
- **THEN** 窗口根字体与等宽数据字体使用配置值

#### Scenario: 字体缺失回退

- **GIVEN** 配置的字体在当前系统中不存在
- **WHEN** 应用启动
- **THEN** 界面使用系统回退字体，记录一次可定位提示，且界面仍可正常显示

#### Scenario: 字号随窗口缩放

- **GIVEN** 窗口尺寸变化导致 `UiMetrics.uiScale` 改变
- **WHEN** 字号被计算
- **THEN** 字号按缩放系数同步变化，不改变层级关系

### Requirement: 配置与令牌兼容

令牌改造 SHALL 保留既有 `ThemeProvider` 属性名的可用性，直到所有调用方迁移完成。`ui.yaml` 中缺失的新字体键 SHALL 使用内置默认值，不得导致启动失败。

#### Scenario: 旧属性仍可读取

- **GIVEN** 尚未迁移的页面仍引用旧的 `Theme` 属性
- **WHEN** 页面加载
- **THEN** 页面正常渲染，且不产生绑定错误

#### Scenario: 旧配置文件兼容

- **GIVEN** `ui.yaml` 中没有 `fontFamily` 与 `fontFamilyMono`
- **WHEN** 应用启动
- **THEN** 使用内置字体默认值并正常启动
