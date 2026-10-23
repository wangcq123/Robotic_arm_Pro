/**
 * @file config_loader.cpp
 * @brief 统一配置加载实现。
 */
#include "sanding_ui/config_loader.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStringList>
#include <QVariant>
#include <QtGlobal>
#include <QDebug>

#include <yaml-cpp/yaml.h>

#include <cmath>
#include <string>

namespace sanding_ui
{
    namespace
    {
        constexpr qint64 kMaxConfigBytes = 1024 * 1024; // 配置文件上限 1 MiB

        void logConfigWarning(const QString &message)
        {
            qWarning().noquote() << QStringLiteral("[config]") << message;
        }

        YAML::Node resolveNode(const YAML::Node &node, const QStringList &parts, int index)
        {
            if (index >= parts.size())
                return node;
            if (!node.IsMap())
                return YAML::Node(YAML::NodeType::Undefined);
            // 必须使用 const operator[]：非 const 版本会向共享节点插入缺失键，
            // 且对 Node 赋值会改写共享的根节点，导致后续字段全部解析失败。
            const YAML::Node child = node[parts.at(index).toStdString()];
            if (!child || child.IsNull())
                return YAML::Node(YAML::NodeType::Undefined);
            return resolveNode(child, parts, index + 1);
        }

        YAML::Node resolveNode(const YAML::Node &root, const QString &dottedKey)
        {
            const QStringList parts = dottedKey.split(QLatin1Char('.'), Qt::SkipEmptyParts);
            return resolveNode(root, parts, 0);
        }

        bool parseBoolText(const QString &text, bool &value)
        {
            const QString normalized = text.trimmed().toLower();
            if (normalized == QStringLiteral("1") || normalized == QStringLiteral("true")
                || normalized == QStringLiteral("yes") || normalized == QStringLiteral("on"))
            {
                value = true;
                return true;
            }
            if (normalized == QStringLiteral("0") || normalized == QStringLiteral("false")
                || normalized == QStringLiteral("no") || normalized == QStringLiteral("off"))
            {
                value = false;
                return true;
            }
            return false;
        }

        QString envValue(const QString &name, bool &present)
        {
            present = !name.isEmpty() && qEnvironmentVariableIsSet(name.toUtf8().constData());
            return present ? qEnvironmentVariable(name.toUtf8().constData()) : QString();
        }
    } // namespace

    struct ConfigDocument::Impl
    {
        YAML::Node root;
        bool loaded = false;
    };

    ConfigDocument::ConfigDocument() : m_impl(std::make_shared<Impl>()) {}
    ConfigDocument::~ConfigDocument() = default;

    bool ConfigDocument::loadFile(const QString &path, QString *error)
    {
        m_impl->loaded = false;
        m_impl->root = YAML::Node();
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
        {
            if (error)
                *error = QStringLiteral("无法打开配置文件 %1").arg(QFileInfo(path).fileName());
            return false;
        }
        if (file.size() > kMaxConfigBytes)
        {
            if (error)
                *error = QStringLiteral("配置文件 %1 超过大小上限").arg(QFileInfo(path).fileName());
            return false;
        }
        return loadData(file.readAll(), error);
    }

    bool ConfigDocument::loadData(const QByteArray &data, QString *error)
    {
        m_impl->loaded = false;
        m_impl->root = YAML::Node();
        if (data.size() > kMaxConfigBytes)
        {
            if (error)
                *error = QStringLiteral("配置内容超过大小上限");
            return false;
        }
        try
        {
            m_impl->root = YAML::Load(std::string(data.constData(), static_cast<std::size_t>(data.size())));
            m_impl->loaded = true;
            return true;
        }
        catch (const std::exception &e)
        {
            if (error)
                *error = QStringLiteral("解析配置失败：%1").arg(QString::fromUtf8(e.what()));
            return false;
        }
    }

    bool ConfigDocument::isLoaded() const
    {
        return m_impl && m_impl->loaded;
    }

    bool ConfigDocument::contains(const QString &dottedKey) const
    {
        if (!isLoaded())
            return false;
        const YAML::Node node = resolveNode(m_impl->root, dottedKey);
        return static_cast<bool>(node);
    }

