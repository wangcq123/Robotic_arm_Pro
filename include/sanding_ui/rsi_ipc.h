#ifndef RSI_IPC_H
#define RSI_IPC_H

/**
 * @file rsi_ipc.h
 * @brief HMI 客户端与独立 RSI 运行进程之间的有限容量本地 IPC 编解码。
 *
 * 帧格式：4 字节大端长度前缀 + UTF-8 JSON。长度上限防止对端洪泛。
 */

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

namespace sanding_ui
{
namespace rsiipc
{
    constexpr quint32 kMaxFrameBytes = 8 * 1024 * 1024;

    inline QByteArray encode(const QJsonObject &object)
    {
        const QByteArray payload = QJsonDocument(object).toJson(QJsonDocument::Compact);
        QByteArray frame;
        frame.resize(4);
        const quint32 size = static_cast<quint32>(payload.size());
        frame[0] = static_cast<char>((size >> 24) & 0xFF);
        frame[1] = static_cast<char>((size >> 16) & 0xFF);
        frame[2] = static_cast<char>((size >> 8) & 0xFF);
        frame[3] = static_cast<char>(size & 0xFF);
        frame.append(payload);
        return frame;
    }

    inline QJsonObject request(const QString &command, const QJsonObject &args = QJsonObject())
    {
        QJsonObject object;
        object.insert(QStringLiteral("type"), QStringLiteral("request"));
        object.insert(QStringLiteral("command"), command);
        object.insert(QStringLiteral("args"), args);
        return object;
    }

    inline QJsonObject response(const QString &command, const QString &status,
                                const QString &code = QString(),
                                const QJsonObject &data = QJsonObject())
    {
        QJsonObject object;
        object.insert(QStringLiteral("type"), QStringLiteral("response"));
        object.insert(QStringLiteral("command"), command);
        object.insert(QStringLiteral("status"), status);
        object.insert(QStringLiteral("code"), code);
        object.insert(QStringLiteral("data"), data);
        return object;
    }

    inline QJsonObject event(const QString &name, const QJsonObject &data = QJsonObject())
    {
        QJsonObject object;
        object.insert(QStringLiteral("type"), QStringLiteral("event"));
        object.insert(QStringLiteral("event"), name);
        object.insert(QStringLiteral("data"), data);
        return object;
    }

    /** @brief 增量解析长度前缀帧的缓冲器 */
    class Framer
    {
    public:
        void append(const QByteArray &data) { m_buffer.append(data); }

        void clear() { m_buffer.clear(); }

        /** @brief 取出下一帧；无完整帧或帧非法时返回 false 并设置 error */
        bool next(QJsonObject &out, QString &error)
        {
            error.clear();
            if (m_buffer.size() < 4)
                return false;
            const quint32 size = (static_cast<quint32>(static_cast<unsigned char>(m_buffer[0])) << 24)
                               | (static_cast<quint32>(static_cast<unsigned char>(m_buffer[1])) << 16)
                               | (static_cast<quint32>(static_cast<unsigned char>(m_buffer[2])) << 8)
                               | static_cast<quint32>(static_cast<unsigned char>(m_buffer[3]));
            if (size == 0 || size > kMaxFrameBytes)
            {
                error = QStringLiteral("IPC 帧长度非法");
                m_buffer.clear();
                return false;
            }
            if (static_cast<quint32>(m_buffer.size()) < 4 + size)
                return false;
            const QByteArray payload = m_buffer.mid(4, static_cast<int>(size));
            m_buffer.remove(0, 4 + static_cast<int>(size));
            const QJsonDocument document = QJsonDocument::fromJson(payload);
            if (!document.isObject())
            {
                error = QStringLiteral("IPC JSON 非法");
                return false;
            }
            out = document.object();
            return true;
        }

    private:
        QByteArray m_buffer;
    };
} // namespace rsiipc
} // namespace sanding_ui

#endif // RSI_IPC_H
