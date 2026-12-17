#ifndef MACHINE_CONTROLLER_H
#define MACHINE_CONTROLLER_H

/**
 * @file machine_controller.h
 * @brief 机械臂控制器 — KUKA通信、状态管理、使能控制
 */
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <QHash>
#include <QMap>
#include <memory>

#include "sanding_ui/eki_protocol.h"
#include "sanding_ui/joint_trajectory.h"

namespace sanding_ui {

class EkiSession;
class SafetyController;

/**
 * @brief 机械臂控制器类
 *
 * 管理与 KUKA KR210-R2700-2 + KR C5 的通信和状态监控，包括：
 * - EKI/RSI 以太网通信连接的建立与断开
 * - 机器人使能/禁用控制
 * - UDP 心跳包维护
 * - 报警复位
 */
class MachineController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString robotState     READ robotState    NOTIFY robotStateChanged)
    Q_PROPERTY(QString connectionState READ connectionState NOTIFY connectionStateChanged)
    Q_PROPERTY(QString ipAddress      READ ipAddress     WRITE setIpAddress NOTIFY ipAddressChanged)
    Q_PROPERTY(int     port           READ port          WRITE setPort      NOTIFY portChanged)
    Q_PROPERTY(QString protocol       READ protocol      NOTIFY protocolChanged)
    Q_PROPERTY(bool    connected      READ isConnected   NOTIFY connectedChanged)
    Q_PROPERTY(QVariantMap flangePose READ flangePose    NOTIFY flangePoseChanged)
    Q_PROPERTY(QVariantMap toolFrame  READ toolFrame     NOTIFY toolFrameChanged)
    Q_PROPERTY(QVariantMap toolLoad   READ toolLoad      NOTIFY toolLoadChanged)
    Q_PROPERTY(QVariantMap jointFeedback READ jointFeedback NOTIFY jointFeedbackChanged)
    Q_PROPERTY(bool    feedbackValid  READ feedbackValid NOTIFY jointFeedbackChanged)
    Q_PROPERTY(qint64  feedbackAgeMs  READ feedbackAgeMs NOTIFY jointFeedbackChanged)
    Q_PROPERTY(QString feedbackSource READ feedbackSource NOTIFY jointFeedbackChanged)
    Q_PROPERTY(QString ekiState      READ ekiState       NOTIFY ekiStateChanged)
    Q_PROPERTY(bool    ekiConnected  READ isEkiConnected NOTIFY ekiStateChanged)
    Q_PROPERTY(QString ekiError      READ ekiError       NOTIFY ekiStateChanged)
    Q_PROPERTY(QVariantMap ekiCapabilities READ ekiCapabilities NOTIFY ekiCapabilitiesChanged)
    Q_PROPERTY(QString ekiOperationState READ ekiOperationState NOTIFY ekiOperationChanged)
    Q_PROPERTY(bool ekiMotionBusy READ ekiMotionBusy NOTIFY ekiOperationChanged)
    Q_PROPERTY(QString toolTransactionState READ toolTransactionState NOTIFY toolTransactionChanged)
    Q_PROPERTY(bool toolStateUnknown READ toolStateUnknown NOTIFY toolTransactionChanged)
    Q_PROPERTY(QString toolVersion READ toolVersion NOTIFY toolTransactionChanged)

public:
    explicit MachineController(QObject *parent = nullptr);
    ~MachineController() override;

/** @brief 获取机器人状态 */
    QString robotState() const;
/** @brief 获取连接状态 */
    QString connectionState() const;
/** @brief 获取控制器IP地址 */
    QString ipAddress() const;
/** @brief 获取通信端口 */
    int port() const;
/** @brief 获取通信协议："eki" / "rsi" */
    QString protocol() const;
/** @brief 查询是否已连接 */
    bool isConnected() const;
