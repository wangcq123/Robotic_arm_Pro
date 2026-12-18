#include <QtTest>
#include <QElapsedTimer>
#include <QCryptographicHash>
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
#include <QWheelEvent>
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
#include "sanding_ui/offline_controller.h"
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
    BackendPointCloud cloud;
    BackendImage image;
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
    bool capture(BackendImage &image, BackendPointCloud &cloud, QString &) override {
        Call call(*probe); ++probe->captures;
        image = probe->image;
        if (probe->blockCapture) probe->gate.tryAcquire(1, 3000);
        if (!probe->cloud.xyz.empty()) cloud = probe->cloud;
        else { cloud.xyz = {0, 0, 100}; cloud.width = cloud.height = cloud.validCount = 1; }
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
    void prepareInspection(PerceptionController &per) {
        QVERIFY(per.setStageParameters(0,{{"sourceConfirmed",true},{"sourceFrame","test_source"}}));
        QVERIFY(per.setStageParameters(2,{{"statisticalEnabled",false}}));
        QVERIFY(per.setStageParameters(3,{{"fixtureConfirmed",true}}));
        QVERIFY(per.setStageParameters(4,{{"normalK",3},{"normalRadiusMm",10}}));
        QVERIFY(per.setStageParameters(5,{{"referenceDefined",true},{"referenceMinX",0},{"referenceMaxX",2},
            {"referenceMinY",0},{"referenceMaxY",2},{"referenceZ",100},{"referenceCellMm",2},{"minNormalRatio",0.0},{"maxResidualMm",2}}));
        per.startStage(0,true); QTRY_VERIFY_WITH_TIMEOUT(!per.busy(),10000);
        QVERIFY2(per.canConfirmPlanning(),qPrintable(per.statusMessage()));
    }
    void prepareDemo() {
        loadCloud();
        prepareInspection(perception);
        workflow.confirmRegion();
        QTRY_COMPARE(workflow.currentStep(), 3);
        workflow.generateDemoTrajectory();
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
        file.write("ply\nformat ascii 1.0\nelement vertex 4\nproperty double x\nproperty double y\nproperty double z\nend_header\n0 0 100\n1 0 100\n0 1 100\n1 1 101\n");
    }
    void init() {
        QTRY_VERIFY(!camera.busy());
        QTRY_VERIFY(!perception.busy());
        safety.setDemoMode(true);
        // 每个用例独立：恢复演示安全输入并清除上一用例可能锁存的报警/急停。
        safety.updateInputs(true, true, false, true, 0.0, 1.0);
        safety.resetAlarms();
        execution.resetEmergencyStop();
        execution.stopExecution();
        workflow.restart();
    }
    void offlinePreviewRejectsMissingInput() {
        PlanningController controller;
        QVERIFY(!controller.runOfflinePreview(QUrl::fromLocalFile(temp.filePath("missing-preview.json")).toString()));
        QVERIFY(!controller.offlinePreviewBusy());
        QVERIFY(!controller.offlinePreviewResult().value("ok").toBool());
        QVERIFY(!controller.offlinePreviewStatus().isEmpty());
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
        for (int i = 0; i < 4; ++i) calibration.addDemoSample();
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
        // 四点法只解位置：姿态必须显式标注不可用，不能把占位 0 当作真实姿态。
        QVERIFY(!result["orientationAvailable"].toBool());
        QVERIFY(!result["orientationNote"].toString().isEmpty());
        QVERIFY(!calibration.tcpOrientationNote().isEmpty());
    }
    void calibrationHandEyeFlow() {
        calibration.setMounting("eye_to_hand");
        calibration.startHandEyeCalibration();
        QCOMPARE(calibration.calibrationType(), QString("hand_eye"));
        QCOMPARE(calibration.minSamples(), 10);
        QCOMPARE(calibration.maxSamples(), 15);
        for (int i = 0; i < 12; ++i) calibration.addDemoSample();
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
        for (int i = 0; i < 12; ++i) calibration.addDemoSample();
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
    void calibrationSampleSourceAndLimits() {
        // 无真实法兰反馈时 addSample 必须报错且不生成样本，不再静默合成。
        CalibrationController cal(&machine);
        machine.clearFlangePose();
        cal.startTcpCalibration();
        QSignalSpy errors(&cal, &CalibrationController::calibrationError);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 0);
        QCOMPARE(errors.count(), 1);
        QCOMPARE(errors.first().at(0).toString(), QString("NO_REAL_POSE"));

        // 显式演示样本入口仍可用于离线演示，但来源标记为合成（非真实）。
        cal.addDemoSample();
        QCOMPARE(cal.sampleCount(), 1);
        const auto demo = cal.samples().first().toMap();
        QCOMPARE(demo["source"].toString(), QString("synthetic"));
        QCOMPARE(demo["real"].toBool(), false);

        // 手眼样本达到最大数量后拒绝继续添加，并保持已有样本不变。
        CalibrationController limit;
        limit.startHandEyeCalibration();
        const int max = limit.maxSamples();
        QVERIFY(max > 0);
        for (int i = 0; i < max; ++i) limit.addDemoSample();
        QCOMPARE(limit.sampleCount(), max);
        QSignalSpy limitErrors(&limit, &CalibrationController::calibrationError);
        limit.addDemoSample();
        QCOMPARE(limit.sampleCount(), max);
        QCOMPARE(limitErrors.count(), 1);
        QCOMPARE(limitErrors.first().at(0).toString(), QString("TOO_MANY_SAMPLES"));

        // 标定板待配对位姿变更必须发出状态信号，供界面刷新可采样状态。
        CalibrationController pose;
        pose.startHandEyeCalibration();
        QSignalSpy state(&pose, &CalibrationController::stateChanged);
        QVERIFY(!pose.targetPoseAvailable());
        pose.setTargetPose(1, 2, 3, 4, 5, 6);
        QVERIFY(pose.targetPoseAvailable());
        QVERIFY(state.count() > 0);
        const int afterSet = state.count();
        pose.clearTargetPose();
        QVERIFY(!pose.targetPoseAvailable());
        QVERIFY(state.count() > afterSet);
        // 重复清除不重复发信号。
        const int afterClear = state.count();
        pose.clearTargetPose();
        QCOMPARE(state.count(), afterClear);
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
        for (int i = 0; i < 5; ++i) cal.addDemoSample();
        cal.compute(); QVERIFY(cal.canApply());
        cal.apply(); QVERIFY(cal.applied());
        cal.addDemoSample();
        QVERIFY(!cal.applied()); QVERIFY(!cal.resultReady());
        cal.compute(); QVERIFY(cal.canApply());
        cal.removeLastSample(); QVERIFY(!cal.resultReady());
        const int count = cal.sampleCount();
        cal.addManualSample(std::numeric_limits<double>::quiet_NaN(),0,0,0,0,0);
        QCOMPARE(cal.sampleCount(), count);

        cal.startHandEyeCalibration();
        for (int i = 0; i < 12; ++i) cal.addDemoSample();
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
            for (int j = 0; j <= i; ++j) cal.addDemoSample();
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
        for (int i = 0; i < 5; ++i) cal.addDemoSample();
        cal.compute();
        QVERIFY(cal.tcpResultReady());
        cal.startHandEyeCalibration();
        for (int i = 0; i < 12; ++i) cal.addDemoSample();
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
        for (int i = 0; i < 5; ++i) cal.addDemoSample();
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

        // 短期许可上限、续期绑定与失效输入禁止续期。
        SafetyController renewed;
        renewed.updateRealInputs(true, true, false, true, 0, 20, true);
        QVERIFY(renewed.maxRealPermitTtlMs() > 0);
        QVERIFY(!renewed.grantRealMotionPermit("operator", 1, "hash", renewed.maxRealPermitTtlMs() + 1));
        QVERIFY(renewed.grantRealMotionPermit("operator", 1, "hash", 2000));
        QVERIFY(renewed.realMotionAllowed());
        QVERIFY(!renewed.renewRealMotionPermit("operator", 2, "hash", 2000));
        QVERIFY(!renewed.renewRealMotionPermit("operator", 1, "other", 2000));
        QVERIFY(!renewed.renewRealMotionPermit("operator", 1, "hash", renewed.maxRealPermitTtlMs() + 1));
        QVERIFY(renewed.renewRealMotionPermit("operator", 1, "hash", 2000));
        QVERIFY(renewed.realMotionAllowed());
        // 失效输入立即撤销且不能续期。
        renewed.updateRealInputs(true, true, false, true, 0, 20, false);
        QVERIFY(!renewed.hasFreshRealInputs());
        QVERIFY(!renewed.realMotionAllowed());
        QVERIFY(!renewed.renewRealMotionPermit("operator", 1, "hash", 2000));
        // 单调时效：一次更新后停更会在输入超时后锁定，不能靠墙钟或续期延长。
        SafetyController stale;
        stale.updateRealInputs(true, true, false, true, 0, 20, true);
        QVERIFY(stale.hasFreshRealInputs());
        QVERIFY(stale.grantRealMotionPermit("operator", 1, "hash", 2000));
        QTRY_VERIFY_WITH_TIMEOUT(!stale.realMotionAllowed(), 2500);
        QVERIFY(!stale.hasFreshRealInputs());
        QVERIFY(!stale.renewRealMotionPermit("operator", 1, "hash", 2000));

        // 双协议/任务/工具写入互斥：同时申请仅一个被接受，停止请求不依赖所有权接口。
        SafetyController owner;
        QSignalSpy ownershipRejected(&owner, &SafetyController::motionOwnershipRejected);
        QVERIFY(!owner.acquireMotionOwnership("demo", "trajectory"));
        QVERIFY(!owner.acquireMotionOwnership("", "trajectory"));
        QVERIFY(owner.acquireMotionOwnership("rsi", "trajectory"));
        QVERIFY(owner.motionOwnershipHeldBy("rsi"));
        QCOMPARE(owner.motionOwner(), QString("rsi"));
        QVERIFY(!owner.acquireMotionOwnership("eki", "step"));
        QVERIFY(!ownershipRejected.isEmpty());
        QVERIFY(owner.motionOwnershipHeldBy("rsi"));
        owner.releaseMotionOwnership("eki"); // 非所有者释放无效。
        QVERIFY(owner.motionOwnershipHeldBy("rsi"));
        owner.releaseMotionOwnership("rsi", "完成");
        QVERIFY(owner.motionOwner().isEmpty());
        QVERIFY(owner.acquireMotionOwnership("eki", "step"));
        owner.releaseMotionOwnership("eki");
    }
    void rsiControllerOwnershipPermitAndRevocation() {
        const QString runtimeExe = QDir(QCoreApplication::applicationDirPath())
                                       .filePath(QStringLiteral("sanding_rsi_runtime"));
        if (!QFile::exists(runtimeExe))
            QSKIP("未构建 sanding_rsi_runtime，跳过 RSI 控制器集成测试");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString configPath = dir.filePath(QStringLiteral("device.yaml"));
        {
            QFile config(configPath);
            QVERIFY(config.open(QIODevice::WriteOnly));
            config.write(R"(
rsi:
  enabled: true
  profile_name: "sim-profile"
  protocol_version: "v1"
  bind_address: "127.0.0.1"
  bind_port: 56230
  peer_address: "127.0.0.1"
  peer_port: 0
  cycle_ms: 4
  feedback_timeout_ms: 200
  permit_timeout_ms: 2000
  stop_confirm_timeout_ms: 2000
  session_id: 9
  correction_mode: "relative"
  robot_model: "KR210-R2700-2"
  profile_hash: "sim-hash"
  limits:
    axis:
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
)");
        }
        auto writeTrajectory = [](const QString &path, double startPosition) {
            QFile trajectory(path);
            if (!trajectory.open(QIODevice::WriteOnly)) return false;
            QJsonObject root;
            root.insert(QStringLiteral("schema_version"), 1);
            root.insert(QStringLiteral("robot_model"), QStringLiteral("KR210-R2700-2"));
            QJsonArray names;
            for (int i = 1; i <= 6; ++i) names.append(QStringLiteral("A%1").arg(i));
            root.insert(QStringLiteral("joint_names"), names);
            root.insert(QStringLiteral("time_unit"), QStringLiteral("s"));
            root.insert(QStringLiteral("angle_unit"), QStringLiteral("deg"));
            root.insert(QStringLiteral("limit_profile"), QStringLiteral("test"));
            QJsonArray points;
            for (double t : {0.0, 0.5, 1.0}) {
                QJsonObject point;
                point.insert(QStringLiteral("t"), t);
                QJsonArray q, qd, qdd;
                for (int i = 0; i < 6; ++i) { q.append(startPosition + t * 10.0); qd.append(10.0); qdd.append(0.0); }
                point.insert(QStringLiteral("q"), q);
                point.insert(QStringLiteral("qd"), qd);
                point.insert(QStringLiteral("qdd"), qdd);
                points.append(point);
            }
            root.insert(QStringLiteral("points"), points);
            trajectory.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
            trajectory.close();
            return true;
        };
        const QString trajectoryPath = dir.filePath(QStringLiteral("trajectory.json"));
        const QString trajectoryPath2 = dir.filePath(QStringLiteral("trajectory2.json"));
        QVERIFY(writeTrajectory(trajectoryPath, 0.0));
        QVERIFY(writeTrajectory(trajectoryPath2, 10.0));

        MachineController machine;
        SafetyController safety;
        RsiTrajectoryController rsi(&machine, &safety);
        QString error;
        QVERIFY2(rsi.loadConfiguration(configPath, error), qPrintable(error));
        rsi.setSimulatorEnabled(true);
        rsi.setMode(QStringLiteral("rsi_trajectory"));
        QTRY_VERIFY_WITH_TIMEOUT(rsi.runtimeState() == QStringLiteral("MONITOR"), 5000);
        rsi.loadTrajectory(QUrl::fromLocalFile(trajectoryPath).toString());
        QVERIFY(rsi.trajectoryLoaded());
        QTRY_VERIFY_WITH_TIMEOUT(rsi.validationMessage().contains(QStringLiteral("运行进程已加载")), 3000);
        rsi.prepareTrajectory();
        QTRY_VERIFY_WITH_TIMEOUT(rsi.prepared(), 3000);
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QSignalSpy completed(&rsi, &RsiTrajectoryController::trajectoryCompleted);
        rsi.startTrajectory();
        QTRY_VERIFY_WITH_TIMEOUT(rsi.running(), 2000);
        // 运行期间持有唯一运动所有权，冲突协议请求被拒绝且不排队。
        QVERIFY(safety.motionOwnershipHeldBy(QStringLiteral("rsi")));
        QSignalSpy ownershipRejected(&safety, &SafetyController::motionOwnershipRejected);
        QVERIFY(!safety.acquireMotionOwnership(QStringLiteral("eki"), QStringLiteral("step")));
        QVERIFY(!ownershipRejected.isEmpty());
        bool sawOwnershipDuringRun = false;
        for (int i = 0; i < 400 && completed.count() == 0; ++i) {
            if (rsi.running() && safety.motionOwnershipHeldBy(QStringLiteral("rsi")))
                sawOwnershipDuringRun = true;
            safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
            QTest::qWait(20);
        }
        QCOMPARE(completed.count(), 1);
        QVERIFY(sawOwnershipDuringRun);
        QTRY_VERIFY_WITH_TIMEOUT(safety.motionOwner().isEmpty(), 2000);
        QVERIFY(!safety.realMotionAllowed());
        QVERIFY(!rsi.running());

        // 第二轮：运行中撤销真实许可/输入失效，跨进程请求停止并等待机器人停止确认，不报告完成。
        rsi.resetFault();
        QTRY_VERIFY_WITH_TIMEOUT(rsi.runtimeState() == QStringLiteral("LOADED"), 3000);
        // 复位后仍需重新准备并加载从当前实际位置起算的轨迹（不自动续跑旧轨迹）。
        rsi.loadTrajectory(QUrl::fromLocalFile(trajectoryPath2).toString());
        QVERIFY(rsi.trajectoryLoaded());
        QTRY_VERIFY_WITH_TIMEOUT(rsi.validationMessage().contains(QStringLiteral("运行进程已加载")), 3000);
        rsi.prepareTrajectory();
        QTRY_VERIFY_WITH_TIMEOUT(rsi.prepared(), 3000);
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        rsi.startTrajectory();
        QTRY_VERIFY_WITH_TIMEOUT(rsi.running(), 2000);
        // 窗口失焦/离开控制区域：撤销许可并跨进程请求停止，未确认前不报告已停止。
        rsi.notifyControlContextLost(QStringLiteral("窗口失焦"));
        QVERIFY(rsi.errorMessage().contains(QStringLiteral("停止")));
        QVERIFY(!safety.realMotionAllowed());
        QTRY_VERIFY_WITH_TIMEOUT(rsi.runtimeState() == QStringLiteral("STOPPED")
                                     || rsi.runtimeState() == QStringLiteral("PENDING_STOP"), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(rsi.runtimeState() == QStringLiteral("STOPPED"), 3000);
        QCOMPARE(completed.count(), 1); // 未自动完成或被当作完成。
        QTRY_VERIFY_WITH_TIMEOUT(safety.motionOwner().isEmpty(), 2000);
        rsi.setMode(QStringLiteral("demo"));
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
    void machineEkiMotionOwnershipAndPermitGate() {
        EkiSimulator simulator;
        QString error;
        QVERIFY(simulator.listen(0, error));
        simulator.setSessionId(123);
        simulator.setFeedbackIntervalMs(10);
        simulator.setCompleteAfterTicks(20);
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
        SafetyController safety;
        machine.setSafetyController(&safety);
        machine.loadConfiguration(path);
        machine.connectToRobot();
        QTRY_VERIFY_WITH_TIMEOUT(machine.isEkiConnected(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(machine.feedbackValid(), 3000);

        auto stepCommand = [](const QString &id) {
            EkiCommand command;
            command.sessionId = 123;
            command.id = id;
            command.op = QStringLiteral("STEP");
            command.deadlineMs = 1000;
            command.params.insert(QStringLiteral("joint"), QStringLiteral("A1"));
            command.params.insert(QStringLiteral("delta_deg"), QStringLiteral("1.0"));
            command.params.insert(QStringLiteral("max_velocity_deg_s"), QStringLiteral("5.0"));
            return command;
        };
        // 默认无新鲜真实输入/许可：EKI 步进被拒绝且不发送命令。
        QVERIFY(!machine.sendEkiCommand(stepCommand(QStringLiteral("step-denied")), error));
        QVERIFY(error.contains(QStringLiteral("许可")));
        QCOMPARE(simulator.commandCount(QStringLiteral("step-denied")), 0);

        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(safety.grantRealMotionPermit(QStringLiteral("operator"), 1, QStringLiteral("test-hash"), 5000));
        // RSI 持有所有权时 EKI 步进拒绝并说明所有者；STOP 不受所有权阻断。
        QVERIFY(safety.acquireMotionOwnership(QStringLiteral("rsi"), QStringLiteral("trajectory")));
        QVERIFY(!machine.sendEkiCommand(stepCommand(QStringLiteral("step-conflict")), error));
        QVERIFY(error.contains(QStringLiteral("所有权")));
        QCOMPARE(simulator.commandCount(QStringLiteral("step-conflict")), 0);
        EkiCommand stop;
        stop.sessionId = 123;
        stop.id = QStringLiteral("stop-priority");
        stop.op = QStringLiteral("STOP");
        stop.deadlineMs = 1000;
        QVERIFY2(machine.sendEkiCommand(stop, error), qPrintable(error));
        QTRY_VERIFY_WITH_TIMEOUT(machine.ekiOperationState() == QStringLiteral("STOPPED"), 3000);
        safety.releaseMotionOwnership(QStringLiteral("rsi"));

        // EKI 获得唯一所有权后执行步进，期间其他协议申请被拒绝；许可撤销时跨协议请求停止并等待确认。
        QVERIFY2(machine.sendEkiCommand(stepCommand(QStringLiteral("step-ok")), error), qPrintable(error));
        QVERIFY(safety.motionOwnershipHeldBy(QStringLiteral("eki")));
        QVERIFY(!safety.acquireMotionOwnership(QStringLiteral("rsi"), QStringLiteral("trajectory")));
        safety.revokeRealMotionPermit(QStringLiteral("测试撤销"));
        QTRY_VERIFY_WITH_TIMEOUT(safety.motionOwner().isEmpty(), 4000);
        QTRY_COMPARE_WITH_TIMEOUT(machine.ekiOperationState(), QStringLiteral("STOPPED"), 4000);
        QCOMPARE(simulator.commandCount(QStringLiteral("step-ok")), 1);
        // 重新授权后可执行新操作，完成确认后才释放所有权。
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(safety.grantRealMotionPermit(QStringLiteral("operator"), 1, QStringLiteral("test-hash"), 5000));
        QVERIFY2(machine.sendEkiCommand(stepCommand(QStringLiteral("step-complete")), error), qPrintable(error));
        QVERIFY(safety.motionOwnershipHeldBy(QStringLiteral("eki")));
        QTRY_VERIFY_WITH_TIMEOUT(safety.motionOwner().isEmpty(), 4000);
        QTRY_COMPARE_WITH_TIMEOUT(machine.ekiOperationState(), QStringLiteral("COMPLETED"), 4000);
        QCOMPARE(simulator.commandCount(QStringLiteral("step-complete")), 1);
        machine.disconnectRobot();
        QTRY_VERIFY_WITH_TIMEOUT(machine.ekiState() == QStringLiteral("DISCONNECTED"), 3000);
    }

    void machineEkiCapabilityAndStepDispatch() {
        EkiSimulator simulator;
        QString error;
        QVERIFY(simulator.listen(0, error));
        simulator.setSessionId(123);
        simulator.setFeedbackIntervalMs(10);
        simulator.setCompleteAfterTicks(5);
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
  manual_control:
    step_deg: 1.5
    step_duration_ms: 400
    max_velocity_deg_s: 5.0
    max_acceleration_deg_s2: 10.0
)").arg(simulator.port()).toUtf8());
        file.close();

        MachineController machine;
        SafetyController safety;
        machine.setSafetyController(&safety);
        machine.loadConfiguration(path);
        machine.connectToRobot();
        QTRY_VERIFY_WITH_TIMEOUT(machine.isEkiConnected(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(machine.feedbackValid(), 3000);
        QSignalSpy errors(&machine, &MachineController::robotError);
        QSignalSpy received(&simulator, &EkiSimulator::commandReceived);
        for (const QString &cap : {QStringLiteral("step"), QStringLiteral("enable"),
                                   QStringLiteral("disable"), QStringLiteral("reset"),
                                   QStringLiteral("tool")})
            QVERIFY(machine.ekiSupports(cap));

        // 无真实许可：EKI 步进拒绝且不发送命令。
        QVERIFY(!machine.requestEkiStep(0, 1));
        QCOMPARE(received.count(), 0);
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(safety.grantRealMotionPermit(QStringLiteral("operator"), 1,
                                             QStringLiteral("test-hash"), 5000));
        // 合法步进只接受一次；处理中再次点击被拒绝且不排队。
        QVERIFY2(machine.requestEkiStep(0, 1), qPrintable(errors.last().at(1).toString()));
        QVERIFY(machine.ekiMotionBusy());
        QVERIFY(!safety.acquireMotionOwnership(QStringLiteral("rsi"), QStringLiteral("trajectory")));
        QVERIFY(!machine.requestEkiStep(1, -1));
        QVERIFY(errors.last().at(0).toString().contains(QStringLiteral("EKI_BUSY")));
        QTRY_VERIFY_WITH_TIMEOUT(received.count() >= 1, 2000);
        QCOMPARE(received.last().at(1).toString(), QStringLiteral("STEP"));
        QTRY_VERIFY_WITH_TIMEOUT(machine.ekiOperationState() == QStringLiteral("COMPLETED"), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(safety.motionOwner().isEmpty(), 2000);
        QVERIFY(!machine.ekiMotionBusy());
        // 非法关节/方向明确拒绝。
        QVERIFY(!machine.requestEkiStep(9, 1));
        QVERIFY(!machine.requestEkiStep(0, 0));

        // 机器人端未声明能力：步进/使能/禁用/复位一致禁用并说明原因，不发送命令。
        simulator.setCapabilities({{QStringLiteral("step"), false}, {QStringLiteral("enable"), false},
                                   {QStringLiteral("disable"), false}, {QStringLiteral("reset"), false},
                                   {QStringLiteral("tool"), false}});
        QTRY_VERIFY_WITH_TIMEOUT(!machine.ekiSupports(QStringLiteral("step")), 3000);
        const int before = received.count();
        const int errorsBefore = errors.count();
        QVERIFY(!machine.requestEkiStep(0, 1));
        machine.enableRobot();
        machine.disableRobot();
        machine.resetAlarm();
        QVERIFY(errors.count() >= errorsBefore + 4);
        for (int i = errorsBefore; i < errors.count(); ++i)
            QCOMPARE(errors.at(i).at(0).toString(), QStringLiteral("EKI_CAPABILITY_MISSING"));
        QTest::qWait(100);
        QCOMPARE(received.count(), before);
        QVERIFY(machine.robotState() != QStringLiteral("ENABLED"));
        machine.disconnectRobot();
        QTRY_VERIFY_WITH_TIMEOUT(machine.ekiState() == QStringLiteral("DISCONNECTED"), 3000);
    }

    void rsiControllerAxisStepBoundsAndDoubleClick() {
        const QString runtimeExe = QDir(QCoreApplication::applicationDirPath())
                                       .filePath(QStringLiteral("sanding_rsi_runtime"));
        if (!QFile::exists(runtimeExe))
            QSKIP("未构建 sanding_rsi_runtime，跳过 RSI 单轴步进测试");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString configPath = dir.filePath(QStringLiteral("device.yaml"));
        {
            QFile config(configPath);
            QVERIFY(config.open(QIODevice::WriteOnly));
            config.write(R"(
robot:
  manual_control:
    step_deg: 1.0
    step_duration_ms: 500
    max_velocity_deg_s: 5.0
    max_acceleration_deg_s2: 10.0
rsi:
  enabled: true
  profile_name: "sim-profile"
  protocol_version: "v1"
  bind_address: "127.0.0.1"
  bind_port: 56233
  peer_address: "127.0.0.1"
  peer_port: 0
  cycle_ms: 4
  feedback_timeout_ms: 200
  permit_timeout_ms: 2000
  stop_confirm_timeout_ms: 2000
  session_id: 9
  correction_mode: "relative"
  robot_model: "KR210-R2700-2"
  profile_hash: "sim-hash"
  limits:
    axis:
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
)");
        }
        MachineController machine;
        SafetyController safety;
        RsiTrajectoryController rsi(&machine, &safety);
        QString error;
        QVERIFY2(rsi.loadConfiguration(configPath, error), qPrintable(error));
        rsi.setSimulatorEnabled(true);
        rsi.setMode(QStringLiteral("rsi_trajectory"));
        QTRY_VERIFY_WITH_TIMEOUT(rsi.runtimeState() == QStringLiteral("MONITOR"), 5000);
        QSignalSpy rejected(&rsi, &RsiTrajectoryController::commandRejected);
        QSignalSpy completed(&rsi, &RsiTrajectoryController::trajectoryCompleted);

        // 缺少新鲜实际位姿反馈：拒绝且不产生操作。
        QVERIFY(!rsi.stepJoint(0, 1));
        QCOMPARE(rejected.last().at(0).toString(), QStringLiteral("STEP_NO_FEEDBACK"));
        machine.updateJointFeedback(JointVector{0, -90, 90, 0, 90, 0}, 1,
                                    QStringLiteral("rsi-simulator"), true);
        // 缺少真实许可/输入：拒绝并释放所有权。
        QVERIFY(!rsi.stepJoint(0, 1));
        QCOMPARE(rejected.last().at(0).toString(), QStringLiteral("PERMIT_DENIED"));
        QVERIFY(safety.motionOwner().isEmpty());
        QVERIFY(!rsi.stepPending());
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(!rsi.stepJoint(6, 1));
        QCOMPARE(rejected.last().at(0).toString(), QStringLiteral("STEP_AXIS_INVALID"));
        QVERIFY(!rsi.stepJoint(0, 0));
        QCOMPARE(rejected.last().at(0).toString(), QStringLiteral("STEP_DIRECTION_INVALID"));

        // 单次点击只接受一个操作；运行中再次点击被拒绝且不排队。
        QVERIFY2(rsi.stepJoint(0, 1), qPrintable(rejected.last().at(1).toString()));
        QVERIFY(rsi.stepPending());
        QVERIFY(safety.motionOwnershipHeldBy(QStringLiteral("rsi")));
        QVERIFY(!rsi.stepJoint(0, 1));
        QCOMPARE(rejected.last().at(0).toString(), QStringLiteral("STEP_BUSY"));
        QTRY_VERIFY_WITH_TIMEOUT(completed.count() == 1, 5000);
        const QVariantMap result = completed.first().at(0).toMap();
        QCOMPARE(result.value(QStringLiteral("manualStep")).toBool(), true);
        QCOMPARE(result.value(QStringLiteral("manualStepAxis")).toInt(), 1);
        QCOMPARE(result.value(QStringLiteral("manualStepDirection")).toInt(), 1);
        QCOMPARE(result.value(QStringLiteral("trajectory")).toString(), QStringLiteral("step-A1-plus"));
        QVERIFY(!rsi.stepPending());
        QVERIFY(!rsi.running());
        QCOMPARE(rsi.runtimeState(), QStringLiteral("COMPLETED"));
        QVERIFY(rsi.errorMessage().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(safety.motionOwner().isEmpty(), 2000);
        QVERIFY(!safety.realMotionAllowed());

        // 完成后可从新的实际位置再次步进负方向。
        machine.updateJointFeedback(JointVector{1, -90, 90, 0, 90, 0}, 2,
                                    QStringLiteral("rsi-simulator"), true);
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(rsi.stepJoint(5, -1));
        QTRY_VERIFY_WITH_TIMEOUT(completed.count() == 2, 5000);
        const QVariantMap second = completed.at(1).at(0).toMap();
        QCOMPARE(second.value(QStringLiteral("manualStepAxis")).toInt(), 6);
        QCOMPARE(second.value(QStringLiteral("manualStepDirection")).toInt(), -1);
        QTRY_VERIFY_WITH_TIMEOUT(safety.motionOwner().isEmpty(), 2000);

        // 目标超出关节软限位：在发送前拒绝，不接纳运动请求。
        JointVector nearLimit{};
        nearLimit[0] = 999.8;
        machine.updateJointFeedback(nearLimit, 3, QStringLiteral("rsi-simulator"), true);
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(!rsi.stepJoint(0, 1));
        QCOMPARE(rejected.last().at(0).toString(), QStringLiteral("STEP_LIMIT"));
        QVERIFY(safety.motionOwner().isEmpty());
        QVERIFY(!rsi.stepPending());
        rsi.setMode(QStringLiteral("demo"));
    }

    void machineEkiToolTransactionReadbackAndUnknownLock() {
        EkiSimulator simulator;
        QString error;
        QVERIFY(simulator.listen(0, error));
        simulator.setSessionId(123);
        simulator.setFeedbackIntervalMs(10);
        simulator.setCompleteAfterTicks(4);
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
    command_timeout_ms: 500
    max_message_bytes: 65536
    session_id: 123
    robot_model: "KR210-R2700-2"
    profile_hash: "test-hash"
)").arg(simulator.port()).toUtf8());
        file.close();
        MachineController machine;
        SafetyController safety;
        machine.setSafetyController(&safety);
        machine.loadConfiguration(path);
        machine.connectToRobot();
        QTRY_VERIFY_WITH_TIMEOUT(machine.isEkiConnected(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(machine.feedbackValid(), 3000);
        QSignalSpy errors(&machine, &MachineController::robotError);
        QSignalSpy transactions(&machine, &MachineController::toolTransactionChanged);
        QSignalSpy frameApplied(&machine, &MachineController::toolFrameApplied);
        QSignalSpy loadApplied(&machine, &MachineController::toolLoadApplied);
        QSignalSpy received(&simulator, &EkiSimulator::commandReceived);
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(safety.grantRealMotionPermit(QStringLiteral("operator"), 1,
                                             QStringLiteral("test-hash"), 5000));

        // 正常事务：等待机器人确认并读回一致后才更新工具与版本，期间持有所有权。
        QVERIFY2(machine.requestToolTransaction(10, 20, 30, 0, 0, 0, 2.5, 1, 2, 3),
                 qPrintable(machine.ekiError()));
        QCOMPARE(machine.toolTransactionState(), QStringLiteral("WAIT_CONFIRM"));
        QVERIFY(!machine.toolStateUnknown());
        QVERIFY(machine.ekiMotionBusy());
        QVERIFY(safety.motionOwnershipHeldBy(QStringLiteral("eki")));
        QVERIFY(!machine.requestToolTransaction(10, 20, 30, 0, 0, 0, 2.5, 1, 2, 3));
        QVERIFY(errors.last().at(0).toString().contains(QStringLiteral("EKI_BUSY")));
        QTRY_VERIFY_WITH_TIMEOUT(machine.toolTransactionState() == QStringLiteral("VERIFIED"), 3000);
        QVERIFY(machine.toolVersion().startsWith(QStringLiteral("tool-rev-")));
        QVERIFY(qAbs(machine.toolFrame().value(QStringLiteral("x")).toDouble() - 10.0) < 1e-6);
        QVERIFY(qAbs(machine.toolFrame().value(QStringLiteral("z")).toDouble() - 30.0) < 1e-6);
        QVERIFY(qAbs(machine.toolLoad().value(QStringLiteral("massKg")).toDouble() - 2.5) < 1e-6);
        QVERIFY(qAbs(machine.toolLoad().value(QStringLiteral("cogZ")).toDouble() - 3.0) < 1e-6);
        QVERIFY(frameApplied.count() >= 1);
        QVERIFY(loadApplied.count() >= 1);
        QTRY_VERIFY_WITH_TIMEOUT(safety.motionOwner().isEmpty(), 2000);
        QVERIFY(!machine.ekiMotionBusy());
        QVERIFY(transactions.count() >= 2);

        // 同一标定会话内工具版本变化：拒绝继续混入样本。
        {
            CalibrationController verCal(&machine);
            QSignalSpy verErrors(&verCal, &CalibrationController::calibrationError);
            verCal.startTcpCalibration();
            machine.updateFlangePose(1, 2, 3, 0, 0, 0, QStringLiteral("eki"), 123);
            verCal.addSample();
            QCOMPARE(verCal.sampleCount(), 1);
            QCOMPARE(verCal.samples().first().toMap().value(QStringLiteral("toolVersion")).toString(),
                     machine.toolVersion());
            safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
            QVERIFY(safety.grantRealMotionPermit(QStringLiteral("operator"), 1,
                                                 QStringLiteral("test-hash"), 5000));
            QVERIFY(machine.requestToolTransaction(11, 21, 31, 0, 0, 0, 2.5, 1, 2, 3));
            QTRY_VERIFY_WITH_TIMEOUT(machine.toolTransactionState() == QStringLiteral("VERIFIED"), 3000);
            QTRY_VERIFY_WITH_TIMEOUT(safety.motionOwner().isEmpty(), 2000);
            QVERIFY(machine.toolVersion() != QStringLiteral("tool-rev-1"));
            machine.updateFlangePose(1, 2, 3, 0, 0, 0, QStringLiteral("eki"), 123);
            verCal.addSample();
            QCOMPARE(verCal.sampleCount(), 1);
            QCOMPARE(verErrors.last().at(0).toString(), QStringLiteral("TOOL_VERSION_MISMATCH"));
        }

        // 标定结果与设备确认分离：EKI 已同步时 TCP 应用经工具事务，读回一致后方为设备已确认。
        {
            CalibrationController ekiCal(&machine);
            ekiCal.startTcpCalibration();
            const QVector3D tcp(10, 20, 30), contact(500, 100, 300);
            for (int i = 0; i < 8; ++i) {
                const double a = i * 31.0, b = -40.0 + i * 13.0, c = 20.0 + i * 17.0;
                QMatrix4x4 rotation;
                rotation.rotate(a, 0, 0, 1);
                rotation.rotate(b, 0, 1, 0);
                rotation.rotate(c, 1, 0, 0);
                const QVector3D position = contact - rotation.mapVector(tcp);
                ekiCal.addManualSample(position.x(), position.y(), position.z(), a, b, c);
            }
            ekiCal.setToolMass(2.5);
            ekiCal.setToolCogX(1.0);
            ekiCal.setToolCogY(2.0);
            ekiCal.setToolCogZ(3.0);
            ekiCal.compute();
            QVERIFY(ekiCal.canApply());
            const QVariantMap beforeApply = ekiCal.resultStatus();
            QVERIFY(beforeApply.value(QStringLiteral("computed")).toBool());
            QVERIFY(!beforeApply.value(QStringLiteral("localApplied")).toBool());
            QVERIFY(!beforeApply.value(QStringLiteral("deviceConfirmed")).toBool());
            QCOMPARE(beforeApply.value(QStringLiteral("source")).toString(), QStringLiteral("manual_input"));
            QVERIFY(!beforeApply.value(QStringLiteral("fieldAccepted")).toBool());
            safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
            QVERIFY(safety.grantRealMotionPermit(QStringLiteral("operator"), 1,
                                                 QStringLiteral("test-hash"), 5000));
            ekiCal.apply();
            QVERIFY(ekiCal.applied());
            QTRY_VERIFY_WITH_TIMEOUT(ekiCal.deviceConfirmed(), 3000);
            const QVariantMap afterApply = ekiCal.resultStatus();
            QVERIFY(afterApply.value(QStringLiteral("localApplied")).toBool());
            QVERIFY(afterApply.value(QStringLiteral("deviceConfirmed")).toBool());
            QVERIFY(!afterApply.value(QStringLiteral("fieldAccepted")).toBool());
            QVERIFY(!afterApply.value(QStringLiteral("hardwareValidated")).toBool());
            QCOMPARE(afterApply.value(QStringLiteral("source")).toString(), QStringLiteral("manual_input"));
            QCOMPARE(afterApply.value(QStringLiteral("deviceState")).toString(), QStringLiteral("VERIFIED"));
            QTRY_VERIFY_WITH_TIMEOUT(safety.motionOwner().isEmpty(), 2000);
        }

        // 读回不一致：即便操作 COMPLETED 也不生效，进入工具状态未知并禁止运动准备。
        simulator.setToolAutoApply(false);
        EkiToolState fake;
        fake.valid = true;
        fake.x = 99.0; fake.y = 20.0; fake.z = 30.0;
        fake.a = 0.0; fake.b = 0.0; fake.c = 0.0;
        fake.mass = 2.5; fake.cogX = 1.0; fake.cogY = 2.0; fake.cogZ = 3.0;
        fake.version = QStringLiteral("readback-fake");
        simulator.setToolReadback(fake);
        QTest::qWait(60);
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(safety.grantRealMotionPermit(QStringLiteral("operator"), 1,
                                             QStringLiteral("test-hash"), 5000));
        QVERIFY(machine.requestToolTransaction(15, 20, 30, 0, 0, 0, 2.5, 1, 2, 3));
        QTRY_VERIFY_WITH_TIMEOUT(machine.toolTransactionState() == QStringLiteral("UNKNOWN"), 3000);
        QVERIFY(machine.toolStateUnknown());
        QVERIFY(qAbs(machine.toolFrame().value(QStringLiteral("x")).toDouble() - 10.0) < 1e-6);
        QTRY_VERIFY_WITH_TIMEOUT(safety.motionOwner().isEmpty(), 2000);
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(safety.grantRealMotionPermit(QStringLiteral("operator"), 1,
                                             QStringLiteral("test-hash"), 5000));
        const int beforeRejectedStep = received.count();
        QVERIFY(!machine.requestEkiStep(0, 1));
        QVERIFY(errors.last().at(0).toString().contains(QStringLiteral("EKI_TOOL_UNKNOWN")));
        QCOMPARE(received.count(), beforeRejectedStep);
        RsiTrajectoryController rsi(&machine, &safety);
        QSignalSpy rsiRejected(&rsi, &RsiTrajectoryController::commandRejected);
        QVERIFY(!rsi.stepJoint(0, 1));
        QCOMPARE(rsiRejected.last().at(0).toString(), QStringLiteral("TOOL_STATE_UNKNOWN"));
        QVERIFY(!machine.requestEkiStep(0, 1));

        // 恢复：无有效读回不能解除未知；显式以有效读回恢复后才放行。
        simulator.setToolReadback(EkiToolState{});
        QTest::qWait(60);
        QVERIFY(!machine.acknowledgeToolReadback());
        QVERIFY(machine.toolStateUnknown());
        simulator.setToolReadback(fake);
        QTest::qWait(60);
        QVERIFY(machine.acknowledgeToolReadback());
        QVERIFY(!machine.toolStateUnknown());
        QCOMPARE(machine.toolTransactionState(), QStringLiteral("VERIFIED"));
        QVERIFY(qAbs(machine.toolFrame().value(QStringLiteral("x")).toDouble() - 99.0) < 1e-6);
        QCOMPARE(machine.toolVersion(), QStringLiteral("readback-fake"));

        // 机器人拒绝：进入工具状态未知并撤销许可/释放所有权，不假装旧工具仍有效。
        simulator.setToolAutoApply(true);
        simulator.setRejectCommands(true, QStringLiteral("EKI_NACK"), QStringLiteral("robot rejects"));
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(safety.grantRealMotionPermit(QStringLiteral("operator"), 1,
                                             QStringLiteral("test-hash"), 5000));
        QVERIFY(machine.requestToolTransaction(1, 2, 3, 0, 0, 0, 1.0, 0, 0, 0));
        QTRY_VERIFY_WITH_TIMEOUT(machine.toolTransactionState() == QStringLiteral("UNKNOWN"), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(safety.motionOwner().isEmpty(), 2000);
        QVERIFY(!safety.realMotionAllowed());
        simulator.setRejectCommands(false);
        QVERIFY(machine.acknowledgeToolReadback());
        QVERIFY(!machine.toolStateUnknown());

        // 反馈中断/超时：挂起写入以 UNKNOWN 结束，不自动重发，也不沿用旧工具状态。
        safety.updateRealInputs(true, true, false, true, 0.0, 20.0, true);
        QVERIFY(safety.grantRealMotionPermit(QStringLiteral("operator"), 1,
                                             QStringLiteral("test-hash"), 5000));
        simulator.pauseFeedback(true);
        QVERIFY(machine.requestToolTransaction(4, 5, 6, 0, 0, 0, 1.5, 0, 0, 0));
        QTRY_VERIFY_WITH_TIMEOUT(machine.toolStateUnknown(), 3000);
        simulator.pauseFeedback(false);
        machine.disconnectRobot();
        QTRY_VERIFY_WITH_TIMEOUT(machine.ekiState() == QStringLiteral("DISCONNECTED"), 3000);
    }

    void calibrationTraceabilityPairingAndStatus() {
        QSettings settings;
        settings.remove(QStringLiteral("calibration/flangeMaxAgeMs"));
        settings.remove(QStringLiteral("calibration/pairMaxSkewMs"));
        settings.setValue(QStringLiteral("calibration/flangeMaxAgeMs"), 200);
        settings.setValue(QStringLiteral("calibration/pairMaxSkewMs"), 100);
        settings.sync();
        MachineController machine;
        CalibrationController cal(&machine);
        QSignalSpy errors(&cal, &CalibrationController::calibrationError);

        // 只有 RSI 关节反馈、没有法兰来源：关节不得冒充法兰，真实采样拒绝。
        machine.updateJointFeedback(JointVector{1, -2, 3, -4, 5, -6}, 1,
                                    QStringLiteral("rsi"), true);
        QVERIFY(!machine.flangePose().value(QStringLiteral("valid")).toBool());
        cal.startTcpCalibration();
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 0);
        QCOMPARE(errors.last().at(0).toString(), QStringLiteral("NO_REAL_POSE"));

        // 明确来源为关节的“法兰”位姿也拒绝。
        machine.updateFlangePose(1, 2, 3, 0, 0, 0, QStringLiteral("rsi-joint"), 9);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 0);
        QCOMPARE(errors.last().at(0).toString(), QStringLiteral("FLANGE_SOURCE_INVALID"));

        // 设备来源/会话/时间/工具版本记入样本；真实反馈样本可追溯。
        machine.updateFlangePose(10, 20, 30, 1, 2, 3, QStringLiteral("eki"), 123);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 1);
        const auto tcpSample = cal.samples().first().toMap();
        QCOMPARE(tcpSample.value(QStringLiteral("source")).toString(), QStringLiteral("feedback"));
        QCOMPARE(tcpSample.value(QStringLiteral("real")).toBool(), true);
        QCOMPARE(tcpSample.value(QStringLiteral("deviceSource")).toString(), QStringLiteral("eki"));
        QCOMPARE(tcpSample.value(QStringLiteral("sessionId")).toULongLong(), quint64(123));
        QVERIFY(tcpSample.value(QStringLiteral("capturedAtMs")).toLongLong() > 0);
        QVERIFY(tcpSample.value(QStringLiteral("flangeAgeMs")).toLongLong() >= 0);
        QVERIFY(tcpSample.contains(QStringLiteral("toolVersion")));

        // 手眼配对：时间差在容差内可配对；超过容差拒绝并说明原因。
        cal.startHandEyeCalibration();
        machine.updateFlangePose(10, 20, 30, 1, 2, 3, QStringLiteral("eki"), 123);
        cal.setTargetPose(50, 60, 70, 0, 0, 0);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 1);
        const auto heSample = cal.samples().first().toMap();
        QCOMPARE(heSample.value(QStringLiteral("deviceSource")).toString(), QStringLiteral("eki"));
        QCOMPARE(heSample.value(QStringLiteral("targetSource")).toString(), QStringLiteral("camera"));
        QCOMPARE(heSample.value(QStringLiteral("coordinateVersion")).toString(), QStringLiteral("camera-v1"));
        QVERIFY(heSample.value(QStringLiteral("targetSkewMs")).toLongLong() >= 0);
        QVERIFY(heSample.value(QStringLiteral("targetSkewMs")).toLongLong() <= 100);
        cal.setTargetPose(50, 60, 70, 0, 0, 0);
        QTest::qWait(250);
        // 法兰反馈保持新鲜，仅相机标定板位姿超过时间容差。
        machine.updateFlangePose(10, 20, 30, 1, 2, 3, QStringLiteral("eki"), 123);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 1);
        QCOMPARE(errors.last().at(0).toString(), QStringLiteral("PAIR_SKEW"));
        QVERIFY(errors.last().at(1).toString().contains(QStringLiteral("时间差")));

        // 法兰反馈超过最大年龄：即便标定板刚采集也拒绝。
        machine.updateFlangePose(10, 20, 30, 1, 2, 3, QStringLiteral("eki"), 123);
        QTest::qWait(250);
        cal.setTargetPose(50, 60, 70, 0, 0, 0);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 1);
        QCOMPARE(errors.last().at(0).toString(), QStringLiteral("STALE_FLANGE"));

        // 跨设备/工具/坐标版本配对：一致来源可配对，来源或坐标版本变化拒绝。
        cal.startHandEyeCalibration();
        machine.updateFlangePose(10, 20, 30, 1, 2, 3, QStringLiteral("eki"), 123);
        cal.setTargetPoseMeta(QStringLiteral("camera-a"), 7, QStringLiteral("v1"));
        cal.setTargetPose(50, 60, 70, 0, 0, 0);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 1);
        const auto metaSample = cal.samples().first().toMap();
        QCOMPARE(metaSample.value(QStringLiteral("targetSource")).toString(), QStringLiteral("camera-a"));
        QCOMPARE(metaSample.value(QStringLiteral("targetSessionId")).toULongLong(), quint64(7));
        QCOMPARE(metaSample.value(QStringLiteral("coordinateVersion")).toString(), QStringLiteral("v1"));
        // 机器人来源变化：拒绝混入同一会话。
        machine.updateFlangePose(10, 20, 30, 1, 2, 3, QStringLiteral("external"), 456);
        cal.setTargetPose(50, 60, 70, 0, 0, 0);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 1);
        QCOMPARE(errors.last().at(0).toString(), QStringLiteral("DEVICE_SOURCE_MISMATCH"));
        QVERIFY(errors.last().at(1).toString().contains(QStringLiteral("法兰反馈来源")));
        // 恢复一致来源后可配对，第二个样本保留相同元数据。
        machine.updateFlangePose(10, 20, 30, 1, 2, 3, QStringLiteral("eki"), 123);
        cal.setTargetPoseMeta(QStringLiteral("camera-a"), 7, QStringLiteral("v1"));
        cal.setTargetPose(50, 60, 70, 0, 0, 0);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 2);
        // 相机来源变化拒绝。
        machine.updateFlangePose(10, 20, 30, 1, 2, 3, QStringLiteral("eki"), 123);
        cal.setTargetPoseMeta(QStringLiteral("camera-b"), 8, QStringLiteral("v1"));
        cal.setTargetPose(50, 60, 70, 0, 0, 0);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 2);
        QCOMPARE(errors.last().at(0).toString(), QStringLiteral("DEVICE_SOURCE_MISMATCH"));
        QVERIFY(errors.last().at(1).toString().contains(QStringLiteral("相机目标来源")));
        // 相机坐标版本变化拒绝。
        machine.updateFlangePose(10, 20, 30, 1, 2, 3, QStringLiteral("eki"), 123);
        cal.setTargetPoseMeta(QStringLiteral("camera-a"), 7, QStringLiteral("v2"));
        cal.setTargetPose(50, 60, 70, 0, 0, 0);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 2);
        QCOMPARE(errors.last().at(0).toString(), QStringLiteral("COORDINATE_VERSION_MISMATCH"));
        // 演示/手动来源不能冒充真实相机目标。
        cal.setTargetPoseMeta(QStringLiteral("demo-camera"), 9, QStringLiteral("v1"));
        cal.setTargetPose(50, 60, 70, 0, 0, 0);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 2);
        QCOMPARE(errors.last().at(0).toString(), QStringLiteral("TARGET_SOURCE_INVALID"));
        cal.startTcpCalibration();
        machine.updateFlangePose(10, 20, 30, 1, 2, 3, QStringLiteral("demo-sim"), 1);
        cal.addSample();
        QCOMPARE(cal.sampleCount(), 0);
        QCOMPARE(errors.last().at(0).toString(), QStringLiteral("FLANGE_SOURCE_INVALID"));

        // 手动样本明示非真实来源与手动设备来源。
        cal.startHandEyeCalibration();
        cal.addManualHandEyeSample(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12);
        const auto manual = cal.samples().first().toMap();
        QCOMPARE(manual.value(QStringLiteral("source")).toString(), QStringLiteral("manual"));
        QCOMPARE(manual.value(QStringLiteral("deviceSource")).toString(), QStringLiteral("manual"));
        QCOMPARE(manual.value(QStringLiteral("coordinateVersion")).toString(), QStringLiteral("manual"));
        QCOMPARE(manual.value(QStringLiteral("targetSource")).toString(), QStringLiteral("manual"));
        QCOMPARE(manual.value(QStringLiteral("real")).toBool(), false);
        QVERIFY(manual.value(QStringLiteral("capturedAtMs")).toLongLong() > 0);

        // 离线演示结果：计算/保存/局部应用/设备确认/现场验收相互分离。
        CalibrationController offline(nullptr);
        offline.startTcpCalibration();
        const QVector3D tcp(20, -30, 150), contact(500, 100, 300);
        for (int i = 0; i < 8; ++i) {
            const double a = i * 31.0, b = -40.0 + i * 13.0, c = 20.0 + i * 17.0;
            QMatrix4x4 rotation;
            rotation.rotate(a, 0, 0, 1);
            rotation.rotate(b, 0, 1, 0);
            rotation.rotate(c, 1, 0, 0);
            const QVector3D position = contact - rotation.mapVector(tcp);
            offline.addManualSample(position.x(), position.y(), position.z(), a, b, c);
        }
        offline.compute();
        QVERIFY(offline.canApply());
        QVariantMap status = offline.resultStatus();
        QVERIFY(status.value(QStringLiteral("computed")).toBool());
        QVERIFY(!status.value(QStringLiteral("saved")).toBool());
        QVERIFY(!status.value(QStringLiteral("localApplied")).toBool());
        QVERIFY(!status.value(QStringLiteral("deviceConfirmed")).toBool());
        QVERIFY(!status.value(QStringLiteral("fieldAccepted")).toBool());
        QVERIFY(!status.value(QStringLiteral("hardwareValidated")).toBool());
        QCOMPARE(status.value(QStringLiteral("source")).toString(), QStringLiteral("manual_input"));
        offline.apply();
        QVERIFY(offline.applied());
        status = offline.resultStatus();
        QVERIFY(status.value(QStringLiteral("localApplied")).toBool());
        QVERIFY(!status.value(QStringLiteral("deviceConfirmed")).toBool());
        QVERIFY(!offline.saved());
        const QString path = temp.filePath(QStringLiteral("calibration_status.json"));
        offline.saveResult(QUrl::fromLocalFile(path).toString());
        QVERIFY(offline.saved());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
        QCOMPARE(json.value(QStringLiteral("source")).toString(), QStringLiteral("manual_input"));
        QVERIFY(json.value(QStringLiteral("saved")).toBool());
        QVERIFY(json.value(QStringLiteral("localApplied")).toBool());
        QVERIFY(!json.value(QStringLiteral("deviceConfirmed")).toBool());
        QVERIFY(!json.value(QStringLiteral("fieldAccepted")).toBool());
        QVERIFY(!json.value(QStringLiteral("hardwareValidated")).toBool());
        QCOMPARE(json.value(QStringLiteral("mode")).toString(), QStringLiteral("demo"));
        QCOMPARE(status.value(QStringLiteral("source")).toString(), QStringLiteral("manual_input"));
        settings.remove(QStringLiteral("calibration/flangeMaxAgeMs"));
        settings.remove(QStringLiteral("calibration/pairMaxSkewMs"));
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
    void onlineAndOfflinePointCloudProcessingMatch() {
        auto probe = std::make_shared<CameraProbe>();
        for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x)
            probe->cloud.xyz.insert(probe->cloud.xyz.end(), {float(x), float(y), 100.0f});
        probe->cloud.width = probe->cloud.validCount = 64; probe->cloud.height = 1;
        CameraController cam([probe](const QString &vendor) { return std::unique_ptr<ICameraBackend>(new ProbeBackend(probe, vendor)); }, {"rvc"});
        PerceptionController per; per.setCameraController(&cam);
        cam.connectCamera(); QTRY_VERIFY(cam.isConnected());
        per.setAutoProcess(true);
        cam.triggerCapture();
        QTRY_VERIFY(per.isWorkpieceLocated());
        QCOMPARE(per.inputSource(), QString("online"));
        QCOMPARE(per.rawPointCount(), 64); QCOMPARE(per.filteredPointCount(), 64);
        auto online = per.processedSnapshot(); QVERIFY(online);
        QString error;
        const QString path = temp.filePath("online.pcd");
        QVERIFY(PointCloudIO::save(path, probe->cloud, error));
        cam.loadPointCloud(path); QTRY_VERIFY(!cam.busy());
        QCOMPARE(per.inputSource(), QString("offline"));
        QVERIFY(!per.isWorkpieceLocated());
        per.startProcessing(); QTRY_VERIFY(per.isWorkpieceLocated());
        QCOMPARE(per.processedSnapshot()->xyz, online->xyz);
        QCOMPARE(probe->captures.load(), 1);
        // 自动模式只对在线帧生效；显式停止后不再自动启动。
        per.stopProcessing(); QVERIFY(!per.autoProcess());
        cam.triggerCapture(); QTRY_VERIFY(!cam.busy());
        QVERIFY(!per.isWorkpieceLocated());
    }
    void onlineLatestFrameAndResponsiveCancellation() {
        auto probe = std::make_shared<CameraProbe>();
        for (int y = 0; y < 300; ++y) for (int x = 0; x < 300; ++x)
            probe->cloud.xyz.insert(probe->cloud.xyz.end(), {float(x), float(y), 100.0f});
        probe->cloud.width = probe->cloud.validCount = 90000; probe->cloud.height = 1;
        CameraController cam([probe](const QString &vendor) { return std::unique_ptr<ICameraBackend>(new ProbeBackend(probe, vendor)); }, {"rvc"});
        PerceptionController per; per.setCameraController(&cam);
        cam.connectCamera(); QTRY_VERIFY(cam.isConnected());
        cam.triggerCapture(); QTRY_VERIFY(!cam.busy());
        int ticks = 0; QTimer heartbeat;
        connect(&heartbeat, &QTimer::timeout, this, [&ticks] { ++ticks; }); heartbeat.start(1);
        per.startProcessing(); QVERIFY(per.busy());
        QTRY_VERIFY_WITH_TIMEOUT(!per.busy(), 10000);
        QVERIFY(ticks > 0); QVERIFY(per.isWorkpieceLocated());
        QCOMPARE(per.filteredPointCount(), 90000);
        QVERIFY(per.setParameters({{"voxelMm", 0.9}}));
        per.startProcessing(); QVERIFY(per.busy());
        per.setAutoProcess(true);
        probe->cloud.xyz.clear();
        for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x)
            probe->cloud.xyz.insert(probe->cloud.xyz.end(), {float(x), float(y), 200.0f});
        probe->cloud.width = probe->cloud.validCount = 64;
        cam.triggerCapture(); QTRY_VERIFY(!cam.busy());
        QTRY_VERIFY_WITH_TIMEOUT(per.isWorkpieceLocated() && !per.busy(), 10000);
        QCOMPARE(per.rawPointCount(), 64); QCOMPARE(per.statistics().value("centerZ").toDouble(), 200.0);
        per.stopProcessing(); QVERIFY(!per.processedSnapshot()); QVERIFY(!per.autoProcess());
    }
    void pointCloudPreviewBurstResponsiveness() {
        CameraController cam([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, {"rvc"});
        auto cloud = std::make_shared<BackendPointCloud>();
        cloud->xyz.reserve(600000 * 3);
        for (int y = 0; y < 600; ++y) for (int x = 0; x < 1000; ++x)
            cloud->xyz.insert(cloud->xyz.end(), {float(x), float(y), float(100 + 20 * std::sin(x / 30.0) + y * 0.1)});
        cloud->width = cloud->validCount = 600000; cloud->height = 1;
        cam.setPreviewPointCloud(cloud);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.frameSource().isEmpty(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.property("pointCloudPreviewBusy").toBool(), 10000);
        QSignalSpy frames(&cam, &CameraController::frameSourceChanged);
        QElapsedTimer elapsed; elapsed.start();
        for (int i = 0; i < 60; ++i) cam.rotatePointCloud(0.5, 0.2);
        const double submitMs = elapsed.nsecsElapsed() / 1000000.0;
        qInfo() << "PREVIEW_BURST points=600000 moves=60 submit_ms=" << submitMs << "synchronous_frames=" << frames.count();
        QVERIFY2(frames.count() <= 1, "连续拖动请求不应逐次同步重绘");
        QVERIFY2(submitMs < 100.0, "提交鼠标增量不应遍历点云或编码图像");
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        QCOMPARE(cam.pointCloudPreviewStatistics().value("yaw").toDouble(), 30.0);
        QVERIFY(qAbs(cam.pointCloudPreviewStatistics().value("pitch").toDouble() - 12.0) < 1e-9);
        QVERIFY(cam.pointCloudPreviewStatistics().value("jobs").toInt() <= 2);
        const auto digest = QCryptographicHash::hash(QByteArray::fromRawData(
            reinterpret_cast<const char *>(cloud->xyz.data()), int(cloud->xyz.size() * sizeof(float))), QCryptographicHash::Sha256);
        cam.beginPointCloudInteraction();
        for (int i = 0; i < 30; ++i) cam.rotatePointCloud(0.5, 0.2);
        int heartbeats = 0;
        QTimer heartbeat; connect(&heartbeat, &QTimer::timeout, this, [&heartbeats] { ++heartbeats; }); heartbeat.start(1);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        const auto drag = cam.pointCloudPreviewStatistics();
        QVERIFY(drag.value("interactive").toBool());
        QVERIFY(drag.value("renderedPoints").toInt() <= drag.value("dragMaxPoints").toInt());
        QVERIFY(heartbeats > 0);
        qInfo() << "PREVIEW_DRAG render_ms=" << drag.value("renderMs") << "points=" << drag.value("renderedPoints");
        cam.endPointCloudInteraction();
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        const auto settled = cam.pointCloudPreviewStatistics();
        QVERIFY(!settled.value("interactive").toBool());
        QVERIFY(settled.value("renderedPoints").toInt() > drag.value("renderedPoints").toInt());
        QVERIFY(settled.value("renderedPoints").toInt() <= settled.value("maxPoints").toInt());
        QCOMPARE(settled.value("yaw").toDouble(), 45.0);
        qInfo() << "PREVIEW_SETTLED render_ms=" << settled.value("renderMs") << "points=" << settled.value("renderedPoints");
        cam.resetPointCloudView(); QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        const QString initial = cam.frameSource();
        cam.beginPointCloudInteraction(); cam.rotatePointCloud(80, 20);
        QCoreApplication::processEvents(); // 允许旧交互帧进入后台，再复位。
        cam.resetPointCloudView();
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        QCOMPARE(cam.frameSource(), initial);
        QTest::qWait(100); QCOMPARE(cam.frameSource(), initial);
        QCOMPARE(QCryptographicHash::hash(QByteArray::fromRawData(
            reinterpret_cast<const char *>(cloud->xyz.data()), int(cloud->xyz.size() * sizeof(float))), QCryptographicHash::Sha256), digest);
        // 同时最多一个工作任务和一个待绘状态，新数据最终替换旧缓存。
        cam.beginPointCloudInteraction(); cam.rotatePointCloud(10, 10);
        QCoreApplication::processEvents();
        auto replacement = std::make_shared<BackendPointCloud>();
        replacement->xyz = {0, 0, 0, 20, 0, 0, 0, 40, 5, 20, 40, 10};
        replacement->width = replacement->validCount = 4; replacement->height = 1;
        cam.setPreviewPointCloud(replacement); cam.resetPointCloudView();
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        CameraController reference([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, {"rvc"});
        reference.setPreviewPointCloud(replacement);
        QTRY_VERIFY_WITH_TIMEOUT(!reference.pointCloudPreviewBusy(), 10000);
        QCOMPARE(cam.frameSource(), reference.frameSource());
        QCOMPARE(cam.pointCloudPreviewStatistics().value("renderedPoints").toInt(), 4);
        // 持续输入也必须产生中间帧，同时遵守刷新提交上限。
        cam.setPreviewPointCloud(cloud); cam.beginPointCloudInteraction();
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        const auto jobsBefore = cam.pointCloudPreviewStatistics().value("jobs").toULongLong();
        const auto framesBefore = cam.pointCloudPreviewStatistics().value("frames").toULongLong();
        QElapsedTimer continuous; continuous.start();
        while (continuous.elapsed() < 500) { cam.rotatePointCloud(0.1, 0.05); QTest::qWait(1); }
        const int duration = int(continuous.elapsed());
        const auto jobsAfter = cam.pointCloudPreviewStatistics().value("jobs").toULongLong();
        const int fps = cam.pointCloudPreviewStatistics().value("refreshHz").toInt();
        QVERIFY(jobsAfter - jobsBefore <= quint64((duration * fps + 999) / 1000 + 1));
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        const auto framesAfter = cam.pointCloudPreviewStatistics().value("frames").toULongLong();
        QVERIFY(framesAfter - framesBefore >= 2);
        qInfo() << "PREVIEW_CONTINUOUS duration_ms=" << duration << "published_frames=" << (framesAfter - framesBefore);
        cam.endPointCloudInteraction(); QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
    }
    void pointCloudPreviewLifecycleAndLimits() {
        auto probe = std::make_shared<CameraProbe>();
        for (int y = 0; y < 300; ++y) for (int x = 0; x < 300; ++x)
            probe->cloud.xyz.insert(probe->cloud.xyz.end(), {float(x), float(y), 100.0f});
        probe->cloud.width = probe->cloud.validCount = 90000; probe->cloud.height = 1;
        CameraController cam([probe](const QString &vendor) { return std::unique_ptr<ICameraBackend>(new ProbeBackend(probe, vendor)); }, {"rvc"});
        cam.connectCamera(); QTRY_VERIFY(cam.isConnected());
        cam.triggerCapture(); QTRY_VERIFY(!cam.busy());
        cam.beginPointCloudInteraction(); cam.rotatePointCloud(25, 15);
        QCoreApplication::processEvents();
        probe->image.width = probe->image.height = 8; probe->image.channels = 1;
        probe->image.format = "mono8"; probe->image.data.assign(64, 128);
        cam.triggerCapture(); QTRY_VERIFY(!cam.busy());
        QVERIFY(!cam.isPointCloudView()); const auto photo = cam.frameSource();
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        QCOMPARE(cam.frameSource(), photo);
        auto ephemeral = std::make_shared<const BackendPointCloud>(probe->cloud);
        std::weak_ptr<const BackendPointCloud> releasedSource = ephemeral;
        cam.setPreviewPointCloud(ephemeral);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        ephemeral.reset();
        cam.beginPointCloudInteraction(); cam.rotatePointCloud(30, 10);
        QCoreApplication::processEvents();
        cam.disconnectCamera(); QTRY_VERIFY(!cam.busy());
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        QVERIFY(cam.frameSource().isEmpty());
        QTRY_VERIFY(releasedSource.expired());
        // 配置的交叉范围和非法值使用安全回退，不产生无界显示缓存。
        QSettings settings;
        settings.setValue("ui/pointCloudPreviewMaxPoints", 12000);
        settings.setValue("ui/pointCloudDragMaxPoints", 50000);
        settings.setValue("ui/pointCloudPreviewFps", 1000);
        auto limited = std::make_unique<CameraController>([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, QStringList{"rvc"});
        settings.remove("ui/pointCloudPreviewMaxPoints"); settings.remove("ui/pointCloudDragMaxPoints"); settings.remove("ui/pointCloudPreviewFps");
        QCOMPARE(limited->pointCloudPreviewStatistics().value("refreshHz").toInt(), 30);
        auto input = std::make_shared<const BackendPointCloud>(probe->cloud);
        limited->setPreviewPointCloud(input);
        QTRY_VERIFY_WITH_TIMEOUT(!limited->pointCloudPreviewBusy(), 10000);
        QVERIFY(limited->pointCloudPreviewStatistics().value("renderedPoints").toInt() <= 12000);
        limited->beginPointCloudInteraction(); limited->rotatePointCloud(20, 5);
        QCoreApplication::processEvents();
        limited.reset(); QCoreApplication::processEvents(); // 活动任务销毁不访问已释放控制器。
    }
    void pointCloudWheelZoom() {
        auto cloud = std::make_shared<BackendPointCloud>();
        for (int y = 0; y < 40; ++y) for (int x = 0; x < 60; ++x)
            cloud->xyz.insert(cloud->xyz.end(), {float(x), float(y), float(100 + 5 * std::sin(x / 8.0))});
        cloud->width = cloud->validCount = 2400; cloud->height = 1;
        const auto digest = QCryptographicHash::hash(QByteArray::fromRawData(
            reinterpret_cast<const char *>(cloud->xyz.data()), int(cloud->xyz.size() * sizeof(float))), QCryptographicHash::Sha256);
        CameraController cam([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, {"rvc"});
        cam.setPreviewPointCloud(cloud);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        const QString initial = cam.frameSource();
        QVERIFY(!initial.isEmpty());
        QCOMPARE(cam.pointCloudPreviewStatistics().value("zoom").toDouble(), 1.0);

        // 向上放大、向下缩小：图像与已渲染倍率都随事件变化。
        cam.zoomPointCloud(120);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        QVERIFY(cam.frameSource() != initial);
        const double zoomIn = cam.pointCloudPreviewStatistics().value("zoom").toDouble();
        QVERIFY(zoomIn > 1.0);
        const QString zoomedInImage = cam.frameSource();
        cam.zoomPointCloud(-120);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        const double zoomOut = cam.pointCloudPreviewStatistics().value("zoom").toDouble();
        QVERIFY(zoomOut < zoomIn);
        QVERIFY(cam.frameSource() != zoomedInImage);

        // 非有限值与零增量被忽略，不提交新帧。
        const QString beforeInvalid = cam.frameSource();
        const double zoomBeforeInvalid = cam.pointCloudPreviewStatistics().value("zoom").toDouble();
        QSignalSpy frames(&cam, &CameraController::frameSourceChanged);
        cam.zoomPointCloud(0);
        cam.zoomPointCloud(std::numeric_limits<double>::quiet_NaN());
        cam.zoomPointCloud(std::numeric_limits<double>::infinity());
        QCOMPARE(frames.count(), 0);
        QCOMPARE(cam.pointCloudPreviewStatistics().value("zoom").toDouble(), zoomBeforeInvalid);
        QCOMPARE(cam.frameSource(), beforeInvalid);

        // 上下限饱和：倍率不再越界，饱和后不再产生新帧。
        for (int i = 0; i < 40; ++i) cam.zoomPointCloud(120);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        const double maxZoom = cam.pointCloudPreviewStatistics().value("zoom").toDouble();
        QVERIFY(maxZoom <= 8.0 + 1e-9);
        const QString atMax = cam.frameSource();
        cam.zoomPointCloud(120);
        QCoreApplication::processEvents();
        QCOMPARE(cam.frameSource(), atMax);
        for (int i = 0; i < 80; ++i) cam.zoomPointCloud(-120);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        const double minZoom = cam.pointCloudPreviewStatistics().value("zoom").toDouble();
        QVERIFY(minZoom >= 0.2 - 1e-9);

        // 复位同时恢复方向、倍率与初始图像。
        cam.rotatePointCloud(30, 12);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        cam.resetPointCloudView();
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        QCOMPARE(cam.pointCloudPreviewStatistics().value("zoom").toDouble(), 1.0);
        QCOMPARE(cam.pointCloudPreviewStatistics().value("yaw").toDouble(), 0.0);
        QCOMPARE(cam.frameSource(), initial);
        QCOMPARE(QCryptographicHash::hash(QByteArray::fromRawData(
            reinterpret_cast<const char *>(cloud->xyz.data()), int(cloud->xyz.size() * sizeof(float))), QCryptographicHash::Sha256), digest);
    }
    void pointCloudVisiblePick() {
        auto cloud = std::make_shared<BackendPointCloud>();
        // 先放背层再放前层，验证拾取按可见深度而不是写入顺序。
        for (int y = 0; y < 21; ++y) for (int x = 0; x < 21; ++x)
            cloud->xyz.insert(cloud->xyz.end(), {float(x), float(y), -100.0f});
        for (int y = 0; y < 21; ++y) for (int x = 0; x < 21; ++x)
            cloud->xyz.insert(cloud->xyz.end(), {float(x), float(y), 0.0f});
        cloud->width = cloud->validCount = 21 * 21 * 2; cloud->height = 1;
        CameraController cam([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, {"rvc"});
        cam.setPointCloudViewport(640, 480);
        cam.setPreviewPointCloud(cloud);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        QVERIFY(cam.pointCloudFrameId() > 0);
        const quint64 frameId = cam.pointCloudFrameId();
        QSignalSpy picked(&cam, &CameraController::pointPicked);
        QSignalSpy rejected(&cam, &CameraController::pointPickRejected);

        cam.pickPointCloud(0.5, 0.5, frameId);
        QTRY_VERIFY_WITH_TIMEOUT(picked.count() + rejected.count() > 0, 5000);
        QVERIFY2(rejected.isEmpty(), "拾取不应被拒绝");
        QCOMPARE(picked.count(), 1);
        const QVariantMap hit = picked.takeFirst().at(0).toMap();
        QCOMPARE(hit.value("status").toString(), QStringLiteral("hit"));
        QVERIFY(hit.value("ok").toBool());
        QVERIFY(hit.value("ambiguous").toBool());
        QCOMPARE(hit.value("frameId").toULongLong(), frameId);
        const QVariantList position = hit.value("position").toList();
        QCOMPARE(position.size(), 3);
        QVERIFY(qAbs(position.at(2).toDouble()) < 1e-6); // 可见前层 z=0，不是背层 -100
        const int pointIndex = hit.value("pointIndex").toInt();
        QVERIFY(pointIndex >= 0 && pointIndex < cloud->validCount);
        QCOMPARE(double(cloud->xyz[size_t(pointIndex) * 3 + 2]), 0.0);

        // 图像留白不吸附到远处表面。
        cam.pickPointCloud(0.99, 0.01, frameId);
        QTRY_VERIFY_WITH_TIMEOUT(picked.count() == 1, 5000);
        const QVariantMap blank = picked.takeFirst().at(0).toMap();
        QCOMPARE(blank.value("status").toString(), QStringLiteral("blank"));
        QVERIFY(!blank.value("ok").toBool());

        // 视图改变后旧帧版本必须被拒绝，不能把旧点击套用到新画面。
        cam.rotatePointCloud(8, 4);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 10000);
        QVERIFY(cam.pointCloudFrameId() > frameId);
        cam.pickPointCloud(0.5, 0.5, frameId);
        QTRY_VERIFY_WITH_TIMEOUT(rejected.count() >= 1, 5000);
        QCOMPARE(rejected.last().at(0).toString(), QStringLiteral("PICK_STALE_FRAME"));
    }
    void fieldSamplePreviewPickIfProvided() {
        const QString path = qEnvironmentVariable("SANDING_SAMPLE_PCD");
        if (path.isEmpty()) QSKIP("未提供 SANDING_SAMPLE_PCD，跳过现场样件预览/拾取校验");
        CameraController cam([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, {"rvc"});
        cam.loadPointCloud(path);
        QTRY_VERIFY_WITH_TIMEOUT(!cam.busy(), 30000);
        QVERIFY(cam.pointCloudCount() > 100000);
        cam.setPointCloudViewport(960, 720);
        cam.setPreviewPointCloud(cam.pointCloudSnapshot());
        QTRY_VERIFY_WITH_TIMEOUT(!cam.pointCloudPreviewBusy(), 30000);
        QVERIFY(cam.pointCloudFrameId() > 0);
        const quint64 frameId = cam.pointCloudFrameId();
        QSignalSpy picked(&cam, &CameraController::pointPicked);
        QSignalSpy rejected(&cam, &CameraController::pointPickRejected);
        QElapsedTimer timer; timer.start();
        cam.pickPointCloud(0.5, 0.5, frameId);
        QTRY_VERIFY_WITH_TIMEOUT(picked.count() + rejected.count() > 0, 10000);
        const double pickMs = timer.nsecsElapsed() / 1e6;
        QVERIFY2(rejected.isEmpty(), "现场样件中心拾取不应被拒绝");
        const QVariantMap result = picked.takeFirst().at(0).toMap();
        qInfo() << "FIELD_SAMPLE pick_ms=" << pickMs << "status=" << result.value("status").toString()
                << "ambiguous=" << result.value("ambiguous").toBool()
                << "frameId=" << frameId << "points=" << cam.pointCloudCount();
        QVERIFY(result.value("status").toString() == QStringLiteral("hit") ||
                result.value("status").toString() == QStringLiteral("blank"));
    }
    void planningSelectionToolState() {
        BackendPointCloud surface;
        // 0.5 mm 间距的密集平面，保证 640×480 预览中点击位置落在可见点上。
        for (int y = 0; y < 100; ++y) for (int x = 0; x < 100; ++x)
            surface.xyz.insert(surface.xyz.end(), {float(x) * 0.5f, float(y) * 0.5f, 0.0f});
        surface.width = surface.validCount = 10000; surface.height = 1;
        QString error; const QString path = temp.filePath("selection_surface.ply");
        QVERIFY(PointCloudIO::save(path, surface, error));
        CameraController camera([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, {"rvc"});
        PerceptionController perception; perception.setCameraController(&camera);
        PlanningController planning; planning.setPerceptionController(&perception); planning.setCameraController(&camera);
        camera.loadPointCloud(path); QTRY_VERIFY(!camera.busy());
        QVERIFY(perception.setParameters({{"voxelMm", 0.05}, {"radiusMm", 0.3}, {"minNeighbors", 0},
                                          {"largestCluster", true}}));
        perception.startProcessing(); QTRY_VERIFY(!perception.busy()); QVERIFY(perception.processedSnapshot());
        camera.setPointCloudPointSize(6);
        camera.setPointCloudViewport(640, 480);
        camera.setInspectionPreview("processed", camera.pointCloudSnapshot(), perception.processedSnapshot());
        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
        QTRY_VERIFY(camera.pointCloudFrameId() > 0);
        QVERIFY(planning.faceSelectionAvailable());
        QVERIFY(planning.roiSelectionAvailable());
        // 选择绑定处理图层：切到原始图层时禁止面/线工具，避免把参考层当成打磨面。
        camera.setInspectionPreview("raw", camera.pointCloudSnapshot(), perception.processedSnapshot());
        QTRY_VERIFY(!planning.faceSelectionAvailable());
        QVERIFY(!planning.beginSelectionTool("faceRect"));
        camera.setInspectionPreview("processed", camera.pointCloudSnapshot(), perception.processedSnapshot());
        QTRY_VERIFY(planning.faceSelectionAvailable());
        QTRY_VERIFY(!camera.pointCloudPreviewBusy());
        QTRY_VERIFY(camera.pointCloudFrameId() > 0);

        QSignalSpy errors(&planning, &PlanningController::selectionError);
        QCOMPARE(planning.selectionTool(), QStringLiteral("browse"));
        QVERIFY(!planning.beginSelectionTool("unknown"));
        QCOMPARE(errors.count(), 1);

        // 手动线：每次点击异步拾取，工具保持激活；完成后回到浏览并保留草稿。
        QVERIFY(planning.beginSelectionTool("line"));
        QCOMPARE(planning.selectionTool(), QStringLiteral("line"));
        QVERIFY(planning.selectionActive());
        QVERIFY(planning.addLinePoint(0.45, 0.5, camera.pointCloudFrameId()));
        QTRY_COMPARE_WITH_TIMEOUT(planning.selectionPointCount(), 1, 5000);
        QVERIFY(planning.addLinePoint(0.55, 0.5, camera.pointCloudFrameId()));
        QTRY_COMPARE_WITH_TIMEOUT(planning.selectionPointCount(), 2, 5000);
        QVERIFY(planning.finishSelectionTool());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.lineFitBusy(), 10000);
        QTRY_COMPARE(planning.selectionTool(), QStringLiteral("browse"));
        QCOMPARE(planning.selectionPointCount(), 2);
        QVERIFY(planning.lineFitValid());
        QVERIFY(planning.selectionHint().contains(QStringLiteral("贴面校验通过")));

        // P1.6 控制点编辑：插点、移动、反向、闭合与删除约束。
        QVERIFY(planning.beginSelectionTool("line"));
        QVERIFY(planning.insertLinePoint(0, 0.5, 0.5, camera.pointCloudFrameId()));
        QTRY_COMPARE_WITH_TIMEOUT(planning.selectionPointCount(), 3, 5000);
        QVERIFY(planning.setLineClosed(true));
        QVERIFY(!planning.removeLinePoint(0)); // 闭合线不能少于三个点。
        QVERIFY(planning.setLineClosed(false));
        const QVariantList beforeMove = planning.linePoints();
        QVERIFY(planning.moveLinePoint(0, 0.52, 0.5, camera.pointCloudFrameId()));
        QTRY_VERIFY_WITH_TIMEOUT(planning.linePoints() != beforeMove, 5000);
        QVERIFY(planning.reverseLine());
        QVERIFY(planning.removeLinePoint(0));
        QCOMPARE(planning.selectionPointCount(), 2);
        planning.cancelSelectionTool();

        // 矩形选面：提交后立即回到浏览，异步结果只更新草稿统计。
        QVERIFY(planning.beginSelectionTool("faceRect"));
        QCOMPARE(planning.selectionTool(), QStringLiteral("faceRect"));
        QVERIFY(planning.submitRectangleSelection(0.3, 0.3, 0.7, 0.7, camera.pointCloudFrameId()));
        QCOMPARE(planning.selectionTool(), QStringLiteral("browse"));
        QTRY_VERIFY_WITH_TIMEOUT(planning.facePointCount() > 0, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(planning.faceComponentCount() > 0, 10000);
        QVERIFY(planning.faceComponentSummary().contains(QStringLiteral("连通面")));
        QVERIFY(planning.selectionBounds().value("count").toInt() > 0);

        // 多边形选面：顶点持续累积，闭合后同样只取可见前层并分离连通面。
        QVERIFY(planning.beginSelectionTool("facePolygon"));
        QVERIFY(planning.addPolygonPoint(0.3, 0.3));
        QVERIFY(planning.addPolygonPoint(0.7, 0.3));
        QVERIFY(planning.addPolygonPoint(0.5, 0.7));
        QCOMPARE(planning.polygonPointCount(), 3);
        QVERIFY(planning.polygonPoints().size() == 3);
        QVERIFY(planning.finishPolygonSelection(camera.pointCloudFrameId()));
        QCOMPARE(planning.selectionTool(), QStringLiteral("browse"));
        QTRY_VERIFY_WITH_TIMEOUT(planning.facePointCount() > 0, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(planning.faceComponentCount() > 0, 10000);

        // 种子扩展：平面全部连通；减去/添加/禁磨区改变草稿但不改变源点云。
        const int polygonCount = planning.facePointCount();
        planning.cancelSelectionTool();
        QVERIFY(planning.beginSelectionTool("faceSeed"));
        QVERIFY(planning.expandFromSeed(0.5, 0.5, camera.pointCloudFrameId()));
        QTRY_VERIFY_WITH_TIMEOUT(planning.selectionTool() == QStringLiteral("browse"), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(planning.facePointCount() > 0, 10000);
        const int seeded = planning.facePointCount();
        QVERIFY(seeded > polygonCount);

        QVERIFY(planning.setSelectionCombineMode(QStringLiteral("subtract")));
        QVERIFY(planning.beginSelectionTool("faceRect"));
        QVERIFY(planning.submitRectangleSelection(0.4, 0.4, 0.6, 0.6, camera.pointCloudFrameId()));
        QTRY_VERIFY_WITH_TIMEOUT(planning.facePointCount() < seeded, 10000);
        const int subtracted = planning.facePointCount();

        QVERIFY(planning.setSelectionCombineMode(QStringLiteral("add")));
        QVERIFY(planning.beginSelectionTool("faceRect"));
        QVERIFY(planning.submitRectangleSelection(0.4, 0.4, 0.6, 0.6, camera.pointCloudFrameId()));
        QTRY_VERIFY_WITH_TIMEOUT(planning.facePointCount() > subtracted, 10000);

        QVERIFY(planning.setSelectionCombineMode(QStringLiteral("exclude")));
        QVERIFY(planning.beginSelectionTool("faceRect"));
        QVERIFY(planning.submitRectangleSelection(0.4, 0.4, 0.6, 0.6, camera.pointCloudFrameId()));
        QTRY_VERIFY_WITH_TIMEOUT(planning.exclusionCount() == 1, 10000);
        const int afterExclude = planning.facePointCount();
        QVERIFY(afterExclude < seeded);

        QVERIFY(planning.setSelectionCombineMode(QStringLiteral("replace")));
        QVERIFY(planning.beginSelectionTool("faceSeed"));
        QVERIFY(planning.expandFromSeed(0.5, 0.5, camera.pointCloudFrameId()));
        QTRY_VERIFY_WITH_TIMEOUT(planning.selectionTool() == QStringLiteral("browse"), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(planning.facePointCount() > 0, 10000);
        QVERIFY(planning.facePointCount() < seeded); // 禁磨区点仍被排除。
        QCOMPARE(planning.exclusionCount(), 1);
        planning.clearExclusions();
        QCOMPARE(planning.exclusionCount(), 0);

        // 目标对象化与多目标编辑事务：提交当前选面草稿、重命名、复制、排序、启停、删除和撤销/重做。
        const int targetsBefore = planning.targetCount();
        QVERIFY(planning.commitFaceDraftAsTargets());
        QVERIFY(planning.targetCount() > targetsBefore);
        QString faceId = planning.selectedTargetId();
        QVERIFY(!faceId.isEmpty());
        QVERIFY(planning.selectedTarget().value("areaMm2").toDouble() > 0.0);
        QVERIFY(planning.selectedTarget().value("areaMethod").toString().contains(QStringLiteral("plane_grid")));
        QVERIFY(planning.selectedTarget().value("boundaryCount").toInt() > 0);
        QVERIFY(planning.renameTarget(faceId, QStringLiteral("测试打磨面")));
        QCOMPARE(planning.selectedTarget().value("name").toString(), QStringLiteral("测试打磨面"));
        planning.undoTargets();
        QVERIFY(planning.selectedTarget().value("name").toString() != QStringLiteral("测试打磨面"));
        planning.redoTargets();
        QCOMPARE(planning.selectedTarget().value("name").toString(), QStringLiteral("测试打磨面"));

        const int beforeDuplicate = planning.targetCount();
        QVERIFY(planning.duplicateTarget(faceId));
        QCOMPARE(planning.targetCount(), beforeDuplicate + 1);
        QVERIFY(planning.moveTarget(planning.selectedTargetId(), -1));
        QVERIFY(planning.setTargetEnabled(faceId, false));
        bool disabledFound = false;
        for (const QVariant &item : planning.targets()) {
            const QVariantMap map = item.toMap();
            if (map.value("id").toString() == faceId) {
                disabledFound = true;
                QVERIFY(!map.value("enabled").toBool());
            }
        }
        QVERIFY(disabledFound);
        QVERIFY(planning.setTargetEnabled(faceId, true));
        QVERIFY(planning.removeTarget(planning.selectedTargetId()));
        QCOMPARE(planning.targetCount(), beforeDuplicate);
        planning.undoTargets();
        QCOMPARE(planning.targetCount(), beforeDuplicate + 1);
        int undoSteps = 0;
        while (planning.targetCount() != beforeDuplicate && planning.canUndoTargets() && undoSteps++ < 16)
            planning.undoTargets();
        QCOMPARE(planning.targetCount(), beforeDuplicate);
        planning.redoTargets();
        QCOMPARE(planning.targetCount(), beforeDuplicate + 1);

        // 手动线草稿同样可对象化，线宽未配置时保持草稿。
        QVERIFY(planning.beginSelectionTool("line"));
        QVERIFY(planning.addLinePoint(0.45, 0.5, camera.pointCloudFrameId()));
        QTRY_COMPARE_WITH_TIMEOUT(planning.selectionPointCount(), 1, 5000);
        QVERIFY(planning.addLinePoint(0.55, 0.5, camera.pointCloudFrameId()));
        QTRY_COMPARE_WITH_TIMEOUT(planning.selectionPointCount(), 2, 5000);
        QVERIFY(planning.finishSelectionTool());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.lineFitBusy(), 10000);
        QTRY_COMPARE(planning.selectionTool(), QStringLiteral("browse"));
        QVERIFY(planning.lineFitValid());
        const int beforeLine = planning.targetCount();
        QVERIFY(planning.commitLineDraftAsTarget());
        QCOMPARE(planning.targetCount(), beforeLine + 1);
        QCOMPARE(planning.selectedTarget().value("kind").toString(), QStringLiteral("line"));
        QVERIFY(planning.selectedTarget().value("widthMm").toDouble() < 0);
        QVERIFY(planning.selectedTarget().value("lengthMm").toDouble() > 0.0);
        QVERIFY(planning.selectedTarget().value("samplePointCount").toInt() > 1);
        QVERIFY(planning.selectedTarget().value("qualityChecked").toBool());
        QVERIFY(planning.selectedTarget().value("qualityPassed").toBool());

        // P1.8 线工艺属性：线宽范围、偏置、道数、法向侧别、方向与带宽校验。
        const QString lineId = planning.selectedTargetId();
        QVERIFY(!planning.setTargetLineWidth(lineId, 0.0));      // 低于配置下限。
        QVERIFY(!planning.setTargetLineWidth(lineId, 9999.0));   // 超过配置上限。
        QVERIFY(!planning.setTargetLinePasses(lineId, 0));
        QVERIFY(!planning.setTargetNormalSide(lineId, 0, 0, 0));
        // 面目标不接受线工艺属性。
        QVERIFY(!planning.setTargetLineWidth(faceId, 4.0));
        QVERIFY(planning.setTargetLineWidth(lineId, 4.0));
        QVERIFY(planning.setTargetLineOffset(lineId, 0.2));
        QVERIFY(planning.setTargetLinePasses(lineId, 2));
        QVERIFY(planning.setTargetNormalSide(lineId, 0, 0, -1));
        QVERIFY(planning.setTargetDirectionReversed(lineId, true));
        QCOMPARE(planning.selectedTarget().value("widthMm").toDouble(), 4.0);
        QCOMPARE(planning.selectedTarget().value("passes").toInt(), 2);
        QCOMPARE(planning.selectedTarget().value("directionReversed").toBool(), true);
        QVERIFY(planning.selectedTarget().value("normalSideZ").toDouble() < 0.0);
        // 线宽已配置但带宽未校验，只能保持草稿。
        QCOMPARE(planning.selectedTarget().value("state").toString(), QStringLiteral("DRAFT"));
        QVERIFY(planning.selectedTarget().value("issues").toString().contains(QStringLiteral("带宽")));

        QVERIFY(planning.validateTargetLineBand(lineId));
        QTRY_VERIFY_WITH_TIMEOUT(!planning.lineBandBusy(), 10000);
        QVERIFY(planning.selectedTarget().value("bandChecked").toBool());
        QVERIFY(planning.selectedTarget().value("bandPassed").toBool());
        QCOMPARE(planning.selectedTarget().value("state").toString(), QStringLiteral("READY"));
        QVERIFY(planning.selectedTarget().value("bandMessage").toString().contains(QStringLiteral("通过")));

        // 绑定到带中央孔洞的面后，带宽越出所属面；旧带宽结论失效。
        QVERIFY(planning.setTargetBelongsToFace(lineId, faceId));
        QCOMPARE(planning.selectedTarget().value("belongsToFaceId").toString(), faceId);
        QVERIFY(!planning.selectedTarget().value("bandChecked").toBool());
        QCOMPARE(planning.selectedTarget().value("state").toString(), QStringLiteral("DRAFT"));
        QVERIFY(planning.validateTargetLineBand(lineId));
        QTRY_VERIFY_WITH_TIMEOUT(!planning.lineBandBusy(), 10000);
        QVERIFY(planning.selectedTarget().value("bandChecked").toBool());
        QVERIFY(!planning.selectedTarget().value("bandPassed").toBool());
        QVERIFY(planning.selectedTarget().value("bandMessage").toString().contains(QStringLiteral("所属面")));
        QCOMPARE(planning.selectedTarget().value("state").toString(), QStringLiteral("DRAFT"));

        // 删除所属面会解除绑定并撤销带宽结论，避免悬空引用。
        QVERIFY(planning.removeTarget(faceId));
        QCOMPARE(planning.selectedTarget().value("belongsToFaceId").toString(), QString());
        QVERIFY(!planning.selectedTarget().value("bandChecked").toBool());

        // 点云/标定变化使已有目标待更新，不自动恢复确认。
        perception.invalidateCalibration();
        const QVariantList staleTargets = planning.targets();
        QVERIFY(!staleTargets.isEmpty());
        for (const QVariant &item : staleTargets)
            QCOMPARE(item.toMap().value("state").toString(), QStringLiteral("STALE"));

        planning.clearTargets();
        QCOMPARE(planning.targetCount(), 0);
        QVERIFY(planning.beginSelectionTool("roi"));
        QCOMPARE(planning.selectionTool(), QStringLiteral("roi"));
        QVERIFY(planning.beginSelectionTool("line"));
        QCOMPARE(planning.selectionTool(), QStringLiteral("line"));
        planning.cancelSelectionTool();
        QCOMPARE(planning.selectionTool(), QStringLiteral("browse"));
        QCOMPARE(planning.selectionPointCount(), 0);
    }
    void workflowFormalPlanningBlockedAndExplicitDemo() {
        loadCloud();
        prepareInspection(perception);
        workflow.confirmRegion();
        QCOMPARE(workflow.currentStep(), 3);
        workflow.generateTrajectory();
        QCOMPARE(workflow.currentStep(), 3);
        QVERIFY(workflow.message().contains("演示"));
        QVERIFY(workflow.message().contains("显式"));
        QVERIFY(!planning.pathPlanAvailable());
        QCOMPARE(planning.trajectoryPoints(), 0);
        // 显式演示入口独立选择，不参与正式规划交接，也不批准执行。
        workflow.generateDemoTrajectory();
        QCOMPARE(workflow.currentStep(), 4);
        QCOMPARE(planning.pathPlanMode(), QStringLiteral("demo"));
        QVERIFY(!planning.pathPlanHandoffAllowed());
        QVERIFY(!planning.pathPlanAvailable());
        workflow.confirmPreview();
        QCOMPARE(workflow.currentStep(), 5);
        QVERIFY(!execution.executionState().isEmpty());
        QCOMPARE(execution.executionState(), QStringLiteral("IDLE"));
        // 忙碌或任务切换时禁止回退，刷新不重复动作；任务切换丢弃旧结果。
        workflow.startDemo();
        QCOMPARE(execution.executionState(), QStringLiteral("RUNNING"));
        QVERIFY(workflow.busy());
        workflow.goBack();
        QCOMPARE(workflow.currentStep(), 5);
        workflow.refresh();
        QCOMPARE(workflow.currentStep(), 5);
        execution.stopExecution();
        task.newTask("切换任务", "operator");
        QCOMPARE(workflow.currentStep(), 0);
        QVERIFY(!planning.pathPlanAvailable());
    }

    void grindingPathPlanningControllerFlow() {
        BackendPointCloud surface;
        for (int y = 0; y < 100; ++y) for (int x = 0; x < 100; ++x)
            surface.xyz.insert(surface.xyz.end(), {float(x) * 0.5f, float(y) * 0.5f, 0.0f});
        surface.width = surface.validCount = 10000; surface.height = 1;
        QString error; const QString path = temp.filePath("path_surface.ply");
        QVERIFY(PointCloudIO::save(path, surface, error));
        CameraController camera([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, {"rvc"});
        PerceptionController perception; perception.setCameraController(&camera);
        PlanningController planning; planning.setPerceptionController(&perception); planning.setCameraController(&camera);
        ExecutionController offlineExecution;
        auto flow = std::make_unique<WorkflowController>(&camera, &perception, &planning,
                                                        &offlineExecution, &safety, &task);
        camera.loadPointCloud(path); QTRY_VERIFY(!camera.busy());
        QVERIFY(perception.setParameters({{"voxelMm", 0.05}, {"radiusMm", 0.3}, {"minNeighbors", 0},
                                          {"largestCluster", true}}));
        QVERIFY(perception.setStageParameters(0, {{"sourceConfirmed", true}, {"sourceFrame", "offline_path"}}));
        QVERIFY(perception.setStageParameters(2, {{"statisticalEnabled", false}}));
        QVERIFY(perception.setStageParameters(3, {{"fixtureConfirmed", true}}));
        QVERIFY(perception.setStageParameters(4, {{"normalK", 16}, {"normalRadiusMm", 5.0}}));
        QVERIFY(perception.setStageParameters(5, {{"referenceDefined", true}, {"referenceMinX", 0}, {"referenceMaxX", 50},
            {"referenceMinY", 0}, {"referenceMaxY", 50}, {"referenceZ", 0}, {"referenceCellMm", 5},
            {"toleranceMm", 0.5}, {"minCoverage", 0.5}, {"minNormalRatio", 0.0}, {"maxResidualMm", 1.0}}));
        perception.startStage(0, true);
        QTRY_VERIFY_WITH_TIMEOUT(!perception.busy(), 20000);
        QVERIFY2(perception.canConfirmPlanning(), qPrintable(perception.statusMessage()));
        perception.showInspectionPreview("processed", false, false, false, false, 1);
        camera.setPointCloudPointSize(6);
        camera.setPointCloudViewport(640, 480);
        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(camera.pointCloudFrameId() > 0, 5000);

        QVERIFY(planning.beginSelectionTool("faceRect"));
        QVERIFY(planning.submitRectangleSelection(0.25, 0.25, 0.75, 0.75, camera.pointCloudFrameId()));
        QTRY_VERIFY_WITH_TIMEOUT(planning.faceComponentCount() > 0, 10000);
        QVERIFY(planning.commitFaceDraftAsTargets());
        const QString pathFaceId = planning.selectedTargetId();
        QVERIFY(planning.beginSelectionTool("line"));
        QVERIFY(planning.addLinePoint(0.35, 0.5, camera.pointCloudFrameId()));
        QTRY_COMPARE_WITH_TIMEOUT(planning.selectionPointCount(), 1, 5000);
        QVERIFY(planning.addLinePoint(0.65, 0.5, camera.pointCloudFrameId()));
        QTRY_COMPARE_WITH_TIMEOUT(planning.selectionPointCount(), 2, 5000);
        QVERIFY(planning.finishSelectionTool());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.lineFitBusy(), 10000);
        QVERIFY(planning.lineFitValid());
        QVERIFY(planning.commitLineDraftAsTarget());
        const QString lineId = planning.selectedTargetId();
        QVERIFY(planning.setTargetLineWidth(lineId, 4.0));
        QVERIFY(planning.setTargetBelongsToFace(lineId, pathFaceId));
        QVERIFY(planning.validateTargetLineBand(lineId));
        QTRY_VERIFY_WITH_TIMEOUT(!planning.lineBandBusy(), 10000);
        QVERIFY(planning.confirmTargets());
        flow->confirmRegion();
        QCOMPARE(flow->currentStep(), 3);
        QVERIFY(planning.planningInputValid());
        planning.setPathEffectiveWidthMm(10.0);
        planning.setPathEdgeMarginMm(0.0);
        planning.setPathPasses(1);
        QVERIFY(planning.setPathScanDirection(1, 0, 0));

        // 工艺路径异步生成：必须有真实指标与同源批次摘要，未定时不报固定工时。
        QSignalSpy finished(&planning, &PlanningController::pathPlanningFinished);
        QSignalSpy generated(&planning, &PlanningController::trajectoryGenerated);
        QSignalSpy restored(&planning, &PlanningController::pathPlanRestoredForPreview);
        flow->generateTrajectory();
        QTRY_VERIFY_WITH_TIMEOUT(!planning.pathPlanBusy(), 15000);
        QVERIFY2(planning.pathPlanHandoffAllowed(), qPrintable(planning.pathPlanStatus()));
        QCOMPARE(planning.pathPlanMode(), QStringLiteral("planned"));
        QCOMPARE(flow->currentStep(), 4);
        flow->confirmPreview();
        QCOMPARE(flow->currentStep(), 4);
        QVERIFY(flow->message().contains(QStringLiteral("离线预检")));
        QVERIFY(!planning.runOfflinePreview(QString()));
        flow->confirmPreview();
        QCOMPARE(flow->currentStep(), 4);
        flow->startDemo();
        QCOMPARE(offlineExecution.executionState(), QStringLiteral("IDLE"));
        const QString previewUrl = QUrl::fromLocalFile(QStringLiteral(SANDING_PROJECT_ROOT)
            + QStringLiteral("/tests/fixtures/offline-preview.json")).toString();
        QVERIFY(planning.runOfflinePreview(previewUrl));
        QVERIFY(!planning.runOfflinePreview(previewUrl));
        planning.cancelOfflinePreview();
        QTRY_VERIFY_WITH_TIMEOUT(!planning.offlinePreviewBusy(), 10000);
        QVERIFY(!planning.offlinePreviewResult().value("ok").toBool());
        QVERIFY(planning.runOfflinePreview(previewUrl));
        QTRY_VERIFY_WITH_TIMEOUT(!planning.offlinePreviewBusy(), 20000);
        const auto preview = planning.offlinePreviewResult();
        QVERIFY2(preview.value("ok").toBool(), qPrintable(planning.offlinePreviewStatus()));
        QVERIFY(!preview.value("hardwareValidated").toBool());
        QVERIFY(preview.value("totalDurationSec").toDouble() > 0);
        // 离线预检未确认前不能保存为完成结果。
        const QString offlineResultPath = temp.filePath("offline_result.json");
        flow->saveResult(QUrl::fromLocalFile(offlineResultPath).toString());
        QVERIFY(!QFile::exists(offlineResultPath));
        flow->confirmPreview();
        QCOMPARE(flow->currentStep(), 5);
        flow->startDemo();
        QCOMPARE(offlineExecution.executionState(), QStringLiteral("IDLE"));
        // 保存失败不显示完成；重试成功后核对模式、版本与摘要。
        flow->saveResult(QUrl::fromLocalFile(temp.filePath("missing/offline_result.json")).toString());
        QVERIFY(flow->message().contains("保存失败"));
        QVERIFY(!QFile::exists(offlineResultPath));
        QCOMPARE(flow->currentStep(), 5);
        flow->saveResult(QUrl::fromLocalFile(offlineResultPath).toString());
        QVERIFY2(QFile::exists(offlineResultPath), qPrintable(flow->message()));
        QFile offlineResultFile(offlineResultPath); QVERIFY(offlineResultFile.open(QIODevice::ReadOnly));
        const QJsonObject offlineResult = QJsonDocument::fromJson(offlineResultFile.readAll()).object();
        QCOMPARE(offlineResult.value("mode").toString(), QStringLiteral("offline"));
        QVERIFY(!offlineResult.value("hardwareValidated").toBool());
        QVERIFY(!offlineResult.value("executionAllowed").toBool());
        QVERIFY(offlineResult.value("offlineOnly").toBool());
        QVERIFY(!offlineResult.value("reportDigest").toString().isEmpty());
        QVERIFY(!offlineResult.value("pathDigest").toString().isEmpty());
        QVERIFY(!offlineResult.value("configDigest").toString().isEmpty());
        QVERIFY(!offlineResult.value("batchDigest").toString().isEmpty());
        QVERIFY(offlineResult.value("totalDurationSec").toDouble() > 0);
        QCOMPARE(flow->currentStep(), 5);
        flow->startDemo();
        QCOMPARE(offlineExecution.executionState(), QStringLiteral("IDLE"));
        QVERIFY(planning.setJointStartConfiguration(10,25,30,5,40,20));
        QVERIFY(planning.offlinePreviewResult().isEmpty());
        QCOMPARE(flow->currentStep(), 4);
        flow.reset();
        QVERIFY(planning.pathPlanAvailable());
        QVERIFY(planning.trajectoryPoints() > 0);
        QVERIFY(planning.pathLengthM() > 0.0);
        QVERIFY(!planning.pathTimeKnown());
        QCOMPARE(planning.estimatedTimeSec(), 0.0);
        QVERIFY(finished.count() >= 1);
        QCOMPARE(finished.last().at(0).toBool(), true);
        QVERIFY(generated.count() >= 1);
        const QVariantMap planMap = planning.pathPlan();
        QVERIFY(!planMap.value("batchDigest").toString().isEmpty());
        QVERIFY(!planMap.value("hardwareValidated").toBool());
        const QVariantList segments = planMap.value("segments").toList();
        QVERIFY(segments.size() >= 4);
        for (const QVariant &item : segments) {
            const QVariantMap seg = item.toMap();
            QCOMPARE(seg.value("coordinateFrame").toString(), QStringLiteral("workpiece"));
            QVERIFY(!seg.value("batchDigest").toString().isEmpty());
            QVERIFY(seg.value("points").toList().size() >= 2);
            QVERIFY(seg.value("normals").toList().size() == seg.value("points").toList().size());
            QVERIFY(seg.value("tangents").toList().size() == seg.value("points").toList().size());
            QVERIFY(!seg.value("processRef").toString().isEmpty());
            QVERIFY(!seg.value("version").toString().isEmpty());
        }
        const QVariantMap metrics = planning.pathPlanMetrics();
        QVERIFY(metrics.value("coverageKnown").toBool());
        QVERIFY(metrics.value("nominalSpacingMm").toDouble() > 0.0);
        QVERIFY(!metrics.value("timeKnown").toBool());
        QVERIFY(metrics.value("contactLengthMm").toDouble() > 0.0);
        QVERIFY(planning.pathPlanIssues().isEmpty());
        const QVariantMap planSnapshot = planning.pathPlan();
        camera.rotatePointCloud(12, 5);
        camera.panPointCloud(0.2, -0.1);
        camera.setPointCloudView("iso");
        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
        QCOMPARE(planning.pathPlan().value("batchDigest").toString(),
                 planSnapshot.value("batchDigest").toString());
        QCOMPARE(planning.pathPlan().value("segments").toList().size(),
                 planSnapshot.value("segments").toList().size());
        QCOMPARE(planning.pathPlan().value("summary").toString(),
                 planSnapshot.value("summary").toString());

        // 保存并恢复同源文件：仅恢复离线预览，不恢复交接许可。
        const QString pathFile = temp.filePath("planned_path.json");
        QVERIFY(planning.savePathPlanFile(QUrl::fromLocalFile(pathFile).toString()));
        planning.clearTrajectory();
        QVERIFY(!planning.pathPlanAvailable());
        QCOMPARE(planning.trajectoryPoints(), 0);
        QVERIFY(planning.loadPathPlanFile(QUrl::fromLocalFile(pathFile).toString()));
        QVERIFY(planning.pathPlanAvailable());
        QCOMPARE(planning.pathPlanMode(), QStringLiteral("offline_restored"));
        QVERIFY(!planning.pathPlanHandoffAllowed());
        QVERIFY(planning.pathPlan().value("restoredForPreviewOnly").toBool());
        QVERIFY(restored.count() >= 1);
        // 只有恢复预览时正式规划被阻断，演示须显式选择；恢复路径保持只读预览。
        QSignalSpy planningErrors(&planning, &PlanningController::planningError);
        planning.generateTrajectory();
        QVERIFY(planningErrors.count() >= 1);
        QCOMPARE(planningErrors.last().at(0).toString(), QStringLiteral("RESTORED_PREVIEW_ONLY"));
        QVERIFY(planning.pathPlanAvailable());
        QCOMPARE(planning.pathPlanMode(), QStringLiteral("offline_restored"));
        // 目标编辑使恢复预览失效，旧结果不能覆盖新版本。
        const QString faceId = planning.targets().first().toMap().value("id").toString();
        QVERIFY(!faceId.isEmpty());
        QVERIFY(planning.setTargetDirectionReversed(lineId, true));
        QVERIFY(!planning.pathPlanAvailable());
        QCOMPARE(planning.trajectoryPoints(), 0);
        // 批次失效后，同源路径文件也必须被拒绝，不覆盖当前数据。
        QVERIFY(!planning.loadPathPlanFile(QUrl::fromLocalFile(pathFile).toString()));
        QVERIFY(!planning.pathPlanAvailable());
        QVERIFY(!planning.targetsConfirmed());
        QVERIFY(planning.confirmTargets());
        QVERIFY(planning.optimizeTargetOrder());
        QVERIFY(planning.targetOrderSuggestion().value("ok").toBool());
        QVERIFY(planning.acceptPlanningInput());
        QVERIFY(planning.applyTargetOrderSuggestion());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.pathPlanBusy(), 15000);
        QVERIFY(planning.pathPlanHandoffAllowed());

        // V1.17：工件定位/工具姿态离线计算与工件移动监测。
        QVERIFY(!planning.setWorkpiecePose(0, 0, 0, 0, 0, 0, -1.0, "base-v1"));
        QVERIFY(planning.setWorkpiecePose(0, 0, 0, 0, 0, 0, 0.1, "base-v1"));
        QVERIFY(planning.workpiecePoseValid());
        QVERIFY(planning.setToolPoseTcpToFlange(0, 0, 0, 0, 0, 0));
        QVERIFY(planning.setToolPoseLimits(0.5, 180.0, 0.01, "KUKA_ABC_ZYX"));
        QSignalSpy toolFinished(&planning, &PlanningController::toolPoseFinished);
        QSignalSpy toolInvalidated(&planning, &PlanningController::workpiecePoseInvalidated);
        QVERIFY(planning.generateToolPoses());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.toolPoseBusy(), 15000);
        QVERIFY2(planning.toolPoseHandoffAllowed(), qPrintable(planning.toolPoseStatus()));
        QVERIFY(planning.toolPoseAvailable());
        QVERIFY(toolFinished.count() >= 1);
        QCOMPARE(toolFinished.last().at(0).toBool(), true);
        const QVariantMap toolMap = planning.toolPosePlan();
        QVERIFY(!toolMap.value("hardwareValidated").toBool());
        const QVariantList poses = toolMap.value("poses").toList();
        QVERIFY(!poses.isEmpty());
        const QVariantMap pose0 = poses.first().toMap();
        QVERIFY(!pose0.value("baseToTcp").toMap().isEmpty());
        QVERIFY(!pose0.value("baseToFlange").toMap().isEmpty());
        QVERIFY(pose0.value("inverseErrorMm").toDouble() < 0.01);
        QVERIFY(planning.toolPoseMetrics().value("maxCabinetRoundTripErrorDeg").toDouble() < 0.01);
        // V1.18：冻结运动学档案 + 起始构型 -> 连续六轴关节路径与交接依赖检查。
        Kr210ModelProfile kp;
        kp.profileId = "kr210-test-fixture"; kp.robotModel = "KR210-R2700-2";
        kp.externalAxesConfig = "none"; kp.units = "mm_deg"; kp.simulated = false;
        kp.links = {{Kr210Link{100,400,90,0}, Kr210Link{400,0,0,0}, Kr210Link{50,0,90,0},
                     Kr210Link{0,420,-90,0}, Kr210Link{0,0,90,0}, Kr210Link{0,100,0,0}}};
        kp.jointSign = {{1,1,1,1,1,1}};
        kp.minDeg = {{-180,-120,-150,-180,-120,-180}};
        kp.maxDeg = {{180,120,150,180,120,180}};
        kp.softLimitMarginDeg = 1.0; kp.maxJointStepDeg = 360.0;
        kp.maxSolutionsPerPoint = 4; kp.maxSeedAttempts = 40; kp.maxIterations = 150;
        kp.positionToleranceMm = 0.5; kp.rotationToleranceDeg = 0.5;
        kp.wristSingularityDeg = 0.0; kp.maxChecks = 3000000;
        QVERIFY2(planning.setKinematicProfile(kp.toVariant()),
                 qPrintable(planning.jointPathStatus()));
        QVERIFY(planning.kinematicProfileLoaded());
        QVERIFY(planning.setJointStartConfiguration(10, 25, 30, 5, 40, 20));
        QVERIFY(planning.jointPathStartConfigured());
        QSignalSpy jointFinished(&planning, &PlanningController::jointPathFinished);
        QVERIFY(planning.generateJointPath());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.jointPathBusy(), 20000);
        QVERIFY2(planning.jointPathHandoffAllowed(), qPrintable(planning.jointPathStatus()));
        QVERIFY(planning.jointPathAvailable());
        QVERIFY(jointFinished.count() >= 1);
        QCOMPARE(jointFinished.last().at(0).toBool(), true);
        const QVariantMap jointMap = planning.jointPathPlan();
        QVERIFY(!jointMap.value("hardwareValidated").toBool());
        QVERIFY(jointMap.value("points").toList().size() >= 1);
        const QVariantMap handoff48 = planning.checkJointPathHandoff();
        QVERIFY2(handoff48.value("ok").toBool(), qPrintable(handoff48.value("reason").toString()));
        QVERIFY(planning.jointPathMetrics().value("timeKnown").toBool() == false);
        // 起始关节快照变化：旧路径撤销；旧快照结果交接被拒绝并说明重算依赖。
        const Kr210JointPathResult captured = planning.jointPathPlan().isEmpty()
            ? Kr210JointPathResult{} : Kr210JointPathResult{};
        Q_UNUSED(captured)
        QVariantMap oldPlanMap = planning.jointPathPlan();
        Kr210JointPathResult oldResult;
        QString oldErr;
        QVERIFY(Kr210JointPathResult::fromVariant(oldPlanMap, oldResult, oldErr));
        QVERIFY(planning.setJointStartConfiguration(15, 25, 30, 5, 40, 20));
        QVERIFY(!planning.jointPathAvailable());
        QVERIFY(!planning.checkJointPathHandoff().value("ok").toBool());
        KrJointVector newStart{{15,25,30,5,40,20}};
        const QVariantMap toolDigest = planning.toolPosePlan();
        Q_UNUSED(toolDigest)
        const JointPathHandoffCheck stale = checkKr210JointPathHandoff(
            oldResult, kp, newStart, oldResult.toolDigest, oldResult.pathDigest);
        QVERIFY(!stale.ok);
        QVERIFY(stale.invalidatedDependencies.contains(QStringLiteral("起始关节构型")));
        QVERIFY(stale.reason.contains(QStringLiteral("需重新求解依赖")));
        // 恢复起始构型并重新生成，供后续工件移动/标定测试。
        QVERIFY(planning.setJointStartConfiguration(10, 25, 30, 5, 40, 20));
        QVERIFY(planning.generateJointPath());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.jointPathBusy(), 20000);
        QVERIFY2(planning.jointPathHandoffAllowed(), qPrintable(planning.jointPathStatus()));

        QVERIFY(planning.setWorkpiecePose(0, 0, 0, 0, 0, 0, 0.1, "base-v1"));
        QVERIFY(planning.toolPoseAvailable());
        QVERIFY(planning.toolPoseHandoffAllowed());
        QVERIFY(!planning.setWorkpiecePose(0, 0, 0, 0, 0, 0, 0.8, "base-v1"));
        QVERIFY(!planning.workpiecePoseValid());
        QVERIFY(!planning.toolPoseAvailable());
        QVERIFY(planning.workpiecePoseReason().contains(QStringLiteral("重新定位")));
        QVERIFY(toolInvalidated.count() >= 1);
        QVERIFY(toolInvalidated.last().at(0).toString().contains(QStringLiteral("残差")));
        QVERIFY(planning.setWorkpiecePose(0, 0, 0, 0, 0, 0, 0.1, "base-v1"));
        QVERIFY(planning.generateToolPoses());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.toolPoseBusy(), 15000);
        QVERIFY(planning.toolPoseHandoffAllowed());
        QVERIFY(!planning.setWorkpiecePose(0, 0, 0, 0, 0, 0, 0.1, "base-v2"));
        QVERIFY(!planning.toolPoseAvailable());
        QVERIFY(planning.workpiecePoseReason().contains(QStringLiteral("基座版本")));
        QVERIFY(toolInvalidated.last().at(0).toString().contains(QStringLiteral("基座版本")));
        QVERIFY(planning.setWorkpiecePose(0, 0, 0, 0, 0, 0, 0.1, "base-v1"));
        QVERIFY(planning.generateToolPoses());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.toolPoseBusy(), 15000);
        QVERIFY(planning.toolPoseHandoffAllowed());
        // 工具位姿计算进行中发生定位/标定变化：旧异步结果不得覆盖新版本。
        QVERIFY(planning.generateToolPoses());
        QVERIFY(planning.toolPoseBusy());
        planning.invalidateToolPoses(QStringLiteral("标定来源变化"));
        QVERIFY(!planning.toolPoseAvailable());
        QVERIFY(!planning.toolPoseBusy());
        QTest::qWait(200);
        QVERIFY(!planning.toolPoseAvailable());
        QVERIFY(!planning.toolPoseHandoffAllowed());

        // 规划进行中编辑目标：旧异步结果不得覆盖新版本。
        planning.generateTrajectory();
        QVERIFY(planning.pathPlanBusy());
        QVERIFY(planning.setTargetDirectionReversed(lineId, false));
        QVERIFY(!planning.pathPlanAvailable());
        QCOMPARE(planning.trajectoryPoints(), 0);
        QTest::qWait(250);
        QVERIFY(!planning.pathPlanBusy());
        QVERIFY(!planning.pathPlanAvailable());
        QCOMPARE(planning.trajectoryPoints(), 0);
    }

    void grindingTargetConfirmRuleAndHandoff() {
        BackendPointCloud surface;
        for (int y = 0; y < 100; ++y) for (int x = 0; x < 100; ++x)
            surface.xyz.insert(surface.xyz.end(), {float(x) * 0.5f, float(y) * 0.5f, 0.0f});
        surface.width = surface.validCount = 10000; surface.height = 1;
        QString error; const QString path = temp.filePath("confirm_surface.ply");
        QVERIFY(PointCloudIO::save(path, surface, error));
        CameraController camera([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, {"rvc"});
        PerceptionController perception; perception.setCameraController(&camera);
        PlanningController planning; planning.setPerceptionController(&perception); planning.setCameraController(&camera);
        camera.loadPointCloud(path); QTRY_VERIFY(!camera.busy());
        QVERIFY(perception.setParameters({{"voxelMm", 0.05}, {"radiusMm", 0.3}, {"minNeighbors", 0},
                                          {"largestCluster", true}}));
        QVERIFY(perception.setStageParameters(0, {{"sourceConfirmed", true}, {"sourceFrame", "offline_confirm"}}));
        QVERIFY(perception.setStageParameters(2, {{"statisticalEnabled", false}}));
        QVERIFY(perception.setStageParameters(3, {{"fixtureConfirmed", true}}));
        QVERIFY(perception.setStageParameters(4, {{"normalK", 16}, {"normalRadiusMm", 5.0}}));
        QVERIFY(perception.setStageParameters(5, {{"referenceDefined", true}, {"referenceMinX", 0}, {"referenceMaxX", 50},
            {"referenceMinY", 0}, {"referenceMaxY", 50}, {"referenceZ", 0}, {"referenceCellMm", 5},
            {"toleranceMm", 0.5}, {"minCoverage", 0.5}, {"minNormalRatio", 0.0}, {"maxResidualMm", 1.0}}));
        perception.startStage(0, true);
        QTRY_VERIFY_WITH_TIMEOUT(!perception.busy(), 20000);
        QVERIFY2(perception.canConfirmPlanning(), qPrintable(perception.statusMessage()));
        perception.showInspectionPreview("processed", false, false, false, false, 1);
        camera.setPointCloudPointSize(6);
        camera.setPointCloudViewport(640, 480);
        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(camera.pointCloudFrameId() > 0, 5000);

        // 默认平面参考规则：平面选面目标局部质量通过并进入就绪。
        QVERIFY(planning.beginSelectionTool("faceRect"));
        QVERIFY(planning.submitRectangleSelection(0.3, 0.3, 0.7, 0.7, camera.pointCloudFrameId()));
        QTRY_VERIFY_WITH_TIMEOUT(planning.faceComponentCount() > 0, 10000);
        QVERIFY(planning.commitFaceDraftAsTargets());
        const QString faceId = planning.selectedTargetId();
        QCOMPARE(planning.selectedTarget().value("state").toString(), QStringLiteral("READY"));
        QCOMPARE(planning.selectedTarget().value("ruleType").toString(), QStringLiteral("plane_reference"));
        QVERIFY(planning.selectedTarget().value("qualityPassed").toBool());

        // 线目标：整段贴面通过但缺线宽保持草稿；校验带宽后就绪。
        QVERIFY(planning.beginSelectionTool("line"));
        QVERIFY(planning.addLinePoint(0.45, 0.5, camera.pointCloudFrameId()));
        QTRY_COMPARE_WITH_TIMEOUT(planning.selectionPointCount(), 1, 5000);
        QVERIFY(planning.addLinePoint(0.55, 0.5, camera.pointCloudFrameId()));
        QTRY_COMPARE_WITH_TIMEOUT(planning.selectionPointCount(), 2, 5000);
        QVERIFY(planning.finishSelectionTool());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.lineFitBusy(), 10000);
        QVERIFY(planning.lineFitValid());
        QVERIFY(planning.commitLineDraftAsTarget());
        const QString lineId = planning.selectedTargetId();
        QCOMPARE(planning.selectedTarget().value("state").toString(), QStringLiteral("DRAFT"));
        QVERIFY(!planning.targetsCanConfirm());
        QVERIFY(planning.targetsIssueSummary().contains(QStringLiteral("线宽")));
        QVERIFY(planning.setTargetLineWidth(lineId, 4.0));
        QVERIFY(planning.validateTargetLineBand(lineId));
        QTRY_VERIFY_WITH_TIMEOUT(!planning.lineBandBusy(), 10000);
        QCOMPARE(planning.selectedTarget().value("state").toString(), QStringLiteral("READY"));
        QVERIFY(planning.targetsCanConfirm());

        // 区域确认/规划接收端复核：存在启用目标时必须先确认有效批次。
        QVERIFY(perception.confirmPlanningInput());
        QVERIFY(!planning.acceptPlanningInput());
        QVERIFY(planning.confirmTargets());
        QVERIFY(planning.targetsConfirmed());
        QCOMPARE(planning.confirmedTargetBundle().value("targetCount").toInt(), 2);
        QCOMPARE(planning.confirmedTargetBundle().value("mode").toString(), QStringLiteral("offline"));
        QVERIFY(!planning.confirmedTargetBundle().value("hardwareValidated").toBool());
        QVERIFY(planning.acceptPlanningInput());
        QVERIFY(planning.planningInputValid());

        // 任一目标编辑撤销确认；撤销/重做不恢复确认，需重新显式确认。
        QVERIFY(planning.setTargetDirectionReversed(lineId, true));
        QVERIFY(!planning.targetsConfirmed());
        QVERIFY(!planning.acceptPlanningInput());
        QVERIFY(planning.targetsCanConfirm());
        QVERIFY(planning.confirmTargets());
        QVERIFY(planning.acceptPlanningInput());
        planning.undoTargets();
        QVERIFY(!planning.targetsConfirmed());
        QVERIFY(!planning.acceptPlanningInput());
        planning.redoTargets();
        QVERIFY(!planning.targetsConfirmed());
        QVERIFY(planning.confirmTargets());
        QVERIFY(planning.acceptPlanningInput());

        // 目标文件：不保存确认状态；恢复后必须显式重新校验与确认；损坏文件不改变当前目标。
        const QString targetPath = temp.filePath("grinding_targets.json");
        QVERIFY(planning.saveTargetFile(QUrl::fromLocalFile(targetPath).toString()));
        QFile saved(targetPath); QVERIFY(saved.open(QIODevice::ReadOnly));
        const QByteArray data = saved.readAll(); saved.close();
        QVERIFY(!data.contains("CONFIRMED"));
        QVERIFY(!data.contains("confirmedTargetBundle"));
        QVERIFY(planning.loadTargetFile(QUrl::fromLocalFile(targetPath).toString()));
        QVERIFY(!planning.targetsConfirmed());
        QCOMPARE(planning.targetCount(), 2);
        QCOMPARE(planning.selectedTarget().value("state").toString(), QStringLiteral("DRAFT"));
        QVERIFY(planning.validateTargets());
        QVERIFY(planning.targetsCanConfirm());
        QVERIFY(planning.confirmTargets());
        QVERIFY(planning.targetsConfirmed());
        const QString corruptPath = temp.filePath("corrupt_targets.json");
        QFile bad(corruptPath); QVERIFY(bad.open(QIODevice::WriteOnly)); bad.write("{bad"); bad.close();
        QVERIFY(!planning.loadTargetFile(QUrl::fromLocalFile(corruptPath).toString()));
        QVERIFY(planning.targetsConfirmed());
        QCOMPARE(planning.targetCount(), 2);
        QCOMPARE(planning.confirmedTargetBundle().value("targetCount").toInt(), 2);

        // 切换曲面几何规则：撤销确认与旧结论；与当前几何一致的目标可在显式校验后按新规则就绪。
        QVERIFY(perception.setStageParameters(5, {{"ruleType", "surface_geometry"}, {"requireCoverage", false}}));
        QVERIFY(!planning.targetsConfirmed());
        QCOMPARE(planning.targets().at(0).toMap().value("state").toString(), QStringLiteral("STALE"));
        QVERIFY(!planning.targetsCanConfirm());
        QVERIFY(!planning.validateTargets()); // 线目标带宽结论已撤销，需重新校验。
        QCOMPARE(planning.targets().at(0).toMap().value("ruleType").toString(), QStringLiteral("surface_geometry"));
        // 按新规则重新执行质量检查，再显式校验带宽与目标批次。
        perception.startStage(5, false);
        QTRY_VERIFY_WITH_TIMEOUT(!perception.busy(), 10000);
        QVERIFY2(perception.canConfirmPlanning(), qPrintable(perception.statusMessage()));
        QVERIFY(planning.validateTargetLineBand(lineId));
        QTRY_VERIFY_WITH_TIMEOUT(!planning.lineBandBusy(), 10000);
        QVERIFY(planning.validateTargets());
        QCOMPARE(planning.targets().at(0).toMap().value("qualityMessage").toString().contains(QStringLiteral("无参考面")), true);
        QVERIFY(planning.targetsCanConfirm());
        QVERIFY(planning.confirmTargets());
        QVERIFY(perception.confirmPlanningInput());
        QVERIFY(planning.acceptPlanningInput());

        // 规则要求参考覆盖时缺少参考面：阻断整批确认，不自动放宽或切换规则。
        QVERIFY(perception.setStageParameters(5, {{"requireCoverage", true}}));
        QVERIFY(!planning.targetsConfirmed());
        QVERIFY(!planning.confirmTargets());
        QVERIFY(planning.targetsIssueSummary().contains(QStringLiteral("参考覆盖")));
        QVERIFY(!planning.acceptPlanningInput());
        QVERIFY(!planning.setTargetLineWidth(faceId, 2.0));
        Q_UNUSED(faceId)
    }
    void featureLineRecognitionReviewAndInvalidation() {
        BackendPointCloud surface;
        // 50×30 mm 合成表面：y>15 为 0.8 坡度斜坡，沿 X 形成折线脊（≤45° 法向变化）。
        for (int y = 0; y < 30; ++y) for (int x = 0; x < 50; ++x) {
            const double z = y <= 15 ? 0.0 : 0.8 * (y - 15);
            surface.xyz.insert(surface.xyz.end(), {float(x), float(y), float(z)});
        }
        surface.width = surface.validCount = 1500; surface.height = 1;
        QString error; const QString path = temp.filePath("feature_surface.ply");
        QVERIFY(PointCloudIO::save(path, surface, error));
        CameraController camera([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, {"rvc"});
        PerceptionController perception; perception.setCameraController(&camera);
        PlanningController planning; planning.setPerceptionController(&perception); planning.setCameraController(&camera);
        camera.loadPointCloud(path); QTRY_VERIFY(!camera.busy());
        QVERIFY(perception.setParameters({{"voxelMm", 0.05}, {"radiusMm", 0.3}, {"minNeighbors", 0},
                                          {"largestCluster", true}}));
        perception.startProcessing(); QTRY_VERIFY(!perception.busy());
        QVERIFY(perception.processedSnapshot());
        camera.setPointCloudPointSize(6);
        camera.setPointCloudViewport(640, 480);
        camera.setInspectionPreview("processed", camera.pointCloudSnapshot(), perception.processedSnapshot());
        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(camera.pointCloudFrameId() > 0, 5000);

        // 类型切换与非法类型；缺少搜索范围时明确拒绝且不用示例线。
        QCOMPARE(planning.featureType(), QStringLiteral("parting_line"));
        QSignalSpy selectionErrors(&planning, &PlanningController::selectionError);
        planning.setFeatureType(QStringLiteral("unknown"));
        QCOMPARE(planning.featureType(), QStringLiteral("parting_line"));
        QVERIFY(selectionErrors.count() >= 1);
        QVERIFY(!planning.featureCanRecognize());
        QVERIFY(!planning.startFeatureRecognition());
        QVERIFY(planning.featureCandidates().isEmpty());
        QVERIFY(!planning.setFeatureSearchRange(10, 0, 0, 0, 10, 10)); // 下限不小于上限。
        QVERIFY(planning.setFeatureSearchRange(-10, -10, -10, 100, 100, 100));
        QVERIFY(planning.featureCanRecognize());
        QVERIFY(planning.featureSearchRange().value("defined").toBool());

        // 复用所选面作为搜索范围（不改写预处理 ROI；预处理参数保持）。
        const auto preprocessingBefore = perception.parameters();
        QVERIFY(planning.beginSelectionTool("faceRect"));
        QVERIFY(planning.submitRectangleSelection(0.2, 0.2, 0.8, 0.8, camera.pointCloudFrameId()));
        QTRY_VERIFY_WITH_TIMEOUT(planning.faceComponentCount() > 0, 10000);
        QVERIFY(planning.commitFaceDraftAsTargets());
        const QString faceId = planning.selectedTargetId();
        QVERIFY(planning.setFeatureSearchFromFace(faceId));
        QCOMPARE(planning.featureSearchRange().value("subsetCount").toInt(), planning.selectedTarget().value("pointCount").toInt());
        QVERIFY(!planning.setFeatureSearchFromFace(QStringLiteral("missing-face")));
        QVERIFY(perception.parameters() == preprocessingBefore);
        planning.clearFeatureSearchRange();
        QCOMPARE(planning.featureSearchRange().value("subsetCount").toInt(), 0);
        // 恢复 AABB 范围开始识别。
        QVERIFY(planning.setFeatureSearchRange(-10, -10, -10, 100, 100, 100));
        QVERIFY(planning.startFeatureRecognition());
        QVERIFY(planning.featureBusy());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.featureBusy(), 10000);
        QVERIFY2(!planning.featureCandidates().isEmpty(), qPrintable(planning.featureMessage()));
        QVERIFY(planning.featureMessage().contains(QStringLiteral("审核")));
        const QVariantList candidates = planning.featureCandidates();
        const QVariantMap first = candidates.first().toMap();
        QCOMPARE(first.value("featureType").toString(), QStringLiteral("parting_line"));
        QCOMPARE(first.value("reviewState").toString(), QStringLiteral("pending"));
        QVERIFY(first.value("score").toDouble() > 0.0);
        QVERIFY(first.value("evidenceStrength").toDouble() > 0.0);
        QVERIFY(first.value("controlPoints").toList().size() >= 2);
        const QString candidateId = first.value("id").toString();

        // 搜索范围变化清除旧候选；类型切换亦清除。
        QVERIFY(planning.setFeatureSearchRange(-10, -10, -10, 100, 100, 100));
        QVERIFY(planning.featureCandidates().isEmpty());
        QVERIFY(planning.startFeatureRecognition());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.featureBusy(), 10000);
        QVERIFY(!planning.featureCandidates().isEmpty());
        planning.setFeatureType(QStringLiteral("burr_line"));
        QCOMPARE(planning.featureType(), QStringLiteral("burr_line"));
        QVERIFY(planning.featureCandidates().isEmpty());
        planning.setFeatureType(QStringLiteral("parting_line"));
        QVERIFY(planning.startFeatureRecognition());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.featureBusy(), 10000);
        QVERIFY(!planning.featureCandidates().isEmpty());
        QString firstId = planning.featureCandidates().first().toMap().value("id").toString();

        // 逐条审核：截取、排除、接受；分支/缺口标记保留；不接受已排除候选。
        const int controlCount = planning.featureCandidates().first().toMap().value("controlPoints").toList().size();
        QVERIFY(controlCount >= 4);
        const double lengthBefore = planning.featureCandidates().first().toMap().value("lengthMm").toDouble();
        QVERIFY(!planning.trimFeatureCandidate(firstId, 0, 0));
        QVERIFY(!planning.trimFeatureCandidate(firstId, -1, 2));
        QVERIFY(planning.trimFeatureCandidate(firstId, 0, controlCount - 2));
        const double lengthTrimmed = planning.featureCandidates().first().toMap().value("lengthMm").toDouble();
        QVERIFY(lengthTrimmed < lengthBefore);
        // 排除另一候选（若存在），否则重复排除/接受状态规则。
        if (planning.featureCandidates().size() > 1) {
            const QString secondId = planning.featureCandidates().at(1).toMap().value("id").toString();
            QVERIFY(planning.excludeFeatureCandidate(secondId));
            QVERIFY(!planning.acceptFeatureCandidate(secondId));
        }
        // 接受候选：保留自动来源，进入线草稿并异步整段校验；不自动确认批次。
        QVERIFY(planning.acceptFeatureCandidate(firstId));
        QTRY_VERIFY_WITH_TIMEOUT(!planning.lineFitBusy(), 10000);
        // 校验完成自动回到浏览；可再次进入手动选线继续编辑草稿（此处直接提交验证来源保留）。
        QCOMPARE(planning.selectionTool(), QStringLiteral("browse"));
        QVERIFY2(planning.lineFitValid(), qPrintable(planning.lineFitMessage()));
        QCOMPARE(planning.featureCandidates().first().toMap().value("reviewState").toString(), QStringLiteral("accepted"));
        QVERIFY(!planning.acceptFeatureCandidate(firstId));
        QVERIFY(planning.commitLineDraftAsTarget());
        QCOMPARE(planning.selectedTarget().value("source").toString(), QStringLiteral("auto"));
        QCOMPARE(planning.selectedTarget().value("candidateId").toString(), firstId);
        QCOMPARE(planning.selectedTarget().value("selectionMode").toString(), QStringLiteral("auto"));
        QVERIFY(!planning.targetsConfirmed());
        // 修正后的候选仍遵守手动线相同质量规则：缺线宽保持草稿。
        QCOMPARE(planning.selectedTarget().value("state").toString(), QStringLiteral("DRAFT"));
        QVERIFY(!planning.targetsCanConfirm());
        QVERIFY(planning.setTargetLineWidth(planning.selectedTargetId(), 3.0));
        QVERIFY(planning.selectedTarget().value("state").toString() != QStringLiteral("READY"));

        // 取消在途识别不发布候选；范围变化后旧结果晚到也不得覆盖。
        QVERIFY(planning.startFeatureRecognition());
        planning.cancelFeatureRecognition();
        QTRY_VERIFY_WITH_TIMEOUT(!planning.featureBusy(), 10000);
        QVERIFY(planning.featureCandidates().isEmpty());
        QVERIFY(planning.startFeatureRecognition());
        QVERIFY(planning.setFeatureSearchRange(-10, -10, -10, 100, 100, 100));
        QTRY_VERIFY_WITH_TIMEOUT(!planning.featureBusy(), 10000);
        QVERIFY(planning.featureCandidates().isEmpty());
        QVERIFY(planning.featureMessage().contains(QStringLiteral("搜索范围")));
        // 数据/标定变化清除已有候选。
        QVERIFY(planning.startFeatureRecognition());
        QTRY_VERIFY_WITH_TIMEOUT(!planning.featureBusy(), 10000);
        QVERIFY(!planning.featureCandidates().isEmpty());
        perception.invalidateCalibration();
        QVERIFY(planning.featureCandidates().isEmpty());
        Q_UNUSED(error)
    }

    void pointCloudInputLimitConfiguration() {
        QSettings settings;
        settings.setValue("perception/max_input_points", 3);
        CameraController cam([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, {"rvc"});
        settings.remove("perception/max_input_points");
        QSignalSpy errors(&cam, &CameraController::cameraError);
        cam.loadPointCloud(cloud); QTRY_VERIFY(!cam.busy());
        QCOMPARE(errors.count(), 1); QCOMPARE(cam.pointCloudCount(), 0);
        QVERIFY(!cam.pointCloudSnapshot());
    }
    void offlineProcessingWithoutBackendAndExport() {
        CameraController cam([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, {"rvc"});
        PerceptionController per; per.setCameraController(&cam);
        BackendPointCloud meters;
        for (int y = 0; y < 5; ++y) for (int x = 0; x < 5; ++x)
            meters.xyz.insert(meters.xyz.end(), {float(x) * 0.002f, float(y) * 0.002f, 0.1f});
        meters.width = meters.validCount = 25; meters.height = 1;
        QString error; const QString path = temp.filePath("meters.ply");
        QVERIFY(PointCloudIO::save(path, meters, error));
        cam.setOfflineUnit("m"); cam.loadPointCloud(path); QTRY_VERIFY(!cam.busy());
        QVERIFY(!cam.isConnected()); QVERIFY(per.inputAvailable());
        per.startProcessing(); QTRY_VERIFY(per.isWorkpieceLocated());
        QCOMPARE(per.statistics().value("centerZ").toDouble(), double(float(0.1f) * 1000.0f));
        const QString output = temp.filePath("processed.pcd");
        QSignalSpy saved(&per, &PerceptionController::pointCloudSaved);
        per.saveProcessedPointCloud(QUrl::fromLocalFile(output).toString());
        QTRY_COMPARE(saved.count(), 1);
        BackendPointCloud read; QVERIFY(PointCloudIO::load(output, read, error));
        QCOMPARE(read.xyz, per.processedSnapshot()->xyz);
        const auto good = per.parameters();
        QVERIFY(!per.setParameters({{"voxelMm", -1}})); QCOMPARE(per.parameters(), good);
        QVERIFY(per.setParameters({{"voxelMm", 0.5}})); QVERIFY(!per.isWorkpieceLocated());
        QSignalSpy completed(&per, &PerceptionController::processingCompleted);
        per.startProcessing(); per.stopProcessing(); QTRY_VERIFY(!per.busy());
        QCOMPARE(completed.count(), 0); QVERIFY(!per.isWorkpieceLocated());
        per.startProcessing(); cam.loadPointCloud(temp.filePath("does-not-exist.ply"));
        QTRY_VERIFY(!cam.busy()); QTRY_VERIFY(!per.busy());
        QVERIFY(!per.inputAvailable()); QVERIFY(!per.processedSnapshot()); QCOMPARE(completed.count(), 0);
    }
    void inspectionFirstDownsampleAndStageInvalidation() {
        loadCloud();
        QCOMPARE(perception.stages().size(),kInspectionStageCount);
        QCOMPARE(perception.stages()[0].toMap()["label"].toString(),QString("降采样"));
        QVERIFY(perception.setStageParameters(0,{{"sourceConfirmed",true}}));
        perception.startStage(0,false);QTRY_VERIFY(!perception.busy());
        QCOMPARE(perception.stages()[0].toMap()["state"].toString(),QString("SUCCESS"));
        QCOMPARE(perception.stages()[0].toMap()["points"].toInt(),4);
        QCOMPARE(perception.stages()[1].toMap()["points"].toInt(),0);
        QCOMPARE(perception.processedSnapshot()->validCount,4);QVERIFY(!perception.canConfirmPlanning());
        const auto downsampleTime=perception.stages()[0].toMap()["elapsedMs"];
        QVERIFY(perception.setStageParameters(1,{{"roiEnabled",true}}));
        QCOMPARE(perception.stages()[0].toMap()["elapsedMs"],downsampleTime);
        QCOMPARE(perception.stages()[0].toMap()["state"].toString(),QString("SUCCESS"));
        perception.startStage(1,false);QTRY_VERIFY(!perception.busy());
        QVERIFY(perception.removeOperator("radius"));
        QCOMPARE(perception.stages()[0].toMap()["state"].toString(),QString("SUCCESS"));
        QCOMPARE(perception.stages()[1].toMap()["state"].toString(),QString("SUCCESS"));
        QVERIFY(perception.addOperator("radius"));QVERIFY(perception.moveOperator("radius",-1));
        QVERIFY(perception.setParameters({{"radiusMm",4}}));
        QCOMPARE(perception.stages()[0].toMap()["state"].toString(),QString("SUCCESS"));
        QCOMPARE(perception.stages()[1].toMap()["state"].toString(),QString("SUCCESS"));
        QVERIFY(perception.setStageParameters(0,{{"voxelMm",0.5}}));
        QCOMPARE(perception.stages()[0].toMap()["state"].toString(),QString("STALE"));
        QCOMPARE(perception.stages()[1].toMap()["state"].toString(),QString("STALE"));
        QVERIFY(!perception.canConfirmPlanning());
        QVERIFY(perception.setParameters({{"voxelMm",1.0},{"radiusMm",3.0},{"roiEnabled",false}}));
    }
    void inspectionGateVersionsAndCache() {
        loadCloud();
        workflow.confirmRegion();QCOMPARE(workflow.currentStep(),2);QVERIFY(!planning.planningInputValid());
        prepareInspection(perception);workflow.confirmRegion();QCOMPARE(workflow.currentStep(),3);QVERIFY(planning.planningInputValid());
        const auto accepted=perception.planningInput();QVERIFY(accepted);QCOMPARE(accepted->sourceUnit,QString("mm"));
        const auto normalTime=perception.stages()[4].toMap()["elapsedMs"];
        const auto revision=perception.qualityReport()["revision"];
        perception.showInspectionPreview("compare",true,true,true,true,2);camera.panPointCloud(.1,.1);camera.setPointCloudView("iso");
        QCOMPARE(perception.qualityReport()["revision"],revision);QVERIFY(perception.planningInputValid());
        QVERIFY(perception.setStageParameters(5,{{"minCoverage",0.5}}));QVERIFY(!perception.validatePlanningInput(accepted));QVERIFY(!planning.planningInputValid());
        QCOMPARE(perception.stages()[4].toMap()["elapsedMs"],normalTime);QCOMPARE(workflow.currentStep(),2);
        perception.startStage(5,false);QTRY_VERIFY(!perception.busy());QVERIFY(perception.canConfirmPlanning());
        workflow.confirmRegion();QVERIFY(planning.planningInputValid());
        perception.invalidateCalibration();QVERIFY(!planning.planningInputValid());QVERIFY(!perception.canConfirmPlanning());
        QCOMPARE(perception.stages()[2].toMap()["state"].toString(),QString("SUCCESS"));
        planning.generateTrajectory();QCOMPARE(planning.trajectoryPoints(),0);
        const auto parameters=perception.inspectionParameters();QVERIFY(!perception.setStageParameters(4,{{"normalK",3.5}}));QCOMPARE(perception.inspectionParameters(),parameters);
        QVERIFY(!perception.setStageParameters(5,{{"referenceMinX",1000}}));
    }
    void inspectionRejectsInvalidEditsAfterPassing() {
        loadCloud();prepareInspection(perception);
        const auto params=perception.parameters();
        QVERIFY(!perception.setParameters({{"voxelMm",-1}}));QCOMPARE(perception.parameters(),params);QVERIFY(!perception.canConfirmPlanning());
        prepareInspection(perception);QVERIFY(!perception.setStageParameters(5,{{"minCoverage",2}}));QVERIFY(!perception.canConfirmPlanning());
        QCOMPARE(perception.stages()[4].toMap()["state"].toString(),QString("SUCCESS"));
    }
    void inspectionLateResultAndInputChange() {
        loadCloud();prepareInspection(perception);
        const auto old=perception.qualityReport()["revision"].toULongLong();
        perception.startStage(0,true);perception.stopProcessing();QTRY_VERIFY(!perception.busy());
        QVERIFY(!perception.canConfirmPlanning());QVERIFY(perception.qualityReport()["revision"].toULongLong()>old);
        QCOMPARE(perception.stages()[0].toMap()["state"].toString(),QString("CANCELLED"));
        prepareInspection(perception);QVERIFY(perception.confirmPlanningInput());
        const auto accepted=perception.planningInput();perception.startStage(0,true);camera.loadPointCloud(cloud);QVERIFY(!perception.validatePlanningInput(accepted));QTRY_VERIFY(!camera.busy());QTRY_VERIFY(!perception.busy());
        QVERIFY(!perception.inspectionParameters()["sourceConfirmed"].toBool());QVERIFY(!perception.canConfirmPlanning());
    }
    void pointCloudRoiSelectionAndDisplayIsolation() {
        loadCloud();QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(),10000);
        const auto raw=camera.pointCloudSnapshot();const auto revision=camera.pointCloudRevision();const auto parameters=perception.parameters();
        QSignalSpy selected(&camera,&CameraController::pointCloudRoiSelected);
        camera.selectPointCloudRoi(0,0,1,1);QTRY_COMPARE(selected.count(),1);
        QVERIFY(perception.parameters()["roiEnabled"].toBool());
        QCOMPARE(perception.parameters()["roiMinX"].toDouble(),0.0);QCOMPARE(perception.parameters()["roiMaxX"].toDouble(),1.0);
        QCOMPARE(camera.pointCloudSnapshot(),raw);QCOMPARE(camera.pointCloudRevision(),revision);
        QTRY_VERIFY(!camera.pointCloudPreviewBusy());
        const QString before=camera.frameSource();camera.panPointCloud(.1,.1);QTRY_VERIFY(!camera.pointCloudPreviewBusy());QVERIFY(camera.frameSource()!=before);
        camera.resetPointCloudView();QTRY_VERIFY(!camera.pointCloudPreviewBusy());QCOMPARE(camera.pointCloudPreviewStatistics()["panX"].toDouble(),0.0);
        camera.setPointCloudView("iso");QTRY_VERIFY(!camera.pointCloudPreviewBusy());QCOMPARE(camera.pointCloudPreviewStatistics()["yaw"].toDouble(),35.0);
        const auto count=selected.count();camera.selectPointCloudRoi(-1,0,1,1);QCOMPARE(selected.count(),count);
        QVERIFY(perception.setParameters(parameters));
    }
    void inspectionRecipeRulesGate() {
        loadCloud();prepareInspection(perception);RecipeManager recipes;perception.setRecipeManager(&recipes);
        QJsonObject rules{{"ruleId","plane-v2"},{"minCoverage",0.75},{"minNormalRatio",0.0},{"maxResidualMm",2.0},{"toleranceMm",1.0}};
        recipes.saveRecipe("inspection_rules_test",QJsonObject{{"inspection",rules}});
        recipes.loadRecipe("inspection_rules_test");QVERIFY(!perception.canConfirmPlanning());
        QCOMPARE(perception.inspectionParameters()["minCoverage"].toDouble(),0.75);
        QCOMPARE(perception.stages()[4].toMap()["state"].toString(),QString("SUCCESS"));
        perception.startStage(5,false);QTRY_VERIFY(!perception.busy());QVERIFY(perception.canConfirmPlanning());
        QVERIFY(perception.confirmPlanningInput());QCOMPARE(perception.planningInput()->recipeName,QString("inspection_rules_test"));
        recipes.saveRecipe("inspection_rules_test",QJsonObject());QVERIFY(!perception.canConfirmPlanning());
        perception.startStage(5,false);QVERIFY(!perception.busy());QVERIFY(!perception.canConfirmPlanning());
        perception.useDefaultQualityRules();QVERIFY(perception.qualityReport()["rulesReady"].toBool());
        recipes.deleteRecipe("inspection_rules_test");perception.setRecipeManager(nullptr);
    }
    void inspectionLargeCloudRemainsInteractive() {
        BackendPointCloud surface;
        constexpr int width=400,height=200;
        surface.xyz.reserve(width*height*3);
        for(int y=0;y<height;++y)for(int x=0;x<width;++x)surface.xyz.insert(surface.xyz.end(),{float(x),float(y),100.0f});
        surface.width=surface.validCount=width*height;surface.height=1;
        QString error;const QString path=temp.filePath("inspection-large.ply");QVERIFY(PointCloudIO::save(path,surface,error));
        CameraController cam([](const QString &){return std::unique_ptr<ICameraBackend>();},{"rvc"});
        PerceptionController per;per.setCameraController(&cam);cam.loadPointCloud(path);QTRY_VERIFY(!cam.busy());
        QVERIFY(per.setStageParameters(0,{{"sourceConfirmed",true},{"sourceFrame","offline_large"}}));
        QVERIFY(per.setStageParameters(3,{{"fixtureConfirmed",true}}));
        QVERIFY(per.setStageParameters(5,{{"referenceDefined",true},{"referenceMinX",0},{"referenceMaxX",width},
            {"referenceMinY",0},{"referenceMaxY",height},{"referenceZ",100},{"referenceCellMm",10}}));
        const auto raw=cam.pointCloudSnapshot();const auto revision=cam.pointCloudRevision();
        const auto before=per.qualityReport()["revision"].toULongLong();
        int heartbeats=0;QTimer timer;timer.setInterval(2);
        connect(&timer,&QTimer::timeout,this,[&]{
            if(!per.busy())return;
            ++heartbeats;
            if(heartbeats%10==0){cam.rotatePointCloud(.2,.1);per.showInspectionPreview(heartbeats%20?"raw":"compare",false,false,false,false);}
        });
        per.startStage(0,true);timer.start();QTRY_VERIFY_WITH_TIMEOUT(!per.busy(),30000);timer.stop();
        QVERIFY2(per.canConfirmPlanning(),qPrintable(per.statusMessage()));QVERIFY(heartbeats>2);
        QCOMPARE(cam.pointCloudSnapshot(),raw);QCOMPARE(cam.pointCloudRevision(),revision);
        QCOMPARE(per.qualityReport()["revision"].toULongLong(),before+kInspectionStageCount);
        qInfo()<<"offline inspection points"<<surface.validCount<<"elapsed ms"<<per.qualityReport()["elapsedMs"]<<"UI ticks"<<heartbeats;
    }
    void cameraDestroyedDetachesPerception() {
        auto cam = std::make_unique<CameraController>([](const QString &) { return std::unique_ptr<ICameraBackend>(); }, QStringList{"rvc"});
        PerceptionController per; per.setCameraController(cam.get());
        cam.reset();
        QVERIFY(!per.inputAvailable()); QVERIFY(per.inputSource().isEmpty());
        per.startProcessing(); QVERIFY(!per.busy());
    }
    void pointCloudOperatorPipelineEditing() {
        PerceptionController per;
        QSignalSpy changed(&per, &PerceptionController::pipelineChanged);
        QCOMPARE(per.operatorCatalog().size(), 4);
        QVERIFY(!per.addOperator("voxel"));
        QVERIFY(!per.addOperator("bogus"));
        QVERIFY(per.addOperator("roi"));
        QCOMPARE(per.pipeline().first().toMap().value("name").toString(), QString("roi"));
        QVERIFY(per.parameters().value("roiEnabled").toBool());
        QVERIFY(!per.moveOperator("roi", -1));
        QVERIFY(per.moveOperator("roi", 1));
        QCOMPARE(per.pipeline().at(1).toMap().value("name").toString(), QString("roi"));
        QVERIFY(per.removeOperator("roi"));
        QVERIFY(!per.parameters().value("roiEnabled").toBool());
        QVERIFY(!per.removeOperator("roi"));
        QCOMPARE(changed.count(), 3);
        QVERIFY(per.setParameters({{"largestCluster", false}}));
        QVERIFY(!per.parameters().value("largestCluster").toBool());
        QVERIFY(per.setParameters({{"largestCluster", true}}));
        QVERIFY(per.parameters().value("largestCluster").toBool());
        QVERIFY(!per.setParameters({{"largestCluster", 3}}));
    }
    void pointCloudCancellationDoesNotBlockWorkflow() {
        loadCloud();
        prepareInspection(perception);
        perception.startStage(0,true); perception.stopProcessing();
        QTRY_VERIFY(!perception.busy());
        QVERIFY(!workflow.busy()); QCOMPARE(workflow.currentStep(), 2);
        prepareInspection(perception); workflow.confirmRegion(); QTRY_COMPARE(workflow.currentStep(), 3);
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
        QCOMPARE(theme.bgCanvas(), QColor("#070D17"));
        QCOMPARE(theme.bgCardTop(), QColor("#0E1A2B"));
        QCOMPARE(theme.bgCardBottom(), QColor("#0A1422"));
        QCOMPARE(theme.bgElevated(), QColor("#162842"));
        QCOMPARE(theme.bgSlot(), QColor("#070D17"));
        QCOMPARE(theme.primaryBlue(), QColor("#00A8FF"));
        QCOMPARE(theme.primaryCyan(), QColor("#00E5FF"));
        QCOMPARE(theme.successGreen(), QColor("#00E676"));
        QCOMPARE(theme.warningAmber(), QColor("#FFB300"));
        QCOMPARE(theme.dangerRed(), QColor("#FF1744"));
        QCOMPARE(theme.borderMuted(), QColor("#1E3452"));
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
        QCOMPARE(theme.heightTopBar(), 56);
        QCOMPARE(theme.heightStatusBar(), 32);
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
    void offlineControllerParameterAndModelFlow() {
        PlanningController localPlanning;
        OfflineController offline(&localPlanning);
        // 来源核对：手眼时间失配/四点法缺姿态必须指出缺失，禁止零旋转补齐。
        QVariantMap src = offline.reviewParameterSources(false, false);
        QVERIFY(!src.value("ok").toBool());
        QVERIFY(src.value("missing").toList().contains("handEyeTime"));
        QVERIFY(src.value("missing").toList().contains("tcpOrientation"));
        QStringList srcReasons; for (const QVariant &rv : src.value("reasons").toList()) srcReasons << rv.toString();
        QVERIFY(srcReasons.join(" ").contains("零旋转"));
        QVERIFY(offline.reviewParameterSources(true, true, "hand-eye", "tool").value("ok").toBool());

        auto snapshot = [](const QString &id, double a1, double cycle) {
            QVariantList limits;
            for (int i = 0; i < 6; ++i)
                limits << QVariantMap{{"minPosition", -180}, {"maxPosition", 180}, {"maxVelocity", 10},
                                      {"maxAcceleration", 10000}, {"maxJerk", 1e8}};
            QVariantMap s{{"schemaVersion", 1}, {"snapshotId", id}, {"source", "file"}, {"unit", "mm_deg"},
                {"values", QVariantMap{{"baseToWorkpiece", QVariantMap{{"translation", QVariantList{0, 0, 0}}}},
                    {"tcpToFlange", QVariantMap{{"translation", QVariantList{0, 0, 50}}}},
                    {"tool", QVariantMap{{"toolOffsetMm", 50}, {"wearOffsetMm", 0}}},
                    {"profile", QVariantMap{{"profileId", "p1"}}},
                    {"startJoints", QVariantList{a1, 25, 30, 5, 40, 20}},
                    {"cycleTimeSec", cycle}, {"limits", limits}, {"scene", QVariantMap{{"sceneId", "s1"}}}}}};
            return s;
        };
        const QString goodJson = QString::fromUtf8(QJsonDocument::fromVariant(snapshot("snap-1", 10, 0.01)).toJson());
        QVERIFY(offline.importParameterJson(goodJson).value("ok").toBool());
        QCOMPARE(offline.parameterDraft().value("snapshotId").toString(), QString("snap-1"));
        // 单位不符/缺轴/超限拒绝并保留原快照，不混用部分参数。
        QVariantMap bad = snapshot("snap-bad", 10, 0.01);
        bad["unit"] = "m";
        const QVariantMap badUnit = offline.importParameterJson(QString::fromUtf8(QJsonDocument::fromVariant(bad).toJson()));
        QVERIFY(!badUnit.value("ok").toBool());
        QCOMPARE(offline.parameterDraft().value("snapshotId").toString(), QString("snap-1"));
        QVERIFY(offline.parameterImportResult().value("preservedOriginal").toBool());
        QVariantMap badAxis = snapshot("snap-axis", 10, 0.01);
        auto vals = badAxis.value("values").toMap();
        vals["startJoints"] = QVariantList{1, 2, 3};
        badAxis["values"] = vals;
        const QVariantMap axisResult = offline.importParameterJson(QString::fromUtf8(QJsonDocument::fromVariant(badAxis).toJson()));
        QVERIFY(!axisResult.value("ok").toBool());
        QVERIFY(axisResult.value("issues").toList().first().toMap().value("code").toString() == "PARAM_AXIS_MISSING");
        // 文件超限保留原快照。
        QTemporaryDir dir; QVERIFY(dir.isValid());
        const QString hugePath = dir.filePath("huge.json");
        QFile huge(hugePath); QVERIFY(huge.open(QIODevice::WriteOnly)); huge.write(QByteArray(8 * 1024 * 1024 + 16, ' ')); huge.close();
        const QVariantMap hugeResult = offline.importParameterFile(QUrl::fromLocalFile(hugePath).toString());
        QVERIFY(!hugeResult.value("ok").toBool());
        QCOMPARE(hugeResult.value("code").toString(), QString("PARAM_FILE_TOO_LARGE"));
        QVERIFY(hugeResult.value("preservedOriginal").toBool());
        QCOMPARE(offline.parameterDraft().value("snapshotId").toString(), QString("snap-1"));
        // 应用草稿：显示差异并撤销确认/许可；取消保留原快照。
        offline.updateParameterDraftFromFields(12, 26, 31, 6, 41, 21, 0.02, 55, 0.5);
        const QVariantMap applied = offline.applyParameterDraft();
        QVERIFY(applied.value("ok").toBool());
        QVERIFY(!applied.value("confirmationCarried").toBool());
        QVERIFY(!applied.value("permissionCarried").toBool());
        QVERIFY(!applied.value("differences").toList().isEmpty());
        QVERIFY(!applied.value("applied").toMap().value("confirmed").toBool());
        QVERIFY(!applied.value("applied").toMap().value("permissionGranted").toBool());
        offline.updateParameterDraftFromFields(1, 2, 3, 4, 5, 6, 0.01, 1, 0);
        const QVariantMap cancelled = offline.cancelParameterEdit();
        QVERIFY(cancelled.value("ok").toBool());
        QCOMPARE(offline.parameterSnapshot().value("snapshotId").toString(), QString("snap-1"));
        QCOMPARE(offline.parameterDraft().value("values").toMap().value("startJoints").toList().first().toDouble(), 12.0);
        // 保存并恢复配置：恢复不带确认/许可，字段来源与单位可读。
        const QString savedPath = dir.filePath("snapshot-saved.json");
        QVERIFY(offline.saveParameterFile(QUrl::fromLocalFile(savedPath).toString()).value("ok").toBool());
        OfflineController restored(&localPlanning);
        const QVariantMap restoredResult = restored.restoreParameterFile(QUrl::fromLocalFile(savedPath).toString());
        QVERIFY(restoredResult.value("ok").toBool());
        QCOMPARE(restored.parameterDraft().value("source").toString(), QString("file"));
        QCOMPARE(restored.parameterDraft().value("unit").toString(), QString("mm_deg"));
        QVERIFY(!restored.parameterDraft().value("confirmed").toBool());
        QVERIFY(!restored.parameterDraft().value("permissionGranted").toBool());

        // V1.26 模型绑定：缺项列出、禁止静态标为联动成功；合法绑定显示同帧关节/法兰/TCP。
        Kr210ModelProfile profile; profile.profileId = "kr210-ui"; profile.robotModel = "KR210-R2700-2";
        profile.externalAxesConfig = "none"; profile.units = "mm_deg"; profile.simulated = true;
        profile.links = {{Kr210Link{100,400,90,0}, Kr210Link{400,0,0,0}, Kr210Link{50,0,90,0},
                          Kr210Link{0,420,-90,0}, Kr210Link{0,0,90,0}, Kr210Link{0,100,0,0}}};
        profile.minDeg = {{-180,-120,-150,-180,-120,-180}}; profile.maxDeg = {{180,120,150,180,120,180}};
        profile.maxJointStepDeg = 40.0; profile.softLimitMarginDeg = 1.0;
        const RigidPose tcp = RigidPose::fromTaylorAngles(0, 0, 100, 0, 0, 0, "tcp", "flange");
        QVariantMap binding{{"profile", profile.toVariant()}, {"tcpToFlange", tcp.toVariant()},
                            {"baseFrame", "base"}, {"workpieceFrame", "workpiece"}, {"zeroConvention", "DH-theta0"}};
        QVariantMap missing = binding; missing.remove("zeroConvention");
        auto badProfile = profile.toVariant(); auto links = badProfile.value("links").toList();
        auto badLink = links.first().toMap(); badLink["aMm"] = 0; links[0] = badLink; badProfile["links"] = links;
        missing["profile"] = badProfile;
        const QVariantMap badModel = offline.loadModelBinding(missing);
        QVERIFY(!badModel.value("ok").toBool());
        QVERIFY(offline.modelStatus().contains("缺项"));
        QVERIFY(!badModel.value("issues").toList().isEmpty());
        const QVariantMap goodModel = offline.loadModelBinding(binding);
        QVERIFY2(goodModel.value("ok").toBool(), qPrintable(offline.modelStatus()));
        QVERIFY(!goodModel.value("hardwareValidated").toBool());
        const QVariantMap frame = offline.sampleModelAt(1.25);
        QVERIFY(frame.value("valid").toBool());
        QCOMPARE(frame.value("timeSec").toDouble(), 1.25);
        QCOMPARE(frame.value("baseFrame").toString(), QString("base"));
        QCOMPARE(frame.value("workpieceFrame").toString(), QString("workpiece"));
        QVERIFY(frame.value("baseToFlange").toMap().contains("translation"));
        QVERIFY(frame.value("baseToTcp").toMap().contains("translation"));
        QVERIFY(frame.value("linkPoses").toList().size() == 6);
        for (int joint = 0; joint < 6; ++joint) {
            const QVariantMap h = offline.verifyModelHierarchy(joint, 5.0);
            QVERIFY2(h.value("ok").toBool(), qPrintable(h.value("error").toString()));
            QVERIFY(h.value("upstreamMaxErrorMm").toDouble() < 1e-6);
            QVERIFY(h.value("downstreamMaxErrorMm").toDouble() > 1e-3);
        }
        // 迟到模型加载隔离与失败重试。
        const quint64 first = offline.beginModelLoad("model-A");
        const quint64 second = offline.beginModelLoad("model-B");
        QVERIFY(!offline.finishModelLoad(first, "model-A", true));
        QVERIFY(offline.finishModelLoad(second, "model-B", false));
        QVERIFY(offline.modelStatus().contains("重试"));
        const quint64 third = offline.beginModelLoad("model-B");
        QVERIFY(offline.finishModelLoad(third, "model-B", true));
    }

    void offlineControllerCollisionAndSimulationFlow() {
        OfflineController offline(nullptr);
        // 场景缺项：未知空间不能通过。
        QVariantMap missingScene{{"sceneId", "s"}, {"units", "mm"}, {"frame", "base"}, {"geometryVersion", "v1"}};
        const QVariantMap missingAudit = offline.auditCollisionScene(missingScene);
        QVERIFY(!missingAudit.value("ok").toBool());
        QVERIFY(missingAudit.value("unknownSpace").toBool());
        QVERIFY(!offline.collisionSceneAudit().value("missingObjects").toStringList().isEmpty());
        // 完整场景。
        CollisionScene scene; scene.sceneId = "scene"; scene.geometryVersion = "v1";
        scene.linkRadiiMm = {{8,8,7,7,6,6}}; scene.baseRadiusMm = 20; scene.toolRadiusMm = 10;
        scene.toolEffectiveLengthMm = 20; scene.spindleRadiusMm = 8; scene.spindleStartFraction = 0; scene.spindleEndFraction = 0.5;
        CollisionObject fixture; fixture.id = "fixture-1"; fixture.category = "fixture"; fixture.shape = CollisionShapeType::Box;
        fixture.pose = RigidPose::fromTaylorAngles(0, 0, 900, 0, 0, 0, "fixture-1", "base"); fixture.halfExtents = {{300,300,20}};
        CollisionObject workpiece = fixture; workpiece.id = "wp-1"; workpiece.category = "workpiece";
        workpiece.pose = RigidPose::fromTaylorAngles(0, 0, 900, 0, 0, 0, "wp-1", "base"); workpiece.halfExtents = {{100,100,10}};
        scene.objects = {fixture, workpiece};
        const QVariantMap sceneAudit = offline.auditCollisionScene(scene.toVariant());
        QVERIFY2(sceneAudit.value("ok").toBool(), qPrintable(offline.collisionStatus()));
        QVERIFY(!sceneAudit.value("unknownSpace").toBool());
        // 载入碰撞复核结果：违规定位、接触授权差异、绕行对照与采纳。
        CollisionCheckResult check; check.ok = true; check.sceneComplete = true; check.collisionFree = false;
        check.status = "CHECKED"; check.sampleStepDeg = 1.0;
        CollisionViolation violation; violation.objectA = "tool_effective"; violation.objectB = "wp-1";
        violation.code = "UNAUTHORIZED_TOOL_CONTACT"; violation.segmentIndex = 3; violation.pathIndexStart = 10;
        violation.pathIndexEnd = 20; violation.minimumClearanceMm = -1.2; violation.message = "越过授权";
        check.violations.push_back(violation);
        CollisionMotionWaypoint w0; w0.pathIndex = 5; w0.segmentIndex = 3; w0.segmentType = "transition"; w0.joints = {{1,2,3,4,5,6}};
        CollisionMotionWaypoint w1; w1.pathIndex = 15; w1.segmentIndex = 3; w1.segmentType = "transition"; w1.joints = {{2,3,4,5,6,7}};
        CollisionMotionWaypoint via; via.isVia = true; via.segmentIndex = 1; via.segmentType = "transition"; via.joints = {{3,3,3,3,3,3}};
        CollisionAvoidanceResult avoidance; avoidance.ok = true; avoidance.handoffAllowed = true; avoidance.contactPreserved = true;
        avoidance.collisionFree = true; avoidance.kinematicsRevalidated = true; avoidance.addedViaCount = 1;
        avoidance.preCheck.ok = true; avoidance.preCheck.status = "CHECKED"; avoidance.preCheck.sampleStepDeg = 1.0;
        avoidance.preCheck.sceneComplete = true; avoidance.preCheck.minimumClearanceMm = -1.0;
        avoidance.postCheck.ok = true; avoidance.postCheck.status = "CHECKED"; avoidance.postCheck.sampleStepDeg = 1.0;
        avoidance.postCheck.sceneComplete = true; avoidance.postCheck.minimumClearanceMm = 5.0; avoidance.postCheck.collisionFree = true;
        avoidance.waypoints = {w0, via, w1};
        QVariantMap review{{"scene", scene.toVariant()}, {"result", check.toVariant()},
            {"waypoints", QVariantList{w0.toVariant(), w1.toVariant()}},
            {"authorizedContacts", QVariantList{}}, {"avoidance", avoidance.toVariant()}};
        QTemporaryDir dir; QVERIFY(dir.isValid());
        const QString reviewPath = dir.filePath("collision-review.json");
        QFile reviewFile(reviewPath); QVERIFY(reviewFile.open(QIODevice::WriteOnly));
        reviewFile.write(QJsonDocument::fromVariant(review).toJson()); reviewFile.close();
        const QVariantMap loaded = offline.loadCollisionReviewFile(QUrl::fromLocalFile(reviewPath).toString());
        QVERIFY2(loaded.value("ok").toBool(), qPrintable(offline.collisionStatus()));
        QCOMPARE(offline.collisionViolations().size(), 1);
        const QVariantMap selection = offline.selectCollisionViolation(0);
        QVERIFY(selection.value("ok").toBool());
        QVERIFY(selection.value("hasPose").toBool());
        QCOMPARE(selection.value("objectA").toString(), QString("tool_effective"));
        QCOMPARE(selection.value("segmentIndex").toInt(), 3);
        QCOMPARE(selection.value("pathIndexStart").toInt(), 10);
        QCOMPARE(selection.value("pathIndexEnd").toInt(), 20);
        QCOMPARE(selection.value("minimumClearanceMm").toDouble(), -1.2);
        QVERIFY(!offline.selectCollisionViolation(9).value("ok").toBool());
        QVERIFY(!offline.auditCurrentContacts().value("ok").toBool());
        QVERIFY(!offline.contactAuthorizationAudit().value("authorizationDiff").toMap().value("unauthorized").toList().isEmpty());
        const QVariantMap cmp = offline.compareCurrentAvoidance();
        QVERIFY(cmp.value("ok").toBool());
        QVERIFY(cmp.value("canAdopt").toBool());
        QVERIFY(cmp.value("contactPreserved").toBool());
        QVERIFY(cmp.value("minimumClearanceAfterMm").toDouble() > cmp.value("minimumClearanceBeforeMm").toDouble());
        QVERIFY(!cmp.value("addedViaPoints").toList().isEmpty());
        const QVariantMap adopted = offline.adoptCurrentAvoidance();
        QVERIFY(adopted.value("ok").toBool());
        QCOMPARE(adopted.value("count").toInt(), 3);

        // V1.28 定时仿真：阶段分色、同时间戳联动、问题定位与关闭清空。
        Kr210ModelProfile profile; profile.profileId = "p"; profile.robotModel = "KR210-R2700-2";
        profile.externalAxesConfig = "none"; profile.units = "mm_deg"; profile.simulated = true;
        profile.links = {{Kr210Link{100,400,90,0}, Kr210Link{400,0,0,0}, Kr210Link{50,0,90,0},
                          Kr210Link{0,420,-90,0}, Kr210Link{0,0,90,0}, Kr210Link{0,100,0,0}}};
        profile.minDeg = {{-180,-120,-150,-180,-120,-180}}; profile.maxDeg = {{180,120,150,180,120,180}};
        const RigidPose tcp = RigidPose::fromTaylorAngles(0, 0, 100, 0, 0, 0, "tcp", "flange");
        const QVariantMap binding{{"profile", profile.toVariant()}, {"tcpToFlange", tcp.toVariant()},
            {"baseFrame", "base"}, {"workpieceFrame", "workpiece"}, {"zeroConvention", "DH-theta0"}};
        TimedTrajectoryResult timed; timed.ok = true; timed.status = "PLANNED"; timed.cycleTimeSec = 0.01; timed.totalDurationSec = 1.0;
        TimedTrajectorySample s0; s0.timeSec = 0; s0.joints = {{10,20,30,0,40,10}}; s0.segmentType = "approach"; s0.segmentIndex = 0;
        TimedTrajectorySample s1; s1.timeSec = 0.5; s1.joints = {{11,20,30,0,40,10}}; s1.segmentType = "contact"; s1.segmentIndex = 1;
        TimedTrajectorySample s2; s2.timeSec = 1.0; s2.joints = {{12,20,30,0,40,10}}; s2.segmentType = "transition"; s2.segmentIndex = 2;
        timed.samples = {s0, s1, s2};
        QVariantMap pre{{"ok", true}, {"preflightPassed", false}, {"exportAllowed", false}, {"hardwareValidated", false},
            {"totalDurationSec", 1.0}, {"issues", QVariantList{QVariantMap{{"code", "INTERP_VELOCITY_LIMIT"}, {"axis", "J1"},
                {"constraint", "velocity"}, {"timeStartSec", 0.5}, {"timeEndSec", 0.6}, {"message", "速度超限"}}}}};
        const QVariantMap simLoaded = offline.loadTimedSimulation(timed.toVariant(), pre, binding);
        QVERIFY2(simLoaded.value("ok").toBool(), qPrintable(offline.simulationStatus()));
        QCOMPARE(offline.modelFrame().value("valid").toBool(), true);
        QCOMPARE(offline.simulationState().value("loaded").toBool(), true);
        QVERIFY(!offline.simulationState().value("confirmAllowed").toBool());
        const QVariantList stages = offline.simulationState().value("stages").toList();
        QCOMPARE(stages.size(), 3);
        QCOMPARE(stages.at(0).toMap().value("colorToken").toString(), QString("yellow"));
        QCOMPARE(stages.at(1).toMap().value("colorToken").toString(), QString("green"));
        QCOMPARE(stages.at(2).toMap().value("colorToken").toString(), QString("purple"));
        QCOMPARE(stages.at(1).toMap().value("label").toString(), QString("接触"));
        const QString digest = offline.simulationState().value("trajectoryDigest").toString();
        QVERIFY(!digest.isEmpty());
        offline.simulationPlay(); offline.simulationAdvance(0.25); offline.simulationSetRate(2.0); offline.simulationAdvance(0.1);
        QVERIFY(std::abs(offline.simulationState().value("frame").toMap().value("timeSec").toDouble() - 0.45) < 1e-9);
        offline.simulationPause(); offline.simulationStep(0.05);
        QVERIFY(std::abs(offline.simulationState().value("frame").toMap().value("timeSec").toDouble() - 0.5) < 1e-9);
        QCOMPARE(offline.simulationState().value("frame").toMap().value("segmentType").toString(), QString("contact"));
        QCOMPARE(offline.simulationState().value("trajectoryDigest").toString(), digest);
        const QVariantMap sel = offline.simulationSelectIssue(0);
        QVERIFY(sel.value("ok").toBool());
        QVERIFY(std::abs(sel.value("timeSec").toDouble() - 0.5) < 1e-9);
        QCOMPARE(sel.value("axis").toString(), QString("J1"));
        QVERIFY(!offline.simulationState().value("confirmAllowed").toBool());
        QVERIFY(std::abs(offline.modelFrame().value("timeSec").toDouble() - 0.5) < 1e-9);
        // 旧报告撤销：工具/场景版本变化展示差异。
        TimedPreflightReport report; report.reportId = "r1"; report.jobId = "j1"; report.createdAt = "now";
        report.passed = true; report.exportAllowed = false; report.hardwareValidated = false; report.mode = "offline";
        report.conclusion = "OFFLINE"; report.bindings = {{"trajectory", "t1"}, {"tool", "tool1"}, {"scene", "s1"},
            {"limits", "l1"}, {"algorithm", "timed-preflight-v1"}};
        QVariantMap core{{"reportId", report.reportId}, {"jobId", report.jobId}, {"passed", report.passed},
            {"mode", report.mode}, {"bindings", report.bindings}};
        report.reportDigest = QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(core).toJson(QJsonDocument::Compact),
            QCryptographicHash::Sha256).toHex());
        QVariantMap ctx{{"trajectoryDigest", "t1"}, {"toolDigest", "tool1"}, {"sceneDigest", "s1"},
                        {"limitsProfile", "l1"}, {"algorithmVersion", "timed-preflight-v1"}, {"demoMode", false}};
        const QVariantMap valid = offline.validateSimulationReport(report.toVariant(), ctx);
        QVERIFY(valid.value("valid").toBool());
        QVERIFY(!valid.value("usableForRealMachine").toBool());
        ctx["toolDigest"] = "tool2";
        const QVariantMap stale = offline.validateSimulationReport(report.toVariant(), ctx);
        QVERIFY(!stale.value("valid").toBool());
        QCOMPARE(stale.value("code").toString(), QString("REPORT_STALE"));
        QVERIFY(!stale.value("differences").toList().isEmpty());
        const QVariantMap closed = offline.simulationClose();
        QVERIFY(closed.value("ok").toBool());
        QVERIFY(!offline.simulationState().value("loaded").toBool());
    }

    void offlineControllerEngineeringDriverSupervisedQualityAcceptance() {
        OfflineController offline(nullptr);
        // V1.30 工程档案缺项/模拟拒绝、只读核对差异且零运动、工具事务未知锁定与恢复。
        const QVariantMap engProfile{{"robotModel", "KR210-R2700-2"}, {"controlCabinetVersion", "KSS8.7"},
            {"authorizationId", "auth-1"}, {"backupDigest", QString(64, 'a')}, {"restoreEvidenceDigest", QString(64, 'b')},
            {"externalAxesConfig", "none"}, {"protocolProfileId", "rsi-v1"}, {"optionList", "RSI,EKI"},
            {"restoreVerified", true}, {"simulatedOnly", false}};
        QVERIFY2(offline.validateEngineering(engProfile).value("ok").toBool(), qPrintable(offline.engineeringStatus()));
        QVariantMap badEng = engProfile; badEng["controlCabinetVersion"] = ""; badEng["authorizationId"] = "";
        badEng["restoreVerified"] = false; badEng["externalAxesConfig"] = ""; badEng["simulatedOnly"] = true;
        const QVariantMap badEngResult = offline.validateEngineering(badEng);
        QVERIFY(!badEngResult.value("ok").toBool());
        QVERIFY(badEngResult.value("simulatedRejected").toBool());
        for (const QString &field : {"controlCabinetVersion", "authorizationId", "externalAxesConfig", "simulatedOnly"})
            QVERIFY(badEngResult.value("missingFields").toStringList().contains(field));
        QVariantMap readOnly{{"authorized", true}, {"unitA", "mm"}, {"unitB", "mm"}, {"directionA", "base"}, {"directionB", "base"},
            {"sourceA", "eki"}, {"sourceB", "eki"}, {"ageMsA", 20}, {"ageMsB", 30}, {"maxAgeMs", 100},
            {"motionCommandAttempted", false}};
        const QVariantMap roOk = offline.compareReadOnlyFeedback(readOnly);
        QVERIFY2(roOk.value("ok").toBool(), qPrintable(offline.engineeringStatus()));
        QCOMPARE(roOk.value("motionCommandsSent").toInt(), 0);
        QVariantMap roDev = readOnly; roDev["unitB"] = "deg"; roDev["directionB"] = "flange";
        roDev["sourceB"] = "rsi"; roDev["ageMsB"] = 200; roDev["motionCommandAttempted"] = true;
        const QVariantMap roBad = offline.compareReadOnlyFeedback(roDev);
        QVERIFY(!roBad.value("ok").toBool());
        QVERIFY(roBad.value("deviations").toStringList().contains("unit"));
        QVERIFY(roBad.value("deviations").toStringList().contains("direction"));
        QVERIFY(roBad.value("deviations").toStringList().contains("source"));
        QVERIFY(roBad.value("deviations").toStringList().contains("ageB"));
        QCOMPARE(roBad.value("motionCommandsSent").toInt(), 0);
        QVariantMap tool{{"writeAccepted", true}, {"readbackMatched", false}, {"explicitRecovery", false},
                         {"rePrepared", false}, {"motionPrepRequested", true}};
        QVERIFY(offline.evaluateToolTransaction(tool).value("toolUnknown").toBool());
        QVERIFY(!offline.evaluateToolTransaction(tool).value("motionPrepAllowed").toBool());
        tool["explicitRecovery"] = true; tool["readbackMatched"] = true; tool["rePrepared"] = true;
        QVERIFY(offline.evaluateToolTransaction(tool).value("motionPrepAllowed").toBool());

        // V1.31 力/主轴回放：残差、重复补偿、过期标定、伪连接、旧会话与断开不自动重启。
        offline.beginForceSession("force-1", "replay", "N/Nm", true, 50, 1000, 100,
                                  QVariantList{10, 2, 3, 1, 1, 1}, 1e-6);
        const QVariantMap forceReplay{{"frame", QVariantMap{{"connected", true}, {"valid", true}, {"timestampMs", 1000},
                {"unit", "N/Nm"}, {"wrench", QVariantList{16, 2, 3, 1, 1, 1}}}},
            {"calibration", QVariantMap{{"zero", QVariantList{1, 0, 0, 0, 0, 0}},
                {"gravityBase", QVariantList{5, 0, 0, 0, 0, 0}},
                {"toolToBaseRotation", QVariantList{1,0,0, 0,1,0, 0,0,1}}, {"unit", "N/Nm"}}},
            {"nowMs", 1050}, {"sessionIdTag", "force-1"}, {"applyCompensation", true}};
        const QVariantMap forceOk = offline.replayForceFrame(forceReplay);
        QVERIFY2(forceOk.value("accepted").toBool(), qPrintable(forceOk.value("reason").toString()));
        QVERIFY(forceOk.value("available").toBool());
        QVERIFY(std::abs(forceOk.value("residuals").toList().first().toDouble()) < 1e-9);
        QVariantMap forceAgain = forceReplay;
        auto frameAgain = forceAgain.value("frame").toMap(); frameAgain["timestampMs"] = 1060; frameAgain["wrench"] = QVariantList{17,2,3,1,1,1};
        forceAgain["frame"] = frameAgain; forceAgain["nowMs"] = 1070;
        const QVariantMap dup = offline.replayForceFrame(forceAgain);
        QVERIFY(!dup.value("accepted").toBool());
        QCOMPARE(dup.value("code").toString(), QString("FORCE_DOUBLE_COMPENSATION"));
        QVERIFY(dup.value("permitRevoked").toBool());
        OfflineController staleForce(nullptr);
        staleForce.beginForceSession("force-2", "replay", "N/Nm", true, 2000, 1000, 100, {}, 1e-3);
        QVariantMap forceReplay2 = forceReplay; forceReplay2["sessionIdTag"] = "force-2";
        const QVariantMap staleCal = staleForce.replayForceFrame(forceReplay2);
        QVERIFY(!staleCal.value("accepted").toBool());
        QCOMPARE(staleCal.value("code").toString(), QString("FORCE_CALIBRATION_STALE"));
        QVariantMap fakeReplay = forceReplay2; auto fakeFrame = fakeReplay.value("frame").toMap(); fakeFrame["connected"] = false; fakeReplay["frame"] = fakeFrame;
        const QVariantMap fake = staleForce.replayForceFrame(fakeReplay);
        QVERIFY(!fake.value("accepted").toBool() && fake.value("permitRevoked").toBool());
        QVERIFY(!fake.contains("compensated"));
        QVariantMap oldSession = forceReplay; oldSession["sessionIdTag"] = "force-old";
        const QVariantMap oldS = offline.replayForceFrame(oldSession);
        QVERIFY(!oldS.value("accepted").toBool());
        QCOMPARE(oldS.value("code").toString(), QString("FORCE_STALE_SESSION"));
        QVERIFY(!offline.disconnectForceSession().value("autoRestarted").toBool());

        offline.beginSpindleSession("spindle-1", "replay");
        QVERIFY(offline.requestSpindleSpeed(6000).value("accepted").toBool());
        QVERIFY(offline.spindleStatus().value("contactBlocked").toBool());
        QVariantMap fb{{"valid", true}, {"actualRpm", 5980}, {"timestampMs", 1000}, {"nowMs", 1020},
                       {"maxAgeMs", 100}, {"unit", "rpm"}, {"sessionIdTag", "spindle-1"}};
        const QVariantMap goodFb = offline.ingestSpindleFeedback(fb, 50);
        QVERIFY(goodFb.value("contactEntryAllowed").toBool());
        QCOMPARE(goodFb.value("requestedRpm").toDouble(), 6000.0);
        QCOMPARE(goodFb.value("actualRpm").toDouble(), 5980.0);
        fb["actualRpm"] = 4000; fb["timestampMs"] = 1030; fb["nowMs"] = 1040;
        const QVariantMap low = offline.ingestSpindleFeedback(fb, 50);
        QVERIFY(low.value("contactBlocked").toBool());
        QCOMPARE(low.value("code").toString(), QString("SPINDLE_SPEED_NOT_REACHED"));
        fb["actualRpm"] = 6000; fb["timestampMs"] = 1050; fb["nowMs"] = 1300;
        const QVariantMap stale = offline.ingestSpindleFeedback(fb, 50);
        QVERIFY(stale.value("contactBlocked").toBool());
        QCOMPARE(stale.value("code").toString(), QString("SPINDLE_FEEDBACK_STALE"));
        fb["timestampMs"] = 1060; fb["nowMs"] = 1070; fb["driveAlarm"] = true;
        const QVariantMap alarm = offline.ingestSpindleFeedback(fb, 50);
        QVERIFY(alarm.value("contactBlocked").toBool());
        QCOMPARE(alarm.value("code").toString(), QString("SPINDLE_DRIVE_ALARM"));
        fb["driveAlarm"] = false; fb["sessionIdTag"] = "spindle-old";
        QVERIFY(!offline.ingestSpindleFeedback(fb, 50).value("accepted").toBool());
        QVERIFY(!offline.disconnectSpindleSession().value("autoRestarted").toBool());

        // V1.32 监督执行：启动门禁、反馈推进、异常锁定不自动重发、快照与恢复。
        QVariantMap permitInputs;
        for (const QString &name : {"estop", "door", "clamp", "comm", "force", "tool", "spindle"})
            permitInputs[name] = QVariantMap{{"known", true}, {"ok", true}};
        permitInputs["preflightPassed"] = true;
        QVariantMap startReq{{"jobId", "job-1"}, {"taskId", "task-1"}, {"preflightDigest", QString(64, 'p')},
            {"noncontactRecordDigest", QString(64, 'n')}, {"preflightValid", true}, {"noncontactRecordValid", true},
            {"contactAuthorizationValid", true}, {"contactAuthorizationId", "contact-auth-1"}, {"forceFresh", true},
            {"spindleReady", true}, {"demoMode", false}, {"permitInputs", permitInputs}};
        const QVariantMap started = offline.startSupervisedExecution(startReq);
        QVERIFY2(started.value("ok").toBool(), qPrintable(started.value("reasons").toStringList().join(";")));
        QVERIFY(offline.supervisedState().value("running").toBool());
        QVariantMap demoReq = startReq; demoReq["demoMode"] = true;
        QVERIFY(!offline.startSupervisedExecution(demoReq).value("ok").toBool());
        QVERIFY(offline.startSupervisedExecution(startReq).value("ok").toBool());
        QVariantMap accept{{"jobId", "job-1"}, {"operationId", "op-1"}, {"segmentIndex", 0}, {"type", "accept"},
                           {"hasCompletionEvidence", false}, {"processData", ""}};
        const QVariantMap accepted = offline.applySupervisedFeedback(accept);
        QVERIFY(accepted.value("accepted").toBool() && !accepted.value("advanced").toBool());
        const QVariantMap dupAccept = offline.applySupervisedFeedback(accept);
        QVERIFY(dupAccept.value("ignored").toBool());
        QCOMPARE(dupAccept.value("code").toString(), QString("REPEAT_ACCEPT"));
        QVariantMap wrong{{"jobId", "job-1"}, {"operationId", "op-2"}, {"segmentIndex", 5}, {"type", "complete"},
                          {"hasCompletionEvidence", true}, {"processData", "x"}};
        const QVariantMap wrongR = offline.applySupervisedFeedback(wrong);
        QVERIFY(wrongR.value("ignored").toBool());
        QCOMPARE(wrongR.value("code").toString(), QString("OUT_OF_ORDER"));
        QVariantMap complete = accept; complete["type"] = "complete"; complete["hasCompletionEvidence"] = true; complete["processData"] = "f1=12";
        const QVariantMap doneR = offline.applySupervisedFeedback(complete);
        QVERIFY(doneR.value("advanced").toBool());
        QCOMPARE(offline.supervisedState().value("lastConfirmedSegmentIndex").toInt(), 0);
        QCOMPARE(offline.supervisedState().value("lastConfirmedOperationId").toString(), QString("op-1"));
        QVERIFY(offline.applySupervisedFeedback(complete).value("ignored").toBool());
        const QVariantMap anomaly = offline.superviseAnomaly("overforce",
            QVariantMap{{"ok", false}, {"stopTriggered", true}, {"locked", true}, {"code", "OVERFORCE"}, {"reason", "超力停止"}},
            QVariantMap{{"contactEntryAllowed", false}, {"code", "SPINDLE_OK"}, {"reason", ""}});
        QVERIFY(anomaly.value("locked").toBool());
        QVERIFY(anomaly.value("stopRequested").toBool());
        QVERIFY(!anomaly.value("autoResent").toBool());
        QVERIFY(!offline.supervisedState().value("permitActive").toBool());
        QTemporaryDir dir; QVERIFY(dir.isValid());
        const QString snapshotPath = dir.filePath("supervised.json");
        QVERIFY(offline.saveSupervisedSnapshot(QUrl::fromLocalFile(snapshotPath).toString()).value("ok").toBool());
        QVERIFY(offline.loadSupervisedSnapshot(QUrl::fromLocalFile(snapshotPath).toString()).value("ok").toBool());
        QVERIFY(!offline.supervisedState().value("running").toBool());
        QVERIFY(offline.supervisedState().value("locked").toBool());
        QFile snap(snapshotPath); QVERIFY(snap.open(QIODevice::ReadOnly)); QByteArray snapData = snap.readAll(); snap.close();
        snapData.replace("op-1", "op-X");
        const QString tamperedPath = dir.filePath("tampered.json");
        QFile tampered(tamperedPath); QVERIFY(tampered.open(QIODevice::WriteOnly)); tampered.write(snapData); tampered.close();
        QVERIFY(!offline.loadSupervisedSnapshot(QUrl::fromLocalFile(tamperedPath).toString()).value("ok").toBool());
        QVariantMap recovery{{"deviceReportedSegmentIndex", 2}, {"deviceState", "STOPPED"}, {"actualStateChecked", false},
            {"workpieceVerified", false}, {"rePreflightPassed", false}, {"rePreflightDigest", ""}, {"newAuthorizationValid", false}};
        const QVariantMap rec = offline.recoverSupervised(recovery);
        QVERIFY(!rec.value("canContinue").toBool());
        QVERIFY(!rec.value("autoResumed").toBool());
        QVERIFY(!rec.value("differences").toList().isEmpty());
        QVERIFY(rec.value("reason").toString().contains("重新预检"));
        recovery["actualStateChecked"] = true; recovery["workpieceVerified"] = true; recovery["rePreflightPassed"] = true;
        recovery["rePreflightDigest"] = QString(64, 'p'); recovery["newAuthorizationValid"] = true;
        offline.loadSupervisedSnapshot(QUrl::fromLocalFile(snapshotPath).toString());
        // 快照中停止未确认：即使其它核对齐备也保持锁定；显式确认停止并重存后仍不自动续跑。
        const QVariantMap recLocked = offline.recoverSupervised(recovery);
        QVERIFY(!recLocked.value("canContinue").toBool());
        QVERIFY(recLocked.value("reason").toString().contains("停止未确认"));
        QVERIFY(!offline.confirmSupervisedStop().value("locked").toBool());
        QVERIFY(!offline.supervisedState().value("running").toBool());
        QVERIFY(offline.saveSupervisedSnapshot(QUrl::fromLocalFile(snapshotPath).toString()).value("ok").toBool());
        QVERIFY(offline.loadSupervisedSnapshot(QUrl::fromLocalFile(snapshotPath).toString()).value("ok").toBool());
        const QVariantMap recOk = offline.recoverSupervised(recovery);
        QVERIFY2(recOk.value("canContinue").toBool(), qPrintable(recOk.value("reason").toString()));
        QVERIFY(!recOk.value("autoResumed").toBool());

        // V1.33 质量：复扫失配/合格阻断、偏差图例未知单列、历史查询/损坏报告、返修草稿。
        QVariantMap rescan{{"preWorkpieceId", "wp-1"}, {"postWorkpieceId", "wp-1"},
            {"baselineRegistrationResidualMm", 0.1}, {"maxBaselineResidualMm", 0.5}, {"coordinateVersion", "v1"}};
        QVariantMap deviation{{"width", 2}, {"height", 2}, {"cellMm", 1}, {"referenceHeightMm", 10},
            {"toleranceMm", 0.2}, {"unit", "mm"}, {"normalDirection", "+Z"},
            {"postHeightMm", QVariantList{10.5, 10.0, 8.0, QVariant()}}, {"validMask", QVariantList{1, 1, 1, 0}}};
        const QVariantMap assoc = offline.associateRescan(rescan, deviation);
        QVERIFY(offline.qualityState().value("rescanMatched").toBool());
        QVERIFY(!assoc.value("qualified").toBool());
        const QVariantMap dev = offline.qualityState().value("deviation").toMap();
        QCOMPARE(dev.value("legendUnit").toString(), QString("mm"));
        QVERIFY(!dev.value("positiveLabel").toString().isEmpty());
        QVERIFY(!dev.value("negativeLabel").toString().isEmpty());
        QVERIFY(dev.value("unknownLabel").toString().contains("缺测"));
        rescan["postWorkpieceId"] = "wp-2";
        QVERIFY(!offline.associateRescan(rescan, deviation).value("qualified").toBool());
        QVERIFY(!offline.qualityState().value("rescanMatched").toBool());
        ProductionEvidenceRecord ev; ev.evidenceId = "ev-1"; ev.createdAt = "2026-12-18T00:00:00Z";
        ev.taskId = "task-1"; ev.workpieceId = "wp-1"; ev.recipeId = "recipe-1"; ev.recipeVersion = "v1";
        ev.toolVersion = "tool-1"; ev.calibrationVersion = "cal-1"; ev.trajectoryDigest = QString(64, 't');
        ev.alarmLogDigest = QString(64, 'a'); ev.actualDurationSec = 12.0; ev.inspectionConclusion = "within_tolerance";
        QString err;
        const QString reportPath = dir.filePath("evidence-1.json");
        QVERIFY(saveProductionEvidenceFile(reportPath, ev, err));
        const QVariantMap opened = offline.openQualityReportFile(QUrl::fromLocalFile(reportPath).toString(), "wp-1", "2026-12-18");
        QVERIFY2(opened.value("ok").toBool(), qPrintable(offline.qualityStatus()));
        const QVariantMap query = offline.queryQualityHistory("wp-1", "2026-12-18", "2026-12-18", false);
        QCOMPARE(query.value("count").toInt(), 1);
        const QVariantMap rec0 = offline.qualityHistory().first().toMap();
        QCOMPARE(rec0.value("toolVersion").toString(), QString("tool-1"));
        QCOMPARE(rec0.value("recipeVersion").toString(), QString("v1"));
        QCOMPARE(rec0.value("calibrationVersion").toString(), QString("cal-1"));
        const QString corruptPath = dir.filePath("corrupt.json");
        QFile corrupt(corruptPath); QVERIFY(corrupt.open(QIODevice::WriteOnly)); corrupt.write("{bad"); corrupt.close();
        QVERIFY(!offline.openQualityReportFile(QUrl::fromLocalFile(corruptPath).toString()).value("ok").toBool());
        QVERIFY(offline.qualityStatus().contains("损坏"));
        QVariantMap suggestion{{"suggestionId", "sug-1"}, {"sourceTaskId", "task-1"}, {"sourceReportDigest", QString(64, 'r')},
            {"remainingMarginMm", 0.3}, {"minMarginMm", 0.1}, {"maxMarginMm", 0.5}, {"reviewEligible", true}};
        const QVariantMap draft = offline.createReworkDraft(suggestion, "operator-1", QString(64, 'r'));
        QVERIFY(draft.value("ok").toBool());
        QVERIFY(draft.value("originalReportPreserved").toBool());
        QVERIFY(draft.value("requiresTargetConfirmation").toBool());
        QVERIFY(draft.value("requiresPreflight").toBool());
        QVERIFY(!draft.value("autoExecuted").toBool());
        QVERIFY(!offline.createReworkDraft(suggestion, "", QString(64, 'r')).value("ok").toBool());

        // V1.34 验收矩阵：样本独立性、性能逐项对照、分级验收与发布范围失效。
        QVariantMap metrics{{"featureType", "parting_line"}, {"labelsComplete", true}, {"overlapsTuningBatch", false},
            {"truePositive", 8}, {"falsePositive", 1}, {"falseNegative", 1}, {"meanDistanceMm", 0.4},
            {"continuity", 0.9}, {"meanCorrectionMm", 0.2}};
        QVERIFY(offline.evaluateFeatureLineMetrics(metrics).value("acceptable").toBool());
        metrics["overlapsTuningBatch"] = true;
        QVERIFY(!offline.evaluateFeatureLineMetrics(metrics).value("acceptable").toBool());
        QVERIFY(offline.acceptanceState().value("featureLine").toMap().value("blockers").toStringList().contains("SAMPLE_OVERLAPS_TUNING"));
        QVariantMap perf{{"frozenPointCount", 1358000}, {"loadProfile", "load-approved"}, {"measurementDurationSec", 120},
            {"approvedDurationSec", 120}, {"measuredPeakMemoryMb", 512}, {"maxPeakMemoryMb", 1024},
            {"measuredUiLatencyMs", 40}, {"maxUiLatencyMs", 100}, {"replyP95Ms", 8}, {"maxReplyP95Ms", 10},
            {"replyP99Ms", 12}, {"maxReplyP99Ms", 15}, {"replyMaxMs", 20}, {"maxReplyMaxMs", 25},
            {"dropRatio", 0.001}, {"maxDropRatio", 0.01}};
        QVERIFY2(offline.evaluateTargetPerformance(perf).value("passed").toBool(), qPrintable(offline.acceptanceStatus()));
        perf["maxUiLatencyMs"] = 0;
        QVERIFY(!offline.evaluateTargetPerformance(perf).value("passed").toBool());
        QVariantMap evidence{{"softwarePassed", true}, {"readOnlyRecordPresent", true}, {"noncontactRecordPresent", true},
            {"contactRecordPresent", false}, {"contactCurrentAuthorization", false},
            {"metrologySampleIndependent", false}, {"metrologyRecordPresent", false}};
        const QVariantMap staged = offline.evaluateStagedAcceptance(evidence);
        QVERIFY(!staged.value("contactVerified").toBool());
        QVERIFY(!staged.value("qualityVerified").toBool());
        QVERIFY(staged.value("fieldTrialRequiresAuthorization").toBool());
        evidence["contactRecordPresent"] = true; evidence["contactCurrentAuthorization"] = true;
        evidence["metrologyRecordPresent"] = true; evidence["metrologySampleIndependent"] = true;
        QVERIFY(offline.evaluateStagedAcceptance(evidence).value("contactVerified").toBool());
        QVariantMap current{{"engineeringVersion", "eng-v2"}, {"deviceVersion", "dev-v1"}, {"toolVersion", "tool-v1"}};
        QVariantMap signedRecord{{"recordId", "rel-1"}, {"versions", QVariantMap{{"engineeringVersion", "eng-v1"},
            {"deviceVersion", "dev-v1"}, {"toolVersion", "tool-v1"}}}, {"capabilities", QStringList{"offline_planning", "noncontact"}}};
        const QVariantMap review = offline.reviewReleaseScope(current, QVariantList{signedRecord},
                                                               QStringList{"offline_planning", "noncontact", "contact"});
        QVERIFY(!review.value("publishAllowed").toBool());
        QVERIFY(!review.value("invalidatedItems").toStringList().isEmpty());
        QVERIFY(!review.value("revalidationChecklist").toStringList().isEmpty());
        QVERIFY(review.value("blockedCapabilities").toStringList().contains("offline_planning"));
        QVERIFY(review.value("blockedCapabilities").toStringList().contains("contact"));
        signedRecord["versions"] = current;
        QVERIFY(offline.reviewReleaseScope(current, QVariantList{signedRecord},
                                            QStringList{"offline_planning", "noncontact"}).value("publishAllowed").toBool());
    }

    void uiLayouts() {
        BackendPointCloud surface;
        for (int y = 0; y < 40; ++y) for (int x = 0; x < 60; ++x)
            surface.xyz.insert(surface.xyz.end(), {float(x), float(y), float(100 + 5 * std::sin(x / 8.0) + y * 0.2)});
        surface.width = surface.validCount = 2400; surface.height = 1;
        QString cloudError; const QString surfacePath = temp.filePath("surface.ply");
        QVERIFY(PointCloudIO::save(surfacePath, surface, cloudError));
        camera.loadPointCloud(surfacePath); QTRY_VERIFY(!camera.busy());
        perception.startProcessing(); QTRY_VERIFY(perception.isWorkpieceLocated());
        ForceController force; RecipeManager recipes; Logger logger;
        ThemeProvider theme; UiMetricsProvider metrics;
        RsiTrajectoryController rsi(&machine, &safety);
        OfflineController offline(&planning);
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
        ctx->setContextProperty("OfflineController", &offline);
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
        auto *simTabs = window->findChild<QObject *>("simulationTabs");
        auto *settingsTabs = window->findChild<QObject *>("settingsTabs");
        auto *topBar = window->findChild<QQuickItem *>("topStatusBar");
        auto *alarmBar = window->findChild<QQuickItem *>("alarmBar");
        auto *dashboardViewport = window->findChild<QQuickItem *>("dashboardViewport");
        auto *deviceMatrix = window->findChild<QQuickItem *>("dashboardDeviceMatrix");
        auto *taskPanel = window->findChild<QQuickItem *>("dashboardTaskPanel");
        auto *forceChart = window->findChild<QQuickItem *>("dashboardForceChart");
        const auto pageHeaders = window->findChildren<QQuickItem *>("pageHeader");
        QVERIFY(panel && nav && tabs && topBar && alarmBar);
        QVERIFY(dashboardViewport && deviceMatrix && taskPanel && forceChart);
        QVERIFY(!pageHeaders.isEmpty());
        QCOMPARE(workflow.steps().size(), 7);
        QCOMPARE(panel->property("stepEntries").toList().size(), 7);
        auto *stepRepeater = window->findChild<QObject *>("workflowStepRepeater");
        QVERIFY(stepRepeater);
        QCOMPARE(stepRepeater->property("model").toInt(), 7);
        QTRY_COMPARE(stepRepeater->property("count").toInt(), 7);
        // 设备标定页固定四个独立标签：相机 / 机械臂标定 / 机械臂控制 / 参数面板。
        QCOMPARE(tabs->property("count").toInt(), 4);
        QVERIFY(simTabs && settingsTabs);
        QCOMPARE(simTabs->property("count").toInt(), 5);
        QCOMPARE(settingsTabs->property("count").toInt(), 6);
        const QString shots = qEnvironmentVariable("SANDING_TEST_SCREENSHOTS");
        if (!shots.isEmpty()) QDir().mkpath(shots);
        for (const QSize size : {QSize(1024,640), QSize(1280,800), QSize(1920,1080)}) {
            // 先等待窗口暴露，避免首帧仍使用初始 1280×800 尺寸。
            QVERIFY(QTest::qWaitForWindowExposed(window));
            window->resize(size);
            QTRY_COMPARE(window->width(), size.width());
            QTRY_COMPARE(window->height(), size.height());
            QTRY_COMPARE(metrics.uiScale(), metrics.computeScale(size.width(), size.height()));
            QTRY_COMPARE(qRound(topBar->height()), qRound(56 * metrics.uiScale()));
            QTRY_COMPARE(qRound(alarmBar->height()), qRound(32 * metrics.uiScale()));
            for (auto *header : pageHeaders) {
                if (!header->isVisible())
                    continue;
                QVERIFY(qAbs(qRound(header->height()) - qRound(36 * metrics.uiScale())) <= 1);
            }
            QTest::qWait(300);
            for (int page = 0; page < 8; ++page) {
                nav->setProperty("currentIndex", page);
                if (page == 3) {
                    QVERIFY(perception.setParameters({{"roiEnabled", true}}));
                    perception.startProcessing(); QTRY_VERIFY(perception.isWorkpieceLocated());
                    QVERIFY(perception.setStageParameters(0,{{"sourceConfirmed",true},{"sourceFrame","offline_surface"}}));
                    QVERIFY(perception.setStageParameters(2,{{"statisticalEnabled",false}}));
                    QVERIFY(perception.setStageParameters(3,{{"fixtureConfirmed",true}}));
                    QVERIFY(perception.setStageParameters(4,{{"normalK",16},{"normalRadiusMm",5.0}}));
                    QVERIFY(perception.setStageParameters(5,{{"referenceDefined",true},{"referenceMinX",0},{"referenceMaxX",60},
                        {"referenceMinY",0},{"referenceMaxY",40},{"referenceZ",104},{"referenceCellMm",2},
                        {"toleranceMm",20},{"maxResidualMm",20},{"minCoverage",0.9},{"minNormalRatio",0.9}}));
                    auto *regionPage=window->findChild<QObject *>("regionPlanningPage");
                    regionPage->setProperty("previewMode","raw");QVERIFY(QMetaObject::invokeMethod(regionPage,"updatePreview"));
                    perception.startStage(0,true);QTRY_VERIFY(!perception.busy());QVERIFY2(perception.canConfirmPlanning(),qPrintable(perception.statusMessage()));
                    QTRY_VERIFY(!camera.pointCloudPreviewBusy());
                    QCOMPARE(camera.pointCloudPreviewStatistics()["mode"].toString(),QString("raw"));
                    regionPage->setProperty("previewMode","processed");QVERIFY(QMetaObject::invokeMethod(regionPage,"updatePreview"));
                }
                QTest::qWait(200);
                QVERIFY(panel->isVisible());
                const QPointF corner = panel->mapToScene(QPointF());
                QVERIFY(corner.x() > 0 && corner.x() < size.width() / 2);
                QVERIFY(corner.y() >= topBar->height());
                QVERIFY(corner.x() + panel->width() <= size.width() + 1);
                QVERIFY(corner.y() + panel->height() <= size.height());
                for (int index = 0; index < 7; ++index) {
                    QQuickItem *step = nullptr;
                    QVERIFY(QMetaObject::invokeMethod(stepRepeater, "itemAt", Qt::DirectConnection,
                                                      Q_RETURN_ARG(QQuickItem *, step), Q_ARG(int, index)));
                    QVERIFY(step);
                    QVERIFY(step->isVisible());
                    QVERIFY(step->width() > 0 && step->height() > 0);
                    QCOMPARE(step->property("stepEntry").toMap().value("name").toString(),
                             workflow.steps().at(index).toMap().value("name").toString());
                    const auto stepChildren = step->childItems();
                    QVERIFY(!stepChildren.isEmpty());
                    auto *delegate = stepChildren.first();
                    QVERIFY(delegate->isVisible());
                    QVERIFY(delegate->width() > 0 && delegate->height() > 0);
                    const auto pos = step->mapToItem(panel, QPointF());
                    QVERIFY(pos.x() >= 0 && pos.y() >= 0);
                    QVERIFY(pos.x() + step->width() <= panel->width() + 1);
                    QVERIFY(pos.y() + step->height() <= panel->height() + 1);
                }
                for (const auto &name : {"refreshWorkflow", "backWorkflow", "restartWorkflow"}) {
                    auto *button = panel->findChild<QQuickItem *>(name);
                    QVERIFY(button && button->isVisible());
                    const auto pos = button->mapToItem(panel, QPointF());
                    QVERIFY(pos.x() >= 0 && pos.y() >= 0);
                    QVERIFY(pos.x() + button->width() <= panel->width() + 1);
                    QVERIFY(pos.y() + button->height() <= panel->height() + 1);
                }
                if (page == 0) {
                    for (auto *region : {dashboardViewport, deviceMatrix, taskPanel, forceChart}) {
                        QVERIFY(region->isVisible());
                        QVERIFY(region->width() > 0 && region->height() > 0);
                        const QPointF origin = region->mapToScene(QPointF());
                        QVERIFY(origin.x() >= panel->mapToScene(QPointF()).x());
                        QVERIFY(origin.y() >= corner.y() + panel->height());
                        QVERIFY(origin.x() + region->width() <= size.width() + 1);
                        QVERIFY(origin.y() + region->height() <= alarmBar->mapToScene(QPointF()).y() + 1);
                    }
                    if (!shots.isEmpty()) {
                        auto *geometry = dashboardViewport->findChild<QObject *>("robotStepGeometry");
                        QVERIFY(geometry);
                        QTRY_VERIFY_WITH_TIMEOUT(geometry->property("ready").toBool(), 60000);
                        QTest::qWait(200);
                    }
                }
                if (page == 2 || page == 3) {
                    auto *mouseArea = window->findChild<QQuickItem *>(page == 2 ? "scanPointCloudMouseArea" : "regionPointCloudMouseArea");
                    QVERIFY(mouseArea && mouseArea->isVisible());
                    // 两页视图区均不再包在滚动容器中：旋转/缩放不得移动视图控件或翻页。
                    const QPointF previewOrigin = mouseArea->mapToScene(QPointF());
                    const auto raw = camera.pointCloudSnapshot();
                    const auto processed = perception.processedSnapshot();
                    const int stepBeforeRotation = workflow.currentStep();
                    for (bool showProcessed : {false, true}) {
                        if (showProcessed) perception.showProcessedPointCloud();
                        else camera.showRawPointCloud();
                        camera.resetPointCloudView();
                        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
                        const QString initialImage = camera.frameSource();
                        QVERIFY(!initialImage.isEmpty());
                        const QPoint start = mouseArea->mapToScene(QPointF(mouseArea->width() * 0.4, mouseArea->height() * 0.65)).toPoint();
                        for (Qt::MouseButton button : {Qt::LeftButton, Qt::MiddleButton}) {
                            QSignalSpy viewChanges(&camera, &CameraController::frameSourceChanged);
                            QTest::mouseMove(window, start, 10);
                            QTest::mousePress(window, button, Qt::NoModifier, start, 10);
                            for (int move = 1; move <= 4; ++move)
                                QTest::mouseMove(window, start + QPoint(move * 14, -move * 10), 15);
                            QTest::mouseRelease(window, button, Qt::NoModifier, start + QPoint(56, -40), 10);
                            QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
                            QVERIFY2(viewChanges.count() > 0, qPrintable(QString("page %1 button %2 did not rotate").arg(page).arg(int(button))));
                            QVERIFY(camera.frameSource() != initialImage);
                            QCOMPARE(mouseArea->mapToScene(QPointF()), previewOrigin);
                            QCOMPARE(camera.pointCloudSnapshot().get(), raw.get());
                            QCOMPARE(perception.processedSnapshot().get(), processed.get());
                            QCOMPARE(workflow.currentStep(), stepBeforeRotation);
                            QTest::mouseDClick(window, button, Qt::NoModifier, start, 10);
                            QTest::mouseRelease(window, button, Qt::NoModifier, start, 10);
                            QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
                            QTRY_COMPARE(camera.frameSource(), initialImage);
                            const int changesAfterReset = viewChanges.count();
                            QTest::mouseMove(window, start + QPoint(20, 10), 10);
                            QCOMPARE(viewChanges.count(), changesAfterReset);
                        }
                    }
                    // 真实滚轮事件：两页、原始/处理点云都按倍率重绘，区域页不翻页，数据不变。
                    for (bool showProcessed : {false, true}) {
                        if (showProcessed) perception.showProcessedPointCloud();
                        else camera.showRawPointCloud();
                        camera.resetPointCloudView();
                        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
                        const QString baseImage = camera.frameSource();
                        QVERIFY(!baseImage.isEmpty());
                        QCOMPARE(camera.pointCloudPreviewStatistics().value("zoom").toDouble(), 1.0);
                        const QPoint zoomPos = mouseArea->mapToScene(QPointF(mouseArea->width() * 0.5, mouseArea->height() * 0.5)).toPoint();
                        const int stepBeforeZoom = workflow.currentStep();
                        const auto rawBefore = camera.pointCloudSnapshot();
                        const auto processedBefore = perception.processedSnapshot();
                        QWheelEvent zoomInEvent(zoomPos, window->mapToGlobal(zoomPos), QPoint(0, 0), QPoint(0, 120),
                                                Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                        QGuiApplication::sendEvent(window, &zoomInEvent);
                        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
                        QVERIFY2(camera.frameSource() != baseImage, "滚轮向上应放大点云预览");
                        const double zoomInValue = camera.pointCloudPreviewStatistics().value("zoom").toDouble();
                        QVERIFY(zoomInValue > 1.0);
                        QWheelEvent zoomOutEvent(zoomPos, window->mapToGlobal(zoomPos), QPoint(0, 0), QPoint(0, -120),
                                                 Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                        QGuiApplication::sendEvent(window, &zoomOutEvent);
                        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
                        QVERIFY(camera.pointCloudPreviewStatistics().value("zoom").toDouble() < zoomInValue);
                        QCOMPARE(mouseArea->mapToScene(QPointF()), previewOrigin);
                        QCOMPARE(camera.pointCloudSnapshot().get(), rawBefore.get());
                        QCOMPARE(perception.processedSnapshot().get(), processedBefore.get());
                        QCOMPARE(workflow.currentStep(), stepBeforeZoom);
                        camera.zoomPointCloud(120);
                        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
                        QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, zoomPos, 10);
                        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, zoomPos, 10);
                        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
                        QCOMPARE(camera.pointCloudPreviewStatistics().value("zoom").toDouble(), 1.0);
                        QCOMPARE(camera.frameSource(), baseImage);
                    }
                    if(page==3){
                        auto *regionPage=window->findChild<QObject *>("regionPlanningPage");QVERIFY(regionPage);
                        auto *roiButton=window->findChild<QQuickItem *>("regionSelectRoi");QVERIFY(roiButton&&roiButton->isEnabled());
                        QVERIFY(!roiButton->property("checkable").toBool());
                        const auto originalParameters=perception.parameters();
                        camera.resetPointCloudView();QTRY_VERIFY(!camera.pointCloudPreviewBusy());
                        QSignalSpy selections(&camera,&CameraController::pointCloudRoiSelected);
                        const auto buttonCenter=roiButton->mapToScene(QPointF(roiButton->width()/2,roiButton->height()/2)).toPoint();
                        const auto begin=mouseArea->mapToScene(QPointF(mouseArea->width()*.05,mouseArea->height()*.08)).toPoint();
                        const auto end=mouseArea->mapToScene(QPointF(mouseArea->width()*.95,mouseArea->height()*.92)).toPoint();
                        QVERIFY(QMetaObject::invokeMethod(roiButton,"clicked"));
                        QVERIFY(regionPage->property("selectRoi").toBool());
                        QCOMPARE(mouseArea->property("cursorShape").toInt(),int(Qt::CrossCursor));
                        const auto yawBefore=camera.pointCloudPreviewStatistics()["yaw"];
                        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,begin);
                        for(int move=1;move<=4;++move)QTest::mouseMove(window,begin+(end-begin)*move/4,15);
                        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,end);
                        QVERIFY(!regionPage->property("selectRoi").toBool());
                        QCOMPARE(mouseArea->property("cursorShape").toInt(),int(Qt::OpenHandCursor));
                        QTRY_COMPARE(selections.count(),1);QTRY_VERIFY(!camera.pointCloudPreviewBusy());
                        QCOMPARE(camera.pointCloudPreviewStatistics()["yaw"],yawBefore);
                        QCOMPARE(camera.pointCloudSnapshot().get(),raw.get());
                        const auto roiParameters=perception.parameters();
                        // 紧接下一次左/中键拖动均恢复旋转，不提交第二份 ROI。
                        const auto rotateStart=mouseArea->mapToScene(QPointF(mouseArea->width()*.4,mouseArea->height()*.5)).toPoint();
                        for(auto button:{Qt::LeftButton,Qt::MiddleButton}){
                            const auto yaw=camera.pointCloudPreviewStatistics()["yaw"].toDouble();
                            QTest::mousePress(window,button,Qt::NoModifier,rotateStart);
                            for(int move=1;move<=4;++move)QTest::mouseMove(window,rotateStart+QPoint(move*10,-move*5),15);
                            QTest::mouseRelease(window,button,Qt::NoModifier,rotateStart+QPoint(40,-20));
                            QTRY_VERIFY(!camera.pointCloudPreviewBusy());
                            QVERIFY(camera.pointCloudPreviewStatistics()["yaw"].toDouble()!=yaw);
                            QCOMPARE(selections.count(),1);QCOMPARE(perception.parameters(),roiParameters);
                        }
                        // 普通单击或小框消耗本次模式，不产生 ROI；离开页面也撤销已开启模式。
                        QVERIFY(QMetaObject::invokeMethod(roiButton,"clicked"));
                        QVERIFY(regionPage->property("selectRoi").toBool());
                        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,rotateStart);
                        QVERIFY(!regionPage->property("selectRoi").toBool());QCOMPARE(selections.count(),1);
                        QVERIFY(QMetaObject::invokeMethod(roiButton,"clicked"));
                        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,rotateStart);
                        QTest::mouseMove(window,rotateStart+QPoint(2,2),15);
                        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,rotateStart+QPoint(2,2));
                        QVERIFY(!regionPage->property("selectRoi").toBool());QCOMPARE(selections.count(),1);
                        QVERIFY(QMetaObject::invokeMethod(roiButton,"clicked"));
                        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,rotateStart);
                        QTest::mouseMove(window,rotateStart+QPoint(30,20),15);
                        mouseArea->ungrabMouse();
                        QTRY_VERIFY(!regionPage->property("selectRoi").toBool());
                        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,rotateStart+QPoint(30,20));
                        QCOMPARE(selections.count(),1);
                        // 空区域请求虽然在后台失败，释放时也已恢复拖动模式。
                        QSignalSpy selectionErrors(&camera,&CameraController::cameraError);
                        QVERIFY(QMetaObject::invokeMethod(roiButton,"clicked"));
                        const auto emptyBegin=mouseArea->mapToScene(QPointF(mouseArea->width()*.01,mouseArea->height()*.02)).toPoint();
                        const auto emptyEnd=mouseArea->mapToScene(QPointF(mouseArea->width()*.12,mouseArea->height()*.2)).toPoint();
                        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,emptyBegin);
                        QTest::mouseMove(window,emptyEnd,15);
                        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,emptyEnd);
                        QVERIFY(!regionPage->property("selectRoi").toBool());
                        QTRY_COMPARE(selectionErrors.count(),1);
                        QCOMPARE(selectionErrors.first().at(0).toString(),QString("ROI_EMPTY"));
                        QCOMPARE(selections.count(),1);
                        QVERIFY(QMetaObject::invokeMethod(roiButton,"clicked"));
                        QVERIFY(regionPage->property("selectRoi").toBool());
                        perception.startStage(0,false);
                        QTRY_VERIFY(!regionPage->property("selectRoi").toBool());QTRY_VERIFY(!perception.busy());
                        QVERIFY(QMetaObject::invokeMethod(roiButton,"clicked"));
                        QVERIFY(regionPage->property("selectRoi").toBool());
                        nav->setProperty("currentIndex",2);QTest::qWait(20);
                        QVERIFY(!regionPage->property("selectRoi").toBool());
                        nav->setProperty("currentIndex",3);QTest::qWait(20);
                        // 恢复原参数和流程结果，后续三档布局/图片检查继续使用同一份输入。
                        QVERIFY(perception.setParameters(originalParameters));
                        camera.resetPointCloudView();perception.startStage(0,true);
                        QTRY_VERIFY(!perception.busy());QVERIFY(perception.canConfirmPlanning());
                        QTRY_VERIFY(!camera.pointCloudPreviewBusy());
                        // P1.1 工具状态：浏览/ROI/矩形选面/手动线互斥，矩形释放回浏览，线编辑持续到取消。
                        regionPage->setProperty("rightTab",3);QTest::qWait(40);
                        auto *tools=window->findChild<QQuickItem *>("regionSelectionTools");QVERIFY(tools&&tools->isVisible());
                        for(const auto &name:{"regionToolBrowse","regionSelectRoi","regionToolFaceRect","regionToolLine"}){
                            auto *button=tools->findChild<QQuickItem *>(name);QVERIFY2(button,name);
                            QVERIFY(button->isVisible());
                            const auto pos=button->mapToItem(tools,QPointF());
                            QVERIFY(pos.x()>=-1&&pos.y()>=-1);
                            QVERIFY(pos.x()+button->width()<=tools->width()+1);
                            QVERIFY(pos.y()+button->height()<=tools->height()+1);
                        }
                        auto *lineButton=tools->findChild<QQuickItem *>("regionToolLine");QVERIFY(lineButton&&lineButton->isEnabled());
                        auto *lineFinish=tools->findChild<QQuickItem *>("regionLineFinish");
                        auto *toolCancel=tools->findChild<QQuickItem *>("regionToolCancel");
                        QVERIFY(QMetaObject::invokeMethod(lineButton,"clicked"));
                        QCOMPARE(planning.selectionTool(),QString("line"));
                        QCOMPARE(mouseArea->property("cursorShape").toInt(),int(Qt::CrossCursor));
                        QVERIFY(lineFinish&&!lineFinish->isEnabled()); // 少于两个点不能完成。
                        auto *lineEditor=window->findChild<QQuickItem *>("regionLineEditor");QVERIFY(lineEditor&&lineEditor->isVisible());
                        auto *lineInsert=lineEditor->findChild<QQuickItem *>("regionLineInsert");QVERIFY(lineInsert&&!lineInsert->isEnabled());
                        auto *lineReverse=lineEditor->findChild<QQuickItem *>("regionLineReverse");QVERIFY(lineReverse&&!lineReverse->isEnabled());
                        QVERIFY(QMetaObject::invokeMethod(toolCancel,"clicked"));
                        QCOMPARE(planning.selectionTool(),QString("browse"));
                        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(),10000);
                        QTest::qWait(100);
                        auto *faceButton=tools->findChild<QQuickItem *>("regionToolFaceRect");QVERIFY(faceButton&&faceButton->isEnabled());
                        QVERIFY(QMetaObject::invokeMethod(faceButton,"clicked"));
                        QCOMPARE(planning.selectionTool(),QString("faceRect"));
                        const auto faceBegin=mouseArea->mapToScene(QPointF(mouseArea->width()*.35,mouseArea->height()*.35)).toPoint();
                        const auto faceEnd=mouseArea->mapToScene(QPointF(mouseArea->width()*.65,mouseArea->height()*.65)).toPoint();
                        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,faceBegin);
                        for(int move=1;move<=4;++move)QTest::mouseMove(window,faceBegin+(faceEnd-faceBegin)*move/4,15);
                        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,faceEnd);
                        QCOMPARE(planning.selectionTool(),QString("browse"));
                        QTRY_VERIFY(planning.facePointCount()>0);
                        QTRY_VERIFY(planning.faceComponentCount()>0);
                        // 多边形：逐点累积、绘制叠加、闭合后异步分离；完成自动回浏览。
                        auto *polygonButton=tools->findChild<QQuickItem *>("regionToolPolygon");QVERIFY(polygonButton&&polygonButton->isEnabled());
                        QVERIFY(QMetaObject::invokeMethod(polygonButton,"clicked"));
                        QCOMPARE(planning.selectionTool(),QString("facePolygon"));
                        QCOMPARE(mouseArea->property("cursorShape").toInt(),int(Qt::CrossCursor));
                        for(const auto &p:{QPointF(.35,.35),QPointF(.65,.35),QPointF(.5,.65)}){
                            const auto pos=mouseArea->mapToScene(QPointF(mouseArea->width()*p.x(),mouseArea->height()*p.y())).toPoint();
                            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,pos);
                        }
                        QCOMPARE(planning.polygonPointCount(),3);
                        auto *polygonOverlay=window->findChild<QQuickItem *>("regionPolygonOverlay");QVERIFY(polygonOverlay&&polygonOverlay->isVisible());
                        auto *polygonFinish=tools->findChild<QQuickItem *>("regionPolygonFinish");QVERIFY(polygonFinish&&polygonFinish->isEnabled());
                        const int componentBefore=planning.faceComponentCount();
                        QVERIFY(QMetaObject::invokeMethod(polygonFinish,"clicked"));
                        QCOMPARE(planning.selectionTool(),QString("browse"));
                        QTRY_VERIFY(planning.facePointCount()>0);
                        QTRY_VERIFY(planning.faceComponentCount()>0);
                        QVERIFY(planning.faceComponentCount()>=componentBefore || componentBefore==0);
                        // 组合方式与种子入口：状态互斥，种子工具点击后等待结果或取消。
                        auto *combineTools=window->findChild<QQuickItem *>("regionCombineTools");QVERIFY(combineTools&&combineTools->isVisible());
                        auto *subtractButton=combineTools->findChild<QQuickItem *>("regionCombineSubtract");QVERIFY(subtractButton);
                        auto *excludeButton=combineTools->findChild<QQuickItem *>("regionCombineExclude");QVERIFY(excludeButton);
                        QVERIFY(QMetaObject::invokeMethod(subtractButton,"clicked"));
                        QCOMPARE(planning.selectionCombineMode(),QString("subtract"));
                        QVERIFY(QMetaObject::invokeMethod(excludeButton,"clicked"));
                        QCOMPARE(planning.selectionCombineMode(),QString("exclude"));
                        QVERIFY(planning.setSelectionCombineMode("replace"));
                        auto *seedButton=tools->findChild<QQuickItem *>("regionToolSeed");QVERIFY(seedButton&&seedButton->isEnabled());
                        QVERIFY(QMetaObject::invokeMethod(seedButton,"clicked"));
                        QCOMPARE(planning.selectionTool(),QString("faceSeed"));
                        QCOMPARE(mouseArea->property("cursorShape").toInt(),int(Qt::CrossCursor));
                        planning.cancelSelectionTool();
                        QCOMPARE(planning.selectionTool(),QString("browse"));
                        // 目标页：选面草稿提交为对象，列表/复制/删除/撤销可用。
                        QVERIFY(planning.beginSelectionTool("faceRect"));
                        const auto targetBegin=mouseArea->mapToScene(QPointF(mouseArea->width()*.35,mouseArea->height()*.35)).toPoint();
                        const auto targetEnd=mouseArea->mapToScene(QPointF(mouseArea->width()*.65,mouseArea->height()*.65)).toPoint();
                        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,targetBegin);
                        for(int move=1;move<=4;++move)QTest::mouseMove(window,targetBegin+(targetEnd-targetBegin)*move/4,15);
                        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,targetEnd);
                        QTRY_VERIFY(planning.faceComponentCount()>0);
                        auto *targetTab=window->findChild<QQuickItem *>("regionTabTargets");QVERIFY(targetTab);
                        QVERIFY(QMetaObject::invokeMethod(targetTab,"clicked"));
                        QCOMPARE(regionPage->property("rightTab").toInt(),2);
                        auto *targetPanel=window->findChild<QQuickItem *>("regionTargetPanel");QVERIFY(targetPanel&&targetPanel->isVisible());
                        auto *pathPanel=window->findChild<QQuickItem *>("regionPathPanel");QVERIFY(pathPanel);
                        auto *pathGenerate=window->findChild<QQuickItem *>("regionPathGenerate");QVERIFY(pathGenerate);
                        auto *commitFace=window->findChild<QQuickItem *>("regionCommitFace");QVERIFY(commitFace&&commitFace->isEnabled());
                        QVERIFY(QMetaObject::invokeMethod(commitFace,"clicked"));
                        QTRY_VERIFY(planning.targetCount()>0);
                        auto *targetRepeater=window->findChild<QObject *>("regionTargetRepeater");
                        QVERIFY(targetRepeater);
                        QQuickItem *targetDelegate=nullptr;
                        QTRY_VERIFY_WITH_TIMEOUT((QMetaObject::invokeMethod(targetRepeater,"itemAt",Qt::DirectConnection,
                            Q_RETURN_ARG(QQuickItem*,targetDelegate),Q_ARG(int,0)), targetDelegate != nullptr), 5000);
                        QQuickItem *targetRow=targetDelegate->findChild<QQuickItem *>("regionTargetRow0");
                        QVERIFY(targetRow&&targetRow->isVisible());
                        auto *targetName=window->findChild<QQuickItem *>("regionTargetName");QVERIFY(targetName);
                        QCOMPARE(targetName->property("text").toString(),planning.selectedTarget().value("name").toString());
                        const int beforeQmlDuplicate=planning.targetCount();
                        auto *duplicateButton=window->findChild<QQuickItem *>("regionTargetDuplicate");QVERIFY(duplicateButton);
                        QVERIFY(QMetaObject::invokeMethod(duplicateButton,"clicked"));
                        QTRY_COMPARE_WITH_TIMEOUT(planning.targetCount(),beforeQmlDuplicate+1,5000);
                        auto *undoButton=window->findChild<QQuickItem *>("regionTargetUndo");QVERIFY(undoButton&&undoButton->isEnabled());
                        QVERIFY(QMetaObject::invokeMethod(undoButton,"clicked"));
                        QTRY_COMPARE_WITH_TIMEOUT(planning.targetCount(),beforeQmlDuplicate,5000);
                        auto *deleteButton=window->findChild<QQuickItem *>("regionTargetDelete");QVERIFY(deleteButton);
                        QVERIFY(QMetaObject::invokeMethod(deleteButton,"clicked"));
                        QTRY_COMPARE_WITH_TIMEOUT(planning.targetCount(),0,5000);
                        auto *clearButton=window->findChild<QQuickItem *>("regionTargetClear");
                        if(clearButton&&clearButton->isEnabled())
                            QVERIFY(QMetaObject::invokeMethod(clearButton,"clicked"));
                        QCOMPARE(planning.targetCount(),0);
                        // P1.8 线工艺属性编辑器：线目标选中后显示线宽/偏置/道数/所属面/侧别/方向与带宽校验。
                        // 放大点径并等待新预览帧，保证可见拾取在曲面预览上可命中。
                        const quint64 frameBefore = camera.pointCloudFrameId();
                        const bool sizeChanged = !qFuzzyCompare(camera.pointCloudPointSize(), 6.0);
                        camera.setPointCloudPointSize(6);
                        QTRY_VERIFY_WITH_TIMEOUT(!camera.pointCloudPreviewBusy(), 10000);
                        if (sizeChanged)
                            QTRY_VERIFY_WITH_TIMEOUT(camera.pointCloudFrameId() != frameBefore, 10000);
                        else
                            QTRY_VERIFY_WITH_TIMEOUT(camera.pointCloudFrameId() > 0, 5000);
                        QVERIFY(planning.beginSelectionTool("line"));
                        auto tryPick = [&](double u, double v) -> bool {
                            const int before = planning.selectionPointCount();
                            if (!planning.addLinePoint(u, v, camera.pointCloudFrameId())) return false;
                            for (int wait = 0; wait < 10 && planning.selectionPointCount() == before; ++wait)
                                QTest::qWait(30);
                            return planning.selectionPointCount() > before;
                        };
                        // 在预览内容区按网格尝试命中可见表面，避免依赖单点是否落在点间隙。
                        double chosenU = 0.5, chosenV = 0.5;
                        bool firstPicked = false;
                        for (double v = 0.3; v <= 0.71 && !firstPicked; v += 0.1) {
                            for (double u = 0.3; u <= 0.71 && !firstPicked; u += 0.1) {
                                if (tryPick(u, v)) {
                                    chosenU = u;
                                    chosenV = v;
                                    firstPicked = true;
                                }
                            }
                        }
                        QVERIFY2(firstPicked, qPrintable(planning.selectionHint()));
                        bool secondPicked = false;
                        const double offsets[][2] = {{0.08,0},{-0.08,0},{0,0.08},{0,-0.08},
                                                     {0.12,0},{-0.12,0},{0,0.12},{0,-0.12}};
                        for (const auto &offset : offsets) {
                            if (secondPicked) break;
                            secondPicked = tryPick(chosenU + offset[0], chosenV + offset[1]);
                        }
                        QVERIFY(secondPicked);
                        QVERIFY(planning.finishSelectionTool());
                        QTRY_VERIFY_WITH_TIMEOUT(!planning.lineFitBusy(), 10000);
                        QTRY_VERIFY_WITH_TIMEOUT(planning.lineFitValid(), 5000);
                        QVERIFY(planning.commitLineDraftAsTarget());
                        QTRY_COMPARE_WITH_TIMEOUT(planning.targetCount(), 1, 5000);
                        auto *targetLineEditor=window->findChild<QQuickItem *>("regionTargetLineEditor");
                        QTRY_VERIFY(targetLineEditor&&targetLineEditor->isVisible());
                        auto *targetLineWidth=window->findChild<QQuickItem *>("regionTargetLineWidth");
                        QVERIFY(targetLineWidth&&targetLineWidth->isVisible());
                        auto *validateBand=window->findChild<QQuickItem *>("regionTargetValidateBand");
                        QVERIFY(validateBand&&validateBand->isVisible());
                        for (const char *name : {"regionTargetValidate", "regionTargetConfirm",
                                                 "regionTargetSave", "regionTargetLoad",
                                                 "regionFeaturePanel", "regionFeatureStart",
                                                 "regionFeatureParting", "regionFeatureBurr",
                                                 "regionFeatureMinX"}) {
                            auto *button = window->findChild<QQuickItem *>(QString::fromLatin1(name));
                            QVERIFY2(button && button->isVisible(), name);
                        }
                        QVERIFY(planning.setTargetLineWidth(planning.selectedTargetId(),4.0));
                        QTRY_COMPARE_WITH_TIMEOUT(targetLineWidth->property("text").toString(),QStringLiteral("4.00"),5000);
                        QVERIFY(validateBand->isEnabled());
                        // 新字段不得比已有的全宽名称输入框更宽，避免新增横向溢出。
                        auto *nameField = window->findChild<QQuickItem *>("regionTargetName");
                        QVERIFY(nameField);
                        QVERIFY(targetLineWidth->width() <= nameField->width() + 1);
                        planning.clearTargets();
                        camera.setPointCloudPointSize(2);
                    }
                    // 注入只返回二维图片的模拟相机，验证相机图片不会启用旋转。
                    auto photoProbe = std::make_shared<CameraProbe>();
                    photoProbe->image.width = photoProbe->image.height = 8;
                    photoProbe->image.channels = 1; photoProbe->image.format = "mono8";
                    photoProbe->image.data.assign(64, 128);
                    CameraController photoCamera([photoProbe](const QString &vendor) {
                        return std::unique_ptr<ICameraBackend>(new ProbeBackend(photoProbe, vendor));
                    }, {"rvc"});
                    photoCamera.connectCamera(); QTRY_VERIFY(photoCamera.isConnected());
                    photoCamera.triggerCapture(); QTRY_VERIFY(!photoCamera.busy());
                    QVERIFY(!photoCamera.isPointCloudView());
                    const QString photoFrame = photoCamera.frameSource();
                    QVERIFY(!photoFrame.isEmpty());
                    ctx->setContextProperty("CameraController", &photoCamera);
                    QTRY_VERIFY(!mouseArea->property("enabled").toBool());
                    const QPoint photoStart = mouseArea->mapToScene(QPointF(mouseArea->width() * 0.5, mouseArea->height() * 0.5)).toPoint();
                    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, photoStart, 10);
                    QTest::mouseMove(window, photoStart + QPoint(20, 0), 10);
                    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, photoStart + QPoint(20, 0), 10);
                    QCOMPARE(photoCamera.frameSource(), photoFrame);
                    QWheelEvent photoWheel(photoStart, window->mapToGlobal(photoStart), QPoint(0, 0), QPoint(0, 120),
                                           Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                    QGuiApplication::sendEvent(window, &photoWheel);
                    QCOMPARE(photoCamera.frameSource(), photoFrame);
                    QCOMPARE(photoCamera.pointCloudPreviewStatistics().value("zoom").toDouble(), 1.0);
                    ctx->setContextProperty("CameraController", &camera);
                    QTRY_VERIFY(mouseArea->property("enabled").toBool());
                    auto *previewImage = window->findChild<QQuickItem *>(page == 2 ? "scanPointCloudPreview" : "regionCloudPreview");
                    QVERIFY(previewImage);
                    // 源 URL 与解码状态都恢复，才能检查或截图；旧二维图可能仍是 Ready。
                    QTRY_COMPARE(previewImage->property("source").toUrl(), QUrl(camera.frameSource()));
                    QTRY_COMPARE(previewImage->property("status").toInt(), 1); // QtQuick Image.Ready
                    QTest::qWait(50);
                }
                if (page == 2 || page == 3) {
                    // 区域页右栏分“概览/处理”两个标签，算子编辑位于“处理”标签内。
                    QObject *regionPage = nullptr;
                    if (page == 3) {
                        regionPage = window->findChild<QObject *>("regionPlanningPage");
                        QVERIFY(regionPage);
                        regionPage->setProperty("rightTab", 1);
                        QTest::qWait(100);
                    }
                    const QString name = page == 2 ? "scanProcessingPanel" : "regionProcessingPanel";
                    auto *processing = window->findChild<QQuickItem *>(name);
                    QVERIFY(processing && processing->isVisible());
                    QVERIFY(processing->width() > 0 && processing->height() > 0);
                    for (const QString &toggleName : {QString("pointCloudAutoToggle"), QString("pointCloudRegionToggle"), QString("pointCloudRoiToggle")}) {
                        auto *toggle = processing->findChild<QQuickItem *>(toggleName);
                        if (!toggle || !toggle->isVisible()) continue;
                        auto *label = toggle->property("contentItem").value<QQuickItem *>();
                        QVERIFY(label);
                        QVERIFY2(!label->property("truncated").toBool(), qPrintable(toggleName));
                    }
                    const QPointF origin = processing->mapToScene(QPointF());
                    QVERIFY(origin.x() >= 0);
                    QVERIFY(origin.x() + processing->width() <= size.width() + 1);
                    if (page == 2) QVERIFY(origin.y() + processing->height() <= alarmBar->mapToScene(QPointF()).y() + 1);
                    for (auto *flow : processing->childItems()) {
                        if (!flow->isVisible()) continue;
                        QVERIFY(flow->width() <= processing->width() + 1);
                        for (auto *control : flow->childItems()) {
                            if (!control->isVisible() || control->width() <= 0 || control->height() <= 0) continue;
                            QVERIFY(control->x() >= 0);
                            QVERIFY(control->x() + control->width() <= processing->width() + 1);
                        }
                    }
                }
                if (page == 3) {
                    auto *regionPage=window->findChild<QObject *>("regionPlanningPage");
                    regionPage->setProperty("rightTab",0);
                    auto *stageRepeater=window->findChild<QObject *>("regionStageRepeater");
                    QVERIFY(stageRepeater);
                    QCOMPARE(stageRepeater->property("count").toInt(),kInspectionStageCount);
                    for(int index=0;index<kInspectionStageCount;++index){
                        QQuickItem *stepItem=nullptr;
                        QVERIFY(QMetaObject::invokeMethod(stageRepeater,"itemAt",Qt::DirectConnection,
                            Q_RETURN_ARG(QQuickItem *,stepItem),Q_ARG(int,index)));
                        QVERIFY(stepItem&&stepItem->isVisible());
                        QCOMPARE(stepItem->objectName(),QString("regionStage%1").arg(index));
                        auto *content=stepItem->property("contentItem").value<QQuickItem *>();QVERIFY(content);
                        for(auto *label:content->childItems())QVERIFY(!label->property("truncated").toBool());
                    }
                    for(int stage=0;stage<kInspectionStageCount;++stage){
                        regionPage->setProperty("selectedStage",stage);QTest::qWait(30);
                        if(stage==0){
                            auto *fields=window->findChild<QObject *>("regionStageParamRepeater");QVERIFY(fields);
                            QQuickItem *voxelField=nullptr;
                            QVERIFY(QMetaObject::invokeMethod(fields,"itemAt",Qt::DirectConnection,
                                Q_RETURN_ARG(QQuickItem *,voxelField),Q_ARG(int,1)));
                            QVERIFY(voxelField);
                            auto *input=voxelField->findChild<QQuickItem *>("inspectionField_voxelMm");QVERIFY(input);
                            auto *scroll=window->findChild<QQuickItem *>("regionParameterScroll");QVERIFY(scroll);
                            const auto fieldTop=input->mapToScene(QPointF()),scrollTop=scroll->mapToScene(QPointF());
                            QVERIFY(fieldTop.y()>=scrollTop.y()-1);
                            QVERIFY(fieldTop.y()+input->height()<=scrollTop.y()+scroll->height()+1);
                        }
                        auto *button=window->findChild<QQuickItem *>("regionStartStage");
                        auto *quality=window->findChild<QQuickItem *>("regionQualityCard");
                        auto *confirm=window->findChild<QQuickItem *>("regionConfirmPlanning");
                        QVERIFY(button&&quality&&confirm);
                        for(auto *item:{button,quality,confirm}){
                            const auto origin=item->mapToScene(QPointF());
                            QVERIFY(origin.x()>=0&&origin.y()>=0);
                            QVERIFY(origin.x()+item->width()<=size.width()+1);
                            QVERIFY(origin.y()+item->height()<=alarmBar->mapToScene(QPointF()).y()+1);
                        }
                    }
                    regionPage->setProperty("parametersOpen",false);QTest::qWait(30);
                    QVERIFY(!window->findChild<QQuickItem *>("regionParameterCard")->isVisible());
                    regionPage->setProperty("parametersOpen",true);regionPage->setProperty("selectedStage",0);
                    regionPage->setProperty("rightTab",1);QTest::qWait(30);
                }
                if (page == 4) {
                    for (int tab = 0; tab < 5; ++tab) {
                        simTabs->setProperty("currentIndex", tab);
                        QTest::qWait(50);
                    }
                    simTabs->setProperty("currentIndex", 0);
                }
                if (page == 7) {
                    for (int tab = 0; tab < 6; ++tab) {
                        settingsTabs->setProperty("currentIndex", tab);
                        QTest::qWait(50);
                    }
                    settingsTabs->setProperty("currentIndex", 0);
                }
                if (page == 3 && !shots.isEmpty()) {
                    // 额外保存“处理”标签，便于核对算子编辑布局。
                    QVERIFY(window->screen()->grabWindow(window->winId()).save(shots + QString("/%1-page3-pipeline.png").arg(size.width())));
                    auto *regionPage = window->findChild<QObject *>("regionPlanningPage");
                    regionPage->setProperty("rightTab", 0);
                    QTest::qWait(100);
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
