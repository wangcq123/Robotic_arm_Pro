/**
 * @file grinding_tool_poses.cpp
 * @brief V1.17 工件定位与工具姿态纯离线计算实现。
 */
#include "sanding_ui/grinding_tool_poses.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QElapsedTimer>
#include <cmath>

namespace sanding_ui {

namespace {
constexpr double kPi = 3.14159265358979323846;
using V3 = std::array<double, 3>;
bool finiteNumber(double v) { return std::isfinite(v); }
bool finite3(const V3 &v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }
double dot3(const V3 &a, const V3 &b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
V3 cross3(const V3 &a, const V3 &b) { return {{a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]}}; }
double norm3(const V3 &v) { return std::sqrt(dot3(v, v)); }
bool norm3n(V3 &v) { const double n=norm3(v); if(!std::isfinite(n)||n<1e-9) return false; for(double &x:v)x/=n; return true; }
V3 add3(const V3 &a, const V3 &b){ return {{a[0]+b[0],a[1]+b[1],a[2]+b[2]}}; }
V3 sub3(const V3 &a, const V3 &b){ return {{a[0]-b[0],a[1]-b[1],a[2]-b[2]}}; }
double dist3(const V3 &a, const V3 &b){ return norm3(sub3(a,b)); }

void eulerToMatrix(double aDeg, double bDeg, double cDeg, double r[3][3]) {
    const double a=aDeg*kPi/180.0, b=bDeg*kPi/180.0, c=cDeg*kPi/180.0;
    const double ca=std::cos(a), sa=std::sin(a), cb=std::cos(b), sb=std::sin(b), cc=std::cos(c), sc=std::sin(c);
    r[0][0]=ca*cb; r[0][1]=ca*sb*sc-sa*cc; r[0][2]=ca*sb*cc+sa*sc;
    r[1][0]=sa*cb; r[1][1]=sa*sb*sc+ca*cc; r[1][2]=sa*sb*cc-ca*sc;
    r[2][0]=-sb;   r[2][1]=cb*sc;          r[2][2]=cb*cc;
}

bool matrixToEuler(const double r[3][3], double &a, double &b, double &c, bool &gimbal) {
    gimbal = false;
    const double sinB = std::max(-1.0, std::min(1.0, -r[2][0]));
    b = std::asin(sinB);
    if (std::abs(std::cos(b)) < 1e-7) {
        gimbal = true;
        a = 0.0;
        c = std::atan2(-r[0][1], r[1][1]);
    } else {
        a = std::atan2(r[1][0], r[0][0]);
        c = std::atan2(r[2][1], r[2][2]);
    }
    a *= 180.0/kPi; b *= 180.0/kPi; c *= 180.0/kPi;
    return std::isfinite(a)&&std::isfinite(b)&&std::isfinite(c);
}

std::array<double,4> matrixToQuat(const double r[3][3]) {
    std::array<double,4> q{{0,0,0,1}};
    const double tr = r[0][0]+r[1][1]+r[2][2];
    if (tr > 0.0) {
        const double s = std::sqrt(tr+1.0)*2.0;
        q[3]=0.25*s; q[0]=(r[2][1]-r[1][2])/s; q[1]=(r[0][2]-r[2][0])/s; q[2]=(r[1][0]-r[0][1])/s;
    } else if (r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
        const double s=std::sqrt(1.0+r[0][0]-r[1][1]-r[2][2])*2.0;
        q[3]=(r[2][1]-r[1][2])/s; q[0]=0.25*s; q[1]=(r[0][1]+r[1][0])/s; q[2]=(r[0][2]+r[2][0])/s;
    } else if (r[1][1] > r[2][2]) {
        const double s=std::sqrt(1.0+r[1][1]-r[0][0]-r[2][2])*2.0;
        q[3]=(r[0][2]-r[2][0])/s; q[0]=(r[0][1]+r[1][0])/s; q[1]=0.25*s; q[2]=(r[1][2]+r[2][1])/s;
    } else {
        const double s=std::sqrt(1.0+r[2][2]-r[0][0]-r[1][1])*2.0;
        q[3]=(r[1][0]-r[0][1])/s; q[0]=(r[0][2]+r[2][0])/s; q[1]=(r[1][2]+r[2][1])/s; q[2]=0.25*s;
    }
    const double n=std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);
    if (n>0) for(double &x:q)x/=n;
    if (q[3] < 0) for(double &x:q)x=-x;
    return q;
}

void quatToMatrix(const std::array<double,4> &qIn, double r[3][3]) {
    std::array<double,4> q=qIn;
    const double n=std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);
    if (n<1e-12) { q={{0,0,0,1}}; } else for(double &x:q)x/=n;
    const double x=q[0], y=q[1], z=q[2], w=q[3];
    r[0][0]=1-2*(y*y+z*z); r[0][1]=2*(x*y-z*w); r[0][2]=2*(x*z+y*w);
    r[1][0]=2*(x*y+z*w); r[1][1]=1-2*(x*x+z*z); r[1][2]=2*(y*z-x*w);
    r[2][0]=2*(x*z-y*w); r[2][1]=2*(y*z+x*w); r[2][2]=1-2*(x*x+y*y);
}

double rotationAngleDeg(const RigidPose &a, const RigidPose &b) {
    const auto qa=a.rotationQuaternion(), qb=b.rotationQuaternion();
    const double d=std::abs(qa[0]*qb[0]+qa[1]*qb[1]+qa[2]*qb[2]+qa[3]*qb[3]);
    return 2.0*std::acos(std::max(-1.0,std::min(1.0,d)))*180.0/kPi;
}

QVariantMap issueMap(const QString &code, const QString &field, const QString &message, const QVariantMap &extra = {}) {
    QVariantMap m = extra;
    m.insert(QStringLiteral("code"), code);
    m.insert(QStringLiteral("field"), field);
    m.insert(QStringLiteral("message"), message);
    return m;
}

RigidPose composeOrIdentity(const RigidPose &second, const RigidPose &first) {
    RigidPose out;
    QString error;
    if (!composeRigidPoses(second, first, out, error)) return RigidPose{};
    return out;
}
} // namespace

RigidPose RigidPose::identity(const QString &from, const QString &to) {
    RigidPose p; p.fromFrame=from; p.toFrame=to; p.unit=QStringLiteral("mm");
    p.rotation={{1,0,0,0,1,0,0,0,1}}; p.translation={{0,0,0}};
    return p;
}

RigidPose RigidPose::fromTaylorAngles(double x, double y, double z, double a, double b, double c,
                                     const QString &from, const QString &to) {
    RigidPose p; p.fromFrame=from; p.toFrame=to; p.unit=QStringLiteral("mm");
    p.translation={{x,y,z}};
    double r[3][3]; eulerToMatrix(a,b,c,r);
    for (int i=0;i<3;++i) for(int j=0;j<3;++j) p.rotation[size_t(i*3+j)] = r[i][j];
    return p;
}

bool RigidPose::validate(QString &error) const {
    if (fromFrame.trimmed().isEmpty() || toFrame.trimmed().isEmpty() || fromFrame==toFrame) {
        error = QStringLiteral("变换方向/坐标系缺失或相同（需显式标明 fromFrame→toFrame）");
        return false;
    }
    if (fromFrame.size()>64 || toFrame.size()>64) { error = QStringLiteral("坐标系名称过长"); return false; }
    if (unit != QStringLiteral("mm")) { error = QStringLiteral("变换单位缺失或非法（必须为 mm）"); return false; }
    if (!finite3(translation)) { error = QStringLiteral("变换平移包含非有限值"); return false; }
    for (double v : rotation) if (!std::isfinite(v)) { error = QStringLiteral("变换旋转包含非有限值"); return false; }
    const double *r = rotation.data();
    for (int i=0;i<3;++i) for(int j=0;j<3;++j) {
        double d=0; for(int k=0;k<3;++k) d += r[i*3+k]*r[j*3+k];
        if (std::abs(d - (i==j?1.0:0.0)) > 1e-4) { error = QStringLiteral("变换旋转矩阵非正交"); return false; }
    }
    const double det = r[0]*(r[4]*r[8]-r[5]*r[7]) - r[1]*(r[3]*r[8]-r[5]*r[6]) + r[2]*(r[3]*r[7]-r[4]*r[6]);
    if (std::abs(det - 1.0) > 1e-4) { error = QStringLiteral("变换旋转矩阵行列式非 +1（含镜像或退化）"); return false; }
    if (norm3(translation) > 1e7) { error = QStringLiteral("变换平移超出范围"); return false; }
    return true;
}

