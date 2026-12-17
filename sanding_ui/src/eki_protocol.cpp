/**
 * @file eki_protocol.cpp
 * @brief 项目 EKI 应用协议实现：长度前缀帧与受限 XML。
 */
#include "sanding_ui/eki_protocol.h"

#include <QRegularExpression>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <cmath>

namespace sanding_ui
{
    namespace
    {
        constexpr int kMaxXmlDepth = 12;
        constexpr int kMaxTextField = 512;
        constexpr int kMaxMessageBytes = 256 * 1024;
        constexpr int kMaxDeadlineMs = 60000;
        constexpr int kMaxCommandDeadlineMs = 60000;

        const QStringList kOperationStates = {
            QStringLiteral("ACCEPTED"), QStringLiteral("RUNNING"),
            QStringLiteral("COMPLETED"), QStringLiteral("STOPPED"),
            QStringLiteral("REJECTED"), QStringLiteral("FAULT")};

        const QStringList kCapabilities = {
            QStringLiteral("step"), QStringLiteral("enable"), QStringLiteral("disable"),
            QStringLiteral("reset"), QStringLiteral("tool")};

        bool parseFinite(const QString &text, double &out)
        {
            bool ok = false;
            out = text.toDouble(&ok);
            return ok && std::isfinite(out);
        }

        bool parseUInt64(const QString &text, quint64 &out)
        {
            bool ok = false;
            out = text.toULongLong(&ok);
            return ok;
        }

        bool parseBool(const QString &text, bool &out)
        {
            const QString value = text.trimmed().toLower();
            if (value == QStringLiteral("true") || value == QStringLiteral("1"))
            {
                out = true;
                return true;
            }
            if (value == QStringLiteral("false") || value == QStringLiteral("0"))
            {
                out = false;
                return true;
            }
            return false;
        }

        bool validOperationId(const QString &id)
        {
            static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_-]{1,64}$"));
            return pattern.match(id).hasMatch();
        }

        EkiParseResult failure(const QString &code, const QString &message)
        {
            EkiParseResult result;
            result.code = code;
            result.message = message;
            return result;
        }

        QString number(double value)
        {
            return QString::number(value, 'g', 15);
        }

        bool validateCommandParams(const EkiCommand &command, QString &error)
        {
            const auto requireFinite = [&](const QString &key, double minValue, double maxValue,
                                           double &out) -> bool {
                const auto it = command.params.constFind(key);
                if (it == command.params.constEnd())
                {
                    error = QStringLiteral("命令 %1 缺少字段 %2").arg(command.op, key);
                    return false;
                }
                if (!parseFinite(it.value(), out) || out < minValue || out > maxValue)
                {
                    error = QStringLiteral("命令 %1 字段 %2 超出允许范围").arg(command.op, key);
                    return false;
                }
                return true;
            };

            if (command.op == QStringLiteral("STEP"))
            {
                const QString joint = command.params.value(QStringLiteral("joint"));
                static const QStringList axes = {QStringLiteral("A1"), QStringLiteral("A2"),
                                                 QStringLiteral("A3"), QStringLiteral("A4"),
                                                 QStringLiteral("A5"), QStringLiteral("A6")};
                if (!axes.contains(joint))
                {
                    error = QStringLiteral("STEP 关节名必须是 A1-A6");
                    return false;
                }
                double delta = 0.0;
                double velocity = 0.0;
                double acceleration = 0.0;
                if (!requireFinite(QStringLiteral("delta_deg"), -30.0, 30.0, delta)
                    || !requireFinite(QStringLiteral("max_velocity_deg_s"), 0.001, 1000.0, velocity))
                    return false;
                if (command.params.contains(QStringLiteral("max_acceleration_deg_s2"))
                    && !requireFinite(QStringLiteral("max_acceleration_deg_s2"), 0.001, 5000.0,
                                      acceleration))
                    return false;
            }
            else if (command.op == QStringLiteral("SET_TOOL"))
            {
                const QStringList keys = {
                    QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z"),
                    QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")};
                for (const QString &key : keys)
                {
                    double value = 0.0;
                    if (!requireFinite(key, -100000.0, 100000.0, value))
                        return false;
                }
                double mass = 0.0;
                if (!requireFinite(QStringLiteral("mass"), 0.0, 1000.0, mass))
                    return false;
                const QStringList cogs = {QStringLiteral("cog_x"), QStringLiteral("cog_y"),
                                          QStringLiteral("cog_z")};
                for (const QString &key : cogs)
                {
                    double value = 0.0;
                    if (!requireFinite(key, -10000.0, 10000.0, value))
                        return false;
                }
            }
            return true;
        }
    } // namespace

