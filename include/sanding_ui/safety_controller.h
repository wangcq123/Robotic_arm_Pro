#ifndef SAFETY_CONTROLLER_H
#define SAFETY_CONTROLLER_H

/**
 * @file safety_controller.h
 * @brief 安全控制器 — 安全门/急停/示教/通信/力值联锁与分级报警。
 *
 * 安全状态由显式接口设置，安全控制器不假设具体硬件来源。
 * 演示通道供离线流程使用；真实通道单独维护并带有时效性检查。
 * 报警定义从 alarm.yaml 加载；未知报警按 SEVERE 处理。
 */
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVector>

namespace sanding_ui {

/**
 * @brief 安全控制器类
 *
 * 维护安全门、急停、示教模式、机械臂通信与力值状态，管理分级报警，
 * 并作为工作流与执行层唯一的安全门禁来源。
 */
class SafetyController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool demoMode READ demoMode NOTIFY interlockChanged)
    Q_PROPERTY(bool executionAllowed READ executionAllowed NOTIFY interlockChanged)
    Q_PROPERTY(bool    safetyDoorClosed READ isSafetyDoorClosed NOTIFY safetyDoorClosedChanged)
    Q_PROPERTY(bool    estopReleased    READ isEstopReleased   NOTIFY estopReleasedChanged)
    Q_PROPERTY(bool    teachModeActive  READ isTeachModeActive NOTIFY teachModeActiveChanged)
    Q_PROPERTY(QString safetyLevel      READ safetyLevel       NOTIFY safetyLevelChanged)
    Q_PROPERTY(QString safetyLevelLabel READ safetyLevelLabel  NOTIFY safetyLevelChanged)
    Q_PROPERTY(QString safetyBlockReason READ safetyBlockReason NOTIFY interlockChanged)
    Q_PROPERTY(QStringList activeAlarms READ activeAlarms      NOTIFY activeAlarmsChanged)
    Q_PROPERTY(QVariantList activeAlarmDetails READ activeAlarmDetails NOTIFY activeAlarmsChanged)
    Q_PROPERTY(bool alarmConfigLoaded READ alarmConfigLoaded NOTIFY alarmConfigChanged)
    Q_PROPERTY(QString alarmConfigError READ alarmConfigError NOTIFY alarmConfigChanged)
    Q_PROPERTY(bool realMotionAllowed READ realMotionAllowed NOTIFY realPermitChanged)
    Q_PROPERTY(bool hasFreshRealInputs READ hasFreshRealInputs NOTIFY realInputsChanged)
    Q_PROPERTY(QString permitSource READ permitSource NOTIFY realPermitChanged)
    Q_PROPERTY(int permitRemainingMs READ permitRemainingMs NOTIFY realPermitChanged)
    Q_PROPERTY(QString motionOwner READ motionOwner NOTIFY motionOwnershipChanged)
    Q_PROPERTY(QString motionOperation READ motionOperation NOTIFY motionOwnershipChanged)

public:
    explicit SafetyController(QObject *parent = nullptr);

    bool demoMode() const { return m_demoMode; }
    bool executionAllowed() const;
    // 仅由 C++ 启动装配选择演示模式；真实执行在本版本始终禁止。
    void setDemoMode(bool enabled);

    /** @brief 从 device.yaml 的 safety 段读取超时与报警代码，并加载 alarm.yaml */
    void loadConfiguration(const QString &path = QString());
    /** @brief 加载报警定义；path 为空时按统一顺序查找 alarm.yaml */
    void loadAlarmDefinitions(const QString &path = QString());
    bool alarmConfigLoaded() const { return m_alarmConfigLoaded; }
    QString alarmConfigError() const { return m_alarmConfigError; }

    /** @brief 安全未就绪原因；空字符串表示当前允许执行 */
    QString safetyBlockReason() const { return m_safetyBlockReason; }
    QString safetyLevelLabel() const;
    QVariantList activeAlarmDetails() const;

    // 演示/执行通道输入：来源由调用方负责（PLC 适配层、模拟或测试）。
    void updateInputs(bool doorClosed, bool estopReleased, bool teachMode,
                      bool communicationOk, double force, double maxForce);
    void setSafetyDoorClosed(bool closed);
    void setEstopReleased(bool released);
    void setTeachModeActive(bool active);
    void setCommunicationOk(bool ok);
    void setForceInput(double force, double maxForce);

    /** @brief 添加报警；未知代码按 SEVERE 处理，重复代码不重复加入 */
    void raiseAlarm(const QString &code);
    /** @brief 执行层主动急停：锁定急停输入并记录报警，需显式复位 */
    void reportEmergencyStop(const QString &source = QString());

    // ── 真实运动许可（仅 C++ 侧授予，界面调用不能构造）────────────
    /** @brief 更新真实状态通道输入；sourceFresh=false 视为无有效真实输入 */
    void updateRealInputs(bool doorClosed, bool estopReleased, bool teachMode,
                          bool communicationOk, double force, double maxForce,
                          bool sourceFresh);
    bool hasFreshRealInputs() const;
    int maxRealPermitTtlMs() const { return m_permitMaxTtlMs; }
    bool grantRealMotionPermit(const QString &source, quint64 sessionId,
                               const QString &profileHash, int ttlMs);
    /** @brief 续期短期操作许可：绑定来源/会话/档案不变且真实输入仍新鲜时有效。 */
    bool renewRealMotionPermit(const QString &source, quint64 sessionId,
                               const QString &profileHash, int ttlMs);
    void revokeRealMotionPermit(const QString &reason);
    // ── 双协议/任务/工具写入唯一操作所有权（停止请求不经过所有权拒绝）──
    bool acquireMotionOwnership(const QString &owner, const QString &operation);
    void releaseMotionOwnership(const QString &owner, const QString &reason = QString());
    bool motionOwnershipHeldBy(const QString &owner) const;
    QString motionOwner() const { return m_motionOwner; }
    QString motionOperation() const { return m_motionOperation; }
    bool realMotionAllowed() const;
    QString permitSource() const { return m_permitSource; }
    int permitRemainingMs() const;
    bool realInputsUnsafe(QString &reason) const;

    bool isSafetyDoorClosed() const { return m_safetyDoorClosed; }
    bool isEstopReleased() const { return m_estopReleased; }
    bool isTeachModeActive() const { return m_teachModeActive; }
    QString safetyLevel() const { return m_safetyLevel; }
    QStringList activeAlarms() const;

