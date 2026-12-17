#ifndef RSI_TRAJECTORY_CONTROLLER_H
#define RSI_TRAJECTORY_CONTROLLER_H

/**
 * @file rsi_trajectory_controller.h
 * @brief HMI 侧 RSI 连续轨迹协调器：轨迹导入/校验、运行进程 IPC、许可与状态显示。
 *
 * 与演示执行（ExecutionController::finishDemoExecution）严格隔离：真实轨迹完成
 * 仅由运行进程按机器人终点/停止确认报告。默认模式为 demo，真实运动默认关闭。
 */

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include "sanding_ui/joint_trajectory.h"
#include "sanding_ui/rsi_protocol.h"
#include "sanding_ui/rsi_runtime_client.h"

namespace sanding_ui
{

class MachineController;
class SafetyController;

class RsiTrajectoryController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool available READ available NOTIFY configChanged)
    Q_PROPERTY(QString mode READ mode NOTIFY modeChanged)
    Q_PROPERTY(bool simulatorEnabled READ simulatorEnabled NOTIFY simulatorEnabledChanged)
    Q_PROPERTY(QString profileName READ profileName NOTIFY configChanged)
    Q_PROPERTY(bool profileEnabled READ profileEnabled NOTIFY configChanged)
    Q_PROPERTY(QString runtimeState READ runtimeState NOTIFY statusChanged)
    Q_PROPERTY(QString sessionState READ sessionState NOTIFY statusChanged)
    Q_PROPERTY(QString trajectoryName READ trajectoryName NOTIFY trajectoryChanged)
    Q_PROPERTY(bool trajectoryLoaded READ trajectoryLoaded NOTIFY trajectoryChanged)
    Q_PROPERTY(bool prepared READ prepared NOTIFY statusChanged)
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    Q_PROPERTY(double progressPercent READ progressPercent NOTIFY statusChanged)
    Q_PROPERTY(bool stopConfirmed READ stopConfirmed NOTIFY statusChanged)
    Q_PROPERTY(bool permitActive READ permitActive NOTIFY statusChanged)
    Q_PROPERTY(bool stepPending READ stepPending NOTIFY statusChanged)
    Q_PROPERTY(QString validationMessage READ validationMessage NOTIFY trajectoryChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY statusChanged)

public:
    RsiTrajectoryController(MachineController *machine, SafetyController *safety,
                            QObject *parent = nullptr);
    ~RsiTrajectoryController() override;

    bool available() const { return m_available; }
    QString mode() const { return m_mode; }
    bool simulatorEnabled() const { return m_simulator; }
    QString profileName() const { return m_config.profileName; }
    bool profileEnabled() const { return m_config.enabled; }
    QString runtimeState() const { return m_runtimeState; }
    QString sessionState() const { return m_sessionState; }
    QString trajectoryName() const { return m_trajectoryName; }
    bool trajectoryLoaded() const { return m_trajectoryLoaded; }
    bool prepared() const { return m_prepared; }
    bool running() const { return m_runtimeState == QStringLiteral("RUNNING")
                               || m_runtimeState == QStringLiteral("PENDING_STOP"); }
    double progressPercent() const { return m_progressPercent; }
    bool stopConfirmed() const { return m_stopConfirmed; }
    bool permitActive() const;
    bool stepPending() const { return m_stepPending; }
    QString validationMessage() const { return m_validationMessage; }
    QString errorMessage() const { return m_errorMessage; }

    /** @brief 从指定 device.yaml 读取 RSI 配置（离线测试可用） */
    bool loadConfiguration(const QString &path, QString &error);
    /** @brief 设置许可来源标识（不得为 demo） */
    void setPermitSource(const QString &source) { m_permitSource = source; }

public slots:
    Q_INVOKABLE void setSimulatorEnabled(bool enabled);
    Q_INVOKABLE void setMode(const QString &mode);
    Q_INVOKABLE void loadTrajectory(const QString &fileUrl);
    Q_INVOKABLE void prepareTrajectory();
    Q_INVOKABLE void startTrajectory();
    Q_INVOKABLE void pauseTrajectory();
    Q_INVOKABLE void stopTrajectory();
    Q_INVOKABLE void resetFault();
    /** @brief 页面离开/窗口失焦：撤销许可、请求运行进程停止并等待机器人确认（未确认不显示已停止） */
    Q_INVOKABLE void notifyControlContextLost(const QString &reason);
    /** @brief 单轴有界步进（A1–A6，direction=+1/-1）：一次点击一个操作，不连发/不排队 */
    Q_INVOKABLE bool stepJoint(int axisIndex, int direction);

signals:
    void configChanged();
    void modeChanged();
    void simulatorEnabledChanged();
    void statusChanged();
    void trajectoryChanged();
    void commandRejected(const QString &code, const QString &message);
    void trajectoryCompleted(const QVariantMap &result);
    void rsiError(const QString &code, const QString &message);

private slots:
    void onClientConnected();
    void onClientDisconnected();
    void onResponse(const QString &command, const QString &status,
                    const QString &code, const QJsonObject &data);
    void onEvent(const QString &event, const QJsonObject &data);
    void onClientError(const QString &code, const QString &message);
    void onSafetyPermitChanged();
    void onPermitRenewTick();

private:
    void startRuntime();
    void stopRuntime();
    bool sendCommand(const QString &command, const QJsonObject &args = QJsonObject());
    void applyStatus(const QJsonObject &data);
    void setError(const QString &code, const QString &message);
    void reject(const QString &code, const QString &message);
    QString runtimeExecutable() const;
    int permitTtlMs() const;
    int stepPermitTtlMs() const;
    void clearStepState();
    bool startStepTrajectory(const JointTrajectory &trajectory);
    void releaseMotionOwnership(const QString &reason);

    MachineController *m_machine = nullptr;
    SafetyController *m_safety = nullptr;
    QPointer<RsiRuntimeClient> m_client;
    RsiConfig m_config;
    MotionLimits m_limits;
    TrajectoryConfig m_trajConfig;
    JointTrajectory m_trajectory;
    QString m_configPath;
    QString m_serverName;
    QString m_mode = QStringLiteral("demo");
    QString m_runtimeState = QStringLiteral("IDLE");
    QString m_sessionState = QStringLiteral("IDLE");
    QString m_trajectoryName;
    QString m_validationMessage;
    QString m_errorMessage;
    QString m_permitSource = QStringLiteral("rsi_operator");
    bool m_available = false;
    bool m_simulator = false;
    bool m_trajectoryLoaded = false;
    bool m_prepared = false;
    bool m_stopConfirmed = false;
    double m_progressPercent = 0.0;
    bool m_runtimeStarted = false;
    bool m_motionAuthorized = false;
    bool m_stepPending = false;
    int m_stepAxis = -1;
    int m_stepDirection = 0;
    QString m_stepPhase; // LOADING / PREPARING / STARTING / RUNNING
    QString m_stepName;
    int m_stepPermitTtlMs = 0;
    QTimer m_permitRenewTimer;
};

} // namespace sanding_ui

#endif // RSI_TRAJECTORY_CONTROLLER_H
