#include <QtTest>
#include <QMatrix4x4>
#include <QSemaphore>
#include <QSettings>
#include <atomic>
#include <limits>
#include <stdexcept>
#include <algorithm>
#include <cmath>
#include <QSet>
#include <QGuiApplication>
#include <QSurfaceFormat>
#include <QScreen>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QUrl>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QFontDatabase>
#include <QDir>
#include <QDirIterator>
#include <QRegularExpression>
#include <QColor>
#include "sanding_ui/workflow_controller.h"
#include "sanding_ui/calibration_controller.h"
#include "sanding_ui/config_loader.h"
#include "sanding_ui/eki_simulator.h"
#include "sanding_ui/camera_controller.h"
#include "sanding_ui/perception_controller.h"
#include "sanding_ui/planning_controller.h"
#include "sanding_ui/execution_controller.h"
#include "sanding_ui/safety_controller.h"
#include "sanding_ui/rsi_trajectory_controller.h"
#include "sanding_ui/task_manager.h"
#include "sanding_ui/machine_controller.h"
#include "sanding_ui/force_controller.h"
#include "sanding_ui/recipe_manager.h"
#include "sanding_ui/logger.h"
#include "sanding_ui/theme_provider.h"
#include "sanding_ui/ui_metrics_provider.h"
#include "sanding_ui/step_geometry.h"
using namespace sanding_ui;

namespace
{
double linearChannel(double value)
{
    return value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}

double relativeLuminance(const QColor &color)
{
    return 0.2126 * linearChannel(color.redF())
        + 0.7152 * linearChannel(color.greenF())
        + 0.0722 * linearChannel(color.blueF());
}

double contrastRatio(const QColor &foreground, const QColor &background)
{
    const double a = relativeLuminance(foreground);
    const double b = relativeLuminance(background);
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}
} // namespace

// 可控后端不访问设备；闸门用于复现连接/采集期间断开、切换和请求重叠。
struct CameraProbe {
    std::atomic<int> active{0}, overlap{0}, connects{0}, captures{0}, destroyed{0};
    std::atomic<int> exposure{0};
    std::atomic<double> gain{0};
    std::atomic<bool> blockConnect{false}, blockCapture{false}, failExposure{false}, throwLoad{false};
    QSemaphore gate;
};
class ProbeBackend : public ICameraBackend {
    std::shared_ptr<CameraProbe> probe;
    QString name;
    bool connected = false;
    struct Call {
        CameraProbe &p;
        explicit Call(CameraProbe &state) : p(state) { if (++p.active > 1) ++p.overlap; }
        ~Call() { --p.active; }
    };
public:
    ProbeBackend(std::shared_ptr<CameraProbe> state, QString vendor) : probe(state), name(vendor) {}
    ~ProbeBackend() override { if (probe->active != 0) ++probe->overlap; ++probe->destroyed; }
    QString vendor() const override { return name; }
    void setConfig(const QVariantMap &) override {}
    bool init(QString &) override { return true; }
    bool connect(const QString &, int, QString &) override {
        Call call(*probe); ++probe->connects;
        if (probe->blockConnect) probe->gate.tryAcquire(1, 3000);
        connected = true; return true;
    }
    void disconnect() override { Call call(*probe); connected = false; }
    bool isConnected() const override { return connected; }
    QString deviceName() const override { return name; }
    bool capture(BackendImage &, BackendPointCloud &cloud, QString &) override {
        Call call(*probe); ++probe->captures;
        if (probe->blockCapture) probe->gate.tryAcquire(1, 3000);
        cloud.xyz = {0, 0, 100}; cloud.width = cloud.height = cloud.validCount = 1;
        return true;
    }
    bool setExposure(int us, QString &err) override {
        Call call(*probe);
        if (probe->failExposure) { err = "曝光失败"; return false; }
        probe->exposure = us; return true;
    }
    bool setGain(double gain, QString &) override { Call call(*probe); probe->gain = gain; return true; }
    bool savePointCloud(const QString &, QString &) override { Call call(*probe); return true; }
    bool loadPointCloud(const QString &, BackendPointCloud &cloud, QString &) override {
        Call call(*probe);
        if (probe->throwLoad) throw std::runtime_error("test");
        cloud.xyz = {0, 0, 100}; cloud.width = cloud.height = cloud.validCount = 1; return true;
    }
};

