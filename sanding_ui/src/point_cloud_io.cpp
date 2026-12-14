#include "sanding_ui/point_cloud_processing.h"
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace sanding_ui {
namespace {
struct Field { QByteArray name; char type = 'F'; int size = 4, count = 1, offset = 0; };
QList<QByteArray> tokens(const QByteArray &line) { return line.simplified().split(' '); }
bool scalar(char type, int size) {
    return (type == 'F' && (size == 4 || size == 8))
        || ((type == 'I' || type == 'U') && (size == 1 || size == 2 || size == 4 || size == 8));
}
bool plyType(const QByteArray &type, Field &f) {
    if (type == "float" || type == "float32") { f.type = 'F'; f.size = 4; }
    else if (type == "double" || type == "float64") { f.type = 'F'; f.size = 8; }
    else if (type == "char" || type == "int8") { f.type = 'I'; f.size = 1; }
    else if (type == "uchar" || type == "uint8") { f.type = 'U'; f.size = 1; }
    else if (type == "short" || type == "int16") { f.type = 'I'; f.size = 2; }
    else if (type == "ushort" || type == "uint16") { f.type = 'U'; f.size = 2; }
    else if (type == "int" || type == "int32") { f.type = 'I'; f.size = 4; }
    else if (type == "uint" || type == "uint32") { f.type = 'U'; f.size = 4; }
    else return false;
    return true;
}
double binaryValue(const char *p, const Field &f, bool bigEndian) {
    quint64 bits = 0;
    if (f.size == 1) bits = quint8(*p);
    else if (f.size == 2) bits = bigEndian ? qFromBigEndian<quint16>(p) : qFromLittleEndian<quint16>(p);
    else if (f.size == 4) bits = bigEndian ? qFromBigEndian<quint32>(p) : qFromLittleEndian<quint32>(p);
    else bits = bigEndian ? qFromBigEndian<quint64>(p) : qFromLittleEndian<quint64>(p);
    if (f.type == 'F') {
        if (f.size == 4) { quint32 b = quint32(bits); float v; std::memcpy(&v, &b, 4); return v; }
        double v; std::memcpy(&v, &bits, 8); return v;
    }
    if (f.type == 'U') return double(bits);
    if (f.size == 1) return qint8(bits);
    if (f.size == 2) return qint16(bits);
    if (f.size == 4) return qint32(bits);
    qint64 signedBits; std::memcpy(&signedBits, &bits, 8); return double(signedBits);
}
double asciiValue(QByteArray token, bool &ok) {
    token = token.toLower();
    if (token == "nan" || token == "+nan" || token == "-nan") { ok = true; return std::numeric_limits<double>::quiet_NaN(); }
    if (token == "inf" || token == "+inf") { ok = true; return std::numeric_limits<double>::infinity(); }
    if (token == "-inf") { ok = true; return -std::numeric_limits<double>::infinity(); }
    return token.toDouble(&ok);
}
}

bool PointCloudIO::load(const QString &path, BackendPointCloud &cloud, QString &error,
                        double scale, int maxPoints, qint64 maxBytes) {
    cloud = {}; error.clear();
    auto fail = [&](const QString &message) { error = message; cloud = {}; return false; };
    const QFileInfo info(path);
    if (!info.isFile() || info.size() <= 0 || info.size() > maxBytes || maxBytes > 512LL * 1024 * 1024
        || maxPoints < 1 || maxPoints > 5000000 || (scale != 1.0 && scale != 1000.0))
        return fail(QStringLiteral("点云文件不存在、超过大小限制或单位设置无效"));
    const bool ply = info.suffix().compare("ply", Qt::CaseInsensitive) == 0;
    if (!ply && info.suffix().compare("pcd", Qt::CaseInsensitive) != 0)
        return fail(QStringLiteral("仅支持 PLY / PCD 点云文件"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return fail(QStringLiteral("无法读取点云文件"));
    QVector<Field> fields;
    QList<QByteArray> names, sizes, types, counts;
    qint64 count = -1, width = 0, height = 1;
    QByteArray encoding;
    bool inVertices = false, sawVertex = false, finished = false, sawFormat = false;
    qint64 headerBytes = 0;
    while (!file.atEnd() && headerBytes <= 65536) {
        const QByteArray raw = file.readLine(4097);
        headerBytes += raw.size();
        if (raw.size() > 4096 || headerBytes > 65536) return fail(QStringLiteral("点云文件头过长"));
        const auto line = raw.trimmed();
        if (ply && headerBytes == raw.size()) {
            if (line != "ply") return fail(QStringLiteral("PLY 文件标识无效"));
            continue;
        }
        if (line.isEmpty() || line.startsWith('#')) continue;
        const auto t = tokens(line);
        bool ok = false;
        if (ply) {
            if (t[0] == "format") {
                if (sawFormat || t.size() != 3 || t[2] != "1.0") return fail(QStringLiteral("PLY 格式声明无效"));
                encoding = t[1]; sawFormat = true;
            } else if (t[0] == "element") {
                if (t.size() != 3) return fail(QStringLiteral("PLY 元素声明无效"));
                const qint64 n = t[2].toLongLong(&ok);
                if (!ok || n < 0) return fail(QStringLiteral("PLY 元素数量无效"));
                inVertices = t[1] == "vertex";
                if (inVertices) {
                    if (sawVertex) return fail(QStringLiteral("PLY 顶点元素重复"));
                    count = n; sawVertex = true;
                } else if (!sawVertex && n > 0) return fail(QStringLiteral("PLY 顶点必须位于其他数据元素之前"));
            } else if (t[0] == "property" && inVertices) {
                Field f;
                if (t.size() != 3 || !plyType(t[1], f)) return fail(QStringLiteral("不支持 PLY 顶点 list 或属性类型"));
                f.name = t[2]; fields.push_back(f);
            } else if (line == "end_header") { finished = true; break; }
        } else {
            const auto key = t[0].toUpper();
            if (key == "FIELDS") { if (!names.isEmpty()) return fail(QStringLiteral("PCD 字段重复")); names = t.mid(1); }
            else if (key == "SIZE") sizes = t.mid(1);
            else if (key == "TYPE") types = t.mid(1);
            else if (key == "COUNT") counts = t.mid(1);
            else if (key == "WIDTH" || key == "HEIGHT" || key == "POINTS") {
                if (t.size() != 2) return fail(QStringLiteral("PCD 维度声明无效"));
                const qint64 n = t[1].toLongLong(&ok);
                if (!ok || n < 1 || n > maxPoints) return fail(QStringLiteral("PCD 维度或点数超限"));
                if (key == "WIDTH") width = n; else if (key == "HEIGHT") height = n; else count = n;
            } else if (key == "DATA") {
                if (t.size() != 2) return fail(QStringLiteral("PCD 数据声明无效"));
                encoding = t[1].toLower(); finished = true; break;
            }
        }
        if (fields.size() > 128) return fail(QStringLiteral("点云字段数量超限"));
    }
    if (!finished) return fail(QStringLiteral("点云文件头缺失结束标记"));
    bool binary = false, bigEndian = false;
    if (ply) {
        if (encoding == "binary_little_endian") binary = true;
        else if (encoding == "binary_big_endian") { binary = true; bigEndian = true; }
        else if (encoding != "ascii") return fail(QStringLiteral("不支持的 PLY 编码"));
        width = count; height = 1;
    } else {
        if (encoding == "binary") binary = true;
        else if (encoding != "ascii") return fail(QStringLiteral("PCD 仅支持 ascii / binary，不支持 binary_compressed"));
        if (names.isEmpty() || names.size() > 128 || names.size() != sizes.size() || names.size() != types.size()
            || (!counts.isEmpty() && names.size() != counts.size())) return fail(QStringLiteral("PCD 字段元数据不完整"));
        for (int i = 0; i < names.size(); ++i) {
            Field f; f.name = names[i];
            bool ok = false; f.size = sizes[i].toInt(&ok);
            if (!ok || types[i].size() != 1) return fail(QStringLiteral("PCD 字段类型无效"));
            f.type = types[i][0];
            if (!counts.isEmpty()) { f.count = counts[i].toInt(&ok); if (!ok) return fail(QStringLiteral("PCD COUNT 无效")); }
            if (!scalar(f.type, f.size) || f.count < 1 || f.count > 128) return fail(QStringLiteral("PCD 字段大小或 COUNT 无效"));
            fields.push_back(f);
        }
        if (count < 0) count = width * height;
        if (width == 0) width = count;
    }
    if (count < 1 || count > maxPoints || width < 1 || height < 1 || width * height != count)
        return fail(QStringLiteral("点云为空、点数超限或 WIDTH/HEIGHT/POINTS 不一致"));
    std::array<int, 3> axes{{-1, -1, -1}};
    int stride = 0, columns = 0;
    for (int i = 0; i < fields.size(); ++i) {
        auto &f = fields[i]; f.offset = stride;
        stride += f.size * f.count; columns += f.count;
        for (int axis = 0; axis < 3; ++axis) if (f.name == QByteArray(1, char('x' + axis))) {
            if (axes[size_t(axis)] >= 0 || f.count != 1) return fail(QStringLiteral("XYZ 字段重复或 COUNT 非 1"));
            axes[size_t(axis)] = i;
        }
    }
    if (*std::min_element(axes.begin(), axes.end()) < 0 || stride <= 0 || stride > 4096 || columns > 512)
        return fail(QStringLiteral("点云缺少 XYZ 字段或字段跨度超限"));
    // ASCII 至少需要每字段一个字符和分隔符，先拒绝伪造的大点数头。
    const qint64 minimumBytes = binary ? count * stride : count * (qint64(columns) * 2 - 1);
    if (minimumBytes > file.size() - file.pos()) return fail(QStringLiteral("点云数据截断，与声明点数不符"));
    QByteArray payload;
    if (binary) {
        payload = file.read(count * stride);
        if (payload.size() != count * stride) return fail(QStringLiteral("二进制点云截断"));
    }
    cloud.xyz.reserve(size_t(count) * 3);
    for (qint64 row = 0; row < count; ++row) {
        if (file.pos() > maxBytes) return fail(QStringLiteral("点云数据超过文件大小限制"));
        QList<QByteArray> values;
        if (!binary) {
            QByteArray line;
            do { line = file.readLine(16385); } while (line.trimmed().isEmpty() && !file.atEnd());
            if (line.size() > 16384) return fail(QStringLiteral("点云数据行过长"));
            values = tokens(line);
            if (values.size() != columns) return fail(QStringLiteral("点云数据列数不符或截断"));
        }
        std::array<double, 3> point{{0, 0, 0}};
        int column = 0;
        for (int field = 0; field < fields.size(); ++field) {
            const auto &f = fields[field];
            for (int component = 0; component < f.count; ++component, ++column) {
                bool ok = true;
                double value = binary ? binaryValue(payload.constData() + row * stride + f.offset + component * f.size, f, bigEndian)
                                      : asciiValue(values[column], ok);
                if (!ok) return fail(QStringLiteral("点云包含非法数字"));
                for (int axis = 0; axis < 3; ++axis) if (axes[size_t(axis)] == field) point[size_t(axis)] = value * scale;
            }
        }
        bool finite = true;
        for (double value : point) {
            if (std::isfinite(value) && std::abs(value) > 1e7) return fail(QStringLiteral("点云坐标超限，请检查输入单位"));
            finite = finite && std::isfinite(value);
            cloud.xyz.push_back(float(value));
        }
        if (finite) ++cloud.validCount;
    }
    cloud.width = int(width); cloud.height = int(height);
    if (cloud.validCount == 0) return fail(QStringLiteral("点云没有有限 XYZ 点"));
    return true;
}

bool PointCloudIO::save(const QString &path, const BackendPointCloud &cloud, QString &error) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix != "ply" && suffix != "pcd") { error = QStringLiteral("保存格式必须为 PLY 或 PCD"); return false; }
    if (cloud.xyz.empty() || cloud.xyz.size() % 3 || cloud.xyz.size() / 3 > 5000000) {
        error = QStringLiteral("没有可保存的合法点云"); return false;
    }
    int count = 0;
    for (size_t i = 0; i < cloud.xyz.size(); i += 3)
        if (std::isfinite(cloud.xyz[i]) && std::isfinite(cloud.xyz[i + 1]) && std::isfinite(cloud.xyz[i + 2])) ++count;
    if (!count) { error = QStringLiteral("没有有效点可保存"); return false; }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) { error = QStringLiteral("无法创建点云文件"); return false; }
    QTextStream stream(&file); stream.setLocale(QLocale::c()); stream.setRealNumberPrecision(9);
    if (suffix == "ply") stream << "ply\nformat ascii 1.0\ncomment coordinates_mm\nelement vertex " << count
        << "\nproperty float x\nproperty float y\nproperty float z\nend_header\n";
    else stream << "# .PCD v0.7 - coordinates_mm\nVERSION 0.7\nFIELDS x y z\nSIZE 4 4 4\nTYPE F F F\nCOUNT 1 1 1\nWIDTH "
        << count << "\nHEIGHT 1\nVIEWPOINT 0 0 0 1 0 0 0\nPOINTS " << count << "\nDATA ascii\n";
    for (size_t i = 0; i < cloud.xyz.size(); i += 3)
        if (std::isfinite(cloud.xyz[i]) && std::isfinite(cloud.xyz[i + 1]) && std::isfinite(cloud.xyz[i + 2]))
            stream << cloud.xyz[i] << ' ' << cloud.xyz[i + 1] << ' ' << cloud.xyz[i + 2] << '\n';
    stream.flush();
    if (stream.status() != QTextStream::Ok || !file.commit()) { error = QStringLiteral("点云写入失败，文件未提交"); return false; }
    error.clear(); return true;
}
} // namespace sanding_ui
