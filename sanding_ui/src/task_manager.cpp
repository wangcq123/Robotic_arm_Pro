/**
 * @file task_manager.cpp
 * @brief 任务管理 — 任务创建实现
 */
#include "sanding_ui/task_manager.h"
#include <QUuid>

namespace sanding_ui {

TaskManager::TaskManager(QObject *parent) : QObject(parent) { m_taskState = "IDLE"; }

/** @brief 获取任务ID */
QString TaskManager::taskId() const        { return m_taskId; }
/** @brief 获取工件型号 */
QString TaskManager::workpieceModel() const { return m_workpieceModel; }
/** @brief 获取任务状态 */
QString TaskManager::taskState() const     { return m_taskState; }
/** @brief 获取操作人员 */
QString TaskManager::operatorName() const  { return m_operatorName; }

/** @brief 创建新打磨任务，生成唯一任务 ID
 *  @param workpiece 工件型号
 *  @param opName 操作人员姓名 */
/** @brief 创建新任务，生成UUID */
void TaskManager::newTask(const QString &workpiece, const QString &opName) {
    m_workpieceModel = workpiece; m_operatorName = opName;
    m_taskId = "TASK-" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    m_taskState = "CREATED"; m_startTime = QDateTime::currentDateTime();
    emit workpieceModelChanged(); emit operatorNameChanged();
    emit taskIdChanged(); emit taskStateChanged(); emit taskCreated(m_taskId);
}

/** @brief 恢复历史任务 */
void TaskManager::resumeTask(const QString &taskId) {
    m_taskId = taskId; m_taskState = "RESUMED";
    emit taskIdChanged(); emit taskStateChanged();
}

/** @brief 保存任务 */
void TaskManager::saveTask() {
    m_taskState = "SAVED"; emit taskStateChanged(); emit taskSaved(m_taskId);
}

/** @brief 导出任务报告 */
void TaskManager::exportTaskReport(const QString &filePath) { Q_UNUSED(filePath) }

} // namespace sanding_ui