QVariantMap RigidPose::toVariant() const {
    return QVariantMap{{QStringLiteral("from"), fromFrame}, {QStringLiteral("to"), toFrame},
                       {QStringLiteral("unit"), unit},
                       {QStringLiteral("rotation"), QVariantList{rotation[0],rotation[1],rotation[2],rotation[3],rotation[4],rotation[5],rotation[6],rotation[7],rotation[8]}},
                       {QStringLiteral("translation"), QVariantList{translation[0],translation[1],translation[2]}}};
}

bool RigidPose::fromVariant(const QVariantMap &value, RigidPose &pose, QString &error) {
    RigidPose parsed;
    parsed.fromFrame=value.value(QStringLiteral("from")).toString();
    parsed.toFrame=value.value(QStringLiteral("to")).toString();
    parsed.unit=value.value(QStringLiteral("unit")).toString();
    const QVariantList rot=value.value(QStringLiteral("rotation")).toList();
    const QVariantList tr=value.value(QStringLiteral("translation")).toList();
    if (rot.size()!=9 || tr.size()!=3) { error = QStringLiteral("变换旋转/平移字段缺失"); return false; }
    for(int i=0;i<9;++i){ bool ok=false; parsed.rotation[size_t(i)]=rot[i].toDouble(&ok); if(!ok||!std::isfinite(parsed.rotation[size_t(i)])){ error=QStringLiteral("变换旋转包含无效值"); return false; } }
    for(int i=0;i<3;++i){ bool ok=false; parsed.translation[size_t(i)]=tr[i].toDouble(&ok); if(!ok||!std::isfinite(parsed.translation[size_t(i)])){ error=QStringLiteral("变换平移包含无效值"); return false; } }
    if (!parsed.validate(error)) return false;
    pose=parsed; return true;
}

V3 RigidPose::mapVector(const V3 &v) const {
    const double *r=rotation.data();
    return {{r[0]*v[0]+r[1]*v[1]+r[2]*v[2], r[3]*v[0]+r[4]*v[1]+r[5]*v[2], r[6]*v[0]+r[7]*v[1]+r[8]*v[2]}};
}
V3 RigidPose::mapPoint(const V3 &p) const { return add3(mapVector(p), translation); }
std::array<double,4> RigidPose::rotationQuaternion() const {
    const double *r=rotation.data();
    const double r2[3][3]={{r[0],r[1],r[2]},{r[3],r[4],r[5]},{r[6],r[7],r[8]}};
    return matrixToQuat(r2);
}

bool composeRigidPoses(const RigidPose &second, const RigidPose &first, RigidPose &out, QString &error) {
    QString e;
    if (!first.validate(e) || !second.validate(e)) { error=e; return false; }
    if (first.toFrame != second.fromFrame) { error = QStringLiteral("变换坐标系不衔接：%1→%2 与 %3→%4").arg(first.fromFrame,first.toFrame,second.fromFrame,second.toFrame); return false; }
    RigidPose res;
    res.fromFrame=first.fromFrame; res.toFrame=second.toFrame; res.unit=QStringLiteral("mm");
    for (int i=0;i<3;++i) for(int j=0;j<3;++j) {
        double s=0; for(int k=0;k<3;++k) s += second.rotation[size_t(i*3+k)]*first.rotation[size_t(k*3+j)];
        res.rotation[size_t(i*3+j)]=s;
    }
    res.translation = second.mapPoint(first.translation);
    if (!res.validate(error)) return false;
    out=res; return true;
}

bool invertRigidPose(const RigidPose &input, RigidPose &out, QString &error) {
    if (!input.validate(error)) return false;
    RigidPose inv;
    inv.fromFrame=input.toFrame; inv.toFrame=input.fromFrame; inv.unit=input.unit;
    for (int i=0;i<3;++i) for(int j=0;j<3;++j) inv.rotation[size_t(i*3+j)] = input.rotation[size_t(j*3+i)];
    inv.translation = inv.mapVector({{-input.translation[0],-input.translation[1],-input.translation[2]}});
    if (!inv.validate(error)) return false;
    out=inv; return true;
}

QString rigidPoseDigest(const RigidPose &pose) {
    const QByteArray data = QJsonDocument::fromVariant(pose.toVariant()).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}
