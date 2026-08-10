#ifndef TASK_MANAGER_H
#define TASK_MANAGER_H

/**
 * @file task_manager.h
 * @brief 任务管理 — 任务创建/恢复/导出
 */
#include <QObject>
#include <QString>
#include <QDateTime>

namespace sanding_ui {

/**
 * @brief 任务管理类
 *
 * 管理打磨作业任务的创建和生命周期，包括：
 * - 新任务创建（生成唯一任务ID）
 * - 历史任务恢复
 * - 任务状态跟踪
 * - 任务报告导出
 */
class TaskManager : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString  taskId        READ taskId        NOTIFY taskIdChanged)
    Q_PROPERTY(QString  workpieceModel READ workpieceModel NOTIFY workpieceModelChanged)
    Q_PROPERTY(QString  taskState     READ taskState      NOTIFY taskStateChanged)
    Q_PROPERTY(QString  operatorName  READ operatorName   NOTIFY operatorNameChanged)

public:
    explicit TaskManager(QObject *parent = nullptr);

/** @brief 获取任务ID */
    QString taskId() const;
/** @brief 获取工件型号 */
    QString workpieceModel() const;
/** @brief 获取任务状态 */
    QString taskState() const;
/** @brief 获取操作人员 */
    QString operatorName() const;

public slots:
/** @brief 创建新任务，生成UUID */
    void newTask(const QString &workpiece, const QString &operatorName);
/** @brief 恢复历史任务 */
    void resumeTask(const QString &taskId);
/** @brief 保存任务 */
    void saveTask();
/** @brief 导出任务报告 */
    void exportTaskReport(const QString &filePath);

signals:
    void taskIdChanged();
    void workpieceModelChanged();
    void taskStateChanged();
    void operatorNameChanged();
    void taskCreated(const QString &taskId);
    void taskSaved(const QString &taskId);
    void taskError(const QString &code, const QString &message);

private:
    QString  m_taskId;
    QString  m_workpieceModel;
    QString  m_taskState;
    QString  m_operatorName;
    QDateTime m_startTime;
};

} // namespace sanding_ui

#endif // TASK_MANAGER_H
