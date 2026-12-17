#include "sanding_ui/grinding_inspection_trace.h"
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
using namespace sanding_ui;
namespace {
DeviationMapRequest sampleMap(bool withOcclusion=true)
{
    DeviationMapRequest r; r.width=4; r.height=4; r.cellMm=2.0; r.referenceHeightMm=10.0; r.toleranceMm=0.5;
    r.unit="mm"; r.normalDirection="+Z"; r.postHeightMm.assign(16, 10.0); r.validMask.assign(16, 1);
    r.postHeightMm[0]=11.2; // 正偏差超差 +1.2
    r.postHeightMm[1]=8.4;  // 负偏差超差 -1.6
    r.postHeightMm[2]=10.3; // 公差内
    if (withOcclusion) { r.validMask[3]=0; r.postHeightMm[3]=std::numeric_limits<double>::quiet_NaN(); }
    return r;
}
ProductionEvidenceRecord evidence()
{
    ProductionEvidenceRecord r; r.evidenceId="ev-1"; r.createdAt="2026-12-17T00:00:00Z"; r.taskId="task-1";
    r.workpieceId="wp-1"; r.recipeId="recipe-1"; r.recipeVersion="v2"; r.toolVersion="tool-rev-3";
    r.calibrationVersion="cal-7"; r.trajectoryDigest=QString(64,'a'); r.alarmLogDigest=QString(64,'b');
    r.actualDurationSec=123.5; r.inspectionConclusion="within_tolerance_fixture_scope"; r.hardwareValidated=false;
    r.inspectionDetails=QVariantMap{{"coverage", 0.95}, {"unknownAreaMm2", 0.0}}; return r;
}
}
class TestInspectionTrace : public QObject {
    Q_OBJECT
private slots:
    void rescanMatchRejectsMismatch()
    {
        RescanMatchRequest r; r.preWorkpieceId="wp-1"; r.postWorkpieceId="wp-1"; r.preScanValid=true; r.postScanValid=true;
        r.baselineRegionValid=true; r.baselineRegistrationResidualMm=0.12; r.maxBaselineResidualMm=0.5; r.coordinateVersion="workpiece-v1";
        const RescanMatchResult ok=matchRescanPair(r);
        QVERIFY(ok.ok && ok.qualificationAllowed && ok.reasons.isEmpty());
        RescanMatchRequest id=r; id.postWorkpieceId="wp-2";
        const RescanMatchResult ir=matchRescanPair(id);
        QVERIFY(!ir.ok && !ir.qualificationAllowed); QVERIFY(ir.reasons.join(" ").contains("工件标识不一致"));
        RescanMatchRequest res=r; res.baselineRegistrationResidualMm=0.8;
        const RescanMatchResult rr=matchRescanPair(res);
        QVERIFY(!rr.ok && !rr.qualificationAllowed); QVERIFY(rr.reasons.join(" ").contains("配准残差"));
        RescanMatchRequest noBase=r; noBase.baselineRegionValid=false;
        QVERIFY(!matchRescanPair(noBase).qualificationAllowed);
        RescanMatchRequest noVer=r; noVer.coordinateVersion.clear();
        QVERIFY(!matchRescanPair(noVer).ok);
    }
    void deviationMapDirectionsUnknownAndCapability()
    {
        const DeviationMapRequest req=sampleMap(true);
        const DeviationMapResult res=buildDeviationMap(req);
        QVERIFY(res.ok); QVERIFY(!res.qualified); QVERIFY(res.unknownNotCountedAsPass);
        QCOMPARE(res.totalCells, 16); QCOMPARE(res.unknownCells, 1); QCOMPARE(res.measuredCells, 15);
        QCOMPARE(res.positiveCells, 1); QCOMPARE(res.negativeCells, 1); QCOMPARE(res.outOfToleranceCells, 2);
        QVERIFY(std::abs(res.positiveAreaMm2 - 4.0) < 1e-9); // cell 2mm -> 4mm²
        QVERIFY(std::abs(res.negativeAreaMm2 - 4.0) < 1e-9);
        QVERIFY(std::abs(res.unknownAreaMm2 - 4.0) < 1e-9);
        QVERIFY(std::abs(res.outOfToleranceAreaMm2 - 8.0) < 1e-9);
        QVERIFY(std::abs(res.coverage - 15.0/16.0) < 1e-9);
        QVERIFY(res.maxPositiveDeviationMm > 1.19 && res.maxNegativeDeviationMm > 1.59);
        QCOMPARE(res.unit, QStringLiteral("mm"));
        QVERIFY(!res.positiveDirection.isEmpty() && !res.negativeDirection.isEmpty());
        QVERIFY(res.reason.contains("未知遮挡"));
        // 只有遮挡无超差：缺测不计作合格。
        DeviationMapRequest unknown=req; unknown.postHeightMm.assign(16, 10.0); unknown.validMask.assign(16, 1); unknown.validMask[5]=0;
        const DeviationMapResult un=buildDeviationMap(unknown);
        QVERIFY(un.ok && !un.qualified && un.status=="UNKNOWN_INCOMPLETE" && un.unknownNotCountedAsPass);
        QVERIFY(un.outOfToleranceCells==0);
        // 全部可见且在公差内 -> 合格。
        DeviationMapRequest good=unknown; good.validMask.assign(16,1);
        const DeviationMapResult gr=buildDeviationMap(good);
        QVERIFY(gr.ok && gr.qualified && gr.status=="QUALIFIED" && gr.coverage>0.999999);
        // 缺参考/公差/单位错误不宣称合格。
        DeviationMapRequest noTol=req; noTol.toleranceMm=-1;
        const DeviationMapResult nt=buildDeviationMap(noTol); QVERIFY(!nt.ok && !nt.qualified);
        DeviationMapRequest noRef=req; noRef.referenceHeightMm=std::numeric_limits<double>::quiet_NaN();
        QVERIFY(!buildDeviationMap(noRef).ok);
        DeviationMapRequest badUnit=req; badUnit.unit="m";
        QVERIFY(!buildDeviationMap(badUnit).ok);
        DeviationMapRequest badSize=req; badSize.postHeightMm.pop_back();
        QVERIFY(!buildDeviationMap(badSize).ok);

        // 8.3 检测能力区分：只有前后点云且无公差/有效参考 -> 仅变化量及不可判定原因。
        InspectionCapabilityInput in; in.hasPrePostClouds=true; in.hasTolerance=false; in.hasEffectiveReference=false;
        in.changeMeanMm=0.12; in.changeMaxAbsMm=0.8;
        const InspectionCapabilityResult cr=evaluateInspectionCapability(in);
        QVERIFY(cr.changeOnly && !cr.dimensionalQualified && !cr.roughnessQualified);
        QCOMPARE(cr.capabilityLevel, QStringLiteral("change_only"));
        QVERIFY(cr.reasons.join(" ").contains("公差"));
        QVERIFY(cr.reasons.join(" ").contains("参考面"));
        QVERIFY(cr.reasons.join(" ").contains("粗糙度"));
        QVERIFY(cr.report.contains("changeMeanMm"));
        // 即使有公差/参考面但无计量能力仍不宣称尺寸/粗糙度合格。
        InspectionCapabilityInput noMetrology=in; noMetrology.hasTolerance=true; noMetrology.hasEffectiveReference=true;
        const InspectionCapabilityResult nm=evaluateInspectionCapability(noMetrology);
        QVERIFY(!nm.dimensionalQualified && !nm.roughnessQualified);
        QCOMPARE(nm.capabilityLevel, QStringLiteral("deviation_not_metrology_qualified"));
        InspectionCapabilityInput dim=noMetrology; dim.hasDimensionalMetrology=true;
        const InspectionCapabilityResult dm=evaluateInspectionCapability(dim);
        QVERIFY(dm.dimensionalQualified && !dm.roughnessQualified);
        QVERIFY(dm.reasons.join(" ").contains("粗糙度"));
        InspectionCapabilityInput none; none.hasPrePostClouds=false;
        const InspectionCapabilityResult nr=evaluateInspectionCapability(none);
        QCOMPARE(nr.capabilityLevel, QStringLiteral("none"));
    }
    void productionEvidenceFileAndTamper()
    {
        QTemporaryDir dir; QVERIFY(dir.isValid());
        const QString path=dir.filePath("evidence.json");
        ProductionEvidenceRecord rec=evidence();
        QString error;
        QVERIFY2(saveProductionEvidenceFile(path, rec, error), qPrintable(error));
        ProductionEvidenceRecord loaded;
        QVERIFY2(loadProductionEvidenceFile(path, loaded, error), qPrintable(error));
        QVERIFY(!loaded.recordDigest.isEmpty());
        QCOMPARE(loaded.taskId, "task-1"); QCOMPARE(loaded.recipeVersion, "v2"); QCOMPARE(loaded.toolVersion, "tool-rev-3");
        QCOMPARE(loaded.calibrationVersion, "cal-7"); QCOMPARE(loaded.trajectoryDigest, QString(64,'a'));
        QCOMPARE(loaded.alarmLogDigest, QString(64,'b')); QCOMPARE(loaded.actualDurationSec, 123.5);
        QCOMPARE(loaded.inspectionConclusion, QStringLiteral("within_tolerance_fixture_scope"));
        // 缺字段不可保存/校验。
        ProductionEvidenceRecord missing=rec; missing.recipeVersion.clear(); missing.recordDigest.clear();
        QVERIFY(!saveProductionEvidenceFile(dir.filePath("missing.json"), missing, error));
        QVERIFY(error.contains("recipeVersion") || error.contains("配方") || error.contains("缺少"));
        ProductionEvidenceRecord hw=rec; hw.hardwareValidated=true; hw.recordDigest.clear();
        QVERIFY(!saveProductionEvidenceFile(dir.filePath("hw.json"), hw, error));
        // 写入失败不显示成功。
        ProductionEvidenceRecord okRec=rec; okRec.recordDigest.clear();
        QVERIFY(!saveProductionEvidenceFile(dir.filePath("no/such/dir/evidence.json"), okRec, error));
        QVERIFY(!error.isEmpty());
        // 篡改/损坏/超限拒绝。
        QFile f(path); QVERIFY(f.open(QIODevice::ReadOnly)); QByteArray data=f.readAll(); f.close();
        data.replace("within_tolerance_fixture_scope", "qualified_all_production");
        const QString tamperPath=dir.filePath("tampered.json");
        f.setFileName(tamperPath);
        QVERIFY(f.open(QIODevice::WriteOnly)); f.write(data); f.close();
        ProductionEvidenceRecord keep; QVERIFY(!loadProductionEvidenceFile(tamperPath, keep, error));
        QVERIFY(error.contains("摘要") || error.contains("摘要不匹配"));
        const QString corrupt=dir.filePath("corrupt.json");
        QVERIFY(f.open(QIODevice::WriteOnly)); f.write("{bad"); f.close();
        QVERIFY(!loadProductionEvidenceFile(corrupt, keep, error));
        QVERIFY(!loadProductionEvidenceFile(path, keep, error, 16));
    }
    void reworkSuggestionCreatesDraftOnly()
    {
        ReworkSuggestion s; s.suggestionId="sug-1"; s.sourceTaskId="task-1"; s.sourceReportDigest=QString(64,'r');
        s.remainingMarginMm=0.35; s.minMarginMm=0.1; s.maxMarginMm=0.5; s.reviewEligible=true;
        const ReworkDraft ok=acceptReworkSuggestion(s, "operator-1", QString(64,'r'));
        QVERIFY(ok.ok && ok.code=="REWORK_DRAFT_CREATED");
        QVERIFY(ok.originalReportPreserved && ok.requiresTargetConfirmation && ok.requiresPreflight);
        QVERIFY(!ok.autoExecuted && !ok.hardwareValidated);
        QCOMPARE(ok.parentTaskId, "task-1"); QCOMPARE(ok.sourceReportDigest, QString(64,'r'));
        QCOMPARE(ok.status, QStringLiteral("DRAFT"));
        QVERIFY(ok.draftTaskId.startsWith("rework-")); QVERIFY(ok.draftTaskId != "task-1");
        // 不满足条件/操作员缺失/报告不匹配/阈值外拒绝。
        ReworkSuggestion noEligible=s; noEligible.reviewEligible=false;
        QVERIFY(!acceptReworkSuggestion(noEligible, "operator-1", QString(64,'r')).ok);
        QVERIFY(!acceptReworkSuggestion(s, "", QString(64,'r')).ok);
        QVERIFY(!acceptReworkSuggestion(s, "operator-1", QString(64,'x')).ok);
        ReworkSuggestion out=s; out.remainingMarginMm=0.9;
        const ReworkDraft orr=acceptReworkSuggestion(out, "operator-1", QString(64,'r'));
        QVERIFY(!orr.ok && orr.code=="REWORK_MARGIN_OUT_OF_RANGE" && !orr.autoExecuted);
        QVariantMap map=ok.toVariant();
        QCOMPARE(map.value("autoExecuted").toBool(), false);
        QCOMPARE(map.value("requiresTargetConfirmation").toBool(), true);
        QCOMPARE(map.value("requiresPreflight").toBool(), true);
    }
};
QTEST_MAIN(TestInspectionTrace)
#include "tst_grinding_inspection_trace.moc"
