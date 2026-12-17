/**
 * @file rsi_simulator.cpp
 * @brief loopback 模拟 KRC 实现。
 */
#include "sanding_ui/rsi_simulator.h"

#include <QNetworkDatagram>

namespace sanding_ui
{
    RsiSimulator::RsiSimulator(QObject *parent) : QObject(parent)
    {
        connect(&m_timer, &QTimer::timeout, this, &RsiSimulator::tick);
        connect(&m_socket, &QUdpSocket::readyRead, this, &RsiSimulator::onReadyRead);
    }

    bool RsiSimulator::start(const QString &targetAddress, quint16 targetPort, int cycleMs,
                             QString &error)
    {
        m_target = QHostAddress(targetAddress);
        m_targetPort = targetPort;
        if (m_target.isNull() || m_targetPort == 0)
        {
            error = QStringLiteral("模拟器目标地址/端口非法");
            return false;
        }
        // 每次启动/复位后必须清除上一次运行的停止请求与确认标记，
        // 否则重启后的停止确认不会再次触发（无法验证待停止状态）。
        m_stopRequested = false;
        m_stopConfirmed = false;
        m_stopRequestCycle = 0;
        if (!m_socket.bind(QHostAddress(QHostAddress::LocalHost), 0))
        {
            error = m_socket.errorString();
            return false;
        }
        m_timer.setInterval(qMax(1, cycleMs));
        m_timer.start();
        return true;
    }

    void RsiSimulator::stop()
    {
        m_timer.stop();
        m_socket.close();
    }

    void RsiSimulator::confirmStop()
    {
        if (m_stopConfirmed)
            return;
        m_stopConfirmed = true;
        emit stopConfirmedChanged();
    }

    void RsiSimulator::tick()
    {
        RsiProtocol protocol;
        const QByteArray payload = protocol.buildRequest(m_actual, ++m_ipoc);
        m_socket.writeDatagram(payload, m_target, m_targetPort);
        ++m_sent;
        emit cycleSent(m_ipoc);
        if (m_stopRequested && m_autoConfirmStop)
        {
            if (++m_stopRequestCycle >= 2)
                confirmStop();
        }
    }

    void RsiSimulator::onReadyRead()
    {
        while (m_socket.hasPendingDatagrams())
        {
            const QNetworkDatagram datagram = m_socket.receiveDatagram(64 * 1024);
            if (!datagram.isValid())
                break;
            RsiProtocol protocol;
            RsiResponseData data;
            if (!protocol.parseResponse(datagram.data(), data).valid)
            {
                ++m_lost;
                continue;
            }
            ++m_responses;
            if (data.stopRequest && !m_stopRequested)
            {
                m_stopRequested = true;
                m_stopRequestCycle = 0;
            }
            emit responseReceived(data.ipoc, data.corrections, data.stopRequest);
        }
    }

} // namespace sanding_ui