    QString ConfigDocument::stringValue(const QString &dottedKey, const QString &fallback) const
    {
        if (!isLoaded())
            return fallback;
        const YAML::Node node = resolveNode(m_impl->root, dottedKey);
        if (!node)
            return fallback;
        if (!node.IsScalar())
        {
            logConfigWarning(QStringLiteral("字段 %1 不是标量，采用安全默认").arg(dottedKey));
            return fallback;
        }
        try
        {
            return QString::fromStdString(node.as<std::string>());
        }
        catch (const std::exception &)
        {
            logConfigWarning(QStringLiteral("字段 %1 无法解析为字符串，采用安全默认").arg(dottedKey));
            return fallback;
        }
    }

    int ConfigDocument::intValue(const QString &dottedKey, int fallback, int minValue,
                                 int maxValue, bool *valid) const
    {
        if (valid)
            *valid = true;
        if (!isLoaded())
            return fallback;
        const YAML::Node node = resolveNode(m_impl->root, dottedKey);
        if (!node)
            return fallback;
        try
        {
            const long long parsed = node.as<long long>();
            if (parsed < minValue || parsed > maxValue)
            {
                if (valid)
                    *valid = false;
                logConfigWarning(QStringLiteral("字段 %1 超出允许范围 [%2, %3]，采用安全默认")
                                     .arg(dottedKey).arg(minValue).arg(maxValue));
                return fallback;
            }
            return static_cast<int>(parsed);
        }
        catch (const std::exception &)
        {
            if (valid)
                *valid = false;
            logConfigWarning(QStringLiteral("字段 %1 不是有效整数，采用安全默认").arg(dottedKey));
            return fallback;
        }
    }

    double ConfigDocument::doubleValue(const QString &dottedKey, double fallback,
                                       double minValue, double maxValue, bool *valid) const
    {
        if (valid)
            *valid = true;
        if (!isLoaded())
            return fallback;
        const YAML::Node node = resolveNode(m_impl->root, dottedKey);
        if (!node)
            return fallback;
        try
        {
            const double parsed = node.as<double>();
            if (!std::isfinite(parsed) || parsed < minValue || parsed > maxValue)
            {
                if (valid)
                    *valid = false;
                logConfigWarning(QStringLiteral("字段 %1 超出允许范围，采用安全默认").arg(dottedKey));
                return fallback;
            }
            return parsed;
        }
        catch (const std::exception &)
        {
            if (valid)
                *valid = false;
            logConfigWarning(QStringLiteral("字段 %1 不是有效数值，采用安全默认").arg(dottedKey));
            return fallback;
        }
    }

    bool ConfigDocument::boolValue(const QString &dottedKey, bool fallback) const
    {
        if (!isLoaded())
            return fallback;
        const YAML::Node node = resolveNode(m_impl->root, dottedKey);
        if (!node)
            return fallback;
        try
        {
            return node.as<bool>();
        }
        catch (const std::exception &)
        {
            logConfigWarning(QStringLiteral("字段 %1 不是有效布尔值，采用安全默认").arg(dottedKey));
            return fallback;
        }
    }

    int ConfigDocument::sequenceSize(const QString &dottedKey) const
    {
        if (!isLoaded())
            return 0;
        const YAML::Node node = resolveNode(m_impl->root, dottedKey);
        return node && node.IsSequence() ? static_cast<int>(node.size()) : 0;
    }

    ConfigDocument ConfigDocument::sequenceItem(const QString &dottedKey, int index) const
    {
        ConfigDocument item;
        if (!isLoaded() || index < 0)
            return item;
        const YAML::Node node = resolveNode(m_impl->root, dottedKey);
        if (!node || !node.IsSequence() || index >= static_cast<int>(node.size()))
            return item;
        item.m_impl->root = node[static_cast<std::size_t>(index)];
        item.m_impl->loaded = true;
        return item;
    }

    QString ConfigLoader::findConfigFile(const QString &fileName)
    {
        if (fileName.isEmpty())
            return QString();

        QStringList candidates;
        const QString envDir = qEnvironmentVariable("SANDING_CONFIG_DIR");
        if (!envDir.isEmpty())
            candidates.append(QDir(envDir).filePath(fileName));

        const QDir appDir(QCoreApplication::applicationDirPath());
        candidates.append(appDir.filePath(QStringLiteral("../config/") + fileName));
        candidates.append(appDir.filePath(QStringLiteral("config/") + fileName));
        candidates.append(appDir.filePath(QStringLiteral("../share/sanding_ui/config/") + fileName));
        candidates.append(QDir::current().absoluteFilePath(QStringLiteral("build/config/") + fileName));
        candidates.append(QDir::current().absoluteFilePath(QStringLiteral("config/") + fileName));

        for (const QString &candidate : candidates)
        {
            if (QFileInfo(candidate).isFile())
                return QFileInfo(candidate).absoluteFilePath();
        }
        return QString();
    }

