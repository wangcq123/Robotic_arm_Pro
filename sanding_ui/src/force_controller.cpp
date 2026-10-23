/**
 * @file force_controller.cpp
 * @brief 力控控制器 — 配置加载、零点校准与力值限制。
 */
#include "sanding_ui/force_controller.h"
#include "sanding_ui/config_loader.h"

#include <QDebug>
#include <QHostAddress>
#include <QSettings>

#include <cmath>

namespace sanding_ui
{

    ForceController::ForceController(QObject *parent) : QObject(parent)
    {
        loadConfiguration();
    }

    void ForceController::loadConfiguration(const QString &path)
    {
        ConfigDocument document;
        if (path.isEmpty())
        {
            document = ConfigLoader::load(QStringLiteral("device.yaml"), nullptr, &m_configPath);
        }
        else
        {
            m_configPath = path;
            QString error;
            if (!document.loadFile(path, &error))
                qWarning().noquote() << "[config] device.yaml:" << error;
        }
        if (!document.isLoaded())
        {
            qWarning().noquote() << "[config] 未读取 force_sensor 段，力控参数保持安全默认";
            return;
        }

        const QSettings settings;
        QString ip = ConfigLoader::resolveString(
            QStringLiteral("SANDING_FORCE_IP"), settings, QStringLiteral("device/force/ip"),
            document, QStringLiteral("force_sensor.ip"), QString());
        ip = ip.trimmed();
        if (!ip.isEmpty())
        {
            QHostAddress address;
            if (!address.setAddress(ip))
            {
                qWarning().noquote() << "[config] force_sensor.ip 非法，力传感器地址保持未配置";
                emit forceError(QStringLiteral("INVALID_FORCE_CONFIG"),
                                QStringLiteral("力传感器地址不是有效的 IPv4/IPv6 地址"));
                ip.clear();
            }
        }
        const int port = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_FORCE_PORT"), settings, QStringLiteral("device/force/port"),
            document, QStringLiteral("force_sensor.port"), 0, 0, 65535);
        const double maxForce = ConfigLoader::resolveDouble(
            QStringLiteral("SANDING_FORCE_MAX_FORCE_N"), settings,
            QStringLiteral("device/force/max_force_n"), document,
            QStringLiteral("force_sensor.max_force_n"), 80.0, 0.001, 1000.0);
        const double defaultTarget = qMin(30.0, maxForce);
        const double targetForce = ConfigLoader::resolveDouble(
            QStringLiteral("SANDING_FORCE_TARGET_FORCE_N"), settings,
            QStringLiteral("device/force/target_force_n"), document,
            QStringLiteral("force_sensor.target_force_n"), defaultTarget, 0.0, maxForce);

        const bool changed = m_sensorIp != ip || m_sensorPort != port
            || m_targetForce != targetForce || m_maxForce != maxForce;
        m_sensorIp = ip;
        m_sensorPort = port;
        m_maxForce = maxForce;
        m_targetForce = targetForce;
        if (changed)
            emit configChanged();
    }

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
    /** @brief 力传感器地址 */
    QString ForceController::sensorIp() const      { return m_sensorIp; }
    /** @brief 力传感器端口 */
    int     ForceController::sensorPort() const    { return m_sensorPort; }

    /** @brief 设置目标力（必须在 [0, maxForce] 内） */
    void ForceController::setTargetForce(double f)
    {
        if (!std::isfinite(f) || f < 0.0 || f > m_maxForce)
        {
            emit forceError(QStringLiteral("INVALID_TARGET_FORCE"),
                            QStringLiteral("目标力必须在 0 与最大力之间"));
            return;
        }
        if (m_targetForce != f) { m_targetForce = f; emit targetForceChanged(); }
    }
    /** @brief 设置最大力（必须为有限正数，且不大于 1000 N） */
    void ForceController::setMaxForce(double f)
    {
        if (!std::isfinite(f) || f <= 0.0 || f > 1000.0)
        {
            emit forceError(QStringLiteral("INVALID_MAX_FORCE"),
                            QStringLiteral("最大力必须为 0-1000 N 之间的有限正数"));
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

    /** @brief 零点校准，清零三轴力值 */
    void ForceController::zeroSensor() {
        m_currentForceX = 0.0; m_currentForceY = 0.0; m_currentForceZ = 0.0; m_zeroed = true;
        emit currentForceChanged(); emit zeroedChanged();
    }

    /** @brief 启动力控 */
    void ForceController::startForceControl() { m_forceState = "ACTIVE"; emit forceStateChanged(); }
    /** @brief 停止力控 */
    void ForceController::stopForceControl()  { m_forceState = "IDLE"; emit forceStateChanged(); }
    /** @brief 连接力传感器（真实通信待接入，本阶段仅维护界面状态） */
    void ForceController::connectSensor()     { m_connected = true; emit connectedChanged(); }
    /** @brief 断开传感器 */
    void ForceController::disconnectSensor()  { m_connected = false; emit connectedChanged(); }

} // namespace sanding_ui