    const QStringList &EkiCommand::supportedOperations()
    {
        static const QStringList operations = {
            QStringLiteral("STEP"), QStringLiteral("ENABLE"), QStringLiteral("DISABLE"),
            QStringLiteral("RESET"), QStringLiteral("STOP"), QStringLiteral("SET_TOOL")};
        return operations;
    }

    bool EkiConfig::validate(const EkiConfig &config, bool requireReal, QString &error)
    {
        error.clear();
        if (config.protocolVersion.trimmed().isEmpty())
        {
            error = QStringLiteral("EKI 协议版本为空");
            return false;
        }
        if (config.maxMessageBytes < 1024 || config.maxMessageBytes > kMaxMessageBytes)
        {
            error = QStringLiteral("EKI 报文上限必须在 1-256 KiB");
            return false;
        }
        if (config.connectTimeoutMs < 100 || config.connectTimeoutMs > 60000
            || config.feedbackTimeoutMs < 50 || config.feedbackTimeoutMs > 60000
            || config.commandTimeoutMs < 50 || config.commandTimeoutMs > kMaxCommandDeadlineMs)
        {
            error = QStringLiteral("EKI 超时配置超出允许范围");
            return false;
        }
        if (requireReal)
        {
            if (!config.enabled)
            {
                error = QStringLiteral("EKI 真实控制未启用");
                return false;
            }
            if (config.host.trimmed().isEmpty() || config.port == 0)
            {
                error = QStringLiteral("EKI 地址或端口未配置");
                return false;
            }
            if (config.profileName.trimmed().isEmpty() || config.profileHash.trimmed().isEmpty())
            {
                error = QStringLiteral("EKI 设备档案或档案哈希未配置");
                return false;
            }
        }
        return true;
    }

    EkiFramer::EkiFramer(int maxFrameBytes)
        : m_maxFrameBytes(qBound(1024, maxFrameBytes, kMaxMessageBytes))
    {
    }

    void EkiFramer::append(const QByteArray &data)
    {
        if (!data.isEmpty())
            m_buffer.append(data);
    }

    void EkiFramer::clear()
    {
        m_buffer.clear();
    }

    bool EkiFramer::next(QByteArray &payload, QString &error)
    {
        error.clear();
        if (m_buffer.size() < 4)
            return false;
        const quint32 size = (static_cast<quint32>(static_cast<unsigned char>(m_buffer[0])) << 24)
                           | (static_cast<quint32>(static_cast<unsigned char>(m_buffer[1])) << 16)
                           | (static_cast<quint32>(static_cast<unsigned char>(m_buffer[2])) << 8)
                           | static_cast<quint32>(static_cast<unsigned char>(m_buffer[3]));
        if (size == 0 || size > static_cast<quint32>(m_maxFrameBytes))
        {
            error = QStringLiteral("EKI 帧长度非法或超过上限");
            m_buffer.clear();
            return false;
        }
        if (static_cast<quint32>(m_buffer.size()) < 4 + size)
            return false;
        payload = m_buffer.mid(4, static_cast<int>(size));
        m_buffer.remove(0, 4 + static_cast<int>(size));
        return true;
    }

    QByteArray EkiFramer::frame(const QByteArray &payload)
    {
        QByteArray result;
        result.resize(4);
        const quint32 size = static_cast<quint32>(payload.size());
        result[0] = static_cast<char>((size >> 24) & 0xFF);
        result[1] = static_cast<char>((size >> 16) & 0xFF);
        result[2] = static_cast<char>((size >> 8) & 0xFF);
        result[3] = static_cast<char>(size & 0xFF);
        result.append(payload);
        return result;
    }

    EkiProtocol::EkiProtocol(const EkiConfig &config) : m_config(config) {}

    bool EkiProtocol::isSupportedOperation(const QString &op)
    {
        return EkiCommand::supportedOperations().contains(op);
    }

    bool EkiProtocol::isSupportedState(const QString &state)
    {
        return kOperationStates.contains(state);
    }

