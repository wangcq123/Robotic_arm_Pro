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

    Q_PROPERTY(bool    safetyDoorClosed READ isSafetyDoorClosed NOTIFY safetyDoorClosedChanged)
    Q_PROPERTY(bool    estopReleased    READ isEstopReleased   NOTIFY estopReleasedChanged)
    Q_PROPERTY(bool    teachModeActive  READ isTeachModeActive NOTIFY teachModeActiveChanged)
    Q_PROPERTY(QString safetyLevel      READ safetyLevel       NOTIFY safetyLevelChanged)
    Q_PROPERTY(QStringList activeAlarms READ activeAlarms      NOTIFY activeAlarmsChanged)

public:
    explicit SafetyController(QObject *parent = nullptr);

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
    void safetyDoorClosedChanged();
    void estopReleasedChanged();
    void teachModeActiveChanged();
    void safetyLevelChanged();
    void activeAlarmsChanged();
    void newAlarm(const QString &level, const QString &code,
                  const QString &title, const QString &detail,
                  const QString &suggestion);

private:
    bool        m_safetyDoorClosed = true;
    bool        m_estopReleased    = true;
    bool        m_teachModeActive  = false;
    QString     m_safetyLevel      = "NORMAL";
    QStringList m_activeAlarms;
    QTimer      m_monitorTimer;
};

} // namespace sanding_ui

#endif // SAFETY_CONTROLLER_H
