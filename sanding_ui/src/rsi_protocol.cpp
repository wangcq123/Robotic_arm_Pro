/**
 * @file rsi_protocol.cpp
 * @brief RSI 周期报文受限 XML 编解码实现。
 */
#include "sanding_ui/rsi_protocol.h"

#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QStringList>

#include <cmath>

namespace sanding_ui
{
    namespace
    {
        constexpr int kMaxXmlDepth = 16;
        constexpr int kMinCycleMs = 1;
        constexpr int kMaxCycleMs = 100;
        constexpr int kMaxTimeoutMs = 10000;
        constexpr int kMaxMessageBytesLimit = 256 * 1024;
    }

    RsiProtocol::RsiProtocol(const RsiConfig &config) : m_config(config) {}

    void RsiProtocol::setConfig(const RsiConfig &config) { m_config = config; }

    RsiParseResult RsiProtocol::parse(const QByteArray &datagram, RsiFrame &out) const
    {
        RsiParseResult result;
        if (datagram.isEmpty() || datagram.size() > m_config.maxMessageBytes)
        {
            result.code = QStringLiteral("RSI_SIZE");
            result.message = QStringLiteral("报文为空或超过大小上限");
            return result;
        }

        QXmlStreamReader reader(datagram);
        RsiFrame frame;
        int depth = 0;
        bool sawRoot = false;
        bool sawIpoc = false;
        bool captureIpocText = false;
        QString ipocText;

        while (!reader.atEnd())
        {
            reader.readNext();
            if (reader.isDTD() || reader.isEntityReference())
            {
                result.code = QStringLiteral("RSI_XML_FORBIDDEN");
                result.message = QStringLiteral("报文包含禁止的 DTD/实体引用");
                return result;
            }
            if (reader.isStartElement())
            {
                ++depth;
                if (depth > kMaxXmlDepth)
                {
                    result.code = QStringLiteral("RSI_DEPTH");
                    result.message = QStringLiteral("报文 XML 深度超过上限");
                    return result;
                }
                if (depth == 1)
                {
                    if (reader.name() != QStringLiteral("Rob"))
                    {
                        result.code = QStringLiteral("RSI_ROOT");
                        result.message = QStringLiteral("报文根节点不是 Rob");
                        return result;
                    }
                    sawRoot = true;
                }
                else if (depth == 2)
                {
                    const QString name = reader.name().toString();
                    if (name == QStringLiteral("AIPos"))
                    {
                        const QStringList axes = {QStringLiteral("A1"), QStringLiteral("A2"),
                                                  QStringLiteral("A3"), QStringLiteral("A4"),
                                                  QStringLiteral("A5"), QStringLiteral("A6")};
                        for (int i = 0; i < kJointCount; ++i)
                        {
                            if (!reader.attributes().hasAttribute(axes.at(i)))
                            {
                                result.code = QStringLiteral("RSI_FIELDS");
                                result.message = QStringLiteral("AIPos 缺少轴字段");
                                return result;
                            }
                            bool ok = false;
                            const double value = reader.attributes().value(axes.at(i)).toDouble(&ok);
                            if (!ok || !std::isfinite(value))
                            {
                                result.code = QStringLiteral("RSI_FIELD_VALUE");
                                result.message = QStringLiteral("AIPos 轴值非有限数值");
                                return result;
                            }
                            frame.actualPosition[static_cast<std::size_t>(i)] = value;
                        }
                        frame.hasActualPosition = true;
                    }
                    else if (name == QStringLiteral("IPOC"))
                    {
                        if (sawIpoc)
                        {
                            result.code = QStringLiteral("RSI_DUPLICATE_IPOC");
                            result.message = QStringLiteral("报文含重复 IPOC");
                            return result;
                        }
                        sawIpoc = true;
                        captureIpocText = true;
                    }
                }
            }
            else if (reader.isEndElement())
            {
                --depth;
            }
            else if (reader.isCharacters() && captureIpocText && !reader.isWhitespace())
            {
                ipocText += reader.text().toString();
            }
            else if (reader.hasError())
            {
                break;
            }
        }

        if (reader.hasError())
        {
            result.code = QStringLiteral("RSI_XML_ERROR");
            result.message = reader.errorString();
            return result;
        }
        if (!sawRoot)
        {
            result.code = QStringLiteral("RSI_ROOT");
            result.message = QStringLiteral("报文缺少 Rob 根节点");
            return result;
        }
        if (!sawIpoc)
        {
            result.code = QStringLiteral("RSI_IPOC_MISSING");
            result.message = QStringLiteral("报文缺少 IPOC 周期标识");
            return result;
        }
        bool ok = false;
        const quint64 ipoc = ipocText.trimmed().toULongLong(&ok);
        if (!ok)
        {
            result.code = QStringLiteral("RSI_IPOC");
            result.message = QStringLiteral("IPOC 周期标识非法");
            return result;
        }
        frame.ipoc = ipoc;
        out = frame;
        result.valid = true;
        result.code = QStringLiteral("OK");
        return result;
    }

