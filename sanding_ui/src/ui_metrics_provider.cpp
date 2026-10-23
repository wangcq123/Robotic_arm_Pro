/**
 * @file ui_metrics_provider.cpp
 * @brief ui.yaml 界面参数加载。
 */
#include "sanding_ui/ui_metrics_provider.h"
#include "sanding_ui/config_loader.h"

#include <QDebug>
#include <QFont>
#include <QFontDatabase>
#include <QSettings>
#include <QStringList>

namespace
{
    constexpr int kDefaultDesignWidth = 1280;
    constexpr int kDefaultDesignHeight = 800;
    constexpr qreal kDefaultMinScale = 0.75;
    constexpr qreal kDefaultMaxScale = 1.6;
    constexpr qreal kDefaultPointSize = 2.0;
    constexpr qreal kDefaultTrajectoryWidth = 2.0;
    constexpr int kDefaultRefreshHz = 20;

    QString resolveInstalledFont(const QString &requested,
                                 const QStringList &fallbacks,
                                 QFontDatabase::SystemFont systemFallback)
    {
        static const QStringList installed = QFontDatabase().families();
        const QString trimmed = requested.trimmed();
        if (!trimmed.isEmpty() && installed.contains(trimmed, Qt::CaseInsensitive))
            return trimmed;
        for (const QString &candidate : fallbacks)
        {
            if (installed.contains(candidate, Qt::CaseInsensitive))
                return candidate;
        }
        return QFontDatabase::systemFont(systemFallback).family();
    }
} // namespace

UiMetricsProvider::UiMetricsProvider(QObject *parent) : QObject(parent)
{
    loadConfiguration();
}

void UiMetricsProvider::loadConfiguration(const QString &path)
{
    sanding_ui::ConfigDocument document;
    if (path.isEmpty())
    {
        document = sanding_ui::ConfigLoader::load(QStringLiteral("ui.yaml"), nullptr, &m_configPath);
    }
    else
    {
        m_configPath = path;
        QString error;
        if (!document.loadFile(path, &error))
            qWarning().noquote() << "[config] ui.yaml:" << error;
    }

    if (!document.isLoaded())
    {
        // 原型/离屏环境可能没有 ui.yaml：保留内置默认。
        qWarning().noquote() << "[config] 未读取 ui.yaml，使用内置界面默认值";
        return;
    }

    const QSettings settings;
    int width = sanding_ui::ConfigLoader::resolveInt(
        QStringLiteral("SANDING_UI_DESIGN_WIDTH"), settings,
        QStringLiteral("ui/designWidth"), document, QStringLiteral("designWidth"),
        kDefaultDesignWidth, 640, 7680);
    int height = sanding_ui::ConfigLoader::resolveInt(
        QStringLiteral("SANDING_UI_DESIGN_HEIGHT"), settings,
        QStringLiteral("ui/designHeight"), document, QStringLiteral("designHeight"),
        kDefaultDesignHeight, 480, 4320);
    qreal minScale = sanding_ui::ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_UI_MIN_SCALE"), settings,
        QStringLiteral("ui/minScale"), document, QStringLiteral("minScale"),
        kDefaultMinScale, 0.3, 3.0);
    qreal maxScale = sanding_ui::ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_UI_MAX_SCALE"), settings,
        QStringLiteral("ui/maxScale"), document, QStringLiteral("maxScale"),
        kDefaultMaxScale, 0.3, 3.0);
    if (minScale > maxScale)
    {
        qWarning().noquote() << "[config] ui.yaml 缩放范围倒置，采用内置默认";
        minScale = kDefaultMinScale;
        maxScale = kDefaultMaxScale;
    }

    const QString theme = sanding_ui::ConfigLoader::resolveString(
        QStringLiteral("SANDING_UI_THEME"), settings, QStringLiteral("ui/theme"),
        document, QStringLiteral("theme"), QStringLiteral("dark"));
    const QString requestedUiFont = sanding_ui::ConfigLoader::resolveString(
        QStringLiteral("SANDING_UI_FONT_FAMILY"), settings, QStringLiteral("ui/fontFamily"),
        document, QStringLiteral("fontFamily"), QStringLiteral("HarmonyOS Sans SC"));
    const QString requestedMonoFont = sanding_ui::ConfigLoader::resolveString(
        QStringLiteral("SANDING_UI_FONT_MONO"), settings, QStringLiteral("ui/fontFamilyMono"),
        document, QStringLiteral("fontFamilyMono"), QStringLiteral("JetBrains Mono"));
    const QString font = resolveInstalledFont(
        requestedUiFont,
        {QStringLiteral("HarmonyOS Sans SC"), QStringLiteral("Microsoft YaHei"),
         QStringLiteral("Noto Sans CJK SC"), QStringLiteral("DejaVu Sans")},
        QFontDatabase::GeneralFont);
    const QString monoFont = resolveInstalledFont(
        requestedMonoFont,
        {QStringLiteral("JetBrains Mono"), QStringLiteral("Consolas"),
         QStringLiteral("DejaVu Sans Mono"), QStringLiteral("Noto Sans Mono")},
        QFontDatabase::FixedFont);
    if (font.compare(requestedUiFont, Qt::CaseInsensitive) != 0)
        qWarning().noquote() << "[config] 字体" << requestedUiFont << "不可用，回退为" << font;
    if (monoFont.compare(requestedMonoFont, Qt::CaseInsensitive) != 0)
        qWarning().noquote() << "[config] 等宽字体" << requestedMonoFont << "不可用，回退为" << monoFont;
    const qreal pointSize = sanding_ui::ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_UI_POINT_SIZE"), settings,
        QStringLiteral("ui/pointCloudPointSize"), document,
        QStringLiteral("pointCloudPointSize"), kDefaultPointSize, 1.0, 8.0);
    const qreal trajectoryWidth = sanding_ui::ConfigLoader::resolveDouble(
        QStringLiteral("SANDING_UI_TRAJECTORY_WIDTH"), settings,
        QStringLiteral("ui/trajectoryLineWidth"), document,
        QStringLiteral("trajectoryLineWidth"), kDefaultTrajectoryWidth, 0.5, 10.0);
    const int refreshHz = sanding_ui::ConfigLoader::resolveInt(
        QStringLiteral("SANDING_UI_CURVE_REFRESH_HZ"), settings,
        QStringLiteral("ui/curveRefreshHz"), document, QStringLiteral("curveRefreshHz"),
        kDefaultRefreshHz, 1, 120);

    if (m_designWidth == width && m_designHeight == height && m_minScale == minScale
        && m_maxScale == maxScale && m_themeName == theme && m_fontFamily == font
        && m_fontFamilyMono == monoFont
        && m_pointCloudPointSize == pointSize && m_trajectoryLineWidth == trajectoryWidth
        && m_curveRefreshHz == refreshHz)
    {
        return;
    }

    m_designWidth = width;
    m_designHeight = height;
    m_minScale = minScale;
    m_maxScale = maxScale;
    m_themeName = theme;
    m_fontFamily = font;
    m_fontFamilyMono = monoFont;
    m_pointCloudPointSize = pointSize;
    m_trajectoryLineWidth = trajectoryWidth;
    m_curveRefreshHz = refreshHz;
    emit configChanged();
}
