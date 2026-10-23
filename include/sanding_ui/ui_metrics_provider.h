#ifndef UI_METRICS_PROVIDER_H
#define UI_METRICS_PROVIDER_H

/**
 * @file ui_metrics_provider.h
 * @brief UI度量单例 — 响应式缩放计算与 ui.yaml 界面参数。
 */
#include <QObject>
#include <QQmlEngine>
#include <QJSEngine>
#include <QString>

/**
 * @brief UI 度量提供者类（QML 单例）
 *
 * 提供响应式布局的缩放计算，并从 ui.yaml 读取设计基准、缩放范围、
 * 主题名称、字体、点云点大小、轨迹线宽与曲线刷新频率。
 * 配置缺失时回退到内置安全默认，保证离屏测试仍可加载界面。
 */
class UiMetricsProvider : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int designWidth  READ designWidth  NOTIFY configChanged)
    Q_PROPERTY(int designHeight READ designHeight NOTIFY configChanged)
    Q_PROPERTY(qreal minScale READ minScale NOTIFY configChanged)
    Q_PROPERTY(qreal maxScale READ maxScale NOTIFY configChanged)
    Q_PROPERTY(QString themeName READ themeName NOTIFY configChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY configChanged)
    Q_PROPERTY(QString fontFamilyMono READ fontFamilyMono NOTIFY configChanged)
    Q_PROPERTY(qreal pointCloudPointSize READ pointCloudPointSize NOTIFY configChanged)
    Q_PROPERTY(qreal trajectoryLineWidth READ trajectoryLineWidth NOTIFY configChanged)
    Q_PROPERTY(int curveRefreshHz READ curveRefreshHz NOTIFY configChanged)
    Q_PROPERTY(QString configPath READ configPath NOTIFY configChanged)
    Q_PROPERTY(qreal uiScale READ uiScale WRITE setUiScale NOTIFY uiScaleChanged)

public:
    explicit UiMetricsProvider(QObject *parent = nullptr);

    int designWidth() const { return m_designWidth; }
    int designHeight() const { return m_designHeight; }
    qreal minScale() const { return m_minScale; }
    qreal maxScale() const { return m_maxScale; }
    QString themeName() const { return m_themeName; }
    QString fontFamily() const { return m_fontFamily; }
    QString fontFamilyMono() const { return m_fontFamilyMono; }
    qreal pointCloudPointSize() const { return m_pointCloudPointSize; }
    qreal trajectoryLineWidth() const { return m_trajectoryLineWidth; }
    int curveRefreshHz() const { return m_curveRefreshHz; }
    QString configPath() const { return m_configPath; }
    qreal uiScale() const { return m_uiScale; }
    void setUiScale(qreal s) { if (m_uiScale != s) { m_uiScale = s; emit uiScaleChanged(); } }

    /** @brief 读取 ui.yaml；path 为空时按统一查找顺序定位 */
    void loadConfiguration(const QString &path = QString());

    Q_INVOKABLE qreal scaled(qreal v) const { return v * m_uiScale; }
    Q_INVOKABLE qreal computeScale(qreal w, qreal h) const {
        return qMax(m_minScale, qMin(m_maxScale, qMin(w / m_designWidth, h / m_designHeight)));
    }

    static QObject *create(QQmlEngine *, QJSEngine *) {
        auto *p = new UiMetricsProvider();
        p->setUiScale(1.0);
        return p;
    }

signals:
    void uiScaleChanged();
    void configChanged();

private:
    int m_designWidth = 1280;
    int m_designHeight = 800;
    qreal m_minScale = 0.75;
    qreal m_maxScale = 1.6;
    QString m_themeName = QStringLiteral("dark");
    QString m_fontFamily = QStringLiteral("HarmonyOS Sans SC");
    QString m_fontFamilyMono = QStringLiteral("JetBrains Mono");
    qreal m_pointCloudPointSize = 2.0;
    qreal m_trajectoryLineWidth = 2.0;
    int m_curveRefreshHz = 20;
    QString m_configPath;
    qreal m_uiScale = 1.0;
};

#endif // UI_METRICS_PROVIDER_H
