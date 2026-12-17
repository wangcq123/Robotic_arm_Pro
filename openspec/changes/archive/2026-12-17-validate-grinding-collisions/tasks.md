# V1.19 碰撞检测与空行程避障

## 4. 开发与验收

编号对应[规格](specs/grinding-collision-check/spec.md)。离线软件项已实施并通过专项回归；不含改变接触意图、认证现场安全距离、机器人指令或现场验收。

- [x] 4.1 验证场景完整性。以“缺夹具、网格损坏或单位不明”为用例，验收时列出缺失对象，未知空间不得标记通过。`CollisionScene` 版本化场景（单位 mm/base、几何版本、机器人连杆/基座/工具/主轴几何、对象夹具/工件/支架/环境）校验逐项列出缺夹具(`SCENE_FIXTURE_MISSING`)、缺工件(`SCENE_WORKPIECE_MISSING`)、单位/坐标系/几何版本/机器人几何缺失、重复/非法对象、网格空/非有限/索引越界/零面积退化三角面；`fromVariant` 同样校验并拒绝。`checkMotionCollisions` 场景不完整返回 `SCENE_INCOMPLETE`、`sceneComplete=false`、`preflightPassed=false`、`handoffAllowed=false`、`missingObjects` 列出缺项，未知空间永不通过。回归 `sceneCompletenessAndUnknownSpace`。
- [x] 4.2 检测整段碰撞。以“端点无干涉而中段自碰或碰到支架”为用例，验收时输出对象对、段号、违规区间及最小间距证据并阻断。`checkMotionCollisions` 对相邻航点按关节最大变化与 `sampleStepDeg` 保守细分插值，正解各连杆胶囊/基座/工具/主轴与场景盒/球/胶囊/网格做最小间距计算（线段-盒/网格/胶囊/球），并检查非相邻连杆/工具/主轴自碰；记录 `objectA/objectB/code/segmentIndex/pathIndexStart/pathIndexEnd/minimumClearanceMm/message` 及全局最小间距，存在违规时 `collisionFree=false/preflightPassed=false/handoffAllowed=false` 并阻断。回归 `middleCollisionEvidence`（端点单独无碰撞、中段支持支架碰撞并输出完整证据）、`selfCollisionDetected`（折叠非相邻连杆自碰）。
- [x] 4.3 限制工艺接触。以“指定工具有效面允许接触目标”为用例，验收时判定异常干涉，只有授权工艺段内的指定接触可通过。仅当 `tool_effective` 与类别 `workpiece` 对象在两端航点均为 `contact` 段且 `targetId/segmentIndex/workObjectId` 匹配显式 `AuthorizedContact` 且穿透不超过 `contactAllowedToleranceMm` 时允许接触；主轴外壳碰工件无条件报 `SPINDLE_INTERFERENCE`；工具在非接触段/未授权段/目标不符/越过容差报 `UNAUTHORIZED_TOOL_CONTACT`，其他对象对报 `COLLISION`。回归 `restrictedProcessContact`（授权接触通过、去授权/段号不符/transition/主轴外壳碰工件分别阻断）。
- [x] 4.4 重规划空行程。以“转场受阻且有绕行空间”为用例，验收时保持接触轨迹不变，保留必要绕行点，重验连续逆解和全段碰撞。`avoidMotionCollisions` 先全段预检；接触工艺段发生碰撞直接 `CONTACT_PATH_COLLISION` 拒绝；对非接触违规区间在关节空间生成中点单轴偏移候选绕行点（限软限位与相邻步长），逐个全段碰撞复核并选可行解；成功后保留接触航点顺序/关节/段映射不变（`contactPreserved=true`），标记新增 `isVia=true` 绕行点与 `addedViaCount`，重验关节有限/连续性/正解回代（`kinematicsRevalidated=true`）并再次全段碰撞检查（`postCheck`）。回归 `avoidancePreservesContactAndRejectsUncertain`（转场中段障碍插入绕行点通过且接触轨迹不变）。
- [x] 4.5 拒绝不确定结果。以“搜索超预算、无解或环境变更”为用例，验收时返回未通过及原因，禁止直连端点回退。`expectedSceneDigest` 与当前场景摘要不符报 `SCENE_CHANGED`；场景不完整/取消/预算耗尽不通过；绕行无可行候选且预算耗尽报 `AVOIDANCE_BUDGET_EXCEEDED`，无空间报 `NO_FREE_PATH`，均 `ok/handoffAllowed=false`、`waypoints` 为空并明确禁止直连端点回退；接触碰撞 `CONTACT_PATH_COLLISION` 拒绝改道。回归 `sceneCompletenessAndUnknownSpace`、`avoidancePreservesContactAndRejectsUncertain`（巨大障碍无解、预算耗尽、环境变化、取消）。

## 回归与交付

- [x] 4.6 逐项添加正常、边界和失败回归，覆盖取消、旧版本和下游阻断，记录预期与实测差异。新增 `tests/tst_grinding_collision.cpp` 7 项（场景完整性与环境变更、中段碰撞证据、授权接触与主轴/越界干涉、自碰、避障保持接触与绕行、无解/预算/取消/环境变化拒绝）；`ctest` 9/9（167 通过、2 跳过——缺 `SANDING_SAMPLE_PCD`），`qmllint` 既有界面检查通过；结果为离线几何检查，不等于现场安全认证。
- [x] 4.7 同步 README、design、tasks、代码说明及 AGENTS 变更记录，附验收证据和未决项。主规格增量合并至 `openspec/specs/grinding-collision-check/spec.md` 并归档；未决项：真实夹具/工具/主轴/环境网格与安全距离现场冻结、控制器/流程接入（当前纯离线模块接口）、V1.20 轨迹定时与三维预检、V1.21+ 真实非接触/接触加工与现场验收仍待后续，保持 `hardwareValidated=false`。
