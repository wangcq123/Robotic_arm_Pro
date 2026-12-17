/**
 * @file calibration_controller.cpp
 * @brief 标定控制器实现 — TCP 四点法拟合与手眼 AX=XB 求解
 */
#include "sanding_ui/calibration_controller.h"
#include "sanding_ui/config_loader.h"
#include "sanding_ui/machine_controller.h"

#include <QDateTime>
#include <QDebug>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QUrl>
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace sanding_ui
{

    namespace
    {
        constexpr double kPi = 3.14159265358979323846;

        QString sampleStepName(int index, bool handEye)
        {
            static const char *kTcpSteps[] = {"准备基准点", "触碰采样", "计算 TCP", "复核并应用"};
            static const char *kHandEyeSteps[] = {"准备内参与标定板", "多姿态采样", "计算手眼矩阵", "复核并应用"};
            return QString::fromUtf8(handEye ? kHandEyeSteps[index] : kTcpSteps[index]);
        }

        // ── 齐次变换工具（行主序 4x4，毫米/度）────────────
        struct Mat4
        {
            double m[4][4];
        };

        Mat4 identity4()
        {
            Mat4 r{};
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    r.m[i][j] = (i == j) ? 1.0 : 0.0;
            return r;
        }

        Mat4 multiply(const Mat4 &a, const Mat4 &b)
        {
            Mat4 r{};
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                {
                    double sum = 0.0;
                    for (int k = 0; k < 4; ++k)
                        sum += a.m[i][k] * b.m[k][j];
                    r.m[i][j] = sum;
                }
            return r;
        }

        void rotationOf(const Mat4 &t, double r[3][3])
        {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    r[i][j] = t.m[i][j];
        }

        QVector3D translationOf(const Mat4 &t)
        {
            return QVector3D(float(t.m[0][3]), float(t.m[1][3]), float(t.m[2][3]));
        }

        Mat4 fromRt(const double r[3][3], const QVector3D &t)
        {
            Mat4 out = identity4();
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    out.m[i][j] = r[i][j];
            out.m[0][3] = t.x();
            out.m[1][3] = t.y();
            out.m[2][3] = t.z();
            return out;
        }

        /** @brief KUKA 姿态角约定 R = Rz(A)·Ry(B)·Rx(C) */
        void eulerToMatrix(double aDeg, double bDeg, double cDeg, double r[3][3])
        {
            const double a = aDeg * kPi / 180.0;
            const double b = bDeg * kPi / 180.0;
            const double c = cDeg * kPi / 180.0;
            const double ca = std::cos(a), sa = std::sin(a);
            const double cb = std::cos(b), sb = std::sin(b);
            const double cc = std::cos(c), sc = std::sin(c);

            r[0][0] = ca * cb;
            r[0][1] = ca * sb * sc - sa * cc;
            r[0][2] = ca * sb * cc + sa * sc;
            r[1][0] = sa * cb;
            r[1][1] = sa * sb * sc + ca * cc;
            r[1][2] = sa * sb * cc - ca * sc;
            r[2][0] = -sb;
            r[2][1] = cb * sc;
            r[2][2] = cb * cc;
        }

        Mat4 poseToMat(double x, double y, double z, double a, double b, double c)
        {
            double r[3][3];
            eulerToMatrix(a, b, c, r);
            return fromRt(r, QVector3D(float(x), float(y), float(z)));
        }

        /** @brief 刚体逆：R^T，-R^T t */
        Mat4 rigidInverse(const Mat4 &t)
        {
            double r[3][3], rt[3][3];
            rotationOf(t, r);
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    rt[i][j] = r[j][i];
            const QVector3D p = translationOf(t);
            const QVector3D tInv(float(-(rt[0][0] * p.x() + rt[0][1] * p.y() + rt[0][2] * p.z())),
                                 float(-(rt[1][0] * p.x() + rt[1][1] * p.y() + rt[1][2] * p.z())),
                                 float(-(rt[2][0] * p.x() + rt[2][1] * p.y() + rt[2][2] * p.z())));
            return fromRt(rt, tInv);
        }

        /** @brief 旋转矩阵转 KUKA A/B/C（度） */
        void matrixToEuler(const double r[3][3], double &aDeg, double &bDeg, double &cDeg)
        {
            const double sb = -r[2][0];
            bDeg = std::asin(std::max(-1.0, std::min(1.0, sb))) * 180.0 / kPi;
            if (std::fabs(r[2][0]) > 0.999999)
            {
                // 万向节锁：令 C=0
                aDeg = std::atan2(-r[0][1], r[1][1]) * 180.0 / kPi;
                cDeg = 0.0;
            }
            else
            {
                aDeg = std::atan2(r[1][0], r[0][0]) * 180.0 / kPi;
                cDeg = std::atan2(r[2][1], r[2][2]) * 180.0 / kPi;
            }
        }

        bool solve3x3(double m[3][3], const double rhs[3], double out[3])
        {
            double a[3][4];
            for (int r = 0; r < 3; ++r)
            {
                for (int c = 0; c < 3; ++c)
                    a[r][c] = m[r][c];
                a[r][3] = rhs[r];
            }
            for (int col = 0; col < 3; ++col)
            {
                int pivot = col;
                for (int r = col + 1; r < 3; ++r)
                    if (std::fabs(a[r][col]) > std::fabs(a[pivot][col]))
                        pivot = r;
                if (std::fabs(a[pivot][col]) < 1e-12)
                    return false;
                if (pivot != col)
                    for (int c = 0; c < 4; ++c)
                        std::swap(a[col][c], a[pivot][c]);
                for (int r = col + 1; r < 3; ++r)
                {
                    const double factor = a[r][col] / a[col][col];
                    for (int c = col; c < 4; ++c)
                        a[r][c] -= factor * a[col][c];
                }
            }
            for (int r = 2; r >= 0; --r)
            {
                double sum = a[r][3];
                for (int c = r + 1; c < 3; ++c)
                    sum -= a[r][c] * out[c];
                out[r] = sum / a[r][r];
            }
            return true;
        }

        /** @brief 旋转矩阵 → Rodrigues 向量 P = 2 sin(θ/2) n */
        void rotationToRodrigues(const double r[3][3], double p[3])
        {
            const double trace = r[0][0] + r[1][1] + r[2][2];
            const double cosTheta = std::max(-1.0, std::min(1.0, (trace - 1.0) * 0.5));
            const double theta = std::acos(cosTheta);
            double axis[3];
            if (theta < 1e-9)
            {
                p[0] = p[1] = p[2] = 0.0;
                return;
            }
            if (theta > kPi - 1e-6)
            {
                double rx = std::sqrt(std::max(0.0, (r[0][0] + 1.0) * 0.5));
                double ry = std::sqrt(std::max(0.0, (r[1][1] + 1.0) * 0.5));
                double rz = std::sqrt(std::max(0.0, (r[2][2] + 1.0) * 0.5));
                if (rx >= ry && rx >= rz)
                {
                    if (r[0][1] + r[1][0] < 0) ry = -ry;
                    if (r[0][2] + r[2][0] < 0) rz = -rz;
                }
                else if (ry >= rx && ry >= rz)
                {
                    if (r[0][1] + r[1][0] < 0) rx = -rx;
                    if (r[1][2] + r[2][1] < 0) rz = -rz;
                }
                else
                {
                    if (r[0][2] + r[2][0] < 0) rx = -rx;
                    if (r[1][2] + r[2][1] < 0) ry = -ry;
                }
                const double norm = std::sqrt(rx * rx + ry * ry + rz * rz);
                axis[0] = rx / norm;
                axis[1] = ry / norm;
                axis[2] = rz / norm;
            }
            else
            {
                const double s = 2.0 * std::sin(theta);
                axis[0] = (r[2][1] - r[1][2]) / s;
                axis[1] = (r[0][2] - r[2][0]) / s;
                axis[2] = (r[1][0] - r[0][1]) / s;
            }
            const double scale = 2.0 * std::sin(theta * 0.5);
            p[0] = scale * axis[0];
            p[1] = scale * axis[1];
            p[2] = scale * axis[2];
        }

        /** @brief Rodrigues 向量 P = tan(θ/2) n → 旋转矩阵 */
        void rodriguesToRotation(const double p[3], double r[3][3])
        {
            const double norm = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
            if (norm < 1e-12)
            {
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        r[i][j] = (i == j) ? 1.0 : 0.0;
                return;
            }
            const double theta = 2.0 * std::atan(norm);
            const double kx = p[0] / norm, ky = p[1] / norm, kz = p[2] / norm;
            const double c = std::cos(theta), s = std::sin(theta), v = 1.0 - c;
            r[0][0] = c + kx * kx * v;
            r[0][1] = kx * ky * v - kz * s;
            r[0][2] = kx * kz * v + ky * s;
            r[1][0] = ky * kx * v + kz * s;
            r[1][1] = c + ky * ky * v;
            r[1][2] = ky * kz * v - kx * s;
            r[2][0] = kz * kx * v - ky * s;
            r[2][1] = kz * ky * v + kx * s;
            r[2][2] = c + kz * kz * v;
        }

        /**
         * @brief 求解 A X = X B（Tsai-Lenz 线性法）
         *
         * A、B 为同一组相对运动对；返回 X。旋转用 Rodrigues 线性方程，
         * 平移用 (R_A - I) t_X = R_X t_B - t_A 最小二乘。
         */
        bool solveAxXb(const QVector<Mat4> &A, const QVector<Mat4> &B, Mat4 &X)
        {
            const int n = A.size();
            if (n < 2 || B.size() != n)
                return false;

            double nr[3][3] = {};
            double br[3] = {};
            double nt[3][3] = {};
            double bt[3] = {};

            for (int i = 0; i < n; ++i)
            {
                for (int j = i + 1; j < n; ++j)
                {
                    const Mat4 relA = multiply(rigidInverse(A[i]), A[j]);
                    const Mat4 relB = multiply(rigidInverse(B[i]), B[j]);
                    double ra[3][3], rb[3][3];
                    rotationOf(relA, ra);
                    rotationOf(relB, rb);
                    double pa[3], pb[3];
                    rotationToRodrigues(ra, pa);
                    rotationToRodrigues(rb, pb);

                    const double s[3] = {pa[0] + pb[0], pa[1] + pb[1], pa[2] + pb[2]};
                    const double d[3] = {pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2]};
                    const double sk[3][3] = {{0.0, -s[2], s[1]},
                                             {s[2], 0.0, -s[0]},
                                             {-s[1], s[0], 0.0}};
                    for (int r = 0; r < 3; ++r)
                    {
                        for (int c = 0; c < 3; ++c)
                        {
                            double sum = 0.0;
                            for (int k = 0; k < 3; ++k)
                                sum += sk[k][r] * sk[k][c];
                            nr[r][c] += sum;
                        }
                        double rhs = 0.0;
                        for (int k = 0; k < 3; ++k)
                            rhs += sk[k][r] * d[k];
                        br[r] += rhs;
                    }
                }
            }

            double px[3];
            if (!solve3x3(nr, br, px))
                return false;
            double rx[3][3];
            rodriguesToRotation(px, rx);

            for (int i = 0; i < n; ++i)
            {
                for (int j = i + 1; j < n; ++j)
                {
                    const Mat4 relA = multiply(rigidInverse(A[i]), A[j]);
                    const Mat4 relB = multiply(rigidInverse(B[i]), B[j]);
                    double ra[3][3];
                    rotationOf(relA, ra);
                    const QVector3D ta = translationOf(relA);
                    const QVector3D tb = translationOf(relB);
                    const QVector3D rxtb(float(rx[0][0] * tb.x() + rx[0][1] * tb.y() + rx[0][2] * tb.z()),
                                         float(rx[1][0] * tb.x() + rx[1][1] * tb.y() + rx[1][2] * tb.z()),
                                         float(rx[2][0] * tb.x() + rx[2][1] * tb.y() + rx[2][2] * tb.z()));
                    const QVector3D rhs = rxtb - ta;

                    double m[3][3];
                    for (int r = 0; r < 3; ++r)
                        for (int c = 0; c < 3; ++c)
                            m[r][c] = ra[r][c] - (r == c ? 1.0 : 0.0);
                    const double rv[3] = {rhs.x(), rhs.y(), rhs.z()};
                    for (int r = 0; r < 3; ++r)
                    {
                        for (int c = 0; c < 3; ++c)
                        {
                            double sum = 0.0;
                            for (int k = 0; k < 3; ++k)
                                sum += m[k][r] * m[k][c];
                            nt[r][c] += sum;
                        }
                        double sum = 0.0;
                        for (int k = 0; k < 3; ++k)
                            sum += m[k][r] * rv[k];
                        bt[r] += sum;
                    }
                }
            }

            double tx[3];
            if (!solve3x3(nt, bt, tx))
                return false;
            X = fromRt(rx, QVector3D(float(tx[0]), float(tx[1]), float(tx[2])));
            return true;
        }

        QVector3D referencePoint() { return QVector3D(500.0f, 0.0f, 300.0f); }
        QVector3D trueTcp() { return QVector3D(0.0f, 0.0f, 250.0f); }

        /** @brief 演示用真值：法兰→标定板 */
        Mat4 trueFlangeToTarget()
        {
            return poseToMat(30.0, -20.0, 180.0, 5.0, -8.0, 12.0);
        }

        /** @brief 演示用真值：基座→相机（眼在手外求解目标） */
        Mat4 trueBaseToCamera()
        {
            return poseToMat(1250.0, 320.0, 980.0, 180.0, 0.0, 0.0);
        }

        /** @brief 演示用真值：法兰→相机（眼在手上求解目标） */
        Mat4 trueFlangeToCamera()
        {
            return poseToMat(20.0, -30.0, 150.0, 3.0, -5.0, 8.0);
        }

        /** @brief 演示用真值：标定板在基座坐标系中的固定位姿（眼在手上） */
        Mat4 trueTargetInBase()
        {
            return poseToMat(500.0, 100.0, 400.0, 0.0, 0.0, 0.0);
        }
    } // namespace

    CalibrationController::CalibrationController(MachineController *machine, QObject *parent)
        : QObject(parent), m_machine(machine)
    {
        loadConfig();
        if (m_machine)
        {
            connect(m_machine, &MachineController::toolTransactionChanged, this,
                    [this] { emit stateChanged(); });
            connect(m_machine, &MachineController::toolFrameChanged, this,
                    [this] { emit stateChanged(); });
            connect(m_machine, &MachineController::toolLoadChanged, this,
                    [this] { emit stateChanged(); });
        }
    }

    /** @brief 清空单个会话的样本、结果与应用状态 */
    void CalibrationController::Session::clear()
    {
        samples.clear();
        result.clear();
        resultSummary.clear();
        invalidReason.clear();
        currentError = 0.0;
        resultReady = false;
        saved = false;
        applied = false;
        hasContact = false;
        contactPoint = {};
        hasTargetPose = false;
        targetPosition = {};
        targetA = 0.0;
        targetB = 0.0;
        targetC = 0.0;
        targetCapturedAtMs = 0;
        targetSource = QStringLiteral("camera");
        targetSessionId = 0;
        targetCoordinateVersion = QStringLiteral("camera-v1");
    }

    void CalibrationController::loadConfig()
    {
        QString error;
        const ConfigDocument document = ConfigLoader::load(QStringLiteral("device.yaml"), &error);
        if (!document.isLoaded())
        {
            if (!error.isEmpty())
                qWarning().noquote() << "[config] device.yaml:" << error;
            return;
        }

        m_tcpMinSamples = document.intValue(
            QStringLiteral("calibration.tcp.min_samples"), m_tcpMinSamples, 3, 100);
        m_tcpThresholdMm = document.doubleValue(
            QStringLiteral("calibration.tcp.error_threshold_mm"), m_tcpThresholdMm, 0.001, 100.0);
        m_toolMass = document.doubleValue(
            QStringLiteral("calibration.tcp.tool_load.mass_kg"), m_toolMass, 0.0, 1000.0);
        m_toolCogX = document.doubleValue(
            QStringLiteral("calibration.tcp.tool_load.cog_x_mm"), m_toolCogX, -10000.0, 10000.0);
        m_toolCogY = document.doubleValue(
            QStringLiteral("calibration.tcp.tool_load.cog_y_mm"), m_toolCogY, -10000.0, 10000.0);
        m_toolCogZ = document.doubleValue(
            QStringLiteral("calibration.tcp.tool_load.cog_z_mm"), m_toolCogZ, -10000.0, 10000.0);

        m_handEyeMinSamples = document.intValue(
            QStringLiteral("calibration.hand_eye.min_samples"), m_handEyeMinSamples, 4, 50);
        m_handEyeMaxSamples = document.intValue(
            QStringLiteral("calibration.hand_eye.max_samples"), m_handEyeMaxSamples,
            m_handEyeMinSamples, 100);
        m_handEyeThresholdMm = document.doubleValue(
            QStringLiteral("calibration.hand_eye.error_threshold_mm"), m_handEyeThresholdMm,
            0.001, 100.0);
        const QString mounting = document.stringValue(
            QStringLiteral("calibration.hand_eye.mounting"), m_mounting).trimmed().toLower();
        if (mounting == QStringLiteral("eye_in_hand") || mounting == QStringLiteral("eye_to_hand"))
            m_mounting = mounting;
        else if (!mounting.isEmpty())
            qWarning().noquote() << "[config] calibration.hand_eye.mounting 非法，保留原值";
        const QSettings settings;
        m_flangeMaxAgeMs = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_CALIBRATION_FLANGE_MAX_AGE_MS"), settings,
            QStringLiteral("calibration/flangeMaxAgeMs"), document,
            QStringLiteral("calibration.hand_eye.flange_max_age_ms"), m_flangeMaxAgeMs,
            100, 60000);
        m_pairMaxSkewMs = ConfigLoader::resolveInt(
            QStringLiteral("SANDING_CALIBRATION_PAIR_MAX_SKEW_MS"), settings,
            QStringLiteral("calibration/pairMaxSkewMs"), document,
            QStringLiteral("calibration.hand_eye.pair_max_skew_ms"), m_pairMaxSkewMs,
            1, 60000);
    }

    QString CalibrationController::calibrationType() const
    {
        switch (m_type)
        {
        case Type::Tcp: return QStringLiteral("tcp");
        case Type::HandEye: return QStringLiteral("hand_eye");
        default: return QString();
        }
    }

    QString CalibrationController::typeLabel() const
    {
        switch (m_type)
        {
        case Type::Tcp: return QStringLiteral("工具 TCP 标定");
        case Type::HandEye: return QStringLiteral("手眼标定");
        default: return QStringLiteral("设备标定");
        }
    }

    int CalibrationController::minSamples() const
    {
        if (m_type == Type::Tcp)
            return m_tcpMinSamples;
        if (m_type == Type::HandEye)
            return m_handEyeMinSamples;
        return 0;
    }

    int CalibrationController::maxSamples() const
    {
        return m_type == Type::HandEye ? m_handEyeMaxSamples : 0;
    }

    QString CalibrationController::tcpOrientationNote() const
    {
        if (!m_tcp.resultReady)
            return QString();
        // 姿态不可用来自四点法能力边界，不是配置或暂时性失败。
        return QStringLiteral("姿态：不可用（四点法只解位置，未标定工具方向）");
    }

    QString CalibrationController::sampleHint() const
    {
        if (m_type == Type::Tcp)
            return QStringLiteral("≥%1").arg(m_tcpMinSamples);
        if (m_type == Type::HandEye)
            return QStringLiteral("%1-%2").arg(m_handEyeMinSamples).arg(m_handEyeMaxSamples);
        return QString();
    }

    void CalibrationController::setMounting(const QString &mounting)
    {
        const QString m = mounting.trimmed().toLower();
        if ((m != QStringLiteral("eye_in_hand") && m != QStringLiteral("eye_to_hand")) || m_mounting == m)
            return;
        m_mounting = m;
        // 安装方式属于手眼会话；仅使手眼结果失效，保留 TCP 会话。
        m_handEye.clear();
        emit stateChanged();
        setStatus(m == QStringLiteral("eye_in_hand")
                      ? QStringLiteral("手眼安装：眼在手上（相机随法兰运动），请重新采集样本。")
                      : QStringLiteral("手眼安装：眼在手外（相机固定），请重新采集样本。"));
    }

    QVariantList CalibrationController::samples() const
    {
        QVariantList list;
        int index = 1;
        for (const Sample &s : active().samples)
        {
            QVariantMap item{{"index", index++},
                             {"x", s.position.x()}, {"y", s.position.y()}, {"z", s.position.z()},
                             {"a", s.a}, {"b", s.b}, {"c", s.c},
                             {"hasTarget", s.hasTarget}, {"real", s.source == "feedback"}, {"source", s.source},
                             {"deviceSource", s.deviceSource},
                             {"sessionId", QVariant::fromValue<qulonglong>(s.sessionId)},
                             {"toolVersion", s.toolVersion},
                             {"capturedAtMs", QVariant::fromValue<qlonglong>(s.capturedAtMs)},
                             {"flangeAgeMs", QVariant::fromValue<qlonglong>(s.flangeAgeMs)},
                             {"targetSkewMs", QVariant::fromValue<qlonglong>(s.targetSkewMs)},
                             {"targetSource", s.targetSource},
                             {"targetSessionId", QVariant::fromValue<qulonglong>(s.targetSessionId)},
                             {"coordinateVersion", s.coordinateVersion}};
            if (s.hasTarget)
            {
                item.insert(QStringLiteral("targetX"), s.targetPosition.x());
                item.insert(QStringLiteral("targetY"), s.targetPosition.y());
                item.insert(QStringLiteral("targetZ"), s.targetPosition.z());
                item.insert(QStringLiteral("targetA"), s.targetA);
                item.insert(QStringLiteral("targetB"), s.targetB);
                item.insert(QStringLiteral("targetC"), s.targetC);
            }
            if (m_type == Type::Tcp && active().hasContact)
                item.insert(QStringLiteral("contactDistance"),
                            (s.position - active().contactPoint).length());
            list.append(item);
        }
        return list;
    }

    QVariantMap CalibrationController::contactPoint() const
    {
        QVariantMap point{{"valid", active().hasContact}};
        if (active().hasContact)
        {
            point.insert(QStringLiteral("x"), active().contactPoint.x());
            point.insert(QStringLiteral("y"), active().contactPoint.y());
            point.insert(QStringLiteral("z"), active().contactPoint.z());
        }
        return point;
    }

    void CalibrationController::setToolMass(double v)
    {
        if (m_toolMass != v)
        {
            m_toolMass = v;
            emit toolLoadChanged();
        }
    }

    void CalibrationController::setToolCogX(double v)
    {
        if (m_toolCogX != v)
        {
            m_toolCogX = v;
            emit toolLoadChanged();
        }
    }

    void CalibrationController::setToolCogY(double v)
    {
        if (m_toolCogY != v)
        {
            m_toolCogY = v;
            emit toolLoadChanged();
        }
    }

    void CalibrationController::setToolCogZ(double v)
    {
        if (m_toolCogZ != v)
        {
            m_toolCogZ = v;
            emit toolLoadChanged();
        }
    }

    double CalibrationController::errorThreshold() const
    {
        if (m_type == Type::Tcp)
            return m_tcpThresholdMm;
        if (m_type == Type::HandEye)
            return m_handEyeThresholdMm;
        return 0.0;
    }

    bool CalibrationController::canApply() const
    {
        return active().resultReady && !active().applied && active().currentError <= errorThreshold();
    }

    int CalibrationController::currentStep() const
    {
        const bool prepared = m_type != Type::None;
        const bool sampled = prepared && sampleCount() >= minSamples();
        const std::array<bool, 4> done = {prepared, sampled, active().resultReady, active().applied};
        for (int i = 0; i < 4; ++i)
            if (!done[i])
                return i;
        return 4;
    }

    QVariantList CalibrationController::steps() const
    {
        const bool handEye = m_type == Type::HandEye;
        const bool prepared = m_type != Type::None;
        const bool sampled = prepared && sampleCount() >= minSamples();
        const std::array<bool, 4> done = {prepared, sampled, active().resultReady, active().applied};
        const int current = currentStep();

        QVariantList result;
        for (int i = 0; i < 4; ++i)
        {
            QString status = done[i] ? QStringLiteral("已完成")
                                     : (i == current ? QStringLiteral("待操作") : QStringLiteral("待前序完成"));
            result.append(QVariantMap{{"name", sampleStepName(i, handEye)},
                                      {"status", status},
                                      {"done", done[i]},
                                      {"active", i == current},
                                      {"available", i <= current}});
        }
        return result;
    }

    void CalibrationController::setStatus(const QString &text)
    {
        m_statusText = text;
        emit stateChanged();
    }

    void CalibrationController::setType(Type type)
    {
        // 仅切换活动类型，不触碰任一会话数据；清理由 start*/reset 显式完成。
        if (m_type == type)
            return;
        m_type = type;
        m_busy = false;
        emit stateChanged();
    }

    void CalibrationController::startTcpCalibration()
    {
        m_tcp.clear();
        setType(Type::Tcp);
        setStatus(QStringLiteral("TCP 标定：将工具尖端触碰固定基准点，"
                                 "变换至少 %1 个姿态并逐点采集。").arg(m_tcpMinSamples));
    }

    void CalibrationController::startHandEyeCalibration()
    {
        m_handEye.clear();
        setType(Type::HandEye);
        setStatus(QStringLiteral("手眼标定：确认相机内参后放置标定板，"
                                 "变换 %1-%2 组姿态并逐点采集。")
                      .arg(m_handEyeMinSamples).arg(m_handEyeMaxSamples));
    }

    void CalibrationController::setTargetPose(double x, double y, double z,
                                              double a, double b, double c)
    {
        Session &session = active();
        session.targetPosition = QVector3D(float(x), float(y), float(z));
        session.targetA = a;
        session.targetB = b;
        session.targetC = c;
        session.hasTargetPose = true;
        session.targetCapturedAtMs = QDateTime::currentMSecsSinceEpoch();
        // 待配对位姿是采样前提，界面据此提示，变更时必须通知。
        emit stateChanged();
    }

    void CalibrationController::setTargetPoseMeta(const QString &source, quint64 sessionId,
                                                  const QString &coordinateVersion)
    {
        Session &session = active();
        session.targetSource = source.trimmed().isEmpty()
            ? QStringLiteral("camera") : source.trimmed();
        session.targetSessionId = sessionId;
        session.targetCoordinateVersion = coordinateVersion.trimmed().isEmpty()
            ? QStringLiteral("camera-v1") : coordinateVersion.trimmed();
        emit stateChanged();
    }

    void CalibrationController::clearTargetPose()
    {
        if (!active().hasTargetPose)
            return;
        active().hasTargetPose = false;
        active().targetCapturedAtMs = 0;
        active().targetSource = QStringLiteral("camera");
        active().targetSessionId = 0;
        active().targetCoordinateVersion = QStringLiteral("camera-v1");
        emit stateChanged();
    }

    bool CalibrationController::readMachinePose(QVector3D &position, double &a,
                                                double &b, double &c) const
    {
        if (!m_machine)
            return false;
        const QVariantMap pose = m_machine->flangePose();
        if (!pose.value(QStringLiteral("valid")).toBool())
            return false;
        position = QVector3D(float(pose.value(QStringLiteral("x")).toDouble()),
                             float(pose.value(QStringLiteral("y")).toDouble()),
                             float(pose.value(QStringLiteral("z")).toDouble()));
        a = pose.value(QStringLiteral("a")).toDouble();
        b = pose.value(QStringLiteral("b")).toDouble();
        c = pose.value(QStringLiteral("c")).toDouble();
        return true;
    }

    void CalibrationController::addSample()
    {
        if (m_type == Type::None)
        {
            emit calibrationError(QStringLiteral("NO_TYPE"), QStringLiteral("请先选择标定类型"));
            return;
        }
        if (m_busy)
            return;

        QVector3D flangePos;
        double fa = 0.0, fb = 0.0, fc = 0.0;
        const bool realFlange = readMachinePose(flangePos, fa, fb, fc);
        if (!realFlange)
        {
            emit calibrationError(QStringLiteral("NO_REAL_POSE"),
                                  QStringLiteral("未读取到有效法兰位姿，已拒绝采样；"
                                                 "离线演示请使用“演示样本”（非真实数据）"));
            return;
        }
        // 法兰来源与时效追溯：关节反馈不能冒充法兰；过期反馈不得作为真实样本。
        const QVariantMap flangeMeta = m_machine ? m_machine->flangePose() : QVariantMap();
        const QString flangeSource = flangeMeta.value(QStringLiteral("source"), QStringLiteral("external")).toString();
        const auto untrustedSource = [](const QString &source) {
            const QString lower = source.trimmed().toLower();
            return lower.isEmpty() || lower.contains(QStringLiteral("joint"))
                || lower.contains(QStringLiteral("synthetic"))
                || lower.contains(QStringLiteral("manual"))
                || lower.contains(QStringLiteral("demo"))
                || lower.contains(QStringLiteral("sim"));
        };
        if (untrustedSource(flangeSource))
        {
            emit calibrationError(QStringLiteral("FLANGE_SOURCE_INVALID"),
                                  QStringLiteral("法兰来源无效（关节/演示/手动不能冒充法兰位姿），已拒绝真实采样"));
            return;
        }
        const QString toolVersion = m_machine ? m_machine->toolVersion() : QString();
        // 同一会话内的真实样本必须来自一致设备与工具版本，不允许混用来源。
        for (const Sample &prev : active().samples)
        {
            if (prev.source != QStringLiteral("feedback"))
                continue;
            if (prev.deviceSource != flangeSource)
            {
                emit calibrationError(QStringLiteral("DEVICE_SOURCE_MISMATCH"),
                                      QStringLiteral("法兰反馈来源已变化（%1 → %2），拒绝混入同一标定会话")
                                          .arg(prev.deviceSource, flangeSource));
                return;
            }
            if (!prev.toolVersion.isEmpty() && prev.toolVersion != toolVersion)
            {
                emit calibrationError(QStringLiteral("TOOL_VERSION_MISMATCH"),
                                      QStringLiteral("工具/基座版本已变化（%1 → %2），拒绝混入同一标定会话")
                                          .arg(prev.toolVersion, toolVersion));
                return;
            }
        }
        const qint64 flangeAge = m_machine ? m_machine->flangeAgeMs() : -1;
        if (m_flangeMaxAgeMs > 0 && (flangeAge < 0 || flangeAge > m_flangeMaxAgeMs))
        {
            emit calibrationError(QStringLiteral("STALE_FLANGE"),
                                  QStringLiteral("法兰位姿反馈已过期（年龄 %1 ms，上限 %2 ms），拒绝真实采样")
                                      .arg(flangeAge).arg(m_flangeMaxAgeMs));
            return;
        }
        const quint64 sessionId = flangeMeta.value(QStringLiteral("sessionId")).toULongLong();
        const qint64 capturedAtMs = QDateTime::currentMSecsSinceEpoch();
        const auto stampFlange = [&](Sample &s) {
            s.deviceSource = flangeSource;
            s.sessionId = sessionId;
            s.toolVersion = toolVersion;
            s.capturedAtMs = capturedAtMs;
            s.flangeAgeMs = flangeAge;
        };

        if (m_type == Type::Tcp)
        {
            Sample s;
            s.position = flangePos;
            s.a = fa;
            s.b = fb;
            s.c = fc;
            s.source = "feedback";
            stampFlange(s);
            s.coordinateVersion = toolVersion.isEmpty() ? QStringLiteral("robot-base") : toolVersion;
            if (!validateSample(s)) return;
            invalidateResult();
            active().samples.append(s);
        }
        else
        {
            if (!active().hasTargetPose)
            {
                emit calibrationError(QStringLiteral("NO_TARGET_POSE"),
                                      QStringLiteral("缺少相机检测的标定板位姿，无法配对采样"));
                return;
            }
            // 跨设备时间配对：相机标定板位姿与法兰反馈采集时间差不得超过容差。
            const QString targetSource = active().targetSource;
            const QString coordinateVersion = active().targetCoordinateVersion;
            if (untrustedSource(targetSource))
            {
                emit calibrationError(QStringLiteral("TARGET_SOURCE_INVALID"),
                                      QStringLiteral("相机目标来源无效（演示/手动/关节不能冒充真实相机），拒绝真实配对"));
                return;
            }
            for (const Sample &prev : active().samples)
            {
                if (prev.source != QStringLiteral("feedback") || !prev.hasTarget)
                    continue;
                if (prev.targetSource != targetSource)
                {
                    emit calibrationError(QStringLiteral("DEVICE_SOURCE_MISMATCH"),
                                          QStringLiteral("相机目标来源已变化（%1 → %2），拒绝混入同一配对会话")
                                              .arg(prev.targetSource, targetSource));
                    return;
                }
                if (!prev.coordinateVersion.isEmpty() && prev.coordinateVersion != coordinateVersion)
                {
                    emit calibrationError(QStringLiteral("COORDINATE_VERSION_MISMATCH"),
                                          QStringLiteral("相机坐标版本已变化（%1 → %2），拒绝混入同一配对会话")
                                              .arg(prev.coordinateVersion, coordinateVersion));
                    return;
                }
            }
            const qint64 targetCaptured = active().targetCapturedAtMs;
            if (targetCaptured <= 0)
            {
                emit calibrationError(QStringLiteral("NO_TARGET_POSE"),
                                      QStringLiteral("标定板位姿缺少采集时间戳，无法校验配对"));
                return;
            }
            const qint64 skewMs = qAbs(capturedAtMs - targetCaptured);
            if (m_pairMaxSkewMs > 0 && skewMs > m_pairMaxSkewMs)
            {
                emit calibrationError(QStringLiteral("PAIR_SKEW"),
                                      QStringLiteral("相机标定板位姿与法兰反馈时间差 %1 ms 超过容差 %2 ms，拒绝配对采样")
                                          .arg(skewMs).arg(m_pairMaxSkewMs));
                return;
            }
            Sample s;
            s.position = flangePos;
            s.a = fa;
            s.b = fb;
            s.c = fc;
            s.targetPosition = active().targetPosition;
            s.targetA = active().targetA;
            s.targetB = active().targetB;
            s.targetC = active().targetC;
            s.hasTarget = true;
            s.source = "feedback";
            stampFlange(s);
            s.targetCapturedAtMs = targetCaptured;
            s.targetSkewMs = skewMs;
            s.targetSource = targetSource;
            s.targetSessionId = active().targetSessionId;
            s.coordinateVersion = coordinateVersion;
            if (!validateSample(s)) return;
            invalidateResult();
            active().samples.append(s);
            active().hasTargetPose = false;
            active().targetCapturedAtMs = 0;
            active().targetSource = QStringLiteral("camera");
            active().targetSessionId = 0;
            active().targetCoordinateVersion = QStringLiteral("camera-v1");
        }

        updateSampleStatus();
    }

    void CalibrationController::addDemoSample()
    {
        if (m_type == Type::None)
        {
            emit calibrationError(QStringLiteral("NO_TYPE"), QStringLiteral("请先选择标定类型"));
            return;
        }
        if (m_busy)
            return;

        const int before = sampleCount();
        appendSyntheticSample();
        // 仅在样本确实加入后更新提示，上限拒绝或非法值失败保持原状态。
        if (sampleCount() > before)
            updateSampleStatus();
    }

    void CalibrationController::invalidateResult()
    {
        active().result.clear();
        active().resultSummary.clear();
        active().invalidReason.clear();
        active().resultReady = false;
        active().saved = false;
        active().applied = false;
        active().currentError = 0.0;
        active().hasContact = false;
        active().contactPoint = {};
    }

    bool CalibrationController::validateSample(const Sample &sample)
    {
        const auto finitePose = [](const QVector3D &p, double a, double b, double c) {
            return std::isfinite(p.x()) && std::isfinite(p.y()) && std::isfinite(p.z())
                && std::isfinite(a) && std::isfinite(b) && std::isfinite(c);
        };
        if (!finitePose(sample.position, sample.a, sample.b, sample.c)
            || (sample.hasTarget && !finitePose(sample.targetPosition, sample.targetA, sample.targetB, sample.targetC))) {
            emit calibrationError("INVALID_SAMPLE", "样本必须包含有限的完整位姿数值");
            return false;
        }
        if (maxSamples() > 0 && sampleCount() >= maxSamples()) {
            emit calibrationError("TOO_MANY_SAMPLES", "已达到样本数量上限");
            return false;
        }
        return true;
    }

    void CalibrationController::updateSampleStatus()
    {
        if (sampleCount() >= minSamples())
            setStatus(QStringLiteral("已采集 %1 组数据，达到最小样本数，可以计算。").arg(sampleCount()));
        else
            setStatus(QStringLiteral("已采集 %1 组，还需 %2 组（建议 %3）。")
                          .arg(sampleCount()).arg(minSamples() - sampleCount()).arg(sampleHint()));
    }

    void CalibrationController::addManualSample(double x, double y, double z,
                                                double a, double b, double c)
    {
        if (m_type != Type::Tcp)
        {
            emit calibrationError(QStringLiteral("WRONG_TYPE"), QStringLiteral("请先进入 TCP 标定"));
            return;
        }
        if (m_busy)
            return;
        Sample s;
        s.position = QVector3D(float(x), float(y), float(z));
        s.a = a;
        s.b = b;
        s.c = c;
        s.source = "manual";
        s.deviceSource = QStringLiteral("manual");
        s.coordinateVersion = QStringLiteral("manual");
        s.capturedAtMs = QDateTime::currentMSecsSinceEpoch();
        if (!validateSample(s)) return;
        invalidateResult();
        active().samples.append(s);
        updateSampleStatus();
    }

    void CalibrationController::addManualHandEyeSample(double fx, double fy, double fz,
                                                       double fa, double fb, double fc,
                                                       double tx, double ty, double tz,
                                                       double ta, double tb, double tc)
    {
        if (m_type != Type::HandEye)
        {
            emit calibrationError(QStringLiteral("WRONG_TYPE"), QStringLiteral("请先进入手眼标定"));
            return;
        }
        if (m_busy)
            return;
        Sample s;
        s.position = QVector3D(float(fx), float(fy), float(fz));
        s.a = fa;
        s.b = fb;
        s.c = fc;
        s.targetPosition = QVector3D(float(tx), float(ty), float(tz));
        s.targetA = ta;
        s.targetB = tb;
        s.targetC = tc;
        s.hasTarget = true;
        s.source = "manual";
        s.deviceSource = QStringLiteral("manual");
        s.coordinateVersion = QStringLiteral("manual");
        s.targetSource = QStringLiteral("manual");
        s.capturedAtMs = QDateTime::currentMSecsSinceEpoch();
        if (!validateSample(s)) return;
        invalidateResult();
        active().samples.append(s);
        updateSampleStatus();
    }

    void CalibrationController::removeLastSample()
    {
        if (active().samples.isEmpty())
            return;
        active().samples.removeLast();
        invalidateResult();
        setStatus(QStringLiteral("已撤销一个样本，当前 %1 组。").arg(sampleCount()));
    }

    void CalibrationController::compute()
    {
        if (m_type == Type::None)
        {
            emit calibrationError(QStringLiteral("NO_TYPE"), QStringLiteral("请先选择标定类型"));
            return;
        }
        if (sampleCount() < minSamples())
        {
            emit calibrationError(QStringLiteral("NOT_ENOUGH_SAMPLES"),
                                  QStringLiteral("样本不足：至少需要 %1 组，当前 %2 组")
                                      .arg(minSamples()).arg(sampleCount()));
            return;
        }

        invalidateResult();
        m_busy = true;
        emit stateChanged();

        const bool ok = (m_type == Type::Tcp) ? computeTcp() : computeHandEye();

        m_busy = false;
        if (!ok)
        {
            active().resultReady = false;
            emit stateChanged();
            emit calibrationError(QStringLiteral("COMPUTE_FAILED"), QStringLiteral("标定计算失败，请检查样本分布后重试"));
            return;
        }

        active().result.insert("sampleData", samples());
        active().resultReady = std::isfinite(active().currentError);
        if (active().currentError > errorThreshold())
        {
            active().applied = false;
            setStatus(QStringLiteral("计算完成，误差 %1 mm 超过阈值 %2 mm，禁止应用，请重新采集。")
                          .arg(active().currentError, 0, 'f', 3).arg(errorThreshold(), 0, 'f', 2));
        }
        else
        {
            setStatus(QStringLiteral("计算完成，误差 %1 mm，可复核并应用。")
                          .arg(active().currentError, 0, 'f', 3));
        }
    }

    void CalibrationController::apply()
    {
        if (!canApply())
        {
            emit calibrationError(QStringLiteral("CANNOT_APPLY"),
                                  QStringLiteral("结果未就绪或误差超阈值，无法应用"));
            return;
        }

        if (m_type == Type::Tcp)
        {
            const double x = active().result.value(QStringLiteral("x")).toDouble();
            const double y = active().result.value(QStringLiteral("y")).toDouble();
            const double z = active().result.value(QStringLiteral("z")).toDouble();
            const double a = active().result.value(QStringLiteral("a")).toDouble();
            const double b = active().result.value(QStringLiteral("b")).toDouble();
            const double c = active().result.value(QStringLiteral("c")).toDouble();
            if (m_machine)
            {
                if (m_machine->isEkiConnected())
                {
                    // EKI 设备路径：经工具/负载事务提交，机器人确认且读回一致后才生效；
                    // 未获许可/能力、已有挂起操作或工具状态未知时拒绝，不退回本地假成功。
                    if (!m_machine->requestToolTransaction(
                            x, y, z, a, b, c, m_toolMass, m_toolCogX, m_toolCogY, m_toolCogZ))
                    {
                        emit calibrationError(QStringLiteral("TOOL_TRANSACTION_REJECTED"),
                                              QStringLiteral("EKI 工具/负载写入未被接受：")
                                                  + m_machine->ekiError());
                        return;
                    }
                }
                else
                {
                    // 离线/未连接 EKI：仅更新本地骨架用于演示与离线回归，不代表设备已生效。
                    m_machine->applyToolFrame(x, y, z, a, b, c);
                    m_machine->applyToolLoad(m_toolMass, m_toolCogX, m_toolCogY, m_toolCogZ);
                }
            }
        }
        else
        {
            // 手眼结果（基座→相机）应由上层发布为 TF；此处仅更新界面指标。
        }

        active().applied = true;
        active().invalidReason.clear();
        emit calibrationApplied(calibrationType());
        if (m_type == Type::Tcp && m_machine && m_machine->isEkiConnected())
            setStatus(QStringLiteral("TCP 工具/负载事务已提交 EKI，等待机器人确认与读回一致。"));
        else
            setStatus(m_type == Type::Tcp
                          ? QStringLiteral("已应用 TCP（演示，未写入真实控制器）。")
                          : QStringLiteral("已应用手眼变换（演示，未发布真实 TF）。"));
    }

    void CalibrationController::saveResult(const QString &fileUrl)
    {
        if (!active().resultReady)
        {
            emit calibrationError(QStringLiteral("NO_RESULT"), QStringLiteral("尚无可保存的标定结果"));
            return;
        }
        const QUrl url(fileUrl);
        if (!url.isLocalFile() || url.toLocalFile().isEmpty())
        {
            emit calibrationError(QStringLiteral("INVALID_PATH"), QStringLiteral("请选择本地 JSON 文件保存"));
            return;
        }
        QVariantMap snapshot = active().result;
        const QVariantMap status = resultStatus();
        for (auto it = status.constBegin(); it != status.constEnd(); ++it)
            snapshot.insert(it.key(), it.value());
        // 导出快照记录本次保存成功（写入提交后才把会话 saved 置真）。
        snapshot.insert(QStringLiteral("saved"), true);
        QJsonObject result = QJsonObject::fromVariantMap(snapshot);
        result.insert(QStringLiteral("savedAt"),
                      QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        const QByteArray data = QJsonDocument(result).toJson();

        QSaveFile file(url.toLocalFile());
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        {
            emit calibrationError(QStringLiteral("SAVE_FAILED"), QStringLiteral("保存失败，请检查目录与写入权限"));
            return;
        }
        active().saved = true;
        setStatus(QStringLiteral("标定结果已保存：%1").arg(QFileInfo(url.toLocalFile()).fileName()));
    }

    void CalibrationController::reset()
    {
        const Type type = m_type;
        if (type == Type::Tcp)
        {
            m_tcp.clear();
            setStatus(QStringLiteral("TCP 标定已重置，请重新采集样本。"));
        }
        else if (type == Type::HandEye)
        {
            m_handEye.clear();
            setStatus(QStringLiteral("手眼标定已重置，请重新采集样本。"));
        }
        else
        {
            setStatus(QStringLiteral("请选择标定类型。"));
        }
        emit stateChanged();
    }

    /** @brief 设备/版本变更使指定类型结果失效；样本保留，结果与运动准备清除 */
    void CalibrationController::invalidateSession(const QString &type, const QString &reason)
    {
        const QString t = type.trimmed().toLower();
        const bool tcp = (t == QStringLiteral("tcp") || t == QStringLiteral("all"));
        const bool handEye = (t == QStringLiteral("hand_eye") || t == QStringLiteral("handeye")
                              || t == QStringLiteral("all"));
        if (!tcp && !handEye)
            return;
        const auto invalidate = [&reason](Session &s) {
            s.result.clear();
            s.resultSummary.clear();
            s.resultReady = false;
            s.saved = false;
            s.applied = false;
            s.currentError = 0.0;
            s.hasContact = false;
            s.contactPoint = {};
            s.invalidReason = reason;
        };
        if (tcp)
            invalidate(m_tcp);
        if (handEye)
            invalidate(m_handEye);
        emit stateChanged();
    }

    /** @brief 映射设备变更到依赖的标定会话：相机/基座为共同依赖，工具影响 TCP */
    void CalibrationController::notifyDeviceChanged(const QString &device, const QString &reason)
    {
        const QString d = device.trimmed().toLower();
        if (d == QStringLiteral("camera") || d == QStringLiteral("base")
            || d == QStringLiteral("robot") || d == QStringLiteral("common"))
            invalidateSession(QStringLiteral("all"), reason);
        else if (d == QStringLiteral("tool") || d == QStringLiteral("tcp"))
            invalidateSession(QStringLiteral("tcp"), reason);
        else if (d == QStringLiteral("hand_eye") || d == QStringLiteral("mounting"))
            invalidateSession(QStringLiteral("hand_eye"), reason);
    }

    void CalibrationController::appendSyntheticSample()
    {
        const int i = sampleCount();
        Sample s;
        if (m_type == Type::Tcp)
        {
            const double a = 35.0 + i * 17.0;
            const double b = -25.0 + i * 11.0;
            const double c = 40.0 + i * 23.0;
            double r[3][3];
            eulerToMatrix(a, b, c, r);
            const QVector3D t = trueTcp();
            const QVector3D rt(float(r[0][0] * t.x() + r[0][1] * t.y() + r[0][2] * t.z()),
                               float(r[1][0] * t.x() + r[1][1] * t.y() + r[1][2] * t.z()),
                               float(r[2][0] * t.x() + r[2][1] * t.y() + r[2][2] * t.z()));
            // 合成法兰位姿：固定基准点减去工具偏移，并加入确定性微小触碰误差。
            s.position = referencePoint() - rt
                         + QVector3D(float(0.02 * std::sin(i * 1.3)),
                                     float(0.02 * std::sin(i * 2.1)),
                                     float(0.02 * std::cos(i * 1.7)));
            s.a = a;
            s.b = b;
            s.c = c;
            s.source = "synthetic";
        }
        else
        {
            // 手眼演示：由真值生成法兰位姿 F_i 与相机观测 T_i。
            const double a = 20.0 + i * 11.0;
            const double b = -15.0 + i * 7.0;
            const double c = 30.0 + i * 17.0;
            const Mat4 f = poseToMat(600.0 + 120.0 * std::cos(i * 0.7),
                                     -300.0 + 150.0 * std::sin(i * 0.5),
                                     900.0 + 100.0 * std::sin(i * 0.9), a, b, c);
            Mat4 t;
            if (m_mounting == QStringLiteral("eye_in_hand"))
            {
                // 眼在手上：相机随法兰运动，标定板固定在基座。
                // T_CT = (X)^{-1} (F)^{-1} T_BT，X 为法兰→相机。
                t = multiply(multiply(rigidInverse(trueFlangeToCamera()), rigidInverse(f)), trueTargetInBase());
            }
            else
            {
                // 眼在手外：相机固定，标定板随法兰。T_CT = Z^{-1} F X，X 为法兰→标定板。
                t = multiply(multiply(rigidInverse(trueBaseToCamera()), f), trueFlangeToTarget());
            }

            s.position = translationOf(f);
            s.a = a;
            s.b = b;
            s.c = c;
            s.targetPosition = translationOf(t);
            double tr[3][3];
            rotationOf(t, tr);
            matrixToEuler(tr, s.targetA, s.targetB, s.targetC);
            s.hasTarget = true;
            s.source = "synthetic";
        }
        s.deviceSource = QStringLiteral("synthetic");
        s.capturedAtMs = QDateTime::currentMSecsSinceEpoch();
        if (!validateSample(s)) return;
        invalidateResult();
        active().samples.append(s);
        emit stateChanged();
    }

    QString CalibrationController::resultSource() const
    {
        if (m_type == Type::None) return QString();
        const QVector<Sample> &samples = active().samples;
        if (samples.isEmpty()) return QStringLiteral("none");
        bool anyFeedback = false, anyManual = false, anySynthetic = false;
        for (const Sample &s : samples)
        {
            if (s.source == QStringLiteral("feedback")) anyFeedback = true;
            else if (s.source == QStringLiteral("manual")) anyManual = true;
            else if (s.source == QStringLiteral("synthetic")) anySynthetic = true;
        }
        if (!anyManual && !anySynthetic) return QStringLiteral("device_feedback");
        if (anyManual && anySynthetic)
            return anyFeedback ? QStringLiteral("mixed_all") : QStringLiteral("mixed_non_real");
        if (anyManual)
            return anyFeedback ? QStringLiteral("mixed_manual_feedback") : QStringLiteral("manual_input");
        return anyFeedback ? QStringLiteral("mixed_synthetic_feedback") : QStringLiteral("synthetic_demo");
    }

    bool CalibrationController::deviceConfirmed() const
    {
        if (!m_machine || m_type != Type::Tcp || !active().resultReady || !active().applied)
            return false;
        if (m_machine->toolTransactionState() != QStringLiteral("VERIFIED"))
            return false;
        const auto close = [](double a, double b) { return std::abs(a - b) <= 1e-3; };
        const QVariantMap result = active().result;
        const QVariantMap frame = m_machine->toolFrame();
        const QVariantMap load = m_machine->toolLoad();
        return close(result.value(QStringLiteral("x")).toDouble(), frame.value(QStringLiteral("x")).toDouble())
            && close(result.value(QStringLiteral("y")).toDouble(), frame.value(QStringLiteral("y")).toDouble())
            && close(result.value(QStringLiteral("z")).toDouble(), frame.value(QStringLiteral("z")).toDouble())
            && close(result.value(QStringLiteral("a")).toDouble(), frame.value(QStringLiteral("a")).toDouble())
            && close(result.value(QStringLiteral("b")).toDouble(), frame.value(QStringLiteral("b")).toDouble())
            && close(result.value(QStringLiteral("c")).toDouble(), frame.value(QStringLiteral("c")).toDouble())
            && close(m_toolMass, load.value(QStringLiteral("massKg")).toDouble())
            && close(m_toolCogX, load.value(QStringLiteral("cogX")).toDouble())
            && close(m_toolCogY, load.value(QStringLiteral("cogY")).toDouble())
            && close(m_toolCogZ, load.value(QStringLiteral("cogZ")).toDouble());
    }

    QVariantMap CalibrationController::resultStatus() const
    {
        QVariantMap status;
        status.insert(QStringLiteral("computed"), resultReady());
        status.insert(QStringLiteral("saved"), saved());
        status.insert(QStringLiteral("localApplied"), applied());
        status.insert(QStringLiteral("deviceConfirmed"), deviceConfirmed());
        // 现场验收由独立记录表达，软件结果恒为未现场验收且未经硬件验收。
        status.insert(QStringLiteral("fieldAccepted"), false);
        status.insert(QStringLiteral("source"), resultSource());
        status.insert(QStringLiteral("hardwareValidated"), false);
        status.insert(QStringLiteral("mode"), m_type == Type::None ? QString() : QStringLiteral("demo"));
        status.insert(QStringLiteral("deviceState"),
                      m_type == Type::Tcp && m_machine
                          ? m_machine->toolTransactionState() : QStringLiteral("not_applicable"));
        status.insert(QStringLiteral("toolVersion"),
                      m_type == Type::Tcp && m_machine
                          ? m_machine->toolVersion() : QString());
        return status;
    }

    bool CalibrationController::computeTcp()
    {
        // 完整位姿约束：[R_i, -I] [TCP, 接触点]^T = -p_i。
        // 对六列做带列主元的 Householder QR，避免法方程放大退化姿态的误差。
        const int n = sampleCount();
        const int rows = 3 * n;
        QVector<std::array<double, 6>> matrix(rows);
        QVector<double> rhs(rows);
        std::array<int, 6> order{{0, 1, 2, 3, 4, 5}};
        for (int i = 0; i < n; ++i) {
            double rotation[3][3];
            const auto &sample = active().samples[i];
            eulerToMatrix(sample.a, sample.b, sample.c, rotation);
            for (int axis = 0; axis < 3; ++axis) {
                auto &row = matrix[3 * i + axis];
                row.fill(0.0);
                for (int j = 0; j < 3; ++j) row[j] = rotation[axis][j];
                row[3 + axis] = -1.0;
                rhs[3 * i + axis] = -sample.position[axis];
            }
        }
        double firstPivot = 0.0;
        for (int k = 0; k < 6; ++k) {
            int pivot = k;
            double best = -1.0;
            for (int j = k; j < 6; ++j) {
                double norm = 0.0;
                for (int i = k; i < rows; ++i) norm += matrix[i][j] * matrix[i][j];
                if (norm > best) { best = norm; pivot = j; }
            }
            const double norm = std::sqrt(best);
            if (k == 0) firstPivot = norm;
            if (!std::isfinite(norm) || norm <= firstPivot * 1e-6) return false;
            for (int i = 0; i < rows; ++i) std::swap(matrix[i][k], matrix[i][pivot]);
            std::swap(order[k], order[pivot]);
            QVector<double> v(rows - k);
            for (int i = k; i < rows; ++i) v[i - k] = matrix[i][k];
            v[0] += std::copysign(norm, v[0]);
            double vv = 0.0;
            for (double value : v) vv += value * value;
            for (int j = k; j < 6; ++j) {
                double dot = 0.0;
                for (int i = k; i < rows; ++i) dot += v[i - k] * matrix[i][j];
                for (int i = k; i < rows; ++i) matrix[i][j] -= 2.0 * v[i - k] * dot / vv;
            }
            double dot = 0.0;
            for (int i = k; i < rows; ++i) dot += v[i - k] * rhs[i];
            for (int i = k; i < rows; ++i) rhs[i] -= 2.0 * v[i - k] * dot / vv;
        }
        double solution[6] = {}, sorted[6] = {};
        for (int i = 5; i >= 0; --i) {
            double value = rhs[i];
            for (int j = i + 1; j < 6; ++j) value -= matrix[i][j] * sorted[j];
            sorted[i] = value / matrix[i][i];
            if (!std::isfinite(sorted[i])) return false;
            solution[order[i]] = sorted[i];
        }
        double sumSquared = 0.0;
        for (const auto &sample : active().samples) {
            double rotation[3][3];
            eulerToMatrix(sample.a, sample.b, sample.c, rotation);
            for (int axis = 0; axis < 3; ++axis) {
                double delta = sample.position[axis] - solution[3 + axis];
                for (int j = 0; j < 3; ++j) delta += rotation[axis][j] * solution[j];
                sumSquared += delta * delta;
            }
        }
        active().currentError = std::sqrt(sumSquared / n); // 工具尖端三维位置 RMS，单位 mm。
        active().contactPoint = QVector3D(solution[3], solution[4], solution[5]);
        active().hasContact = true;
        const double radius = std::sqrt(solution[0]*solution[0] + solution[1]*solution[1] + solution[2]*solution[2]);
        active().result = QVariantMap{
            {"type", "tcp"}, {"x", solution[0]}, {"y", solution[1]}, {"z", solution[2]},
            {"a", 0.0}, {"b", 0.0}, {"c", 0.0},
            // 四点法只约束工具尖端位置，无法确定工具方向：
            // 显式标注姿态不可用，避免把占位 0 当作真实姿态结果。
            {"orientationAvailable", false},
            {"orientationNote", "四点法只解位置，工具姿态不可用（未标定方向）"},
            {"contactX", solution[3]}, {"contactY", solution[4]}, {"contactZ", solution[5]},
            {"radiusMm", radius}, {"massKg", m_toolMass},
            {"cogX", m_toolCogX}, {"cogY", m_toolCogY}, {"cogZ", m_toolCogZ},
            {"errorMm", active().currentError}, {"errorMetric", "tip_position_rms"}, {"samples", n},
            {"mode", "demo"}, {"hardwareValidated", false}};
        active().resultSummary = QStringLiteral("TCP  X %1 / Y %2 / Z %3 mm")
            .arg(solution[0], 0, 'f', 2).arg(solution[1], 0, 'f', 2).arg(solution[2], 0, 'f', 2);
        return true;
    }

    bool CalibrationController::computeHandEye()
    {
        QVector<Mat4> flange;
        QVector<Mat4> target;
        flange.reserve(active().samples.size());
        target.reserve(active().samples.size());
        
        for (const Sample &s : active().samples)
        {
            if (!s.hasTarget)
                return false;
            flange.append(poseToMat(s.position.x(), s.position.y(), s.position.z(), s.a, s.b, s.c));
            target.append(poseToMat(s.targetPosition.x(), s.targetPosition.y(), s.targetPosition.z(),
                                    s.targetA, s.targetB, s.targetC));
            
        }

        const bool eyeInHand = m_mounting == QStringLiteral("eye_in_hand");
        QVector<Mat4> pairsA;
        QVector<Mat4> pairsB;
        for (int i = 0; i < flange.size(); ++i)
        {
            for (int j = i + 1; j < flange.size(); ++j)
            {
                if (eyeInHand)
                {
                    // 眼在手上：A = F_j^{-1} F_i，B = T_j T_i^{-1}，解 X = 法兰→相机。
                    pairsA.append(multiply(rigidInverse(flange[j]), flange[i]));
                    pairsB.append(multiply(target[j], rigidInverse(target[i])));
                }
                else
                {
                    // 眼在手外：A = F_i^{-1} F_j，B = T_i^{-1} T_j，解 X = 法兰→标定板。
                    pairsA.append(multiply(rigidInverse(flange[i]), flange[j]));
                    pairsB.append(multiply(rigidInverse(target[i]), target[j]));
                }
            }
        }

        Mat4 x;
        if (!solveAxXb(pairsA, pairsB, x))
            return false;

        Mat4 output = x;
        QString parent = QStringLiteral("flange");
        QString child = QStringLiteral("camera");

        if (eyeInHand)
        {
            // 眼在手上：F_i X T_i 应恒等于标定板在基座中的位姿。
            Mat4 ref = identity4();
            QVector3D refTranslation(0, 0, 0);
            for (int i = 0; i < flange.size(); ++i)
            {
                const Mat4 p = multiply(multiply(flange[i], x), target[i]);
                refTranslation += translationOf(p);
                if (i == 0)
                    ref = p;
            }
            refTranslation /= flange.size();
            double rr[3][3];
            rotationOf(ref, rr);
            const Mat4 reference = fromRt(rr, refTranslation);

            double error = 0.0;
            for (int i = 0; i < flange.size(); ++i)
            {
                const Mat4 p = multiply(multiply(flange[i], x), target[i]);
                const Mat4 e = multiply(rigidInverse(reference), p);
                double er[3][3];
                rotationOf(e, er);
                const double trace = er[0][0] + er[1][1] + er[2][2];
                const double angle = std::acos(std::max(-1.0, std::min(1.0, (trace - 1.0) * 0.5)));
                error += translationOf(e).length() + angle * 180.0 / kPi;
            }
            active().currentError = error / flange.size();
        }
        else
        {
            // 眼在手外：由 X 反算 Z = F X T^{-1}（基座→相机）。
            QVector3D zTranslation(0, 0, 0);
            Mat4 zRef = identity4();
            for (int i = 0; i < flange.size(); ++i)
            {
                const Mat4 z = multiply(multiply(flange[i], x), rigidInverse(target[i]));
                zTranslation += translationOf(z);
                if (i == 0)
                    zRef = z;
            }
            zTranslation /= flange.size();
            double zr[3][3];
            rotationOf(zRef, zr);
            output = fromRt(zr, zTranslation);
            parent = QStringLiteral("base");

            double error = 0.0;
            for (int i = 0; i < flange.size(); ++i)
            {
                const Mat4 e = multiply(multiply(multiply(rigidInverse(output), flange[i]), x), rigidInverse(target[i]));
                double er[3][3];
                rotationOf(e, er);
                const double trace = er[0][0] + er[1][1] + er[2][2];
                const double angle = std::acos(std::max(-1.0, std::min(1.0, (trace - 1.0) * 0.5)));
                error += translationOf(e).length() + angle * 180.0 / kPi;
            }
            active().currentError = error / flange.size();
        }

        double euler[3][3];
        rotationOf(output, euler);
        double oa = 0.0, ob = 0.0, oc = 0.0;
        matrixToEuler(euler, oa, ob, oc);
        const QVector3D translation = translationOf(output);

        active().result = QVariantMap{
            {"type", "hand_eye"}, {"parent", parent}, {"child", child},
            {"mounting", m_mounting},
            {"x", translation.x()}, {"y", translation.y()}, {"z", translation.z()},
            {"a", oa}, {"b", ob}, {"c", oc},
            {"errorMm", active().currentError}, {"samples", flange.size()},
            {"mode", "demo"}, {"hardwareValidated", false}};
        active().resultSummary = QStringLiteral("%1→%2  X %3 / Y %4 / Z %5 mm，A %6°")
                              .arg(parent, child)
                              .arg(translation.x(), 0, 'f', 1)
                              .arg(translation.y(), 0, 'f', 1)
                              .arg(translation.z(), 0, 'f', 1)
                              .arg(oa, 0, 'f', 1);
        return true;
    }

} // namespace sanding_ui
