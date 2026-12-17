/**
 * @file tst_grinding_path.cpp
 * @brief V1.16 打磨工艺路径生成回归（纯离线几何/契约，不依赖相机与设备）。
 */
#include "sanding_ui/grinding_path_planner.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <atomic>
#include <cmath>
#include <limits>

using namespace sanding_ui;

namespace {

GeometryContext baseContext(const BackendPointCloud &cloud)
{
    GeometryContext c;
    c.taskId = QStringLiteral("path-task-01");
    c.inputRevision = 11;
    c.parametersRevision = 22;
    c.calibrationRevision = 33;
    c.geometryRevision = 44;
    c.geometryDigest = pointCloudDigest(cloud);
    c.sourceFrame = QStringLiteral("source");
    c.targetFrame = QStringLiteral("workpiece");
    c.sourceUnit = QStringLiteral("mm");
    c.pose = {{0, 0, 0, 0, 0, 0}};
    return c;
}

void appendPoint(BackendPointCloud &cloud, double x, double y, double z)
{
    cloud.xyz.push_back(float(x));
    cloud.xyz.push_back(float(y));
    cloud.xyz.push_back(float(z));
    ++cloud.validCount;
}

BackendPointCloud rectCloud(double x0, double x1, double y0, double y1, double step, double z = 0.0,
                            int *widthPoints = nullptr)
{
    BackendPointCloud cloud;
    cloud.width = int(std::round((x1 - x0) / step)) + 1;
    cloud.height = int(std::round((y1 - y0) / step)) + 1;
    if (widthPoints) *widthPoints = cloud.width;
    for (double y = y0; y <= y1 + 1e-9; y += step)
        for (double x = x0; x <= x1 + 1e-9; x += step)
            appendPoint(cloud, x, y, z);
    return cloud;
}

std::vector<int> allIndices(const BackendPointCloud &cloud)
{
    std::vector<int> indices;
    const int n = int(cloud.xyz.size() / 3);
    indices.reserve(size_t(n));
    for (int i = 0; i < n; ++i) indices.push_back(i);
    return indices;
}

GrindingTarget makeFace(const BackendPointCloud &cloud, const GeometryContext &context,
                        const QString &id = QStringLiteral("face-1"))
{
    GrindingTarget t;
    t.id = id;
    t.name = id;
    t.kind = GrindingTargetKind::Face;
    t.state = GrindingTargetState::Confirmed;
    t.selectionMode = QStringLiteral("rect");
    t.source = QStringLiteral("manual");
    t.context = context;
    t.pointIndices = allIndices(cloud);
    t.normalSide = {{0, 0, 1}};
    t.quality.checked = true;
    t.quality.passed = true;
    t.quality.ruleId = QStringLiteral("rule-plane");
    t.quality.ruleType = QStringLiteral("surface_geometry");
    return t;
}

GrindingTarget makeLine(const GeometryContext &context, const QString &faceId,
                        const std::vector<std::array<double, 3>> &sampled,
                        double widthMm = 10.0, int passes = 1, double offsetMm = 0.0,
                        const QString &id = QStringLiteral("line-1"),
                        const QString &source = QStringLiteral("manual"))
{
    GrindingTarget t;
    t.id = id;
    t.name = id;
    t.kind = GrindingTargetKind::Line;
    t.state = GrindingTargetState::Confirmed;
    t.selectionMode = source == QStringLiteral("auto") ? QStringLiteral("auto") : QStringLiteral("manual");
    t.source = source;
    t.candidateId = source == QStringLiteral("auto") ? QStringLiteral("cand-1") : QString();
    t.context = context;
    t.belongsToFaceId = faceId;
    t.controlPoints = sampled;
    t.sampledPoints = sampled;
    t.closed = false;
    t.widthMm = widthMm;
    t.passes = passes;
    t.offsetMm = offsetMm;
    t.normalSide = {{0, 0, 1}};
    t.lengthMm = 10.0;
    t.bandChecked = true;
    t.bandPassed = true;
    t.bandWidthMm = widthMm;
    t.quality.checked = true;
    t.quality.passed = true;
    t.quality.ruleId = QStringLiteral("rule-plane");
    t.quality.ruleType = QStringLiteral("surface_geometry");
    return t;
}

ConfirmedTargetBundle makeBundle(const GeometryContext &context, std::vector<GrindingTarget> targets)
{
    ConfirmedTargetBundle bundle;
    bundle.context = context;
    bundle.selectionRevision = 7;
    bundle.mode = QStringLiteral("offline");
    bundle.hardwareValidated = false;
    bundle.createdAt = QStringLiteral("2026-12-17T00:00:00Z");
    bundle.targets = std::move(targets);
    for (size_t i = 0; i < bundle.targets.size(); ++i)
    {
        bundle.targets[i].order = int(i);
        bundle.targets[i].state = GrindingTargetState::Confirmed;
    }
    return bundle;
}

PathPlanningRequest defaultRequest()
{
    PathPlanningRequest req;
    req.tool.effectiveWidthMm = 10.0;
    req.tool.toolDiameterMm = 80.0;
    req.tool.overlapRatio = 0.0;
    req.tool.edgeMarginMm = 0.0;
    req.tool.passes = 1;
    req.tool.recipeId = QStringLiteral("recipe-path");
    req.tool.recipeVersion = QStringLiteral("v1");
    req.transition.approachMm = 5.0;
    req.transition.retractMm = 5.0;
    req.transition.clearanceMm = 10.0;
    req.hasScanDirection = true;
    req.scanDirection = {{1, 0, 0}};
    req.boundaryCellMm = 1.0;
    req.lineResampleStepMm = 2.0;
    req.surfaceToleranceMm = 0.5;
    req.normalNeighborRadiusMm = 1.5;
    req.maxNormalAngleDeg = 30.0;
    req.minNeighbors = 3;
    req.snapToleranceMm = 1.0;
    req.maxChecks = 50000000;
    return req;
}

int countType(const GrindingPathPlan &plan, PathSegmentType type)
{
    int n = 0;
    for (const auto &s : plan.segments) if (s.type == type) ++n;
    return n;
}

bool hasProblem(const GrindingPathPlan &plan, const QString &code)
{
    for (const auto &p : plan.problems) if (p.code == code) return true;
    return false;
}

} // namespace

