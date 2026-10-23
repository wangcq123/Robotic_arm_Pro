/**
 * @file planning_controller.cpp
 * @brief 规划控制器 — 工艺参数配置与轨迹生成。
 */
#include "sanding_ui/planning_controller.h"
#include "sanding_ui/config_loader.h"

#include <QDebug>
#include <QRegularExpression>
#include <QSettings>

#include <cmath>

namespace sanding_ui {

PlanningController::PlanningController(QObject *parent) : QObject(parent)
{
    loadConfiguration();
}

void PlanningController::loadConfiguration(const QString &path)
{
    ConfigDocument document;
    if (path.isEmpty())
    {
        document = ConfigLoader::load(QStringLiteral("device.yaml"));
    }
    else
    {
        QString error;
        if (!document.loadFile(path, &error))
            qWarning().noquote() << "[config] device.yaml:" << error;
    }
    if (!document.isLoaded())
    {
        qWarning().noquote() << "[config] 未读取 sanding 段，工艺参数保持安全默认";
        return;
    }

    const QSettings settings;
    const QString pathType = ConfigLoader::resolveString(
        QStringLiteral("SANDING_PATH_TYPE"), settings, QStringLiteral("process/pathType"),
        document, QStringLiteral("sanding.path_type"), m_pathType);
    const double toolDiameter = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_TOOL_DIAMETER_MM"), settings,
        QStringLiteral("process/toolDiameterMm"), document,
        QStringLiteral("sanding.tool_diameter_mm"), m_toolDiameter, 1.0, 500.0);
    const double overlap = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_OVERLAP_RATIO"), settings,
        QStringLiteral("process/overlapRatio"), document,
        QStringLiteral("sanding.overlap_ratio"), m_overlapRatio, 0.0, 95.0);
    const double spacing = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_PATH_SPACING_MM"), settings,
        QStringLiteral("process/pathSpacingMm"), document,
        QStringLiteral("sanding.path_spacing_mm"), m_pathSpacing, 0.0, 500.0);
    const double speed = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_SPEED_MM_S"), settings,
        QStringLiteral("process/sandingSpeedMmS"), document,
        QStringLiteral("sanding.sanding_speed_mm_s"), m_sandingSpeed, 0.1, 2000.0);
    const double tilt = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_TOOL_TILT_DEG"), settings,
        QStringLiteral("process/toolTiltDeg"), document,
        QStringLiteral("sanding.tool_tilt_deg"), m_toolTiltAngle, -90.0, 90.0);
    const double offset = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_NORMAL_OFFSET_MM"), settings,
        QStringLiteral("process/normalOffsetMm"), document,
        QStringLiteral("sanding.normal_offset_mm"), m_normalOffset, -100.0, 100.0);

    // 力值以 force_sensor 段为单一来源，规划侧只读取限值。
    double maxForce = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_MAX_FORCE_N"), settings,
        QStringLiteral("process/maxForceN"), document,
        QStringLiteral("force_sensor.max_force_n"), m_maxForce, 0.001, 1000.0);
    const double defaultTarget = qMin(30.0, maxForce);
    const double targetForce = ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_TARGET_FORCE_N"), settings,
        QStringLiteral("process/targetForceN"), document,
        QStringLiteral("force_sensor.target_force_n"), defaultTarget, 0.0, maxForce);

    int minRpm = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_SPINDLE_MIN_RPM"), settings,
        QStringLiteral("process/spindleMinRpm"), document,
        QStringLiteral("spindle.min_rpm"), 0, 0, 60000);
    int maxRpm = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_SPINDLE_MAX_RPM"), settings,
        QStringLiteral("process/spindleMaxRpm"), document,
        QStringLiteral("spindle.max_rpm"), 24000, 1, 60000);
    if (minRpm >= maxRpm)
    {
        qWarning().noquote() << "[config] spindle 转速范围倒置，采用内置默认";
        minRpm = 0;
        maxRpm = 24000;
    }
    const int rpm = ConfigLoader::resolveInt(
        QStringLiteral("SANDING_SPINDLE_RPM"), settings,
        QStringLiteral("process/spindleRpm"), document,
        QStringLiteral("spindle.rpm"), qBound(minRpm, 6000, maxRpm), minRpm, maxRpm);

    if (!pathType.isEmpty() && pathType.size() <= 32)
        m_pathType = pathType;
    else
        qWarning().noquote() << "[config] sanding.path_type 非法，保留原值";
    m_toolDiameter = toolDiameter;
    m_overlapRatio = overlap;
    m_pathSpacing = spacing;
    m_sandingSpeed = speed;
    m_toolTiltAngle = tilt;
    m_normalOffset = offset;
    m_maxForce = maxForce;
    m_targetForce = targetForce;
    m_spindleSpeed = rpm;

    emit pathTypeChanged();
    emit toolDiameterChanged();
    emit overlapRatioChanged();
    emit pathSpacingChanged();
    emit sandingSpeedChanged();
    emit toolTiltAngleChanged();
    emit normalOffsetChanged();
    emit maxForceChanged();
    emit targetForceChanged();
    emit spindleSpeedChanged();
}

