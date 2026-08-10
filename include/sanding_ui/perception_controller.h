#ifndef PERCEPTION_CONTROLLER_H
#define PERCEPTION_CONTROLLER_H

/**
 * @file perception_controller.h
 * @brief 感知控制器 — 点云处理、工件定位、质量评估
 */
#include <QObject>
#include <QString>

namespace sanding_ui
{

    /**
     * @brief 感知控制器类
     *
     * 负责点云处理流水线的控制和结果展示，包括：
     * - 原始点云滤波
     * - 工件定位检测
     * - 点云质量指标计算（覆盖率、点间距等）
     * - 处理状态管理
     */
    class PerceptionController : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(QString processingState READ processingState NOTIFY processingStateChanged)
        Q_PROPERTY(int rawPointCount READ rawPointCount NOTIFY rawPointCountChanged)
        Q_PROPERTY(int filteredPointCount READ filteredPointCount NOTIFY filteredPointCountChanged)
        Q_PROPERTY(double coverageRatio READ coverageRatio NOTIFY coverageRatioChanged)
        Q_PROPERTY(double meanPointSpacing READ meanPointSpacing NOTIFY meanPointSpacingChanged)
        Q_PROPERTY(bool workpieceLocated READ isWorkpieceLocated NOTIFY workpieceLocatedChanged)
        Q_PROPERTY(double processingTimeMs READ processingTimeMs NOTIFY processingTimeMsChanged)

    public:
        explicit PerceptionController(QObject *parent = nullptr);

        /** @brief 获取处理状态 */
        QString processingState() const;
        /** @brief 获取原始点云点数 */
        int rawPointCount() const;
        /** @brief 获取滤波后点数 */
        int filteredPointCount() const;
        /** @brief 获取覆盖率 */
        double coverageRatio() const;
        /** @brief 获取平均点间距 */
        double meanPointSpacing() const;
        /** @brief 查询工件是否已定位 */
        bool isWorkpieceLocated() const;
        /** @brief 获取处理耗时(ms) */
        double processingTimeMs() const;

    public slots:
        /** @brief 启动点云处理流水线 */
        void startProcessing();
        /** @brief 停止处理 */
        void stopProcessing();
        /** @brief 重置所有感知结果 */
        void resetResult();

    signals:
        void processingStateChanged();
        void rawPointCountChanged();
        void filteredPointCountChanged();
        void coverageRatioChanged();
        void meanPointSpacingChanged();
        void workpieceLocatedChanged();
        void processingTimeMsChanged();
        void processingCompleted();
        void processingError(const QString &code, const QString &message);

    private:
        QString m_processingState = "IDLE";
        int m_rawPointCount = 0;
        int m_filteredPointCount = 0;
        double m_coverageRatio = 0.0;
        double m_meanPointSpacing = 0.0;
        bool m_workpieceLocated = false;
        double m_processingTimeMs = 0.0;
    };

} // namespace sanding_ui

#endif // PERCEPTION_CONTROLLER_H
