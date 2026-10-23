#ifndef PLANNING_CONTROLLER_H
#define PLANNING_CONTROLLER_H

/**
 * @file planning_controller.h
 * @brief 规划控制器 — 打磨路径生成、工艺参数配置
 */
#include <QObject>
#include <QString>

namespace sanding_ui {

/**
 * @brief 工艺规划控制器类
 *
 * 负责打磨工艺参数配置和轨迹生成，包括：
 * - 路径类型选择（平行栅格、等距轮廓、曲面随形等）
 * - 磨头参数、力控参数、速度参数配置
 * - 轨迹生成和清除
 * - 轨迹指标计算（点数、长度、预计时间）
 */
class PlanningController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString pathType      READ pathType     WRITE setPathType     NOTIFY pathTypeChanged)
    Q_PROPERTY(double  toolDiameter  READ toolDiameter WRITE setToolDiameter NOTIFY toolDiameterChanged)
    Q_PROPERTY(double  overlapRatio  READ overlapRatio WRITE setOverlapRatio NOTIFY overlapRatioChanged)
    Q_PROPERTY(double  pathSpacing   READ pathSpacing  WRITE setPathSpacing  NOTIFY pathSpacingChanged)
    Q_PROPERTY(double  targetForce   READ targetForce  WRITE setTargetForce  NOTIFY targetForceChanged)
    Q_PROPERTY(double  maxForce      READ maxForce     WRITE setMaxForce     NOTIFY maxForceChanged)
    Q_PROPERTY(double  sandingSpeed  READ sandingSpeed WRITE setSandingSpeed NOTIFY sandingSpeedChanged)
    Q_PROPERTY(double  spindleSpeed  READ spindleSpeed WRITE setSpindleSpeed NOTIFY spindleSpeedChanged)
    Q_PROPERTY(double  toolTiltAngle READ toolTiltAngle WRITE setToolTiltAngle NOTIFY toolTiltAngleChanged)
    Q_PROPERTY(double  normalOffset  READ normalOffset WRITE setNormalOffset NOTIFY normalOffsetChanged)
    Q_PROPERTY(int     trajectoryPoints READ trajectoryPoints NOTIFY trajectoryPointsChanged)
    Q_PROPERTY(double  estimatedTimeSec READ estimatedTimeSec NOTIFY estimatedTimeSecChanged)
    Q_PROPERTY(double  pathLengthM      READ pathLengthM      NOTIFY pathLengthMChanged)

public:
    explicit PlanningController(QObject *parent = nullptr);

/** @brief 获取路径类型 */
    QString pathType() const;
/** @brief 获取磨头直径 */
    double toolDiameter() const;
/** @brief 获取重叠率 */
    double overlapRatio() const;
/** @brief 获取路径间距 */
    double pathSpacing() const;
/** @brief 获取目标力 */
    double targetForce() const;
/** @brief 获取最大力 */
    double maxForce() const;
/** @brief 获取打磨速度 */
    double sandingSpeed() const;
/** @brief 获取主轴转速 */
    double spindleSpeed() const;
/** @brief 获取工具倾角 */
    double toolTiltAngle() const;
/** @brief 获取法向偏置 */
    double normalOffset() const;
/** @brief 获取轨迹点数 */
    int trajectoryPoints() const;
/** @brief 获取预计时间 */
    double estimatedTimeSec() const;
/** @brief 获取路径长度 */
    double pathLengthM() const;

/** @brief 设置路径类型 */
    void setPathType(const QString &t);
/** @brief 设置磨头直径 */
    void setToolDiameter(double d);
/** @brief 设置重叠率 */
    void setOverlapRatio(double r);
/** @brief 设置路径间距 */
    void setPathSpacing(double s);
/** @brief 设置目标力 */
    void setTargetForce(double f);
/** @brief 设置最大力 */
    void setMaxForce(double f);
/** @brief 设置打磨速度 */
    void setSandingSpeed(double v);
/** @brief 设置主轴转速 */
    void setSpindleSpeed(double rpm);
/** @brief 设置工具倾角 */
    void setToolTiltAngle(double a);
/** @brief 设置法向偏置 */
    void setNormalOffset(double o);
    /** @brief 从 device.yaml 的 sanding / force_sensor / spindle 段加载工艺参数 */
    void loadConfiguration(const QString &path = QString());

public slots:
/** @brief 生成打磨轨迹 */
    void generateTrajectory();
/** @brief 清除轨迹 */
    void clearTrajectory();

signals:
    void pathTypeChanged();
    void toolDiameterChanged();
    void overlapRatioChanged();
    void pathSpacingChanged();
    void targetForceChanged();
    void maxForceChanged();
    void sandingSpeedChanged();
    void spindleSpeedChanged();
    void toolTiltAngleChanged();
    void normalOffsetChanged();
    void trajectoryPointsChanged();
    void estimatedTimeSecChanged();
    void pathLengthMChanged();
    void trajectoryGenerated();
    void planningError(const QString &code, const QString &message);

private:
    QString m_pathType       = "parallel_raster";
    double  m_toolDiameter   = 80.0;
    double  m_overlapRatio   = 35.0;
    double  m_pathSpacing    = 52.0;
    double  m_targetForce    = 30.0;
    double  m_maxForce       = 80.0;
    double  m_sandingSpeed   = 80.0;
    double  m_spindleSpeed   = 6000.0;
    double  m_toolTiltAngle  = 5.0;
    double  m_normalOffset   = 0.0;
    int     m_trajectoryPoints = 0;
    double  m_estimatedTimeSec = 0.0;
    double  m_pathLengthM      = 0.0;
};

} // namespace sanding_ui

#endif // PLANNING_CONTROLLER_H
