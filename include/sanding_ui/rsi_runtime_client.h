#ifndef RSI_RUNTIME_CLIENT_H
#define RSI_RUNTIME_CLIENT_H

/**
 * @file rsi_runtime_client.h
 * @brief HMI 对独立 sanding_rsi_runtime 进程的有限容量本地 IPC 客户端。
 *
 * 本类只负责进程生命周期、连接与消息收发；周期采样在运行进程内完成，
 * 不经过 QML Timer 或 UI 线程。
 */

#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QProcess>
#include <QString>

#include "sanding_ui/rsi_ipc.h"

namespace sanding_ui
{

class RsiRuntimeClient : public QObject
{
    Q_OBJECT

public:
    explicit RsiRuntimeClient(QObject *parent = nullptr);

    /** @brief 启动运行进程并连接其本地服务端口 */
    bool startServer(const QString &serverName, const QString &executablePath,
                     const QStringList &arguments, QString &error);
    /** @brief 连接已在运行的进程（离线测试可用） */
    bool connectToServer(const QString &serverName, QString &error);
    void disconnectFromServer();
    void stopServer();

    bool isConnected() const { return m_socket.state() == QLocalSocket::ConnectedState; }
    QString serverName() const { return m_serverName; }
    bool serverRunning() const;

    /** @brief 发送命令；调用方通过 responseReceived 按命令名接收结果 */
    bool sendCommand(const QString &command, const QJsonObject &args, QString &error);

signals:
    void connected();
    void disconnected();
    void responseReceived(const QString &command, const QString &status,
                          const QString &code, const QJsonObject &data);
    void eventReceived(const QString &event, const QJsonObject &data);
    void clientError(const QString &code, const QString &message);

private slots:
    void onConnected();
    void onDisconnected();
    void onReadyRead();
    void onSocketError(QLocalSocket::LocalSocketError error);
    void attemptConnect();

private:
    void setError(const QString &code, const QString &message);

    QProcess m_process;
    QLocalSocket m_socket;
    rsiipc::Framer m_framer;
    QString m_serverName;
    int m_connectAttempts = 0;
    bool m_ownsProcess = false;
    bool m_stopRequested = false;
};

} // namespace sanding_ui

#endif // RSI_RUNTIME_CLIENT_H