QString grindingPathPlanDigest(const GrindingPathPlan &plan) {
    const QByteArray data = QJsonDocument::fromVariant(plan.toVariant()).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

// ── 2.1 坐标链验证 ─────────────────────────────────────────────────────────
bool CoordinateChainRequest::validate(QVariantList *issues) const
{
    QVariantList local;
    auto add=[&](const QString &field,const QString &code,const QString &msg){ local.push_back(issueMap(code,field,msg)); };
    if (mounting != QStringLiteral("eye_in_hand") && mounting != QStringLiteral("eye_to_hand"))
        add(QStringLiteral("mounting"),QStringLiteral("CHAIN_MOUNTING_INVALID"),QStringLiteral("安装方式必须为 eye_in_hand/eye_to_hand"));
    QString e;
    if (!baseToWorkpiece.validate(e)) add(QStringLiteral("baseToWorkpiece"),QStringLiteral("CHAIN_FIXTURE_INVALID"),e);
    if (!cameraExtrinsic.validate(e)) add(QStringLiteral("cameraExtrinsic"),QStringLiteral("CHAIN_EXTRINSIC_INVALID"),e);
    if (mounting==QStringLiteral("eye_in_hand") && !baseToFlange.validate(e))
        add(QStringLiteral("baseToFlange"),QStringLiteral("CHAIN_FLANGE_MISSING"),e);
    if (mounting==QStringLiteral("eye_to_hand")) {
        const QString &f=cameraExtrinsic.fromFrame, &t=cameraExtrinsic.toFrame;
        if (f!=QStringLiteral("camera") || t!=QStringLiteral("base"))
            add(QStringLiteral("cameraExtrinsic"),QStringLiteral("CHAIN_DIRECTION_INVALID"),QStringLiteral("眼在手外外参必须为 camera→base"));
    }
    if (mounting==QStringLiteral("eye_in_hand") && cameraExtrinsic.fromFrame==QStringLiteral("camera") && cameraExtrinsic.toFrame!=QStringLiteral("flange"))
        add(QStringLiteral("cameraExtrinsic"),QStringLiteral("CHAIN_DIRECTION_INVALID"),QStringLiteral("眼在手上外参必须为 camera→flange"));
    if (baseToWorkpiece.fromFrame!=QStringLiteral("workpiece") || baseToWorkpiece.toFrame!=QStringLiteral("base"))
        add(QStringLiteral("baseToWorkpiece"),QStringLiteral("CHAIN_DIRECTION_INVALID"),QStringLiteral("夹具变换必须为 workpiece→base"));
    if (mounting==QStringLiteral("eye_in_hand") && (baseToFlange.fromFrame!=QStringLiteral("flange") || baseToFlange.toFrame!=QStringLiteral("base")))
        add(QStringLiteral("baseToFlange"),QStringLiteral("CHAIN_DIRECTION_INVALID"),QStringLiteral("采集法兰位姿必须为 flange→base"));
    if (workpiecePoints.empty() || workpiecePoints.size()!=cameraPoints.size() || workpiecePoints.size()>100000)
        add(QStringLiteral("points"),QStringLiteral("CHAIN_POINTS_INVALID"),QStringLiteral("已知点与相机观测点数量必须一致且非空"));
    for (const auto &p : workpiecePoints) if (!finite3(p)) add(QStringLiteral("workpiecePoints"),QStringLiteral("CHAIN_POINT_INVALID"),QStringLiteral("已知点包含非有限值"));
    for (const auto &p : cameraPoints) if (!finite3(p)) add(QStringLiteral("cameraPoints"),QStringLiteral("CHAIN_POINT_INVALID"),QStringLiteral("相机观测点包含非有限值"));
    if (!finiteNumber(maxErrorMm) || maxErrorMm<=0.0 || maxErrorMm>1000.0)
        add(QStringLiteral("maxErrorMm"),QStringLiteral("CHAIN_THRESHOLD_INVALID"),QStringLiteral("基准点误差阈值必须为正有限值"));
    if (!finiteNumber(maxRoundTripErrorMm) || maxRoundTripErrorMm<=0.0 || maxRoundTripErrorMm>1000.0)
        add(QStringLiteral("maxRoundTripErrorMm"),QStringLiteral("CHAIN_THRESHOLD_INVALID"),QStringLiteral("往返误差阈值必须为正有限值"));
    if (!local.isEmpty()) { if(issues) issues->append(local); return false; }
    return true;
}

CoordinateChainResult validateCoordinateChain(const CoordinateChainRequest &request)
{
    CoordinateChainResult result;
    result.mounting=request.mounting;
    QVariantList issues;
    if (!request.validate(&issues)) {
        result.status=QStringLiteral("INVALID");
        result.error=issues.first().toMap().value(QStringLiteral("message")).toString();
        return result;
    }
    RigidPose baseToCamera;
    QString error;
    if (request.mounting==QStringLiteral("eye_in_hand")) {
        if (!composeRigidPoses(request.baseToFlange, request.cameraExtrinsic, baseToCamera, error)) {
            result.status=QStringLiteral("FAILED"); result.error=error; return result;
        }
    } else {
        baseToCamera=request.cameraExtrinsic;
    }
    RigidPose inverseBaseToCamera, inverseFixture;
    if (!invertRigidPose(baseToCamera, inverseBaseToCamera, error) ||
        !invertRigidPose(request.baseToWorkpiece, inverseFixture, error)) {
        result.status=QStringLiteral("FAILED"); result.error=error; return result;
    }
    double maxRef=0.0, maxRound=0.0;
    for (size_t i=0;i<request.workpiecePoints.size();++i) {
        if (!finiteNumber(maxRef)) break;
        const V3 baseFromCamera = baseToCamera.mapPoint(request.cameraPoints[i]);
        const V3 baseFromFixture = request.baseToWorkpiece.mapPoint(request.workpiecePoints[i]);
        maxRef = std::max(maxRef, dist3(baseFromCamera, baseFromFixture));
        const V3 backCamera = inverseBaseToCamera.mapPoint(baseFromCamera);
        maxRound = std::max(maxRound, dist3(backCamera, request.cameraPoints[i]));
        const V3 backWork = inverseFixture.mapPoint(baseFromFixture);
        maxRound = std::max(maxRound, dist3(backWork, request.workpiecePoints[i]));
    }
    result.baseToCamera=baseToCamera;
    result.pointCount=int(request.workpiecePoints.size());
    result.maxReferenceErrorMm=maxRef;
    result.maxRoundTripErrorMm=maxRound;
    result.ok = maxRef <= request.maxErrorMm + 1e-9 && maxRound <= request.maxRoundTripErrorMm + 1e-9;
    result.status = result.ok ? QStringLiteral("PASSED") : QStringLiteral("FAILED");
    if (!result.ok) {
        if (maxRef > request.maxErrorMm + 1e-9)
            result.error=QStringLiteral("基准点误差 %1 mm 超过阈值 %2 mm").arg(maxRef,0,'f',4).arg(request.maxErrorMm,0,'f',4);
        else
            result.error=QStringLiteral("正反变换往返误差 %1 mm 超过阈值 %2 mm").arg(maxRound,0,'f',6).arg(request.maxRoundTripErrorMm,0,'f',6);
        result.status=QStringLiteral("FAILED");
    }
    return result;
}

QVariantMap CoordinateChainResult::toVariant() const {
    return QVariantMap{{QStringLiteral("ok"),ok},{QStringLiteral("status"),status},{QStringLiteral("error"),error},
                       {QStringLiteral("mounting"),mounting},{QStringLiteral("pointCount"),pointCount},
                       {QStringLiteral("maxReferenceErrorMm"),maxReferenceErrorMm},
                       {QStringLiteral("maxRoundTripErrorMm"),maxRoundTripErrorMm},
                       {QStringLiteral("baseToCamera"),baseToCamera.toVariant()},
                       {QStringLiteral("hardwareValidated"),false}};
}

// ── 2.2 标定来源复核 ───────────────────────────────────────────────────────
PoseSourceReview reviewCalibrationPoseSources(const CalibrationPoseSources &sources)
{
    PoseSourceReview r;
    auto issue=[&](const QString &code,const QString &kind,const QString &msg){
        r.issues.push_back(issueMap(code,kind,msg));
        if (kind==QStringLiteral("missing")) r.missing << code; else r.mismatched << code;
    };
    QString e;
    if (!sources.hasHandEye || !sources.handEye.validate(e))
        issue(QStringLiteral("HAND_EYE_MISSING"),QStringLiteral("missing"),
              QStringLiteral("缺少有效手眼标定：") + (e.isEmpty()?QStringLiteral("未提供结果"):e));
    if (!sources.hasWorkpieceFixture || !sources.baseToWorkpiece.validate(e))
        issue(QStringLiteral("WORKPIECE_POSE_MISSING"),QStringLiteral("missing"),QStringLiteral("缺少有效工件/夹具定位位姿"));
    if (!sources.hasFlangePose || !sources.baseToFlange.validate(e))
        issue(QStringLiteral("FLANGE_POSE_MISSING"),QStringLiteral("missing"),QStringLiteral("缺少有效法兰位姿"));
    else if (!sources.flangeOrientationValid)
        issue(QStringLiteral("FLANGE_ORIENTATION_MISSING"),QStringLiteral("missing"),QStringLiteral("法兰姿态不可用"));
    if (!sources.hasCameraTarget || !sources.cameraToTarget.validate(e))
        issue(QStringLiteral("CAMERA_TARGET_MISSING"),QStringLiteral("missing"),QStringLiteral("缺少有效相机目标位姿"));
    else if (!sources.cameraTargetOrientationValid)
        issue(QStringLiteral("CAMERA_ORIENTATION_MISSING"),QStringLiteral("missing"),QStringLiteral("相机目标姿态不可用"));
    if (!sources.hasTcpResult)
        issue(QStringLiteral("TCP_RESULT_MISSING"),QStringLiteral("missing"),QStringLiteral("缺少 TCP 标定结果"));
    else if (!sources.tcpOrientationAvailable)
        issue(QStringLiteral("TCP_ORIENTATION_MISSING"),QStringLiteral("missing"),
              QStringLiteral("仅有四点法位置结果，工具姿态缺失；禁止用零旋转补齐完整位姿"));
    if (sources.hasHandEye && finiteNumber(sources.handEyeErrorMm) && sources.handEyeErrorMm > sources.maxHandEyeErrorMm)
        issue(QStringLiteral("HAND_EYE_ERROR_EXCEEDED"),QStringLiteral("mismatch"),
              QStringLiteral("手眼误差 %1 mm 超过阈值 %2 mm").arg(sources.handEyeErrorMm,0,'f',3).arg(sources.maxHandEyeErrorMm,0,'f',3));
    if (sources.mounting != QStringLiteral("eye_in_hand") && sources.mounting != QStringLiteral("eye_to_hand") &&
        !sources.mounting.isEmpty())
        issue(QStringLiteral("MOUNTING_INVALID"),QStringLiteral("mismatch"),QStringLiteral("相机安装方式非法"));
    if (sources.hasCameraTarget && sources.hasFlangePose && sources.cameraTimestampMs > 0 && sources.flangeTimestampMs > 0) {
        const qint64 skew=qAbs(sources.cameraTimestampMs - sources.flangeTimestampMs);
        if (sources.maxSourceSkewMs <= 0 || skew > sources.maxSourceSkewMs)
            issue(QStringLiteral("CAMERA_FLANGE_TIME_MISMATCH"),QStringLiteral("mismatch"),
                  QStringLiteral("相机与法兰时间差 %1 ms 超过阈值 %2 ms；来源失配").arg(skew).arg(sources.maxSourceSkewMs));
    }
    if (sources.mounting==QStringLiteral("eye_in_hand") && sources.hasHandEye) {
        if (!sources.hasFlangePose)
            issue(QStringLiteral("CAPTURE_FLANGE_MISSING"),QStringLiteral("missing"),QStringLiteral("眼在手上缺少采集时法兰位姿"));
        else if (sources.captureFlangeTimestampMs > 0 && sources.flangeTimestampMs > 0 &&
                 qAbs(sources.captureFlangeTimestampMs - sources.flangeTimestampMs) > sources.maxSourceSkewMs)
            issue(QStringLiteral("CAPTURE_FLANGE_TIME_MISMATCH"),QStringLiteral("mismatch"),QStringLiteral("采集时法兰位姿与当前来源时间不匹配"));
    }
    r.complete = r.missing.isEmpty() && r.mismatched.isEmpty();
    r.ok = r.complete;
    if (!r.ok) r.error = r.issues.isEmpty()?QStringLiteral("标定来源不完整"):r.issues.front().toMap().value(QStringLiteral("message")).toString();
    return r;
}

QVariantMap PoseSourceReview::toVariant() const {
    return QVariantMap{{QStringLiteral("ok"),ok},{QStringLiteral("complete"),complete},{QStringLiteral("error"),error},
                       {QStringLiteral("missing"),missing},{QStringLiteral("mismatched"),mismatched},{QStringLiteral("issues"),issues}};
}

// ── 2.3 工具几何补偿 ───────────────────────────────────────────────────────
bool ToolGeometryParameters::validate(QVariantList *issues) const
{
    QVariantList local;
    auto add=[&](const QString &field,const QString &code,const QString &msg){ local.push_back(issueMap(code,field,msg)); };
    if (!finiteNumber(tiltDeg) || tiltDeg < -89.0 || tiltDeg > 89.0) add(QStringLiteral("tiltDeg"),QStringLiteral("TOOL_TILT_INVALID"),QStringLiteral("倾角必须在 (-89,89)° 内"));
    if (!finiteNumber(toolOffsetMm) || toolOffsetMm <= 0.0 || toolOffsetMm > 2000.0) add(QStringLiteral("toolOffsetMm"),QStringLiteral("TOOL_OFFSET_INVALID"),QStringLiteral("工具偏置必须大于 0 且不超过 2000 mm"));
    if (!finiteNumber(wearOffsetMm) || wearOffsetMm < 0.0 || wearOffsetMm > 1000.0 || wearOffsetMm >= toolOffsetMm)
        add(QStringLiteral("wearOffsetMm"),QStringLiteral("TOOL_WEAR_INVALID"),QStringLiteral("磨损补偿必须非负且小于工具偏置"));
    if (wearVersion.trimmed().isEmpty() || wearVersion.size()>64) add(QStringLiteral("wearVersion"),QStringLiteral("TOOL_WEAR_VERSION_MISSING"),QStringLiteral("缺少磨损版本"));
    if (recipeId.trimmed().isEmpty() || recipeVersion.trimmed().isEmpty() || recipeId.size()>128 || recipeVersion.size()>128)
        add(QStringLiteral("recipe"),QStringLiteral("TOOL_RECIPE_MISSING"),QStringLiteral("缺少工具几何配方标识/版本"));
    if (!finiteNumber(maxContactErrorMm) || maxContactErrorMm <= 0.0 || maxContactErrorMm > 1000.0)
        add(QStringLiteral("maxContactErrorMm"),QStringLiteral("TOOL_ERROR_THRESHOLD_INVALID"),QStringLiteral("接触点误差阈值非法"));
    if (!finiteNumber(maxPoseJumpDeg) || maxPoseJumpDeg <= 0.0 || maxPoseJumpDeg > 180.0)
        add(QStringLiteral("maxPoseJumpDeg"),QStringLiteral("TOOL_JUMP_THRESHOLD_INVALID"),QStringLiteral("姿态突变阈值非法"));
    if (angularConvention.trimmed().isEmpty() || angularConvention.size()>64)
        add(QStringLiteral("angularConvention"),QStringLiteral("ANGULAR_CONVENTION_MISSING"),QStringLiteral("缺少控制柜姿态角约定"));
    if (!finiteNumber(maxRoundTripErrorDeg) || maxRoundTripErrorDeg <= 0.0 || maxRoundTripErrorDeg > 10.0)
        add(QStringLiteral("maxRoundTripErrorDeg"),QStringLiteral("ROUNDTRIP_THRESHOLD_INVALID"),QStringLiteral("往返姿态误差阈值非法"));
    if (!local.isEmpty()) { if(issues) issues->append(local); return false; }
    return true;
}

QVariantMap ToolGeometryParameters::toVariant() const {
    return QVariantMap{{QStringLiteral("tiltDeg"),tiltDeg},{QStringLiteral("toolOffsetMm"),toolOffsetMm},
                       {QStringLiteral("wearOffsetMm"),wearOffsetMm},{QStringLiteral("wearVersion"),wearVersion},
                       {QStringLiteral("recipeId"),recipeId},{QStringLiteral("recipeVersion"),recipeVersion},
                       {QStringLiteral("maxContactErrorMm"),maxContactErrorMm},{QStringLiteral("maxPoseJumpDeg"),maxPoseJumpDeg},
                       {QStringLiteral("angularConvention"),angularConvention},{QStringLiteral("maxRoundTripErrorDeg"),maxRoundTripErrorDeg}};
}

bool ToolGeometryParameters::fromVariant(const QVariantMap &v, ToolGeometryParameters &p, QVariantList *issues)
{
    ToolGeometryParameters parsed;
    auto num=[&](const QString &key,double &out)->bool{ bool ok=false; const double x=v.value(key).toDouble(&ok); if(!ok||!finiteNumber(x)) return false; out=x; return true; };
    if(!num(QStringLiteral("tiltDeg"),parsed.tiltDeg)||!num(QStringLiteral("toolOffsetMm"),parsed.toolOffsetMm)||
       !num(QStringLiteral("wearOffsetMm"),parsed.wearOffsetMm)||!num(QStringLiteral("maxContactErrorMm"),parsed.maxContactErrorMm)||
       !num(QStringLiteral("maxPoseJumpDeg"),parsed.maxPoseJumpDeg)||!num(QStringLiteral("maxRoundTripErrorDeg"),parsed.maxRoundTripErrorDeg)) {
        if(issues) issues->push_back(issueMap(QStringLiteral("TOOL_PARAM_SCHEMA"),QStringLiteral("tool"),QStringLiteral("工具几何参数缺失或非法")));
        return false;
    }
    parsed.wearVersion=v.value(QStringLiteral("wearVersion")).toString();
    parsed.recipeId=v.value(QStringLiteral("recipeId")).toString();
    parsed.recipeVersion=v.value(QStringLiteral("recipeVersion")).toString();
    parsed.angularConvention=v.value(QStringLiteral("angularConvention")).toString();
    if (!parsed.validate(issues)) return false;
    p=parsed; return true;
}

bool ToolPosePlanRequest::validate(QVariantList *issues) const
{
    QVariantList local;
    auto add=[&](const QString &field,const QString &code,const QString &msg){ local.push_back(issueMap(code,field,msg)); };
    if (pathDigest.isEmpty()) add(QStringLiteral("pathDigest"),QStringLiteral("TOOL_PATH_DIGEST_MISSING"),QStringLiteral("缺少路径摘要/版本"));
    QString e;
    if (!baseToWorkpiece.validate(e) || baseToWorkpiece.fromFrame!=QStringLiteral("workpiece") || baseToWorkpiece.toFrame!=QStringLiteral("base"))
        add(QStringLiteral("baseToWorkpiece"),QStringLiteral("TOOL_FIXTURE_INVALID"),e.isEmpty()?QStringLiteral("工件定位变换必须为 workpiece→base"):e);
    if (!tcpToFlange.validate(e) || tcpToFlange.fromFrame!=QStringLiteral("tcp") || tcpToFlange.toFrame!=QStringLiteral("flange"))
        add(QStringLiteral("tcpToFlange"),QStringLiteral("TOOL_TCP_FLANGE_INVALID"),e.isEmpty()?QStringLiteral("工具变换必须为 tcp→flange"):e);
    tool.validate(&local);
    if (samples.empty() || samples.size()>size_t(kMaxPathTotalPoints))
        add(QStringLiteral("samples"),QStringLiteral("TOOL_SAMPLES_INVALID"),QStringLiteral("接触样本为空或超过上限"));
    for (size_t i=0;i<samples.size() && i<1024;++i) {
        const auto &s=samples[i];
        if (!finite3(s.position)||!finite3(s.normal)||!finite3(s.tangent)||norm3(s.normal)<1e-9||norm3(s.tangent)<1e-9)
            add(QStringLiteral("samples[%1]").arg(i),QStringLiteral("TOOL_SAMPLE_INVALID"),QStringLiteral("接触样本包含非有限/退化法向切向"));
        if (s.hasKnownFlangePose) {
            QString fe; if(!s.knownBaseToFlange.validate(fe)||s.knownBaseToFlange.fromFrame!=QStringLiteral("flange")||s.knownBaseToFlange.toFrame!=QStringLiteral("base"))
                add(QStringLiteral("samples[%1].knownBaseToFlange").arg(i),QStringLiteral("TOOL_KNOWN_FLANGE_INVALID"),fe);
        }
    }
    if (baseVersion.trimmed().isEmpty()||baseVersion.size()>128) add(QStringLiteral("baseVersion"),QStringLiteral("TOOL_BASE_VERSION_MISSING"),QStringLiteral("缺少基座版本"));
    if (!finiteNumber(fixtureResidualMm)||fixtureResidualMm<0.0||!finiteNumber(maxFixtureResidualMm)||maxFixtureResidualMm<=0.0||maxFixtureResidualMm>1000.0)
        add(QStringLiteral("fixtureResidualMm"),QStringLiteral("TOOL_FIXTURE_RESIDUAL_INVALID"),QStringLiteral("夹具定位残差/阈值非法"));
    else if (fixtureResidualMm > maxFixtureResidualMm)
        add(QStringLiteral("fixtureResidualMm"),QStringLiteral("WORKPIECE_MOVED"),QStringLiteral("夹具定位残差 %1 mm 超过阈值 %2 mm，需重新定位").arg(fixtureResidualMm,0,'f',3).arg(maxFixtureResidualMm,0,'f',3));
    if (maxChecks<1000 || maxChecks>1000000000LL) add(QStringLiteral("maxChecks"),QStringLiteral("TOOL_BUDGET_INVALID"),QStringLiteral("工具位姿计算预算非法"));
    if (!local.isEmpty()) { if(issues) issues->append(local); return false; }
    return true;
}

RigidPose makeToolTransformInContact(const ToolGeometryParameters &tool)
{
    const double tiltRad = tool.tiltDeg * kPi / 180.0;
    const double s = std::sin(tiltRad), c = std::cos(tiltRad);
    const double L = std::max(0.0, tool.toolOffsetMm - tool.wearOffsetMm);
    // 接触系中 TCP 姿态：工具轴 Z=(s,0,c)，X=(c,0,-s)，Y=(0,1,0)；TCP 原点在接触系 (sL,0,cL)。
    // 该矩阵映射 tcp→contact。
    RigidPose t; t.fromFrame=QStringLiteral("tcp"); t.toFrame=QStringLiteral("contact"); t.unit=QStringLiteral("mm");
    t.rotation={{c,0,s, 0,1,0, -s,0,c}};
    t.translation={{s*L, 0.0, c*L}};
    return t;
}

bool solveToolContactPoint(const RigidPose &baseToWorkpiece, const RigidPose &baseToFlange,
                           const RigidPose &tcpToFlange, const ToolGeometryParameters &tool,
                           const V3 &normal, const V3 &tangent,
                           RigidPose &workpieceToContact, V3 &contactPoint, QString &error)
{
    Q_UNUSED(normal) Q_UNUSED(tangent)
    QString e;
    if (!baseToWorkpiece.validate(e) || !baseToFlange.validate(e) || !tcpToFlange.validate(e) ||
        baseToWorkpiece.fromFrame!=QStringLiteral("workpiece") || baseToWorkpiece.toFrame!=QStringLiteral("base") ||
        baseToFlange.fromFrame!=QStringLiteral("flange") || baseToFlange.toFrame!=QStringLiteral("base") ||
        tcpToFlange.fromFrame!=QStringLiteral("tcp") || tcpToFlange.toFrame!=QStringLiteral("flange")) {
        error=QStringLiteral("反算接触点变换方向/坐标系非法"); return false;
    }
    QVariantList issues;
    if (!tool.validate(&issues)) { error=issues.first().toMap().value(QStringLiteral("message")).toString(); return false; }
    // 已知法兰位姿 -> TCP 基座位姿 -> 工件系 TCP -> 反算接触系（contact->workpiece）。
    RigidPose baseToTcp;
    if (!composeRigidPoses(baseToFlange, tcpToFlange, baseToTcp, e)) { error=e; return false; }
    RigidPose baseToWorkInv;
    if (!invertRigidPose(baseToWorkpiece, baseToWorkInv, e)) { error=e; return false; }
    RigidPose workToTcp;
    if (!composeRigidPoses(baseToWorkInv, baseToTcp, workToTcp, e)) { error=e; return false; }
    const RigidPose tcpToContact = makeToolTransformInContact(tool);
    RigidPose contactToTcp;
    if (!invertRigidPose(tcpToContact, contactToTcp, e)) { error=e; return false; }
    RigidPose computedContactToWork;
    if (!composeRigidPoses(workToTcp, contactToTcp, computedContactToWork, e)) { error=e; return false; }
    workpieceToContact = computedContactToWork;
    contactPoint = computedContactToWork.translation;
    return true;
}

GrindingToolPosePlan planGrindingToolPoses(const ToolPosePlanRequest &request, quint64, const std::shared_ptr<std::atomic_bool> &cancel)
{
    QElapsedTimer timer; timer.start();
    GrindingToolPosePlan plan;
    plan.pathDigest=request.pathDigest; plan.baseVersion=request.baseVersion;
    plan.fixtureResidualMm=request.fixtureResidualMm; plan.tool=request.tool;
    plan.baseToWorkpiece=request.baseToWorkpiece; plan.tcpToFlange=request.tcpToFlange;
    plan.hardwareValidated=false;
    QVariantList issues;
    if (!request.validate(&issues)) {
        plan.ok=false; plan.handoffAllowed=false; plan.status=QStringLiteral("INVALID_INPUT");
        plan.issues=issues;
        plan.error=issues.isEmpty()?QStringLiteral("工具位姿请求非法"):issues.first().toMap().value(QStringLiteral("message")).toString();
        plan.summary=QStringLiteral("工具位姿请求阻断：") + plan.error;
        return plan;
    }
    if (cancel && cancel->load()) {
        plan.status=QStringLiteral("CANCELLED"); plan.error=QStringLiteral("工具位姿计算已取消"); plan.summary=plan.error; return plan;
    }
    qint64 checks=0;
    std::vector<std::array<double,4>> quats;
    quats.reserve(request.samples.size());
    bool cancelled=false, budget=false;
    for (size_t i=0;i<request.samples.size();++i) {
        if (cancel && cancel->load()) { cancelled=true; break; }
        if (checks > request.maxChecks) { budget=true; break; }
        const auto &sample=request.samples[i];
        if (!finite3(sample.position)||!finite3(sample.normal)||!finite3(sample.tangent)) {
            plan.issues.push_back(issueMap(QStringLiteral("TOOL_SAMPLE_INVALID"),QStringLiteral("samples[%1]").arg(i),QStringLiteral("样本包含非有限值")));
            continue;
        }
        V3 n=sample.normal, tg=sample.tangent;
        if (!norm3n(n)) { plan.issues.push_back(issueMap(QStringLiteral("TOOL_SAMPLE_INVALID"),QStringLiteral("samples[%1]").arg(i),QStringLiteral("法向退化"))); continue; }
        V3 x=sub3(tg,{{dot3(tg,n)*n[0],dot3(tg,n)*n[1],dot3(tg,n)*n[2]}});
        if (!norm3n(x)) { plan.issues.push_back(issueMap(QStringLiteral("TANGENT_DEGENERATE"),QStringLiteral("samples[%1]").arg(i),QStringLiteral("切向与法向平行退化"),{{QStringLiteral("segmentIndex"),sample.segmentIndex},{QStringLiteral("targetId"),sample.targetId}})); continue; }
        V3 y=cross3(n,x); if(!norm3n(y)) continue;
        RigidPose workToContact; workToContact.fromFrame=QStringLiteral("contact"); workToContact.toFrame=QStringLiteral("workpiece"); workToContact.unit=QStringLiteral("mm");
        workToContact.rotation={{x[0],y[0],n[0],x[1],y[1],n[1],x[2],y[2],n[2]}};
        workToContact.translation=sample.position;
        RigidPose contactToTcp = makeToolTransformInContact(request.tool);
        RigidPose workToTcp, baseToTcp;
        QString e;
        if (!composeRigidPoses(workToContact, contactToTcp, workToTcp, e) ||
            !composeRigidPoses(request.baseToWorkpiece, workToTcp, baseToTcp, e)) {
            plan.issues.push_back(issueMap(QStringLiteral("TOOL_CHAIN_INVALID"),QStringLiteral("samples[%1]").arg(i),e));
            continue;
        }
        RigidPose invTcpToFlange, baseToFlange;
        if (!invertRigidPose(request.tcpToFlange, invTcpToFlange, e) ||
            !composeRigidPoses(baseToTcp, invTcpToFlange, baseToFlange, e)) {
            plan.issues.push_back(issueMap(QStringLiteral("TOOL_CHAIN_INVALID"),QStringLiteral("samples[%1]").arg(i),e));
            continue;
        }
        ComputedToolPose pose;
        pose.targetId=sample.targetId; pose.segmentIndex=sample.segmentIndex; pose.pointIndex=sample.pointIndex;
        pose.baseToTcp=baseToTcp; pose.baseToFlange=baseToFlange; pose.workpieceToContact=workToContact;
        RigidPose solvedW2C; V3 solvedContact;
        if (!solveToolContactPoint(request.baseToWorkpiece, baseToFlange, request.tcpToFlange, request.tool,
                                   n, x, solvedW2C, solvedContact, e)) {
            plan.issues.push_back(issueMap(QStringLiteral("TOOL_INVERSE_FAILED"),QStringLiteral("samples[%1]").arg(i),e));
        } else {
            pose.contactRecomputed=solvedContact;
            pose.inverseErrorMm=dist3(sample.position,solvedContact);
            if (sample.hasKnownFlangePose) {
                V3 knownContact;
                RigidPose knownW2C;
                if (solveToolContactPoint(request.baseToWorkpiece, sample.knownBaseToFlange, request.tcpToFlange,
                                          request.tool, n, x, knownW2C, knownContact, e))
                    pose.inverseErrorMm=dist3(sample.position,knownContact);
                else pose.inverseErrorMm=1e9;
            }
            if (pose.inverseErrorMm > request.tool.maxContactErrorMm + 1e-9)
                plan.issues.push_back(issueMap(QStringLiteral("CONTACT_INVERSE_ERROR"),QStringLiteral("samples[%1]").arg(i),
                    QStringLiteral("反算接触点误差 %1 mm 超过阈值 %2 mm（段 %3）").arg(pose.inverseErrorMm,0,'f',4).arg(request.tool.maxContactErrorMm,0,'f',3).arg(sample.segmentIndex),
                    {{QStringLiteral("segmentIndex"),sample.segmentIndex},{QStringLiteral("targetId"),sample.targetId}}));
        }
        // 控制柜角转换（内部四元数 -> 显式约定 ABC -> 往返旋转误差）
        const auto q = baseToTcp.rotationQuaternion();
        quats.push_back(q);
        const PoseConversionResult conv=convertInternalToControlCabinet(q, request.tool.angularConvention, request.tool.maxRoundTripErrorDeg);
        pose.cabinetRoundTripErrorDeg=conv.rotationErrorDeg;
        if (!conv.ok) {
            plan.issues.push_back(issueMap(conv.gimbalLock?QStringLiteral("ORIENTATION_GIMBAL_UNRESOLVED"):QStringLiteral("ORIENTATION_CONVERSION_INVALID"),
                QStringLiteral("samples[%1]").arg(i),conv.error,
                {{QStringLiteral("segmentIndex"),sample.segmentIndex},{QStringLiteral("targetId"),sample.targetId}}));
        } else { pose.a=conv.a; pose.b=conv.b; pose.c=conv.c; }
        if (!quats.empty() && quats.size()>=2) {
            auto qPrev=quats[quats.size()-2], qCur=quats.back();
            if (qPrev[0]*qCur[0]+qPrev[1]*qCur[1]+qPrev[2]*qCur[2]+qPrev[3]*qCur[3] < 0) {
                for(double &v:qCur)v=-v; quats.back()=qCur;
            }
            const double d=std::abs(qPrev[0]*qCur[0]+qPrev[1]*qCur[1]+qPrev[2]*qCur[2]+qPrev[3]*qCur[3]);
            const double jump=2.0*std::acos(std::max(-1.0,std::min(1.0,d)))*180.0/kPi;
            pose.rotationJumpDeg=jump;
            if (jump > request.tool.maxPoseJumpDeg + 1e-9)
                plan.issues.push_back(issueMap(QStringLiteral("POSE_JUMP"),QStringLiteral("samples[%1]").arg(i),
                    QStringLiteral("姿态突变 %1° 超过阈值 %2°（段 %3）").arg(jump,0,'f',2).arg(request.tool.maxPoseJumpDeg,0,'f',2).arg(sample.segmentIndex),
                    {{QStringLiteral("segmentIndex"),sample.segmentIndex},{QStringLiteral("targetId"),sample.targetId},{QStringLiteral("jumpDeg"),jump}}));
        }
        checks += 100;
        plan.poses.push_back(std::move(pose));
    }
    if (cancelled) { plan.ok=false; plan.handoffAllowed=false; plan.status=QStringLiteral("CANCELLED"); plan.poses.clear(); plan.error=QStringLiteral("工具位姿计算已取消"); plan.summary=plan.error; return plan; }
    if (budget) { plan.ok=false; plan.handoffAllowed=false; plan.status=QStringLiteral("BUDGET_EXCEEDED"); plan.poses.clear(); plan.error=QStringLiteral("工具位姿计算预算耗尽"); plan.summary=plan.error; return plan; }
    if (plan.poses.empty() || !plan.issues.isEmpty()) {
        plan.ok=!plan.poses.empty(); plan.status=plan.poses.empty()?QStringLiteral("BLOCKED"):QStringLiteral("BLOCKED");
        plan.handoffAllowed=false;
        if (plan.error.isEmpty()) plan.error=plan.issues.isEmpty()?QStringLiteral("未生成任何工具位姿"):plan.issues.first().toMap().value(QStringLiteral("message")).toString();
        plan.ok=false;
    } else {
        plan.ok=true; plan.status=QStringLiteral("PLANNED"); plan.handoffAllowed=true;
    }
    double maxErr=0.0, maxJump=0.0, maxRound=0.0;
    for (const auto &p : plan.poses) { maxErr=std::max(maxErr,p.inverseErrorMm); maxJump=std::max(maxJump,p.rotationJumpDeg); maxRound=std::max(maxRound,p.cabinetRoundTripErrorDeg); }
    plan.metrics=QVariantMap{{QStringLiteral("poseCount"),int(plan.poses.size())},
        {QStringLiteral("maxInverseErrorMm"),maxErr},{QStringLiteral("maxRotationJumpDeg"),maxJump},
        {QStringLiteral("maxCabinetRoundTripErrorDeg"),maxRound},{QStringLiteral("issueCount"),int(plan.issues.size())},
        {QStringLiteral("timeKnown"),false},{QStringLiteral("estimatedTimeSec"),-1.0}};
    plan.summary=plan.ok ? QStringLiteral("离线工具位姿 %1 个，最大反算误差 %2 mm，最大姿态跳变 %3°，状态 %4")
                               .arg(int(plan.poses.size())).arg(maxErr,0,'f',4).arg(maxJump,0,'f',2).arg(plan.status)
                         : QStringLiteral("工具位姿阻断：%1").arg(plan.error);
    return plan;
}

// ── 2.4 姿态转换 ───────────────────────────────────────────────────────────
PoseConversionResult convertInternalToControlCabinet(const std::array<double,4> &quaternion,
                                                     const QString &convention, double maxErrorDeg)
{
    PoseConversionResult res;
    if (convention.trimmed().isEmpty()) { res.error=QStringLiteral("缺少控制柜姿态角约定，拒绝转换"); return res; }
    if (convention != QStringLiteral("KUKA_ABC_ZYX") && convention != QStringLiteral("ABC_ZYX")) {
        res.error=QStringLiteral("不支持的控制柜姿态角约定：%1").arg(convention);
        return res;
    }
    std::array<double,4> q=quaternion;
    const double n=std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);
    if (!finiteNumber(n) || n<1e-9) { res.error=QStringLiteral("内部四元数非有限或退化"); return res; }
    for(double &v:q) v/=n;
    if (q[3] < 0) for(double &v:q) v=-v;
    res.qx=q[0]; res.qy=q[1]; res.qz=q[2]; res.qw=q[3];
    double r[3][3]; quatToMatrix(q,r);
    bool gimbal=false;
    if (!matrixToEuler(r,res.a,res.b,res.c,gimbal)) { res.error=QStringLiteral("控制柜角求解失败"); return res; }
    res.gimbalLock=gimbal;
    if (gimbal) { res.error=QStringLiteral("控制柜姿态处于奇异边界，无法消解角度跳变"); return res; }
    double back[3][3]; eulerToMatrix(res.a,res.b,res.c,back);
    const auto q2=matrixToQuat(back);
    const double dot=std::max(-1.0,std::min(1.0,std::abs(q[0]*q2[0]+q[1]*q2[1]+q[2]*q2[2]+q[3]*q2[3])));
    res.rotationErrorDeg=2.0*std::acos(dot)*180.0/kPi;
    if (!finiteNumber(res.rotationErrorDeg) || res.rotationErrorDeg > maxErrorDeg + 1e-12) {
        res.error=QStringLiteral("控制柜角往返旋转误差 %1° 超过阈值 %2°").arg(res.rotationErrorDeg,0,'f',6).arg(maxErrorDeg,0,'f',6);
        return res;
    }
    res.ok=true; return res;
}

