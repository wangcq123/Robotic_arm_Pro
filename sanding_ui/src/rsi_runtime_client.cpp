/**
 * @file rsi_runtime_client.cpp
 * @brief RSI 运行进程 IPC 客户端实现。
 */
#include "sanding_ui/rsi_runtime_client.h"

#include <QFileInfo>
#include <QTimer>

namespace sanding_ui
{
    namespace
    {
        constexpr int kMaxConnectAttempts = 25;
        constexpr int kConnectRetryMs = 200;
    }

    RsiRuntimeClient::RsiRuntimeClient(QObject *parent) : QObject(parent)
    {
        connect(&m_socket, &QLocalSocket::connected, this, &RsiRuntimeClient::onConnected);
        connect(&m_socket, &QLocalSocket::disconnected, this, &RsiRuntimeClient::onDisconnected);
        connect(&m_socket, &QLocalSocket::readyRead, this, &RsiRuntimeClient::onReadyRead);
        connect(&m_socket, &QLocalSocket::errorOccurred, this, &RsiRuntimeClient::onSocketError);
    }

    bool RsiRuntimeClient::startServer(const QString &serverName, const QString &executablePath,
                                       const QStringList &arguments, QString &error)
    {
        if (serverName.trimmed().isEmpty() || !QFileInfo::exists(executablePath))
        {
            error = QStringLiteral("运行进程名称或可执行文件非法");
            return false;
        }
        stopServer();
        m_serverName = serverName;
        m_ownsProcess = true;
        m_stopRequested = false;
        m_connectAttempts = 0;
        m_process.setProgram(executablePath);
        m_process.setArguments(arguments);
        m_process.start();
        if (!m_process.waitForStarted(3000))
        {
            error = QStringLiteral("无法启动 RSI 运行进程");
            return false;
        }
        m_socket.abort();
        attemptConnect();
        error.clear();
        return true;
    }

    bool RsiRuntimeClient::connectToServer(const QString &serverName, QString &error)
    {
        if (serverName.trimmed().isEmpty())
        {
            error = QStringLiteral("运行进程名称非法");
            return false;
        }
        m_serverName = serverName;
        m_ownsProcess = false;
        m_stopRequested = false;
        m_connectAttempts = 0;
        attemptConnect();
        error.clear();
        return true;
    }

    void RsiRuntimeClient::attemptConnect()
    {
        if (m_serverName.isEmpty() || m_stopRequested)
            return;
        if (m_socket.state() == QLocalSocket::ConnectedState)
            return;
        m_socket.abort();
        m_socket.connectToServer(m_serverName);
    }

    void RsiRuntimeClient::disconnectFromServer()
    {
        m_socket.abort();
    }

    void RsiRuntimeClient::stopServer()
    {
        m_stopRequested = true;
        m_socket.abort();
        if (m_ownsProcess && m_process.state() != QProcess::NotRunning)
        {
            m_process.terminate();
            if (!m_process.waitForFinished(3000))
                m_process.kill();
        }
        m_ownsProcess = false;
    }

    bool RsiRuntimeClient::serverRunning() const
    {
        return m_ownsProcess && m_process.state() != QProcess::NotRunning;
    }

    void RsiRuntimeClient::onConnected()
    {
        m_connectAttempts = 0;
        emit connected();
    }

    void RsiRuntimeClient::onDisconnected()
    {
        if (m_stopRequested)
            return;
        m_framer.clear();
        emit disconnected();
    }

    void RsiRuntimeClient::onSocketError(QLocalSocket::LocalSocketError)
    {
        if (m_stopRequested || m_socket.state() == QLocalSocket::ConnectedState)
            return;
        if (++m_connectAttempts <= kMaxConnectAttempts)
        {
            QTimer::singleShot(kConnectRetryMs, this, &RsiRuntimeClient::attemptConnect);
            return;
        }
        setError(QStringLiteral("RSI_IPC_CONNECT"), QStringLiteral("无法连接 RSI 运行进程"));
    }

    void RsiRuntimeClient::setError(const QString &code, const QString &message)
    {
        emit clientError(code, message);
    }

    void RsiRuntimeClient::onReadyRead()
    {
        m_framer.append(m_socket.readAll());
        for (;;)
        {
            QJsonObject object;
            QString error;
            if (!m_framer.next(object, error))
            {
                if (!error.isEmpty())
                    setError(QStringLiteral("RSI_IPC_FRAME"), error);
                return;
            }
            const QString type = object.value(QStringLiteral("type")).toString();
            if (type == QStringLiteral("event"))
            {
                emit eventReceived(object.value(QStringLiteral("event")).toString(),
                                   object.value(QStringLiteral("data")).toObject());
            }
            else
            {
                emit responseReceived(object.value(QStringLiteral("command")).toString(),
                                      object.value(QStringLiteral("status")).toString(),
                                      object.value(QStringLiteral("code")).toString(),
                                      object.value(QStringLiteral("data")).toObject());
            }
        }
    }

    bool RsiRuntimeClient::sendCommand(const QString &command, const QJsonObject &args,
                                       QString &error)
    {
        if (!isConnected())
        {
            error = QStringLiteral("RSI 运行进程未连接");
            return false;
        }
        const QByteArray frame = rsiipc::encode(rsiipc::request(command, args));
        if (m_socket.write(frame) != frame.size())
        {
            error = QStringLiteral("IPC 写入失败");
            return false;
        }
        m_socket.flush();
        error.clear();
        return true;
    }

} // namespace sanding_ui
