#ifndef PLANNING_CONTROLLER_H
#define PLANNING_CONTROLLER_H

/**
 * @file planning_controller.h
 * @brief 规划控制器 — 打磨路径生成、工艺参数配置
 */
#include <QObject>
#include <QString>
#include <QPointer>
#include <QVariantMap>
#include <QFutureWatcher>
#include <QHash>
#include <QPointF>
#include <array>
#include <memory>
#include <vector>
#include "sanding_ui/grinding_target.h"
#include "sanding_ui/grinding_path_planner.h"
#include "sanding_ui/grinding_tool_poses.h"
#include "sanding_ui/kr210_kinematics.h"

namespace sanding_ui {
class PerceptionController;
class CameraController;
struct PointCloudPlanningInput;
/**
 * @brief 工艺规划控制器类
 *
 * 负责打磨工艺参数配置和轨迹生成，包括：
 * - 路径类型选择（平行栅格、等距轮廓、曲面随形等）
 * - 磨头参数、力控参数、速度参数配置
 * - 轨迹生成和清除
 * - 轨迹指标计算（点数、长度、预计时间）
 */
class PlanningController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool offlinePreviewBusy READ offlinePreviewBusy NOTIFY offlinePreviewChanged)
    Q_PROPERTY(QString offlinePreviewStatus READ offlinePreviewStatus NOTIFY offlinePreviewChanged)
    Q_PROPERTY(QVariantMap offlinePreviewResult READ offlinePreviewResult NOTIFY offlinePreviewChanged)

    Q_PROPERTY(QString pathType      READ pathType     WRITE setPathType     NOTIFY pathTypeChanged)
    Q_PROPERTY(double  toolDiameter  READ toolDiameter WRITE setToolDiameter NOTIFY toolDiameterChanged)
    Q_PROPERTY(double  overlapRatio  READ overlapRatio WRITE setOverlapRatio NOTIFY overlapRatioChanged)
    Q_PROPERTY(double  pathSpacing   READ pathSpacing  WRITE setPathSpacing  NOTIFY pathSpacingChanged)
    Q_PROPERTY(double  targetForce   READ targetForce  WRITE setTargetForce  NOTIFY targetForceChanged)
    Q_PROPERTY(double  maxForce      READ maxForce     WRITE setMaxForce     NOTIFY maxForceChanged)
    Q_PROPERTY(double  sandingSpeed  READ sandingSpeed WRITE setSandingSpeed NOTIFY sandingSpeedChanged)
    Q_PROPERTY(double  spindleSpeed  READ spindleSpeed WRITE setSpindleSpeed NOTIFY spindleSpeedChanged)
    Q_PROPERTY(double  toolTiltAngle READ toolTiltAngle WRITE setToolTiltAngle NOTIFY toolTiltAngleChanged)
    Q_PROPERTY(double  normalOffset  READ normalOffset WRITE setNormalOffset NOTIFY normalOffsetChanged)
    Q_PROPERTY(int     trajectoryPoints READ trajectoryPoints NOTIFY trajectoryPointsChanged)
    Q_PROPERTY(double  estimatedTimeSec READ estimatedTimeSec NOTIFY estimatedTimeSecChanged)
    Q_PROPERTY(double  pathLengthM      READ pathLengthM      NOTIFY pathLengthMChanged)

    Q_PROPERTY(bool planningInputValid READ planningInputValid NOTIFY planningInputChanged)
    Q_PROPERTY(QString selectionTool READ selectionTool NOTIFY selectionChanged)
    Q_PROPERTY(bool selectionActive READ selectionActive NOTIFY selectionChanged)
    Q_PROPERTY(QString selectionHint READ selectionHint NOTIFY selectionChanged)
    Q_PROPERTY(int selectionPointCount READ selectionPointCount NOTIFY selectionChanged)
    Q_PROPERTY(int facePointCount READ facePointCount NOTIFY selectionChanged)
    Q_PROPERTY(int faceComponentCount READ faceComponentCount NOTIFY selectionChanged)
    Q_PROPERTY(QString faceComponentSummary READ faceComponentSummary NOTIFY selectionChanged)
    Q_PROPERTY(int polygonPointCount READ polygonPointCount NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList polygonPoints READ polygonPoints NOTIFY selectionChanged)
    Q_PROPERTY(QString selectionCombineMode READ selectionCombineMode NOTIFY selectionChanged)
    Q_PROPERTY(int exclusionCount READ exclusionCount NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap selectionBounds READ selectionBounds NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList targets READ targets NOTIFY targetsChanged)
    Q_PROPERTY(int targetCount READ targetCount NOTIFY targetsChanged)
    Q_PROPERTY(QString selectedTargetId READ selectedTargetId NOTIFY targetsChanged)
    Q_PROPERTY(QVariantMap selectedTarget READ selectedTarget NOTIFY targetsChanged)
    Q_PROPERTY(bool canUndoTargets READ canUndoTargets NOTIFY targetsChanged)
    Q_PROPERTY(bool canRedoTargets READ canRedoTargets NOTIFY targetsChanged)
    Q_PROPERTY(QVariantList linePoints READ linePoints NOTIFY selectionChanged)
    Q_PROPERTY(int selectedLinePoint READ selectedLinePoint NOTIFY selectionChanged)
    Q_PROPERTY(bool lineClosed READ lineClosed NOTIFY selectionChanged)
    Q_PROPERTY(bool lineFitValid READ lineFitValid NOTIFY selectionChanged)
    Q_PROPERTY(bool lineFitBusy READ lineFitBusy NOTIFY selectionChanged)
    Q_PROPERTY(QString lineFitMessage READ lineFitMessage NOTIFY selectionChanged)
    Q_PROPERTY(bool lineBandBusy READ lineBandBusy NOTIFY targetsChanged)
    Q_PROPERTY(double lineWidthMinMm READ lineWidthMinMm NOTIFY targetsChanged)
    Q_PROPERTY(double lineWidthMaxMm READ lineWidthMaxMm NOTIFY targetsChanged)
    Q_PROPERTY(bool lineWidthRequired READ lineWidthRequired NOTIFY targetsChanged)
    Q_PROPERTY(bool targetsConfirmed READ targetsConfirmed NOTIFY targetsChanged)
    Q_PROPERTY(QVariantMap confirmedTargetBundle READ confirmedTargetBundle NOTIFY targetsChanged)
    Q_PROPERTY(bool targetsCanConfirm READ targetsCanConfirm NOTIFY targetsChanged)
    Q_PROPERTY(QString targetsIssueSummary READ targetsIssueSummary NOTIFY targetsChanged)
    Q_PROPERTY(QVariantList featureCandidates READ featureCandidates NOTIFY featureRecognitionChanged)
    Q_PROPERTY(bool featureBusy READ featureBusy NOTIFY featureRecognitionChanged)
    Q_PROPERTY(QString featureMessage READ featureMessage NOTIFY featureRecognitionChanged)
    Q_PROPERTY(QString featureType READ featureType WRITE setFeatureType NOTIFY featureRecognitionChanged)
    Q_PROPERTY(bool featureCanRecognize READ featureCanRecognize NOTIFY featureRecognitionChanged)
    Q_PROPERTY(QVariantMap featureSearchRange READ featureSearchRange NOTIFY featureRecognitionChanged)
    Q_PROPERTY(bool roiSelectionAvailable READ roiSelectionAvailable NOTIFY selectionAvailabilityChanged)
    Q_PROPERTY(bool faceSelectionAvailable READ faceSelectionAvailable NOTIFY selectionAvailabilityChanged)
    Q_PROPERTY(bool lineSelectionAvailable READ lineSelectionAvailable NOTIFY selectionAvailabilityChanged)
    // ── V1.16 离线打磨工艺路径生成/预览/保存/顺序优化 ──
    Q_PROPERTY(QVariantMap pathPlan READ pathPlan NOTIFY pathPlanChanged)
    Q_PROPERTY(bool pathPlanBusy READ pathPlanBusy NOTIFY pathPlanChanged)
    Q_PROPERTY(bool pathPlanAvailable READ pathPlanAvailable NOTIFY pathPlanChanged)
    Q_PROPERTY(QString pathPlanStatus READ pathPlanStatus NOTIFY pathPlanChanged)
    Q_PROPERTY(QString pathPlanMode READ pathPlanMode NOTIFY pathPlanChanged)
    Q_PROPERTY(QVariantList pathPlanIssues READ pathPlanIssues NOTIFY pathPlanChanged)
    Q_PROPERTY(QVariantMap pathPlanMetrics READ pathPlanMetrics NOTIFY pathPlanChanged)
    Q_PROPERTY(bool pathPlanHandoffAllowed READ pathPlanHandoffAllowed NOTIFY pathPlanChanged)
    Q_PROPERTY(bool pathTimeKnown READ pathTimeKnown NOTIFY pathPlanChanged)
    Q_PROPERTY(double pathEffectiveWidthMm READ pathEffectiveWidthMm WRITE setPathEffectiveWidthMm NOTIFY pathPlanChanged)
    Q_PROPERTY(double pathEdgeMarginMm READ pathEdgeMarginMm WRITE setPathEdgeMarginMm NOTIFY pathPlanChanged)
    Q_PROPERTY(int pathPasses READ pathPasses WRITE setPathPasses NOTIFY pathPlanChanged)
    Q_PROPERTY(QVariantMap targetOrderSuggestion READ targetOrderSuggestion NOTIFY pathPlanChanged)
    // ── V1.17 工件定位与工具姿态（基座系 TCP/法兰离线序列）──
    Q_PROPERTY(QVariantMap toolPosePlan READ toolPosePlan NOTIFY toolPoseChanged)
    Q_PROPERTY(bool toolPoseBusy READ toolPoseBusy NOTIFY toolPoseChanged)
    Q_PROPERTY(bool toolPoseAvailable READ toolPoseAvailable NOTIFY toolPoseChanged)
    Q_PROPERTY(QString toolPoseStatus READ toolPoseStatus NOTIFY toolPoseChanged)
    Q_PROPERTY(QVariantList toolPoseIssues READ toolPoseIssues NOTIFY toolPoseChanged)
    Q_PROPERTY(QVariantMap toolPoseMetrics READ toolPoseMetrics NOTIFY toolPoseChanged)
    Q_PROPERTY(bool toolPoseHandoffAllowed READ toolPoseHandoffAllowed NOTIFY toolPoseChanged)
    Q_PROPERTY(bool workpiecePoseValid READ workpiecePoseValid NOTIFY toolPoseChanged)
    Q_PROPERTY(QString workpiecePoseReason READ workpiecePoseReason NOTIFY toolPoseChanged)
    // ── V1.18 KR210 连续运动学（未定时六轴路径，无避障/下发）──
    Q_PROPERTY(QVariantMap jointPathPlan READ jointPathPlan NOTIFY jointPathChanged)
    Q_PROPERTY(bool jointPathBusy READ jointPathBusy NOTIFY jointPathChanged)
    Q_PROPERTY(bool jointPathAvailable READ jointPathAvailable NOTIFY jointPathChanged)
    Q_PROPERTY(QString jointPathStatus READ jointPathStatus NOTIFY jointPathChanged)
    Q_PROPERTY(QVariantList jointPathIssues READ jointPathIssues NOTIFY jointPathChanged)
    Q_PROPERTY(QVariantMap jointPathMetrics READ jointPathMetrics NOTIFY jointPathChanged)
    Q_PROPERTY(bool jointPathHandoffAllowed READ jointPathHandoffAllowed NOTIFY jointPathChanged)
    Q_PROPERTY(bool jointPathStartConfigured READ jointPathStartConfigured NOTIFY jointPathChanged)
    Q_PROPERTY(bool kinematicProfileLoaded READ kinematicProfileLoaded NOTIFY jointPathChanged)
