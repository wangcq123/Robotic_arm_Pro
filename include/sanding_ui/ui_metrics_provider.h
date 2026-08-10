#ifndef UI_METRICS_PROVIDER_H
#define UI_METRICS_PROVIDER_H

/**
 * @file ui_metrics_provider.h
 * @brief UI度量单例 — 响应式缩放计算
 */
#include <QObject>
#include <QQmlEngine>
#include <QJSEngine>

/**
 * @brief UI 度量提供者类（QML 单例）
 *
 * 提供响应式布局的缩放计算，包括：
 * - 设计基准分辨率（1280×800）
 * - 统一缩放比例计算（uiScale）
 * - 缩放范围限制（0.75～1.6）
 * - scaled() 便捷缩放函数
 */
class UiMetricsProvider : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int designWidth  READ designWidth  CONSTANT)
    Q_PROPERTY(int designHeight READ designHeight CONSTANT)
    Q_PROPERTY(qreal minScale READ minScale CONSTANT)
    Q_PROPERTY(qreal maxScale READ maxScale CONSTANT)
    Q_PROPERTY(qreal uiScale READ uiScale WRITE setUiScale NOTIFY uiScaleChanged)

public:
    explicit UiMetricsProvider(QObject *parent = nullptr) : QObject(parent) {}

    int designWidth()  const { return 1280; }
    int designHeight() const { return 800; }
    qreal minScale() const { return 0.75; }
    qreal maxScale() const { return 1.6; }
    qreal uiScale() const { return m_uiScale; }
    void setUiScale(qreal s) { if (m_uiScale != s) { m_uiScale = s; emit uiScaleChanged(); } }

    Q_INVOKABLE qreal scaled(qreal v) const { return v * m_uiScale; }
    Q_INVOKABLE qreal computeScale(qreal w, qreal h) const {
        return qMax(minScale(), qMin(maxScale(), qMin(w / designWidth(), h / designHeight())));
    }

    static QObject *create(QQmlEngine *, QJSEngine *) {
        auto *p = new UiMetricsProvider();
        p->setUiScale(1.0);
        return p;
    }

signals:
    void uiScaleChanged();

private:
    qreal m_uiScale = 1.0;
};

#endif
