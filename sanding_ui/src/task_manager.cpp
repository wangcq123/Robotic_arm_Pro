/**
 * @file task_manager.cpp
 * @brief 任务管理 — 任务创建实现
 */
#include "sanding_ui/task_manager.h"
#include "sanding_ui/config_loader.h"
#include <QDebug>
#include <QRegularExpression>
#include <QUuid>

namespace sanding_ui {

namespace {
bool hasControlCharacters(const QString &text)
{
    static const QRegularExpression pattern(QStringLiteral("[\\x00-\\x1F\\x7F]"));
    return pattern.match(text).hasMatch();
}
} // namespace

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
    if (workpiece.size() > 64 || opName.size() > 64
        || hasControlCharacters(workpiece) || hasControlCharacters(opName)) {
        emit taskError("INVALID_TASK_INPUT", "工件型号和操作人员名称不得超过 64 字符且不能包含控制字符");
        return;
    }
    m_workpieceModel = workpiece; m_operatorName = opName;
    m_taskId = "TASK-" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    m_taskState = "CREATED"; m_startTime = QDateTime::currentDateTime();
    emit workpieceModelChanged(); emit operatorNameChanged();
    emit taskIdChanged(); emit taskStateChanged(); emit taskCreated(m_taskId);
}

/** @brief 恢复历史任务（任务 ID 作为文件标识，必须通过白名单） */
void TaskManager::resumeTask(const QString &taskId) {
    if (!ConfigLoader::isSafeName(taskId)) {
        emit taskError("INVALID_TASK_ID", ConfigLoader::safeNameError("任务 ID "));
        return;
    }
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