public:
    void setPerceptionController(PerceptionController *perception);
    void setCameraController(CameraController *camera);
    bool planningInputValid() const;
    bool acceptPlanningInput();
    QString selectionTool() const;
    bool selectionActive() const { return m_tool != SelectionTool::Browse; }
    QString selectionHint() const { return m_hint; }
    int selectionPointCount() const { return int(m_linePoints.size()); }
    int facePointCount() const { return m_facePointCount; }
    int faceComponentCount() const { return int(m_faceComponents.size()); }
    QString faceComponentSummary() const { return m_faceComponentSummary; }
    int polygonPointCount() const { return int(m_polygonPoints.size()); }
    QVariantList polygonPoints() const;
    QString selectionCombineMode() const { return m_combineMode; }
    int exclusionCount() const { return int(m_exclusionBoxes.size()); }
    QVariantMap selectionBounds() const;
    QVariantList targets() const;
    int targetCount() const { return int(m_targets.size()); }
    QString selectedTargetId() const { return m_selectedTargetId; }
    QVariantMap selectedTarget() const;
    bool canUndoTargets() const { return !m_undo.empty(); }
    bool canRedoTargets() const { return !m_redo.empty(); }
    QVariantList linePoints() const;
    int selectedLinePoint() const { return m_selectedLinePoint; }
    bool lineClosed() const { return m_lineClosed; }
    bool lineFitValid() const { return m_lineFit && m_lineFit->ok; }
    bool lineFitBusy() const { return m_lineFitBusy; }
    QString lineFitMessage() const { return m_lineFitMessage; }
    bool lineBandBusy() const { return m_bandBusy; }
    double lineWidthMinMm() const { return m_lineWidthMinMm; }
    double lineWidthMaxMm() const { return m_lineWidthMaxMm; }
    bool lineWidthRequired() const { return m_lineWidthRequired; }
    bool targetsConfirmed() const { return m_confirmedBundle != nullptr; }
    QVariantMap confirmedTargetBundle() const;
    bool targetsCanConfirm() const;
    QString targetsIssueSummary() const;
    std::shared_ptr<const ConfirmedTargetBundle> confirmedBundle() const { return m_confirmedBundle; }
    QVariantList featureCandidates() const;
    bool featureBusy() const { return m_featureBusy; }
    QString featureMessage() const { return m_featureMessage; }
    QString featureType() const { return m_featureRequest.featureType; }
    void setFeatureType(const QString &type);
    bool featureCanRecognize() const;
    QVariantMap featureSearchRange() const;
    /** @brief 规划接收端复核：当前已确认批次是否仍对应当前数据与规则。 */
    bool acceptedBundleValid(QString &reason) const;
    bool roiSelectionAvailable() const;
    bool faceSelectionAvailable() const;
    bool lineSelectionAvailable() const;
    Q_INVOKABLE bool beginSelectionTool(const QString &tool);
    Q_INVOKABLE void cancelSelectionTool();
    Q_INVOKABLE bool finishSelectionTool();
    Q_INVOKABLE bool addLinePoint(double u, double v, quint64 frameId);
    Q_INVOKABLE void undoLastLinePoint();
    Q_INVOKABLE void selectLinePoint(int index);
    Q_INVOKABLE bool insertLinePoint(int afterIndex, double u, double v, quint64 frameId);
    Q_INVOKABLE bool moveLinePoint(int index, double u, double v, quint64 frameId);
    Q_INVOKABLE bool removeLinePoint(int index);
    Q_INVOKABLE bool reverseLine();
    Q_INVOKABLE bool setLineClosed(bool closed);
    Q_INVOKABLE bool submitRectangleSelection(double u1, double v1, double u2, double v2, quint64 frameId);
    Q_INVOKABLE bool addPolygonPoint(double u, double v);
    Q_INVOKABLE void undoLastPolygonPoint();
    Q_INVOKABLE bool finishPolygonSelection(quint64 frameId);
    Q_INVOKABLE bool setSelectionCombineMode(const QString &mode);
    Q_INVOKABLE bool expandFromSeed(double u, double v, quint64 frameId);
    Q_INVOKABLE void clearExclusions();
    Q_INVOKABLE bool commitFaceDraftAsTargets();
    Q_INVOKABLE bool commitLineDraftAsTarget();
    /** @brief 设置线目标工艺线宽（mm）；改变后旧带宽校验失效。 */
    Q_INVOKABLE bool setTargetLineWidth(const QString &id, double widthMm);
    /** @brief 设置线目标法向偏置（mm）。 */
    Q_INVOKABLE bool setTargetLineOffset(const QString &id, double offsetMm);
    /** @brief 设置线目标打磨道数。 */
    Q_INVOKABLE bool setTargetLinePasses(const QString &id, int passes);
    /** @brief 绑定所属面目标；空字符串表示解除绑定。 */
    Q_INVOKABLE bool setTargetBelongsToFace(const QString &id, const QString &faceId);
    /** @brief 设置法向侧别；非零向量按归一化保存。 */
    Q_INVOKABLE bool setTargetNormalSide(const QString &id, double x, double y, double z);
    /** @brief 设置线方向是否与采样顺序相反。 */
    Q_INVOKABLE bool setTargetDirectionReversed(const QString &id, bool reversed);
    /** @brief 异步校验线宽沿表面的带宽支持；结果写入目标并更新状态。 */
    Q_INVOKABLE bool validateTargetLineBand(const QString &id);
    /** @brief 在当前显式质量规则下重新评估全部目标局部质量；不自动放宽或切换规则。 */
    Q_INVOKABLE bool validateTargets();
    /** @brief 确认非空且全部启用目标有效的离线目标批次；任何编辑或数据变化使其失效。 */
    Q_INVOKABLE bool confirmTargets();
    /** @brief 显式撤销目标批次确认（编辑、规则/数据变化也会撤销）。 */
    Q_INVOKABLE void invalidateTargetConfirmation(const QString &reason = QString());
    /** @brief 将当前目标保存为有界版本化 JSON 文件（不含确认/运动许可）。 */
    Q_INVOKABLE bool saveTargetFile(const QString &fileUrl);
    /** @brief 从目标文件恢复目标（校验后才替换；不恢复确认，不匹配数据只读保留）。 */
    Q_INVOKABLE bool loadTargetFile(const QString &fileUrl);
    // ── P2 自动合模线/毛刺线候选：独立搜索范围、审核与手动衔接 ──
    /** @brief 设置来源坐标搜索范围（mm）；仅约束识别，不改写预处理 ROI。 */
    Q_INVOKABLE bool setFeatureSearchRange(double minX, double minY, double minZ,
                                           double maxX, double maxY, double maxZ);
    /** @brief 复用选面目标的支持点集合作搜索范围（非空时优先于 AABB）。 */
    Q_INVOKABLE bool setFeatureSearchFromFace(const QString &faceId);
    Q_INVOKABLE void clearFeatureSearchRange();
    Q_INVOKABLE bool startFeatureRecognition();
    Q_INVOKABLE void cancelFeatureRecognition();
    Q_INVOKABLE void clearFeatureCandidates();
    /** @brief 接受候选取代为线草稿并自动开始整段贴面校验；可继续手动编辑。 */
    Q_INVOKABLE bool acceptFeatureCandidate(const QString &candidateId);
    Q_INVOKABLE bool excludeFeatureCandidate(const QString &candidateId);
    /** @brief 截取候选控制点区间 [fromIndex, toIndex] 并重算几何统计。 */
    Q_INVOKABLE bool trimFeatureCandidate(const QString &candidateId, int fromIndex, int toIndex);
    Q_INVOKABLE void selectTarget(const QString &id);
    Q_INVOKABLE bool renameTarget(const QString &id, const QString &name);
    Q_INVOKABLE bool setTargetEnabled(const QString &id, bool enabled);
    Q_INVOKABLE bool moveTarget(const QString &id, int delta);
    Q_INVOKABLE bool duplicateTarget(const QString &id);
    Q_INVOKABLE bool removeTarget(const QString &id);
    Q_INVOKABLE void undoTargets();
    Q_INVOKABLE void redoTargets();
    Q_INVOKABLE void clearTargets();
    // ── V1.16 路径结果/预览/保存恢复/顺序优化 ──
    QVariantMap pathPlan() const;
    bool pathPlanBusy() const { return m_pathPlanBusy; }
    bool pathPlanAvailable() const { return m_hasPathPlan; }
    QString pathPlanStatus() const { return m_pathPlanStatus; }
    QString pathPlanMode() const { return m_pathPlanMode; }
    QVariantList pathPlanIssues() const;
    QVariantMap pathPlanMetrics() const;
    bool pathPlanHandoffAllowed() const { return m_hasPathPlan && m_pathPlan.handoffAllowed; }
    bool pathTimeKnown() const;
    double pathEffectiveWidthMm() const { return m_pathTool.effectiveWidthMm; }
    double pathEdgeMarginMm() const { return m_pathTool.edgeMarginMm; }
    int pathPasses() const { return m_pathTool.passes; }
    void setPathEffectiveWidthMm(double widthMm);
    void setPathEdgeMarginMm(double marginMm);
    void setPathPasses(int passes);
    QVariantMap targetOrderSuggestion() const { return m_targetOrderSuggestion; }
    Q_INVOKABLE void cancelPathPlanning();
    Q_INVOKABLE bool savePathPlanFile(const QString &fileUrl);
    Q_INVOKABLE bool loadPathPlanFile(const QString &fileUrl);
    Q_INVOKABLE bool optimizeTargetOrder();
    Q_INVOKABLE bool applyTargetOrderSuggestion();
    Q_INVOKABLE bool setTargetOrderLocked(const QString &id, bool locked);
    Q_INVOKABLE bool setPathScanDirection(double x, double y, double z);
    Q_INVOKABLE void clearPathScanDirection();
    Q_INVOKABLE bool setPathStartPoint(double x, double y, double z);
    Q_INVOKABLE void clearPathStartPoint();
    // V1.17 工具位姿/工件移动监测接口
    QVariantMap toolPosePlan() const;
    bool toolPoseBusy() const { return m_toolPoseBusy; }
    bool toolPoseAvailable() const { return m_hasToolPosePlan; }
    QString toolPoseStatus() const { return m_toolPoseStatus; }
    QVariantList toolPoseIssues() const;
    QVariantMap toolPoseMetrics() const;
    bool toolPoseHandoffAllowed() const { return m_hasToolPosePlan && m_toolPosePlan.handoffAllowed; }
    bool workpiecePoseValid() const { return m_workpieceMonitor.hasValidPose; }
    QString workpiecePoseReason() const { return m_workpieceMonitor.invalidReason; }
    Q_INVOKABLE bool generateToolPoses();
    Q_INVOKABLE void cancelToolPosePlanning();
    Q_INVOKABLE void invalidateToolPoses(const QString &reason = QString());
    Q_INVOKABLE bool setWorkpiecePose(double x, double y, double z, double a, double b, double c,
                                      double residualMm, const QString &baseVersion);
    Q_INVOKABLE bool setToolPoseTcpToFlange(double x, double y, double z, double a, double b, double c);
    /** @brief 配置工具位姿阈值/控制柜角约定（经字段校验；变更使旧工具位姿失效）。 */
    Q_INVOKABLE bool setToolPoseLimits(double maxContactErrorMm, double maxPoseJumpDeg,
                                       double maxRoundTripErrorDeg, const QString &angularConvention);
    // V1.18 连续运动学接口
    QVariantMap jointPathPlan() const;
    bool jointPathBusy() const { return m_jointPathBusy; }
    bool jointPathAvailable() const { return m_hasJointPathPlan; }
    QString jointPathStatus() const { return m_jointPathStatus; }
    QVariantList jointPathIssues() const;
    QVariantMap jointPathMetrics() const;
    bool jointPathHandoffAllowed() const { return m_hasJointPathPlan && m_jointPathPlan.handoffAllowed; }
    bool jointPathStartConfigured() const { return m_hasJointStart; }
    bool kinematicProfileLoaded() const { return m_kinematicProfileValid; }
    Q_INVOKABLE bool setKinematicProfile(const QVariantMap &profileMap);
    Q_INVOKABLE bool loadKinematicProfileFile(const QString &fileUrl);
    Q_INVOKABLE bool setJointStartConfiguration(double j0, double j1, double j2, double j3,
                                                double j4, double j5);
    Q_INVOKABLE bool generateJointPath();
    Q_INVOKABLE bool runOfflinePreview(const QString &fileUrl);
    Q_INVOKABLE void cancelOfflinePreview();
    Q_INVOKABLE void invalidateOfflinePreview();
    bool offlinePreviewBusy() const { return bool(m_previewCancel); }
    QString offlinePreviewStatus() const { return m_previewStatus; }
    QVariantMap offlinePreviewResult() const { return m_previewResult; }
    Q_INVOKABLE void cancelJointPathPlanning();
    Q_INVOKABLE void invalidateJointPath(const QString &reason = QString());
    Q_INVOKABLE QVariantMap checkJointPathHandoff();
    explicit PlanningController(QObject *parent = nullptr);

