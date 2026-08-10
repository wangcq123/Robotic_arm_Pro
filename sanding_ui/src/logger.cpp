/**
 * @file logger.cpp
 * @brief 日志管理 — 环形缓冲/过滤/导出实现
 */
#include "sanding_ui/logger.h"
#include <QDateTime>
#include <QFile>
#include <QTextStream>

namespace sanding_ui {

Logger::Logger(QObject *parent) : QObject(parent) {}

/** @brief 获取日志等级 */
QString     Logger::logLevel() const    { return m_logLevel; }
/** @brief 获取日志列表 */
QStringList Logger::recentLogs() const  { return m_logEntries; }
/** @brief 获取最大行数 */
int         Logger::maxLogLines() const { return m_maxLogLines; }

/** @brief 设置日志等级 */
void Logger::setLogLevel(const QString &level) {
    if (m_logLevel != level) { m_logLevel = level; emit logLevelChanged(); }
}

/** @brief 设置最大行数 */
void Logger::setMaxLogLines(int n) {
    if (m_maxLogLines != n) { m_maxLogLines = n; emit maxLogLinesChanged(); }
}

/** @brief 记录一条日志条目
 *  @param level 日志等级 (INFO/HINT/WARNING/SEVERE/EMERGENCY)
 *  @param source 来源模块
 *  @param message 日志内容 */
/** @brief 记录日志条目 */
void Logger::log(const QString &level, const QString &source, const QString &message) {
    QString time = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    QString entry = QString("[%1] [%2] [%3] %4").arg(time, level, source, message);
    m_logEntries.append(entry);
    while (m_logEntries.size() > m_maxLogLines) m_logEntries.removeFirst();
    emit recentLogsChanged();
    emit newLogEntry(level, source, time, message);
}

/** @brief 清空日志 */
void Logger::clearLogs() { m_logEntries.clear(); emit recentLogsChanged(); }

/** @brief 按等级和来源过滤日志
 *  @param level 过滤等级（空表示不过滤）
 *  @param source 过滤来源（空表示不过滤）
 *  @return 匹配的日志条目列表 */
QStringList Logger::filterLogs(const QString &level, const QString &source) const {
    QStringList result;
    for (const auto &e : m_logEntries) {
        if ((level.isEmpty() || e.contains("[" + level + "]")) &&
            (source.isEmpty() || e.contains("[" + source + "]")))
            result.append(e);
    }
    return result;
}

/** @brief 导出全部日志到文件
 *  @param filePath 目标文件路径 */
/** @brief 导出日志到文件 */
void Logger::exportLogs(const QString &filePath) {
    QFile file(filePath);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream stream(&file);
        for (const auto &e : m_logEntries) stream << e << "\n";
        file.close();
    }
}

} // namespace sanding_ui