    ConfigDocument ConfigLoader::load(const QString &fileName, QString *error,
                                      QString *resolvedPath)
    {
        ConfigDocument document;
        if (resolvedPath)
            resolvedPath->clear();
        const QString path = findConfigFile(fileName);
        if (path.isEmpty())
        {
            if (error)
                *error = QStringLiteral("未找到配置文件 %1").arg(fileName);
            return document;
        }
        if (resolvedPath)
            *resolvedPath = path;
        document.loadFile(path, error);
        return document;
    }

    QString ConfigLoader::resolveString(const QString &envName, const QSettings &settings,
                                        const QString &settingsKey, const ConfigDocument &document,
                                        const QString &yamlKey, const QString &fallback,
                                        QString *source)
    {
        bool envPresent = false;
        const QString envText = envValue(envName, envPresent);
        if (envPresent)
        {
            const QString trimmed = envText.trimmed();
            if (!trimmed.isEmpty())
            {
                if (source)
                    *source = QStringLiteral("env:") + envName;
                return trimmed;
            }
            logConfigWarning(QStringLiteral("环境变量 %1 为空，采用安全默认").arg(envName));
            if (source)
                *source = QStringLiteral("default");
            return fallback;
        }

        if (!settingsKey.isEmpty() && settings.contains(settingsKey))
        {
            const QString text = settings.value(settingsKey).toString().trimmed();
            if (!text.isEmpty())
            {
                if (source)
                    *source = QStringLiteral("settings:") + settingsKey;
                return text;
            }
            logConfigWarning(QStringLiteral("QSettings %1 为空，采用安全默认").arg(settingsKey));
            if (source)
                *source = QStringLiteral("default");
            return fallback;
        }

        if (document.isLoaded() && document.contains(yamlKey))
        {
            const QString text = document.stringValue(yamlKey, QString());
            if (!text.isEmpty())
            {
                if (source)
                    *source = QStringLiteral("yaml:") + yamlKey;
                return text;
            }
            logConfigWarning(QStringLiteral("YAML 字段 %1 为空，采用安全默认").arg(yamlKey));
            if (source)
                *source = QStringLiteral("default");
            return fallback;
        }

        if (source)
            *source = QStringLiteral("default");
        return fallback;
    }

    QString ConfigLoader::resolveOptionalString(const QString &envName, const QSettings &settings,
                                                const QString &settingsKey,
                                                const ConfigDocument &document,
                                                const QString &yamlKey, QString *source)
    {
        bool envPresent = false;
        const QString envText = envValue(envName, envPresent);
        if (envPresent && !envText.trimmed().isEmpty())
        {
            if (source)
                *source = QStringLiteral("env:") + envName;
            return envText.trimmed();
        }
        if (!settingsKey.isEmpty() && settings.contains(settingsKey))
        {
            if (source)
                *source = QStringLiteral("settings:") + settingsKey;
            return settings.value(settingsKey).toString().trimmed();
        }
        if (document.isLoaded() && document.contains(yamlKey))
        {
            if (source)
                *source = QStringLiteral("yaml:") + yamlKey;
            return document.stringValue(yamlKey, QString()).trimmed();
        }
        if (source)
            *source = QStringLiteral("default");
        return QString();
    }

    int ConfigLoader::resolveInt(const QString &envName, const QSettings &settings,
                                 const QString &settingsKey, const ConfigDocument &document,
                                 const QString &yamlKey, int fallback, int minValue,
                                 int maxValue, QString *source)
    {
        bool envPresent = false;
        const QString envText = envValue(envName, envPresent);
        if (envPresent)
        {
            bool ok = false;
            const int value = envText.trimmed().toInt(&ok);
            if (ok && value >= minValue && value <= maxValue)
            {
                if (source)
                    *source = QStringLiteral("env:") + envName;
                return value;
            }
            logConfigWarning(QStringLiteral("环境变量 %1 非法，采用安全默认").arg(envName));
            if (source)
                *source = QStringLiteral("default");
            return fallback;
        }

        if (!settingsKey.isEmpty() && settings.contains(settingsKey))
        {
            bool ok = false;
            const int value = settings.value(settingsKey).toInt(&ok);
            if (ok && value >= minValue && value <= maxValue)
            {
                if (source)
                    *source = QStringLiteral("settings:") + settingsKey;
                return value;
            }
            logConfigWarning(QStringLiteral("QSettings %1 非法，采用安全默认").arg(settingsKey));
            if (source)
                *source = QStringLiteral("default");
            return fallback;
        }

        if (document.isLoaded() && document.contains(yamlKey))
        {
            bool valid = true;
            const int value = document.intValue(yamlKey, fallback, minValue, maxValue, &valid);
            if (valid)
            {
                if (source)
                    *source = QStringLiteral("yaml:") + yamlKey;
                return value;
            }
            if (source)
                *source = QStringLiteral("default");
            return fallback;
        }

        if (source)
            *source = QStringLiteral("default");
        return fallback;
    }