/** @brief 获取路径类型 */
    QString pathType() const;
/** @brief 获取磨头直径 */
    double toolDiameter() const;
/** @brief 获取重叠率 */
    double overlapRatio() const;
/** @brief 获取路径间距 */
    double pathSpacing() const;
/** @brief 获取目标力 */
    double targetForce() const;
/** @brief 获取最大力 */
    double maxForce() const;
/** @brief 获取打磨速度 */
    double sandingSpeed() const;
/** @brief 获取主轴转速 */
    double spindleSpeed() const;
/** @brief 获取工具倾角 */
    double toolTiltAngle() const;
/** @brief 获取法向偏置 */
    double normalOffset() const;
/** @brief 获取轨迹点数 */
    int trajectoryPoints() const;
/** @brief 获取预计时间 */
    double estimatedTimeSec() const;
/** @brief 获取路径长度 */
    double pathLengthM() const;

/** @brief 设置路径类型 */
    void setPathType(const QString &t);
/** @brief 设置磨头直径 */
    void setToolDiameter(double d);
/** @brief 设置重叠率 */
    void setOverlapRatio(double r);
/** @brief 设置路径间距 */
    void setPathSpacing(double s);
/** @brief 设置目标力 */
    void setTargetForce(double f);
/** @brief 设置最大力 */
    void setMaxForce(double f);
