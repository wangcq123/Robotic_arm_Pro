/**
 * @file main.cpp
 * @brief 入口 — 创建控制器、注册QML上下文、加载界面
 */
#include <QGuiApplication>
#include <QSurfaceFormat>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QDir>
#include <QCoreApplication>
#include <QFont>
#include <QQuickWindow>
#include <QtMath>
#include "sanding_ui/machine_controller.h"
#include "sanding_ui/camera_controller.h"
#include "sanding_ui/perception_controller.h"
#include "sanding_ui/planning_controller.h"
#include "sanding_ui/force_controller.h"
#include "sanding_ui/execution_controller.h"
#include "sanding_ui/safety_controller.h"
#include "sanding_ui/recipe_manager.h"
#include "sanding_ui/task_manager.h"
#include "sanding_ui/logger.h"
#include "sanding_ui/theme_provider.h"
#include "sanding_ui/ui_metrics_provider.h"
#include "sanding_ui/step_geometry.h"
#include "sanding_ui/workflow_controller.h"
#include "sanding_ui/calibration_controller.h"
#include "sanding_ui/rsi_trajectory_controller.h"
#include "sanding_ui/offline_controller.h"

using namespace sanding_ui;

/**
 * @brief 应用程序入口
 *
 * 创建所有控制器实例和 QML 引擎，注册上下文属性后加载主界面。
 * @return 0 正常退出, -1 QML 加载失败
 */
int main(int argc, char *argv[])
{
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
    QGuiApplication app(argc, argv);
    app.setApplicationName("sanding_ui");
    app.setApplicationVersion("1.0.0");
    app.setOrganizationName("SandingTeam");

    qmlRegisterType<StepGeometry>("SandingUi.Geometry", 1, 0, "StepGeometry");

    auto *machineCtrl    = new MachineController(&app);
    auto *cameraCtrl     = new CameraController(&app);
    auto *perceptionCtrl = new PerceptionController(&app);
    auto *planningCtrl   = new PlanningController(&app);
    auto *forceCtrl      = new ForceController(&app);
    auto *executionCtrl  = new ExecutionController(&app);
    auto *safetyCtrl     = new SafetyController(&app);
    safetyCtrl->setDemoMode(true); // 明确选择离线演示输入；真实执行始终禁止。
    auto *recipeMgr      = new RecipeManager(&app);
    auto *taskMgr        = new TaskManager(&app);
    auto *logger         = new Logger(&app);
    auto *theme          = new ThemeProvider(&app);
    auto *uiMetrics      = new UiMetricsProvider(&app);
    // 应用级默认字体：QML Text 未显式指定 family 时统一使用配置字体。
    app.setFont(QFont(uiMetrics->fontFamily()));
    // 点云预览点大小属于渲染参数，由 ui.yaml 统一读取后注入相机控制器。
    cameraCtrl->setPointCloudPointSize(qRound(uiMetrics->pointCloudPointSize()));
    auto *calibrationCtrl = new CalibrationController(machineCtrl, &app);

    // 双协议唯一运动/工具所有权与真实运动许可：EKI 运动/工具写入同样经 SafetyController。
    machineCtrl->setSafetyController(safetyCtrl);
    // RSI 连续轨迹协调器：默认为 demo，真实运动默认关闭（无真实输入/许可）。
    auto *rsiCtrl = new RsiTrajectoryController(machineCtrl, safetyCtrl, &app);
    auto *offlineCtrl = new OfflineController(planningCtrl, &app);

    perceptionCtrl->setRecipeManager(recipeMgr);
    // 标定应用/失效与相机品牌变化撤销离线坐标确认；不产生真实运动许可。
    QObject::connect(calibrationCtrl, &CalibrationController::stateChanged, perceptionCtrl, &PerceptionController::invalidateCalibration);
    QObject::connect(calibrationCtrl, &CalibrationController::stateChanged, planningCtrl, [planningCtrl] {
        planningCtrl->invalidateToolPoses(QStringLiteral("标定/设备状态变化，需重新生成工具位姿"));
    });
    QObject::connect(cameraCtrl, &CameraController::vendorChanged, perceptionCtrl, &PerceptionController::invalidateCalibration);
    auto *workflow = new WorkflowController(cameraCtrl, perceptionCtrl, planningCtrl,
                                             executionCtrl, safetyCtrl, taskMgr, &app);

    QQmlApplicationEngine engine;
    engine.addImportPath("qrc:/qml");
    engine.addImportPath("qrc:/qml/pages");
    engine.addImportPath("qrc:/qml/components");
    engine.addImportPath("qrc:/qml/dialogs");

    engine.rootContext()->setContextProperty("MachineController",    machineCtrl);
    engine.rootContext()->setContextProperty("CameraController",     cameraCtrl);
    engine.rootContext()->setContextProperty("PerceptionController", perceptionCtrl);
    engine.rootContext()->setContextProperty("PlanningController",   planningCtrl);
    engine.rootContext()->setContextProperty("ForceController",      forceCtrl);
    engine.rootContext()->setContextProperty("ExecutionController",  executionCtrl);
    engine.rootContext()->setContextProperty("SafetyController",     safetyCtrl);
    engine.rootContext()->setContextProperty("RecipeManager",        recipeMgr);
    engine.rootContext()->setContextProperty("TaskManager",          taskMgr);
    engine.rootContext()->setContextProperty("WorkflowController", workflow);
    engine.rootContext()->setContextProperty("CalibrationController", calibrationCtrl);
    engine.rootContext()->setContextProperty("RsiTrajectoryController", rsiCtrl);
    engine.rootContext()->setContextProperty("OfflineController", offlineCtrl);
    engine.rootContext()->setContextProperty("Logger",               logger);
    engine.rootContext()->setContextProperty("Theme",                theme);
    engine.rootContext()->setContextProperty("UiMetrics",            uiMetrics);
    engine.rootContext()->setContextProperty("AppHomeDir",           QDir::homePath());
    engine.rootContext()->setContextProperty("AppDataDir",           QCoreApplication::applicationDirPath() + QStringLiteral("/data"));

    engine.load(QUrl(QStringLiteral("qrc:/qml/App.qml")));

    if (engine.rootObjects().isEmpty())
        return -1;

    // Qt3D 视口隐藏或切换页面时保留 OpenGL 上下文和场景图，避免
    // Qt 5.12 在资源清理阶段出现 "Failed to make context current"。
    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
        window->setPersistentOpenGLContext(true);
        window->setPersistentSceneGraph(true);
    }

    return app.exec();
}
