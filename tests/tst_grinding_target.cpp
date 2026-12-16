/**
 * @file tst_grinding_target.cpp
 * @brief 打磨目标契约、序列化与有界空间索引回归（纯计算，不依赖相机/UI）。
 */
#include "sanding_ui/grinding_target.h"

#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <atomic>
#include <cmath>
#include <memory>

using namespace sanding_ui;

namespace {

GeometryContext validContext() {
    GeometryContext context;
    context.taskId = QStringLiteral("task-demo-01");
    context.inputRevision = 3;
    context.parametersRevision = 5;
    context.calibrationRevision = 2;
    context.geometryRevision = 7;
    context.geometryDigest = QString(64, QLatin1Char('a'));
    return context;
}

GrindingTarget faceTarget() {
    GrindingTarget target;
    target.id = QStringLiteral("face-01");
    target.name = QStringLiteral("上表面");
    target.kind = GrindingTargetKind::Face;
    target.state = GrindingTargetState::Ready;
    target.selectionMode = QStringLiteral("rect");
    target.source = QStringLiteral("manual");
    target.context = validContext();
    target.pointIndices = {1, 4, 9, 16};
    return target;
}

GrindingTarget lineTarget() {
    GrindingTarget target;
    target.id = QStringLiteral("line-01");
    target.name = QStringLiteral("手动打磨线");
    target.kind = GrindingTargetKind::Line;
    target.state = GrindingTargetState::Ready;
    target.selectionMode = QStringLiteral("manual");
    target.source = QStringLiteral("manual");
    target.context = validContext();
    target.controlPoints = {{{0, 0, 0}}, {{10, 0, 0}}, {{20, 5, 0}}};
    target.widthMm = 12.0;
    target.lengthMm = 21.0;
    return target;
}

} // namespace

class TestGrindingTarget : public QObject {
    Q_OBJECT

private slots:
    void contextSerializationAndValidation() {
        const GeometryContext context = validContext();
        QString error;
        QVERIFY2(context.validate(error), qPrintable(error));
        GeometryContext parsed;
        QVERIFY2(GeometryContext::fromVariant(context.toVariant(), parsed, error), qPrintable(error));
        QCOMPARE(parsed.geometryDigest, context.geometryDigest);
        QCOMPARE(parsed.inputRevision, context.inputRevision);
        for (int i = 0; i < 6; ++i) QCOMPARE(parsed.pose[size_t(i)], context.pose[size_t(i)]);

        GeometryContext wrongFrame = context;
        wrongFrame.targetFrame = QStringLiteral("source");
        QVERIFY(!wrongFrame.validate(error));

        GeometryContext wrongUnit = context;
        wrongUnit.sourceUnit = QStringLiteral("m");
        QVERIFY(!wrongUnit.validate(error));

        GeometryContext noDigest = context;
        noDigest.geometryDigest.clear();
        QVERIFY(!noDigest.validate(error));

        QVariantMap map = context.toVariant();
        map.insert(QStringLiteral("pose"), QVariantList{0, 0, 0, 0, 0});
        QVERIFY(!GeometryContext::fromVariant(map, parsed, error));
    }

