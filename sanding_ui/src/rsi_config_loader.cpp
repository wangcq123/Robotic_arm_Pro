/**
 * @file rsi_config_loader.cpp
 * @brief RSI 设备配置读取实现。
 */
#include "sanding_ui/rsi_config_loader.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

#include <yaml-cpp/yaml.h>

#include <cmath>
#include <cstddef>

namespace sanding_ui
{
    namespace
    {
        bool readAxisLimit(const YAML::Node &node, AxisLimit &limit)
        {
            if (!node || !node.IsMap())
                return false;
            limit.minPosition = node["min"].as<double>(0.0);
            limit.maxPosition = node["max"].as<double>(0.0);
            limit.maxVelocity = node["max_velocity"].as<double>(0.0);
            limit.maxAcceleration = node["max_acceleration"].as<double>(0.0);
            limit.maxJerk = node["max_jerk"].as<double>(0.0);
            limit.valid = limit.maxPosition > limit.minPosition
                       && limit.maxVelocity > 0.0 && limit.maxAcceleration > 0.0;
            return true;
        }
    } // namespace

    QString RsiConfigLoader::defaultDeviceConfigPath()
    {
        const QStringList candidates = {
            QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("../config/device.yaml")),
            QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("config/device.yaml")),
            QDir::current().absoluteFilePath(QStringLiteral("build/config/device.yaml")),
            QDir::current().absoluteFilePath(QStringLiteral("config/device.yaml")),
        };
        for (const QString &candidate : candidates)
        {
            if (QFileInfo::exists(candidate))
                return candidate;
        }
        return QString();
    }

    bool RsiConfigLoader::load(const QString &path, RsiConfig &config, MotionLimits &limits,
                               TrajectoryConfig &trajectoryConfig, QString &error)
    {
        if (path.isEmpty())
        {
            error = QStringLiteral("未找到 device.yaml");
            return false;
        }
        try
        {
            const YAML::Node root = YAML::LoadFile(path.toStdString());
            const YAML::Node rsi = root["rsi"];
            if (!rsi || !rsi.IsMap())
            {
                error = QStringLiteral("device.yaml 缺少 rsi 段");
                return false;
            }
            config.enabled = rsi["enabled"].as<bool>(false);
            config.profileName = QString::fromStdString(rsi["profile_name"].as<std::string>(""));
            config.protocolVersion = QString::fromStdString(rsi["protocol_version"].as<std::string>(""));
            config.bindAddress = QString::fromStdString(rsi["bind_address"].as<std::string>("0.0.0.0"));
            config.bindPort = static_cast<quint16>(rsi["bind_port"].as<int>(0));
            config.peerAddress = QString::fromStdString(rsi["peer_address"].as<std::string>(""));
            config.peerPort = static_cast<quint16>(rsi["peer_port"].as<int>(0));
            config.cycleMs = rsi["cycle_ms"].as<int>(4);
            config.feedbackTimeoutMs = rsi["feedback_timeout_ms"].as<int>(100);
            config.permitTimeoutMs = rsi["permit_timeout_ms"].as<int>(500);
            config.stopConfirmTimeoutMs = rsi["stop_confirm_timeout_ms"].as<int>(2000);
            config.maxMessageBytes = rsi["max_message_bytes"].as<int>(65536);
            config.sessionId = rsi["session_id"].as<unsigned long long>(0);
            const QString mode = QString::fromStdString(rsi["correction_mode"].as<std::string>("relative"));
            config.correctionMode = (mode == QStringLiteral("absolute"))
                                        ? RsiCorrectionMode::Absolute
                                        : RsiCorrectionMode::Relative;
            config.robotModel = QString::fromStdString(rsi["robot_model"].as<std::string>(""));
            config.profileHash = QString::fromStdString(rsi["profile_hash"].as<std::string>(""));

            if (const YAML::Node traj = rsi["trajectory"])
            {
                trajectoryConfig.maxPoints = traj["max_points"].as<int>(trajectoryConfig.maxPoints);
                trajectoryConfig.maxDurationSec = traj["max_duration_sec"].as<double>(trajectoryConfig.maxDurationSec);
                trajectoryConfig.startTolerance = traj["start_tolerance"].as<double>(trajectoryConfig.startTolerance);
                trajectoryConfig.interpolationCheckSamples =
                    traj["interpolation_check_samples"].as<int>(trajectoryConfig.interpolationCheckSamples);
            }

            if (root["robot"] && root["robot"]["manual_control"])
            {
                const YAML::Node manual = root["robot"]["manual_control"];
                config.manualStepDeg = manual["step_deg"].as<double>(config.manualStepDeg);
                config.manualStepDurationMs = manual["step_duration_ms"].as<int>(config.manualStepDurationMs);
                config.manualStepMaxVelocityDegS =
                    manual["max_velocity_deg_s"].as<double>(config.manualStepMaxVelocityDegS);
                config.manualStepMaxAccelerationDegS2 =
                    manual["max_acceleration_deg_s2"].as<double>(config.manualStepMaxAccelerationDegS2);
                if (!std::isfinite(config.manualStepDeg) || config.manualStepDeg < 0.01
                    || config.manualStepDeg > 30.0
                    || config.manualStepDurationMs < 100 || config.manualStepDurationMs > 10000
                    || !std::isfinite(config.manualStepMaxVelocityDegS)
                    || config.manualStepMaxVelocityDegS < 0.001
                    || config.manualStepMaxVelocityDegS > 1000.0
                    || !std::isfinite(config.manualStepMaxAccelerationDegS2)
                    || config.manualStepMaxAccelerationDegS2 < 0.001
                    || config.manualStepMaxAccelerationDegS2 > 5000.0)
                {
                    error = QStringLiteral("robot.manual_control 参数越界");
                    return false;
                }
            }

            const YAML::Node axis = rsi["limits"]["axis"];
            if (axis && axis.IsSequence())
            {
                for (std::size_t i = 0; i < axis.size() && i < static_cast<std::size_t>(kJointCount); ++i)
                    readAxisLimit(axis[i], limits.axis[i]);
            }
        }
        catch (const std::exception &e)
        {
            error = QStringLiteral("解析 device.yaml 失败：%1").arg(QString::fromUtf8(e.what()));
            return false;
        }
        error.clear();
        return true;
    }

} // namespace sanding_ui
