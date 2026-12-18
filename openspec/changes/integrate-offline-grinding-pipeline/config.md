# 1.2 离线预检快照

本文件规定离线参数快照的目标契约。控制器从当前确认路径及本地 JSON 文件生成独立快照。文件上限 8 MiB，拒绝缺项、非有限数值、单位或坐标方向错误。文件内容须按读取时的摘要留证，不能替代实际设备反馈。

- baseToWorkpiece 由 workpiece 映射到 base，tcpToFlange 由 tcp 映射到 flange。每项提供 from、to、unit、九项 rotation 和三项 translation，平移为毫米。baseVersion、fixtureResidualMm 与 maxFixtureResidualMm 为定位复核依据。
- tool 按工具几何档案提供倾角、偏置、磨损、配方、角度约定与误差界。profile 提供确切型号、外部轴、六组 DH 参数、轴向和关节限位，模拟来源必须显式标记。

- scene 使用 CollisionScene::toVariant()，base 系毫米，开启自碰，最多 256 对象。仅使用已校验的有界场景，外部文件须先限制字节数。
- segmentTypes 为 QStringList，按 poses 顺序每姿态一项，同段重复填写，取 contact、transition、approach、retract。控制器从原路径填充，禁止用户改写段类型。
- startJoints 由离线参数文件提供六项数值（A1 至 A6，度），用于同一次求解和预检，必须与求解起点摘要一致。文件不得覆盖从路径取得的段类型。
- cycleTimeSec 为数值秒，范围 [0.000001,10]。
- limits 为 A1 至 A6 顺序的六个对象，每轴必填 minPosition、maxPosition、maxVelocity、maxAcceleration、maxJerk，单位分别为度及其各阶时间导数。位置与模型软限位取交集。

可选 jobId 默认路径摘要。workObjectIds 为目标 ID 到场景工件 ID 的映射，默认同名。authorizedContacts 沿用 authorizedContactsToVariant，默认空，不自动授权。viaJointStepDeg 可覆盖现有离线搜索步长。工时按关节约束估算，不承诺接触进给速度。控制器负责复核起始关节快照与依赖版本，范围从起始关节至末点，起点至首个已解点作为非接触转场参与避障、定时及最终预检。

返回 ok、error、stage、totalDurationSec、report、simulated、hardwareValidated、handoffAllowed、exportAllowed。成功另含 addedViaCount、sampleCount、trajectory（定时结果含绕行点）。失败不返回可播放轨迹。取消在阶段间及避障内部检查，最终插补检查结束后再次检查。全部结果仅离线，模拟档案与其他档案均禁止实机交接。