    QByteArray RsiProtocol::buildRequest(const JointVector &actualPosition, quint64 ipoc) const
    {
        QByteArray payload;
        QXmlStreamWriter writer(&payload);
        writer.setAutoFormatting(false);
        writer.writeStartDocument(QStringLiteral("1.0"));
        writer.writeStartElement(QStringLiteral("Rob"));
        writer.writeAttribute(QStringLiteral("Type"), QStringLiteral("KRC"));
        writer.writeStartElement(QStringLiteral("AIPos"));
        for (int i = 0; i < kJointCount; ++i)
        {
            writer.writeAttribute(QStringLiteral("A%1").arg(i + 1),
                                  QString::number(actualPosition[static_cast<std::size_t>(i)], 'g', 12));
        }
        writer.writeEndElement();
        writer.writeTextElement(QStringLiteral("IPOC"), QString::number(ipoc));
        writer.writeEndElement();
        writer.writeEndDocument();
        return payload;
    }

    RsiParseResult RsiProtocol::parseResponse(const QByteArray &datagram, RsiResponseData &out) const    {
        RsiParseResult result;
        if (datagram.isEmpty() || datagram.size() > m_config.maxMessageBytes)
        {
            result.code = QStringLiteral("RSI_SIZE");
            result.message = QStringLiteral("响应报文为空或超过大小上限");
            return result;
        }
        QXmlStreamReader reader(datagram);
        RsiResponseData data;
        int depth = 0;
        bool sawRoot = false;
        bool sawIpoc = false;
        bool captureIpoc = false;
        QString ipocText;
        while (!reader.atEnd())
        {
            reader.readNext();
            if (reader.isDTD() || reader.isEntityReference())
            {
                result.code = QStringLiteral("RSI_XML_FORBIDDEN");
                result.message = QStringLiteral("响应含禁止的 DTD/实体引用");
                return result;
            }
            if (reader.isStartElement())
            {
                ++depth;
                if (depth > kMaxXmlDepth)
                {
                    result.code = QStringLiteral("RSI_DEPTH");
                    result.message = QStringLiteral("响应 XML 深度超过上限");
                    return result;
                }
                if (depth == 1)
                {
                    if (reader.name() != QStringLiteral("Sen"))
                    {
                        result.code = QStringLiteral("RSI_ROOT");
                        result.message = QStringLiteral("响应根节点不是 Sen");
                        return result;
                    }
                    sawRoot = true;
                }
                else if (depth == 2)
                {
                    const QString name = reader.name().toString();
                    if (name == QStringLiteral("AKorr"))
                    {
                        for (int i = 0; i < kJointCount; ++i)
                        {
                            const QString axis = QStringLiteral("A%1").arg(i + 1);
                            bool ok = false;
                            const double value = reader.attributes().value(axis).toDouble(&ok);
                            if (reader.attributes().hasAttribute(axis) && (!ok || !std::isfinite(value)))
                            {
                                result.code = QStringLiteral("RSI_FIELD_VALUE");
                                result.message = QStringLiteral("AKorr 轴值非有限数值");
                                return result;
                            }
                            data.corrections[static_cast<std::size_t>(i)] = ok ? value : 0.0;
                        }
                    }
                    else if (name == QStringLiteral("Stop"))
                    {
                        data.stopRequest = true;
                    }
                    else if (name == QStringLiteral("IPOC"))
                    {
                        sawIpoc = true;
                        captureIpoc = true;
                    }
                }
            }
            else if (reader.isEndElement())
            {
                --depth;
            }
            else if (reader.isCharacters() && captureIpoc && !reader.isWhitespace())
            {
                ipocText += reader.text().toString();
            }
            else if (reader.hasError())
            {
                break;
            }
        }
        if (reader.hasError())
        {
            result.code = QStringLiteral("RSI_XML_ERROR");
            result.message = reader.errorString();
            return result;
        }
        if (!sawRoot || !sawIpoc)
        {
            result.code = QStringLiteral("RSI_ROOT");
            result.message = QStringLiteral("响应缺少 Sen 或 IPOC");
            return result;
        }
        bool ok = false;
        data.ipoc = ipocText.trimmed().toULongLong(&ok);
        if (!ok)
        {
            result.code = QStringLiteral("RSI_IPOC");
            result.message = QStringLiteral("响应 IPOC 非法");
            return result;
        }
        out = data;
        result.valid = true;
        result.code = QStringLiteral("OK");
        return result;
    }