    double ConfigLoader::resolveDouble(const QString &envName, const QSettings &settings,
                                       const QString &settingsKey, const ConfigDocument &document,
                                       const QString &yamlKey, double fallback, double minValue,
                                       double maxValue, QString *source)
    {
        bool envPresent = false;
        const QString envText = envValue(envName, envPresent);
        if (envPresent)
        {
            bool ok = false;
            const double value = envText.trimmed().toDouble(&ok);
            if (ok && std::isfinite(value) && value >= minValue && value <= maxValue)
            {
                if (source)
                    *source = QStringLiteral("env:") + envName;
                return value;
            }
            logConfigWarning(QStringLiteral("环境变量 %1 非法，采用安全默认").arg(envName));
            if (source)
                *source = QStringLiteral("default");
            return fallback;
        }

        if (!settingsKey.isEmpty() && settings.contains(settingsKey))
        {
            bool ok = false;
            const double value = settings.value(settingsKey).toDouble(&ok);
            if (ok && std::isfinite(value) && value >= minValue && value <= maxValue)
            {
                if (source)
                    *source = QStringLiteral("settings:") + settingsKey;
                return value;
            }
            logConfigWarning(QStringLiteral("QSettings %1 非法，采用安全默认").arg(settingsKey));
            if (source)
                *source = QStringLiteral("default");
            return fallback;
        }

        if (document.isLoaded() && document.contains(yamlKey))
        {
            bool valid = true;
            const double value = document.doubleValue(yamlKey, fallback, minValue, maxValue, &valid);
            if (valid)
            {
                if (source)
                    *source = QStringLiteral("yaml:") + yamlKey;
                return value;
            }
            if (source)
                *source = QStringLiteral("default");
            return fallback;
        }

        if (source)
            *source = QStringLiteral("default");
        return fallback;
    }

    bool ConfigLoader::resolveBool(const QString &envName, const QSettings &settings,
                                   const QString &settingsKey, const ConfigDocument &document,
                                   const QString &yamlKey, bool fallback, QString *source)
    {
        bool envPresent = false;
        const QString envText = envValue(envName, envPresent);
        if (envPresent)
        {
            bool parsed = false;
            bool value = fallback;
            if (parseBoolText(envText, value))
            {
                if (source)
                    *source = QStringLiteral("env:") + envName;
                return value;
            }
            logConfigWarning(QStringLiteral("环境变量 %1 非法，采用安全默认").arg(envName));
            if (source)
                *source = QStringLiteral("default");
            return fallback;
        }

        if (!settingsKey.isEmpty() && settings.contains(settingsKey))
        {
            bool parsed = false;
            bool value = fallback;
            if (parseBoolText(settings.value(settingsKey).toString(), value))
            {
                if (source)
                    *source = QStringLiteral("settings:") + settingsKey;
                return value;
            }
            logConfigWarning(QStringLiteral("QSettings %1 非法，采用安全默认").arg(settingsKey));
            if (source)
                *source = QStringLiteral("default");
            return fallback;
        }

        if (document.isLoaded() && document.contains(yamlKey))
        {
            if (source)
                *source = QStringLiteral("yaml:") + yamlKey;
            return document.boolValue(yamlKey, fallback);
        }

        if (source)
            *source = QStringLiteral("default");
        return fallback;
    }

    bool ConfigLoader::isSafeName(const QString &name, int maxLength)
    {
        if (name.isEmpty() || maxLength <= 0 || name.size() > maxLength)
            return false;
        static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_-]+$"));
        return pattern.match(name).hasMatch();
    }

    QString ConfigLoader::safeNameError(const QString &label)
    {
        return QStringLiteral("%1只允许字母、数字、下划线与连字符，长度 1-64 字符").arg(label);
    }

} // namespace sanding_ui
