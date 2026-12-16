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

    void featureLineDetectionEvidenceAndBounds() {
        // 合成点云：平面 + 沿 X 的纵向折线脊（z 在 y>=15 斜坡上升），验证合模线证据与追踪。
        BackendPointCloud ridge;
        for (int y = 0; y < 30; ++y) for (int x = 0; x < 50; ++x) {
            const double z = y <= 15 ? 0.0 : 1.5 * (y - 15);
            ridge.xyz.insert(ridge.xyz.end(), {float(x), float(y), float(z)});
        }
        ridge.width = ridge.validCount = 1500; ridge.height = 1;
        const GeometryContext ctx = validContext();
        FeatureLineRequest req;
        req.featureType = QStringLiteral("parting_line");
        req.rangeDefined = true;
        req.rangeMin = {{-10, -10, -10}}; req.rangeMax = {{100, 100, 100}};
        req.connectRadiusMm = 2.0; req.ridgeRatio = 0.08;
        req.minLineLengthMm = 10.0; req.minSupportPoints = 8;
        QString error;
        QVERIFY2(req.validate(error), qPrintable(error));
        const FeatureLineResult detected = detectFeatureLines(ridge, ctx, req, 7);
        QVERIFY2(detected.ok, qPrintable(detected.error));
        QCOMPARE(detected.requestId, quint64(7));
        QCOMPARE(detected.algorithmVersion, QStringLiteral("feature-line-v1"));
        QVERIFY(!detected.candidates.empty());
        const FeatureCandidate &top = detected.candidates.front();
        QCOMPARE(top.featureType, QStringLiteral("parting_line"));
        QVERIFY(top.kind == GrindingTargetKind::Line);
        QVERIFY(top.lengthMm >= 10.0);
        QVERIFY(top.maxGapMm <= req.connectRadiusMm + 1e-9);
        QVERIFY(top.controlPoints.size() >= 2);
        QVERIFY(top.supportPoints >= req.minSupportPoints);
        QVERIFY(top.evidenceStrength > 0.0 && top.evidenceStrength <= 1.0);
        QVERIFY(top.score >= 0.0 && top.score <= 1.0);
        QVERIFY(top.algorithmVersion == QStringLiteral("feature-line-v1"));
        // 候选沿 X 方向延伸，y 位于脊线附近；输出转到 workpiece 坐标（此处为恒等）。
        double minX = 1e9, maxX = -1e9, sumY = 0.0;
        for (const auto &p : top.controlPoints) {
            minX = std::min(minX, p[0]); maxX = std::max(maxX, p[0]); sumY += p[1];
        }
        QVERIFY(maxX - minX > 20.0);
        QVERIFY(std::abs(sumY / double(top.controlPoints.size()) - 15.0) < 3.0);
        QVERIFY(top.validate(error));
        QVERIFY(top.toVariant().contains(QStringLiteral("evidenceStrength")));
        FeatureCandidate roundTrip;
        QVERIFY2(FeatureCandidate::fromVariant(top.toVariant(), roundTrip, error), qPrintable(error));
        QCOMPARE(roundTrip.score, top.score);
        QCOMPARE(roundTrip.supportPoints, top.supportPoints);
        QCOMPARE(roundTrip.evidenceStrength, top.evidenceStrength);

        // 非恒等变换：输出候选点在 workpiece 坐标，长度保持。
        GeometryContext rotated = ctx;
        rotated.pose = {{10, 20, 30, 0, 0, 90}};
        const FeatureLineResult transformed = detectFeatureLines(ridge, rotated, req, 8);
        QVERIFY2(transformed.ok, qPrintable(transformed.error));
        QVERIFY(!transformed.candidates.empty());
        QVERIFY(std::abs(transformed.candidates.front().lengthMm - top.lengthMm) < 1e-6);
        const auto &tp = transformed.candidates.front().controlPoints.front();
        const auto expect = grindingTransformPoint(rotated, top.controlPoints.front());
        for (int axis = 0; axis < 3; ++axis) QVERIFY(std::abs(tp[size_t(axis)] - expect[size_t(axis)]) < 1e-6);

        // 毛刺线：平面上方孤立细线上的点应产生毛刺候选；纯平面不得产生任何候选。
        BackendPointCloud burr;
        for (int y = 0; y < 30; ++y) for (int x = 0; x < 50; ++x) {
            if (y == 15) continue; // 细槽上方孤立凸起线。
            burr.xyz.insert(burr.xyz.end(), {float(x), float(y), 0.0f});
        }
        for (int x = 10; x <= 40; ++x)
            burr.xyz.insert(burr.xyz.end(), {float(x), 15.0f, 1.2f});
        burr.width = burr.validCount = int(burr.xyz.size() / 3); burr.height = 1;
        FeatureLineRequest burrReq;
        burrReq.featureType = QStringLiteral("burr_line");
        burrReq.rangeDefined = true;
        burrReq.rangeMin = {{-10, -10, -10}}; burrReq.rangeMax = {{100, 100, 100}};
        burrReq.connectRadiusMm = 2.0; burrReq.burrHeightMm = 1.0;
        burrReq.burrBaselineResidualMm = 0.5; burrReq.minLineLengthMm = 10.0;
        QVERIFY2(burrReq.validate(error), qPrintable(error));
        const FeatureLineResult burrResult = detectFeatureLines(burr, ctx, burrReq);
        QVERIFY2(burrResult.ok, qPrintable(burrResult.error));
        QVERIFY(!burrResult.candidates.empty());
        const FeatureCandidate &burrTop = burrResult.candidates.front();
        QCOMPARE(burrTop.featureType, QStringLiteral("burr_line"));
        QVERIFY(burrTop.lengthMm >= 10.0);
        double burrMaxX = -1e9, burrMinX = 1e9;
        for (const auto &p : burrTop.controlPoints) {
            burrMaxX = std::max(burrMaxX, p[0]); burrMinX = std::min(burrMinX, p[0]);
            QVERIFY(std::abs(p[1] - 15.0) < 3.0);
        }
        QVERIFY(burrMaxX - burrMinX > 10.0);

        BackendPointCloud flat;
        for (int y = 0; y < 30; ++y) for (int x = 0; x < 50; ++x)
            flat.xyz.insert(flat.xyz.end(), {float(x), float(y), 0.0f});
        flat.width = flat.validCount = 1500; flat.height = 1;
        FeatureLineRequest flatReq = req;
        const FeatureLineResult noParting = detectFeatureLines(flat, ctx, flatReq);
        QVERIFY2(noParting.ok, qPrintable(noParting.error));
        QVERIFY(noParting.candidates.empty());
        flatReq = burrReq;
        const FeatureLineResult noBurr = detectFeatureLines(flat, ctx, flatReq);
        QVERIFY2(noBurr.ok, qPrintable(noBurr.error));
        QVERIFY(noBurr.candidates.empty());
    }

    void featureLineBranchGapAndScopeBounds() {
        BackendPointCloud ridge;
        for (int y = 0; y < 30; ++y) for (int x = 0; x < 50; ++x) {
            if (x >= 23 && x <= 27) continue; // 5 mm 缺口，追踪不得跨缺架桥。
            const double z = y <= 15 ? 0.0 : 1.5 * (y - 15);
            ridge.xyz.insert(ridge.xyz.end(), {float(x), float(y), float(z)});
        }
        ridge.width = ridge.validCount = int(ridge.xyz.size() / 3); ridge.height = 1;
        FeatureLineRequest req;
        req.featureType = QStringLiteral("parting_line");
        req.rangeDefined = true; req.rangeMin = {{-10, -10, -10}}; req.rangeMax = {{100, 100, 100}};
        req.connectRadiusMm = 2.0; req.ridgeRatio = 0.08; req.minLineLengthMm = 5.0;
        req.minSupportPoints = 6;
        QString error;
        const auto gapResult = detectFeatureLines(ridge, validContext(), req);
        QVERIFY2(gapResult.ok, qPrintable(gapResult.error));
        QVERIFY(gapResult.candidates.size() >= 2);
        for (const auto &candidate : gapResult.candidates) {
            QVERIFY(candidate.maxGapMm <= req.connectRadiusMm + 1e-9);
            bool left = false, right = false;
            for (const auto &p : candidate.controlPoints) {
                if (p[0] < 22.0) left = true;
                if (p[0] > 28.0) right = true;
            }
            QVERIFY(!(left && right)); // 不得跨缺口自动连接两端。
        }
        const bool gapEvidence = std::any_of(gapResult.candidates.begin(), gapResult.candidates.end(),
                                             [](const FeatureCandidate &c) { return c.hasGap; });
        QVERIFY(gapEvidence);

        // 搜索范围与选面点集：不修改预处理 ROI；范围外/子集外点不参与。
        FeatureLineRequest restricted = req;
        restricted.rangeMin = {{-10, -10, -10}}; restricted.rangeMax = {{15, 100, 100}};
        const auto leftOnly = detectFeatureLines(ridge, validContext(), restricted);
        QVERIFY2(leftOnly.ok, qPrintable(leftOnly.error));
        QVERIFY(!leftOnly.candidates.empty());
        for (const auto &candidate : leftOnly.candidates)
            for (const auto &p : candidate.controlPoints) QVERIFY(p[0] <= 15.0 + 1e-9);
        FeatureLineRequest subsetReq = req;
        subsetReq.rangeDefined = false;
        for (int id = 0; id < ridge.validCount; ++id) {
            const float px = ridge.xyz[size_t(id) * 3], py = ridge.xyz[size_t(id) * 3 + 1];
            if (px >= 30.0f && px <= 49.0f && py >= 12.0f && py <= 18.0f)
                subsetReq.searchPointIndices.push_back(id);
        }
        const auto subsetResult = detectFeatureLines(ridge, validContext(), subsetReq);
        QVERIFY2(subsetResult.ok, qPrintable(subsetResult.error));
        QVERIFY(!subsetResult.candidates.empty());
        for (const auto &candidate : subsetResult.candidates)
            for (const auto &p : candidate.controlPoints) QVERIFY(p[0] >= 30.0 - 1e-9);

        // 缺少搜索依据、未知类型与越界序号必须明确失败。
        FeatureLineRequest missing = req; missing.rangeDefined = false;
        QVERIFY(!missing.validate(error));
        QVERIFY(error.contains(QStringLiteral("搜索范围")));
        FeatureLineRequest unknown = req; unknown.featureType = QStringLiteral("other");
        QVERIFY(!unknown.validate(error));
        FeatureLineRequest badSubset = subsetReq; badSubset.searchPointIndices.push_back(999999);
        const auto rejected = detectFeatureLines(ridge, validContext(), badSubset);
        QVERIFY(!rejected.ok);
        QVERIFY(rejected.error.contains(QStringLiteral("范围")));
        // 点数上限/预算：报告失败阶段，不发布部分候选。
        FeatureLineRequest tiny = req; tiny.maxPoints = 50;
        const auto pointsLimit = detectFeatureLines(ridge, validContext(), tiny);
        QVERIFY(!pointsLimit.ok);
        QVERIFY(pointsLimit.error.contains(QStringLiteral("超过上限")));
        FeatureLineRequest budget = req; budget.maxChecks = 5;
        const auto budgetFail = detectFeatureLines(ridge, validContext(), budget);
        QVERIFY(!budgetFail.ok);
        QVERIFY(!budgetFail.error.isEmpty());
        // 取消不返回候选。
        auto cancel = std::make_shared<std::atomic_bool>(true);
        const auto cancelled = detectFeatureLines(ridge, validContext(), req, 0, cancel);
        QVERIFY(!cancelled.ok);
        QVERIFY(cancelled.cancelled);
        QVERIFY(cancelled.candidates.empty());
        // 候选数量上限：截断标记且不超限。
        FeatureLineRequest one = req; one.maxCandidates = 1; one.minSupportPoints = 3; one.minLineLengthMm = 0.5;
        const auto capped = detectFeatureLines(ridge, validContext(), one);
        QVERIFY2(capped.ok, qPrintable(capped.error));
        QVERIFY(capped.candidates.size() <= 1);
        // 最小线长过滤后无候选时不生成示例线。
        FeatureLineRequest tooLong = req; tooLong.minLineLengthMm = 500.0;
        const auto none = detectFeatureLines(ridge, validContext(), tooLong);
        QVERIFY2(none.ok, qPrintable(none.error));
        QVERIFY(none.candidates.empty());
    }

    void featureLineBranchSplitsAndMarks() {
        // 十字折线脊：四个象限各自近似平面，交叉处为分支；追踪应拆分并标记分支。
        BackendPointCloud cross;
        for (int y = 0; y < 30; ++y) for (int x = 0; x < 50; ++x) {
            const double z = 0.8 * (std::abs(x - 25) + std::abs(y - 15));
            cross.xyz.insert(cross.xyz.end(), {float(x), float(y), float(z)});
        }
        cross.width = cross.validCount = 1500; cross.height = 1;
        FeatureLineRequest req;
        req.featureType = QStringLiteral("parting_line");
        req.rangeDefined = true; req.rangeMin = {{-10, -10, -10}}; req.rangeMax = {{100, 100, 100}};
        req.connectRadiusMm = 2.5; req.ridgeRatio = 0.08;
        req.minSupportPoints = 6; req.minLineLengthMm = 5.0;
        QString error;
        QVERIFY2(req.validate(error), qPrintable(error));
        const FeatureLineResult result = detectFeatureLines(cross, validContext(), req);
        QVERIFY2(result.ok, qPrintable(result.error));
        QVERIFY(result.candidates.size() >= 2);
        bool branchFlagged = false;
        for (const auto &candidate : result.candidates) {
            QVERIFY(candidate.validate(error));
            if (candidate.hasBranch) branchFlagged = true;
        }
        QVERIFY(branchFlagged);
        // 每个候选仍是简单有序链（不形成自交的单一交叉对象）：按顺序长度与端点跨度一致。
        for (const auto &candidate : result.candidates) {
            double pathLength = 0.0;
            for (size_t i = 1; i < candidate.controlPoints.size(); ++i) {
                const auto &a = candidate.controlPoints[i - 1];
                const auto &b = candidate.controlPoints[i];
                const double dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
                pathLength += std::sqrt(dx * dx + dy * dy + dz * dz);
            }
            QVERIFY(std::abs(pathLength - candidate.lengthMm) / qMax(1.0, candidate.lengthMm) < 0.25);
        }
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