bool checkControlCabinetConversion(const RigidPose &internalPose, const QString &convention,
                                   double maxErrorDeg, PoseConversionResult &result)
{
    const auto q=internalPose.rotationQuaternion();
    result=convertInternalToControlCabinet(q, convention, maxErrorDeg);
    return result.ok;
}

bool checkPoseSequenceContinuity(const std::vector<std::array<double,4>> &quaternions,
                                 double maxJumpDeg, int &jumpIndex, double &jumpDeg, QString &error)
{
    jumpIndex=-1; jumpDeg=0.0;
    if (!finiteNumber(maxJumpDeg) || maxJumpDeg<=0.0 || maxJumpDeg>180.0) { error=QStringLiteral("姿态跳变阈值非法"); return false; }
    if (quaternions.empty()) { error=QStringLiteral("姿态序列为空"); return false; }
    std::array<double,4> prev{};
    for (size_t i=0;i<quaternions.size();++i) {
        auto q=quaternions[i];
        const double n=std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);
        if (!finiteNumber(n) || n<1e-9) { error=QStringLiteral("姿态四元数退化"); jumpIndex=int(i); return false; }
        for(double &v:q)v/=n;
        if (i>0) {
            if (prev[0]*q[0]+prev[1]*q[1]+prev[2]*q[2]+prev[3]*q[3] < 0) for(double &v:q)v=-v;
            const double d=std::abs(prev[0]*q[0]+prev[1]*q[1]+prev[2]*q[2]+prev[3]*q[3]);
            const double deg=2.0*std::acos(std::max(-1.0,std::min(1.0,d)))*180.0/kPi;
            jumpDeg=std::max(jumpDeg,deg);
            if (deg > maxJumpDeg + 1e-9) { jumpIndex=int(i); jumpDeg=deg; error=QStringLiteral("姿态序列在索引 %1 突变 %2° 超过阈值 %3°").arg(i).arg(deg,0,'f',2).arg(maxJumpDeg,0,'f',2); return false; }
        }
        prev=q;
    }
    return true;
}

