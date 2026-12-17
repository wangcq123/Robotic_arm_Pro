#ifndef RSI_PROTOCOL_H
#define RSI_PROTOCOL_H

/**
 * @file rsi_protocol.h
 * @brief KUKA RSI 周期报文的受限 XML 编解码与设备适配档案。
 *
 * 报文字段/单位/周期/修正语义由经现场确认的设备适配档案约束；本模块只做
 * 有限长度、有限深度、字段与数值有限性校验，不假定任何现场默认值。
 */

#include <QByteArray>
#include <QString>

#include "sanding_ui/joint_trajectory.h"

namespace sanding_ui
{

/** @brief 轴修正语义：绝对目标位置或相对当前位置的修正量 */
enum class RsiCorrectionMode
{
    Absolute,
    Relative
};

/** @brief RSI 设备适配档案与通信配置 */
struct RsiConfig
{
    bool enabled = false;
    QString profileName;
    QString protocolVersion;
    QString bindAddress = QStringLiteral("0.0.0.0");
    quint16 bindPort = 0;
    QString peerAddress;
    quint16 peerPort = 0;
    int cycleMs = 4;
    int feedbackTimeoutMs = 100;
    int permitTimeoutMs = 500;
    int stopConfirmTimeoutMs = 2000;
    int maxMessageBytes = 65536;
    quint64 sessionId = 0;
    RsiCorrectionMode correctionMode = RsiCorrectionMode::Relative;
    QString robotModel;
    QString profileHash;
    // 手动单轴步进参数（来自 device.yaml robot.manual_control，受范围校验）
    double manualStepDeg = 1.0;
    int manualStepDurationMs = 500;
    double manualStepMaxVelocityDegS = 5.0;
    double manualStepMaxAccelerationDegS2 = 10.0;
};

/** @brief 单个有效 RSI 周期反馈 */
struct RsiFrame
{
    quint64 ipoc = 0;
    JointVector actualPosition{};
    bool hasActualPosition = false;
    QString sourceAddress;
    quint16 sourcePort = 0;
    qint64 receiveMonotonicMs = 0;
};

/** @brief 解析结果 */
struct RsiParseResult
{
    bool valid = false;
    QString code;
    QString message;
};

/** @brief 上位机响应报文内容（供 loopback 模拟器校验） */
struct RsiResponseData
{
    quint64 ipoc = 0;
    JointVector corrections{};
    bool stopRequest = false;
};

/** @brief RSI 周期报文编解码器（纯函数，可离线测试） */
class RsiProtocol
{
public:
    explicit RsiProtocol(const RsiConfig &config = RsiConfig());
    void setConfig(const RsiConfig &config);
    const RsiConfig &config() const { return m_config; }

    /** @brief 解析控制器周期报文；校验根节点、字段、有限性与 IPOC */
    RsiParseResult parse(const QByteArray &datagram, RsiFrame &out) const;

    /** @brief 解析上位机响应报文（Sen）；用于 loopback 模拟器与自检 */
    RsiParseResult parseResponse(const QByteArray &datagram, RsiResponseData &out) const;

    /** @brief 构造模拟控制器的周期报文（Rob）；仅用于离线模拟器 */
    QByteArray buildRequest(const JointVector &actualPosition, quint64 ipoc) const;

    /** @brief 构造本周期响应：轴修正 + 可选停止请求 + 配对 IPOC */
    QByteArray buildResponse(const JointVector &corrections, quint64 ipoc,
                             bool stopRequest, const QString &status) const;

    /** @brief 档案是否可用于真实轨迹执行；缺项时返回缺失原因 */
    static bool validateConfig(const RsiConfig &config, bool requireRealExecution, QString &error);

    /** @brief 是否存在未约束对端或缺失模型/档案校验等真实执行阻断项 */
    static bool hasRealExecutionBlockers(const RsiConfig &config, QString &reason);

private:
    RsiConfig m_config;
};

} // namespace sanding_ui

#endif // RSI_PROTOCOL_H
