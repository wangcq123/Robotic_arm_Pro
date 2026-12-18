#pragma once

#include <QObject>
#include <QVariantList>
#include <array>

namespace sanding_ui {
class CameraController;
class PerceptionController;
class PlanningController;
class ExecutionController;
class SafetyController;
class TaskManager;

// 七步操作流程只协调现有控制器；演示确认不代表真实运动预检通过。
class WorkflowController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList steps READ steps NOTIFY stateChanged)
    Q_PROPERTY(int currentStep READ currentStep NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY stateChanged)
public:
    WorkflowController(CameraController *camera, PerceptionController *perception,
                       PlanningController *planning, ExecutionController *execution,
                       SafetyController *safety, TaskManager *task, QObject *parent = nullptr);
    QVariantList steps() const;
    int currentStep() const;
    QString message() const { return m_message; }
    bool busy() const;
    bool canGoBack() const { return !busy() && currentStep() > 0; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void restart();
    Q_INVOKABLE void openStep(int step);
    Q_INVOKABLE void checkDevices();
    Q_INVOKABLE void confirmRegion();
    Q_INVOKABLE void generateTrajectory();
    Q_INVOKABLE void generateDemoTrajectory();
    Q_INVOKABLE void confirmPreview();
    Q_INVOKABLE void startDemo();
    Q_INVOKABLE void finishDemo();
    Q_INVOKABLE void saveResult(const QString &fileUrl);
signals:
    void stateChanged();
    void pageRequested(int page);
private:
    bool demoTrajectory() const;
    bool safetyReady() const;
    bool requireStep(int step);
    void invalidateFrom(int step);
    void setMessage(const QString &message);
    void scanCompleted();
    void refreshSafety();
    CameraController *m_camera;
    PerceptionController *m_perception;
    PlanningController *m_planning;
    ExecutionController *m_execution;
    SafetyController *m_safety;
    TaskManager *m_task;
    std::array<bool, 7> m_done{};
    bool m_updating = false;
    bool m_regionPending = false;
    bool m_trajectoryPending = false;
    QString m_message = QStringLiteral("请检查设备；也可加载 PLY 点云进行离线演示。");
};
}