// ── 2.5 工件移动监测 ───────────────────────────────────────────────────────
bool WorkpiecePoseMonitor::update(const RigidPose &newPose, double residualMm,
                                  const QString &newBaseVersion, QString &reason)
{
    reason.clear();
    if (!finiteNumber(residualMm) || residualMm<0.0) { reason=QStringLiteral("夹具定位残差非法"); invalidate(reason); return false; }
    if (!finiteNumber(maxResidualMm) || maxResidualMm<=0.0) { reason=QStringLiteral("夹具残差阈值非法"); invalidate(reason); return false; }
    if (residualMm > maxResidualMm + 1e-9) {
        reason=QStringLiteral("夹具定位残差 %1 mm 超过阈值 %2 mm，需重新定位").arg(residualMm,0,'f',3).arg(maxResidualMm,0,'f',3);
        invalidate(reason); return false;
    }
    if (newBaseVersion.trimmed().isEmpty()) { reason=QStringLiteral("缺少基座版本，无法确认定位有效"); invalidate(reason); return false; }
    QString e;
    if (!newPose.validate(e)) { reason=QStringLiteral("工件定位位姿非法：")+e; invalidate(reason); return false; }
    if (hasValidPose && baseVersion != newBaseVersion) {
        reason=QStringLiteral("基座版本已变化（%1 → %2），历史路径位姿与确认失效").arg(baseVersion,newBaseVersion);
        invalidate(reason); return false;
    }
    if (hasValidPose) {
        // 位置变化超过残差阈值或旋转变化超过阈值也视为工件移动。
        const double shift=dist3(baseToWorkpiece.translation,newPose.translation);
        const double change=std::max(shift,rotationAngleDeg(baseToWorkpiece,newPose));
        if (change > maxResidualMm + 1e-3) {
            reason=QStringLiteral("工件/夹具位姿变化 %1（阈值 %2），需重新定位").arg(change,0,'f',3).arg(maxResidualMm,0,'f',3);
            invalidate(reason); return false;
        }
    }
    if (!hasValidPose || baseToWorkpiece.toVariant()!=newPose.toVariant() || baseVersion!=newBaseVersion) ++revision;
    baseToWorkpiece=newPose; baseVersion=newBaseVersion; hasValidPose=true; invalidReason.clear();
    return true;
}