    void targetValidationAndRoundTrip() {
        QString error;
        const GrindingTarget face = faceTarget();
        QVERIFY2(face.validate(error), qPrintable(error));
        GrindingTarget parsed;
        QVERIFY2(GrindingTarget::fromVariant(face.toVariant(), parsed, error), qPrintable(error));
        QVERIFY(parsed.kind == GrindingTargetKind::Face);
        QCOMPARE(parsed.pointIndices.size(), face.pointIndices.size());
        for (size_t i = 0; i < face.pointIndices.size(); ++i)
            QCOMPARE(parsed.pointIndices[i], face.pointIndices[i]);

        GrindingTarget duplicate = face;
        duplicate.pointIndices = {1, 1, 2};
        QVERIFY(!duplicate.validate(error));

        GrindingTarget emptyFace = face;
        emptyFace.pointIndices.clear();
        QVERIFY(!emptyFace.validate(error));

        GrindingTarget areaWithoutMethod = face;
        areaWithoutMethod.areaMm2 = 120.0;
        QVERIFY(!areaWithoutMethod.validate(error));
        areaWithoutMethod.areaMethod = QStringLiteral("planar_projection");
        QVERIFY2(areaWithoutMethod.validate(error), qPrintable(error));

        const GrindingTarget line = lineTarget();
        QVERIFY2(line.validate(error), qPrintable(error));
        QVERIFY2(GrindingTarget::fromVariant(line.toVariant(), parsed, error), qPrintable(error));
        QVERIFY(parsed.controlPoints.size() == size_t(3));

        GrindingTarget singlePoint = line;
        singlePoint.controlPoints.resize(1);
        QVERIFY(!singlePoint.validate(error));

        GrindingTarget zeroSegment = line;
        zeroSegment.controlPoints = {{{0, 0, 0}}, {{0, 0, 0}}};
        QVERIFY(!zeroSegment.validate(error));

        GrindingTarget closedTwo = line;
        closedTwo.controlPoints.resize(2);
        closedTwo.closed = true;
        QVERIFY(!closedTwo.validate(error));
        closedTwo.controlPoints.push_back({{0, 20, 0}});
        QVERIFY2(closedTwo.validate(error), qPrintable(error));

        GrindingTarget closedRepeatedEnd = closedTwo;
        closedRepeatedEnd.controlPoints.push_back(closedRepeatedEnd.controlPoints.front());
        QVERIFY(!closedRepeatedEnd.validate(error));

        // 线工艺属性：线宽、偏置、道数、所属面、法向侧别与带宽结论可序列化并校验。
        GrindingTarget attributes = line;
        attributes.belongsToFaceId = QStringLiteral("face-01");
        attributes.offsetMm = 0.3;
        attributes.passes = 3;
        attributes.normalSide = {{0, 0, -1}};
        attributes.reversed = true;
        attributes.bandChecked = true;
        attributes.bandPassed = true;
        attributes.bandWidthMm = attributes.widthMm;
        attributes.bandUnsupportedSamples = 0;
        attributes.bandMessage = QStringLiteral("带宽校验通过");
        QVERIFY2(attributes.validate(error), qPrintable(error));
        QVERIFY2(GrindingTarget::fromVariant(attributes.toVariant(), parsed, error), qPrintable(error));
        QCOMPARE(parsed.belongsToFaceId, attributes.belongsToFaceId);
        QCOMPARE(parsed.offsetMm, 0.3);
        QCOMPARE(parsed.passes, 3);
        QCOMPARE(parsed.normalSide[2], -1.0);
        QCOMPARE(parsed.reversed, true);
        QCOMPARE(parsed.bandChecked, true);
        QCOMPARE(parsed.bandPassed, true);
        QCOMPARE(parsed.bandWidthMm, attributes.widthMm);

        GrindingTarget badPasses = attributes;
        badPasses.passes = 0;
        QVERIFY(!badPasses.validate(error));

        GrindingTarget badOffset = attributes;
        badOffset.offsetMm = kMaxLineOffsetMm + 1.0;
        QVERIFY(!badOffset.validate(error));

        GrindingTarget bandWithoutWidth = attributes;
        bandWithoutWidth.widthMm = -1.0;
        QVERIFY(!bandWithoutWidth.validate(error));

        GrindingTarget bandWidthMismatch = attributes;
        bandWidthMismatch.bandWidthMm += 1.0;
        QVERIFY(!bandWidthMismatch.validate(error));

        GrindingTarget tooWide = attributes;
        tooWide.widthMm = kMaxLineWidthMm + 1.0;
        tooWide.bandChecked = false;
        tooWide.bandWidthMm = -1.0;
        QVERIFY(!tooWide.validate(error));
    }

