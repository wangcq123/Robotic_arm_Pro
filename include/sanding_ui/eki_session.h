#ifndef EKI_SESSION_H
#define EKI_SESSION_H

/**
 * @file eki_session.h
 * @brief EKI TCP 会话：后台线程连接、帧解析、反馈时效与操作确认。
 *
 * 网络对象只存在于固定工作线程；主线程通过队列信号接收状态与反馈。
 * 会话同步代表收到有效应用反馈，不代表机器人就绪或允许运动。
 */

#include <QObject>
#include <QString>
#include <QThread>

#include "sanding_ui/eki_protocol.h"

namespace sanding_ui
{

class EkiSession : public QObject
{
    Q_OBJECT

public:
    explicit EkiSession(QObject *parent = nullptr);
    ~EkiSession() override;

    /** @brief 设置档案；启动前调用 */
    void configure(const EkiConfig &config);
    EkiConfig config() const { return m_config; }

    /** @brief 启动连接；仅校验地址/超时，真正同步由反馈决定 */
    bool start(QString &error);
    void stop();
    void resetFault();

    /** @brief 发送命令；未同步、重复 ID、繁忙或校验失败时拒绝 */
    bool sendCommand(const EkiCommand &command, QString &error);

    QString stateName() const { return m_state; }
    bool isSynchronized() const { return m_state == QStringLiteral("SYNCHRONIZED"); }
    quint64 sessionId() const { return m_sessionId; }

signals:
    void stateChanged(const QString &state);
    void synchronizedChanged(bool synchronized);
    void feedbackReceived(const sanding_ui::EkiFeedback &feedback);
    void operationUpdated(const QString &id, const QString &state,
                          const QString &code, const QString &message);
    void commandRejected(const QString &id, const QString &code, const QString &message);
    void errorRaised(const QString &code, const QString &message);

private slots:
    void onWorkerState(const QString &state);

private:
    class Worker;

    Worker *m_worker = nullptr;
    QThread m_thread;
    EkiConfig m_config;
    QString m_state = QStringLiteral("DISCONNECTED");
    quint64 m_sessionId = 0;
};

} // namespace sanding_ui

#endif // EKI_SESSION_H