bool WorkpiecePoseMonitor::canReuse(const RigidPose &historicalPose, const QString &historicalBaseVersion,
                                    const RigidPose &currentPose, double currentResidualMm,
                                    const QString &currentBaseVersion, QString &reason) const
{
    reason.clear();
    if (!hasValidPose) { reason=QStringLiteral("当前没有有效工件定位"); return false; }
    if (currentResidualMm < 0.0 || !finiteNumber(currentResidualMm) || currentResidualMm > maxResidualMm + 1e-9) {
        reason=QStringLiteral("夹具定位残差 %1 mm 越限（上限 %2 mm），撤销位姿与下游确认，需重新定位").arg(currentResidualMm,0,'f',3).arg(maxResidualMm,0,'f',3); return false;
    }
    if (historicalBaseVersion.trimmed().isEmpty() || currentBaseVersion.trimmed().isEmpty() || historicalBaseVersion != currentBaseVersion) {
        reason=QStringLiteral("基座版本已变化（%1 → %2），撤销历史位姿与下游确认，需重新定位").arg(historicalBaseVersion,currentBaseVersion); return false;
    }
    QString e;
    if (!historicalPose.validate(e) || !currentPose.validate(e)) { reason=QStringLiteral("定位位姿非法：")+e; return false; }
    const double shift=dist3(historicalPose.translation,currentPose.translation);
    const double change=std::max(shift,rotationAngleDeg(historicalPose,currentPose));
    if (change > maxResidualMm + 1e-3) {
        reason=QStringLiteral("工件定位变化 %1 超过阈值 %2，撤销历史位姿与下游确认，需重新定位").arg(change,0,'f',3).arg(maxResidualMm,0,'f',3); return false;
    }
    return true;
}

