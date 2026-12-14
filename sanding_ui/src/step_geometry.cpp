#include "sanding_ui/step_geometry.h"

#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Poly_Triangulation.hxx>
#include <STEPControl_Reader.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <QFileInfo>
#include <QDir>
#include <QDebug>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVector3D>
#include <QFutureWatcher>
#include <QMutex>
#include <QMutexLocker>
#include <QtConcurrent/QtConcurrentRun>
#include <Qt3DRender/QAttribute>
#include <Qt3DRender/QBuffer>

namespace sanding_ui {

static constexpr quint32 kStepCacheVersion = 2;
static QMutex stepLoadMutex;

static QString cachePathFor(const QString &sourcePath)
{
    const QByteArray key = QCryptographicHash::hash(QFileInfo(sourcePath).canonicalFilePath().toUtf8(),
                                                     QCryptographicHash::Sha1).toHex();
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                           + QStringLiteral("/step_geometry");
    QDir().mkpath(cacheDir);
    return cacheDir + QLatin1Char('/') + QString::fromLatin1(key) + QStringLiteral(".q3dcache");
}

static bool readGeometryCache(const QString &sourcePath, StepLoadResult &result)
{
    const QFileInfo sourceInfo(sourcePath);
    QFile cache(cachePathFor(sourcePath));
    if (!cache.open(QIODevice::ReadOnly))
        return false;

    QDataStream stream(&cache);
    stream.setByteOrder(QDataStream::LittleEndian);
    QByteArray magic(8, Qt::Uninitialized);
    if (stream.readRawData(magic.data(), magic.size()) != magic.size() || magic != QByteArrayLiteral("Q3DSTEP1"))
        return false;

    quint32 version = 0;
    quint64 sourceSize = 0;
    qint64 sourceModified = 0;
    qint32 triangleCount = 0;
    qint64 vertexBytes = 0;
    stream >> version >> sourceSize >> sourceModified >> triangleCount >> vertexBytes;
    if (version != kStepCacheVersion
            || sourceSize != quint64(sourceInfo.size())
            || sourceModified != sourceInfo.lastModified().toMSecsSinceEpoch()
            || triangleCount <= 0
            || vertexBytes != qint64(triangleCount) * 3 * 6 * qint64(sizeof(float))
            || vertexBytes > cache.bytesAvailable())
        return false;

    result.vertices.resize(int(vertexBytes));
    if (stream.readRawData(result.vertices.data(), int(vertexBytes)) != vertexBytes) {
        result.vertices.clear();
        return false;
    }
    result.triangleCount = triangleCount;
    result.fromCache = true;
    return true;
}

static void writeGeometryCache(const QString &sourcePath, const StepLoadResult &result)
{
    const QFileInfo sourceInfo(sourcePath);
    QSaveFile cache(cachePathFor(sourcePath));
    if (!cache.open(QIODevice::WriteOnly))
        return;

    QDataStream stream(&cache);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("Q3DSTEP1", 8);
    stream << kStepCacheVersion
           << quint64(sourceInfo.size())
           << sourceInfo.lastModified().toMSecsSinceEpoch()
           << qint32(result.triangleCount)
           << qint64(result.vertices.size());
    stream.writeRawData(result.vertices.constData(), result.vertices.size());
    cache.commit();
}

static StepLoadResult loadStepInWorker(const QString &path)
{
    QMutexLocker locker(&stepLoadMutex);
    StepLoadResult result;
    if (!QFileInfo::exists(path)) {
        result.error = QStringLiteral("STEP 文件不存在：%1").arg(path);
        return result;
    }

    if (readGeometryCache(path, result))
        return result;

    STEPControl_Reader reader;
    if (reader.ReadFile(path.toLocal8Bit().constData()) != IFSelect_RetDone) {
        result.error = QStringLiteral("OpenCASCADE 无法读取 STEP 文件");
        return result;
    }
    reader.TransferRoots();
    const TopoDS_Shape shape = reader.OneShape();
    if (shape.IsNull()) {
        result.error = QStringLiteral("STEP 文件中没有可显示的几何体");
        return result;
    }

    // UI 显示不需要制造级精度。4 mm 偏差显著降低面数和 GPU 开销，
    // 同时能在当前视口尺寸下保留机器人外轮廓和主要结构细节。
    BRepMesh_IncrementalMesh mesher(shape, 4.0, Standard_False, 0.5, Standard_True);
    QByteArray &bytes = result.vertices;

    auto appendVertex = [&bytes](const gp_Pnt &point, const QVector3D &normal) {
        const float values[6] = {
            float(point.X()), float(point.Y()), float(point.Z()),
            normal.x(), normal.y(), normal.z()
        };
        bytes.append(reinterpret_cast<const char *>(values), sizeof(values));
    };

    for (TopExp_Explorer it(shape, TopAbs_FACE); it.More(); it.Next()) {
        const TopoDS_Face face = TopoDS::Face(it.Current());
        TopLoc_Location location;
        const Handle(Poly_Triangulation) triangulation = BRep_Tool::Triangulation(face, location);
        if (triangulation.IsNull())
            continue;

        const gp_Trsf transform = location.Transformation();
        for (int index = 1; index <= triangulation->NbTriangles(); ++index) {
            int a, b, c;
            triangulation->Triangle(index).Get(a, b, c);
            if (face.Orientation() == TopAbs_REVERSED)
                std::swap(b, c);

            const gp_Pnt p1 = triangulation->Node(a).Transformed(transform);
            const gp_Pnt p2 = triangulation->Node(b).Transformed(transform);
            const gp_Pnt p3 = triangulation->Node(c).Transformed(transform);
            const QVector3D v1(float(p2.X() - p1.X()), float(p2.Y() - p1.Y()), float(p2.Z() - p1.Z()));
            const QVector3D v2(float(p3.X() - p1.X()), float(p3.Y() - p1.Y()), float(p3.Z() - p1.Z()));
            const QVector3D normal = QVector3D::crossProduct(v1, v2).normalized();
            appendVertex(p1, normal);
            appendVertex(p2, normal);
            appendVertex(p3, normal);
            ++result.triangleCount;
        }
    }
    if (result.triangleCount == 0)
        result.error = QStringLiteral("STEP 三角化没有生成有效面片");
    else
        writeGeometryCache(path, result);
    return result;
}

StepGeometry::StepGeometry(Qt3DCore::QNode *parent)
    : Qt3DRender::QGeometry(parent),
      vertexBuffer_(new Qt3DRender::QBuffer(this)),
      positionAttribute_(new Qt3DRender::QAttribute(this)),
      normalAttribute_(new Qt3DRender::QAttribute(this)),
      loadWatcher_(new QFutureWatcher<StepLoadResult>(this))
{
    constexpr uint stride = 6 * sizeof(float);
    positionAttribute_->setName(Qt3DRender::QAttribute::defaultPositionAttributeName());
    positionAttribute_->setVertexBaseType(Qt3DRender::QAttribute::Float);
    positionAttribute_->setVertexSize(3);
    positionAttribute_->setAttributeType(Qt3DRender::QAttribute::VertexAttribute);
    positionAttribute_->setBuffer(vertexBuffer_);
    positionAttribute_->setByteStride(stride);

    normalAttribute_->setName(Qt3DRender::QAttribute::defaultNormalAttributeName());
    normalAttribute_->setVertexBaseType(Qt3DRender::QAttribute::Float);
    normalAttribute_->setVertexSize(3);
    normalAttribute_->setAttributeType(Qt3DRender::QAttribute::VertexAttribute);
    normalAttribute_->setBuffer(vertexBuffer_);
    normalAttribute_->setByteOffset(3 * sizeof(float));
    normalAttribute_->setByteStride(stride);

    addAttribute(positionAttribute_);
    addAttribute(normalAttribute_);

    connect(loadWatcher_, &QFutureWatcher<StepLoadResult>::finished, this, [this] {
        applyLoadResult(loadWatcher_->result());
    });
}

void StepGeometry::setSource(const QUrl &source)
{
    if (source_ == source)
        return;
    source_ = source;
    emit sourceChanged();
    load();
}

void StepGeometry::setError(const QString &message)
{
    qWarning().noquote() << "STEP load failed:" << message;
    if (ready_) {
        ready_ = false;
        emit readyChanged();
    }
    if (errorString_ != message) {
        errorString_ = message;
        emit errorStringChanged();
    }
}

void StepGeometry::load()
{
    QString path = source_.isLocalFile() ? source_.toLocalFile() : source_.toString();
    if (source_.scheme() == QStringLiteral("qrc")) {
        const QString fileName = QFileInfo(source_.path()).fileName();
        const QString sourceTreePath = QDir::current().absoluteFilePath(QStringLiteral("resources/%1").arg(fileName));
        const QString deployedPath = QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral("resources/%1").arg(fileName));
        path = QFileInfo::exists(sourceTreePath) ? sourceTreePath : deployedPath;
    }
    if (loading_)
        return;
    loading_ = true;
    emit loadingChanged();
    loadWatcher_->setFuture(QtConcurrent::run(loadStepInWorker, path));
}

void StepGeometry::applyLoadResult(const StepLoadResult &result)
{
    loading_ = false;
    emit loadingChanged();
    if (!result.error.isEmpty()) {
        setError(result.error);
        return;
    }

    vertexBuffer_->setData(result.vertices);
    positionAttribute_->setCount(result.triangleCount * 3);
    normalAttribute_->setCount(result.triangleCount * 3);
    triangleCount_ = result.triangleCount;
    emit triangleCountChanged();
    if (!errorString_.isEmpty()) {
        errorString_.clear();
        emit errorStringChanged();
    }
    if (!ready_) {
        ready_ = true;
        emit readyChanged();
    }
    qInfo() << "STEP model loaded asynchronously," << (result.fromCache ? "cache hit," : "cache rebuilt,")
            << "triangles:" << result.triangleCount
            << "vertex buffer MB:" << (result.vertices.size() / 1024.0 / 1024.0);
}

} // namespace sanding_ui
