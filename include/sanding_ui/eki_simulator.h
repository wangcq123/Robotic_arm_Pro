#ifndef EKI_SIMULATOR_H
#define EKI_SIMULATOR_H

/**
 * @file eki_simulator.h
 * @brief loopback EKI 机器人模拟器，用于离线验证握手、反馈、接受/运行/完成与去重。
 *
 * 仅用于测试与离线联调，不代表真实 KUKA 行为；不参与生产默认配置。
 */

#include <QHash>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include "sanding_ui/eki_protocol.h"

namespace sanding_ui
{

class EkiSimulator : public QObject
{
    Q_OBJECT

public:
    explicit EkiSimulator(QObject *parent = nullptr);

    bool listen(quint16 port, QString &error);
    void close();
    quint16 port() const;

    void setSessionId(quint64 sessionId);
    void setFeedbackIntervalMs(int ms);
    /** @brief 收到命令后经过多少个反馈周期进入 COMPLETED/STOPPED */
    void setCompleteAfterTicks(int ticks);
    void setRejectCommands(bool reject, const QString &code = QString(),
                           const QString &message = QString());
    void pauseFeedback(bool paused);
    void setJoints(const JointVector &joints);
    void setFlange(const EkiFlange &flange);
    void setCapabilities(const QMap<QString, bool> &capabilities);
    /** @brief 工具事务模拟：完成后是否自动把 SET_TOOL 参数写入读回 */
    void setToolAutoApply(bool enabled) { m_toolAutoApply = enabled; }
    /** @brief 直接设置读回工具状态（用于读回不符/恢复测试） */
    void setToolReadback(const EkiToolState &state) { m_feedback.tool = state; }
    EkiToolState toolReadback() const { return m_feedback.tool; }

    /** @brief 直接注入原始字节，用于畸形/超大/错误会话测试 */
    void sendRaw(const QByteArray &bytes);
    /** @brief 注入一次指定操作状态（迟到/重复确认测试） */
    void sendOperationState(const QString &id, const QString &state,
                            const QString &code = QString(),
                            const QString &message = QString());

    int commandCount(const QString &id) const;
    int totalCommandCount() const;

signals:
    void clientConnected();
    void commandReceived(const QString &id, const QString &op);

private slots:
    void onNewConnection();
    void onReadyRead();
    void onDisconnected();
    void onFeedbackTick();

private:
    void sendState();
    void processCommand(const QByteArray &payload);

    QTcpServer m_server;
    QTcpSocket *m_client = nullptr;
    QTimer m_feedbackTimer;
    EkiConfig m_config;
    EkiProtocol m_protocol;
    EkiFramer m_framer{65536};
    EkiFeedback m_feedback;
    quint64 m_sessionId = 42;
    quint64 m_seq = 0;
    QString m_operationId;
    QString m_operationState;
    QString m_currentOp;
    QMap<QString, QString> m_toolParams;
    bool m_toolAutoApply = true;
    int m_toolRevision = 0;
    int m_operationTicks = 0;
    int m_completeAfterTicks = 2;
    bool m_rejectCommands = false;
    QString m_rejectCode;
    QString m_rejectMessage;
    QHash<QString, int> m_executionCounts;
    QSet<QString> m_seenIds;
    int m_totalCommands = 0;
};

} // namespace sanding_ui

#endif // EKI_SIMULATOR_H