/** @brief 获取路径类型 */
QString PlanningController::pathType() const      { return m_pathType; }
/** @brief 获取磨头直径 */
double  PlanningController::toolDiameter() const  { return m_toolDiameter; }
/** @brief 获取重叠率 */
double  PlanningController::overlapRatio() const  { return m_overlapRatio; }
/** @brief 获取路径间距 */
double  PlanningController::pathSpacing() const   { return m_pathSpacing; }
/** @brief 获取目标力 */
double  PlanningController::targetForce() const   { return m_targetForce; }
/** @brief 获取最大力 */
double  PlanningController::maxForce() const      { return m_maxForce; }
/** @brief 获取打磨速度 */
double  PlanningController::sandingSpeed() const  { return m_sandingSpeed; }
/** @brief 获取主轴转速 */
double  PlanningController::spindleSpeed() const  { return m_spindleSpeed; }
/** @brief 获取工具倾角 */
double  PlanningController::toolTiltAngle() const { return m_toolTiltAngle; }
/** @brief 获取法向偏置 */
double  PlanningController::normalOffset() const  { return m_normalOffset; }
/** @brief 获取轨迹点数 */
int     PlanningController::trajectoryPoints() const { return m_trajectoryPoints; }
/** @brief 获取预计时间 */
double  PlanningController::estimatedTimeSec() const { return m_estimatedTimeSec; }
/** @brief 获取路径长度 */
double  PlanningController::pathLengthM() const      { return m_pathLengthM; }