/** @brief 当前法兰位姿 x/y/z/a/b/c，valid=false 表示暂无有效反馈 */
    QVariantMap flangePose() const;
    QString flangeSource() const { return m_flangeSource; }
    quint64 flangeSessionId() const { return m_flangeSessionId; }
    qint64 flangeAgeMs() const;
    bool flangeFresh(qint64 maxAgeMs) const;
/** @brief 已应用的工具坐标系 $TOOL */
    QVariantMap toolFrame() const;
/** @brief 已应用的工具负载 $LOAD（质量 kg + 质心 mm） */
    QVariantMap toolLoad() const;
    /** @brief 最近一次真实六轴反馈（含 IPOC/来源/有效状态） */
    QVariantMap jointFeedback() const;
    /** @brief 反馈是否新鲜有效 */
    bool feedbackValid() const;
    /** @brief 反馈年龄（毫秒；无反馈返回 -1） */
    qint64 feedbackAgeMs() const;
    /** @brief 反馈来源标识 */
    QString feedbackSource() const;
    /** @brief EKI 会话状态：DISCONNECTED/CONNECTING/WAITING_PEER/SYNCHRONIZED/STALE/FAULT */
    QString ekiState() const { return m_ekiState; }
    bool isEkiConnected() const { return m_ekiState == QStringLiteral("SYNCHRONIZED"); }
    QString ekiError() const { return m_ekiError; }
    QVariantMap ekiCapabilities() const { return m_ekiCapabilities; }
    QString ekiOperationState() const { return m_ekiOperationState; }
    bool ekiMotionBusy() const;
    /** @brief 当前 EKI 能力矩阵是否声明该能力（step/enable/disable/reset/tool） */
    Q_INVOKABLE bool ekiSupports(const QString &capability) const;
    /** @brief EKI 单轴有界步进：一次点击一个操作，需真实许可/所有权/能力，不排队 */
    Q_INVOKABLE bool requestEkiStep(int axisIndex, int direction);
    /** @brief EKI 停止请求：停止优先，不排队且不经过运动所有权拒绝 */
    Q_INVOKABLE bool requestEkiStop();
    QString toolTransactionState() const { return m_toolTxState; }
    bool toolStateUnknown() const { return m_toolTxState == QStringLiteral("UNKNOWN"); }
    QString toolVersion() const { return m_toolVersion; }
    /** @brief 提交 EKI 工具/负载事务：机器人确认且读回一致后才生效，部分失败=状态未知 */
    Q_INVOKABLE bool requestToolTransaction(double x, double y, double z, double a, double b,
                                            double c, double massKg, double cogX, double cogY,
                                            double cogZ);
    /** @brief 显式以当前有效周期读回恢复工具状态（解除未知锁定），不默认沿用旧工具 */
    Q_INVOKABLE bool acknowledgeToolReadback();

/** @brief 设置控制器IP地址 */
    void setIpAddress(const QString &ip);
/** @brief 设置通信端口 */
    void setPort(int port);
    /** @brief 从 device.yaml 的 robot 段加载连接参数（空路径按统一顺序查找） */
    void loadConfiguration(const QString &path = QString());
    /** @brief 关联安全联锁：EKI 运动/工具写入须真实许可与唯一运动所有权（未关联时保持旧测试路径） */
    void setSafetyController(SafetyController *safety);

public slots:
/** @brief 建立与KUKA控制器的以太网连接，启动心跳 */
    void connectToRobot();
/** @brief 断开连接，停止心跳 */
    void disconnectRobot();
/** @brief 使能机器人驱动 */
    void enableRobot();
/** @brief 禁用机器人驱动 */
    void disableRobot();
/** @brief 复位机器人报警 */
    void resetAlarm();
    /** @brief 发送 EKI 命令（能力/所有权校验由更高层负责） */
    bool sendEkiCommand(const EkiCommand &command, QString &error);
/** @brief 更新当前法兰位姿（由 EKI/RSI 反馈线程调用） */
    void updateFlangePose(double x, double y, double z, double a, double b, double c,
                          const QString &source = QStringLiteral("external"), quint64 sessionId = 0);
