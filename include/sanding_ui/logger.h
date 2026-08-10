#ifndef LOGGER_H
#define LOGGER_H

/**
 * @file logger.h
 * @brief 日志管理 — 分级记录、过滤、导出
 */
#include <QObject>
#include <QString>
#include <QStringList>

namespace sanding_ui {

/**
 * @brief 日志管理类
 *
 * 提供系统日志和操作日志的记录与检索，包括：
 * - 分级日志记录（带时间戳）
 * - 日志容量限制（环形缓冲）
 * - 按等级和来源过滤
 * - 日志文件导出
 */
class Logger : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString    logLevel    READ logLevel    WRITE setLogLevel NOTIFY logLevelChanged)
    Q_PROPERTY(QStringList recentLogs READ recentLogs  NOTIFY recentLogsChanged)
    Q_PROPERTY(int        maxLogLines READ maxLogLines WRITE setMaxLogLines NOTIFY maxLogLinesChanged)

public:
    explicit Logger(QObject *parent = nullptr);

/** @brief 获取日志等级 */
    QString logLevel() const;
/** @brief 获取日志列表 */
    QStringList recentLogs() const;
/** @brief 获取最大行数 */
    int maxLogLines() const;

/** @brief 设置日志等级 */
    void setLogLevel(const QString &level);
/** @brief 设置最大行数 */
    void setMaxLogLines(int n);

public slots:
/** @brief 记录日志条目 */
    void log(const QString &level, const QString &source, const QString &message);
/** @brief 清空日志 */
    void clearLogs();
/** @brief 按等级和来源过滤 */
    QStringList filterLogs(const QString &level, const QString &source) const;
/** @brief 导出日志到文件 */
    void exportLogs(const QString &filePath);

signals:
    void logLevelChanged();
    void recentLogsChanged();
    void maxLogLinesChanged();
    void newLogEntry(const QString &level, const QString &source,
                     const QString &time, const QString &message);

private:
    QString     m_logLevel    = "INFO";
    QStringList m_logEntries;
    int         m_maxLogLines = 1000;
};

} // namespace sanding_ui

#endif // LOGGER_H