/** @brief 设置路径类型（字母、数字、下划线、连字符，最长 32） */
void PlanningController::setPathType(const QString &t)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_-]{1,32}$"));
    if (!pattern.match(t).hasMatch())
    {
        emit planningError(QStringLiteral("INVALID_PATH_TYPE"),
                           QStringLiteral("路径类型只允许字母、数字、下划线与连字符"));
        return;
    }
    if (m_pathType != t) { m_pathType = t; emit pathTypeChanged(); }
}
/** @brief 设置磨头直径（1-500 mm） */
void PlanningController::setToolDiameter(double d)
{
    if (!std::isfinite(d) || d < 1.0 || d > 500.0)
    {
        emit planningError(QStringLiteral("INVALID_TOOL_DIAMETER"), QStringLiteral("磨头直径必须在 1-500 mm"));
        return;
    }
    if (m_toolDiameter != d) { m_toolDiameter = d; emit toolDiameterChanged(); }
}
/** @brief 设置重叠率（0-95 %） */
void PlanningController::setOverlapRatio(double r)
{
    if (!std::isfinite(r) || r < 0.0 || r > 95.0)
    {
        emit planningError(QStringLiteral("INVALID_OVERLAP"), QStringLiteral("重叠率必须在 0-95%"));
        return;
    }
    if (m_overlapRatio != r) { m_overlapRatio = r; emit overlapRatioChanged(); }
}
/** @brief 设置路径间距（0-500 mm） */
void PlanningController::setPathSpacing(double s)
{
    if (!std::isfinite(s) || s < 0.0 || s > 500.0)
    {
        emit planningError(QStringLiteral("INVALID_PATH_SPACING"), QStringLiteral("路径间距必须在 0-500 mm"));
        return;
    }
    if (m_pathSpacing != s) { m_pathSpacing = s; emit pathSpacingChanged(); }
}
/** @brief 设置目标力（0 至最大力） */
void PlanningController::setTargetForce(double f)
{
    if (!std::isfinite(f) || f < 0.0 || f > m_maxForce)
    {
        emit planningError(QStringLiteral("INVALID_TARGET_FORCE"), QStringLiteral("目标力必须在 0 与最大力之间"));
        return;
    }
    if (m_targetForce != f) { m_targetForce = f; emit targetForceChanged(); }
}
/** @brief 设置最大力（0-1000 N） */
void PlanningController::setMaxForce(double f)
{
    if (!std::isfinite(f) || f <= 0.0 || f > 1000.0)
    {
        emit planningError(QStringLiteral("INVALID_MAX_FORCE"), QStringLiteral("最大力必须为 0-1000 N"));
        return;
    }
    if (m_maxForce == f)
        return;
    m_maxForce = f;
    if (m_targetForce > m_maxForce)
    {
        m_targetForce = m_maxForce;
        emit targetForceChanged();
    }
    emit maxForceChanged();
}
/** @brief 设置打磨速度（0.1-2000 mm/s） */
void PlanningController::setSandingSpeed(double v)
{
    if (!std::isfinite(v) || v < 0.1 || v > 2000.0)
    {
        emit planningError(QStringLiteral("INVALID_SANDING_SPEED"), QStringLiteral("打磨速度必须在 0.1-2000 mm/s"));
        return;
    }
    if (m_sandingSpeed != v) { m_sandingSpeed = v; emit sandingSpeedChanged(); }
}
/** @brief 设置主轴转速（0-60000 rpm） */
void PlanningController::setSpindleSpeed(double rpm)
{
    if (!std::isfinite(rpm) || rpm < 0.0 || rpm > 60000.0)
    {
        emit planningError(QStringLiteral("INVALID_SPINDLE_SPEED"), QStringLiteral("主轴转速必须在 0-60000 rpm"));
        return;
    }
    if (m_spindleSpeed != rpm) { m_spindleSpeed = rpm; emit spindleSpeedChanged(); }
}
/** @brief 设置工具倾角（-90 至 90 度） */
void PlanningController::setToolTiltAngle(double a)
{
    if (!std::isfinite(a) || a < -90.0 || a > 90.0)
    {
        emit planningError(QStringLiteral("INVALID_TILT"), QStringLiteral("工具倾角必须在 -90 至 90 度"));
        return;
    }
    if (m_toolTiltAngle != a) { m_toolTiltAngle = a; emit toolTiltAngleChanged(); }
}
/** @brief 设置法向偏置（-100 至 100 mm） */
void PlanningController::setNormalOffset(double o)
{
    if (!std::isfinite(o) || o < -100.0 || o > 100.0)
    {
        emit planningError(QStringLiteral("INVALID_NORMAL_OFFSET"), QStringLiteral("法向偏置必须在 -100 至 100 mm"));
        return;
    }
    if (m_normalOffset != o) { m_normalOffset = o; emit normalOffsetChanged(); }
}

/** @brief 生成打磨轨迹，计算轨迹点数、路径长度和预计时间（演示） */
void PlanningController::generateTrajectory() {
    m_trajectoryPoints = 1200; m_pathLengthM = 12.6; m_estimatedTimeSec = 522.0;
    emit trajectoryPointsChanged(); emit pathLengthMChanged(); emit estimatedTimeSecChanged();
    emit trajectoryGenerated();
}

/** @brief 清除轨迹 */
void PlanningController::clearTrajectory() {
    m_trajectoryPoints = 0; m_pathLengthM = 0.0; m_estimatedTimeSec = 0.0;
    emit trajectoryPointsChanged(); emit pathLengthMChanged(); emit estimatedTimeSecChanged();
}

} // namespace sanding_ui
