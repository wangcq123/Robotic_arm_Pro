#ifndef EKI_PROTOCOL_H
#define EKI_PROTOCOL_H

/**
 * @file eki_protocol.h
 * @brief 项目 EKI 应用协议：有界 XML、长度前缀帧、命令/反馈契约。
 *
 * 本协议是项目自定义的上位机/机器人端业务契约，不是 KUKA 厂商标准字段。
 * 传输采用 TCP 流 + 4 字节大端长度前缀，必须处理拆包/粘包；XML 禁止 DTD/实体，
 * 并限制长度、深度、字段、数值有限性、会话、操作 ID 与版本。
 */

#include <QByteArray>
#include <QMap>
#include <QMetaType>
#include <QString>

#include "sanding_ui/joint_trajectory.h"

namespace sanding_ui
{

/** @brief EKI 设备档案与超时配置；enabled=false 时仅允许离线模拟 */
struct EkiConfig
{
    bool enabled = false;
    QString profileName;
    QString protocolVersion = QStringLiteral("1");
    QString host;
    quint16 port = 0;
    int connectTimeoutMs = 3000;
    int feedbackTimeoutMs = 500;
    int commandTimeoutMs = 2000;
    int maxMessageBytes = 65536;
    quint64 sessionId = 0;
    QString robotModel;
    QString profileHash;

    /** @brief 校验档案；requireReal=true 时 host/port/profile 缺项即失败 */
    static bool validate(const EkiConfig &config, bool requireReal, QString &error);
};

/** @brief 法兰位姿反馈（毫米/度） */
struct EkiFlange
{
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double a = 0.0;
    double b = 0.0;
    double c = 0.0;
    bool valid = false;
};

/** @brief 工具/负载读回状态（项目 EKI 契约；非 KUKA 标准字段） */
struct EkiToolState
{
    bool valid = false;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double a = 0.0;
    double b = 0.0;
    double c = 0.0;
    double mass = 0.0;
    double cogX = 0.0;
    double cogY = 0.0;
    double cogZ = 0.0;
    QString version; ///< 机器人端工具版本标识（≤64 字符）
};

/** @brief 机器人周期反馈 */
struct EkiFeedback
{
    QString version;
    quint64 sessionId = 0;
    quint64 seq = 0;
    qint64 timestampMs = 0;
    JointVector joints{};
    bool hasJoints = false;
    EkiFlange flange;
    EkiToolState tool;
    QString operationId;
    QString operationState;
    QString operationCode;
    QString operationMessage;
    QMap<QString, bool> capabilities;
};

/** @brief 上位机运动/状态命令 */
struct EkiCommand
{
    QString version = QStringLiteral("1");
    quint64 sessionId = 0;
    QString id;
    QString op;
    int deadlineMs = 2000;
    QMap<QString, QString> params;

    static const QStringList &supportedOperations();
};

struct EkiParseResult
{
    bool valid = false;
    QString code;
    QString message;
};

/** @brief 长度前缀帧编解码；单帧与缓冲均有上限 */
class EkiFramer
{
public:
    explicit EkiFramer(int maxFrameBytes = 65536);

    void append(const QByteArray &data);
    void clear();
    /** @brief 取出下一完整帧；无完整帧返回 false 且 error 为空 */
    bool next(QByteArray &payload, QString &error);
    int bufferedBytes() const { return m_buffer.size(); }

    static QByteArray frame(const QByteArray &payload);

private:
    QByteArray m_buffer;
    int m_maxFrameBytes = 65536;
};

/** @brief EKI XML 编解码器（纯函数，可离线测试） */
class EkiProtocol
{
public:
    explicit EkiProtocol(const EkiConfig &config = EkiConfig());

    EkiParseResult parseState(const QByteArray &payload, EkiFeedback &out) const;
    EkiParseResult parseCommand(const QByteArray &payload, EkiCommand &out) const;
    QByteArray buildState(const EkiFeedback &feedback) const;
    QByteArray buildCommand(const EkiCommand &command) const;

    static bool isSupportedOperation(const QString &op);
    static bool isSupportedState(const QString &state);

private:
    EkiConfig m_config;
};

} // namespace sanding_ui

Q_DECLARE_METATYPE(sanding_ui::EkiConfig)
Q_DECLARE_METATYPE(sanding_ui::EkiFeedback)
Q_DECLARE_METATYPE(sanding_ui::EkiCommand)

#endif // EKI_PROTOCOL_H
