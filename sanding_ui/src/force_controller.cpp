/**
 * @file force_controller.cpp
 * @brief 力控控制器 — 零点校准实现
 */
#include "sanding_ui/force_controller.h"

namespace sanding_ui {

ForceController::ForceController(QObject *parent) : QObject(parent) {}

/** @brief 获取力控状态 */
QString ForceController::forceState() const    { return m_forceState; }
/** @brief 查询传感器是否连接 */
bool    ForceController::isConnected() const   { return m_connected; }
/** @brief 获取X轴力值 */
double  ForceController::currentForceX() const { return m_currentForceX; }
/** @brief 获取Y轴力值 */
double  ForceController::currentForceY() const { return m_currentForceY; }
/** @brief 获取Z轴力值 */
double  ForceController::currentForceZ() const { return m_currentForceZ; }
/** @brief 获取目标力 */
double  ForceController::targetForce() const   { return m_targetForce; }
/** @brief 获取最大力 */
double  ForceController::maxForce() const      { return m_maxForce; }
/** @brief 查询是否已清零 */
bool    ForceController::isZeroed() const      { return m_zeroed; }

/** @brief 设置目标力 */
void ForceController::setTargetForce(double f) { if (m_targetForce != f) { m_targetForce = f; emit targetForceChanged(); } }
/** @brief 设置最大力 */
void ForceController::setMaxForce(double f)    { if (m_maxForce != f) { m_maxForce = f; emit maxForceChanged(); } }

/** @brief 对力传感器执行零点校准，清零三轴力值 */
/** @brief 零点校准，清零三轴力值 */
void ForceController::zeroSensor() {
    m_currentForceX = 0.0; m_currentForceY = 0.0; m_currentForceZ = 0.0; m_zeroed = true;
    emit currentForceChanged(); emit zeroedChanged();
}

/** @brief 启动力控 */
void ForceController::startForceControl() { m_forceState = "ACTIVE"; emit forceStateChanged(); }
/** @brief 停止力控 */
void ForceController::stopForceControl()  { m_forceState = "IDLE"; emit forceStateChanged(); }
/** @brief 连接力传感器 */
void ForceController::connectSensor()     { m_connected = true; emit connectedChanged(); }
/** @brief 断开传感器 */
void ForceController::disconnectSensor()  { m_connected = false; emit connectedChanged(); }

} // namespace sanding_ui
