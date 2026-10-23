/**
 * @file eki_session.cpp
 * @brief EKI TCP 会话实现：工作线程、长度前缀帧、反馈超时与操作确认。
 */
#include "sanding_ui/eki_session.h"

#include <QAbstractSocket>
#include <QDateTime>
#include <QDebug>
#include <QHash>
#include <QRandomGenerator>
#include <QSet>
#include <QTcpSocket>
#include <QTimer>

namespace sanding_ui
{

class EkiSession::Worker : public QObject
{
    Q_OBJECT

public slots:
    void start(const sanding_ui::EkiConfig &config, quint64 sessionId);
    void stop();
    void shutdown() { stop(); }
    void resetFault();
    void sendCommand(const sanding_ui::EkiCommand &command);

signals:
    void stateChanged(const QString &state);
    void synchronizedChanged(bool synchronized);
    void feedbackReceived(const sanding_ui::EkiFeedback &feedback);
    void operationUpdated(const QString &id, const QString &state,
                          const QString &code, const QString &message);
    void commandRejected(const QString &id, const QString &code, const QString &message);
    void errorRaised(const QString &code, const QString &message);

private slots:
    void onConnected();
    void onReadyRead();
    void onDisconnected();
    void onSocketError(QAbstractSocket::SocketError error);
    void onFeedbackTimeout();
    void onCommandTimeout();

private:
    void ensureInitialized();
    void setState(const QString &state);
    void processPayload(const QByteArray &payload);
    void handleOperation(const EkiFeedback &feedback);
    void fail(const QString &code, const QString &message);
    void reject(const QString &id, const QString &code, const QString &message);
    void clearPending(const QString &state, const QString &code, const QString &message);