    QByteArray RsiProtocol::buildResponse(const JointVector &corrections, quint64 ipoc,
                                          bool stopRequest, const QString &status) const
    {
        QByteArray payload;
        QXmlStreamWriter writer(&payload);
        writer.setAutoFormatting(false);
        writer.writeStartDocument(QStringLiteral("1.0"));
        writer.writeStartElement(QStringLiteral("Sen"));
        writer.writeAttribute(QStringLiteral("Type"), status.isEmpty() ? QStringLiteral("RSI") : status);
        writer.writeStartElement(QStringLiteral("AKorr"));
        for (int i = 0; i < kJointCount; ++i)
        {
            writer.writeAttribute(QStringLiteral("A%1").arg(i + 1),
                                  QString::number(corrections[static_cast<std::size_t>(i)], 'g', 12));
        }
        writer.writeEndElement();
        if (stopRequest)
        {
            writer.writeEmptyElement(QStringLiteral("Stop"));
            writer.writeAttribute(QStringLiteral("Request"), QStringLiteral("1"));
        }
        writer.writeTextElement(QStringLiteral("IPOC"), QString::number(ipoc));
        writer.writeEndElement();
        writer.writeEndDocument();
        return payload;
    }

    bool RsiProtocol::validateConfig(const RsiConfig &config, bool requireRealExecution, QString &error)
    {
        if (config.bindPort == 0)
        {
            error = QStringLiteral("未配置本地绑定端口");
            return false;
        }
        if (config.cycleMs < kMinCycleMs || config.cycleMs > kMaxCycleMs)
        {
            error = QStringLiteral("控制周期不在合法范围");
            return false;
        }
        if (config.feedbackTimeoutMs <= 0 || config.feedbackTimeoutMs > kMaxTimeoutMs
            || config.permitTimeoutMs <= 0 || config.permitTimeoutMs > kMaxTimeoutMs
            || config.stopConfirmTimeoutMs <= 0 || config.stopConfirmTimeoutMs > kMaxTimeoutMs)
        {
            error = QStringLiteral("超时配置不合法");
            return false;
        }
        if (config.maxMessageBytes <= 0 || config.maxMessageBytes > kMaxMessageBytesLimit)
        {
            error = QStringLiteral("报文大小上限不合法");
            return false;
        }
        if (requireRealExecution)
        {
            if (config.peerAddress.trimmed().isEmpty() || config.peerPort == 0)
            {
                error = QStringLiteral("未约束允许的对端地址/端口");
                return false;
            }
            if (config.sessionId == 0)
            {
                error = QStringLiteral("缺少会话标识");
                return false;
            }
            if (config.robotModel.trimmed().isEmpty())
            {
                error = QStringLiteral("缺少机器人模型标识");
                return false;
            }
            if (config.profileHash.trimmed().isEmpty())
            {
                error = QStringLiteral("缺少档案校验");
                return false;
            }
            if (config.profileName.trimmed().isEmpty())
            {
                error = QStringLiteral("缺少设备适配档案名");
                return false;
            }
        }
        error.clear();
        return true;
    }

    bool RsiProtocol::hasRealExecutionBlockers(const RsiConfig &config, QString &reason)
    {
        return !validateConfig(config, true, reason);
    }

} // namespace sanding_ui
