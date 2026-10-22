#ifndef RSI_SIMULATOR_H
#define RSI_SIMULATOR_H

/**
 * @file rsi_simulator.h
 * @brief loopback 模拟 KRC：按周期发送 Rob 报文、接收 Sen 响应、确认停止。
 *
 * 仅用于离线联调与故障注入测试，不连接真实控制器。
 */

#include <QHostAddress>
#include <QObject>
#include <QTimer>
#include <QUdpSocket>

#include "sanding_ui/rsi_protocol.h"

namespace sanding_ui
{

class RsiSimulator : public QObject
{
    Q_OBJECT

public:
    explicit RsiSimulator(QObject *parent = nullptr);

    /** @brief 绑定本地端口并向目标发送周期报文 */
    bool start(const QString &targetAddress, quint16 targetPort, int cycleMs, QString &error);
    void stop();
    bool isRunning() const { return m_timer.isActive(); }

    void setActualPosition(const JointVector &position) { m_actual = position; }
    JointVector actualPosition() const { return m_actual; }
    quint16 localPort() const { return m_socket.localPort(); }
    quint64 sentCount() const { return m_sent; }
    quint64 responseCount() const { return m_responses; }
    bool stopRequested() const { return m_stopRequested; }
    bool stopConfirmed() const { return m_stopConfirmed; }

    /** @brief 是否在收到停止请求后自动确认（用于离线验证停止确认路径） */
    void setAutoConfirmStop(bool enabled) { m_autoConfirmStop = enabled; }
    /** @brief 模拟机器人主动报告停止确认 */
    void confirmStop();

signals:
    void cycleSent(quint64 ipoc);
    void responseReceived(quint64 ipoc, JointVector corrections, bool stopRequest);
    void stopConfirmedChanged();

private slots:
    void tick();
    void onReadyRead();

private:
    QUdpSocket m_socket;
    QTimer m_timer;
    QHostAddress m_target;
    quint16 m_targetPort = 0;
    quint64 m_ipoc = 0;
    JointVector m_actual{};
    bool m_stopRequested = false;
    bool m_stopConfirmed = false;
    bool m_autoConfirmStop = true;
    int m_stopRequestCycle = 0;
    quint64 m_sent = 0;
    quint64 m_responses = 0;
    quint64 m_lost = 0;
};

} // namespace sanding_ui

#endif // RSI_SIMULATOR_H
