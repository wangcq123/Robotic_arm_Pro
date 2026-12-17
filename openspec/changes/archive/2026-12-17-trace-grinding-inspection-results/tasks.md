# V1.23 打磨后质检与生产追溯

## 8. 开发与验收

编号对应[规格](specs/grinding-inspection-trace/spec.md)。离线质检/追溯逻辑已实施并通过专项回归；不包含自动返修执行或计量未验证的粗糙度结论。

- [x] 8.1 匹配复扫数据。`matchRescanPair` 校验前后工件标识、扫描有效性、基准区有效性与配准残差阈值、坐标版本；失配/超限/缺失逐项报告原因并拒绝合格判定。回归 `rescanMatchRejectsMismatch`。
- [x] 8.2 生成偏差图。`buildDeviationMap` 校验网格/尺寸/单位 mm/参考高度/公差/有效长度，按参考面计算有符号偏差、正/负方向及面积、超差面积、未知/遮挡面积与覆盖率；缺测/遮挡不计作合格，超差或未知均 `qualified=false`；缺参考/公差/单位错误阻断。回归 `deviationMapDirectionsUnknownAndCapability`。
- [x] 8.3 区分检测能力。`evaluateInspectionCapability` 在只有前后点云且无公差/有效参考时仅输出变化量及不可判定原因，不宣称尺寸或粗糙度合格；无计量能力时仅表示偏差非计量合格，不宣称粗糙度。回归 `deviationMapDirectionsUnknownAndCapability`。
- [x] 8.4 保存生产证据。`ProductionEvidenceRecord`/`saveProductionEvidenceFile`/`loadProductionEvidenceFile` 要求工件、配方/版本、工具、标定、轨迹、报警日志、实际耗时与检验结论齐全，原子写入/重开、大小上限与摘要防篡改；缺字段/硬件验收伪造/写入失败不返回成功。回归 `productionEvidenceFileAndTamper`。
- [x] 8.5 复核返修建议。`acceptReworkSuggestion` 在剩余余量满足评审条件且操作员确认、原报告摘要匹配时生成关联原任务的新 `DRAFT`，保留原报告，要求重新目标确认/预检且 `autoExecuted=false`；超范围/无资格/摘要不符/缺操作员拒绝。回归 `reworkSuggestionCreatesDraftOnly`。

## 回归与交付

- [x] 8.6 新增 `tests/tst_grinding_inspection_trace.cpp` 6 项覆盖复扫失配、偏差图方向/未知区/能力区分、生产证据回执/篡改/写失败、返修草稿条件；`ctest` 13/13（196 通过、2 跳过），`qmllint` 既有界面检查通过；离线数据不等于计量样件验收或生产放行。
- [x] 8.7 同步文档并合并主规格 `openspec/specs/grinding-inspection-trace/`、归档 change；未决项：独立计量样件现场验收、真实生产证据来源接线、控制器/界面接入与现场授权保持未执行，`hardwareValidated=false`，不自动返修/不自动执行。
