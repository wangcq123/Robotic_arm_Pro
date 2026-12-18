#include "sanding_ui/workflow_controller.h"
#include "sanding_ui/camera_controller.h"
#include "sanding_ui/perception_controller.h"
#include "sanding_ui/planning_controller.h"
#include "sanding_ui/execution_controller.h"
#include "sanding_ui/safety_controller.h"
#include "sanding_ui/task_manager.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUrl>
#include <QScopedValueRollback>

namespace sanding_ui
{
    namespace
    {
        const QStringList kNames = {"设备检查", "工件扫描", "区域确认", "轨迹生成",
                                    "仿真预检", "打磨执行", "保存结果"};
        const std::array<int, 7> kPages = {{0, 2, 3, 3, 4, 5, 6}};
    }
    WorkflowController::WorkflowController(CameraController *camera, PerceptionController *perception,
                                           PlanningController *planning, ExecutionController *execution,
                                           SafetyController *safety, TaskManager *task, QObject *parent)
        : QObject(parent), m_camera(camera), m_perception(perception), m_planning(planning),
          m_execution(execution), m_safety(safety), m_task(task)
    {
        perception->setCameraController(camera);
        perception->setTaskId(task->taskId());
        planning->setPerceptionController(perception);
        planning->setCameraController(camera);
        connect(perception, &PerceptionController::inspectionInvalidated, this, [this] {
            if (m_updating) return;
            m_done[2]=false;
            invalidateFrom(3);
        });
        execution->setSafetyController(safety);
        connect(perception, &PerceptionController::processingStateChanged, this, [this] {
            if (m_perception->processingState() == "IDLE") m_regionPending = false;
            emit stateChanged();
        });
        connect(perception, &PerceptionController::parametersChanged, this, [this] {
            m_done[2] = false;
            invalidateFrom(3);
            setMessage("点云参数已变化，请重新处理并确认候选区域。");
        });
        connect(perception, &PerceptionController::inputChanged, this, [this] {
            if (!m_perception->inputAvailable()) invalidateFrom(1);
        });
        connect(camera, &CameraController::captureCompleted, this, &WorkflowController::scanCompleted);
        connect(camera, &CameraController::cameraStateChanged, this, &WorkflowController::stateChanged);
        connect(camera, &CameraController::connectedChanged, this, [this]
                {
        if (!m_camera->isConnected() && !m_camera->isPointCloudView()) {
            invalidateFrom(0);
            setMessage("相机已断开，请重新检查设备或加载离线点云。");
        } });
        connect(camera, &CameraController::cameraError, this, [this](const QString &code, const QString &)
                {
        if (code == "ROI_EMPTY" || code == "CAMERA_BUSY" || code == "INVALID_EXPOSURE" || code == "INVALID_GAIN") {
            setMessage("相机请求未执行，请检查参数或等待操作完成。"); return;
        }
        if (code == "DATA_DIR_FAILED" || code == "POINT_CLOUD_SAVE_FAILED" || code == "NO_POINT_CLOUD") {
            setMessage("点云保存失败，请检查工件扫描页面；流程确认保持不变。");
            return;
        }
        invalidateFrom(1);
        setMessage("相机操作失败，请在工件扫描页面检查错误后重试。"); });
        connect(perception, &PerceptionController::processingCompleted, this, [this]
                {
        if (!m_regionPending || currentStep() != 2) return;
        m_regionPending = false;
        m_done[2] = m_perception->isWorkpieceLocated();
        setMessage(m_done[2] ? "点云候选区域已确认；后续轨迹生成仍为演示。" : "区域确认失败，请重试。"); });
        connect(perception, &PerceptionController::processingError, this, [this](const QString &code, const QString &)
                {
        if (code == "EXPORT_FAILED" || code == "EXPORT_BLOCKED" || code == "INVALID_PATH" || code == "INVALID_PARAMETER" || code == "INVALID_INSPECTION_PARAMETER") return;
        invalidateFrom(2);
        setMessage("区域处理失败，请重试。"); });
        connect(planning, &PlanningController::offlinePreviewChanged, this, [this] {
            if (m_updating || demoTrajectory() || !m_done[3]) {
                emit stateChanged();
                return;
            }
            // 预检重算或失效后必须重新确认，不触发执行控制。
            for (int i = 4; i < 7; ++i) m_done[i] = false;
            setMessage(QStringLiteral("离线预检：%1").arg(m_planning->offlinePreviewStatus()));
        });
        connect(planning, &PlanningController::trajectoryGenerated, this, [this]
                {
        if (!demoTrajectory() || !m_trajectoryPending || currentStep() != 3) return;
        m_trajectoryPending = false;
        m_done[3] = m_planning->trajectoryPoints() > 0;
        setMessage(m_done[3] ? "演示轨迹已生成，请进入仿真预检。" : "轨迹为空，请重新生成。"); });
        connect(planning, &PlanningController::planningError, this, [this](const QString &code, const QString &message)
                {
        invalidateFrom(3);
        setMessage(QStringLiteral("轨迹生成失败（%1）：%2").arg(code, message)); });
        connect(planning, &PlanningController::pathPlanningFinished, this, [this](bool ok, const QString &code, const QString &message)
                {
        if (!m_trajectoryPending) { if (!ok) emit stateChanged(); return; }
        m_trajectoryPending = false;
        if (ok) {
            m_done[3] = m_planning->trajectoryPoints() > 0;
            setMessage(m_done[3] ? QStringLiteral("离线工艺路径已生成（不含关节/运动许可），请进入仿真预检。")
                                 : QStringLiteral("路径为空，请重新生成。"));
        } else {
            // 保留当前路径结果用于离线预览/问题定位，但撤销步骤 3 及后续确认。
            m_execution->setDemoPrepared(false);
            for (int i = 3; i < 7; ++i) m_done[i] = false;
            setMessage(QStringLiteral("离线路径未通过（%1）：%2").arg(code, message));
            emit stateChanged();
        } });
        connect(planning, &PlanningController::workpiecePoseInvalidated, this, [this](const QString &reason)
                {
        m_trajectoryPending = false;
        m_execution->setDemoPrepared(false);
        for (int i = 3; i < 7; ++i) m_done[i] = false;
        setMessage(QStringLiteral("工件定位/基座版本变化，已撤销工具位姿及下游确认，需重新定位：") + reason);
        emit stateChanged(); });
        connect(planning, &PlanningController::pathPlanRestoredForPreview, this, [this]
                {
        m_trajectoryPending = false;
        m_execution->setDemoPrepared(false);
        for (int i = 3; i < 7; ++i) m_done[i] = false;
        setMessage(QStringLiteral("已恢复同源离线路径预览；仅用于离线查看，不恢复下游确认或运动许可。"));
        emit stateChanged(); });
        // 目标编辑、质量规则变化或批次确认/失效都会撤销区域交接及后续演示确认。
        connect(planning, &PlanningController::targetsChanged, this, [this]
                {
            if (m_updating) return;
            if (m_done[2] || m_done[3] || m_done[4] || m_done[5] || m_done[6]) {
                invalidateFrom(2);
                setMessage("打磨目标或确认批次已变化，请重新确认目标与区域后再生成轨迹。");
            } });
        connect(planning, &PlanningController::trajectoryPointsChanged, this, [this]
                {
        if (!m_updating && m_done[3] && m_planning->trajectoryPoints() == 0) {
            invalidateFrom(3);
            setMessage("轨迹已清除，请重新生成。");
        } });
        // 任一工艺参数变化都使轨迹和后续确认失效。
        const auto parametersChanged = [this]
        {
            if (!m_updating)
            {
                invalidateFrom(3);
                setMessage("工艺参数已变化，请重新生成轨迹并确认预检。");
            }
        };
        connect(planning, &PlanningController::pathTypeChanged, this, parametersChanged);
        connect(planning, &PlanningController::toolDiameterChanged, this, parametersChanged);
        connect(planning, &PlanningController::overlapRatioChanged, this, parametersChanged);
        connect(planning, &PlanningController::pathSpacingChanged, this, parametersChanged);
        connect(planning, &PlanningController::targetForceChanged, this, parametersChanged);
        connect(planning, &PlanningController::maxForceChanged, this, parametersChanged);
        connect(planning, &PlanningController::sandingSpeedChanged, this, parametersChanged);
        connect(planning, &PlanningController::spindleSpeedChanged, this, parametersChanged);
        connect(planning, &PlanningController::toolTiltAngleChanged, this, parametersChanged);
        connect(planning, &PlanningController::normalOffsetChanged, this, parametersChanged);
        connect(execution, &ExecutionController::executionStateChanged, this, [this]
                {
        if (m_updating) return;
        const QString state = m_execution->executionState();
        if (state == "ESTOP") {
            invalidateFrom(4);
            setMessage("执行已急停，请排查原因并重新确认预检。");
        } else if (state == "IDLE" && demoTrajectory() && m_done[4] && !m_done[5]) {
            setMessage("演示已停止，执行步骤尚未完成，可重新开始。");
        } else {
            emit stateChanged();
        } });
        connect(execution, &ExecutionController::executionCompleted, this, [this]
                {
        if (!demoTrajectory() || currentStep() != 5 || !safetyReady()) return;
        m_done[5] = true;
        setMessage("执行演示已结束，请保存演示结果。"); });
        connect(execution, &ExecutionController::executionError, this, [this](const QString &, const QString &)
                {
        invalidateFrom(4);
        setMessage("执行异常，请检查后重新确认预检。"); });
        connect(safety, &SafetyController::safetyDoorClosedChanged, this, &WorkflowController::refreshSafety);
        connect(safety, &SafetyController::estopReleasedChanged, this, &WorkflowController::refreshSafety);
        connect(safety, &SafetyController::teachModeActiveChanged, this, &WorkflowController::refreshSafety);
        connect(safety, &SafetyController::safetyLevelChanged, this, &WorkflowController::refreshSafety);
        connect(task, &TaskManager::taskIdChanged, this, [this]
                {
        m_perception->setTaskId(m_task->taskId());
        invalidateFrom(0);
        setMessage("任务已切换，请重新检查设备并采集或加载点云。"); });
    }
    int WorkflowController::currentStep() const
    {
        for (int i = 0; i < 7; ++i)
            if (!m_done[i])
                return i;
        return 7;
    }
    bool WorkflowController::demoTrajectory() const
    {
        return m_planning->pathPlanMode() == QStringLiteral("demo");
    }
    bool WorkflowController::busy() const
    {
        const QString state = m_execution->executionState();
        const QString camera = m_camera->cameraState();
        return state == "RUNNING" || state == "PAUSED" || state == "RETRACTING" || m_perception->busy() || m_camera->busy() || camera == "CONNECTING" || camera == "CAPTURING" || camera == "CONTINUOUS" || m_planning->offlinePreviewBusy() || m_regionPending || m_trajectoryPending;
    }
    bool WorkflowController::safetyReady() const
    {
        return m_safety->executionAllowed();
    }
    QVariantList WorkflowController::steps() const
    {
        QVariantList result;
        const int current = currentStep();
        for (int i = 0; i < 7; ++i)
        {
            QString status = m_done[i] ? (i >= 3 && i <= 5 ? (demoTrajectory() ? "演示已完成" : "离线已完成") : "已完成")
                                       : (i == current ? "待操作" : "待前序完成");
            if (i == current && busy())
                status = "进行中";
            if (i == 5 && m_execution->executionState() == "PAUSED")
                status = "已暂停";
            const bool blocked = i >= 5 && m_done[3] && !demoTrajectory();
            if (blocked) status = "离线不可执行";
            result.append(QVariantMap{{"name", kNames[i]}, {"status", status}, {"done", m_done[i]}, {"active", !blocked && i == current}, {"available", !blocked && i <= current}});
        }
        return result;
    }
    void WorkflowController::setMessage(const QString &message)
    {
        m_message = message;
        emit stateChanged();
    }
    void WorkflowController::invalidateFrom(int step)
    {
        if (m_updating)
            return;
        QScopedValueRollback<bool> guard(m_updating, true);
        if (step <= 4) m_execution->setDemoPrepared(false);
        for (int i = step; i < 7; ++i)
            m_done[i] = false;
        if (step <= 2)
        {
            m_regionPending = false;
            m_perception->resetResult();
        }
        if (step <= 3)
        {
            m_trajectoryPending = false;
            m_planning->clearTrajectory();
        }
        // 撤销流程不能抹掉急停状态，须由用户显式重新开始演示。
        if (step <= 5 && m_execution->executionState() != "ESTOP")
            m_execution->stopExecution();
        emit stateChanged();
    }
    void WorkflowController::refreshSafety()
    {
        if (!safetyReady())
        {
            invalidateFrom(0);
            const QString reason = m_safety->safetyBlockReason();
            setMessage(reason.isEmpty()
                           ? QStringLiteral("安全状态异常，流程确认已失效；请检查安全门、急停及报警。")
                           : QStringLiteral("安全状态异常：%1；流程确认已失效。").arg(reason));
        }
        else
            emit stateChanged();
    }
    void WorkflowController::refresh()
    {
        if (!safetyReady())
        {
            refreshSafety();
            return;
        }
        if (m_execution->executionState() == "ESTOP")
        {
            setMessage("执行演示处于急停状态，请排查原因后重新开始流程。");
            return;
        }
        if (m_done[1] && m_camera->pointCloudCount() <= 0)
            invalidateFrom(1);
        if (m_done[3] && m_planning->trajectoryPoints() <= 0)
            invalidateFrom(3);
        setMessage("状态已刷新（" + QDateTime::currentDateTime().toString("HH:mm:ss") + "）；重新操作请使用回退或重新开始。");
    }
    void WorkflowController::openStep(int step)
    {
        if (step >= 0 && step < 7 && step <= currentStep() && (step < 5 || demoTrajectory()))
            emit pageRequested(kPages[step]);
    }
    void WorkflowController::goBack()
    {
        if (!canGoBack())
            return;
        const int target = currentStep() - 1;
        invalidateFrom(target);
        setMessage("已回退至" + kNames[target] + "，本步及后续结果需重新确认。");
        openStep(target);
    }
    void WorkflowController::restart()
    {
        if (busy())
        {
            setMessage("请先停止采集或执行，再重新开始。");
            return;
        }
        if (!safetyReady())
        {
            refreshSafety();
            return;
        }
        if (m_execution->executionState() == "ESTOP")
            m_execution->resetEmergencyStop();
        invalidateFrom(0);
        setMessage("流程已重置，请重新检查设备并采集或加载点云。");
        openStep(0);
    }
    bool WorkflowController::requireStep(int step)
    {
        if (!safetyReady())
        {
            refreshSafety();
            return false;
        }
        if (m_execution->executionState() == "ESTOP")
        {
            setMessage("执行演示处于急停状态，请排查原因后重新开始流程。");
            return false;
        }
        if (busy() || currentStep() != step)
        {
            setMessage("请完成当前步骤；需要重做时先回退。");
            return false;
        }
        return true;
    }
    void WorkflowController::checkDevices()
    {
        if (!requireStep(0))
            return;
        // 本版本检查数据准备条件；机械臂、PLC 和力控尚未形成真实硬件闭环。
        if (!m_camera->isConnected() && m_camera->pointCloudCount() <= 0)
        {
            setMessage("相机未连接。请在工件扫描页连接相机，或加载 PLY 进行离线演示。");
            emit pageRequested(2);
            return;
        }
        m_done[0] = true;
        setMessage("数据准备检查完成（演示）；请采集或重新加载工件点云。");
        openStep(1);
    }
    void WorkflowController::scanCompleted()
    {
        invalidateFrom(1);
        if (!safetyReady() || m_camera->pointCloudCount() <= 0)
        {
            setMessage("未取得有效点云，请检查后重新采集。");
            return;
        }
        // 成功加载离线点云也可完成演示数据准备，不伪造设备连接状态。
        m_done[0] = true;
        m_done[1] = true;
        setMessage("已取得 " + QString::number(m_camera->pointCloudCount()) + " 个点；请确认区域。停止连续预览后可继续。");
    }
    void WorkflowController::confirmRegion()
    {
        if (!requireStep(2))
            return;
        if (!m_perception->confirmPlanningInput() || !m_planning->acceptPlanningInput()) {
            setMessage("请先完成六步处理并通过质量检查，再确认区域。"); return;
        }
        m_done[2] = true;
        setMessage("离线质量结果已确认；请生成工艺路径或演示轨迹。");
    }
    void WorkflowController::generateTrajectory()
    {
        if (!requireStep(3))
            return;
        if (m_planning->pathPlanMode() == QStringLiteral("offline_restored")) {
            setMessage(QStringLiteral("当前仅有恢复的离线预览路径，不能作为正式规划；请重新确认目标并重新生成，演示须显式选择。"));
            return;
        }
        if (m_planning->targetsConfirmed()) {
            bool hasEnabled = false;
            for (const QVariant &v : m_planning->targets())
                if (v.toMap().value("enabled").toBool()) { hasEnabled = true; break; }
            if (!hasEnabled) {
                setMessage(QStringLiteral("没有启用的打磨目标，正式规划被阻断；演示轨迹须独立显式选择。"));
                return;
            }
        } else {
            setMessage(QStringLiteral("没有已确认的打磨目标，正式规划被阻断；演示轨迹须独立显式选择。"));
            return;
        }
        m_trajectoryPending = true;
        emit stateChanged();
        m_planning->generateTrajectory();
    }
    void WorkflowController::generateDemoTrajectory()
    {
        if (!requireStep(3))
            return;
        m_trajectoryPending = true;
        emit stateChanged();
        m_planning->generateDemoTrajectory();
    }
    void WorkflowController::confirmPreview()
    {
        if (!requireStep(4) || m_planning->trajectoryPoints() <= 0)
            return;
        if (m_planning->pathPlanMode() == QStringLiteral("offline_restored")) {
            setMessage(QStringLiteral("恢复的离线路径仅用于预览，不能确认预检；请重新生成工艺路径。"));
            return;
        }
        if (!demoTrajectory()) {
            const QVariant ok = m_planning->offlinePreviewResult().value(QStringLiteral("ok"));
            if (m_planning->pathPlanMode() != QStringLiteral("planned") ||
                !m_planning->pathPlanHandoffAllowed() || m_planning->offlinePreviewBusy() ||
                ok.type() != QVariant::Bool || !ok.toBool()) {
                setMessage(QStringLiteral("离线预检未通过，不能确认。%1").arg(m_planning->offlinePreviewStatus()));
                return;
            }
            m_done[4] = true;
            setMessage(QStringLiteral("离线预检已确认，仅供查看，不允许执行。"));
            return;
        }
        m_execution->setDemoPrepared(true);
        m_done[4] = true;
        setMessage("演示预览已确认；真实碰撞检测未接入，仅可启动执行演示。");
        openStep(5);
    }
    void WorkflowController::startDemo()
    {
        if (!demoTrajectory() || !requireStep(5))
            return;
        m_execution->startExecution();
        if (m_execution->executionState() != "RUNNING") return;
        setMessage("执行演示进行中；可暂停、继续、停止，或手动结束演示。");
    }
    void WorkflowController::finishDemo()
    {
        if (demoTrajectory() && currentStep() == 5 && safetyReady())
            m_execution->finishDemoExecution();
    }
    void WorkflowController::saveResult(const QString &fileUrl)
    {
        const bool demo = demoTrajectory();
        if (demo) {
            if (!requireStep(6)) return;
        } else {
            if (!requireStep(5) || !m_done[4] || m_planning->pathPlanMode() != QStringLiteral("planned") ||
                !m_planning->pathPlanHandoffAllowed() || !m_planning->offlinePreviewResult().value(QStringLiteral("ok")).toBool()) {
                setMessage(QStringLiteral("离线预检尚未确认或报告已失效，不能保存为完成结果。"));
                return;
            }
        }
        const QUrl url(fileUrl);
        if (!url.isLocalFile() || url.toLocalFile().isEmpty())
        {
            setMessage("请选择本地 JSON 文件保存结果。");
            return;
        }
        QJsonObject result{{"mode", demo ? "demo" : "offline"},
                           {"hardwareValidated", false},
                           {"executionAllowed", false},
                           {"savedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
                           {"taskId", m_task->taskId()},
                           {"pointCount", m_camera->pointCloudCount()},
                           {"trajectoryPoints", m_planning->trajectoryPoints()},
                           {"pathLengthM", m_planning->pathLengthM()}};
        if (!demo) {
            const QVariantMap preview = m_planning->offlinePreviewResult();
            const QVariantMap report = preview.value("report").toMap();
            const QVariantMap plan = m_planning->pathPlan();
            result["reportDigest"] = report.value("reportDigest").toString();
            result["pathDigest"] = preview.value("pathDigest").toString();
            result["configDigest"] = preview.value("configDigest").toString();
            result["batchDigest"] = plan.value("batchDigest").toString();
            result["totalDurationSec"] = preview.value("totalDurationSec").toDouble();
            result["algorithmVersion"] = report.value("algorithmVersion").toString();
            result["offlineOnly"] = true;
        }
        const QByteArray data = QJsonDocument(result).toJson();
        QSaveFile file(url.toLocalFile());
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        {
            setMessage("保存失败，请检查目标目录和写入权限后重试。");
            return;
        }
        m_done[6] = true;
        setMessage(demo ? QStringLiteral("七步演示已完成，结果已保存为 JSON（不代表实际打磨报告）。")
                        : QStringLiteral("离线预检结果已保存（模式 offline，版本与摘要已记录，不代表真实加工）。"));
    }
}