class WorkflowTest : public QObject {
    Q_OBJECT
    CameraController camera;
    PerceptionController perception;
    PlanningController planning;
    ExecutionController execution;
    SafetyController safety;
    TaskManager task;
    MachineController machine;
    CalibrationController calibration{&machine};
    WorkflowController workflow{&camera, &perception, &planning, &execution, &safety, &task};
    QTemporaryDir temp;
    QString cloud;
    void loadCloud() {
        camera.loadPointCloud(cloud);
        // 点云加载为异步；init() 已把流程重置到步骤0，故等待步骤2可判定加载完成。
        QTRY_COMPARE(workflow.currentStep(), 2);
        QCOMPARE(camera.pointCloudCount(), 4);
    }
    void prepareDemo() {
        loadCloud();
        workflow.confirmRegion();
        QCOMPARE(workflow.currentStep(), 3);
        workflow.generateTrajectory();
        QCOMPARE(workflow.currentStep(), 4);
        workflow.confirmPreview();
        QCOMPARE(workflow.currentStep(), 5);
    }
private slots:
    void initTestCase() {
        QVERIFY(temp.isValid());
        camera.setVendor("rvc");
        QTRY_COMPARE(camera.vendor(), QString("rvc"));
        QTRY_VERIFY(!camera.busy());
        cloud = temp.filePath("sample.ply");
        QFile file(cloud);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("ply\nformat ascii 1.0\nelement vertex 4\nproperty double x\nproperty double y\nproperty double z\nend_header\n0 0 100\n10 0 100\n0 10 100\n10 10 101\n");
    }
    void init() {
        safety.setDemoMode(true);
        // 每个用例独立：恢复演示安全输入并清除上一用例可能锁存的报警/急停。
        safety.updateInputs(true, true, false, true, 0.0, 1.0);
        safety.resetAlarms();
        execution.resetEmergencyStop();
        execution.stopExecution();
        workflow.restart();
    }
    void navigationDoesNotCompleteSteps() {
        QSignalSpy navigation(&workflow, &WorkflowController::pageRequested);
        workflow.openStep(4);
        QCOMPARE(navigation.count(), 0);
        workflow.openStep(0);
        QCOMPARE(navigation.count(), 1);
        workflow.generateTrajectory();
        workflow.confirmPreview();
        workflow.startDemo();
        QCOMPARE(workflow.currentStep(), 0);
        QCOMPARE(execution.executionState(), QString("IDLE"));
        workflow.refresh();
        QCOMPARE(workflow.currentStep(), 0);
    }
    void fullDemoAndSaveFailure() {
        prepareDemo();
        workflow.startDemo();
        QCOMPARE(execution.executionState(), QString("RUNNING"));
        QVERIFY(!workflow.canGoBack());
        workflow.goBack(); workflow.restart();
        QCOMPARE(workflow.currentStep(), 5);
        execution.pauseExecution();
        QVERIFY(workflow.busy());
        workflow.finishDemo();
        QCOMPARE(workflow.currentStep(), 6);
        workflow.saveResult("https://invalid/result.json");
        QCOMPARE(workflow.currentStep(), 6);
        workflow.saveResult(QUrl::fromLocalFile(temp.filePath("missing/result.json")).toString());
        QCOMPARE(workflow.currentStep(), 6);
        const auto path = temp.filePath("result.json");
        workflow.saveResult(QUrl::fromLocalFile(path).toString());
        QCOMPARE(workflow.currentStep(), 7);
        QFile file(path); QVERIFY(file.open(QIODevice::ReadOnly));
        const auto result = QJsonDocument::fromJson(file.readAll()).object();
        QCOMPARE(result["mode"].toString(), QString("demo"));
        QVERIFY(!result["hardwareValidated"].toBool());
        workflow.goBack();
        QCOMPARE(workflow.currentStep(), 6);
        QVERIFY(QFile::exists(path));
    }
    void rewindAndInvalidate() {
        prepareDemo();
        workflow.goBack();
        QCOMPARE(workflow.currentStep(), 4);
        QVERIFY(planning.trajectoryPoints() > 0);
        workflow.goBack();
        QCOMPARE(workflow.currentStep(), 3);
        QCOMPARE(planning.trajectoryPoints(), 0);
        workflow.refresh();
        QCOMPARE(workflow.currentStep(), 3);
        workflow.goBack();
        QCOMPARE(workflow.currentStep(), 2);
        QVERIFY(!perception.isWorkpieceLocated());
        workflow.goBack();
        QCOMPARE(workflow.currentStep(), 1);
        workflow.refresh();
        QCOMPARE(workflow.currentStep(), 1); // 旧点云不能恢复已撤销的扫描确认。
    }
    void inputAndTaskChangesInvalidateResults() {
        prepareDemo();
        planning.setToolDiameter(planning.toolDiameter() + 1);
        QCOMPARE(workflow.currentStep(), 3);
        QCOMPARE(planning.trajectoryPoints(), 0);
        workflow.generateTrajectory(); workflow.confirmPreview();
        loadCloud();
        QCOMPARE(planning.trajectoryPoints(), 0);
        task.newTask("test", "test");
        QCOMPARE(workflow.currentStep(), 0);
    }
    void captureFailureAndStopAreNotCompletion() {
        prepareDemo();
        workflow.startDemo(); execution.stopExecution();
        QCOMPARE(workflow.currentStep(), 5);
        camera.loadPointCloud(temp.filePath("missing.ply"));
        QTRY_COMPARE(workflow.currentStep(), 1);
        workflow.refresh();
        QCOMPARE(workflow.currentStep(), 1);
    }
    void emergencyAndPointCloudSaveError() {
        prepareDemo();
        camera.cameraError("POINT_CLOUD_SAVE_FAILED", "test");
        QCOMPARE(workflow.currentStep(), 5);
        workflow.startDemo();
        execution.emergencyStop();
        // 执行层急停进入安全通道，安全未就绪会撤销全部流程确认。
        QCOMPARE(workflow.currentStep(), 0);
        QCOMPARE(execution.executionState(), QString("ESTOP"));
        QVERIFY(!safety.executionAllowed());
        QVERIFY(safety.activeAlarms().contains("E-ESTOP-001"));
        workflow.refresh(); workflow.confirmPreview();
        QCOMPARE(workflow.currentStep(), 0);
        QCOMPARE(execution.executionState(), QString("ESTOP"));
        // 恢复安全输入并显式复位后才允许重新开始。
        safety.updateInputs(true, true, false, true, 0.0, 1.0);
        safety.resetAlarms();
        workflow.restart();
        QCOMPARE(workflow.currentStep(), 0);
        QCOMPARE(execution.executionState(), QString("IDLE"));
    }
    void calibrationTcpFlow() {
        calibration.startTcpCalibration();
        QCOMPARE(calibration.calibrationType(), QString("tcp"));
        QCOMPARE(calibration.minSamples(), 4);
        for (int i = 0; i < 4; ++i) calibration.addSample();
        QCOMPARE(calibration.sampleCount(), 4);
        calibration.compute();
        QVERIFY(calibration.resultReady());
        QVERIFY(calibration.currentError() < 0.5);
        QVERIFY(calibration.canApply());
        // 接触点（基准点）应恢复演示真值 (500, 0, 300) mm。
        const auto contact = calibration.contactPoint();
        QVERIFY(contact["valid"].toBool());
        QVERIFY(qAbs(contact["x"].toDouble() - 500.0) < 1.0);
        QVERIFY(qAbs(contact["y"].toDouble() - 0.0) < 1.0);
        QVERIFY(qAbs(contact["z"].toDouble() - 300.0) < 1.0);
        calibration.setToolMass(2.5);
        calibration.setToolCogX(10.0);
        calibration.setToolCogY(-5.0);
        calibration.setToolCogZ(120.0);
        calibration.apply();
        QVERIFY(calibration.applied());
        QVERIFY(calibration.tcpErrorMm() < 0.5);
        QVERIFY(qAbs(machine.toolLoad()["massKg"].toDouble() - 2.5) < 1e-9);
        QVERIFY(qAbs(machine.toolLoad()["cogZ"].toDouble() - 120.0) < 1e-9);
        const auto path = temp.filePath("calibration.json");
        calibration.saveResult(QUrl::fromLocalFile(path).toString());
        QFile file(path); QVERIFY(file.open(QIODevice::ReadOnly));
        const auto result = QJsonDocument::fromJson(file.readAll()).object();
        QCOMPARE(result["type"].toString(), QString("tcp"));
        QCOMPARE(result["mode"].toString(), QString("demo"));
        QVERIFY(!result["hardwareValidated"].toBool());
    }
    void calibrationHandEyeFlow() {
        calibration.setMounting("eye_to_hand");
        calibration.startHandEyeCalibration();
        QCOMPARE(calibration.calibrationType(), QString("hand_eye"));
        QCOMPARE(calibration.minSamples(), 10);
        QCOMPARE(calibration.maxSamples(), 15);
        for (int i = 0; i < 12; ++i) calibration.addSample();
        QCOMPARE(calibration.sampleCount(), 12);
        calibration.compute();
        QVERIFY(calibration.resultReady());
        const auto result = calibration.result();
        // 求解器应恢复演示真值 base→camera = (1250, 320, 980) mm。
        QCOMPARE(result["parent"].toString(), QString("base"));
        QVERIFY(qAbs(result["x"].toDouble() - 1250.0) < 1.0);
        QVERIFY(qAbs(result["y"].toDouble() - 320.0) < 1.0);
        QVERIFY(qAbs(result["z"].toDouble() - 980.0) < 1.0);
        QCOMPARE(result["mode"].toString(), QString("demo"));
        QVERIFY(!result["hardwareValidated"].toBool());
    }
    void calibrationHandEyeEyeInHand() {
        calibration.setMounting("eye_in_hand");
        calibration.startHandEyeCalibration();
        for (int i = 0; i < 12; ++i) calibration.addSample();
        calibration.compute();
        QVERIFY(calibration.resultReady());
        const auto result = calibration.result();
        // 眼在手上：求解器应恢复演示真值 flange→camera = (20, -30, 150) mm。
        QCOMPARE(result["parent"].toString(), QString("flange"));
        QCOMPARE(result["child"].toString(), QString("camera"));
        QVERIFY(qAbs(result["x"].toDouble() - 20.0) < 1.0);
        QVERIFY(qAbs(result["y"].toDouble() + 30.0) < 1.0);
        QVERIFY(qAbs(result["z"].toDouble() - 150.0) < 1.0);
        calibration.setMounting("eye_to_hand");
    }
    void calibrationRequiresTargetPose() {
        machine.updateFlangePose(0, 0, 0, 0, 0, 0);
        calibration.startHandEyeCalibration();
        QSignalSpy spy(&calibration, &CalibrationController::calibrationError);
        calibration.addSample();
        QCOMPARE(calibration.sampleCount(), 0);
        QCOMPARE(spy.count(), 1);
        machine.clearFlangePose();
    }
    void calibrationManualInput() {
        calibration.startHandEyeCalibration();
        calibration.addManualHandEyeSample(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12);
        QCOMPARE(calibration.sampleCount(), 1);
        const auto he = calibration.samples().first().toMap();
        QCOMPARE(he["x"].toDouble(), 1.0);
        QCOMPARE(he["c"].toDouble(), 6.0);
        QCOMPARE(he["targetX"].toDouble(), 7.0);
        QCOMPARE(he["targetC"].toDouble(), 12.0);
        QCOMPARE(he["hasTarget"].toBool(), true);
        QCOMPARE(he["real"].toBool(), false);
        QCOMPARE(he["source"].toString(), QString("manual"));

        calibration.startTcpCalibration();
        calibration.addManualSample(1, 2, 3, 4, 5, 6);
        QCOMPARE(calibration.sampleCount(), 1);
        const auto tcp = calibration.samples().first().toMap();
        QCOMPARE(tcp["a"].toDouble(), 4.0);
        QCOMPARE(tcp["z"].toDouble(), 3.0);
        QCOMPARE(tcp["hasTarget"].toBool(), false);
    }
    void cameraVendorSelection() {
        QVERIFY(camera.availableVendors().contains(QString("rvc")));
        camera.setVendor("rvc");
        QTRY_COMPARE(camera.vendor(), QString("rvc"));
        QTRY_VERIFY(!camera.busy());
        // 未编译/不支持的品牌应被拒绝，保持当前品牌。
        camera.setVendor("nonexistent");
        QCOMPARE(camera.vendor(), QString("rvc"));
        QCOMPARE(camera.vendorName("alson"), QString("ALSON"));
        QCOMPARE(camera.vendorName("rvc"), QString("RVC"));
    }
    void tcpRejectsDegenerateAndInconsistentPoses() {
        CalibrationController cal;
        cal.startTcpCalibration();
        const double points[4][3] = {{100,100,100}, {100,-100,-100}, {-100,100,-100}, {-100,-100,100}};
        for (auto &point : points) cal.addManualSample(point[0], point[1], point[2], 0, 0, 0);
        cal.compute();
        QVERIFY(!cal.resultReady()); QVERIFY(!cal.canApply());

        // 独立使用 Qt 旋转构造已知 TCP/接触点，验证完整位姿恢复，而非球面拟合。
        cal.startTcpCalibration();
        const QVector3D tcp(20, -30, 150), contact(500, 100, 300);
        for (int i = 0; i < 8; ++i) {
            const double a = i * 31.0, b = -40.0 + i * 13.0, c = 20.0 + i * 17.0;
            QMatrix4x4 rotation;
            rotation.rotate(a, 0, 0, 1); rotation.rotate(b, 0, 1, 0); rotation.rotate(c, 1, 0, 0);
            const QVector3D position = contact - rotation.mapVector(tcp);
            cal.addManualSample(position.x(), position.y(), position.z(), a, b, c);
        }
        cal.compute();
        QVERIFY(cal.canApply());
        QVERIFY(cal.currentError() < 0.001);
        QVERIFY(qAbs(cal.result()["z"].toDouble() - 150.0) < 0.001);
        QVERIFY(!cal.result()["hardwareValidated"].toBool());
        QCOMPARE(cal.samples().first().toMap()["source"].toString(), QString("manual"));
        cal.addManualSample(900, 900, 900, 45, 45, 45);
        QVERIFY(!cal.resultReady()); QVERIFY(!cal.canApply()); QVERIFY(cal.result().isEmpty());
        QVERIFY(!cal.contactPoint()["valid"].toBool());
        cal.compute();
        QVERIFY(cal.resultReady()); QVERIFY(cal.currentError() > 0.5); QVERIFY(!cal.canApply());
    }
    void calibrationResultInvalidationAndSources() {
        CalibrationController cal;
        cal.startTcpCalibration();
        for (int i = 0; i < 5; ++i) cal.addSample();
        cal.compute(); QVERIFY(cal.canApply());
        cal.apply(); QVERIFY(cal.applied());
        cal.addSample();
        QVERIFY(!cal.applied()); QVERIFY(!cal.resultReady());
        cal.compute(); QVERIFY(cal.canApply());
        cal.removeLastSample(); QVERIFY(!cal.resultReady());
        const int count = cal.sampleCount();
        cal.addManualSample(std::numeric_limits<double>::quiet_NaN(),0,0,0,0,0);
        QCOMPARE(cal.sampleCount(), count);

        cal.startHandEyeCalibration();
        for (int i = 0; i < 12; ++i) cal.addSample();
        const auto generated = cal.samples();
        cal.startHandEyeCalibration();
        for (const auto &value : generated) {
            const auto v = value.toMap();
            cal.addManualHandEyeSample(v["x"].toDouble(),v["y"].toDouble(),v["z"].toDouble(),
                v["a"].toDouble(),v["b"].toDouble(),v["c"].toDouble(),v["targetX"].toDouble(),
                v["targetY"].toDouble(),v["targetZ"].toDouble(),v["targetA"].toDouble(),
                v["targetB"].toDouble(),v["targetC"].toDouble());
        }
        cal.compute(); QVERIFY(cal.resultReady()); QVERIFY(!cal.result()["hardwareValidated"].toBool());
        cal.addManualHandEyeSample(1,2,3,4,5,6,7,8,9,10,11,12);
        QVERIFY(!cal.resultReady()); QVERIFY(cal.result().isEmpty());
        // 反馈接口也仅说明数据来源，不得自行升级为硬件验收。
        MachineController robot;
        CalibrationController feedback(&robot);
        feedback.startTcpCalibration();
        for (int i = 0; i < 5; ++i) {
            cal.startTcpCalibration(); // 下方独立生成演示位姿并经反馈接口输入。
            for (int j = 0; j <= i; ++j) cal.addSample();
            const auto v = cal.samples().last().toMap();
            robot.updateFlangePose(v["x"].toDouble(),v["y"].toDouble(),v["z"].toDouble(),
                                  v["a"].toDouble(),v["b"].toDouble(),v["c"].toDouble());
            feedback.addSample();
        }
        feedback.compute(); QVERIFY(feedback.resultReady());
        QVERIFY(!feedback.result()["hardwareValidated"].toBool());
        QCOMPARE(feedback.samples().first().toMap()["source"].toString(), QString("feedback"));
    }
    void calibrationSessionsAreIndependent() {
        CalibrationController cal(&machine);
        machine.clearFlangePose();
        cal.startTcpCalibration();
        for (int i = 0; i < 5; ++i) cal.addSample();
        cal.compute();
        QVERIFY(cal.tcpResultReady());
        cal.startHandEyeCalibration();
        for (int i = 0; i < 12; ++i) cal.addSample();
        cal.compute();
        QVERIFY(cal.handEyeResultReady());
        // 交替采样/计算不覆盖另一类会话。
        QCOMPARE(cal.tcpSampleCount(), 5);
        QCOMPARE(cal.handEyeSampleCount(), 12);
        QVERIFY(cal.tcpResultReady());
        QVERIFY(cal.handEyeResultReady());
        QVERIFY(!cal.tcpResultSummary().isEmpty());
        QVERIFY(!cal.handEyeResultSummary().isEmpty());
        // 工具变更仅使 TCP 失效，手眼保留。
        cal.notifyDeviceChanged("tool", "tool version changed");
        QVERIFY(!cal.tcpResultReady());
        QVERIFY(cal.handEyeResultReady());
        QCOMPARE(cal.tcpInvalidReason(), QString("tool version changed"));
        cal.startTcpCalibration();
        for (int i = 0; i < 5; ++i) cal.addSample();
        cal.compute();
        QVERIFY(cal.tcpResultReady());
        // 共同设备（基座）变更使两类结果均失效。
        cal.notifyDeviceChanged("base", "robot base changed");
        QVERIFY(!cal.tcpResultReady());
        QVERIFY(!cal.handEyeResultReady());
        QCOMPARE(cal.tcpInvalidReason(), QString("robot base changed"));
        QCOMPARE(cal.handEyeInvalidReason(), QString("robot base changed"));
        // 显式复位只清空当前类型，保留另一类样本。
        cal.startTcpCalibration();
        cal.reset();
        QCOMPARE(cal.tcpSampleCount(), 0);
        QCOMPARE(cal.handEyeSampleCount(), 12);
    }
    void executionInterlocksAndEstopLatch() {
        SafetyController inputs;
        ExecutionController exec;
        exec.startExecution(); QCOMPARE(exec.executionState(), QString("IDLE"));
        exec.setSafetyController(&inputs);
        inputs.updateInputs(true,true,false,true,0,20);
        exec.setDemoPrepared(true); exec.startExecution();
        QCOMPARE(exec.executionState(), QString("IDLE")); // 非演示模式始终禁止。
        inputs.setDemoMode(true);
        exec.startExecution(); QCOMPARE(exec.executionState(), QString("IDLE")); // 未预检。
        for (int fault = 0; fault < 6; ++fault) {
            inputs.updateInputs(true,true,false,true,0,20);
            exec.resetEmergencyStop();
            exec.setDemoPrepared(true); exec.startExecution();
            QCOMPARE(exec.executionState(), QString("RUNNING"));
            exec.pauseExecution();
            if (fault == 5) inputs.raiseAlarm("TEST_ALARM");
            else inputs.updateInputs(fault != 0, fault != 1, fault == 2, fault != 3,
                                     fault == 4 ? 21.0 : 0.0, 20.0);
            QCOMPARE(exec.executionState(), QString("ESTOP"));
            exec.stopExecution(); exec.resumeExecution(); exec.startExecution(); exec.safeRetract();
            QCOMPARE(exec.executionState(), QString("ESTOP"));
            inputs.acknowledgeAlarm("TEST_ALARM");
            if (fault == 5) QVERIFY(!inputs.executionAllowed());
            inputs.updateInputs(true,true,false,true,0,20); inputs.resetAlarms();
            exec.resumeExecution(); QCOMPARE(exec.executionState(), QString("ESTOP"));
            exec.resetEmergencyStop(); exec.startExecution();
            QCOMPARE(exec.executionState(), QString("IDLE")); // 恢复后仍需重新预检。
        }
        exec.setDemoPrepared(true); exec.startExecution();
        inputs.setDemoMode(false); QCOMPARE(exec.executionState(), QString("ESTOP"));
    }
    void rsiRealMotionPermitGating() {
        SafetyController inputs;
        QSignalSpy rejected(&inputs, &SafetyController::realPermitRejected);
        QVERIFY(!inputs.realMotionAllowed());
        // 演示/无效来源不能构造真实许可。
        QVERIFY(!inputs.grantRealMotionPermit("operator", 1, "hash", 1000));
        QVERIFY(!rejected.isEmpty());
        QVERIFY(!inputs.grantRealMotionPermit("demo", 1, "hash", 1000));
        // 缺少绑定会话或档案时拒绝。
        inputs.updateRealInputs(true, true, false, true, 0, 20, true);
        QVERIFY(inputs.hasFreshRealInputs());
        QVERIFY(!inputs.grantRealMotionPermit("operator", 0, "hash", 1000));
        // 有效真实输入 + 许可才允许。
        QVERIFY(inputs.grantRealMotionPermit("operator", 1, "hash", 1000));
        QVERIFY(inputs.realMotionAllowed());
        // 真实输入失效立即撤销许可。
        inputs.updateRealInputs(false, true, false, true, 0, 20, true);
        QVERIFY(!inputs.realMotionAllowed());
        QCOMPARE(inputs.permitRemainingMs(), 0);
        // 报警撤销有效许可。
        inputs.updateRealInputs(true, true, false, true, 0, 20, true);
        QVERIFY(inputs.grantRealMotionPermit("operator", 1, "hash", 1000));
        inputs.raiseAlarm("RSI_TEST");
        QVERIFY(!inputs.realMotionAllowed());
        // 过期后失效。
        SafetyController expiring;
        expiring.updateRealInputs(true, true, false, true, 0, 20, true);
        QVERIFY(expiring.grantRealMotionPermit("operator", 1, "hash", 50));
        QTRY_VERIFY_WITH_TIMEOUT(!expiring.realMotionAllowed(), 1000);
    }
    void machineEkiConnectionAndEnable() {
        EkiSimulator simulator;
        QString error;
        QVERIFY(simulator.listen(0, error));
        simulator.setSessionId(123);
        simulator.setFeedbackIntervalMs(10);
        simulator.setCompleteAfterTicks(1);
        simulator.setJoints({1, -2, 3, -4, 5, -6});
        simulator.setFlange(EkiFlange{100, 200, 300, 10, 20, 30, true});

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("device.yaml");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QStringLiteral(R"(robot:
  ip: "127.0.0.1"
  port: 54600
  protocol: "eki"
  heartbeat_ms: 100
  eki:
    enabled: true
    profile_name: "test-profile"
    protocol_version: "1"
    host: "127.0.0.1"
    port: %1
    connect_timeout_ms: 1000
    feedback_timeout_ms: 300
    command_timeout_ms: 1000
    max_message_bytes: 65536
    session_id: 123
    robot_model: "KR210-R2700-2"
    profile_hash: "test-hash"
)").arg(simulator.port()).toUtf8());
        file.close();

        MachineController machine;
        machine.loadConfiguration(path);
        QCOMPARE(machine.protocol(), QString("eki"));
        QSignalSpy errors(&machine, &MachineController::robotError);
        machine.connectToRobot();
        QTRY_VERIFY_WITH_TIMEOUT(machine.isEkiConnected(), 3000);
        QVERIFY(machine.isConnected());
        QTRY_VERIFY(machine.feedbackValid());
        QCOMPARE(machine.feedbackSource(), QString("eki"));
        QCOMPARE(machine.jointFeedback().value("source").toString(), QString("eki"));
        QVERIFY(machine.flangePose().value("valid").toBool());
        QVERIFY(qAbs(machine.flangePose().value("x").toDouble() - 100.0) < 1e-9);

        machine.enableRobot();
        QTRY_COMPARE_WITH_TIMEOUT(machine.robotState(), QString("ENABLED"), 3000);
        QCOMPARE(simulator.commandCount(QStringLiteral("hmi-1")), 1);
        machine.disableRobot();
        QTRY_COMPARE_WITH_TIMEOUT(machine.robotState(), QString("DISABLED"), 3000);
        QCOMPARE(simulator.commandCount(QStringLiteral("hmi-2")), 1);

        machine.disconnectRobot();
        QTRY_COMPARE_WITH_TIMEOUT(machine.ekiState(), QString("DISCONNECTED"), 3000);
        QVERIFY(!machine.feedbackValid());
        QVERIFY(errors.isEmpty());
    }
    void machineEkiDisabledByDefault() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("device.yaml");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"(robot:
  ip: "127.0.0.1"
  port: 54600
  protocol: "eki"
  eki:
    enabled: false
    host: "127.0.0.1"
    port: 54600
)");
        file.close();

        MachineController machine;
        machine.loadConfiguration(path);
        QSignalSpy errors(&machine, &MachineController::robotError);
        machine.connectToRobot();
        QVERIFY(!machine.isEkiConnected());
        QVERIFY(!machine.isConnected());
        QVERIFY(!errors.isEmpty());
        QCOMPARE(errors.last().at(0).toString(), QString("EKI_CONFIG_INVALID"));
    }
    void safetyAlarmConfigurationAndLevels() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString alarmPath = dir.filePath("alarm.yaml");
        QFile alarm(alarmPath);
        QVERIFY(alarm.open(QIODevice::WriteOnly));
        alarm.write(R"(levels:
  - INFO
  - HINT
  - WARNING
  - SEVERE
  - EMERGENCY
alarms:
  - code: "W-TEST-001"
    level: "WARNING"
    title: "测试警告"
    detail: "非阻断警告"
    suggestion: "观察即可"
  - code: "E-TEST-001"
    level: "SEVERE"
    title: "测试严重报警"
    detail: "阻断执行"
    suggestion: "排查后复位"
  - code: "BAD-LEVEL"
    level: "CRITICAL"
    title: "非法等级"
    detail: "应被跳过"
    suggestion: "无"
)");
        alarm.close();

        SafetyController safety;
        safety.setDemoMode(true);
        safety.loadAlarmDefinitions(alarmPath);
        QVERIFY(safety.alarmConfigLoaded());

        QSignalSpy alarms(&safety, &SafetyController::newAlarm);
        safety.raiseAlarm("W-TEST-001");
        QCOMPARE(alarms.count(), 1);
        QCOMPARE(safety.safetyLevel(), QString("WARNING"));
        QVERIFY(safety.executionAllowed()); // WARNING 不阻断执行

        safety.raiseAlarm("E-TEST-001");
        QCOMPARE(safety.safetyLevel(), QString("SEVERE"));
        QVERIFY(!safety.executionAllowed());
        QVERIFY(safety.safetyBlockReason().contains("E-TEST-001"));

        // 确认只标记已读，报警保持活动并继续阻断。
        safety.acknowledgeAlarm("E-TEST-001");
        QVERIFY(safety.activeAlarms().contains("E-TEST-001"));
        QVERIFY(!safety.executionAllowed());
        const QVariantList details = safety.activeAlarmDetails();
        bool acknowledged = false;
        for (const QVariant &entry : details) {
            const QVariantMap map = entry.toMap();
            if (map["code"].toString() == "E-TEST-001")
                acknowledged = map["acknowledged"].toBool();
        }
        QVERIFY(acknowledged);

        safety.resetAlarms();
        QCOMPARE(safety.activeAlarms().size(), 0);
        QCOMPARE(safety.safetyLevel(), QString("DEMO"));
        QVERIFY(safety.executionAllowed());

        // 未定义/非法等级定义按 SEVERE 处理，不得静默忽略。
        safety.raiseAlarm("UNKNOWN-CODE");
        QCOMPARE(safety.safetyLevel(), QString("SEVERE"));
        safety.resetAlarms();
        safety.raiseAlarm("BAD-LEVEL");
        QCOMPARE(safety.safetyLevel(), QString("SEVERE"));
        safety.resetAlarms();

        SafetyController missing;
        missing.setDemoMode(true);
        missing.loadAlarmDefinitions(dir.filePath("missing.yaml"));
        QVERIFY(!missing.alarmConfigLoaded());
        missing.raiseAlarm("ANY");
        QCOMPARE(missing.safetyLevel(), QString("SEVERE"));
    }
    void safetyInputsAndBlockReasons() {
        SafetyController safety;
        safety.setDemoMode(true);
        QVERIFY(safety.executionAllowed());
        QVERIFY(safety.safetyBlockReason().isEmpty());

        safety.setSafetyDoorClosed(false);
        QCOMPARE(safety.safetyBlockReason(), QString("安全门未关闭"));
        QVERIFY(!safety.executionAllowed());
        safety.setSafetyDoorClosed(true);
        QVERIFY(safety.executionAllowed());

        safety.setEstopReleased(false);
        QCOMPARE(safety.safetyBlockReason(), QString("急停未释放"));
        safety.setEstopReleased(true);
        safety.setTeachModeActive(true);
        QCOMPARE(safety.safetyBlockReason(), QString("示教模式激活"));
        safety.setTeachModeActive(false);
        QVERIFY(safety.executionAllowed());

        // 通信中断与力超限自动产生配置中的报警，恢复后需显式复位。
        safety.setCommunicationOk(false);
        QVERIFY(safety.activeAlarms().contains("E-ROBOT-001"));
        QCOMPARE(safety.safetyBlockReason(), QString("机械臂通信中断"));
        safety.setCommunicationOk(true);
        QVERIFY(!safety.executionAllowed());
        safety.resetAlarms();
        QVERIFY(safety.executionAllowed());

        safety.setForceInput(21.0, 20.0);
        QVERIFY(safety.activeAlarms().contains("E-FORCE-003"));
        QCOMPARE(safety.safetyLevel(), QString("SEVERE"));
        safety.setForceInput(0.0, 20.0);
        QVERIFY(!safety.executionAllowed());
        safety.resetAlarms();
        QVERIFY(safety.executionAllowed());
    }
    void safetyEstopNotifiesAndLatches() {
        SafetyController safety;
        ExecutionController execution;
        execution.setSafetyController(&safety);
        safety.setDemoMode(true);
        safety.updateInputs(true, true, false, true, 0.0, 20.0);
        execution.setDemoPrepared(true);
        execution.startExecution();
        QCOMPARE(execution.executionState(), QString("RUNNING"));

        // 执行层主动急停：进入安全通道并锁存，需恢复输入 + 显式复位。
        execution.emergencyStop();
        QCOMPARE(execution.executionState(), QString("ESTOP"));
        QVERIFY(!safety.isEstopReleased());
        QVERIFY(safety.activeAlarms().contains("E-ESTOP-001"));
        execution.resetEmergencyStop();
        QCOMPARE(execution.executionState(), QString("ESTOP"));
        safety.setEstopReleased(true);
        safety.resetAlarms();
        QVERIFY(safety.executionAllowed());
        execution.resetEmergencyStop();
        QCOMPARE(execution.executionState(), QString("IDLE"));

        // 安全联锁导致的停止不回写急停输入，也不产生虚假急停报警。
        execution.setDemoPrepared(true);
        execution.startExecution();
        QCOMPARE(execution.executionState(), QString("RUNNING"));
        safety.setSafetyDoorClosed(false);
        QCOMPARE(execution.executionState(), QString("ESTOP"));
        QVERIFY(safety.isEstopReleased());
        QVERIFY(!safety.activeAlarms().contains("E-ESTOP-001"));
        safety.setSafetyDoorClosed(true);
        execution.resetEmergencyStop();
        QCOMPARE(execution.executionState(), QString("IDLE"));
    }
    void safetyRealInputFreshness() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("device.yaml");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"(safety:
  input_timeout_ms: 100
  monitor_interval_ms: 50
  communication_alarm_code: "E-ROBOT-001"
  force_alarm_code: "E-FORCE-003"
  estop_alarm_code: "E-ESTOP-001"
)");
        file.close();

        SafetyController safety;
        safety.loadConfiguration(path);
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(safety.hasFreshRealInputs());
        QVERIFY(safety.grantRealMotionPermit("operator", 1, "hash", 1000));
        QVERIFY(safety.realMotionAllowed());
        QTRY_VERIFY_WITH_TIMEOUT(!safety.realMotionAllowed(), 2000);
        QVERIFY(!safety.hasFreshRealInputs());

        // 重新提供新鲜输入后可再次申请许可。
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(safety.hasFreshRealInputs());
        QVERIFY(safety.grantRealMotionPermit("operator", 2, "hash", 1000));
        QVERIFY(safety.realMotionAllowed());
    }
    void workflowSafetyLossRevokesPreview() {
        prepareDemo(); workflow.startDemo(); execution.pauseExecution();
        safety.updateInputs(false,true,false,true,0,20);
        QCOMPARE(execution.executionState(), QString("ESTOP"));
        QCOMPARE(workflow.currentStep(), 0);
        safety.updateInputs(true,true,false,true,0,20);
        execution.resumeExecution(); QCOMPARE(execution.executionState(), QString("ESTOP"));
        workflow.restart(); QCOMPARE(execution.executionState(), QString("IDLE"));
        execution.startExecution(); QCOMPARE(execution.executionState(), QString("IDLE"));
    }
    void cameraSerialLifecycleAndParameters() {
        QSettings().setValue("camera/vendor", "rvc");
        auto probe = std::make_shared<CameraProbe>();
        CameraController cam([probe](const QString &vendor) {
            return std::unique_ptr<ICameraBackend>(new ProbeBackend(probe, vendor));
        }, {"rvc", "alson"});
        QSignalSpy frames(&cam, &CameraController::captureCompleted);
        QSignalSpy errors(&cam, &CameraController::cameraError);
        probe->blockConnect = true;
        cam.connectCamera(); QTRY_COMPARE(probe->connects.load(), 1);
        cam.setVendor("alson");
        QVERIFY(cam.busy()); QCOMPARE(cam.cameraState(), QString("DISCONNECTING"));
        QCOMPARE(probe->destroyed.load(), 0);
        probe->gate.release();
        QTRY_VERIFY(!cam.busy()); QCOMPARE(cam.vendor(), QString("alson"));
        QVERIFY(!cam.isConnected()); QCOMPARE(probe->destroyed.load(), 1);
        probe->blockConnect = false;
        cam.connectCamera(); QTRY_VERIFY(cam.isConnected());
        cam.setExposureTime(30000); cam.setGain(2.0);
        cam.triggerCapture(); QTRY_COMPARE(frames.count(), 1);
        QCOMPARE(probe->exposure.load(), 30000); QCOMPARE(probe->gain.load(), 2.0);
        QVERIFY(cam.parametersApplied());
        probe->failExposure = true;
        cam.triggerCapture(); QTRY_VERIFY(!cam.busy());
        QCOMPARE(frames.count(), 1); QCOMPARE(probe->captures.load(), 1);
        QVERIFY(!cam.parametersApplied()); QVERIFY(!errors.isEmpty());
        probe->failExposure = false; probe->blockCapture = true;
        cam.triggerCapture(); QTRY_COMPARE(probe->captures.load(), 2);
        const int oldErrors = errors.count();
        cam.loadPointCloud("ignored"); cam.savePointCloud("ignored");
        QCOMPARE(errors.count(), oldErrors + 2);
        cam.setVendor("rvc");
        QCOMPARE(probe->destroyed.load(), 1);
        probe->gate.release(); QTRY_VERIFY(!cam.busy());
        QCOMPARE(cam.vendor(), QString("rvc")); QCOMPARE(frames.count(), 1);
        QCOMPARE(cam.pointCloudCount(), 0); QCOMPARE(probe->overlap.load(), 0);
        // 后台异常应回到可操作状态并发出错误，不穿过 UI 线程。
        probe->throwLoad = true;
        cam.loadPointCloud("ignored"); QTRY_VERIFY(!cam.busy());
        QCOMPARE(probe->overlap.load(), 0);
        const int exposure = cam.exposureTime();
        cam.setExposureTime(1500); QCOMPARE(cam.exposureTime(), exposure);
        // 正常断开立即返回，完成后不能由旧连接结果重新变成已连接。
        probe->blockConnect = true;
        const int connects = probe->connects.load();
        cam.connectCamera(); QTRY_COMPARE(probe->connects.load(), connects + 1);
        cam.disconnectCamera(); QVERIFY(cam.busy());
        probe->gate.release(); QTRY_VERIFY(!cam.busy()); QVERIFY(!cam.isConnected());
    }
    void themeTokensAndContrast() {
        ThemeProvider theme;
        QCOMPARE(theme.bgCanvas(), QColor("#050A10"));
        QCOMPARE(theme.bgCardTop(), QColor("#0E1A2B"));
        QCOMPARE(theme.bgCardBottom(), QColor("#08111C"));
        QCOMPARE(theme.bgSlot(), QColor("#060D16"));
        QCOMPARE(theme.primaryCyan(), QColor("#00E5FF"));
        QCOMPARE(theme.successGreen(), QColor("#00FF9D"));
        QCOMPARE(theme.warningAmber(), QColor("#FFB020"));
        QCOMPARE(theme.dangerRed(), QColor("#FF4D4F"));
        QCOMPARE(theme.borderMuted(), QColor("#162C46"));
        QCOMPARE(theme.primaryCyanSoft().alpha(), 0x26);
        QCOMPARE(theme.primaryCyanBorder().alpha(), 0x73);
        QCOMPARE(theme.successGreenBorder().alpha(), 0x73);
        QCOMPARE(theme.dangerRedSoft().alpha(), 0x26);
        QCOMPARE(theme.bgMain(), theme.bgCanvas());
        QCOMPARE(theme.bgPanel1(), theme.bgCardTop());
        QCOMPARE(theme.bgPanel2(), theme.bgSlot());
        QCOMPARE(theme.textPrimary(), theme.textTitle());
        QVERIFY(theme.bgCanvas() != QColor("#000000"));
        QVERIFY(theme.textTitle() != QColor("#FFFFFF"));
        QCOMPARE(theme.space4(), 4);
        QCOMPARE(theme.space8(), 8);
        QCOMPARE(theme.space12(), 12);
        QCOMPARE(theme.space16(), 16);
        QCOMPARE(theme.space24(), 24);
        QCOMPARE(theme.space32(), 32);
        QCOMPARE(theme.heightTopBar(), 48);
        QCOMPARE(theme.heightStatusBar(), 56);
        QCOMPARE(theme.heightPanelHeader(), 36);
        QCOMPARE(theme.heightControl(), 32);
        QCOMPARE(theme.heightControlPrimary(), 36);
        QCOMPARE(theme.fontSizeMetric(), 22);
        QCOMPARE(theme.fontSizeUnit(), 11);

        QVERIFY(contrastRatio(theme.textBody(), theme.bgCardTop()) >= 4.5);
        QVERIFY(contrastRatio(theme.textBody(), theme.bgCanvas()) >= 4.5);
        QVERIFY(contrastRatio(theme.textTitle(), theme.bgCanvas()) >= 7.0);
    }
    void qmlUsesDesignTokens() {
        const QString qmlRoot = QStringLiteral(SANDING_PROJECT_ROOT) + QStringLiteral("/sanding_ui/qml");
        QVERIFY2(QDir(qmlRoot).exists(), qPrintable(qmlRoot));
        const QRegularExpression hexPattern(QStringLiteral("#[0-9A-Fa-f]{6,8}"));
        const QRegularExpression spacingPattern(
            QStringLiteral("\\b(margins|spacing|leftMargin|rightMargin|topMargin|bottomMargin|rowSpacing|columnSpacing|padding)\\s*:\\s*([0-9]+)(?![0-9])"));
        const QSet<int> allowed{0, 4, 8, 12, 16, 24, 32};
        QStringList violations;
        QDirIterator it(qmlRoot, {"*.qml"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QStringList lines = QString::fromUtf8(file.readAll()).split('\n');
            for (int i = 0; i < lines.size(); ++i) {
                if (hexPattern.match(lines.at(i)).hasMatch())
                    violations.append(QStringLiteral("%1:%2 裸色值").arg(path).arg(i + 1));
                auto match = spacingPattern.match(lines.at(i));
                if (match.hasMatch()) {
                    const int value = match.captured(2).toInt();
                    if (!allowed.contains(value))
                        violations.append(QStringLiteral("%1:%2 间距 %3 不在 4/8/12/16/24/32")
                                              .arg(path).arg(i + 1).arg(value));
                }
            }
        }
        QVERIFY2(violations.isEmpty(), qPrintable(violations.join('\n')));
    }
    void configPriorityAndDeviceParameters() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("device.yaml");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"(robot:
  ip: "10.1.2.3"
  port: 12345
  protocol: "rsi"
  heartbeat_ms: 250
force_sensor:
  ip: "10.1.2.4"
  port: 4000
  target_force_n: 12.5
  max_force_n: 40
spindle:
  rpm: 9000
  min_rpm: 1000
  max_rpm: 12000
sanding:
  path_type: "contour"
  tool_diameter_mm: 120
  overlap_ratio: 40
  path_spacing_mm: 60
  sanding_speed_mm_s: 55
  tool_tilt_deg: 7
  normal_offset_mm: 2
)");
        file.close();

        MachineController robot;
        robot.loadConfiguration(path);
        QCOMPARE(robot.ipAddress(), QString("10.1.2.3"));
        QCOMPARE(robot.port(), 12345);
        QCOMPARE(robot.protocol(), QString("rsi"));

        ForceController force;
        force.loadConfiguration(path);
        QCOMPARE(force.sensorIp(), QString("10.1.2.4"));
        QCOMPARE(force.sensorPort(), 4000);
        QVERIFY(qAbs(force.targetForce() - 12.5) < 1e-9);
        QVERIFY(qAbs(force.maxForce() - 40.0) < 1e-9);

        PlanningController plan;
        plan.loadConfiguration(path);
        QCOMPARE(plan.pathType(), QString("contour"));
        QVERIFY(qAbs(plan.toolDiameter() - 120.0) < 1e-9);
        QVERIFY(qAbs(plan.overlapRatio() - 40.0) < 1e-9);
        QVERIFY(qAbs(plan.pathSpacing() - 60.0) < 1e-9);
        QVERIFY(qAbs(plan.sandingSpeed() - 55.0) < 1e-9);
        QVERIFY(qAbs(plan.toolTiltAngle() - 7.0) < 1e-9);
        QVERIFY(qAbs(plan.normalOffset() - 2.0) < 1e-9);
        QCOMPARE(plan.spindleSpeed(), 9000.0);
        // 力值以 force_sensor 段为单一来源。
        QVERIFY(qAbs(plan.targetForce() - 12.5) < 1e-9);
        QVERIFY(qAbs(plan.maxForce() - 40.0) < 1e-9);

        // 优先级：环境变量 > QSettings > YAML。
        qputenv("SANDING_ROBOT_IP", "10.9.9.9");
        robot.loadConfiguration(path);
        QCOMPARE(robot.ipAddress(), QString("10.9.9.9"));
        qunsetenv("SANDING_ROBOT_IP");
        QSettings().setValue("device/robot/ip", "10.8.8.8");
        robot.loadConfiguration(path);
        QCOMPARE(robot.ipAddress(), QString("10.8.8.8"));
        QSettings().remove("device/robot/ip");
        robot.loadConfiguration(path);
        QCOMPARE(robot.ipAddress(), QString("10.1.2.3"));
    }
    void configValidationAndFallback() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString devicePath = dir.filePath("device.yaml");
        QFile device(devicePath);
        QVERIFY(device.open(QIODevice::WriteOnly));
        device.write(R"(robot:
  ip: "999.1.1.1"
  port: 70000
force_sensor:
  max_force_n: -1
  target_force_n: 500
spindle:
  rpm: 90000
  min_rpm: 5000
  max_rpm: 1000
sanding:
  tool_diameter_mm: 0
  overlap_ratio: 120
  tool_tilt_deg: 200
)");
        device.close();

        MachineController robot;
        const QString previousIp = robot.ipAddress();
        const int previousPort = robot.port();
        robot.loadConfiguration(devicePath);
        // 非法地址/端口被拒绝，保留此前有效值。
        QCOMPARE(robot.ipAddress(), previousIp);
        QCOMPARE(robot.port(), previousPort);

        ForceController force;
        force.loadConfiguration(devicePath);
        QVERIFY(qAbs(force.maxForce() - 80.0) < 1e-9);
        QVERIFY(qAbs(force.targetForce() - 30.0) < 1e-9);
        QSignalSpy forceErrors(&force, &ForceController::forceError);
        force.setTargetForce(-1.0);
        QCOMPARE(forceErrors.count(), 1);
        QVERIFY(force.targetForce() >= 0.0);

        PlanningController plan;
        plan.loadConfiguration(devicePath);
        QVERIFY(qAbs(plan.toolDiameter() - 80.0) < 1e-9);
        QVERIFY(qAbs(plan.overlapRatio() - 35.0) < 1e-9);
        QVERIFY(qAbs(plan.toolTiltAngle() - 5.0) < 1e-9);
        QCOMPARE(plan.spindleSpeed(), 6000.0);
        QSignalSpy planningErrors(&plan, &PlanningController::planningError);
        plan.setSpindleSpeed(70000.0);
        QCOMPARE(planningErrors.count(), 1);
        plan.setToolDiameter(-5.0);
        QCOMPARE(planningErrors.count(), 2);

        const QString uiPath = dir.filePath("ui.yaml");
        QFile ui(uiPath);
        QVERIFY(ui.open(QIODevice::WriteOnly));
        ui.write(R"(designWidth: 10
designHeight: 10
minScale: 3.0
maxScale: 0.5
theme: ""
fontFamily: ""
pointCloudPointSize: 99
curveRefreshHz: 0
)");
        ui.close();
        UiMetricsProvider metrics;
        metrics.loadConfiguration(uiPath);
        QCOMPARE(metrics.designWidth(), 1280);
        QCOMPARE(metrics.designHeight(), 800);
        QVERIFY(qAbs(metrics.minScale() - 0.75) < 1e-9);
        QVERIFY(qAbs(metrics.maxScale() - 1.6) < 1e-9);
        QCOMPARE(metrics.themeName(), QString("dark"));
        QVERIFY(qAbs(metrics.pointCloudPointSize() - 2.0) < 1e-9);
        QCOMPARE(metrics.curveRefreshHz(), 20);
    }
    void configUiMetricsAndNameWhitelist() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QStringList installedFonts = QFontDatabase().families();
        QVERIFY(!installedFonts.isEmpty());
        const QString uiFont = installedFonts.value(0);
        const QString monoFont = installedFonts.value(1, uiFont);
        const QString uiPath = dir.filePath("ui.yaml");
        QFile ui(uiPath);
        QVERIFY(ui.open(QIODevice::WriteOnly));
        ui.write(QStringLiteral(R"(designWidth: 1600
designHeight: 900
minScale: 0.8
maxScale: 2.0
theme: "dark"
fontFamily: "%1"
fontFamilyMono: "%2"
pointCloudPointSize: 3
trajectoryLineWidth: 4
curveRefreshHz: 30
)").arg(uiFont, monoFont).toUtf8());
        ui.close();
        UiMetricsProvider metrics;
        metrics.loadConfiguration(uiPath);
        QCOMPARE(metrics.designWidth(), 1600);
        QCOMPARE(metrics.designHeight(), 900);
        QVERIFY(qAbs(metrics.minScale() - 0.8) < 1e-9);
        QVERIFY(qAbs(metrics.maxScale() - 2.0) < 1e-9);
        QCOMPARE(metrics.fontFamily(), uiFont);
        QCOMPARE(metrics.fontFamilyMono(), monoFont);
        QVERIFY(qAbs(metrics.pointCloudPointSize() - 3.0) < 1e-9);
        QVERIFY(qAbs(metrics.trajectoryLineWidth() - 4.0) < 1e-9);
        QCOMPARE(metrics.curveRefreshHz(), 30);
        QVERIFY(qAbs(metrics.computeScale(1600, 900) - 1.0) < 1e-9);

        RecipeManager recipes;
        QSignalSpy recipeErrors(&recipes, &RecipeManager::recipeError);
        recipes.saveRecipe("../evil", QJsonObject());
        QCOMPARE(recipeErrors.count(), 1);
        QVERIFY(!recipes.recipeNames().contains("../evil"));
        recipes.saveRecipe("recipe_ok-1", QJsonObject());
        QVERIFY(recipes.recipeNames().contains("recipe_ok-1"));
        QFile saved(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                    + "/recipes/recipe_ok-1.json");
        QVERIFY(saved.exists());
        recipes.deleteRecipe("recipe_ok-1");
        QVERIFY(!recipes.recipeNames().contains("recipe_ok-1"));

        TaskManager tasks;
        QSignalSpy taskErrors(&tasks, &TaskManager::taskError);
        tasks.resumeTask("../bad");
        QCOMPARE(taskErrors.count(), 1);
        tasks.resumeTask("TASK-abc_1");
        QCOMPARE(tasks.taskId(), QString("TASK-abc_1"));
        tasks.newTask("工件A", "操作员");
        QVERIFY(tasks.taskId().startsWith("TASK-"));
        const int before = taskErrors.count();
        tasks.newTask(QString(80, 'x'), "操作员");
        QCOMPARE(taskErrors.count(), before + 1);
    }
    void uiLayouts() {
        ForceController force; RecipeManager recipes; Logger logger;
        ThemeProvider theme; UiMetricsProvider metrics;
        RsiTrajectoryController rsi(&machine, &safety);
        QQmlApplicationEngine engine;
        auto *ctx = engine.rootContext();
        ctx->setContextProperty("MachineController", &machine);
        ctx->setContextProperty("CameraController", &camera);
        ctx->setContextProperty("PerceptionController", &perception);
        ctx->setContextProperty("PlanningController", &planning);
        ctx->setContextProperty("ExecutionController", &execution);
        ctx->setContextProperty("SafetyController", &safety);
        ctx->setContextProperty("TaskManager", &task);
        ctx->setContextProperty("ForceController", &force);
        ctx->setContextProperty("RecipeManager", &recipes);
        ctx->setContextProperty("Logger", &logger);
        ctx->setContextProperty("Theme", &theme);
        ctx->setContextProperty("UiMetrics", &metrics);
        ctx->setContextProperty("WorkflowController", &workflow);
        ctx->setContextProperty("CalibrationController", &calibration);
        ctx->setContextProperty("RsiTrajectoryController", &rsi);
        QStringList warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, this, [&warnings](const QList<QQmlError> &errors) {
            for (const auto &error : errors) warnings.append(error.toString());
        });
        engine.load(QUrl("qrc:/qml/App.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->setPersistentOpenGLContext(true);
        window->setPersistentSceneGraph(true);
        auto *panel = window->findChild<QQuickItem *>("workflowPanel");
        auto *nav = window->findChild<QObject *>("sideNavigation");
        auto *tabs = window->findChild<QObject *>("calibrationTabs");
        auto *topBar = window->findChild<QQuickItem *>("topStatusBar");
        auto *alarmBar = window->findChild<QQuickItem *>("alarmBar");
        const auto pageHeaders = window->findChildren<QQuickItem *>("pageHeader");
        QVERIFY(panel && nav && tabs && topBar && alarmBar);
        QVERIFY(!pageHeaders.isEmpty());
        // 设备标定页固定四个独立标签：相机 / 机械臂标定 / 机械臂控制 / 参数面板。
        QCOMPARE(tabs->property("count").toInt(), 4);
        const QString shots = qEnvironmentVariable("SANDING_TEST_SCREENSHOTS");
        if (!shots.isEmpty()) QDir().mkpath(shots);
        for (const QSize size : {QSize(1024,640), QSize(1280,800), QSize(1920,1080)}) {
            // 先等待窗口暴露，避免首帧仍使用初始 1280×800 尺寸。
            QVERIFY(QTest::qWaitForWindowExposed(window));
            window->resize(size);
            QTRY_COMPARE(window->width(), size.width());
            QTRY_COMPARE(window->height(), size.height());
            QTRY_COMPARE(metrics.uiScale(), metrics.computeScale(size.width(), size.height()));
            QCOMPARE(qRound(topBar->height()), qRound(48 * metrics.uiScale()));
            QCOMPARE(qRound(alarmBar->height()), qRound(56 * metrics.uiScale()));
            for (auto *header : pageHeaders) {
                if (!header->isVisible())
                    continue;
                QVERIFY(qAbs(qRound(header->height()) - qRound(36 * metrics.uiScale())) <= 1);
            }
            QTest::qWait(300);
            for (int page = 0; page < 8; ++page) {
                nav->setProperty("currentIndex", page);
                QTest::qWait(200);
                QVERIFY(panel->isVisible());
                const QPointF corner = panel->mapToScene(QPointF());
                QVERIFY(corner.x() > size.width() / 2);
                QVERIFY(corner.x() + panel->width() <= size.width() + 1);
                QVERIFY(corner.y() + panel->height() <= size.height());
                for (const auto &name : {"refreshWorkflow", "backWorkflow", "restartWorkflow"}) {
                    auto *button = panel->findChild<QQuickItem *>(name);
                    QVERIFY(button && button->isVisible());
                    const auto pos = button->mapToItem(panel, QPointF());
                    QVERIFY(pos.x() >= 0 && pos.y() >= 0);
                    QVERIFY(pos.x() + button->width() <= panel->width() + 1);
                    QVERIFY(pos.y() + button->height() <= panel->height() + 1);
                }
                if (!shots.isEmpty()) {
                    QVERIFY(window->screen()->grabWindow(window->winId()).save(shots + QString("/%1-page%2.png").arg(size.width()).arg(page)));
                }
                if (page == 1) {
                    tabs->setProperty("currentIndex", 1);
                    QTest::qWait(100);
                    if (!shots.isEmpty()) QVERIFY(window->screen()->grabWindow(window->winId()).save(shots + QString("/%1-parameters.png").arg(size.width())));
                    tabs->setProperty("currentIndex", 0);
                    // 回归：手眼标定对话框打开后步骤面板不得塌缩导致内容溢出。
                    auto *dialog = window->findChild<QObject *>("calibrationDialog");
                    QVERIFY(dialog);
                    calibration.startHandEyeCalibration();
                    dialog->setProperty("visible", true);
                    auto *steps = window->findChild<QQuickItem *>("calibrationSteps");
                    QVERIFY(steps);
                    QTRY_VERIFY(steps->height() > 150);
                    // 法兰位姿与标定板位姿标签等宽，保证两行输入框横向对齐。
                    auto *flangeLabel = window->findChild<QQuickItem *>("flangePoseLabel");
                    auto *targetLabel = window->findChild<QQuickItem *>("targetPoseLabel");
                    QVERIFY(flangeLabel && targetLabel);
                    QCOMPARE(qRound(flangeLabel->width()), qRound(targetLabel->width()));
                    QCOMPARE(qRound(flangeLabel->mapToScene(QPointF()).x()),
                             qRound(targetLabel->mapToScene(QPointF()).x()));
                    // 输入面板按内容自适应高度：手眼两行、TCP 一行，均不得裁切输入框。
                    auto *inputPanel = window->findChild<QQuickItem *>("calibrationInputPanel");
                    QVERIFY(inputPanel);
                    QTRY_VERIFY(inputPanel->height() > 90 * metrics.uiScale());
                    calibration.startTcpCalibration();
                    QTest::qWait(100);
                    QTRY_VERIFY(inputPanel->height() > 48 * metrics.uiScale());
                    calibration.startHandEyeCalibration();
                    QTest::qWait(100);
                    dialog->setProperty("visible", false);
                    QTest::qWait(50);
                }
            }
        }
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        window->close();
    }
};
int main(int argc, char **argv) {
    // Qt 5.15 Scene3D 隐藏/切换时使用 basic 循环，避免渲染线程等待造成画面冻结。
    if (qEnvironmentVariableIsEmpty("QSG_RENDER_LOOP")) qputenv("QSG_RENDER_LOOP", "basic");
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    // Qt3D 的核心着色器需要 OpenGL 3.2，上下文格式必须在创建窗口前指定。
    QSurfaceFormat format;
    format.setVersion(3, 2);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
    // 测试配置与缓存隔离，不修改操作者的 QSettings。
    QTemporaryDir settingsRoot;
    qputenv("XDG_CONFIG_HOME", settingsRoot.path().toUtf8());
    qputenv("XDG_CACHE_HOME", settingsRoot.path().toUtf8());
    qputenv("XDG_DATA_HOME", settingsRoot.path().toUtf8());
    QGuiApplication app(argc, argv);
    app.setOrganizationName("SandingTeamTests");
    app.setApplicationName("workflow-tests");
    qmlRegisterType<StepGeometry>("SandingUi.Geometry", 1, 0, "StepGeometry");
    WorkflowTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_workflow.moc"
