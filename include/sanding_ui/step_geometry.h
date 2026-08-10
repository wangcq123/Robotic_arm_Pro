#pragma once

#include <QUrl>
#include <QByteArray>
#include <Qt3DRender/QGeometry>

namespace Qt3DRender {
class QAttribute;
class QBuffer;
}

template<typename T> class QFutureWatcher;

namespace sanding_ui {

struct StepLoadResult
{
    QByteArray vertices;
    QString error;
    int triangleCount = 0;
    bool fromCache = false;
};

class StepGeometry : public Qt3DRender::QGeometry
{
    Q_OBJECT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorStringChanged)
    Q_PROPERTY(int triangleCount READ triangleCount NOTIFY triangleCountChanged)

public:
    explicit StepGeometry(Qt3DCore::QNode *parent = nullptr);

    QUrl source() const { return source_; }
    bool ready() const { return ready_; }
    bool loading() const { return loading_; }
    QString errorString() const { return errorString_; }
    int triangleCount() const { return triangleCount_; }

public slots:
    void setSource(const QUrl &source);

signals:
    void sourceChanged();
    void readyChanged();
    void loadingChanged();
    void errorStringChanged();
    void triangleCountChanged();

private:
    void load();
    void applyLoadResult(const StepLoadResult &result);
    void setError(const QString &message);

    QUrl source_;
    bool ready_ = false;
    bool loading_ = false;
    QString errorString_;
    int triangleCount_ = 0;
    Qt3DRender::QBuffer *vertexBuffer_ = nullptr;
    Qt3DRender::QAttribute *positionAttribute_ = nullptr;
    Qt3DRender::QAttribute *normalAttribute_ = nullptr;
    QFutureWatcher<StepLoadResult> *loadWatcher_ = nullptr;
};

} // namespace sanding_ui