void WorkpiecePoseMonitor::invalidate(const QString &reason)
{
    hasValidPose=false; invalidReason=reason; ++revision;
}

// ── 序列化/契约校验 ─────────────────────────────────────────────────────────
QVariantMap ComputedToolPose::toVariant() const {
    return QVariantMap{{QStringLiteral("targetId"),targetId},{QStringLiteral("segmentIndex"),segmentIndex},
                       {QStringLiteral("pointIndex"),pointIndex},{QStringLiteral("baseToTcp"),baseToTcp.toVariant()},
                       {QStringLiteral("baseToFlange"),baseToFlange.toVariant()},{QStringLiteral("workpieceToContact"),workpieceToContact.toVariant()},
                       {QStringLiteral("contactRecomputed"),QVariantList{contactRecomputed[0],contactRecomputed[1],contactRecomputed[2]}},
                       {QStringLiteral("inverseErrorMm"),inverseErrorMm},{QStringLiteral("rotationJumpDeg"),rotationJumpDeg},
                       {QStringLiteral("a"),a},{QStringLiteral("b"),b},{QStringLiteral("c"),c},
                       {QStringLiteral("cabinetRoundTripErrorDeg"),cabinetRoundTripErrorDeg}};
}

bool ComputedToolPose::fromVariant(const QVariantMap &v, ComputedToolPose &pose, QString &error) {
    ComputedToolPose p; QString e;
    p.targetId=v.value(QStringLiteral("targetId")).toString();
    p.segmentIndex=v.value(QStringLiteral("segmentIndex"),-1).toInt();
    p.pointIndex=v.value(QStringLiteral("pointIndex"),-1).toInt();
    if (!RigidPose::fromVariant(v.value(QStringLiteral("baseToTcp")).toMap(),p.baseToTcp,e) ||
        !RigidPose::fromVariant(v.value(QStringLiteral("baseToFlange")).toMap(),p.baseToFlange,e) ||
        !RigidPose::fromVariant(v.value(QStringLiteral("workpieceToContact")).toMap(),p.workpieceToContact,e)) {
        error=QStringLiteral("工具位姿变换非法：")+e; return false;
    }
    const QVariantList cp=v.value(QStringLiteral("contactRecomputed")).toList();
    if (cp.size()!=3) { error=QStringLiteral("反算接触点缺失"); return false; }
    for(int i=0;i<3;++i){ bool ok=false; p.contactRecomputed[size_t(i)]=cp[i].toDouble(&ok); if(!ok||!finiteNumber(p.contactRecomputed[size_t(i)])){ error=QStringLiteral("反算接触点包含非有限值"); return false; } }
    auto num=[&](const QString &k,double &out,double lo,double hi)->bool{ bool ok=false; const double x=v.value(k).toDouble(&ok); if(!ok||!finiteNumber(x)||x<lo||x>hi) return false; out=x; return true; };
    if(!num(QStringLiteral("inverseErrorMm"),p.inverseErrorMm,0.0,1e6)||!num(QStringLiteral("rotationJumpDeg"),p.rotationJumpDeg,0.0,180.0)||
       !num(QStringLiteral("a"),p.a,-100000.0,100000.0)||!num(QStringLiteral("b"),p.b,-100000.0,100000.0)||
       !num(QStringLiteral("c"),p.c,-100000.0,100000.0)||!num(QStringLiteral("cabinetRoundTripErrorDeg"),p.cabinetRoundTripErrorDeg,0.0,180.0)) {
        error=QStringLiteral("工具位姿数值字段缺失或越界"); return false;
    }
    pose=p; return true;
}