    void bundleRequiresConfirmedTargets() {
        QString error;
        ConfirmedTargetBundle bundle;
        bundle.context = validContext();
        bundle.selectionRevision = 9;
        bundle.createdAt = QStringLiteral("2026-11-12T10:00:00Z");
        GrindingTarget face = faceTarget();
        face.state = GrindingTargetState::Confirmed;
        face.quality.checked = true;
        face.quality.passed = true;
        bundle.targets = {face};
        QVERIFY2(bundle.validate(error), qPrintable(error));
        ConfirmedTargetBundle parsed;
        QVERIFY2(ConfirmedTargetBundle::fromVariant(bundle.toVariant(), parsed, error), qPrintable(error));
        QVERIFY(parsed.targets.size() == size_t(1));
        QVERIFY(!parsed.hardwareValidated);

        ConfirmedTargetBundle unconfirmed = bundle;
        unconfirmed.targets[0].state = GrindingTargetState::Ready;
        QVERIFY(!unconfirmed.validate(error));

        ConfirmedTargetBundle failedQuality = bundle;
        failedQuality.targets[0].quality.passed = false;
        QVERIFY(!failedQuality.validate(error));

        ConfirmedTargetBundle disabled = bundle;
        disabled.targets[0].enabled = false;
        QVERIFY(!disabled.validate(error));

        ConfirmedTargetBundle hardware = bundle;
        hardware.hardwareValidated = true;
        QVERIFY(!hardware.validate(error));

        ConfirmedTargetBundle wrongSchema = bundle;
        wrongSchema.schemaVersion = 99;
        QVERIFY(!wrongSchema.validate(error));
    }

    void candidateValidation() {
        FeatureCandidate candidate;
        candidate.id = QStringLiteral("candidate-01");
        candidate.featureType = QStringLiteral("parting_line");
        candidate.score = 0.82;
        candidate.algorithmVersion = QStringLiteral("feature-line-v1");
        candidate.controlPoints = {{{0, 0, 0}}, {{5, 1, 0}}, {{10, 2, 0}}};
        candidate.evidencePoints = {{{0, 0, 0}}};
        candidate.lengthMm = 10.2;
        candidate.maxGapMm = 0.4;
        QString error;
        QVERIFY2(candidate.validate(error), qPrintable(error));
        FeatureCandidate parsed;
        QVERIFY2(FeatureCandidate::fromVariant(candidate.toVariant(), parsed, error), qPrintable(error));
        QCOMPARE(parsed.featureType, candidate.featureType);

        FeatureCandidate wrongType = candidate;
        wrongType.featureType = QStringLiteral("scratch");
        QVERIFY(!wrongType.validate(error));

        FeatureCandidate badScore = candidate;
        badScore.score = std::nan("");
        QVERIFY(!badScore.validate(error));

        FeatureCandidate singlePoint = candidate;
        singlePoint.controlPoints.resize(1);
        QVERIFY(!singlePoint.validate(error));
    }

