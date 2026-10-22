#ifndef RSI_SESSION_H
#define RSI_SESSION_H

/**
 * @file rsi_session.h
 * @brief 独立 RSI UDP 会话：绑定、来源校验、IPOC 周期配对、超时故障与指标。
 *
 * 会话运行在自己的事件线程中；周期发送由调用方按有效 RSI 周期驱动，
 * 不使用 QML Timer。任何重复、回退、超时或来源异常都会锁定故障并撤销许可。
 */

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QUdpSocket>

#include "sanding_ui/rsi_protocol.h"

namespace sanding_ui
{

class RsiSession : public QObject
{
    Q_OBJECT

public:
    enum class State
    {
        Idle,
        Listening,
        Synchronized,
        Fault
    };

    struct Metrics
    {
        quint64 received = 0;
        quint64 dropped = 0;
        quint64 duplicate = 0;
        quint64 outOfOrder = 0;
        quint64 timeouts = 0;
        quint64 parseErrors = 0;
    };

    explicit RsiSession(QObject *parent = nullptr);

    void configure(const RsiConfig &config);
    const RsiConfig &config() const;

    State state() const { return m_state; }
    QString stateName() const;
    bool isSynchronized() const { return m_state == State::Synchronized; }

    /** @brief 绑定本地 UDP 端口；仅成功绑定不代表机器人已连接 */
    bool bind(QString &error);
    void close();

    quint64 lastIpoc() const { return m_lastIpoc; }
    RsiFrame lastFrame() const { return m_lastFrame; }
    Metrics metrics() const { return m_metrics; }
    /** @brief 本地绑定端口（bind 成功后有值） */
    quint16 localPort() const { return m_socket.localPort(); }

public slots:
    /** @brief 在有效周期内回复轴修正；配对当前 IPOC */
    void sendResponse(const JointVector &corrections, bool stopRequest = false,
                      const QString &status = QString());

signals:
    void stateChanged();
    void cycleReceived(quint64 ipoc);
    void feedbackReceived(const RsiFrame &frame);
    void faultRaised(const QString &code, const QString &message);
    void metricsChanged();

private slots:
    void onReadyRead();
    void onWatchdog();

private:
    void setState(State state);
    void raiseFault(const QString &code, const QString &message);
    bool sourceAllowed(const QHostAddress &address, quint16 port) const;

    RsiProtocol m_protocol;
    QUdpSocket m_socket;
    QTimer m_watchdog;
    QElapsedTimer m_clock;
    State m_state = State::Idle;
    quint64 m_lastIpoc = 0;
    bool m_haveIpoc = false;
    RsiFrame m_lastFrame;
    Metrics m_metrics;
    qint64 m_lastReceiveMs = 0;
};

} // namespace sanding_ui

#endif // RSI_SESSION_H