    EkiParseResult EkiProtocol::parseState(const QByteArray &payload, EkiFeedback &out) const
    {
        if (payload.isEmpty() || payload.size() > m_config.maxMessageBytes)
            return failure(QStringLiteral("EKI_SIZE"), QStringLiteral("反馈为空或超过大小上限"));

        QXmlStreamReader reader(payload);
        EkiFeedback feedback;
        int depth = 0;
        bool sawRoot = false;
        bool sawJoints = false;
        bool sawFlange = false;
        bool sawOperation = false;
        bool sawCapabilities = false;
        bool sawTool = false;

        while (!reader.atEnd())
        {
            reader.readNext();
            if (reader.isDTD() || reader.isEntityReference())
                return failure(QStringLiteral("EKI_XML_FORBIDDEN"),
                               QStringLiteral("反馈包含禁止的 DTD/实体引用"));
            if (reader.isStartElement())
            {
                ++depth;
                if (depth > kMaxXmlDepth)
                    return failure(QStringLiteral("EKI_DEPTH"), QStringLiteral("反馈 XML 深度超限"));
                const QString name = reader.name().toString();
                const auto attributes = reader.attributes();
                if (depth == 1)
                {
                    if (name != QStringLiteral("EkiState") || sawRoot)
                        return failure(QStringLiteral("EKI_ROOT"),
                                       QStringLiteral("反馈根节点不是 EkiState"));
                    sawRoot = true;
                    feedback.version = attributes.value(QStringLiteral("version")).toString();
                    if (feedback.version.isEmpty())
                        return failure(QStringLiteral("EKI_VERSION"),
                                       QStringLiteral("反馈缺少协议版本"));
                    if (!parseUInt64(attributes.value(QStringLiteral("session")).toString(),
                                     feedback.sessionId)
                        || feedback.sessionId == 0)
                        return failure(QStringLiteral("EKI_SESSION"),
                                       QStringLiteral("反馈会话标识非法"));
                    if (!parseUInt64(attributes.value(QStringLiteral("seq")).toString(),
                                     feedback.seq))
                        return failure(QStringLiteral("EKI_SEQ"),
                                       QStringLiteral("反馈序号非法"));
                    if (attributes.hasAttribute(QStringLiteral("timestamp_ms")))
                    {
                        bool ok = false;
                        feedback.timestampMs =
                            attributes.value(QStringLiteral("timestamp_ms")).toLongLong(&ok);
                        if (!ok || feedback.timestampMs < 0)
                            return failure(QStringLiteral("EKI_TIMESTAMP"),
                                           QStringLiteral("反馈时间戳非法"));
                    }
                }
                else if (depth == 2)
                {
                    if (name == QStringLiteral("Joints"))
                    {
                        if (sawJoints)
                            return failure(QStringLiteral("EKI_DUPLICATE"),
                                           QStringLiteral("反馈含重复 Joints"));
                        sawJoints = true;
                        static const QStringList axes = {
                            QStringLiteral("A1"), QStringLiteral("A2"), QStringLiteral("A3"),
                            QStringLiteral("A4"), QStringLiteral("A5"), QStringLiteral("A6")};
                        for (int i = 0; i < kJointCount; ++i)
                        {
                            double value = 0.0;
                            if (!parseFinite(attributes.value(axes.at(i)).toString(), value))
                                return failure(QStringLiteral("EKI_FIELD_VALUE"),
                                               QStringLiteral("Joints 轴值缺失或非有限数值"));
                            feedback.joints[static_cast<std::size_t>(i)] = value;
                        }
                        feedback.hasJoints = true;
                    }
                    else if (name == QStringLiteral("Flange"))
                    {
                        if (sawFlange)
                            return failure(QStringLiteral("EKI_DUPLICATE"),
                                           QStringLiteral("反馈含重复 Flange"));
                        sawFlange = true;
                        static const QStringList fields = {
                            QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z"),
                            QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")};
                        double values[6] = {0, 0, 0, 0, 0, 0};
                        for (int i = 0; i < 6; ++i)
                        {
                            if (!parseFinite(attributes.value(fields.at(i)).toString(), values[i]))
                                return failure(QStringLiteral("EKI_FIELD_VALUE"),
                                               QStringLiteral("Flange 字段缺失或非有限数值"));
                        }
                        feedback.flange = EkiFlange{values[0], values[1], values[2],
                                                    values[3], values[4], values[5], true};
                    }
                    else if (name == QStringLiteral("Tool"))
                    {
                        if (sawTool)
                            return failure(QStringLiteral("EKI_DUPLICATE"),
                                           QStringLiteral("反馈含重复 Tool"));
                        sawTool = true;
                        static const QStringList keys = {
                            QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z"),
                            QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C"),
                            QStringLiteral("Mass"), QStringLiteral("CogX"),
                            QStringLiteral("CogY"), QStringLiteral("CogZ")};
                        double values[10] = {};
                        for (int i = 0; i < keys.size(); ++i)
                        {
                            if (!parseFinite(attributes.value(keys.at(i)).toString(), values[i]))
                                return failure(QStringLiteral("EKI_TOOL_VALUE"),
                                               QStringLiteral("Tool 字段缺失或非有限数值"));
                        }
                        for (int i = 0; i < 6; ++i)
                            if (std::abs(values[i]) > 100000.0)
                                return failure(QStringLiteral("EKI_TOOL_RANGE"),
                                               QStringLiteral("Tool 位姿超出范围"));
                        if (values[6] < 0.0 || values[6] > 1000.0)
                            return failure(QStringLiteral("EKI_TOOL_RANGE"),
                                           QStringLiteral("Tool 质量超出范围"));
                        for (int i = 7; i < 10; ++i)
                            if (std::abs(values[i]) > 10000.0)
                                return failure(QStringLiteral("EKI_TOOL_RANGE"),
                                               QStringLiteral("Tool 质心超出范围"));
                        feedback.tool.valid = true;
                        feedback.tool.x = values[0];
                        feedback.tool.y = values[1];
                        feedback.tool.z = values[2];
                        feedback.tool.a = values[3];
                        feedback.tool.b = values[4];
                        feedback.tool.c = values[5];
                        feedback.tool.mass = values[6];
                        feedback.tool.cogX = values[7];
                        feedback.tool.cogY = values[8];
                        feedback.tool.cogZ = values[9];
                        feedback.tool.version =
                            attributes.value(QStringLiteral("Version")).toString();
                        if (feedback.tool.version.size() > 64)
                            return failure(QStringLiteral("EKI_TOOL_VERSION"),
                                           QStringLiteral("Tool 版本标识过长"));
                    }
                    else if (name == QStringLiteral("Operation"))
                    {
                        if (sawOperation)
                            return failure(QStringLiteral("EKI_DUPLICATE"),
                                           QStringLiteral("反馈含重复 Operation"));
                        sawOperation = true;
                        feedback.operationId =
                            attributes.value(QStringLiteral("id")).toString().trimmed();
                        feedback.operationState =
                            attributes.value(QStringLiteral("state")).toString().trimmed().toUpper();
                        feedback.operationCode =
                            attributes.value(QStringLiteral("code")).toString();
                        feedback.operationMessage =
                            attributes.value(QStringLiteral("message")).toString();
                        if (!feedback.operationId.isEmpty()
                            && !validOperationId(feedback.operationId))
                            return failure(QStringLiteral("EKI_OPERATION_ID"),
                                           QStringLiteral("反馈操作 ID 非法"));
                        if (!feedback.operationId.isEmpty()
                            && !isSupportedState(feedback.operationState))
                            return failure(QStringLiteral("EKI_OPERATION_STATE"),
                                           QStringLiteral("反馈操作状态非法"));
                        if (feedback.operationCode.size() > kMaxTextField
                            || feedback.operationMessage.size() > kMaxTextField)
                            return failure(QStringLiteral("EKI_TEXT"),
                                           QStringLiteral("反馈文本字段超长"));
                    }
                    else if (name == QStringLiteral("Capabilities"))
                    {
                        if (sawCapabilities)
                            return failure(QStringLiteral("EKI_DUPLICATE"),
                                           QStringLiteral("反馈含重复 Capabilities"));
                        sawCapabilities = true;
                        for (const QString &key : kCapabilities)
                        {
                            if (!attributes.hasAttribute(key))
                                continue;
                            bool value = false;
                            if (!parseBool(attributes.value(key).toString(), value))
                                return failure(QStringLiteral("EKI_CAPABILITY"),
                                               QStringLiteral("能力字段不是有效布尔值"));
                            feedback.capabilities.insert(key, value);
                        }
                    }
                }
                else
                {
                    return failure(QStringLiteral("EKI_DEPTH"),
                                   QStringLiteral("反馈包含未定义的嵌套字段"));
                }
            }
            else if (reader.isEndElement())
            {
                --depth;
            }
        }

        if (reader.hasError())
            return failure(QStringLiteral("EKI_XML"), reader.errorString());
        if (!sawRoot)
            return failure(QStringLiteral("EKI_ROOT"), QStringLiteral("反馈缺少根节点"));
        if (!feedback.hasJoints && !feedback.flange.valid && !feedback.tool.valid
            && feedback.operationId.isEmpty())
            return failure(QStringLiteral("EKI_EMPTY"),
                           QStringLiteral("反馈未包含关节、法兰或操作状态"));
        out = feedback;
        return EkiParseResult{true, QString(), QString()};
    }

    EkiParseResult EkiProtocol::parseCommand(const QByteArray &payload, EkiCommand &out) const
    {
        if (payload.isEmpty() || payload.size() > m_config.maxMessageBytes)
            return failure(QStringLiteral("EKI_SIZE"), QStringLiteral("命令为空或超过大小上限"));

        QXmlStreamReader reader(payload);
        EkiCommand command;
        int depth = 0;
        bool sawRoot = false;
        while (!reader.atEnd())
        {
            reader.readNext();
            if (reader.isDTD() || reader.isEntityReference())
                return failure(QStringLiteral("EKI_XML_FORBIDDEN"),
                               QStringLiteral("命令包含禁止的 DTD/实体引用"));
            if (reader.isStartElement())
            {
                ++depth;
                if (depth > kMaxXmlDepth)
                    return failure(QStringLiteral("EKI_DEPTH"), QStringLiteral("命令 XML 深度超限"));
                if (depth != 1 || sawRoot)
                    return failure(QStringLiteral("EKI_ROOT"), QStringLiteral("命令包含嵌套元素"));
                sawRoot = true;
                if (reader.name() != QStringLiteral("EkiCommand"))
                    return failure(QStringLiteral("EKI_ROOT"),
                                   QStringLiteral("命令根节点不是 EkiCommand"));
                const auto attributes = reader.attributes();
                command.version = attributes.value(QStringLiteral("version")).toString();
                command.id = attributes.value(QStringLiteral("id")).toString().trimmed();
                command.op = attributes.value(QStringLiteral("op")).toString().trimmed().toUpper();
                if (command.version.isEmpty())
                    return failure(QStringLiteral("EKI_VERSION"), QStringLiteral("命令缺少协议版本"));
                if (!parseUInt64(attributes.value(QStringLiteral("session")).toString(),
                                 command.sessionId)
                    || command.sessionId == 0)
                    return failure(QStringLiteral("EKI_SESSION"), QStringLiteral("命令会话标识非法"));
                if (!validOperationId(command.id))
                    return failure(QStringLiteral("EKI_OPERATION_ID"), QStringLiteral("命令操作 ID 非法"));
                if (!isSupportedOperation(command.op))
                    return failure(QStringLiteral("EKI_OPERATION"), QStringLiteral("命令操作类型不支持"));
                bool deadlineOk = false;
                command.deadlineMs =
                    attributes.value(QStringLiteral("deadline_ms")).toInt(&deadlineOk);
                if (!deadlineOk || command.deadlineMs <= 0
                    || command.deadlineMs > kMaxDeadlineMs)
                    return failure(QStringLiteral("EKI_DEADLINE"),
                                   QStringLiteral("命令期限非法"));

                for (const QXmlStreamAttribute &attribute : attributes)
                {
                    const QString key = attribute.name().toString();
                    if (key == QStringLiteral("version") || key == QStringLiteral("session")
                        || key == QStringLiteral("id") || key == QStringLiteral("op")
                        || key == QStringLiteral("deadline_ms"))
                        continue;
                    if (attribute.value().size() > kMaxTextField)
                        return failure(QStringLiteral("EKI_TEXT"),
                                       QStringLiteral("命令参数超长"));
                    command.params.insert(key, attribute.value().toString());
                }
            }
            else if (reader.isEndElement())
            {
                --depth;
            }
        }
        if (reader.hasError())
            return failure(QStringLiteral("EKI_XML"), reader.errorString());
        if (!sawRoot)
            return failure(QStringLiteral("EKI_ROOT"), QStringLiteral("命令缺少根节点"));

        QString paramError;
        if (!validateCommandParams(command, paramError))
            return failure(QStringLiteral("EKI_PARAMS"), paramError);
        out = command;
        return EkiParseResult{true, QString(), QString()};
    }

    QByteArray EkiProtocol::buildState(const EkiFeedback &feedback) const
    {
        QByteArray payload;
        QXmlStreamWriter writer(&payload);
        writer.writeStartDocument(QStringLiteral("1.0"));
        writer.writeStartElement(QStringLiteral("EkiState"));
        writer.writeAttribute(QStringLiteral("version"), feedback.version);
        writer.writeAttribute(QStringLiteral("session"), QString::number(feedback.sessionId));
        writer.writeAttribute(QStringLiteral("seq"), QString::number(feedback.seq));
        writer.writeAttribute(QStringLiteral("timestamp_ms"), QString::number(feedback.timestampMs));
        if (feedback.hasJoints)
        {
            writer.writeStartElement(QStringLiteral("Joints"));
            for (int i = 0; i < kJointCount; ++i)
                writer.writeAttribute(QStringLiteral("A%1").arg(i + 1),
                                      number(feedback.joints[static_cast<std::size_t>(i)]));
            writer.writeEndElement();
        }
        if (feedback.flange.valid)
        {
            writer.writeStartElement(QStringLiteral("Flange"));
            writer.writeAttribute(QStringLiteral("X"), number(feedback.flange.x));
            writer.writeAttribute(QStringLiteral("Y"), number(feedback.flange.y));
            writer.writeAttribute(QStringLiteral("Z"), number(feedback.flange.z));
            writer.writeAttribute(QStringLiteral("A"), number(feedback.flange.a));
            writer.writeAttribute(QStringLiteral("B"), number(feedback.flange.b));
            writer.writeAttribute(QStringLiteral("C"), number(feedback.flange.c));
            writer.writeEndElement();
        }
        if (feedback.tool.valid)
        {
            writer.writeStartElement(QStringLiteral("Tool"));
            writer.writeAttribute(QStringLiteral("X"), number(feedback.tool.x));
            writer.writeAttribute(QStringLiteral("Y"), number(feedback.tool.y));
            writer.writeAttribute(QStringLiteral("Z"), number(feedback.tool.z));
            writer.writeAttribute(QStringLiteral("A"), number(feedback.tool.a));
            writer.writeAttribute(QStringLiteral("B"), number(feedback.tool.b));
            writer.writeAttribute(QStringLiteral("C"), number(feedback.tool.c));
            writer.writeAttribute(QStringLiteral("Mass"), number(feedback.tool.mass));
            writer.writeAttribute(QStringLiteral("CogX"), number(feedback.tool.cogX));
            writer.writeAttribute(QStringLiteral("CogY"), number(feedback.tool.cogY));
            writer.writeAttribute(QStringLiteral("CogZ"), number(feedback.tool.cogZ));
            if (!feedback.tool.version.isEmpty())
                writer.writeAttribute(QStringLiteral("Version"), feedback.tool.version);
            writer.writeEndElement();
        }
        if (!feedback.operationId.isEmpty())
        {
            writer.writeStartElement(QStringLiteral("Operation"));
            writer.writeAttribute(QStringLiteral("id"), feedback.operationId);
            writer.writeAttribute(QStringLiteral("state"), feedback.operationState);
            if (!feedback.operationCode.isEmpty())
                writer.writeAttribute(QStringLiteral("code"), feedback.operationCode);
            if (!feedback.operationMessage.isEmpty())
                writer.writeAttribute(QStringLiteral("message"), feedback.operationMessage);
            writer.writeEndElement();
        }
        if (!feedback.capabilities.isEmpty())
        {
            writer.writeStartElement(QStringLiteral("Capabilities"));
            for (auto it = feedback.capabilities.constBegin();
                 it != feedback.capabilities.constEnd(); ++it)
                writer.writeAttribute(it.key(), it.value() ? QStringLiteral("true")
                                                            : QStringLiteral("false"));
            writer.writeEndElement();
        }
        writer.writeEndElement();
        writer.writeEndDocument();
        return payload;
    }

    QByteArray EkiProtocol::buildCommand(const EkiCommand &command) const
    {
        QByteArray payload;
        QXmlStreamWriter writer(&payload);
        writer.writeStartDocument(QStringLiteral("1.0"));
        writer.writeStartElement(QStringLiteral("EkiCommand"));
        writer.writeAttribute(QStringLiteral("version"), command.version);
        writer.writeAttribute(QStringLiteral("session"), QString::number(command.sessionId));
        writer.writeAttribute(QStringLiteral("id"), command.id);
        writer.writeAttribute(QStringLiteral("op"), command.op);
        writer.writeAttribute(QStringLiteral("deadline_ms"), QString::number(command.deadlineMs));
        for (auto it = command.params.constBegin(); it != command.params.constEnd(); ++it)
            writer.writeAttribute(it.key(), it.value());
        writer.writeEndElement();
        writer.writeEndDocument();
        return payload;
    }

} // namespace sanding_ui