public slots:
    /** @brief 确认报警：仅标记已读，条件未清除前仍保持活动并阻断 */
    void acknowledgeAlarm(const QString &alarmCode);
    /** @brief 复位所有报警；安全输入未恢复时拒绝清除 */
    void resetAlarms();

signals:
    void interlockChanged();
    void safetyDoorClosedChanged();
    void estopReleasedChanged();
    void teachModeActiveChanged();
    void safetyLevelChanged();
    void activeAlarmsChanged();
    void alarmConfigChanged();
    void alarmAcknowledged(const QString &code);
    void newAlarm(const QString &level, const QString &code,
                  const QString &title, const QString &detail,
                  const QString &suggestion);
    void realPermitChanged();
    void realInputsChanged();
    void realPermitRejected(const QString &code, const QString &message);
    void motionOwnershipChanged();
    void motionOwnershipRejected(const QString &code, const QString &message);

private:
    struct AlarmDefinition
    {
        QString code;
        QString level;
        QString title;
        QString detail;
        QString suggestion;
    };

    struct ActiveAlarm
    {
        QString code;
        QString level;
        QString title;
        QString detail;
        QString suggestion;
        bool acknowledged = false;
    };

    void refreshState();
    void updateSafetyBlockReason();
    void appendAlarm(const QString &code);
    bool hasAnyAlarm() const;
    bool hasBlockingAlarm() const;
    QString highestAlarmLevel() const;
    static int levelRank(const QString &level);
    QString communicationAlarmCode() const;
    QString forceAlarmCode() const;
    QString estopAlarmCode() const;

    bool        m_safetyDoorClosed = false;
    bool        m_estopReleased    = false;
    bool        m_teachModeActive  = false;
    bool        m_communicationOk  = false;
    bool        m_forceWithinLimit = false;
    double      m_forceValue       = 0.0;
    double      m_maxForceValue    = 0.0;
    QString     m_safetyLevel      = "UNKNOWN";
    QString     m_safetyBlockReason;
    bool        m_demoMode = false;

    QHash<QString, AlarmDefinition> m_alarmDefinitions;
    QStringList m_alarmLevels;
    QVector<ActiveAlarm> m_activeAlarmList;
    bool m_alarmConfigLoaded = false;
    QString m_alarmConfigError;

    // 配置
    int m_inputTimeoutMs = 1000;
    int m_permitMaxTtlMs = 10000;
    QElapsedTimer m_clock; // 单调时钟：真实输入时效与许可期限不使用墙钟
    QString m_motionOwner;
    QString m_motionOperation;
    QString m_commAlarmCode = QStringLiteral("E-ROBOT-001");
    QString m_forceAlarmCode = QStringLiteral("E-FORCE-003");
    QString m_estopAlarmCode = QStringLiteral("E-ESTOP-001");
    QTimer m_monitorTimer;

    // 真实状态通道输入（与演示输入完全隔离）
    bool m_realDoorClosed = false;
    bool m_realEstopReleased = false;
    bool m_realTeachModeActive = false;
    bool m_realCommunicationOk = false;
    bool m_realForceWithinLimit = false;
    bool m_realInputsFresh = false;
    qint64 m_realInputsReceivedAtMs = -1;

    // 真实运动许可
    bool m_permitValid = false;
    QString m_permitSource;
    quint64 m_permitSessionId = 0;
    QString m_permitProfileHash;
    qint64 m_permitExpiresAtMs = 0;
    QTimer m_permitTimer;
    qint64 m_permitGrantedAtMs = 0;
    void clearPermit(const QString &code, const QString &message, bool notifyRejected);
};

} // namespace sanding_ui

#endif // SAFETY_CONTROLLER_H
