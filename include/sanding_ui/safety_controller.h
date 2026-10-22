#ifndef SAFETY_CONTROLLER_H
#define SAFETY_CONTROLLER_H

/**
 * @file safety_controller.h
 * @brief 安全控制器 — 安全门/急停监控、报警管理
 */
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>


namespace sanding_ui {

/**
 * @brief 安全控制器类
 *
 * 监控系统安全状态和报警管理，包括：
 * - 安全门状态检测
 * - 急停回路状态检测
 * - 示教模式检测
 * - 报警分级（信息/提示/警告/严重/紧急）
 * - 报警确认和复位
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
    Q_PROPERTY(QStringList activeAlarms READ activeAlarms      NOTIFY activeAlarmsChanged)
    Q_PROPERTY(bool realMotionAllowed READ realMotionAllowed NOTIFY realPermitChanged)
    Q_PROPERTY(bool hasFreshRealInputs READ hasFreshRealInputs NOTIFY realInputsChanged)
    Q_PROPERTY(QString permitSource READ permitSource NOTIFY realPermitChanged)
    Q_PROPERTY(int permitRemainingMs READ permitRemainingMs NOTIFY realPermitChanged)

public:
    explicit SafetyController(QObject *parent = nullptr);
    bool demoMode() const { return m_demoMode; }
    bool executionAllowed() const;
    // 仅由 C++ 启动装配选择演示模式；真实执行在本版本始终禁止。
    void setDemoMode(bool enabled);
    // 输入来自调用方明确选择的数据源；非有限力值和无效上限视为不安全。
    void updateInputs(bool doorClosed, bool estopReleased, bool teachMode,
                      bool communicationOk, double force, double maxForce);
    void raiseAlarm(const QString &code);

    // ── 真实运动许可（仅 C++ 侧授予，界面调用不能构造）────────────
    /** @brief 更新真实状态通道输入；sourceFresh=false 视为无有效真实输入 */
    void updateRealInputs(bool doorClosed, bool estopReleased, bool teachMode,
                          bool communicationOk, double force, double maxForce,
                          bool sourceFresh);
    /** @brief 是否存在新鲜有效的真实安全输入 */
    bool hasFreshRealInputs() const;
    /** @brief 授予绑定设备档案与会话的真实运动许可；输入不满足时拒绝 */
    bool grantRealMotionPermit(const QString &source, quint64 sessionId,
                               const QString &profileHash, int ttlMs);
    /** @brief 撤销真实运动许可；演示状态不能重建许可 */
    void revokeRealMotionPermit(const QString &reason);
    /** @brief 真实运动是否被许可（许可有效且真实输入安全） */
    bool realMotionAllowed() const;
    QString permitSource() const { return m_permitSource; }
    int permitRemainingMs() const;
    bool realInputsUnsafe(QString &reason) const;


/** @brief 查询安全门状态 */
    bool isSafetyDoorClosed() const;
/** @brief 查询急停状态 */
    bool isEstopReleased() const;
/** @brief 查询示教模式 */
    bool isTeachModeActive() const;
/** @brief 获取安全等级 */
    QString safetyLevel() const;
/** @brief 获取活动报警列表 */
    QStringList activeAlarms() const;

public slots:
/** @brief 确认报警 */
    void acknowledgeAlarm(const QString &alarmCode);
/** @brief 复位所有报警 */
    void resetAlarms();

signals:
    void interlockChanged();
    void safetyDoorClosedChanged();
    void estopReleasedChanged();
    void teachModeActiveChanged();
    void safetyLevelChanged();
    void activeAlarmsChanged();
    void newAlarm(const QString &level, const QString &code,
                  const QString &title, const QString &detail,
                  const QString &suggestion);
    void realPermitChanged();
    void realInputsChanged();
    void realPermitRejected(const QString &code, const QString &message);

private:
    bool        m_safetyDoorClosed = false;
    bool        m_estopReleased    = false;
    bool        m_teachModeActive  = false;
    QString     m_safetyLevel      = "UNKNOWN";
    QStringList m_activeAlarms;
    bool m_demoMode = false;
    bool m_communicationOk = false;
    bool m_forceWithinLimit = false;
    void refreshState();

    // 真实状态通道输入（与演示输入完全隔离）
    bool m_realDoorClosed = false;
    bool m_realEstopReleased = false;
    bool m_realTeachModeActive = false;
    bool m_realCommunicationOk = false;
    bool m_realForceWithinLimit = false;
    bool m_realInputsFresh = false;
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