    QTcpSocket *m_socket = nullptr;
    QTimer *m_connectTimer = nullptr;
    QTimer *m_feedbackTimer = nullptr;
    QTimer *m_commandTimer = nullptr;
    EkiConfig m_config;
    EkiProtocol m_protocol;
    EkiFramer m_framer;
    QString m_state = QStringLiteral("DISCONNECTED");
    quint64 m_sessionId = 0;
    quint64 m_lastSeq = 0;
    bool m_haveSeq = false;
    bool m_faultLocked = false;
    QSet<QString> m_usedIds;
    QHash<QString, QString> m_pending; // 操作 ID -> 操作类型
};

void EkiSession::Worker::ensureInitialized()
{
    if (m_socket)
        return;
    // 所有 QObject 子对象必须在工作线程内创建，避免跨线程定时器/套接字。
    m_socket = new QTcpSocket(this);
    connect(m_socket, &QTcpSocket::connected, this, &Worker::onConnected);
    connect(m_socket, &QTcpSocket::readyRead, this, &Worker::onReadyRead);
    connect(m_socket, &QTcpSocket::disconnected, this, &Worker::onDisconnected);
    connect(m_socket, &QAbstractSocket::errorOccurred, this, &Worker::onSocketError);

    m_connectTimer = new QTimer(this);
    m_connectTimer->setSingleShot(true);
    connect(m_connectTimer, &QTimer::timeout, this, [this] {
        if (m_socket)
            m_socket->abort();
        fail(QStringLiteral("EKI_CONNECT_TIMEOUT"), QStringLiteral("EKI 连接超时"));
    });

    m_feedbackTimer = new QTimer(this);
    m_feedbackTimer->setSingleShot(true);
    connect(m_feedbackTimer, &QTimer::timeout, this, &Worker::onFeedbackTimeout);

    m_commandTimer = new QTimer(this);
    m_commandTimer->setSingleShot(true);
    connect(m_commandTimer, &QTimer::timeout, this, &Worker::onCommandTimeout);
}

void EkiSession::Worker::start(const EkiConfig &config, quint64 sessionId)
{
    ensureInitialized();
    m_config = config;
    m_protocol = EkiProtocol(config);
    m_framer = EkiFramer(config.maxMessageBytes);
    m_sessionId = sessionId;
    m_lastSeq = 0;
    m_haveSeq = false;
    m_faultLocked = false;
    m_usedIds.clear();
    m_pending.clear();
    m_connectTimer->stop();
    m_feedbackTimer->stop();
    m_commandTimer->stop();
    m_socket->abort();

    setState(QStringLiteral("CONNECTING"));
    m_socket->connectToHost(config.host, config.port);
    m_connectTimer->start(config.connectTimeoutMs);
}

void EkiSession::Worker::stop()
{
    ensureInitialized();
    m_connectTimer->stop();
    m_feedbackTimer->stop();
    m_commandTimer->stop();
    clearPending(QStringLiteral("UNKNOWN"), QStringLiteral("EKI_STOPPED"),
                 QStringLiteral("连接已关闭，操作状态未知"));
    if (m_socket->state() != QAbstractSocket::UnconnectedState)
        m_socket->abort();
    m_faultLocked = false;
    setState(QStringLiteral("DISCONNECTED"));
}

void EkiSession::Worker::resetFault()
{
    ensureInitialized();
    if (m_socket->state() != QAbstractSocket::ConnectedState)
    {
        reject(QString(), QStringLiteral("EKI_NOT_CONNECTED"),
               QStringLiteral("EKI 未连接，无法复位故障"));
        return;
    }
    m_faultLocked = false;
    m_haveSeq = false;
    m_lastSeq = 0;
    m_usedIds.clear();
    m_pending.clear();
    setState(QStringLiteral("WAITING_PEER"));
    m_feedbackTimer->start(m_config.feedbackTimeoutMs);
}

void EkiSession::Worker::sendCommand(const EkiCommand &command)
{
    ensureInitialized();
    if (m_faultLocked)
    {
        reject(command.id, QStringLiteral("EKI_FAULT"),
               QStringLiteral("EKI 已锁定故障，需显式复位"));
        return;
    }
    if (m_state != QStringLiteral("SYNCHRONIZED"))
    {
        reject(command.id, QStringLiteral("EKI_NOT_SYNCHRONIZED"),
               QStringLiteral("EKI 尚未同步，禁止发送运动或状态命令"));
        return;
    }
    if (command.sessionId != m_sessionId)
    {
        reject(command.id, QStringLiteral("EKI_SESSION"),
               QStringLiteral("命令会话与当前会话不一致"));
        return;
    }
    if (!m_config.protocolVersion.isEmpty()
        && command.version != m_config.protocolVersion)
    {
        reject(command.id, QStringLiteral("EKI_VERSION"),
               QStringLiteral("命令协议版本与档案不一致"));
        return;
    }
    if (!EkiProtocol::isSupportedOperation(command.op))
    {
        reject(command.id, QStringLiteral("EKI_OPERATION"),
               QStringLiteral("不支持的命令类型"));
        return;
    }
    if (command.id.isEmpty() || m_usedIds.contains(command.id))
    {
        reject(command.id, QStringLiteral("EKI_DUPLICATE"),
               QStringLiteral("操作 ID 重复，禁止重放"));
        return;
    }
    if (!m_pending.isEmpty())
    {
        if (command.op != QStringLiteral("STOP"))
        {
            reject(command.id, QStringLiteral("EKI_BUSY"),
                   QStringLiteral("已有操作等待确认，禁止排队"));
            return;
        }
        // 停止请求优先；旧操作不再等待，状态标记为未知。
        clearPending(QStringLiteral("UNKNOWN"), QStringLiteral("EKI_SUPERSEDED"),
                     QStringLiteral("停止请求优先，旧操作状态未知"));
    }

    m_usedIds.insert(command.id);
    const QByteArray payload = m_protocol.buildCommand(command);
    const QByteArray frame = EkiFramer::frame(payload);
    if (m_socket->write(frame) != frame.size())
    {
        fail(QStringLiteral("EKI_SEND"), QStringLiteral("EKI 命令写入失败"));
        return;
    }
    m_pending.insert(command.id, command.op);
    m_commandTimer->start(command.deadlineMs);
    emit operationUpdated(command.id, QStringLiteral("REQUESTED"), QString(), QString());
}

void EkiSession::Worker::onConnected()
{
    m_connectTimer->stop();
    setState(QStringLiteral("WAITING_PEER"));
    m_feedbackTimer->start(m_config.feedbackTimeoutMs);
}

void EkiSession::Worker::onReadyRead()
{
    m_framer.append(m_socket->readAll());
    while (true)
    {
        QByteArray payload;
        QString frameError;
        if (!m_framer.next(payload, frameError))
        {
            if (!frameError.isEmpty())
                fail(QStringLiteral("EKI_FRAME"), frameError);
            return;
        }
        processPayload(payload);
        if (m_faultLocked)
            return;
    }
}

void EkiSession::Worker::processPayload(const QByteArray &payload)
{
    if (m_faultLocked)
        return;

    EkiFeedback feedback;
    const EkiParseResult result = m_protocol.parseState(payload, feedback);
    if (!result.valid)
    {
        emit errorRaised(result.code, result.message);
        return;
    }
    if (feedback.sessionId != m_sessionId)
    {
        emit errorRaised(QStringLiteral("EKI_SESSION"),
                         QStringLiteral("反馈会话与当前会话不一致，已忽略"));
        return;
    }
    if (!m_config.protocolVersion.isEmpty()
        && feedback.version != m_config.protocolVersion)
    {
        emit errorRaised(QStringLiteral("EKI_VERSION"),
                         QStringLiteral("反馈协议版本与档案不一致，已忽略"));
        return;
    }
    if (m_haveSeq && feedback.seq <= m_lastSeq)
    {
        emit errorRaised(QStringLiteral("EKI_STALE_SEQ"),
                         QStringLiteral("旧或重复反馈序号，已忽略"));
        return;
    }

    m_haveSeq = true;
    m_lastSeq = feedback.seq;
    m_feedbackTimer->start(m_config.feedbackTimeoutMs);
    if (m_state != QStringLiteral("SYNCHRONIZED"))
        setState(QStringLiteral("SYNCHRONIZED"));
    emit feedbackReceived(feedback);
    handleOperation(feedback);
}

void EkiSession::Worker::handleOperation(const EkiFeedback &feedback)
{
    if (feedback.operationId.isEmpty())
        return;
    if (!m_pending.contains(feedback.operationId))
    {
        emit errorRaised(QStringLiteral("EKI_UNKNOWN_OPERATION"),
                         QStringLiteral("收到非当前操作的状态，已忽略"));
        return;
    }

    emit operationUpdated(feedback.operationId, feedback.operationState,
                          feedback.operationCode, feedback.operationMessage);
    if (feedback.operationState == QStringLiteral("REJECTED"))
        emit commandRejected(feedback.operationId, feedback.operationCode,
                             feedback.operationMessage);

    const bool terminal = feedback.operationState == QStringLiteral("COMPLETED")
        || feedback.operationState == QStringLiteral("STOPPED")
        || feedback.operationState == QStringLiteral("REJECTED")
        || feedback.operationState == QStringLiteral("FAULT");
    if (terminal)
    {
        m_pending.remove(feedback.operationId);
        if (m_pending.isEmpty())
            m_commandTimer->stop();
    }
}

void EkiSession::Worker::onFeedbackTimeout()
{
    if (m_state == QStringLiteral("SYNCHRONIZED")
        || m_state == QStringLiteral("WAITING_PEER"))
    {
        setState(QStringLiteral("STALE"));
        emit errorRaised(QStringLiteral("EKI_FEEDBACK_TIMEOUT"),
                         QStringLiteral("超过期限未收到有效反馈，连接已失效"));
        clearPending(QStringLiteral("UNKNOWN"), QStringLiteral("EKI_FEEDBACK_TIMEOUT"),
                     QStringLiteral("反馈中断，操作状态未知"));
    }
}

void EkiSession::Worker::onCommandTimeout()
{
    if (m_pending.isEmpty())
        return;
    fail(QStringLiteral("EKI_COMMAND_TIMEOUT"),
         QStringLiteral("机器人未在期限内确认，禁止自动重发"));
}

void EkiSession::Worker::onDisconnected()
{
    m_connectTimer->stop();
    m_feedbackTimer->stop();
    m_commandTimer->stop();
    clearPending(QStringLiteral("UNKNOWN"), QStringLiteral("EKI_DISCONNECTED"),
                 QStringLiteral("连接断开，操作状态未知"));
    if (m_faultLocked)
        setState(QStringLiteral("FAULT"));
    else
        setState(QStringLiteral("DISCONNECTED"));
}

void EkiSession::Worker::onSocketError(QAbstractSocket::SocketError error)
{
    Q_UNUSED(error);
    if (m_state == QStringLiteral("DISCONNECTED"))
        return;
    fail(QStringLiteral("EKI_SOCKET"), m_socket->errorString());
}

void EkiSession::Worker::setState(const QString &state)
{
    if (m_state == state)
        return;
    const bool wasSynchronized = m_state == QStringLiteral("SYNCHRONIZED");
    m_state = state;
    emit stateChanged(state);
    const bool synchronized = state == QStringLiteral("SYNCHRONIZED");
    if (wasSynchronized != synchronized)
        emit synchronizedChanged(synchronized);
}

void EkiSession::Worker::fail(const QString &code, const QString &message)
{
    m_faultLocked = true;
    m_connectTimer->stop();
    m_feedbackTimer->stop();
    m_commandTimer->stop();
    setState(QStringLiteral("FAULT"));
    clearPending(QStringLiteral("UNKNOWN"), code, message);
    emit errorRaised(code, message);
}

void EkiSession::Worker::reject(const QString &id, const QString &code,
                                const QString &message)
{
    emit commandRejected(id, code, message);
}

void EkiSession::Worker::clearPending(const QString &state, const QString &code,
                                      const QString &message)
{
    const QStringList ids = m_pending.keys();
    m_pending.clear();
    m_commandTimer->stop();
    for (const QString &id : ids)
        emit operationUpdated(id, state, code, message);
}

EkiSession::EkiSession(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<sanding_ui::EkiFeedback>("sanding_ui::EkiFeedback");
    qRegisterMetaType<sanding_ui::EkiCommand>("sanding_ui::EkiCommand");
    qRegisterMetaType<sanding_ui::EkiConfig>("sanding_ui::EkiConfig");

    m_worker = new Worker;
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &Worker::stateChanged, this, &EkiSession::onWorkerState);
    connect(m_worker, &Worker::synchronizedChanged, this, &EkiSession::synchronizedChanged);
    connect(m_worker, &Worker::feedbackReceived, this, &EkiSession::feedbackReceived);
    connect(m_worker, &Worker::operationUpdated, this, &EkiSession::operationUpdated);
    connect(m_worker, &Worker::commandRejected, this, &EkiSession::commandRejected);
    connect(m_worker, &Worker::errorRaised, this, &EkiSession::errorRaised);
    m_thread.setObjectName(QStringLiteral("EkiSession"));
    m_thread.start();
}