/** @brief 清除法兰位姿反馈，标记为无效 */
    void clearFlangePose();
    /** @brief 更新真实六轴关节反馈；source 标识来源，valid=false 表示无效 */
    void updateJointFeedback(const JointVector &position, quint64 ipoc,
                             const QString &source, bool valid);
    /** @brief 会话断开/超时/配置变化时使旧反馈失效 */
    void invalidateJointFeedback(const QString &reason);
    /** @brief 更新 RSI 会话连接状态（LISTENING/WAITING_ROBOT/SYNCHRONIZED/FAULT/DISCONNECTED） */
    void setRsiSessionState(const QString &state);
/** @brief 应用工具坐标系 $TOOL（骨架：保存并发射信号，真实系统经 EKI 下发） */
    void applyToolFrame(double x, double y, double z, double a, double b, double c);
/** @brief 应用工具负载 $LOAD（质量 kg + 质心 x/y/z mm；真实系统经 EKI 下发） */
    void applyToolLoad(double massKg, double cogX, double cogY, double cogZ);

signals:
    void robotStateChanged();
    void connectionStateChanged();
    void ipAddressChanged();
    void portChanged();
    void protocolChanged();
    void connectedChanged();
    void flangePoseChanged();
    void toolFrameChanged();
    void toolFrameApplied();
    void toolLoadChanged();
    void toolLoadApplied();
    void jointFeedbackChanged();
    void ekiStateChanged();
    void ekiCapabilitiesChanged();
    void ekiOperationChanged();
    void toolTransactionChanged();
    void robotError(const QString &code, const QString &message);

private:
    QString m_robotState     = "DISABLED";
    QString m_connectionState = "DISCONNECTED";
    QString m_ipAddress;                  ///< 空表示未配置，禁止建立连接
    int     m_port           = 0;
    QString m_protocol       = "eki";
    int     m_heartbeatMs    = 100;
    QString m_configPath;
    bool    m_connected      = false;
    QVariantMap m_flangePose{{"valid", false}};
    QString m_flangeSource;
    quint64 m_flangeSessionId = 0;
    qint64 m_flangeReceivedAtMs = -1;
    QElapsedTimer m_clock;
    QVariantMap m_toolFrame;
    QVariantMap m_toolLoad;
    QVariantMap m_jointFeedback{{"valid", false}};
    bool    m_feedbackValid  = false;
    QString m_feedbackSource;
    qint64  m_feedbackReceivedAtMs = -1;
    QTimer  m_heartbeatTimer;

    // ── EKI 后端 ────────────────────────────────
    void setupEkiConnections();
    void requestEkiSafetyStop(const QString &reason);
    void finishToolTransaction(const QString &state);
    bool readbackMatchesTransaction() const;
    void markToolUnknown(const QString &reason);
    void updateEkiState(const QString &state);
    QString nextEkiOperationId();
    EkiConfig m_ekiConfig;
    std::unique_ptr<EkiSession> m_eki;
    QString m_ekiState = QStringLiteral("DISCONNECTED");
    QString m_ekiError;
    QVariantMap m_ekiCapabilities;
    QString m_ekiOperationState;
    QHash<QString, QString> m_ekiPendingOps; ///< 操作 ID -> ENABLE/DISABLE/RESET/STEP/SET_TOOL
    SafetyController *m_safety = nullptr;
    bool m_ekiSafetyStopPending = false;
    double m_manualStepDeg = 1.0;
    int m_manualStepDurationMs = 500;
    double m_manualStepMaxVelocityDegS = 5.0;
    double m_manualStepMaxAccelerationDegS2 = 10.0;
    EkiToolState m_ekiToolReadback;
    QString m_toolTxState = QStringLiteral("IDLE");
    QString m_toolTxId;
    EkiToolState m_toolTxRequest;
    QString m_toolVersion;
    quint64 m_ekiOperationSeq = 0;
};

} // namespace sanding_ui

#endif // MACHINE_CONTROLLER_H