bool GrindingToolPosePlan::validate(QString &error, bool requireHandoff) const {
    if (schemaVersion!=1) { error=QStringLiteral("工具位姿 schema 版本不支持"); return false; }
    if (algorithmVersion.isEmpty()||status.isEmpty()) { error=QStringLiteral("工具位姿算法/状态缺失"); return false; }
    if (hardwareValidated) { error=QStringLiteral("离线工具位姿不得声明硬件验收"); return false; }
    if (pathDigest.isEmpty()||baseVersion.isEmpty()) { error=QStringLiteral("工具位姿缺少路径摘要/基座版本"); return false; }
    QString e;
    if (!baseToWorkpiece.validate(e)||!tcpToFlange.validate(e)) { error=QStringLiteral("工具位姿变换非法：")+e; return false; }
    QVariantList ti; if(!tool.validate(&ti)){ error=QStringLiteral("工具几何参数非法"); return false; }
    if (poses.size()>size_t(kMaxPathTotalPoints)) { error=QStringLiteral("工具位姿数量超过上限"); return false; }
    for (const auto &p : poses) {
        if (!finiteNumber(p.inverseErrorMm)||p.inverseErrorMm<0.0||p.inverseErrorMm>1e6||
            !finiteNumber(p.rotationJumpDeg)||p.rotationJumpDeg<0.0||p.rotationJumpDeg>180.0||
            !finiteNumber(p.cabinetRoundTripErrorDeg)||p.cabinetRoundTripErrorDeg<0.0||p.cabinetRoundTripErrorDeg>180.0) {
            error=QStringLiteral("工具位姿数值非法"); return false;
        }
        if (!baseToWorkpiece.validate(e)||!tcpToFlange.validate(e)||!p.baseToTcp.validate(e)||!p.baseToFlange.validate(e)||!p.workpieceToContact.validate(e)) {
            error=QStringLiteral("工具位姿变换校验失败：")+e; return false;
        }
    }
    if (!ok && error.isEmpty()) error=QStringLiteral("失败工具位姿结果缺少原因");
    if (requireHandoff) {
        if (!ok||!handoffAllowed||poses.empty()||!issues.isEmpty()) { error=QStringLiteral("工具位姿不可交接（未通过、存在问题或空结果）"); return false; }
    }
    return true;
}

QVariantMap GrindingToolPosePlan::toVariant() const {
    QVariantList ps; for (const auto &p:poses) ps.push_back(p.toVariant());
    return QVariantMap{{QStringLiteral("schemaVersion"),schemaVersion},{QStringLiteral("algorithmVersion"),algorithmVersion},
                       {QStringLiteral("ok"),ok},{QStringLiteral("handoffAllowed"),handoffAllowed},
                       {QStringLiteral("hardwareValidated"),hardwareValidated},{QStringLiteral("status"),status},
                       {QStringLiteral("error"),error},{QStringLiteral("pathDigest"),pathDigest},
                       {QStringLiteral("baseVersion"),baseVersion},{QStringLiteral("fixtureResidualMm"),fixtureResidualMm},
                       {QStringLiteral("tool"),tool.toVariant()},{QStringLiteral("baseToWorkpiece"),baseToWorkpiece.toVariant()},
                       {QStringLiteral("tcpToFlange"),tcpToFlange.toVariant()},{QStringLiteral("poses"),ps},
                       {QStringLiteral("issues"),issues},{QStringLiteral("metrics"),metrics},{QStringLiteral("summary"),summary}};
}

bool GrindingToolPosePlan::fromVariant(const QVariantMap &v, GrindingToolPosePlan &plan, QString &error) {
    GrindingToolPosePlan p;
    QString e;
    if (v.value(QStringLiteral("schemaVersion")).toInt()!=1) { error=QStringLiteral("工具位姿 schema 版本不支持"); return false; }
    p.algorithmVersion=v.value(QStringLiteral("algorithmVersion")).toString();
    p.ok=v.value(QStringLiteral("ok")).toBool(); p.handoffAllowed=v.value(QStringLiteral("handoffAllowed")).toBool();
    p.hardwareValidated=v.value(QStringLiteral("hardwareValidated")).toBool();
    p.status=v.value(QStringLiteral("status")).toString(); p.error=v.value(QStringLiteral("error")).toString();
    p.pathDigest=v.value(QStringLiteral("pathDigest")).toString(); p.baseVersion=v.value(QStringLiteral("baseVersion")).toString();
    p.fixtureResidualMm=v.value(QStringLiteral("fixtureResidualMm")).toDouble();
    if (!ToolGeometryParameters::fromVariant(v.value(QStringLiteral("tool")).toMap(), p.tool, nullptr)) { error=QStringLiteral("工具位姿工具参数非法"); return false; }
    if (!RigidPose::fromVariant(v.value(QStringLiteral("baseToWorkpiece")).toMap(),p.baseToWorkpiece,e) ||
        !RigidPose::fromVariant(v.value(QStringLiteral("tcpToFlange")).toMap(),p.tcpToFlange,e)) { error=e; return false; }
    const QVariantList ps=v.value(QStringLiteral("poses")).toList();
    if (ps.size()>kMaxPathTotalPoints) { error=QStringLiteral("工具位姿数量超过上限"); return false; }
    for (const QVariant &item : ps) { ComputedToolPose pose; if(!ComputedToolPose::fromVariant(item.toMap(),pose,error)) return false; p.poses.push_back(std::move(pose)); }
    if (v.value(QStringLiteral("issues")).toList().size()>100000) { error=QStringLiteral("问题数量超过上限"); return false; }
    p.issues=v.value(QStringLiteral("issues")).toList(); p.metrics=v.value(QStringLiteral("metrics")).toMap(); p.summary=v.value(QStringLiteral("summary")).toString();
    if (!p.validate(error,false)) return false;
    plan=std::move(p); return true;
}

} // namespace sanding_ui