/** @brief 设置打磨速度 */
    void setSandingSpeed(double v);
/** @brief 设置主轴转速 */
    void setSpindleSpeed(double rpm);
/** @brief 设置工具倾角 */
    void setToolTiltAngle(double a);
/** @brief 设置法向偏置 */
    void setNormalOffset(double o);
    /** @brief 从 device.yaml 的 sanding / force_sensor / spindle 段加载工艺参数 */
    void loadConfiguration(const QString &path = QString());

public slots:
/** @brief 生成打磨轨迹 */
    void generateTrajectory();
/** @brief 显式生成独立演示轨迹（不参与正式规划交接） */
    void generateDemoTrajectory();
/** @brief 清除轨迹 */
    void clearTrajectory();

signals:
    void offlinePreviewChanged();
    void planningInputChanged();
    void selectionChanged();
    void selectionAvailabilityChanged();
    void selectionError(const QString &code, const QString &message);
    void targetsChanged();
    void featureRecognitionChanged();
    void pathTypeChanged();
    void toolDiameterChanged();
    void overlapRatioChanged();
    void pathSpacingChanged();
    void targetForceChanged();
    void maxForceChanged();
    void sandingSpeedChanged();
    void spindleSpeedChanged();
    void toolTiltAngleChanged();
    void normalOffsetChanged();
    void trajectoryPointsChanged();
    void estimatedTimeSecChanged();
    void pathLengthMChanged();
    void trajectoryGenerated();
    void planningError(const QString &code, const QString &message);
    void pathPlanChanged();
    void pathPlanningFinished(bool ok, const QString &code, const QString &message);
    void pathPlanRestoredForPreview();
    void toolPoseChanged();
    void toolPoseFinished(bool ok, const QString &code, const QString &message);
    void workpiecePoseInvalidated(const QString &reason);
    void jointPathChanged();
    void jointPathFinished(bool ok, const QString &code, const QString &message);
    void jointPathHandoffRejected(const QString &code, const QString &reason);