class TestGrindingPath : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {}

    void toolParametersAndSpacing()
    {
        PathToolParameters p;
        p.effectiveWidthMm = 10.0;
        p.overlapRatio = 0.0;
        QVERIFY(p.validate());
        QCOMPARE(p.spacingMm(), 10.0);
        p.overlapRatio = 0.5;
        QVERIFY(p.validate());
        QCOMPARE(p.spacingMm(), 5.0);

        QVariantList issues;
        PathToolParameters bad = p;
        bad.effectiveWidthMm = 0.0;
        QVERIFY(!bad.validate(&issues));
        QVERIFY(!issues.isEmpty());
        QCOMPARE(issues.first().toMap().value(QStringLiteral("field")).toString(), QStringLiteral("effectiveWidthMm"));
        bad = p; bad.overlapRatio = 1.0; issues.clear(); QVERIFY(!bad.validate(&issues));
        QCOMPARE(issues.first().toMap().value(QStringLiteral("field")).toString(), QStringLiteral("overlapRatio"));
        bad = p; bad.edgeMarginMm = -1.0; issues.clear(); QVERIFY(!bad.validate(&issues));
        QCOMPARE(issues.first().toMap().value(QStringLiteral("field")).toString(), QStringLiteral("edgeMarginMm"));
        bad = p; bad.passes = 0; issues.clear(); QVERIFY(!bad.validate(&issues));
        QCOMPARE(issues.first().toMap().value(QStringLiteral("field")).toString(), QStringLiteral("passes"));
        bad = p; bad.toolDiameterMm = 0.0; issues.clear(); QVERIFY(!bad.validate(&issues));
        QCOMPARE(issues.first().toMap().value(QStringLiteral("field")).toString(), QStringLiteral("toolDiameterMm"));

        PathToolParameters parsed;
        QVariantList parseIssues;
        QVERIFY2(PathToolParameters::fromVariant(p.toVariant(), parsed, &parseIssues),
                 parseIssues.isEmpty() ? "" : qPrintable(parseIssues.first().toMap().value("message").toString()));
        QCOMPARE(parsed.recipeVersion, QStringLiteral("grinding-path-recipe-v1"));
        QCOMPARE(parsed.spacingMm(), 5.0);
    }

    void resampleOpenAndClosedLines()
    {
        std::vector<std::array<double, 3>> open = {{{0, 0, 0}}, {{1, 0, 0}}, {{10, 0, 0}}};
        std::vector<std::array<double, 3>> out;
        QString error;
        QVERIFY2(resampleGrindingPolyline(open, false, 3.0, out, error), qPrintable(error));
        QCOMPARE(out.front(), open.front());
        QCOMPARE(out.back(), open.back());
        QVERIFY(out.size() >= 5);
        for (size_t i = 0; i + 1 < out.size(); ++i)
        {
            const double d = std::sqrt(std::pow(out[i + 1][0] - out[i][0], 2) +
                                       std::pow(out[i + 1][1] - out[i][1], 2));
            QVERIFY(d > 1e-9);
            if (i + 2 < out.size()) QVERIFY(std::abs(d - 3.0) < 1e-6);
            else QVERIFY(d <= 3.0 + 1e-6);
        }
        // 非均匀节点上的不足一步尾段保留（9 -> 10 为 1mm 尾段）。
        QVERIFY(std::abs(out[out.size() - 2][0] - 9.0) < 1e-6);
        QCOMPARE(out.back()[0], 10.0);

        std::vector<std::array<double, 3>> square = {{{0, 0, 0}}, {{10, 0, 0}}, {{10, 10, 0}}, {{0, 10, 0}}};
        QVERIFY2(resampleGrindingPolyline(square, true, 2.5, out, error), qPrintable(error));
        QVERIFY(out.size() >= 16);
        double expected = 40.0 / double(out.size());
        for (size_t i = 0; i < out.size(); ++i)
        {
            const auto &a = out[i], &b = out[(i + 1) % out.size()];
            const double d = std::sqrt(std::pow(b[0] - a[0], 2) + std::pow(b[1] - a[1], 2));
            QVERIFY(std::abs(d - expected) < 1e-5);
            QVERIFY(d > 1e-6);
        }
    }

    void localPoseFrames()
    {
        std::array<double, 3> x, y, z;
        QString error;
        QVERIFY2(buildPathLocalFrame({{0, 0, 1}}, {{1, 0, 0}}, x, y, z, error), qPrintable(error));
        QVERIFY(std::abs(x[0] - 1.0) < 1e-9 && std::abs(y[1] - 1.0) < 1e-9 && std::abs(z[2] - 1.0) < 1e-9);
        QVERIFY(std::abs(x[0] * y[0] + x[1] * y[1] + x[2] * y[2]) < 1e-9);
        // 非正交前进方向投影去法向分量后归一化。
        QVERIFY(buildPathLocalFrame({{0, 0, 1}}, {{1, 0, 2}}, x, y, z, error));
        QVERIFY(std::abs(x[0] - 1.0) < 1e-9 && std::abs(x[2]) < 1e-9);
        // 切向退化：前进方向与法向平行。
        QVERIFY(!buildPathLocalFrame({{0, 0, 1}}, {{0, 0, 2}}, x, y, z, error));
        QVERIFY(!error.isEmpty());
    }

    void batchReviewBlocksEmptyInvalidAndDemo()
    {
        BackendPointCloud cloud = rectCloud(0, 20, 0, 20, 1.0);
        const GeometryContext ctx = baseContext(cloud);
        ConfirmedTargetBundle empty;
        empty.context = ctx;
        empty.selectionRevision = 1;
        QVERIFY(!reviewTargetBatchForPathPlanning(empty).isEmpty());

        ConfirmedTargetBundle demo = makeBundle(ctx, {makeFace(cloud, ctx)});
        demo.mode = QStringLiteral("demo");
        demo.targets[0].source = QStringLiteral("demo");
        demo.targets[0].state = GrindingTargetState::Ready;
        const QVariantList issues = reviewTargetBatchForPathPlanning(demo);
        QVERIFY(issues.size() >= 3);
        PathPlanningRequest req = defaultRequest();
        const GrindingPathPlan plan = planGrindingPath(demo, cloud, req);
        QVERIFY(!plan.ok);
        QVERIFY(!plan.handoffAllowed);
        QVERIFY(plan.segments.empty());
        QCOMPARE(plan.status, QStringLiteral("BLOCKED"));
        QVERIFY(hasProblem(plan, QStringLiteral("BATCH_DEMO_MODE")));

        // 自动候选缺少审核来源与质量时阻断。
        ConfirmedTargetBundle candidate = makeBundle(ctx, {makeFace(cloud, ctx), makeLine(ctx, "face-1",
            {{{0, 10, 0}}, {{20, 10, 0}}}, 10.0, 1, 0.0, "line-auto", "auto")});
        candidate.targets[1].candidateId.clear();
        candidate.targets[1].quality.checked = false;
        const QVariantList candIssues = reviewTargetBatchForPathPlanning(candidate);
        QVERIFY(!candIssues.isEmpty());
        const GrindingPathPlan candPlan = planGrindingPath(candidate, cloud, req);
        QVERIFY(!candPlan.ok && !candPlan.handoffAllowed && candPlan.segments.empty());
        QVERIFY(hasProblem(candPlan, QStringLiteral("TARGET_LINE_FACE_MISSING")) ||
                hasProblem(candPlan, QStringLiteral("TARGET_LINE_UNVALIDATED")) ||
                hasProblem(candPlan, QStringLiteral("TARGET_CANDIDATE_UNREVIEWED")));
    }

    void boundaryLoopsOuterHoleIsland()
    {
        BackendPointCloud cloud;
        // 20x20 面，中心 8x8 孔，孔内 2x2 孤岛；左上角削去形成凹边。
        for (int y = 0; y < 20; ++y)
            for (int x = 0; x < 20; ++x)
            {
                if (x < 5 && y < 5) continue;
                const bool insideHole = x >= 6 && x < 14 && y >= 6 && y < 14;
                const bool island = x >= 9 && x < 11 && y >= 9 && y < 11;
                if (insideHole && !island) continue;
                appendPoint(cloud, double(x), double(y), 0.0);
            }
        const GeometryContext ctx = baseContext(cloud);
        ConfirmedTargetBundle bundle = makeBundle(ctx, {makeFace(cloud, ctx)});
        QString error;
        QVERIFY2(bundle.validate(error), qPrintable(error));
        std::vector<PathProblem> problems;
        const auto loops = extractFaceBoundaryLoops(cloud, bundle.targets[0], 1.0, &problems);
        int outers = 0, holes = 0, islands = 0;
        for (const auto &loop : loops)
        {
            QVERIFY(loop.closed);
            QVERIFY(loop.points.size() >= 3);
            if (loop.kind == "outer") ++outers;
            else if (loop.kind == "hole") ++holes;
            else if (loop.kind == "island") ++islands;
        }
        QCOMPARE(outers, 1);
        QCOMPARE(holes, 1);
        QCOMPARE(islands, 1);
        for (const auto &loop : loops)
            QVERIFY(loop.id.startsWith(QStringLiteral("face-1-")));
    }

    void rasterReciprocalPathAndSpacing()
    {
        BackendPointCloud cloud = rectCloud(0, 60, 0, 40, 2.0);
        const GeometryContext ctx = baseContext(cloud);
        ConfirmedTargetBundle bundle = makeBundle(ctx, {makeFace(cloud, ctx)});
        PathPlanningRequest req = defaultRequest();
        req.tool.effectiveWidthMm = 10.0;
        req.tool.overlapRatio = 0.0;
        req.boundaryCellMm = 2.0;
        req.lineResampleStepMm = 4.0;
        req.surfaceToleranceMm = 1.0;
        req.normalNeighborRadiusMm = 3.0;
        req.minNeighbors = 3;
        const GrindingPathPlan plan = planGrindingPath(bundle, cloud, req);
        QVERIFY2(plan.ok, qPrintable(plan.error));
        QVERIFY2(plan.handoffAllowed, qPrintable(plan.problems.empty() ? plan.summary : plan.problems.front().message));
        QString error;
        QVERIFY2(plan.validate(error, true), qPrintable(error));
        QVERIFY(countType(plan, PathSegmentType::Contact) >= 3);
        QVERIFY(countType(plan, PathSegmentType::Approach) >= 1);
        QVERIFY(countType(plan, PathSegmentType::Retract) >= 1);
        QVERIFY(countType(plan, PathSegmentType::Transition) >= 1);

        // 扫描道沿指定方向交替：按不同 v 分组的接触段切向 X 符号交替。
        double lastY = -1e9;
        int dirSign = 0, rows = 0;
        for (const auto &seg : plan.segments)
        {
            if (seg.type != PathSegmentType::Contact) continue;
            const double y = seg.points.front()[1];
            if (std::abs(y - lastY) < 1e-3) continue;
            lastY = y;
            const double dx = seg.points.back()[0] - seg.points.front()[0];
            const int sign = dx >= 0 ? 1 : -1;
            if (rows > 0) QVERIFY(sign == -dirSign);
            dirSign = sign;
            ++rows;
        }
        QVERIFY(rows >= 3);
        // 换向段不越出允许域：所有接触/面内转场点位于矩形内。
        for (const auto &seg : plan.segments)
        {
            if (seg.type != PathSegmentType::Contact && !(seg.type == PathSegmentType::Transition && !seg.needsObstacleAvoidance))
                continue;
            for (const auto &p : seg.points)
            {
                QVERIFY(p[0] >= -1e-3 && p[0] <= 60.0 + 1e-3);
                QVERIFY(p[1] >= -1e-3 && p[1] <= 40.0 + 1e-3);
                QVERIFY(std::abs(p[2]) <= 1e-3);
            }
        }
        // 接触段契约字段齐备。
        for (const auto &seg : plan.segments)
        {
            QCOMPARE(seg.coordinateFrame, QStringLiteral("workpiece"));
            QVERIFY(!seg.batchDigest.isEmpty());
            QVERIFY(!seg.processRef.isEmpty());
            QCOMPARE(seg.version, QStringLiteral("grinding-path-v1"));
            QCOMPARE(seg.normals.size(), seg.points.size());
            QCOMPARE(seg.tangents.size(), seg.points.size());
            if (seg.type == PathSegmentType::Contact)
            {
                QCOMPARE(seg.localX.size(), seg.points.size());
                QCOMPARE(seg.localY.size(), seg.points.size());
            }
        }
        // 真实指标与覆盖不重复计数。
        QVERIFY(plan.metrics.contactLengthMm > 0.0);
        QVERIFY(plan.metrics.airLengthMm > 0.0);
        QVERIFY(plan.metrics.totalPoints == int(plan.metrics.totalPoints));
        QVERIFY(plan.metrics.faceCoverageKnown);
        QVERIFY(plan.metrics.faceCoverage > 0.5 && plan.metrics.faceCoverage <= 1.0 + 1e-9);
        QVERIFY(plan.metrics.targetAreaMm2 > 0.0);
        QVERIFY(plan.metrics.coveredAreaMm2 <= plan.metrics.targetAreaMm2 + 1e-6);
        QVERIFY(plan.metrics.edgeResidualWidthMm >= 0.0);
        QVERIFY(!plan.metrics.timeKnown);
        QVERIFY(plan.metrics.estimatedTimeSec < 0.0);
        QCOMPARE(plan.metrics.nominalSpacingMm, 10.0);

        // 指定起点：首段进刀从起点开始。
        PathPlanningRequest startReq = req;
        startReq.hasStartPoint = true;
        startReq.startPoint = {{5.0, 5.0, 8.0}};
        const GrindingPathPlan startPlan = planGrindingPath(bundle, cloud, startReq);
        QVERIFY2(startPlan.ok, qPrintable(startPlan.error));
        bool approachFromStart = false;
        for (const auto &seg : startPlan.segments)
        {
            if (seg.type != PathSegmentType::Approach) continue;
            QVERIFY(std::abs(seg.points.front()[0] - 5.0) < 1e-6);
            QVERIFY(std::abs(seg.points.front()[1] - 5.0) < 1e-6);
            QVERIFY(std::abs(seg.points.front()[2] - 8.0) < 1e-6);
            approachFromStart = true;
            break;
        }
        QVERIFY(approachFromStart);
        // 工具参数随结果保存配方版本。
        QCOMPARE(plan.toVariant().value("tool").toMap().value("recipeVersion").toString(),
                 QStringLiteral("v1"));

        // 重叠率 0.5：名义道距 10 -> 5，边缘残余宽度报告。
        PathPlanningRequest overlapReq = req;
        overlapReq.tool.overlapRatio = 0.5;
        overlapReq.tool.edgeMarginMm = 2.0;
        const GrindingPathPlan plan2 = planGrindingPath(bundle, cloud, overlapReq);
        QVERIFY2(plan2.ok, qPrintable(plan2.error));
        QCOMPARE(plan2.metrics.nominalSpacingMm, 5.0);
        QVERIFY(plan2.metrics.edgeResidualWidthMm >= 0.0);
        QVERIFY(countType(plan2, PathSegmentType::Contact) > countType(plan, PathSegmentType::Contact));
        // 重复确定性计算一致。
        const GrindingPathPlan plan2b = planGrindingPath(bundle, cloud, overlapReq);
        QCOMPARE(plan2.toVariant().value("metrics").toMap(), plan2b.toVariant().value("metrics").toMap());
        QCOMPARE(plan2.segments.size(), plan2b.segments.size());
    }

    void lineOffsetPassesAndRejection()
    {
        BackendPointCloud cloud = rectCloud(0, 60, 0, 40, 1.0);
        const GeometryContext ctx = baseContext(cloud);
        GrindingTarget line = makeLine(ctx, "face-1", {{{10, 20, 0}}, {{30, 20, 0}}, {{50, 20, 0}}},
                                       10.0, 3, 0.0, "line-1", "auto");
        ConfirmedTargetBundle bundle = makeBundle(ctx, {makeFace(cloud, ctx), line});
        QString error;
        QVERIFY2(bundle.validate(error), qPrintable(error));
        PathPlanningRequest req = defaultRequest();
        req.tool.overlapRatio = 0.2; // 线宽 10 * 0.8 = 8 mm 道距
        req.lineResampleStepMm = 5.0;
        req.surfaceToleranceMm = 1.0;
        req.normalNeighborRadiusMm = 2.5;
        req.minNeighbors = 3;
        req.snapToleranceMm = 2.0;
        const GrindingPathPlan plan = planGrindingPath(bundle, cloud, req);
        QVERIFY2(plan.ok, qPrintable(plan.error));
        QVERIFY2(plan.handoffAllowed, qPrintable(plan.problems.empty() ? plan.summary : plan.problems.front().message));
        int passes = 0;
        std::vector<double> offsets;
        for (const auto &seg : plan.segments)
        {
            if (seg.targetId != "line-1" || seg.type != PathSegmentType::Contact) continue;
            ++passes;
            offsets.push_back(seg.passOffsetMm);
        }
        QCOMPARE(passes, 3);
        QVERIFY(std::abs(offsets[0] - 0.0) < 1e-6);
        QVERIFY(std::abs(offsets[1] - 8.0) < 1e-6);
        QVERIFY(std::abs(offsets[2] - 16.0) < 1e-6);
        QVERIFY(plan.metrics.lineCoverageKnown);
        QVERIFY(plan.metrics.lineCoverage > 0.3 && plan.metrics.lineCoverage <= 1.0 + 1e-9);
        QVERIFY(plan.metrics.targetLengthMm > 0.0);
        QVERIFY(plan.metrics.coveredLengthMm > 0.0);

        // 反向：方向取反。
        ConfirmedTargetBundle reversed = bundle;
        reversed.targets[1].reversed = true;
        const GrindingPathPlan revPlan = planGrindingPath(reversed, cloud, req);
        QVERIFY2(revPlan.ok, qPrintable(revPlan.error));
        for (const auto &seg : revPlan.segments)
            if (seg.targetId == "line-1" && seg.type == PathSegmentType::Contact)
                QVERIFY(seg.directionReversed);

        // 越出所属面：拒绝该批。
        ConfirmedTargetBundle outside = bundle;
        outside.targets[1].passes = 4; // 第三/四道越过 y=40 边界
        const GrindingPathPlan outPlan = planGrindingPath(outside, cloud, req);
        QVERIFY(!outPlan.ok);
        QVERIFY(!outPlan.handoffAllowed);
        QVERIFY(outPlan.segments.empty());
        QVERIFY(hasProblem(outPlan, QStringLiteral("OFFSET_OUTSIDE_FACE")));

        // 自交无法消解：闭合小矩形线多道偏置导致相交/越界。
        BackendPointCloud planeCloud = rectCloud(0, 100, 0, 100, 2.0);
        const GeometryContext pctx = baseContext(planeCloud);
        std::vector<std::array<double, 3>> loopPts;
        const double cx = 50.0, cy = 50.0, r = 12.0;
        for (int i = 0; i < 12; ++i)
        {
            const double a = 2.0 * 3.14159265358979323846 * i / 12.0;
            loopPts.push_back({{cx + r * std::cos(a), cy + r * std::sin(a), 0}});
        }
        GrindingTarget closedLine = makeLine(pctx, "face-1", loopPts, 10.0, 4, 0.0, "line-closed", "manual");
        closedLine.closed = true;
        ConfirmedTargetBundle closedBundle = makeBundle(pctx, {makeFace(planeCloud, pctx), closedLine});
        PathPlanningRequest closedReq = req;
        closedReq.lineOffsetSpacingMm = 12.0; // 第 2 道偏置等于半径，闭合线退化/自交
        closedReq.snapToleranceMm = 5.0;
        const GrindingPathPlan closedPlan = planGrindingPath(closedBundle, planeCloud, closedReq);
        QVERIFY(!closedPlan.ok);
        QVERIFY(hasProblem(closedPlan, QStringLiteral("OFFSET_OUTSIDE_FACE")) ||
                hasProblem(closedPlan, QStringLiteral("OFFSET_SELF_INTERSECTION")));
    }

    void forbiddenZoneChecksFullPath()
    {
        BackendPointCloud cloud = rectCloud(0, 60, 0, 30, 1.0);
        const GeometryContext ctx = baseContext(cloud);
        ConfirmedTargetBundle bundle = makeBundle(ctx, {makeFace(cloud, ctx)});
        PathPlanningRequest req = defaultRequest();
        req.boundaryCellMm = 1.0;
        req.lineResampleStepMm = 5.0;
        req.surfaceToleranceMm = 1.0;
        req.normalNeighborRadiusMm = 2.5;
        // 禁磨区只覆盖中段（33..37），路径端点不落入其中。
        TargetBox box;
        box.min = {{30, 10, -5}};
        box.max = {{33, 20, 5}};
        req.exclusions = {box};
        const GrindingPathPlan plan = planGrindingPath(bundle, cloud, req);
        QVERIFY(plan.ok);
        QVERIFY(!plan.handoffAllowed);
        QVERIFY(hasProblem(plan, QStringLiteral("FORBIDDEN_ZONE")));
        bool hasRange = false;
        for (const auto &seg : plan.segments)
        {
            if (!seg.violationRanges.empty())
            {
                hasRange = true;
                QVERIFY(seg.hasProblem);
                for (const auto &r : seg.violationRanges)
                    QVERIFY(r[0] >= 0 && r[1] >= r[0] && r[1] < int(seg.points.size()));
            }
        }
        QVERIFY(hasRange);
        QString error;
        QVERIFY(!plan.validate(error, true));
        // 工具足迹跨入禁磨区（路径中心在盒外但宽度半径进入）。
        PathPlanningRequest req2 = req;
        TargetBox narrow;
        narrow.min = {{30, 14.5, -5}};
        narrow.max = {{33, 15.5, 5}};
        req2.exclusions = {narrow};
        const GrindingPathPlan plan2 = planGrindingPath(bundle, cloud, req2);
        QVERIFY(plan2.ok);
        QVERIFY(hasProblem(plan2, QStringLiteral("FORBIDDEN_ZONE")));
    }

    void segmentKindsAndTransitionParams()
    {
        BackendPointCloud cloud = rectCloud(0, 80, 0, 30, 1.0);
        const GeometryContext ctx = baseContext(cloud);
        // 两个面目标间隔区（第二个面仅取 x>=40 的点）。
        GrindingTarget left = makeFace(cloud, ctx, QStringLiteral("face-left"));
        GrindingTarget right = makeFace(cloud, ctx, QStringLiteral("face-right"));
        left.pointIndices.clear();
        right.pointIndices.clear();
        const int n = int(cloud.xyz.size() / 3);
        for (int i = 0; i < n; ++i)
        {
            const double x = cloud.xyz[size_t(i) * 3];
            if (x <= 35.0) left.pointIndices.push_back(i);
            else if (x >= 40.0) right.pointIndices.push_back(i);
        }
        ConfirmedTargetBundle bundle = makeBundle(ctx, {left, right});
        PathPlanningRequest req = defaultRequest();
        req.boundaryCellMm = 1.0;
        req.lineResampleStepMm = 5.0;
        req.surfaceToleranceMm = 1.0;
        req.normalNeighborRadiusMm = 2.5;
        req.minNeighbors = 3;
        const GrindingPathPlan plan = planGrindingPath(bundle, cloud, req);
        QVERIFY2(plan.ok, qPrintable(plan.error));
        QVERIFY(countType(plan, PathSegmentType::Approach) >= 1);
        QVERIFY(countType(plan, PathSegmentType::Contact) >= 2);
        QVERIFY(countType(plan, PathSegmentType::Retract) >= 1);
        QVERIFY(countType(plan, PathSegmentType::Transition) >= 1);
        bool hasTargetTransition = false;
        for (const auto &seg : plan.segments)
            if (seg.type == PathSegmentType::Transition && seg.needsObstacleAvoidance)
                hasTargetTransition = true;
        QVERIFY(hasTargetTransition);

        // 缺少有效过渡参数时阻断交接。
        PathPlanningRequest badReq = req;
        badReq.transition.clearanceMm = 0.0;
        const GrindingPathPlan badPlan = planGrindingPath(bundle, cloud, badReq);
        QVERIFY(!badPlan.ok && !badPlan.handoffAllowed);
        QVERIFY(hasProblem(badPlan, QStringLiteral("PATH_TRANSITION_INVALID")));
    }

    void surfaceGapAndNormalJumpDetected()
    {
        BackendPointCloud full = rectCloud(0, 60, 0, 20, 1.0);
        const GeometryContext ctx = baseContext(full);
        // 线目标跨过真实稀疏带（x∈(28,32) 无点）。
        BackendPointCloud gapped;
        const int total = int(full.xyz.size() / 3);
        for (int i = 0; i < total; ++i)
        {
            const float x = full.xyz[size_t(i) * 3];
            if (x > 28.0f && x < 32.0f) continue;
            appendPoint(gapped, x, full.xyz[size_t(i) * 3 + 1], full.xyz[size_t(i) * 3 + 2]);
        }
        const GeometryContext gctx = baseContext(gapped);
        GrindingTarget line = makeLine(gctx, "face-1", {{{0, 10, 0}}, {{60, 10, 0}}}, 10.0, 1, 0.0, "line-gap");
        ConfirmedTargetBundle gapBundle = makeBundle(gctx, {makeFace(gapped, gctx), line});
        PathPlanningRequest req = defaultRequest();
        req.lineResampleStepMm = 2.0;
        req.surfaceToleranceMm = 1.5;
        req.normalNeighborRadiusMm = 2.5;
        req.minNeighbors = 3;
        req.snapToleranceMm = 2.0;
        const GrindingPathPlan gapPlan = planGrindingPath(gapBundle, gapped, req);
        QVERIFY(gapPlan.ok);
        QVERIFY(!gapPlan.handoffAllowed);
        QVERIFY(hasProblem(gapPlan, QStringLiteral("SURFACE_GAP")) || hasProblem(gapPlan, QStringLiteral("SURFACE_SPARSE")));
        QVERIFY(gapPlan.metrics.maxSurfaceDeviationMm > 1.5);
        // 不跨空补线：接触段不包含禁带内的连续跨越点。
        for (const auto &seg : gapPlan.segments)
        {
            if (seg.type != PathSegmentType::Contact || seg.targetId != "line-gap") continue;
            for (const auto &p : seg.points)
                QVERIFY(!(p[0] > 29.5 && p[0] < 30.5 && std::abs(p[1] - 10.0) < 1e-3));
        }
        PathProblem gapProblem;
        for (const auto &p : gapPlan.problems)
            if (p.code == "SURFACE_GAP" || p.code == "SURFACE_SPARSE") { gapProblem = p; break; }
        QVERIFY(gapProblem.position[0] > 25.0 && gapProblem.position[0] < 35.0);

        // 法向突变：线目标法向侧别与真实平面法向偏差超过阈值。
        const GeometryContext fctx = baseContext(full);
        GrindingTarget skewed = makeLine(fctx, "face-1", {{{0, 10, 0}}, {{60, 10, 0}}}, 10.0, 1, 0.0, "line-normal");
        skewed.normalSide = {{0.0, 0.4, 0.916515}}; // 与 +Z 约 23.6°
        ConfirmedTargetBundle normalBundle = makeBundle(fctx, {makeFace(full, fctx), skewed});
        PathPlanningRequest normalReq = defaultRequest();
        normalReq.lineResampleStepMm = 5.0;
        normalReq.surfaceToleranceMm = 1.0;
        normalReq.normalNeighborRadiusMm = 2.5;
        normalReq.minNeighbors = 3;
        normalReq.maxNormalAngleDeg = 10.0;
        normalReq.snapToleranceMm = 2.0;
        const GrindingPathPlan normalPlan = planGrindingPath(normalBundle, full, normalReq);
        QVERIFY(normalPlan.ok);
        QVERIFY(!normalPlan.handoffAllowed);
        QVERIFY(hasProblem(normalPlan, QStringLiteral("NORMAL_DISCONTINUITY")));
    }

    void curvedSurfacePathFollowsSupport()
    {
        BackendPointCloud cloud;
        cloud.width = 31;
        cloud.height = 21;
        for (int iy = 0; iy < 21; ++iy)
            for (int ix = 0; ix < 31; ++ix)
            {
                const double x = ix * 2.0, y = iy * 2.0;
                const double z = 0.002 * x * x + 0.001 * y * y;
                appendPoint(cloud, x, y, z);
            }
        const GeometryContext ctx = baseContext(cloud);
        ConfirmedTargetBundle bundle = makeBundle(ctx, {makeFace(cloud, ctx)});
        PathPlanningRequest req = defaultRequest();
        req.boundaryCellMm = 2.0;
        req.lineResampleStepMm = 4.0;
        req.surfaceToleranceMm = 2.5;
        req.normalNeighborRadiusMm = 4.0;
        req.minNeighbors = 4;
        req.maxNormalAngleDeg = 45.0;
        const GrindingPathPlan plan = planGrindingPath(bundle, cloud, req);
        QVERIFY2(plan.ok, qPrintable(plan.error));
        QVERIFY2(plan.handoffAllowed, qPrintable(plan.problems.empty() ? plan.summary : plan.problems.front().message));
        QVERIFY(plan.metrics.maxSurfaceDeviationMm <= req.surfaceToleranceMm + 1e-6);
        bool variedNormals = false;
        for (const auto &seg : plan.segments)
        {
            if (seg.type != PathSegmentType::Contact || seg.normals.empty()) continue;
            const auto &n = seg.normals.front();
            if (std::abs(n[0]) > 1e-3 || std::abs(n[1]) > 1e-3) variedNormals = true;
        }
        QVERIFY(variedNormals);
    }

    void saveLoadAndTamperRejection()
    {
        BackendPointCloud cloud = rectCloud(0, 30, 0, 20, 1.0);
        const GeometryContext ctx = baseContext(cloud);
        ConfirmedTargetBundle bundle = makeBundle(ctx, {makeFace(cloud, ctx)});
        PathPlanningRequest req = defaultRequest();
        req.boundaryCellMm = 1.0;
        req.lineResampleStepMm = 5.0;
        req.surfaceToleranceMm = 1.0;
        req.normalNeighborRadiusMm = 2.5;
        req.minNeighbors = 3;
        const GrindingPathPlan plan = planGrindingPath(bundle, cloud, req);
        QVERIFY2(plan.ok && plan.handoffAllowed, qPrintable(plan.error));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("path.json"));
        QString error;
        QVERIFY2(saveGrindingPathFile(path, plan, error), qPrintable(error));

        GrindingPathPlan loaded;
        QVERIFY2(loadGrindingPathFile(path, loaded, error), qPrintable(error));
        QCOMPARE(loaded.batchDigest, plan.batchDigest);
        QCOMPARE(loaded.segments.size(), plan.segments.size());
        QCOMPARE(loaded.toVariant().value("metrics").toMap(), plan.toVariant().value("metrics").toMap());
        QVERIFY2(loaded.validate(error, true), qPrintable(error));

        // 摘要不匹配/损坏/超限/非有限字段拒绝，且不覆盖已有输出。
        GrindingPathPlan keep = loaded;
        keep.summary = QStringLiteral("keep");
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        obj.insert(QStringLiteral("batchDigest"), QStringLiteral("tampered"));
        const QString tamperedPath = dir.filePath(QStringLiteral("tampered.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(obj).toJson());
        file.close();
        QVERIFY(!loadGrindingPathFile(tamperedPath, keep, error));
        QCOMPARE(keep.summary, QStringLiteral("keep"));

        const QString corruptPath = dir.filePath(QStringLiteral("corrupt.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{not json");
        file.close();
        QVERIFY(!loadGrindingPathFile(corruptPath, keep, error));

        const QString oversizedPath = dir.filePath(QStringLiteral("oversized.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(1024, 'x'));
        file.close();
        QVERIFY(!loadGrindingPathFile(oversizedPath, keep, error, 128));

        // 非有限值无法经 JSON 表示，直接契约校验拒绝。
        GrindingPathPlan nonFinite = plan;
        nonFinite.segments[0].points[0][0] = std::numeric_limits<double>::quiet_NaN();
        QVERIFY(!nonFinite.validate(error, false));
        QVariantMap map = plan.toVariant();
        QVariantList segs = map.value("segments").toList();
        QVariantMap seg0 = segs[0].toMap();
        QVariantList pts = seg0.value("points").toList();
        QVariantList p0 = pts[0].toList();
        p0[0] = std::numeric_limits<double>::infinity();
        pts[0] = p0;
        seg0.insert("points", pts);
        segs[0] = seg0;
        map.insert("segments", segs);
        GrindingPathPlan parsed;
        QVERIFY(!GrindingPathPlan::fromVariant(map, parsed, error));
    }

    void orderOptimizationRespectsLocks()
    {
        BackendPointCloud cloud;
        // 四个面目标中心：A(0,0), B(100,0), C(10,0), D(20,0)，以小云块表示。
        auto block = [&](double cx, const QString &id) {
            GrindingTarget t;
            t.id = id; t.name = id;
            t.kind = GrindingTargetKind::Face;
            t.state = GrindingTargetState::Confirmed;
            t.selectionMode = "rect"; t.source = "manual";
            t.quality.checked = true; t.quality.passed = true;
            t.quality.ruleId = "r"; t.quality.ruleType = "surface_geometry";
            const int start = int(cloud.xyz.size() / 3);
            for (double y = 0; y <= 1; y += 1)
                for (double x = 0; x <= 1; x += 1)
                    appendPoint(cloud, cx + x, y, 0);
            t.pointIndices = {start, start + 1, start + 2, start + 3};
            return t;
        };
        GrindingTarget a = block(0, "A"), b = block(100, "B"), c = block(10, "C"), d = block(20, "D");
        const GeometryContext ctx = baseContext(cloud);
        a.context = b.context = c.context = d.context = ctx;
        b.orderLocked = true; // 锁定 B：只约束锁定目标之间的相对顺序；这里单个 B 锁定不限制其在序列位置？
        // 为体现锁定约束，新增第二个锁定目标 D 并保持 B 在 D 之前；顺序 A,B,C,D -> 建议 A,C,B,D 或 A,C,D,B。
        d.orderLocked = true;
        ConfirmedTargetBundle bundle = makeBundle(ctx, {a, b, c, d});
        const PathOrderSuggestion suggestion = optimizeTargetOrder(bundle, &cloud);
        QVERIFY2(suggestion.ok, qPrintable(suggestion.error));
        QCOMPARE(suggestion.originalOrder, (QStringList{"A", "B", "C", "D"}));
        QVERIFY(suggestion.suggestedTransitionMm <= suggestion.originalTransitionMm + 1e-9);
        QVERIFY(suggestion.savingMm > 1.0);
        QVERIFY(suggestion.changed);
        const int bPos = suggestion.suggestedOrder.indexOf("B");
        const int dPos = suggestion.suggestedOrder.indexOf("D");
        QVERIFY(bPos >= 0 && dPos >= 0 && bPos < dPos);
        QVERIFY(suggestion.suggestedOrder != suggestion.originalOrder);
    }

    void offlineValidationSetAndCancelBudget()
    {
        // 平面 + 孔洞 + 曲面稀疏带 + 禁区 + 手动线 + 两种自动线候选（合模/毛刺）齐备。
        BackendPointCloud cloud = rectCloud(0, 60, 0, 40, 1.0);
        const GeometryContext ctx = baseContext(cloud);
        GrindingTarget face = makeFace(cloud, ctx, "face-main");
        face.pointIndices.clear();
        const int total = int(cloud.xyz.size() / 3);
        for (int i = 0; i < total; ++i)
        {
            const double x = cloud.xyz[size_t(i) * 3], y = cloud.xyz[size_t(i) * 3 + 1];
            if (x > 28 && x < 32 && y > 15 && y < 25) continue; // 内孔
            face.pointIndices.push_back(i);
        }
        GrindingTarget manual = makeLine(ctx, "face-main", {{{5, 5, 0}}, {{25, 5, 0}}}, 8.0, 1, 0.0, "line-manual");
        GrindingTarget autoParting = makeLine(ctx, "face-main", {{{5, 35, 0}}, {{25, 35, 0}}}, 8.0, 1, 0.0, "line-auto-parting", "auto");
        GrindingTarget autoBurr = makeLine(ctx, "face-main", {{{35, 35, 0}}, {{55, 35, 0}}}, 8.0, 1, 0.0, "line-auto-burr", "auto");
        autoBurr.candidateId = "cand-burr";
        ConfirmedTargetBundle bundle = makeBundle(ctx, {face, manual, autoParting, autoBurr});
        PathPlanningRequest req = defaultRequest();
        req.boundaryCellMm = 1.0;
        req.lineResampleStepMm = 5.0;
        req.surfaceToleranceMm = 1.0;
        req.normalNeighborRadiusMm = 2.5;
        req.minNeighbors = 3;
        req.snapToleranceMm = 2.0;
        TargetBox forbidden;
        forbidden.min = {{50, 5, -5}};
        forbidden.max = {{52, 15, 5}};
        req.exclusions = {forbidden};

        const GrindingPathPlan p1 = planGrindingPath(bundle, cloud, req);
        const GrindingPathPlan p2 = planGrindingPath(bundle, cloud, req);
        QVERIFY2(p1.ok, qPrintable(p1.error));
        QCOMPARE(p1.batchDigest, p2.batchDigest);
        QCOMPARE(p1.segments.size(), p2.segments.size());
        QCOMPARE(p1.metrics.totalPoints, p2.metrics.totalPoints);
        QVERIFY(std::abs(p1.metrics.contactLengthMm - p2.metrics.contactLengthMm) < 1e-6);
        QVERIFY(std::abs(p1.metrics.coverage - p2.metrics.coverage) < 1e-9);
        for (size_t i = 0; i < p1.segments.size(); ++i)
        {
            QCOMPARE(p1.segments[i].points.size(), p2.segments[i].points.size());
            if (!p1.segments[i].points.empty())
                QCOMPARE(p1.segments[i].points.front(), p2.segments[i].points.front());
        }

        // 取消：不返回部分批次。
        auto cancel = std::make_shared<std::atomic_bool>(true);
        const GrindingPathPlan cancelled = planGrindingPath(bundle, cloud, req, 1, cancel);
        QVERIFY(!cancelled.ok && !cancelled.handoffAllowed);
        QCOMPARE(cancelled.status, QStringLiteral("CANCELLED"));
        QVERIFY(cancelled.segments.empty());

        // 预算耗尽：不返回部分批次。
        PathPlanningRequest tight = req;
        tight.maxChecks = 5000;
        const GrindingPathPlan budget = planGrindingPath(bundle, cloud, tight);
        QVERIFY(!budget.ok && !budget.handoffAllowed);
        QVERIFY(budget.status == QStringLiteral("BUDGET_EXCEEDED") || hasProblem(budget, QStringLiteral("BUDGET_EXCEEDED")));
        QVERIFY(budget.segments.empty());
    }

    void controllerIntegrationWillBeInWorkflow() {}
};

QTEST_MAIN(TestGrindingPath)
#include "tst_grinding_path.moc"