    void faceComponentSplitSeparatesSurfaces() {
        BackendPointCloud cloud;
        std::vector<int> selected;
        for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x) {
            cloud.xyz.insert(cloud.xyz.end(), {float(x), float(y), 0.0f});
            selected.push_back(int(cloud.xyz.size() / 3) - 1);
        }
        for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x) {
            cloud.xyz.insert(cloud.xyz.end(), {float(100 + x), float(y), 0.0f});
            selected.push_back(int(cloud.xyz.size() / 3) - 1);
        }
        cloud.xyz.insert(cloud.xyz.end(), {50.0f, 50.0f, 0.0f});
        selected.push_back(int(cloud.xyz.size() / 3) - 1);
        cloud.validCount = int(cloud.xyz.size() / 3);
        const FaceComponentSplit split = splitFaceComponents(cloud, selected, 3.0, 10, 16, 10000000);
        QVERIFY2(split.ok, qPrintable(split.error));
        QCOMPARE(split.inputCount, 801);
        QCOMPARE(split.componentCount, 3);
        QCOMPARE(split.components[0].pointCount(), 400);
        QCOMPARE(split.components[1].pointCount(), 400);
        QCOMPARE(split.components[2].pointCount(), 1);
        QVERIFY(split.components[2].small);
        QVERIFY(!split.components[0].small);
        QCOMPARE(split.components[0].min[0], 0.0);
        QCOMPARE(split.components[0].max[0], 19.0);
        QCOMPARE(split.components[1].min[0], 100.0);

        // 数量上限截断时明确报告，保留最大连通面。
        const FaceComponentSplit capped = splitFaceComponents(cloud, selected, 3.0, 10, 1, 10000000);
        QVERIFY2(capped.ok, qPrintable(capped.error));
        QCOMPARE(capped.componentCount, 1);
        QVERIFY(capped.truncated);

        // 取消与预算失败不产生部分结果。
        auto cancel = std::make_shared<std::atomic_bool>(true);
        const FaceComponentSplit cancelled = splitFaceComponents(cloud, selected, 3.0, 10, 16, 10000000, cancel);
        QVERIFY(!cancelled.ok);
        QVERIFY(cancelled.cancelled);
        const FaceComponentSplit overBudget = splitFaceComponents(cloud, selected, 3.0, 10, 16, 1);
        QVERIFY(!overBudget.ok);
        QVERIFY(!overBudget.error.isEmpty());

        QString error;
        Q_UNUSED(error);
        const FaceComponentSplit badRadius = splitFaceComponents(cloud, selected, -1.0, 10, 16, 10000000);
        QVERIFY(!badRadius.ok);
    }

    void seedExpansionStopsAtBoundaryEdgeAndExclusion() {
        BackendPointCloud plane;
        for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x)
            plane.xyz.insert(plane.xyz.end(), {float(x), float(y), 0.0f});
        plane.validCount = 400;
        const int seed = 10 * 20 + 10;
        FaceSeedExpansion all = expandFaceSeed(plane, seed, 2.5, 30.0, 6, 0.35, 1000, 10000000);
        QVERIFY2(all.ok, qPrintable(all.error));
        QCOMPARE(int(all.pointIndices.size()), 400);

        // 第二个分离平面超出邻接半径，扩展在边界停止。
        BackendPointCloud two = plane;
        for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x)
            two.xyz.insert(two.xyz.end(), {float(100 + x), float(y), 0.0f});
        two.validCount = 800;
        const FaceSeedExpansion one = expandFaceSeed(two, seed, 2.5, 30.0, 6, 0.35, 1000, 10000000);
        QVERIFY2(one.ok, qPrintable(one.error));
        QCOMPARE(int(one.pointIndices.size()), 400);
        QVERIFY(one.boundaryCount > 0);

        // 排除区不进入结果，并给出数量。
        TargetBox box; box.min = {{0, 0, -1}}; box.max = {{9.9, 9.9, 1}};
        const FaceSeedExpansion excluded = expandFaceSeed(plane, seed, 2.5, 30.0, 6, 0.35, 1000, 10000000, {box});
        QVERIFY2(excluded.ok, qPrintable(excluded.error));
        QVERIFY(excluded.excludedCount > 0);
        QVERIFY(excluded.pointIndices.size() < all.pointIndices.size());
        for (int id : excluded.pointIndices) {
            const float *p = plane.xyz.data() + size_t(id) * 3;
            QVERIFY(!(p[0] <= 9.9f && p[1] <= 9.9f));
        }

        // 90° 折边：法向突变使竖直面不并入水平面。
        BackendPointCloud corner;
        for (int y = 0; y < 10; ++y) for (int x = 0; x < 10; ++x)
            corner.xyz.insert(corner.xyz.end(), {float(x), float(y), 0.0f});
        for (int z = 1; z <= 10; ++z) for (int x = 0; x < 10; ++x)
            corner.xyz.insert(corner.xyz.end(), {float(x), 9.0f, float(z)});
        corner.validCount = 200;
        const FaceSeedExpansion edged = expandFaceSeed(corner, 44, 2.5, 30.0, 6, 0.35, 1000, 10000000);
        QVERIFY2(edged.ok, qPrintable(edged.error));
        QVERIFY(edged.edgeCount > 0);
        for (int id : edged.pointIndices) {
            if (id >= 100) QFAIL("竖直面不应并入水平面");
        }

        auto cancel = std::make_shared<std::atomic_bool>(true);
        const FaceSeedExpansion cancelled = expandFaceSeed(plane, seed, 2.5, 30.0, 6, 0.35, 1000, 10000000, {}, cancel);
        QVERIFY(!cancelled.ok);
        QVERIFY(cancelled.cancelled);
        QVERIFY(!expandFaceSeed(plane, seed, 2.5, 30.0, 6, 0.35, 1000, 1).ok);
        QVERIFY(!expandFaceSeed(plane, -1, 2.5, 30.0, 6, 0.35, 1000, 10000000).ok);
    }

    void faceAreaEstimatePreservesHoles() {
        BackendPointCloud plane;
        for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x)
            plane.xyz.insert(plane.xyz.end(), {float(x), float(y), 0.0f});
        plane.validCount = 400;
        std::vector<int> all;
        for (int i = 0; i < 400; ++i) all.push_back(i);
        FaceAreaResult area = estimateFaceArea(plane, all, 1.0, 1.0, 512);
        QVERIFY2(area.valid, qPrintable(area.error));
        QCOMPARE(area.method, QStringLiteral("plane_grid_projection"));
        QCOMPARE(area.areaMm2, 400.0);
        QVERIFY(area.boundaryCount > 0);
        QVERIFY(!area.boundaryPoints.empty());

        // 中心孔不填充：面积按实际占据格计算。
        BackendPointCloud holed;
        std::vector<int> holedIds;
        for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x) {
            if (x >= 7 && x <= 12 && y >= 7 && y <= 12) continue;
            holed.xyz.insert(holed.xyz.end(), {float(x), float(y), 0.0f});
            holedIds.push_back(int(holed.xyz.size() / 3) - 1);
        }
        holed.validCount = int(holed.xyz.size() / 3);
        const FaceAreaResult hole = estimateFaceArea(holed, holedIds, 1.0, 1.0, 512);
        QVERIFY2(hole.valid, qPrintable(hole.error));
        QCOMPARE(hole.areaMm2, 364.0);
        QVERIFY(hole.boundaryCount > area.boundaryCount);

        // 曲面不套用平面面积，显示不可用并由调用方显示待计算。
        BackendPointCloud curved;
        for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x)
            curved.xyz.insert(curved.xyz.end(), {float(x), float(y), float(5.0 * std::sin(x / 3.0))});
        curved.validCount = 400;
        const FaceAreaResult curvedArea = estimateFaceArea(curved, all, 1.0, 0.5, 512);
        QVERIFY(!curvedArea.valid);
        QVERIFY(curvedArea.method.startsWith(QStringLiteral("unavailable")));
        QCOMPARE(curvedArea.areaMm2, -1.0);
    }

    void targetDocumentFileIOAndBounds() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto writeFile = [](const QString &path, const QByteArray &data) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
        };
        GrindingTargetDocument document;
        document.savedAt = QStringLiteral("2026-12-14T00:00:00Z");
        document.context = validContext();
        document.selectionRevision = 7;
        GrindingTarget face = faceTarget();
        face.state = GrindingTargetState::Ready;
        GrindingTarget line = lineTarget();
        line.state = GrindingTargetState::Draft;
        line.belongsToFaceId = face.id;
        document.targets = {face, line};
        QString error;
        QVERIFY2(document.validate(error), qPrintable(error));
        const QString path = dir.filePath(QStringLiteral("targets.json"));
        QVERIFY2(saveTargetDocumentFile(path, document, error), qPrintable(error));
        GrindingTargetDocument loaded;
        QVERIFY2(loadTargetDocumentFile(path, loaded, error), qPrintable(error));
        QCOMPARE(loaded.targets.size(), size_t(2));
        QCOMPARE(loaded.targets[1].belongsToFaceId, face.id);
        QCOMPARE(loaded.targets[1].widthMm, line.widthMm);
        QCOMPARE(loaded.selectionRevision, quint64(7));
        QVERIFY(!loaded.hardwareValidated);
        QCOMPARE(loaded.mode, QStringLiteral("offline"));

        // 目标文件不得包含已确认对象或重复编号。
        GrindingTargetDocument confirmed = document;
        confirmed.targets[0].state = GrindingTargetState::Confirmed;
        QVERIFY(!confirmed.validate(error));
        QVERIFY(!saveTargetDocumentFile(dir.filePath(QStringLiteral("confirmed.json")), confirmed, error));
        GrindingTargetDocument duplicate = document;
        duplicate.targets.push_back(duplicate.targets.front());
        QVERIFY(!duplicate.validate(error));

        // 损坏、截断、非对象与缺失文件均失败，且不修改输出文档。
        const QString corrupt = dir.filePath(QStringLiteral("corrupt.json"));
        QVERIFY(writeFile(corrupt, QByteArray("{not-json")));
        GrindingTargetDocument untouched = loaded;
        QVERIFY(!loadTargetDocumentFile(corrupt, loaded, error));
        QCOMPARE(loaded.targets.size(), untouched.targets.size());
        const QString arrayPath = dir.filePath(QStringLiteral("array.json"));
        QVERIFY(writeFile(arrayPath, QByteArray("[]")));
        QVERIFY(!loadTargetDocumentFile(arrayPath, loaded, error));
        const QString missing = dir.filePath(QStringLiteral("missing.json"));
        QVERIFY(!loadTargetDocumentFile(missing, loaded, error));
        const QString empty = dir.filePath(QStringLiteral("empty.json"));
        QVERIFY(writeFile(empty, QByteArray()));
        QVERIFY(!loadTargetDocumentFile(empty, loaded, error));

        // 大小上限：读取与序列化都受限。
        QVERIFY(!loadTargetDocumentFile(path, loaded, error, 16));
        QVERIFY(!saveTargetDocumentFile(dir.filePath(QStringLiteral("small.json")), document, error, 16));
        const QString huge = dir.filePath(QStringLiteral("huge.json"));
        QVERIFY(writeFile(huge, QByteArray(70000, ' ')));
        QVERIFY(!loadTargetDocumentFile(huge, loaded, error, 65536));
        QVERIFY(!loadTargetDocumentFile(huge, loaded, error, 1));

        // 写入失败不得报告成功。
        QVERIFY(!saveTargetDocumentFile(dir.filePath(QStringLiteral("no_dir/targets.json")), document, error));
        QVERIFY(!error.isEmpty());

        // 截断合法文件后读取失败。
        QFile good(path);
        QVERIFY(good.open(QIODevice::ReadOnly));
        const QByteArray valid = good.readAll();
        good.close();
        const QString truncated = dir.filePath(QStringLiteral("truncated.json"));
        QVERIFY(writeFile(truncated, valid.left(valid.size() / 2)));
        QVERIFY(!loadTargetDocumentFile(truncated, loaded, error));
    }
    void lineBandValidationChecksWholeWidth() {
        BackendPointCloud plane;
        for (int y = 0; y < 40; ++y) for (int x = 0; x < 40; ++x)
            plane.xyz.insert(plane.xyz.end(), {float(x), float(y), 0.0f});
        plane.validCount = 1600;
        std::vector<std::array<double, 3>> line;
        for (int x = 8; x <= 32; ++x) line.push_back({{double(x), 20.0, 0.0}});

        // 平面中央 6 mm 带宽应通过，边界点数量与检查采样一一对应。
        const LineBandResult ok = validateLineBand(plane, line, {{0, 0, 1}}, 6.0, 1.5, 3, 2000,
                                                   10000000);
        QVERIFY2(ok.ok, qPrintable(ok.error));
        QVERIFY(ok.checkedSamples > 0);
        QCOMPARE(ok.leftEdge.size(), size_t(ok.checkedSamples));
        QCOMPARE(ok.rightEdge.size(), size_t(ok.checkedSamples));
        QVERIFY(ok.maxEdgeDistanceMm < 1e-6);

        // 靠近边缘时外侧带宽越出表面。
        std::vector<std::array<double, 3>> edgeLine;
        for (int x = 8; x <= 32; ++x) edgeLine.push_back({{double(x), 1.0, 0.0}});
        const LineBandResult edge = validateLineBand(plane, edgeLine, {{0, 0, 1}}, 8.0, 1.5, 3,
                                                     2000, 10000000);
        QVERIFY(!edge.ok);
        QVERIFY(edge.unsupportedSamples > 0);

        // 禁磨区覆盖带宽。
        TargetBox box; box.min = {{0, 15, -1}}; box.max = {{40, 25, 1}};
        const LineBandResult excluded = validateLineBand(plane, line, {{0, 0, 1}}, 6.0, 1.5, 3,
                                                         2000, 10000000, {box});
        QVERIFY(!excluded.ok);
        QVERIFY(excluded.excludedSamples > 0);

        // 所属面只包含中央窄条时，带宽越出所属面而不是完全无表面。
        std::vector<int> faceIndices;
        for (int id = 0; id < 1600; ++id) {
            const int y = id / 40;
            if (y >= 18 && y <= 22) faceIndices.push_back(id);
        }
        const LineBandResult outside = validateLineBand(plane, line, {{0, 0, 1}}, 10.0, 1.5, 3,
                                                        2000, 10000000, {}, faceIndices);
        QVERIFY(!outside.ok);
        QVERIFY(outside.outsideFaceSamples > 0);

        // 取消与非法参数明确失败。
        auto cancel = std::make_shared<std::atomic_bool>(true);
        const LineBandResult cancelled = validateLineBand(plane, line, {{0, 0, 1}}, 6.0, 1.5, 3,
                                                          2000, 10000000, {}, {}, cancel);
        QVERIFY(!cancelled.ok && cancelled.cancelled);
        const LineBandResult badWidth = validateLineBand(plane, line, {{0, 0, 1}}, 0.0, 1.5, 3,
                                                         2000, 10000000);
        QVERIFY(!badWidth.ok);
        QVERIFY(!badWidth.error.isEmpty());
    }
    void lineFitRequiresWholeSegmentSupport() {
        BackendPointCloud plane;
        for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x)
            plane.xyz.insert(plane.xyz.end(), {float(x), float(y), 0.0f});
        plane.validCount = 400;
        const std::vector<std::array<double, 3>> line{{{2, 10, 0}}, {{17, 10, 0}}};
        const LineFitResult ok = fitSurfaceLine(plane, line, false, 1.0, 3.0, 5.0, 45.0, 3, 10000000);
        QVERIFY2(ok.ok, qPrintable(ok.error));
        QVERIFY(ok.lengthMm > 14.0 && ok.lengthMm < 16.0);
        QVERIFY(ok.samplePoints.size() > 10);
        QVERIFY(ok.maxProjectionMm < 1e-6);

        // 中间移除一条带 → 整段支持失败，不能只检查端点。
        BackendPointCloud gap;
        for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x) {
            if (x >= 7 && x <= 13) continue;
            gap.xyz.insert(gap.xyz.end(), {float(x), float(y), 0.0f});
        }
        gap.validCount = int(gap.xyz.size() / 3);
        const LineFitResult broken = fitSurfaceLine(gap, line, false, 1.0, 1.5, 2.0, 45.0, 3, 10000000);
        QVERIFY(!broken.ok);
        QVERIFY(broken.unsupportedSamples > 0);

        TargetBox box; box.min = {{7, 0, -1}}; box.max = {{12, 20, 1}};
        const LineFitResult excluded = fitSurfaceLine(plane, line, false, 1.0, 3.0, 5.0, 45.0, 3,
                                                      10000000, {box});
        QVERIFY(!excluded.ok);
        QVERIFY(excluded.excludedSamples > 0);

        auto cancel = std::make_shared<std::atomic_bool>(true);
        const LineFitResult cancelled = fitSurfaceLine(plane, line, false, 1.0, 3.0, 5.0, 45.0, 3,
                                                       10000000, {}, cancel);
        QVERIFY(!cancelled.ok);
        QVERIFY(cancelled.cancelled);
    }

    void digestAndTransform() {
        BackendPointCloud cloud;
        cloud.xyz = {0, 0, 0, 10, 0, 0, 0, 10, 0};
        cloud.validCount = 3;
        const QString digest = pointCloudDigest(cloud);
        QCOMPARE(digest.size(), 64);
        BackendPointCloud changed = cloud;
        changed.xyz[0] = 1;
        QVERIFY(pointCloudDigest(changed) != digest);

        GeometryContext context = validContext();
        context.pose = {{100, -50, 20, 30, -10, 15}};
        const std::array<double, 3> source{{1, 2, 3}};
        const auto workpiece = grindingTransformPoint(context, source);
        const auto restored = grindingTransformPoint(context, workpiece, true);
        for (int i = 0; i < 3; ++i) QVERIFY(std::abs(restored[size_t(i)] - source[size_t(i)]) < 1e-9);

        // 方向只应用旋转，不参与平移；正反变换应互相还原且保持单位长度。
        const std::array<double, 3> direction{{0, 0, 1}};
        const auto rotated = grindingTransformDirection(context, direction);
        const auto rotatedBack = grindingTransformDirection(context, rotated, true);
        for (int i = 0; i < 3; ++i) QVERIFY(std::abs(rotatedBack[size_t(i)] - direction[size_t(i)]) < 1e-9);
        double length = 0.0;
        for (int i = 0; i < 3; ++i) length += rotated[size_t(i)] * rotated[size_t(i)];
        QVERIFY(std::abs(std::sqrt(length) - 1.0) < 1e-9);
    }

    void spatialIndexQueriesAndBudget() {
        BackendPointCloud cloud;
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < 50; ++x)
                cloud.xyz.insert(cloud.xyz.end(), {float(x), float(y), 0.0f});
        cloud.validCount = 40 * 50;
        TargetSpatialIndex::Options options;
        options.cellMm = 4.0;
        options.maxPoints = 5000;
        options.maxChecks = 1000000;
        TargetSpatialIndex index;
        QString error;
        QVERIFY2(index.build(cloud, {}, options, error), qPrintable(error));
        QCOMPARE(index.pointCount(), 2000);

        std::vector<int> hits;
        QVERIFY2(index.queryRadius({{10, 10, 0}}, 5.0, hits, error), qPrintable(error));
        QVERIFY(hits.size() == 81u); // 9×9 网格
        for (int id : hits) {
            QVERIFY(id >= 0 && id < cloud.validCount);
            const int x = id % 50, y = id / 50;
            QVERIFY(std::abs(x - 10) <= 5 && std::abs(y - 10) <= 5);
            QVERIFY((x - 10) * (x - 10) + (y - 10) * (y - 10) <= 25);
        }

        // 取消后不产生索引。
        auto cancel = std::make_shared<std::atomic_bool>(true);
        TargetSpatialIndex cancelled;
        QVERIFY(!cancelled.build(cloud, {}, options, error, cancel));
        QVERIFY(error.contains(QStringLiteral("取消")));

        // 建立阶段的预算不足必须明确失败。
        TargetSpatialIndex::Options tight = options;
        tight.maxChecks = 100;
        TargetSpatialIndex tightIndex;
        QVERIFY(!tightIndex.build(cloud, {}, tight, error));
        QVERIFY(tightIndex.budgetExceeded());
        QVERIFY(!error.isEmpty());

        // 超出允许半径相对格边长时拒绝，不产生无界格遍历。
        QVERIFY(!index.queryRadius({{10, 10, 0}}, 100000.0, hits, error));
    }

    void spatialIndexBenchmark() {
        const int side = 700; // 490000 点，接近默认工作点上限。
        BackendPointCloud cloud;
        cloud.xyz.reserve(side * side * 3);
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
                cloud.xyz.insert(cloud.xyz.end(), {float(x) * 0.5f, float(y) * 0.5f,
                                                   float(2.0 * std::sin(x / 40.0))});
        cloud.validCount = side * side;
        TargetSpatialIndex::Options options;
        options.cellMm = 3.0;
        options.maxPoints = 500000;
        options.maxChecks = 50000000;
        TargetSpatialIndex index;
        QString error;
        QElapsedTimer timer;
        timer.start();
        QVERIFY2(index.build(cloud, {}, options, error), qPrintable(error));
        const double buildMs = timer.nsecsElapsed() / 1e6;
        timer.restart();
        std::vector<int> hits;
        qint64 totalHits = 0;
        for (int i = 0; i < 100; ++i) {
            QVERIFY2(index.queryRadius({{double(i % 20) * 15.0, double(i / 20) * 15.0, 0.0}},
                                       8.0, hits, error), qPrintable(error));
            totalHits += qint64(hits.size());
        }
        const double queryMs = timer.nsecsElapsed() / 1e6;
        qInfo() << "TARGET_INDEX_BENCH points=" << index.pointCount()
                << "build_ms=" << buildMs << "query100_ms=" << queryMs
                << "hits=" << totalHits << "checks=" << index.checks();
        QVERIFY(index.pointCount() == side * side);
        QVERIFY(!index.budgetExceeded());
    }
};

QTEST_GUILESS_MAIN(TestGrindingTarget)
#include "tst_grinding_target.moc"
