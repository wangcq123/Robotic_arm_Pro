#include <QtTest>
#include <QDataStream>
#include <QTemporaryDir>
#include <QFile>
#include <QElapsedTimer>
#include <limits>
#include "sanding_ui/point_cloud_processing.h"
#include "sanding_ui/grinding_target.h"
using namespace sanding_ui;

namespace {
BackendPointCloud grid(int width = 5, int height = 5) {
    BackendPointCloud c;
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x)
        c.xyz.insert(c.xyz.end(), {float(x), float(y), 100.0f});
    c.width = c.validCount = width * height; c.height = 1; return c;
}
void append(BackendPointCloud &c, float x, float y, float z) {
    c.xyz.insert(c.xyz.end(), {x, y, z}); ++c.width; ++c.validCount;
}
bool write(const QString &path, const QByteArray &data) {
    QFile f(path); return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}
QByteArray pcdHeader(int points, const QByteArray &encoding) {
    return "VERSION 0.7\nFIELDS y z x intensity\nSIZE 4 4 4 4\nTYPE F F F F\nCOUNT 1 1 1 1\nWIDTH "
        + QByteArray::number(points) + "\nHEIGHT 1\nPOINTS " + QByteArray::number(points) + "\nDATA " + encoding + "\n";
}
}
class PointCloudTest : public QObject {
    Q_OBJECT
private slots:
    void inspectionDownsamplesBeforeRoiAndDoesNotRepeat() {
        BackendPointCloud cloud;cloud.height=1;
        for(int x=0;x<4;++x){append(cloud,float(x)+0.2f,0,100);append(cloud,float(x)+0.8f,0,100);}
        PointCloudOptions options;options.maxWorkingPoints=4;options.minNeighbors=0;
        options.pipeline={PointCloudOperator::RadiusDenoise,PointCloudOperator::Roi,PointCloudOperator::Voxel};
        options.roiMin={{0.6,-1,99}};options.roiMax={{10,1,101}};
        PointCloudInspectionOptions o;o.sourceConfirmed=true;o.statisticalEnabled=false;
        auto downsample=std::make_shared<const PointCloudInspectionResult>(inspectPointCloudStage(0,cloud,options,o));
        QVERIFY2(downsample->ok,qPrintable(downsample->error));QCOMPARE(downsample->cloud.validCount,4);QCOMPARE(downsample->cloud.xyz[0],0.5f);
        QCOMPARE(cloud.validCount,8);QCOMPARE(cloud.xyz[0],0.2f);
        auto roi=std::make_shared<const PointCloudInspectionResult>(inspectPointCloudStage(1,cloud,options,o,downsample));
        QVERIFY2(roi->ok,qPrintable(roi->error));QCOMPARE(roi->cloud.validCount,3);QCOMPARE(roi->cloud.xyz[0],1.5f);
        // 上游快照冻结后改变此处体素参数，也不能在滤波步骤进行第二次体素化。
        options.voxelMm=100;
        const auto filtered=inspectPointCloudStage(2,cloud,options,o,roi);
        QVERIFY2(filtered.ok,qPrintable(filtered.error));QCOMPARE(filtered.cloud.xyz,roi->cloud.xyz);
        options.pipeline.clear();options.voxelMm=1;
        const auto fixedFirst=inspectPointCloudStage(0,cloud,options,o);QVERIFY(fixedFirst.ok);QCOMPARE(fixedFirst.cloud.validCount,4);
    }
    void inspectionPlaneQualityAndTransform() {
        auto cloud=grid(10,10); PointCloudOptions options;options.pipeline.clear();
        PointCloudInspectionOptions o; o.sourceConfirmed=true;o.fixtureConfirmed=true;o.statisticalEnabled=false;
        o.pose[2]=-100; o.referenceDefined=true;o.referenceMinX=0;o.referenceMaxX=10;o.referenceMinY=0;o.referenceMaxY=10;o.referenceCellMm=1;
        std::shared_ptr<const PointCloudInspectionResult> last;
        for(int stage=0;stage<6;++stage){auto r=inspectPointCloudStage(stage,cloud,options,o,last);QVERIFY2(r.ok,qPrintable(r.error));last=std::make_shared<const PointCloudInspectionResult>(r);}
        QVERIFY(last->qualityPassed);QCOMPARE(last->coverage,1.0);QVERIFY(last->normalRatio>0.99);QCOMPARE(last->residualMm,0.0);
        QCOMPARE(last->cloud.xyz[2],0.0f);QVERIFY(last->previewCloud);QCOMPARE(last->previewCloud->xyz[2],100.0f);
        o.pose={{12,-5,20,31,24,-16}};const std::array<double,3> point{{2,3,4}};
        const auto transformed=inspectionTransform(point,o);const auto restored=inspectionTransform(transformed,o,true);
        for(int i=0;i<3;++i)QVERIFY(std::abs(restored[i]-point[i])<1e-10);
        const auto vector=inspectionTransform({{0,0,1}},o,false,true);const auto restoredVector=inspectionTransform(vector,o,true,true);
        QVERIFY(std::abs(restoredVector[2]-1)<1e-10);
    }
    void surfaceGeometryRuleDoesNotReusePlaneMetrics() {
        auto cloud=grid(10,10);PointCloudOptions options;options.pipeline.clear();
        PointCloudInspectionOptions o;o.sourceConfirmed=true;o.fixtureConfirmed=true;o.statisticalEnabled=false;
        o.pose[2]=-100; // 平面参考坐标不匹配，确保未被使用。
        std::shared_ptr<const PointCloudInspectionResult> last;
        for(int stage=0;stage<5;++stage){auto r=inspectPointCloudStage(stage,cloud,options,o,last);QVERIFY2(r.ok,qPrintable(r.error));last=std::make_shared<const PointCloudInspectionResult>(r);}
        // 未知规则集被拒绝。
        PointCloudInspectionOptions bad=o;bad.ruleType="plane_metric_v2";QString error;QVERIFY(!bad.validate(error));
        // 曲面几何规则：不需要参考面，不计算覆盖率；未要求覆盖时可按数据与法向通过。
        o.ruleType="surface_geometry";o.requireCoverage=false;o.referenceDefined=false;
        auto surface=inspectPointCloudStage(5,cloud,options,o,last);
        QVERIFY(surface.ok);QVERIFY(surface.qualityPassed);QCOMPARE(surface.ruleType,QString("surface_geometry"));
        QVERIFY(!surface.coverageAvailable);QCOMPARE(surface.coverageStatus,QString("unavailable_no_reference"));
        QVERIFY(surface.coverage<0.0);QVERIFY(surface.residualMm<0.0);QCOMPARE(surface.missingCells,0);
        // 规则要求参考覆盖时：必须阻止放行，不能伪造覆盖率或自动改用平面参考。
        o.requireCoverage=true;
        auto blocked=inspectPointCloudStage(5,cloud,options,o,last);
        QVERIFY(blocked.ok);QVERIFY(!blocked.qualityPassed);QCOMPARE(blocked.qualityState,QString("FAILED"));
        QVERIFY(!blocked.coverageAvailable);QCOMPARE(blocked.coverageStatus,QString("required_missing"));
        QVERIFY(blocked.error.contains("参考覆盖"));
        // 切回平面参考规则且未定义参考面时仍为待检查；定义后按平面网格计算。
        o.ruleType="plane_reference";o.requireCoverage=true;o.referenceDefined=false;
        QVERIFY(inspectPointCloudStage(5,cloud,options,o,last).pending);
        o.referenceDefined=true;o.referenceMinX=0;o.referenceMaxX=10;o.referenceMinY=0;o.referenceMaxY=10;o.referenceCellMm=1;
        auto plane=inspectPointCloudStage(5,cloud,options,o,last);
        QVERIFY(plane.ok);QVERIFY(plane.qualityPassed);QVERIFY(plane.coverageAvailable);QCOMPARE(plane.coverage,1.0);
    }
    void inspectionPendingFailureAndNormals() {
        auto cloud=grid(10,10);PointCloudOptions options;options.pipeline.clear();PointCloudInspectionOptions o;
        QVERIFY(inspectPointCloudStage(0,cloud,options,o).pending);
        o.sourceConfirmed=true;o.statisticalEnabled=false;
        std::shared_ptr<const PointCloudInspectionResult> last;
        for(int stage=0;stage<3;++stage)last=std::make_shared<const PointCloudInspectionResult>(inspectPointCloudStage(stage,cloud,options,o,last));
        QVERIFY(inspectPointCloudStage(3,cloud,options,o,last).pending);
        o.fixtureConfirmed=true;last=std::make_shared<const PointCloudInspectionResult>(inspectPointCloudStage(3,cloud,options,o,last));
        o.normalPositiveZ=false;last=std::make_shared<const PointCloudInspectionResult>(inspectPointCloudStage(4,cloud,options,o,last));
        QVERIFY(last->normalRatio>0.99);QVERIFY(last->normals[2]<-0.99);
        QVERIFY(inspectPointCloudStage(5,cloud,options,o,last).pending);
        o.referenceDefined=true; // 默认参考面与输入不匹配，应失败并报告缺失。
        auto quality=inspectPointCloudStage(5,cloud,options,o,last);QVERIFY(quality.ok);QVERIFY(!quality.qualityPassed);QCOMPARE(quality.qualityState,QString("FAILED"));QVERIFY(quality.missingCells>0);
        auto cancel=std::make_shared<std::atomic_bool>(true);QVERIFY(inspectPointCloudStage(4,cloud,options,o,last,cancel).cancelled);
        o.normalRadiusMm=std::numeric_limits<double>::quiet_NaN();QString error;QVERIFY(!o.validate(error));
    }
    void statisticalFilterAndDegenerateNormals() {
        auto cloud=grid(8,8);append(cloud,100,100,100);PointCloudOptions options;options.pipeline.clear();PointCloudInspectionOptions o;o.sourceConfirmed=true;o.fixtureConfirmed=true;
        auto downsample=std::make_shared<const PointCloudInspectionResult>(inspectPointCloudStage(0,cloud,options,o));
        auto roi=std::make_shared<const PointCloudInspectionResult>(inspectPointCloudStage(1,cloud,options,o,downsample));
        auto filtered=inspectPointCloudStage(2,cloud,options,o,roi);QVERIFY2(filtered.ok,qPrintable(filtered.error));QCOMPARE(filtered.cloud.validCount,64);
        options.maxNeighborChecks=1;QVERIFY(!inspectPointCloudStage(2,cloud,options,o,roi).ok);
        BackendPointCloud line;line.height=1;for(int i=0;i<10;++i)append(line,float(i),0,0);o.statisticalEnabled=false;options.maxNeighborChecks=300000000;
        std::shared_ptr<const PointCloudInspectionResult> last;
        for(int stage=0;stage<5;++stage)last=std::make_shared<const PointCloudInspectionResult>(inspectPointCloudStage(stage,line,options,o,last));
        QVERIFY(last->ok);QCOMPARE(last->validNormals,0);
    }
    void removesNoiseAndSelectsActualRegion() {
        auto c = grid(); append(c, 0.1f, 0.1f, 100); append(c, 100, 100, 100);
        append(c, 50, 50, 100); append(c, 51, 50, 100); append(c, 50, 51, 100);
        append(c, std::numeric_limits<float>::quiet_NaN(), 0, 0);
        PointCloudOptions o; o.radiusMm = 1.5;
        auto r = PointCloudProcessing::process(c, o);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.rawCount, 31); QCOMPARE(r.finiteCount, 30);
        QCOMPARE(r.voxelCount, 29); QCOMPARE(r.denoisedCount, 28); QCOMPARE(r.cloud.validCount, 25);
        QCOMPARE(r.min[0], 0.0); QCOMPARE(r.max[0], 4.0);
        QVERIFY(std::abs(r.center[0] - 2.002) < 1e-7);
        QVERIFY(std::abs(r.retention - 25.0 / 31.0) < 1e-9);
        QVERIFY(r.spacingMm > 0.9 && r.spacingMm < 1.1);
        QVERIFY(r.elapsedMs >= 0);
    }
    void roiAndVoxelCentroids() {
        auto c = grid(6, 6);
        PointCloudOptions o; o.roiMin = {{0, 0, 90}}; o.roiMax = {{3, 3, 110}};
        o.voxelMm = 2; o.minNeighbors = 0; o.pipeline = {PointCloudOperator::Roi, PointCloudOperator::Voxel};
        auto r = PointCloudProcessing::process(c, o);
        QVERIFY2(r.ok, qPrintable(r.error)); QCOMPARE(r.roiCount, 16); QCOMPARE(r.cloud.validCount, 4);
        QCOMPARE(r.center[0], 1.5); QCOMPARE(r.min[0], 0.5); QCOMPARE(r.max[0], 2.5);
    }
    void cancellationAndResourceLimits() {
        auto c = grid(); PointCloudOptions o;
        auto cancel = std::make_shared<std::atomic_bool>(true);
        auto r = PointCloudProcessing::process(c, o, cancel); QVERIFY(!r.ok); QVERIFY(r.cancelled);
        o.maxNeighborChecks = 1; r = PointCloudProcessing::process(c, o); QVERIFY(!r.ok); QVERIFY(!r.error.isEmpty());
        o = {}; o.maxWorkingPoints = 3; r = PointCloudProcessing::process(c, o); QVERIFY(!r.ok);
        o = {}; c.width = 1; r = PointCloudProcessing::process(c, o); QVERIFY(!r.ok);
        o.voxelMm = std::numeric_limits<double>::quiet_NaN(); QString error; QVERIFY(!o.validate(error));
        c = grid(); o = {}; o.minNeighbors = 100; r = PointCloudProcessing::process(c, o); QVERIFY(!r.ok);
    }
    void neighborBudgetIsPerStage() {
        auto c = grid(40, 40); PointCloudOptions o;
        auto r = PointCloudProcessing::process(c, o); QVERIFY2(r.ok, qPrintable(r.error));
        const qint64 total = r.neighborChecks; QVERIFY(total > 0);
        o.maxNeighborChecks = total - 1;
        r = PointCloudProcessing::process(c, o); QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.neighborChecks, total);
        o.maxNeighborChecks = 1; r = PointCloudProcessing::process(c, o); QVERIFY(!r.ok);
    }
    void operatorPipelineSemantics() {
        QCOMPARE(pointCloudOperatorName(PointCloudOperator::RadiusDenoise), QString("radius"));
        PointCloudOperator op; QVERIFY(pointCloudOperatorFromName("cluster", op)); QCOMPARE(op, PointCloudOperator::LargestCluster);
        QVERIFY(!pointCloudOperatorFromName("unknown", op));
        const PointCloudOptions defaults;
        QCOMPARE(defaults.pipeline.size(), size_t(3));
        QVERIFY(defaults.hasOperator(PointCloudOperator::Voxel) && !defaults.hasOperator(PointCloudOperator::Roi));

        auto c = grid(5, 5); PointCloudOptions o; QString error;
        o.pipeline.clear();
        auto r = PointCloudProcessing::process(c, o); QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.roiCount, 25); QCOMPARE(r.voxelCount, 25); QCOMPARE(r.denoisedCount, 25); QCOMPARE(r.cloud.validCount, 25);

        o = {}; o.pipeline = {PointCloudOperator::LargestCluster, PointCloudOperator::Voxel};
        r = PointCloudProcessing::process(c, o); QVERIFY2(r.ok, qPrintable(r.error)); QCOMPARE(r.cloud.validCount, 25);

        o = {}; o.pipeline = {PointCloudOperator::Voxel, PointCloudOperator::Voxel};
        QVERIFY(!o.validate(error)); QVERIFY(!error.isEmpty());
        r = PointCloudProcessing::process(c, o); QVERIFY(!r.ok);

        o = {}; o.pipeline = {PointCloudOperator::RadiusDenoise}; o.maxWorkingPoints = 10;
        r = PointCloudProcessing::process(c, o); QVERIFY(!r.ok);
    }
    void asciiFormatsAndUnits() {
        QTemporaryDir dir; QVERIFY(dir.isValid()); QString error; BackendPointCloud c;
        const QString ply = dir.filePath("reordered.ply");
        QVERIFY(write(ply, "ply\nformat ascii 1.0\nelement vertex 2\nproperty uchar red\nproperty float z\nproperty float x\nproperty float y\nend_header\n255 0.1 0.001 0.002\n0 nan 1 2\n"));
        QVERIFY2(PointCloudIO::load(ply, c, error, 1000), qPrintable(error));
        QCOMPARE(c.width, 2); QCOMPARE(c.validCount, 1); QCOMPARE(c.xyz[0], 1.0f); QCOMPARE(c.xyz[1], 2.0f); QCOMPARE(c.xyz[2], 100.0f);
        const QString pcd = dir.filePath("reordered.pcd");
        QVERIFY(write(pcd, pcdHeader(2, "ascii") + "2 100 1 42\n4 200 3 0\n"));
        QVERIFY2(PointCloudIO::load(pcd, c, error), qPrintable(error));
        QCOMPARE(c.xyz, (std::vector<float>{1, 2, 100, 3, 4, 200}));
    }
    void binaryFormatsAndEndian() {
        QTemporaryDir dir; QString error; BackendPointCloud c;
        for (const auto endian : {QDataStream::LittleEndian, QDataStream::BigEndian}) {
            QByteArray data; QDataStream stream(&data, QIODevice::WriteOnly);
            stream.setByteOrder(endian); stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
            stream << quint8(255) << float(100);
            stream.setFloatingPointPrecision(QDataStream::DoublePrecision); stream << double(1.25) << qint16(-2);
            const QByteArray encoding = endian == QDataStream::LittleEndian ? "binary_little_endian" : "binary_big_endian";
            const QString path = dir.filePath("binary.ply");
            QVERIFY(write(path, "ply\nformat " + encoding + " 1.0\nelement vertex 1\nproperty uchar red\nproperty float z\nproperty double x\nproperty short y\nend_header\n" + data));
            QVERIFY2(PointCloudIO::load(path, c, error), qPrintable(error));
            QCOMPARE(c.xyz, (std::vector<float>{1.25f, -2, 100}));
        }
        QByteArray data; QDataStream stream(&data, QIODevice::WriteOnly);
        stream.setByteOrder(QDataStream::LittleEndian); stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
        stream << float(2) << float(100) << float(1) << float(0);
        const QString path = dir.filePath("binary.pcd"); QVERIFY(write(path, pcdHeader(1, "binary") + data));
        QVERIFY2(PointCloudIO::load(path, c, error), qPrintable(error)); QCOMPARE(c.xyz, (std::vector<float>{1, 2, 100}));
    }
    void rejectsMalformedFiles_data() {
        QTest::addColumn<QByteArray>("data");
        QTest::newRow("truncated") << pcdHeader(2, "ascii") + "0 0 0 0\n";
        QTest::newRow("compressed") << pcdHeader(1, "binary_compressed") + "abcd";
        QTest::newRow("nonNumeric") << pcdHeader(1, "ascii") + "no 0 0 0\n";
        QTest::newRow("hugeCoordinates") << pcdHeader(1, "ascii") + "1e39 0 0 0\n";
        QTest::newRow("missingXYZ") << QByteArray("FIELDS x y\nSIZE 4 4\nTYPE F F\nWIDTH 1\nHEIGHT 1\nPOINTS 1\nDATA ascii\n0 0\n");
        QTest::newRow("wrongDimensions") << QByteArray("FIELDS x y z\nSIZE 4 4 4\nTYPE F F F\nWIDTH 2\nHEIGHT 2\nPOINTS 3\nDATA ascii\n0 0 0\n0 0 1\n0 1 0\n");
        QTest::newRow("overflow") << pcdHeader(2000000000, "binary");
    }
    void rejectsMalformedFiles() {
        QFETCH(QByteArray, data); QTemporaryDir dir; QString error; BackendPointCloud c;
        const QString path = dir.filePath("bad.pcd"); QVERIFY(write(path, data));
        QVERIFY(!PointCloudIO::load(path, c, error)); QVERIFY(!error.isEmpty()); QVERIFY(c.xyz.empty());
    }
    void fieldSampleIfProvided() {
        // 现场样件不纳入版本库；通过 SANDING_SAMPLE_PCD 指定路径时执行真实数据校验。
        const QString path = qEnvironmentVariable("SANDING_SAMPLE_PCD");
        if (path.isEmpty()) QSKIP("未提供 SANDING_SAMPLE_PCD，跳过现场样件校验");
        BackendPointCloud cloud;
        QString error;
        QElapsedTimer loadTimer; loadTimer.start();
        QVERIFY2(PointCloudIO::load(path, cloud, error), qPrintable(error));
        const double loadMs = loadTimer.nsecsElapsed() / 1e6;
        QVERIFY(cloud.validCount > 100000);
        QVERIFY(cloud.validCount <= 2000000);
        qInfo() << "FIELD_SAMPLE load_ms=" << loadMs << "points=" << cloud.validCount
                << "width=" << cloud.width << "height=" << cloud.height;

        PointCloudOptions options;
        options.voxelMm = 2.0;
        options.radiusMm = 3.0;
        options.minNeighbors = 2;
        options.minRegionPoints = 10;
        options.pipeline = {PointCloudOperator::Voxel, PointCloudOperator::RadiusDenoise,
                            PointCloudOperator::LargestCluster};
        QElapsedTimer processTimer; processTimer.start();
        const PointCloudResult processed = PointCloudProcessing::process(cloud, options);
        const double processMs = processTimer.nsecsElapsed() / 1e6;
        QVERIFY2(processed.ok, qPrintable(processed.error));
        QVERIFY(processed.cloud.validCount > 1000);
        QVERIFY(processed.cloud.validCount <= options.maxWorkingPoints);
        qInfo() << "FIELD_SAMPLE process_ms=" << processMs
                << "raw=" << processed.rawCount << "voxel=" << processed.voxelCount
                << "denoised=" << processed.denoisedCount << "final=" << processed.cloud.validCount
                << "checks=" << processed.neighborChecks
                << "spacing_mm=" << processed.spacingMm
                << "bbox_min=" << processed.min[0] << processed.min[1] << processed.min[2]
                << "bbox_max=" << processed.max[0] << processed.max[1] << processed.max[2];

        TargetSpatialIndex::Options indexOptions;
        indexOptions.cellMm = 5.0;
        indexOptions.maxPoints = 500000;
        indexOptions.maxChecks = 50000000;
        TargetSpatialIndex index;
        QElapsedTimer indexTimer; indexTimer.start();
        QVERIFY2(index.build(processed.cloud, {}, indexOptions, error), qPrintable(error));
        const double buildMs = indexTimer.nsecsElapsed() / 1e6;
        std::vector<int> hits;
        int totalHits = 0;
        for (int i = 0; i < 50; ++i) {
            const int id = int(size_t(i) * size_t(processed.cloud.validCount) / 50);
            const float *p = processed.cloud.xyz.data() + size_t(id) * 3;
            QVERIFY2(index.queryRadius({{double(p[0]), double(p[1]), double(p[2])}}, 5.0, hits, error),
                     qPrintable(error));
            totalHits += int(hits.size());
        }
        qInfo() << "FIELD_SAMPLE index_build_ms=" << buildMs << "hits50=" << totalHits
                << "checks=" << index.checks();
        QVERIFY(!index.budgetExceeded());
    }
    void saveRoundTripAndLimits() {
        QTemporaryDir dir; auto original = grid(); BackendPointCloud c; QString error;
        for (const QString &suffix : {QString("ply"), QString("pcd")}) {
            const QString path = dir.filePath("result." + suffix);
            QVERIFY2(PointCloudIO::save(path, original, error), qPrintable(error));
            QVERIFY2(PointCloudIO::load(path, c, error), qPrintable(error)); QCOMPARE(c.xyz, original.xyz);
            QVERIFY(!PointCloudIO::load(path, c, error, 1, 3));
            QVERIFY(!PointCloudIO::load(path, c, error, 1, 2000000, 2));
        }
        QVERIFY(!PointCloudIO::save(dir.filePath("missing/result.ply"), original, error));
        QVERIFY(!PointCloudIO::save(dir.filePath("result.xyz"), original, error));
    }
};
QTEST_GUILESS_MAIN(PointCloudTest)
#include "tst_point_cloud.moc"