EkiSession::~EkiSession()
{
    if (!m_thread.isRunning())
        return;
    QMetaObject::invokeMethod(m_worker, "shutdown", Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait(3000);
}

void EkiSession::configure(const EkiConfig &config)
{
    m_config = config;
}

bool EkiSession::start(QString &error)
{
    error.clear();
    if (m_config.host.trimmed().isEmpty() || m_config.port == 0)
    {
        error = QStringLiteral("EKI 地址或端口未配置");
        return false;
    }
    if (!EkiConfig::validate(m_config, false, error))
        return false;

    m_sessionId = m_config.sessionId != 0 ? m_config.sessionId
                                         : QRandomGenerator::global()->generate64();
    if (m_sessionId == 0)
        m_sessionId = 1;
    QMetaObject::invokeMethod(m_worker, "start", Qt::QueuedConnection,
                              Q_ARG(sanding_ui::EkiConfig, m_config),
                              Q_ARG(quint64, m_sessionId));
    return true;
}

void EkiSession::stop()
{
    QMetaObject::invokeMethod(m_worker, "stop", Qt::QueuedConnection);
}

void EkiSession::resetFault()
{
    QMetaObject::invokeMethod(m_worker, "resetFault", Qt::QueuedConnection);
}

bool EkiSession::sendCommand(const EkiCommand &command, QString &error)
{
    error.clear();
    if (!isSynchronized())
    {
        error = QStringLiteral("EKI 尚未同步");
        return false;
    }

    EkiCommand checked = command;
    checked.sessionId = m_sessionId;
    if (checked.version.trimmed().isEmpty())
        checked.version = m_config.protocolVersion;
    if (checked.version != m_config.protocolVersion)
    {
        error = QStringLiteral("命令协议版本与档案不一致");
        return false;
    }

    const EkiProtocol protocol(m_config);
    EkiCommand parsed;
    const EkiParseResult result =
        protocol.parseCommand(protocol.buildCommand(checked), parsed);
    if (!result.valid)
    {
        error = result.message;
        return false;
    }
    QMetaObject::invokeMethod(m_worker, "sendCommand", Qt::QueuedConnection,
                              Q_ARG(sanding_ui::EkiCommand, parsed));
    return true;
}

void EkiSession::onWorkerState(const QString &state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged(state);
}

} // namespace sanding_ui

#include "eki_session.moc"
