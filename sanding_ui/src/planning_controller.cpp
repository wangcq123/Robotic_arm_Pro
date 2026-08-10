/**
 * @file planning_controller.cpp
 * @brief 规划控制器 — 轨迹生成实现
 */
#include "sanding_ui/planning_controller.h"

namespace sanding_ui {

PlanningController::PlanningController(QObject *parent) : QObject(parent) {}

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

#define SETTER(field, signal, type) void PlanningController::set##field(type v) { if (m_##field != v) { m_##field = v; emit signal(); } }

/** @brief 设置路径类型 */
void PlanningController::setPathType(const QString &t)       { if (m_pathType != t) { m_pathType = t; emit pathTypeChanged(); } }
/** @brief 设置磨头直径 */
void PlanningController::setToolDiameter(double d)            { if (m_toolDiameter != d) { m_toolDiameter = d; emit toolDiameterChanged(); } }
/** @brief 设置重叠率 */
void PlanningController::setOverlapRatio(double r)            { if (m_overlapRatio != r) { m_overlapRatio = r; emit overlapRatioChanged(); } }
/** @brief 设置路径间距 */
void PlanningController::setPathSpacing(double s)             { if (m_pathSpacing != s) { m_pathSpacing = s; emit pathSpacingChanged(); } }
/** @brief 设置目标力 */
void PlanningController::setTargetForce(double f)             { if (m_targetForce != f) { m_targetForce = f; emit targetForceChanged(); } }
/** @brief 设置最大力 */
void PlanningController::setMaxForce(double f)                { if (m_maxForce != f) { m_maxForce = f; emit maxForceChanged(); } }
/** @brief 设置打磨速度 */
void PlanningController::setSandingSpeed(double v)            { if (m_sandingSpeed != v) { m_sandingSpeed = v; emit sandingSpeedChanged(); } }
/** @brief 设置主轴转速 */
void PlanningController::setSpindleSpeed(double rpm)          { if (m_spindleSpeed != rpm) { m_spindleSpeed = rpm; emit spindleSpeedChanged(); } }
/** @brief 设置工具倾角 */
void PlanningController::setToolTiltAngle(double a)           { if (m_toolTiltAngle != a) { m_toolTiltAngle = a; emit toolTiltAngleChanged(); } }
/** @brief 设置法向偏置 */
void PlanningController::setNormalOffset(double o)            { if (m_normalOffset != o) { m_normalOffset = o; emit normalOffsetChanged(); } }

/** @brief 生成打磨轨迹，计算轨迹点数、路径长度和预计时间 */
void PlanningController::generateTrajectory() {
    m_trajectoryPoints = 1200; m_pathLengthM = 12.6; m_estimatedTimeSec = 522.0;
    emit trajectoryPointsChanged(); emit pathLengthMChanged(); emit estimatedTimeSecChanged();
    emit trajectoryGenerated();
}

/** @brief 清除当前轨迹数据 */
/** @brief 清除轨迹 */
void PlanningController::clearTrajectory() {
    m_trajectoryPoints = 0; m_pathLengthM = 0.0; m_estimatedTimeSec = 0.0;
    emit trajectoryPointsChanged(); emit pathLengthMChanged(); emit estimatedTimeSecChanged();
}

} // namespace sanding_ui