private:
    enum class SelectionTool { Browse, Roi, FaceRect, FacePolygon, FaceSeed, LineManual };
    static QString toolName(SelectionTool tool);
    static bool toolFromName(const QString &name, SelectionTool &tool);
    void setTool(SelectionTool tool, const QString &hint);
    void handlePointPicked(const QVariantMap &result);
    void handlePointPickRejected(const QString &code, const QString &message);
    void handleVisiblePointsSelected(const QVariantMap &result);
    void handleVisiblePointsRejected(const QString &code, const QString &message);
    void handleSplitFinished();
    void handleSeedFinished();
    void handleLineFitFinished();
    void handleLineBandFinished();
    void handleFeatureRecognitionFinished();
    void invalidateFeatureRecognition(const QString &reason);
    void invalidateSplit();
    void invalidateSeed();
    void invalidateLineFit();
    void invalidateLineBand(GrindingTarget &target) const;
    void refreshLineTargetState(GrindingTarget &target) const;
    void sanitizeRestoredTargets();
    QVariantMap currentQualityRule() const;
    void evaluateTargetLocalQuality(GrindingTarget &target) const;
    void refreshTargetState(GrindingTarget &target) const;
    bool targetContextCurrent(const GrindingTarget &target) const;
    QString targetIssue(const GrindingTarget &target) const;
    bool validateBundleForCurrent(const ConfirmedTargetBundle &bundle, QString &reason) const;
    void syncRuleAndConfirmation();
    void handlePathPlanningFinished();
    void handleToolPoseFinished();
    void handleJointPathFinished();
    void invalidatePathPlan(const QString &reason);
    void updatePathPreviewOverlay();
    PathPlanningRequest buildPathRequest() const;
    std::shared_ptr<const BackendPointCloud> currentProcessedCloud() const;
    GeometryContext currentGeometryContext() const;
    bool lineTargetMissingAttributes(const GrindingTarget &target, QString &missing) const;
    QString faceTargetName(const QString &id) const;
    std::vector<int> facePointIndicesFor(const QString &id) const;
    void applyFaceSelection(const std::vector<int> &incoming, const std::shared_ptr<const BackendPointCloud> &cloud,
                            const QString &sourceLabel, bool truncated);
    void startFaceSplit(const std::shared_ptr<const BackendPointCloud> &cloud);
    void notifyAvailability();
    GeometryContext buildGeometryContext(const BackendPointCloud &cloud) const;
    void pushTargetHistory();
    void markTargetsStale(const QString &reason);
    void renumberTargets();
    int targetIndex(const QString &id) const;
    QPointer<PerceptionController> m_perception;
    QPointer<CameraController> m_camera;
    std::shared_ptr<const PointCloudPlanningInput> m_input;
    SelectionTool m_tool = SelectionTool::Browse;
    QString m_hint;
    QString m_lastApplyNote;
    std::vector<std::array<double, 3>> m_linePoints;
    std::vector<int> m_linePointIndices;
    int m_selectedLinePoint = -1;
    bool m_lineClosed = false;
    enum class LinePickAction { Append, Insert, Move };
    LinePickAction m_linePickAction = LinePickAction::Append;
    int m_linePickIndex = -1;
    std::shared_ptr<LineFitResult> m_lineFit;
    mutable bool m_lineFitBusy = false;
    QString m_lineFitMessage;
    quint64 m_lineFitRequestId = 0;
    QFutureWatcher<std::shared_ptr<LineFitResult>> m_lineWatcher;
    std::shared_ptr<std::atomic_bool> m_lineFitCancel;
    double m_lineSampleStepMm = 1.0, m_lineMaxProjectionMm = 3.0, m_lineMaxGapMm = 5.0;
    double m_lineMaxNormalDeg = 45.0;
    int m_lineMinNeighbors = 3;
    double m_lineWidthMinMm = 0.5, m_lineWidthMaxMm = 200.0;
    bool m_lineWidthRequired = true;
    double m_lineBandToleranceMm = 2.0;
    int m_lineBandMaxSamples = 2000;
    qint64 m_lineBandMaxChecks = 20000000;
    QFutureWatcher<std::shared_ptr<LineBandResult>> m_bandWatcher;
    std::shared_ptr<LineBandResult> m_bandResult;
    bool m_bandBusy = false;
    QString m_bandTargetId;
    quint64 m_bandRequestId = 0;
    double m_bandWidthMm = -1.0;
    std::array<double, 3> m_bandNormalSide{{0, 0, 1}};
    size_t m_bandSampleCount = 0;
    std::shared_ptr<std::atomic_bool> m_bandCancel;
    // 自动识别请求/候选（搜索范围仅在请求内，不改写预处理选项）。
    FeatureLineRequest m_featureRequest;
    std::vector<FeatureCandidate> m_featureCandidates;
    QHash<QString, QString> m_featureReview; // candidateId -> pending/excluded/accepted
    QFutureWatcher<std::shared_ptr<FeatureLineResult>> m_featureWatcher;
    std::shared_ptr<FeatureLineResult> m_featureResult;
    std::shared_ptr<std::atomic_bool> m_featureCancel;
    bool m_featureBusy = false;
    QString m_featureMessage;
    quint64 m_featureRequestId = 0;
    QString m_featureCloudDigest;
    GeometryContext m_featureContext;
    double m_featureConnectRadiusMm = 2.0, m_featureRidgeRatio = 0.08;
    double m_featureBurrHeightMm = 1.0, m_featureBurrBaselineResidualMm = 0.5;
    double m_featureMinLineLengthMm = 5.0;
    int m_featureMinSupportPoints = 8, m_featureMaxCandidates = 32, m_featureMaxPoints = 100000;
    bool m_lineDraftAuto = false;
    QString m_lineDraftCandidateId;
    std::shared_ptr<const ConfirmedTargetBundle> m_confirmedBundle;
    QString m_confirmInvalidReason;
    // V1.16 路径规划运行态（离线，不含运动许可）
    PathToolParameters m_pathTool;
    PathTransitionParameters m_pathTransition;
    double m_pathBoundaryCellMm = 1.0;
    double m_pathLineResampleStepMm = 1.0;
    double m_pathLineOffsetSpacingMm = -1.0;
    double m_pathSurfaceToleranceMm = 2.0;
    double m_pathNormalNeighborRadiusMm = 3.0;
    double m_pathMaxNormalAngleDeg = 45.0;
    double m_pathSnapToleranceMm = 2.0;
    int m_pathMinNeighbors = 3;
    qint64 m_pathMaxChecks = 50000000;
    bool m_pathHasStartPoint = false;
    std::array<double, 3> m_pathStartPoint{{0, 0, 0}};
    bool m_pathHasScanDirection = false;
    std::array<double, 3> m_pathScanDirection{{1, 0, 0}};
    GrindingPathPlan m_pathPlan;
    bool m_hasPathPlan = false;
    bool m_pathPlanBusy = false;
    QString m_pathPlanStatus;
    QString m_pathPlanMode = QStringLiteral("none");
    QVariantMap m_targetOrderSuggestion;
    quint64 m_pathRequestId = 0;
    quint64 m_pathActiveRequestId = 0;
    std::shared_ptr<std::atomic_bool> m_pathCancel;
    QFutureWatcher<GrindingPathPlan> m_pathWatcher;
    // V1.17 工具位姿运行态（离线，不含机器人指令/现场验收）
    ToolGeometryParameters m_toolPoseTool;
    RigidPose m_toolPoseBaseToWorkpiece = RigidPose::identity(QStringLiteral("workpiece"), QStringLiteral("base"));
    RigidPose m_toolPoseTcpToFlange = RigidPose::identity(QStringLiteral("tcp"), QStringLiteral("flange"));
    QString m_toolPoseBaseVersion = QStringLiteral("base-v1");
    double m_toolPoseFixtureResidualMm = 0.0;
    WorkpiecePoseMonitor m_workpieceMonitor;
    GrindingToolPosePlan m_toolPosePlan;
    bool m_hasToolPosePlan = false;
    bool m_toolPoseBusy = false;
    QString m_toolPoseStatus;
    quint64 m_toolPoseRequestId = 0;
    quint64 m_toolPoseActiveRequestId = 0;
    std::shared_ptr<std::atomic_bool> m_toolPoseCancel;
    QFutureWatcher<GrindingToolPosePlan> m_toolPoseWatcher;
    // V1.18 KR210 连续运动学运行态
    std::shared_ptr<std::atomic_bool> m_previewCancel;
    QVariantMap m_previewResult;
    QString m_previewStatus;
    Kr210ModelProfile m_kinematicProfile;
    bool m_kinematicProfileValid = false;
    KrJointVector m_jointStartJoints{};
    bool m_hasJointStart = false;
    Kr210JointPathResult m_jointPathPlan;
    bool m_hasJointPathPlan = false;
    bool m_jointPathBusy = false;
    QString m_jointPathStatus;
    quint64 m_jointPathRequestId = 0;
    quint64 m_jointPathActiveRequestId = 0;
    std::shared_ptr<std::atomic_bool> m_jointPathCancel;
    QFutureWatcher<Kr210JointPathResult> m_jointPathWatcher;
    quint64 m_selectionRevision = 1;
    QString m_ruleFingerprint;
    qint64 m_targetFileMaxBytes = kDefaultTargetFileMaxBytes;
    std::vector<int> m_facePointIndices;
    std::vector<FaceComponent> m_faceComponents;
    QString m_faceComponentSummary;
    int m_facePointCount = 0;
    std::array<double, 3> m_faceMin{{0, 0, 0}}, m_faceMax{{0, 0, 0}};
    std::vector<QPointF> m_polygonPoints;
    std::vector<TargetBox> m_exclusionBoxes;
    std::shared_ptr<const BackendPointCloud> m_faceDraftCloud;
    std::shared_ptr<const BackendPointCloud> m_lineDraftCloud;
    QString m_faceSelectionMode = QStringLiteral("rect");
    std::vector<GrindingTarget> m_targets;
    std::vector<std::vector<GrindingTarget>> m_undo, m_redo;
    QString m_selectedTargetId;
    QString m_combineMode = QStringLiteral("replace");
    double m_faceConnectRadiusMm = 2.5;
    int m_faceMinComponentPoints = 10;
    int m_faceMaxComponents = 64;
    double m_faceAreaCellMm = 1.0;
    double m_faceAreaMaxResidualMm = 1.0;
    double m_seedMaxNormalDeg = 30.0;
    int m_seedMinNeighbors = 6;
    double m_seedBoundaryRatio = 0.35;
    int m_seedMaxPoints = 200000;
    qint64 m_seedMaxChecks = 50000000;
    quint64 m_pendingPickRequest = 0, m_pendingRectRequest = 0, m_splitRequestId = 0;
    quint64 m_pendingSeedRequest = 0, m_seedRequestId = 0;
    QFutureWatcher<std::shared_ptr<FaceComponentSplit>> m_splitWatcher;
    QFutureWatcher<std::shared_ptr<FaceSeedExpansion>> m_seedWatcher;
    std::shared_ptr<const BackendPointCloud> m_seedCloud;
    std::shared_ptr<std::atomic_bool> m_splitCancel, m_seedCancel;
    QString m_pathType       = "parallel_raster";
    double  m_toolDiameter   = 80.0;
    double  m_overlapRatio   = 35.0;
    double  m_pathSpacing    = 52.0;
    double  m_targetForce    = 30.0;
    double  m_maxForce       = 80.0;
    double  m_sandingSpeed   = 80.0;
    double  m_spindleSpeed   = 6000.0;
    double  m_toolTiltAngle  = 5.0;
    double  m_normalOffset   = 0.0;
    int     m_trajectoryPoints = 0;
    double  m_estimatedTimeSec = 0.0;
    double  m_pathLengthM      = 0.0;
};

} // namespace sanding_ui

#endif // PLANNING_CONTROLLER_H
