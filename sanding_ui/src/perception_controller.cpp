/**
 * @file perception_controller.cpp
 * @brief 感知控制器 — 点云处理模拟实现
 */
#include "sanding_ui/perception_controller.h"

namespace sanding_ui
{

    PerceptionController::PerceptionController(QObject *parent) : QObject(parent) {}

    /** @brief 获取处理状态 */
    QString PerceptionController::processingState() const
    {
        return m_processingState;
    }

    /** @brief 获取原始点云点数 */
    int PerceptionController::rawPointCount() const
    {
        return m_rawPointCount;
    }

    /** @brief 获取滤波后点数 */
    int PerceptionController::filteredPointCount() const
    {
        return m_filteredPointCount;
    }

    /** @brief 获取覆盖率 */
    double PerceptionController::coverageRatio() const
    {
        return m_coverageRatio;
    }

    /** @brief 获取平均点间距 */
    double PerceptionController::meanPointSpacing() const
    {
        return m_meanPointSpacing;
    }

    /** @brief 查询工件是否已定位 */
    bool PerceptionController::isWorkpieceLocated() const
    {
        return m_workpieceLocated;
    }

    /** @brief 获取处理耗时(ms) */
    double PerceptionController::processingTimeMs() const
    {
        return m_processingTimeMs;
    }

    /** @brief 启动点云处理流水线，模拟滤波、定位和质量评估流程 */
    void PerceptionController::startProcessing()
    {
        m_processingState = "PROCESSING";
        emit processingStateChanged();
        m_rawPointCount = 307200;
        m_filteredPointCount = 245000;
        m_coverageRatio = 0.92;
        m_meanPointSpacing = 0.45;
        m_workpieceLocated = true;
        m_processingTimeMs = 320.0;
        m_processingState = "COMPLETED";
        emit rawPointCountChanged();
        emit filteredPointCountChanged();
        emit coverageRatioChanged();
        emit meanPointSpacingChanged();
        emit workpieceLocatedChanged();
        emit processingTimeMsChanged();
        emit processingStateChanged();
        emit processingCompleted();
    }

    /** @brief 停止处理 */
    void PerceptionController::stopProcessing()
    {
        m_processingState = "IDLE";
        emit processingStateChanged();
    }

    /** @brief 清除所有感知结果，恢复初始状态 */
    /** @brief 重置所有感知结果 */
    void PerceptionController::resetResult()
    {
        m_rawPointCount = 0;
        m_filteredPointCount = 0;
        m_coverageRatio = 0.0;
        m_meanPointSpacing = 0.0;
        m_workpieceLocated = false;
        m_processingTimeMs = 0.0;
        emit rawPointCountChanged();
        emit filteredPointCountChanged();
        emit coverageRatioChanged();
        emit meanPointSpacingChanged();
        emit workpieceLocatedChanged();
        emit processingTimeMsChanged();
    }

} // namespace sanding_ui
