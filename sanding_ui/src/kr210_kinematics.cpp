/**
 * @file kr210_kinematics.cpp
 * @brief V1.18 KR210 连续运动学实现（纯离线；标准 DH 正解/数值逆解/连续筛选）。
 */
#include "sanding_ui/kr210_kinematics.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <limits>

namespace sanding_ui {
namespace {
constexpr double kPi = 3.14159265358979323846;
using V3 = std::array<double,3>;
bool finiteN(double v){ return std::isfinite(v); }
bool finite3(const V3 &v){ return finiteN(v[0])&&finiteN(v[1])&&finiteN(v[2]); }
double deg2rad(double d){ return d*kPi/180.0; }
double rad2deg(double r){ return r*180.0/kPi; }
double clampd(double v,double lo,double hi){ return std::max(lo,std::min(hi,v)); }
QVariantMap issueMap(const QString &code,const QString &field,const QString &msg,const QVariantMap &extra={}){
    QVariantMap m=extra; m.insert(QStringLiteral("code"),code); m.insert(QStringLiteral("field"),field); m.insert(QStringLiteral("message"),msg); return m;
}

struct Mat4 { double r[3][3]={{1,0,0},{0,1,0},{0,0,1}}; V3 t{{0,0,0}}; };
Mat4 multiply(const Mat4 &a,const Mat4 &b){
    Mat4 o{};
    for(int i=0;i<3;++i){
        for(int j=0;j<3;++j){ double s=0; for(int k=0;k<3;++k) s+=a.r[i][k]*b.r[k][j]; o.r[i][j]=s; }
        double s=a.t[i]; for(int k=0;k<3;++k) s+=a.r[i][k]*b.t[k]; o.t[i]=s;
    }
    return o;
}
Mat4 identity(){ return Mat4{}; }
Mat4 dhMatrix(double thetaDeg,const Kr210Link &l){
    const double th=deg2rad(thetaDeg), al=deg2rad(l.alphaDeg);
    const double ct=std::cos(th), st=std::sin(th), ca=std::cos(al), sa=std::sin(al);
    Mat4 m;
    m.r[0][0]=ct; m.r[0][1]=-st*ca; m.r[0][2]=st*sa;
    m.r[1][0]=st; m.r[1][1]=ct*ca;  m.r[1][2]=-ct*sa;
    m.r[2][0]=0;  m.r[2][1]=sa;     m.r[2][2]=ca;
    m.t={{l.aMm*ct, l.aMm*st, l.dMm}};
    return m;
}
void matToQuat(const double r[3][3], double q[4]){
    const double tr=r[0][0]+r[1][1]+r[2][2];
    if(tr>0){ const double s=std::sqrt(tr+1)*2; q[3]=0.25*s; q[0]=(r[2][1]-r[1][2])/s; q[1]=(r[0][2]-r[2][0])/s; q[2]=(r[1][0]-r[0][1])/s; }
    else if(r[0][0]>r[1][1]&&r[0][0]>r[2][2]){ const double s=std::sqrt(1+r[0][0]-r[1][1]-r[2][2])*2; q[3]=(r[2][1]-r[1][2])/s; q[0]=0.25*s; q[1]=(r[0][1]+r[1][0])/s; q[2]=(r[0][2]+r[2][0])/s; }
    else if(r[1][1]>r[2][2]){ const double s=std::sqrt(1+r[1][1]-r[0][0]-r[2][2])*2; q[3]=(r[0][2]-r[2][0])/s; q[0]=(r[0][1]+r[1][0])/s; q[1]=0.25*s; q[2]=(r[1][2]+r[2][1])/s; }
    else { const double s=std::sqrt(1+r[2][2]-r[0][0]-r[1][1])*2; q[3]=(r[1][0]-r[0][1])/s; q[0]=(r[0][2]+r[2][0])/s; q[1]=(r[1][2]+r[2][1])/s; q[2]=0.25*s; }
    const double n=std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]); if(n>0)for(int i=0;i<4;++i)q[i]/=n;
    if(q[3]<0)for(int i=0;i<4;++i)q[i]=-q[i];
}
void rotVecDeg(const double r[3][3], double out[3]){
    double q[4]; matToQuat(r,q);
    const double w=clampd(q[3],-1.0,1.0);
    const double angle=2.0*std::acos(w);
    const double s=std::sqrt(std::max(0.0,1.0-w*w));
    if(angle<1e-12 || s<1e-12){ out[0]=out[1]=out[2]=0; return; }
    const double k=rad2deg(angle)/s;
    out[0]=q[0]*k; out[1]=q[1]*k; out[2]=q[2]*k;
}
Mat4 poseToMat(const RigidPose &p){ Mat4 m; for(int i=0;i<3;++i){ for(int j=0;j<3;++j)m.r[i][j]=p.rotation[size_t(i*3+j)]; m.t[i]=p.translation[size_t(i)]; } return m; }
RigidPose matToPose(const Mat4 &m,const QString &from,const QString &to){ RigidPose p; p.fromFrame=from; p.toFrame=to; p.unit=QStringLiteral("mm"); for(int i=0;i<3;++i){ for(int j=0;j<3;++j)p.rotation[size_t(i*3+j)]=m.r[i][j]; p.translation[size_t(i)]=m.t[i]; } return p; }
double rotationAngleDeg(const RigidPose &a,const RigidPose &b){
    Mat4 ma=poseToMat(a), mb=poseToMat(b); double r[3][3]; for(int i=0;i<3;++i)for(int j=0;j<3;++j){ double s=0; for(int k=0;k<3;++k)s+=mb.r[i][k]*ma.r[j][k]; r[i][j]=s; }
    double rv[3]; rotVecDeg(r,rv); return std::sqrt(rv[0]*rv[0]+rv[1]*rv[1]+rv[2]*rv[2]);
}
double dist3(const V3 &a,const V3 &b){ return std::sqrt((a[0]-b[0])*(a[0]-b[0])+(a[1]-b[1])*(a[1]-b[1])+(a[2]-b[2])*(a[2]-b[2])); }
bool solveLinear6(double A[6][6],double b[6],double x[6]){
    double M[6][7];
    for(int i=0;i<6;++i){ for(int j=0;j<6;++j)M[i][j]=A[i][j]; M[i][6]=b[i]; }
    for(int col=0;col<6;++col){
        int piv=col; double best=std::abs(M[col][col]);
        for(int r=col+1;r<6;++r) if(std::abs(M[r][col])>best){best=std::abs(M[r][col]);piv=r;}
        if(!finiteN(best)||best<1e-14) return false;
        if(piv!=col) for(int j=col;j<7;++j) std::swap(M[col][j],M[piv][j]);
        const double d=M[col][col];
        for(int j=col;j<7;++j) M[col][j]/=d;
        for(int r=0;r<6;++r) if(r!=col){ const double f=M[r][col]; if(f==0)continue; for(int j=col;j<7;++j) M[r][j]-=f*M[col][j]; }
    }
    for(int i=0;i<6;++i) x[i]=M[i][6];
    for(int i=0;i<6;++i) if(!finiteN(x[i])) return false;
    return true;
}
double determinant6(const double J[6][6]){
    double A[6][6]; for(int i=0;i<6;++i)for(int j=0;j<6;++j){ double s=0; for(int k=0;k<6;++k)s+=J[i][k]*J[j][k]; A[i][j]=s; }
    double det=1.0;
    for(int col=0;col<6;++col){
        int piv=col; double best=std::abs(A[col][col]);
        for(int r=col+1;r<6;++r) if(std::abs(A[r][col])>best){best=std::abs(A[r][col]);piv=r;}
        if(best<1e-18) return 0.0;
        if(piv!=col){ for(int j=col;j<6;++j) std::swap(A[col][j],A[piv][j]); det=-det; }
        det*=A[col][col];
        const double d=A[col][col];
        for(int r=col+1;r<6;++r){ const double f=A[r][col]/d; for(int j=col;j<6;++j) A[r][j]-=f*A[col][j]; }
    }
    return det;
}
double jointDistance(const KrJointVector &a,const KrJointVector &b){
    double sum=0; for(int i=0;i<kJointCount;++i) sum+=std::abs(a[size_t(i)]-b[size_t(i)]); return sum;
}
double jointStepMax(const KrJointVector &a,const KrJointVector &b){
    double m=0; for(int i=0;i<kJointCount;++i) m=std::max(m,std::abs(a[size_t(i)]-b[size_t(i)])); return m;
}
bool jointsWithinLimits(const Kr210ModelProfile &p,const KrJointVector &q,double margin){
    for(int i=0;i<kJointCount;++i){ const double lo=p.minDeg[size_t(i)]+margin, hi=p.maxDeg[size_t(i)]-margin; if(!finiteN(q[size_t(i)])||q[size_t(i)]<lo-1e-9||q[size_t(i)]>hi+1e-9) return false; }
    return true;
}
QString configurationLabel(const KrJointVector &q){
    return QStringLiteral("%1/%2/%3").arg(q[0]>=0?QStringLiteral("shoulder+fore"):QStringLiteral("shoulder-back"))
        .arg(q[2]>=0?QStringLiteral("elbow+up"):QStringLiteral("elbow-down"))
        .arg(q[4]>=0?QStringLiteral("wrist-nofip"):QStringLiteral("wrist-flip"));
}
bool fkInternal(const Kr210ModelProfile &profile,const KrJointVector &q,Mat4 &flange,std::vector<Mat4> *links,double &minMargin){
    Mat4 acc=identity(); minMargin=1e9;
    for(int i=0;i<kJointCount;++i){
        const auto &l=profile.links[size_t(i)];
        const double theta=q[size_t(i)]*profile.jointSign[size_t(i)]+l.thetaOffsetDeg;
        acc=multiply(acc,dhMatrix(theta,l));
        if(links) links->push_back(acc);
        const double lo=profile.minDeg[size_t(i)]+profile.softLimitMarginDeg, hi=profile.maxDeg[size_t(i)]-profile.softLimitMarginDeg;
        minMargin=std::min(minMargin,std::min(q[size_t(i)]-lo,hi-q[size_t(i)]));
    }
    flange=acc;
    return true;
}
} // namespace

bool Kr210Link::validate(QString &error) const {
    if(!finiteN(aMm)||!finiteN(dMm)||!finiteN(alphaDeg)||!finiteN(thetaOffsetDeg)||std::abs(aMm)>100000||std::abs(dMm)>100000||std::abs(alphaDeg)>360||std::abs(thetaOffsetDeg)>3600){
        error=QStringLiteral("连杆 DH 参数缺失或包含非有限/超限值"); return false;
    }
    return true;
}
QVariantMap Kr210Link::toVariant() const { return QVariantMap{{"aMm",aMm},{"dMm",dMm},{"alphaDeg",alphaDeg},{"thetaOffsetDeg",thetaOffsetDeg}}; }
bool Kr210Link::fromVariant(const QVariantMap &v,Kr210Link &link,QString &error){
    Kr210Link p;
    bool okA=false,okD=false,okAl=false,okTh=false;
    p.aMm=v.value("aMm").toDouble(&okA); p.dMm=v.value("dMm").toDouble(&okD);
    p.alphaDeg=v.value("alphaDeg").toDouble(&okAl); p.thetaOffsetDeg=v.value("thetaOffsetDeg").toDouble(&okTh);
    if(!okA||!okD||!okAl||!okTh){ error=QStringLiteral("连杆参数字段缺失"); return false; }
    if(!p.validate(error)) return false;
    link=p; return true;
}

bool Kr210ModelProfile::validate(QVariantList *issues) const {
    QVariantList local;
    auto add=[&](const QString &field,const QString &code,const QString &msg){ local.push_back(issueMap(code,field,msg)); };
    if(schemaVersion!=kKr210SchemaVersion) add(QStringLiteral("schemaVersion"),QStringLiteral("MODEL_SCHEMA_INVALID"),QStringLiteral("运动学档案 schema 版本不支持"));
    if(profileId.trimmed().isEmpty()||profileId.size()>128) add(QStringLiteral("profileId"),QStringLiteral("MODEL_PROFILE_MISSING"),QStringLiteral("缺少冻结模型档案标识"));
    if(robotModel.trimmed().isEmpty()||robotModel.size()>128) add(QStringLiteral("robotModel"),QStringLiteral("MODEL_ROBOT_MISSING"),QStringLiteral("机器人型号不明，阻断求解"));
    if(externalAxesConfig.trimmed().isEmpty()||externalAxesConfig.size()>256) add(QStringLiteral("externalAxesConfig"),QStringLiteral("MODEL_EXTERNAL_AXES_MISSING"),QStringLiteral("外部轴配置不明，阻断求解"));
    if(units!=QStringLiteral("mm_deg")) add(QStringLiteral("units"),QStringLiteral("MODEL_UNITS_INVALID"),QStringLiteral("运动学档案单位必须为 mm_deg"));
    for(int i=0;i<kJointCount;++i){
        QString e; if(!links[size_t(i)].validate(e)) add(QStringLiteral("links[%1]").arg(i),QStringLiteral("MODEL_LINK_INVALID"),e);
        if(!finiteN(jointSign[size_t(i)])||(jointSign[size_t(i)]!=1.0&&jointSign[size_t(i)]!=-1.0))
            add(QStringLiteral("jointSign[%1]").arg(i),QStringLiteral("MODEL_AXIS_SIGN_INVALID"),QStringLiteral("关节轴符号必须为 ±1"));
        if(!finiteN(minDeg[size_t(i)])||!finiteN(maxDeg[size_t(i)])||minDeg[size_t(i)]>=maxDeg[size_t(i)]||minDeg[size_t(i)]<-3600||maxDeg[size_t(i)]>3600)
            add(QStringLiteral("limits[%1]").arg(i),QStringLiteral("MODEL_LIMIT_INVALID"),QStringLiteral("关节软限位非法"));
    }
    if(!finiteN(softLimitMarginDeg)||softLimitMarginDeg<0.0||softLimitMarginDeg>90.0) add(QStringLiteral("softLimitMarginDeg"),QStringLiteral("MODEL_MARGIN_INVALID"),QStringLiteral("软限位余量非法"));
    for(int i=0;i<kJointCount;++i){
        if(minDeg[size_t(i)]+softLimitMarginDeg>=maxDeg[size_t(i)]-softLimitMarginDeg)
            add(QStringLiteral("limits[%1]").arg(i),QStringLiteral("MODEL_LIMIT_MARGIN_EMPTY"),QStringLiteral("软限位余量超过关节范围"));
    }
    if(!finiteN(maxPositionResidualMm)||maxPositionResidualMm<=0.0||maxPositionResidualMm>1000.0) add(QStringLiteral("maxPositionResidualMm"),QStringLiteral("MODEL_THRESHOLD_INVALID"),QStringLiteral("正解位置残差标准非法"));
    if(!finiteN(maxRotationResidualDeg)||maxRotationResidualDeg<=0.0||maxRotationResidualDeg>180.0) add(QStringLiteral("maxRotationResidualDeg"),QStringLiteral("MODEL_THRESHOLD_INVALID"),QStringLiteral("正解旋转残差标准非法"));
    if(!finiteN(maxJointStepDeg)||maxJointStepDeg<=0.0||maxJointStepDeg>360.0) add(QStringLiteral("maxJointStepDeg"),QStringLiteral("MODEL_STEP_INVALID"),QStringLiteral("连续关节步长阈值非法"));
    if(!finiteN(wristSingularityDeg)||wristSingularityDeg<0.0||wristSingularityDeg>90.0) add(QStringLiteral("wristSingularityDeg"),QStringLiteral("MODEL_SINGULARITY_INVALID"),QStringLiteral("腕部奇异阈值非法"));
    if(!finiteN(positionToleranceMm)||positionToleranceMm<=0.0||positionToleranceMm>100.0) add(QStringLiteral("positionToleranceMm"),QStringLiteral("MODEL_TOLERANCE_INVALID"),QStringLiteral("逆解位置容差非法"));
    if(!finiteN(rotationToleranceDeg)||rotationToleranceDeg<=0.0||rotationToleranceDeg>100.0) add(QStringLiteral("rotationToleranceDeg"),QStringLiteral("MODEL_TOLERANCE_INVALID"),QStringLiteral("逆解姿态容差非法"));
    if(maxIterations<1||maxIterations>1000) add(QStringLiteral("maxIterations"),QStringLiteral("MODEL_ITERATION_INVALID"),QStringLiteral("逆解迭代上限非法"));
    if(maxSolutionsPerPoint<1||maxSolutionsPerPoint>64) add(QStringLiteral("maxSolutionsPerPoint"),QStringLiteral("MODEL_SOLUTIONS_INVALID"),QStringLiteral("每点候选数上限非法"));
    if(maxSeedAttempts<1||maxSeedAttempts>256) add(QStringLiteral("maxSeedAttempts"),QStringLiteral("MODEL_SEED_INVALID"),QStringLiteral("逆解种子尝试上限非法"));
    if(maxChecks<1000||maxChecks>1000000000LL) add(QStringLiteral("maxChecks"),QStringLiteral("MODEL_BUDGET_INVALID"),QStringLiteral("运动学公式预算非法"));
    if(!local.isEmpty()){ if(issues) issues->append(local); return false; }
    return true;
}
QVariantMap Kr210ModelProfile::toVariant() const {
    QVariantList ls, signs, mins, maxs;
    for(int i=0;i<kJointCount;++i){ ls.push_back(links[size_t(i)].toVariant()); signs.push_back(jointSign[size_t(i)]); mins.push_back(minDeg[size_t(i)]); maxs.push_back(maxDeg[size_t(i)]); }
    return QVariantMap{{"schemaVersion",schemaVersion},{"profileId",profileId},{"robotModel",robotModel},
        {"externalAxesConfig",externalAxesConfig},{"units",units},{"simulated",simulated},{"links",ls},
        {"jointSign",signs},{"minDeg",mins},{"maxDeg",maxs},{"maxPositionResidualMm",maxPositionResidualMm},
        {"maxRotationResidualDeg",maxRotationResidualDeg},{"maxJointStepDeg",maxJointStepDeg},
        {"softLimitMarginDeg",softLimitMarginDeg},{"wristSingularityDeg",wristSingularityDeg},
        {"positionToleranceMm",positionToleranceMm},{"rotationToleranceDeg",rotationToleranceDeg},
        {"maxIterations",maxIterations},{"maxSolutionsPerPoint",maxSolutionsPerPoint},
        {"maxSeedAttempts",maxSeedAttempts},{"maxChecks",QVariant::fromValue<qlonglong>(maxChecks)}};
}
bool Kr210ModelProfile::fromVariant(const QVariantMap &v,Kr210ModelProfile &profile,QVariantList *issues){
    Kr210ModelProfile p;
    p.schemaVersion=v.value("schemaVersion",0).toInt();
    p.profileId=v.value("profileId").toString(); p.robotModel=v.value("robotModel").toString();
    p.externalAxesConfig=v.value("externalAxesConfig").toString(); p.units=v.value("units","mm_deg").toString();
    p.simulated=v.value("simulated",true).toBool();
    const QVariantList ls=v.value("links").toList(), signs=v.value("jointSign").toList(), mins=v.value("minDeg").toList(), maxs=v.value("maxDeg").toList();
    QVariantList local;
    if(ls.size()!=kJointCount||signs.size()!=kJointCount||mins.size()!=kJointCount||maxs.size()!=kJointCount)
        local.push_back(issueMap("MODEL_LINKS_MISSING","links",QStringLiteral("缺少完整六轴连杆或限位参数")));
    for(int i=0;i<kJointCount && i<ls.size();++i){ QString e; if(!Kr210Link::fromVariant(ls[i].toMap(),p.links[size_t(i)],e)) local.push_back(issueMap("MODEL_LINK_INVALID",QStringLiteral("links[%1]").arg(i),e)); }
    for(int i=0;i<kJointCount && i<int(signs.size());++i) p.jointSign[size_t(i)]=signs[i].toDouble();
    for(int i=0;i<kJointCount && i<int(mins.size());++i) p.minDeg[size_t(i)]=mins[i].toDouble();
    for(int i=0;i<kJointCount && i<int(maxs.size());++i) p.maxDeg[size_t(i)]=maxs[i].toDouble();
    auto dbl=[&](const QString &k,double &out,double def){ bool ok=false; const double x=v.value(k).toDouble(&ok); out=ok?x:def; };
    dbl("maxPositionResidualMm",p.maxPositionResidualMm,0.5); dbl("maxRotationResidualDeg",p.maxRotationResidualDeg,0.2);
    dbl("maxJointStepDeg",p.maxJointStepDeg,15.0); dbl("softLimitMarginDeg",p.softLimitMarginDeg,0.0);
    dbl("wristSingularityDeg",p.wristSingularityDeg,1.0); dbl("positionToleranceMm",p.positionToleranceMm,0.05);
    dbl("rotationToleranceDeg",p.rotationToleranceDeg,0.05);
    p.maxIterations=v.value("maxIterations",80).toInt(); p.maxSolutionsPerPoint=v.value("maxSolutionsPerPoint",8).toInt();
    p.maxSeedAttempts=v.value("maxSeedAttempts",32).toInt(); bool okc=false; p.maxChecks=v.value("maxChecks").toLongLong(&okc); if(!okc)p.maxChecks=3000000;
    if(!local.isEmpty()){ if(issues) issues->append(local); return false; }
    if(!p.validate(issues)) return false;
    profile=p; return true;
}
QString kr210ModelDigest(const Kr210ModelProfile &p){ return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(p.toVariant()).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex()); }
QString kr210JointSnapshotDigest(const KrJointVector &q){ QVariantList l; for(double x:q) l.push_back(x); return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(l).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex()); }
QString kr210JointPathDigest(const QString &modelDigest,const QString &startDigest,const QString &toolDigest,const QString &pathDigest,const std::vector<RigidPose> &targets){
    QVariantList t; for(const auto &p:targets)t.push_back(p.toVariant());
    const QVariantMap m{{"modelDigest",modelDigest},{"startDigest",startDigest},{"toolDigest",toolDigest},{"pathDigest",pathDigest},{"targets",t}};
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(m).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
}
bool saveKr210ModelProfileFile(const QString &path,const Kr210ModelProfile &profile,QString &error){
    QVariantList issues; if(!profile.validate(&issues)){ error=issues.isEmpty()?QStringLiteral("模型档案非法"):issues.first().toMap().value("message").toString(); return false; }
    const QByteArray data=QJsonDocument::fromVariant(profile.toVariant()).toJson(QJsonDocument::Indented);
    if(data.size()>2*1024*1024){error=QStringLiteral("模型档案超过大小上限");return false;}
    QSaveFile f(path); if(!f.open(QIODevice::WriteOnly)||f.write(data)!=data.size()||!f.commit()){error=QStringLiteral("模型档案原子写入失败");return false;} return true;
}
bool loadKr210ModelProfileFile(const QString &path,Kr210ModelProfile &profile,QString &error,qint64 maxBytes){
    if(maxBytes<=0||maxBytes>64*1024*1024){error=QStringLiteral("模型文件大小上限非法");return false;}
    QFile f(path); if(!f.open(QIODevice::ReadOnly)){error=QStringLiteral("无法打开模型档案文件");return false;}
    if(f.size()<=0||f.size()>maxBytes){error=QStringLiteral("模型档案为空或超过大小上限");return false;}
    const QByteArray data=f.read(maxBytes+1); if(data.size()>maxBytes){error=QStringLiteral("模型档案超过大小上限");return false;}
    QJsonParseError pe{}; const QJsonDocument doc=QJsonDocument::fromJson(data,&pe);
    if(pe.error!=QJsonParseError::NoError||!doc.isObject()){error=QStringLiteral("模型档案 JSON 损坏");return false;}
    Kr210ModelProfile p; QVariantList issues;
    if(!Kr210ModelProfile::fromVariant(doc.object().toVariantMap(),p,&issues)){ error=issues.isEmpty()?QStringLiteral("模型档案校验失败"):issues.first().toMap().value("message").toString(); return false; }
    profile=p; return true;
}

ForwardKinematicsResult forwardKinematics(const Kr210ModelProfile &profile,const KrJointVector &joints,const RigidPose *tcpToFlange){
    ForwardKinematicsResult r;
    QVariantList issues; if(!profile.validate(&issues)){ r.error=issues.isEmpty()?QStringLiteral("模型档案非法"):issues.first().toMap().value("message").toString(); return r; }
    for(double v:joints) if(!finiteN(v)){ r.error=QStringLiteral("关节值包含非有限值"); return r; }
    Mat4 flange; std::vector<Mat4> links; double margin=0;
    fkInternal(profile,joints,flange,&links,margin);
    r.linkPoses.clear();
    for(int i=0;i<int(links.size());++i) r.linkPoses.push_back(matToPose(links[size_t(i)],QStringLiteral("link-%1").arg(i+1),QStringLiteral("base")));
    r.baseToFlange=matToPose(flange,QStringLiteral("flange"),QStringLiteral("base"));
    if(tcpToFlange){
        QString e; RigidPose tcp;
        if(!tcpToFlange->validate(e)||tcpToFlange->fromFrame!=QStringLiteral("tcp")||tcpToFlange->toFrame!=QStringLiteral("flange")){ r.error=QStringLiteral("工具变换必须为 tcp→flange：")+e; return r; }
        if(!composeRigidPoses(r.baseToFlange,*tcpToFlange,tcp,e)){ r.error=e; return r; }
        r.baseToTcp=tcp;
    } else r.baseToTcp=RigidPose::identity(QStringLiteral("tcp"),QStringLiteral("base"));
    r.ok=true; return r;
}

bool kinematicJacobian(const Kr210ModelProfile &profile,const KrJointVector &joints,double J[6][6],double &manipulability,QString &error){
    V3 p0; Mat4 f0; std::vector<Mat4> links; double margin=0;
    fkInternal(profile,joints,f0,nullptr,margin);
    for(int i=0;i<3;++i)p0[size_t(i)]=f0.t[i];
    const double eps=0.1;
    for(int j=0;j<6;++j){
        KrJointVector q=joints; q[size_t(j)]+=eps;
        Mat4 fj; fkInternal(profile,q,fj,nullptr,margin);
        for(int i=0;i<3;++i) J[i][j]=(fj.t[i]-f0.t[i])/eps;
        double r[3][3];
        for(int a=0;a<3;++a)for(int b=0;b<3;++b){ double s=0; for(int k=0;k<3;++k)s+=fj.r[a][k]*f0.r[b][k]; r[a][b]=s; }
        double rv[3]; rotVecDeg(r,rv);
        for(int i=0;i<3;++i) J[i+3][j]=rv[i]/eps;
    }
    for(int i=0;i<6;++i)for(int j=0;j<6;++j) if(!finiteN(J[i][j])){ error=QStringLiteral("雅可比包含非有限值"); return false; }
    const double det=determinant6(J); manipulability=std::sqrt(std::abs(det));
    return finiteN(manipulability);
}

ForwardCalibrationResult calibrateForwardKinematics(const ForwardCalibrationRequest &request){
    ForwardCalibrationResult r; r.offlineOnly=request.profile.simulated;
    QVariantList issues; if(!request.profile.validate(&issues)){ r.ok=false; r.status="INVALID_MODEL"; r.error=issues.isEmpty()?QStringLiteral("模型档案非法"):issues.first().toMap().value("message").toString(); return r; }
    if(request.jointVectors.empty()||request.jointVectors.size()!=request.referenceFlangePoses.size()){ r.ok=false; r.status="INVALID_INPUT"; r.error=QStringLiteral("参考关节与法兰位姿数量必须一致且非空"); return r; }
    bool hasTool=!request.referenceTcpPoses.empty();
    if(hasTool){
        QString e; if(request.referenceTcpPoses.size()!=request.jointVectors.size()||!request.tcpToFlange.validate(e)||request.tcpToFlange.fromFrame!="tcp"||request.tcpToFlange.toFrame!="flange"){
            r.ok=false; r.status="INVALID_INPUT"; r.error=QStringLiteral("工具参考位姿或工具变换非法"); return r; }
    }
    double maxPos=0,maxRot=0,maxTpos=0,maxTrot=0; int worst=-1; double worstVal=-1;
    for(size_t i=0;i<request.jointVectors.size();++i){
        const auto fk=forwardKinematics(request.profile,request.jointVectors[i],hasTool?&request.tcpToFlange:nullptr);
        if(!fk.ok){ r.ok=false; r.status="FAILED"; r.error=fk.error; return r; }
        const double pos=dist3(fk.baseToFlange.translation,request.referenceFlangePoses[i].translation);
        const double rot=rotationAngleDeg(fk.baseToFlange,request.referenceFlangePoses[i]);
        maxPos=std::max(maxPos,pos); maxRot=std::max(maxRot,rot);
        const double normErr=pos/std::max(1e-9,request.profile.maxPositionResidualMm)+rot/std::max(1e-9,request.profile.maxRotationResidualDeg);
        if(normErr>worstVal){ worstVal=normErr; worst=int(i); }
        if(pos>request.profile.maxPositionResidualMm+1e-9||rot>request.profile.maxRotationResidualDeg+1e-9)
            r.issues.push_back(issueMap(QStringLiteral("FK_REFERENCE_EXCEEDED"),QStringLiteral("reference[%1]").arg(i),QStringLiteral("正解残差超限：位置 %1 mm（标准 %2）/ 旋转 %3°（标准 %4）").arg(pos,0,'f',4).arg(request.profile.maxPositionResidualMm,0,'f',4).arg(rot,0,'f',4).arg(request.profile.maxRotationResidualDeg,0,'f',4),{{"positionResidualMm",pos},{"rotationResidualDeg",rot}}));
        if(hasTool){
            const double tp=dist3(fk.baseToTcp.translation,request.referenceTcpPoses[i].translation);
            const double tr=rotationAngleDeg(fk.baseToTcp,request.referenceTcpPoses[i]);
            maxTpos=std::max(maxTpos,tp); maxTrot=std::max(maxTrot,tr);
            if(tp>request.profile.maxPositionResidualMm+1e-9||tr>request.profile.maxRotationResidualDeg+1e-9)
                r.issues.push_back(issueMap(QStringLiteral("FK_TOOL_REFERENCE_EXCEEDED"),QStringLiteral("referenceTcp[%1]").arg(i),QStringLiteral("工具正解残差超限")));
        }
    }
    r.sampleCount=int(request.jointVectors.size()); r.maxPositionResidualMm=maxPos; r.maxRotationResidualDeg=maxRot;
    r.maxToolPositionResidualMm=maxTpos; r.maxToolRotationResidualDeg=maxTrot; r.worstSample=worst;
    const bool within=maxPos<=request.profile.maxPositionResidualMm+1e-9 && maxRot<=request.profile.maxRotationResidualDeg+1e-9 &&
                      (!hasTool || (maxTpos<=request.profile.maxPositionResidualMm+1e-9 && maxTrot<=request.profile.maxRotationResidualDeg+1e-9));
    r.ok=within; r.approved=within && !request.profile.simulated;
    r.status=within?(request.profile.simulated?QStringLiteral("OFFLINE_ONLY"):QStringLiteral("APPROVED")):QStringLiteral("FAILED");
    if(!within) r.error=QStringLiteral("模型正解超过档案残差标准，模型不可放行");
    return r;
}
QVariantMap ForwardCalibrationResult::toVariant() const {
    return QVariantMap{{"ok",ok},{"approved",approved},{"offlineOnly",offlineOnly},{"status",status},{"error",error},
        {"sampleCount",sampleCount},{"maxPositionResidualMm",maxPositionResidualMm},{"maxRotationResidualDeg",maxRotationResidualDeg},
        {"maxToolPositionResidualMm",maxToolPositionResidualMm},{"maxToolRotationResidualDeg",maxToolRotationResidualDeg},
        {"worstSample",worstSample},{"issues",issues}};
}

QVariantMap InverseKinematicsSolution::toVariant() const {
    QVariantList q; for(double v:joints)q.push_back(v);
    return QVariantMap{{"joints",q},{"axisOrder",axisOrder},{"configuration",configuration},{"withinLimits",withinLimits},
        {"withinSoftLimits",withinSoftLimits},{"singular",singular},{"wristFlip",wristFlip},{"manipulability",manipulability},
        {"positionErrorMm",positionErrorMm},{"rotationErrorDeg",rotationErrorDeg},{"jointDistanceDeg",jointDistanceDeg},{"score",score}};
}

InverseKinematicsResult solveInverseKinematics(const InverseKinematicsRequest &req,const std::shared_ptr<std::atomic_bool> &cancel){
    InverseKinematicsResult res; res.offlineOnly=req.profile.simulated;
    QVariantList issues; if(!req.profile.validate(&issues)){ res.status="INVALID_MODEL"; res.error=issues.isEmpty()?QStringLiteral("模型档案非法"):issues.first().toMap().value("message").toString(); return res; }
    QString e; if(!req.baseToFlange.validate(e)||req.baseToFlange.fromFrame!="flange"||req.baseToFlange.toFrame!="base"){ res.status="INVALID_TARGET"; res.error=e.isEmpty()?QStringLiteral("目标必须为 flange→base"):e; return res; }
    const int maxSol=std::max(1,std::min(req.maxSolutions>0?req.maxSolutions:req.profile.maxSolutionsPerPoint,64));
    qint64 checks=0; const qint64 budget=std::min(req.profile.maxChecks,req.maxChecks>0?req.maxChecks:req.profile.maxChecks);
    uint64_t rng=0x9e3779b97f4a7c15ull;
    std::vector<InverseKinematicsSolution> sols;
    const int attempts=std::min(req.profile.maxSeedAttempts,64);
    for(int attempt=0;attempt<attempts;++attempt){
        if(cancel&&cancel->load()){ res.status="CANCELLED"; res.error=QStringLiteral("逆解已取消"); return res; }
        if(checks>budget){ res.status="BUDGET_EXCEEDED"; res.error=QStringLiteral("逆解预算耗尽"); return res; }
        KrJointVector q=req.seedJoints;
        if(attempt>0){
            if(attempt==1){ q[0]+=std::min(req.jointSeedSpanDeg,60.0); }
            else if(attempt==2){ q[0]-=std::min(req.jointSeedSpanDeg,60.0); }
            else if(attempt==3){ q[2]+=45.0; }
            else if(attempt==4){ q[2]-=45.0; }
            else {
                for(int j=0;j<6;++j){
                    rng=rng*6364136223846793005ull+1442695040888963407ull;
                    const double u=double((rng>>11)&0xFFFFFFFFull)/double(0xFFFFFFFFull);
                    const double span=req.jointSeedSpanDeg>0?req.jointSeedSpanDeg:180.0;
                    const double lo=std::max(req.profile.minDeg[size_t(j)],req.seedJoints[size_t(j)]-span*0.5);
                    const double hi=std::min(req.profile.maxDeg[size_t(j)],req.seedJoints[size_t(j)]+span*0.5);
                    q[size_t(j)]=lo+u*(hi-lo);
                }
            }
            for(int j=0;j<6;++j) q[size_t(j)]=clampd(q[size_t(j)],req.profile.minDeg[size_t(j)],req.profile.maxDeg[size_t(j)]);
        }
        bool converged=false;
        for(int iter=0;iter<req.profile.maxIterations;++iter){
            if(cancel&&cancel->load()){ res.status="CANCELLED"; res.error=QStringLiteral("逆解已取消"); return res; }
            if(checks>budget){ res.status="BUDGET_EXCEEDED"; res.error=QStringLiteral("逆解预算耗尽"); return res; }
            Mat4 fmat; double margin=0; fkInternal(req.profile,q,fmat,nullptr,margin); ++checks;
            const RigidPose cur=matToPose(fmat,"flange","base");
            const double posErr=dist3(cur.translation,req.baseToFlange.translation);
            const double rotErr=rotationAngleDeg(cur,req.baseToFlange);
            if(posErr<=req.profile.positionToleranceMm && rotErr<=req.profile.rotationToleranceDeg){ converged=true; break; }
            double J[6][6]; double manip=0; QString je;
            if(!kinematicJacobian(req.profile,q,J,manip,je)) break;
            checks+=7;
            const V3 ep{{req.baseToFlange.translation[0]-cur.translation[0],req.baseToFlange.translation[1]-cur.translation[1],req.baseToFlange.translation[2]-cur.translation[2]}};
            double rerr[3];
            Mat4 targetMat=poseToMat(req.baseToFlange);
            double re[3][3]; for(int a=0;a<3;++a)for(int b=0;b<3;++b){ double s=0; for(int k=0;k<3;++k)s+=targetMat.r[a][k]*fmat.r[b][k]; re[a][b]=s; }
            rotVecDeg(re,rerr);
            double Acopy[6][6]; double scale=0;
            for(int i=0;i<6;++i)for(int j=0;j<6;++j){ double s=0; for(int k=0;k<6;++k)s+=J[k][i]*J[k][j]; Acopy[i][j]=s; scale+=std::abs(s); }
            const double lambda=std::max(1e-6,1e-4*(scale/6.0+1.0));
            for(int i=0;i<6;++i) Acopy[i][i]+=lambda*lambda;
            double b[6]; for(int i=0;i<6;++i){ double s=0; for(int k=0;k<3;++k) s+=J[k][i]*ep[size_t(k)]; for(int k=0;k<3;++k) s+=J[k+3][i]*rerr[k]; b[i]=s; }
            double dq[6]; if(!solveLinear6(Acopy,b,dq)) break;
            double maxStep=0; for(int i=0;i<6;++i) maxStep=std::max(maxStep,std::abs(dq[i]));
            const double cap=req.maxStepDeg>0?req.maxStepDeg:20.0;
            if(maxStep>cap){ const double s=cap/maxStep; for(double &v:dq)v*=s; }
            for(int i=0;i<6;++i) q[size_t(i)]+=dq[i];
        }
        if(!converged) continue;
        Mat4 fmat; double margin=0; fkInternal(req.profile,q,fmat,nullptr,margin); ++checks;
        const RigidPose pose=matToPose(fmat,"flange","base");
        const double posErr=dist3(pose.translation,req.baseToFlange.translation);
        const double rotErr=rotationAngleDeg(pose,req.baseToFlange);
        if(posErr>req.profile.positionToleranceMm||rotErr>req.profile.rotationToleranceDeg) continue;
        if(!jointsWithinLimits(req.profile,q,0.0)) continue;
        double J[6][6]; double manip=0; QString je; if(!kinematicJacobian(req.profile,q,J,manip,je)) continue;
        checks+=7;
        bool dup=false; for(const auto &s:sols) if(jointStepMax(s.joints,q)<0.5){ dup=true; break; }
        if(dup) continue;
        InverseKinematicsSolution sol;
        sol.joints=q; sol.axisOrder="0,1,2,3,4,5"; sol.configuration=configurationLabel(q);
        sol.withinLimits=jointsWithinLimits(req.profile,q,0.0);
        sol.withinSoftLimits=jointsWithinLimits(req.profile,q,req.profile.softLimitMarginDeg);
        sol.manipulability=manip;
        sol.singular=(std::abs(std::sin(deg2rad(q[4]))) <= std::sin(deg2rad(req.profile.wristSingularityDeg))) || manip<1e-9;
        sol.wristFlip=q[4]<0.0;
        sol.positionErrorMm=posErr; sol.rotationErrorDeg=rotErr;
        sol.jointDistanceDeg=jointDistance(req.seedJoints,q);
        sol.score=sol.jointDistanceDeg + 100.0*(posErr/req.profile.positionToleranceMm + rotErr/req.profile.rotationToleranceDeg);
        sols.push_back(sol);
        if(int(sols.size())>=maxSol) break;
    }
    res.checks=checks;
    if(sols.empty()){ res.status="NO_SOLUTION"; res.error=QStringLiteral("未找到满足容差与限位的逆解"); return res; }
    std::sort(sols.begin(),sols.end(),[](const InverseKinematicsSolution &a,const InverseKinematicsSolution &b){ return a.score<b.score; });
    res.solutions=std::move(sols); res.ok=true; res.status=QStringLiteral("SOLVED"); return res;
}
QVariantMap InverseKinematicsResult::toVariant() const {
    QVariantList ss; for(const auto &s:solutions)ss.push_back(s.toVariant());
    return QVariantMap{{"ok",ok},{"offlineOnly",offlineOnly},{"status",status},{"error",error},{"solutions",ss},{"checks",QVariant::fromValue<qlonglong>(checks)}};
}

QVariantMap JointPathPoint::toVariant() const {
    QVariantList cs; for(const auto &s:candidates)cs.push_back(s.toVariant());
    return QVariantMap{{"index",index},{"targetFlange",targetFlange.toVariant()},{"candidates",cs},
        {"chosen",chosen.toVariant()},{"hasChosen",hasChosen},{"jointStepMaxDeg",jointStepMaxDeg}};
}
bool JointPathPoint::fromVariant(const QVariantMap &v,JointPathPoint &point,QString &error){
    JointPathPoint p; p.index=v.value("index",-1).toInt(); p.hasChosen=v.value("hasChosen").toBool();
    QString e; if(!RigidPose::fromVariant(v.value("targetFlange").toMap(),p.targetFlange,e)){ error=e; return false; }
    auto parseSolution=[&](const QVariantMap &m,InverseKinematicsSolution &s)->bool{
        const QVariantList j=m.value("joints").toList(); if(j.size()!=kJointCount)return false;
        for(int i=0;i<kJointCount;++i){ bool ok=false; s.joints[size_t(i)]=j[i].toDouble(&ok); if(!ok||!finiteN(s.joints[size_t(i)]))return false; }
        s.axisOrder=m.value("axisOrder").toString(); s.configuration=m.value("configuration").toString();
        s.withinLimits=m.value("withinLimits").toBool(); s.withinSoftLimits=m.value("withinSoftLimits").toBool();
        s.singular=m.value("singular").toBool(); s.wristFlip=m.value("wristFlip").toBool();
        s.manipulability=m.value("manipulability").toDouble(); s.positionErrorMm=m.value("positionErrorMm").toDouble();
        s.rotationErrorDeg=m.value("rotationErrorDeg").toDouble(); s.jointDistanceDeg=m.value("jointDistanceDeg").toDouble(); s.score=m.value("score").toDouble();
        return finiteN(s.manipulability)&&finiteN(s.positionErrorMm)&&finiteN(s.rotationErrorDeg)&&finiteN(s.jointDistanceDeg)&&finiteN(s.score);
    };
    const QVariantList cs=v.value("candidates").toList(); if(cs.size()>64){error=QStringLiteral("候选数量超过上限");return false;}
    for(const QVariant &cv:cs){ InverseKinematicsSolution s; if(!parseSolution(cv.toMap(),s)){error=QStringLiteral("候选逆解数据非法");return false;} p.candidates.push_back(s); }
    if(p.hasChosen && !parseSolution(v.value("chosen").toMap(),p.chosen)){error=QStringLiteral("选定逆解数据非法");return false;}
    bool ok=false; p.jointStepMaxDeg=v.value("jointStepMaxDeg").toDouble(&ok); if(!ok||!finiteN(p.jointStepMaxDeg)||p.jointStepMaxDeg<0){error=QStringLiteral("关节步长非法");return false;}
    point=p; return true;
}

bool Kr210JointPathResult::validate(QString &error,bool requireHandoff) const {
    if(schemaVersion!=kKr210SchemaVersion){error=QStringLiteral("关节路径 schema 不支持");return false;}
    if(algorithmVersion.isEmpty()||status.isEmpty()){error=QStringLiteral("关节路径算法/状态缺失");return false;}
    if(hardwareValidated){error=QStringLiteral("离线关节路径不得声明硬件验收");return false;}
    if(ok&&modelDigest.isEmpty()){error=QStringLiteral("关节路径缺少模型摘要");return false;}
    if(ok&&startSnapshotDigest.isEmpty()){error=QStringLiteral("关节路径缺少起始关节快照");return false;}
    if(!ok&&error.isEmpty()){error=QStringLiteral("失败关节路径缺少原因");return false;}
    if(points.size()>size_t(kMaxPathTotalPoints)){error=QStringLiteral("关节路径点数超过上限");return false;}
    for(const auto &pt:points){
        if(pt.index<0||pt.candidates.size()>64){error=QStringLiteral("关节路径点/候选数量非法");return false;}
        if(!pt.hasChosen){error=QStringLiteral("关节路径点缺少选定逆解");return false;}
        for(double v:pt.chosen.joints) if(!finiteN(v)){error=QStringLiteral("关节值包含非有限值");return false;}
        if(!finiteN(pt.jointStepMaxDeg)||pt.jointStepMaxDeg<0.0){error=QStringLiteral("关节步长非法");return false;}
    }
    if(requireHandoff){
        if(!ok||!handoffAllowed||simulated||points.empty()||!issues.isEmpty()){error=QStringLiteral("关节路径不可交接（未通过、模拟档案、存在异常或空路径）");return false;}
    }
    return true;
}
QVariantMap Kr210JointPathResult::toVariant() const {
    QVariantList pts; for(const auto &p:points)pts.push_back(p.toVariant());
    return QVariantMap{{"schemaVersion",schemaVersion},{"algorithmVersion",algorithmVersion},{"ok",ok},{"handoffAllowed",handoffAllowed},
        {"hardwareValidated",hardwareValidated},{"simulated",simulated},{"status",status},{"error",error},{"profileId",profileId},
        {"robotModel",robotModel},{"modelDigest",modelDigest},{"startSnapshotDigest",startSnapshotDigest},{"toolDigest",toolDigest},
        {"pathDigest",pathDigest},{"points",pts},{"issues",issues},{"metrics",metrics},{"summary",summary}};
}
bool Kr210JointPathResult::fromVariant(const QVariantMap &v,Kr210JointPathResult &result,QString &error){
    Kr210JointPathResult r; QString e;
    if(v.value("schemaVersion",0).toInt()!=kKr210SchemaVersion){error=QStringLiteral("关节路径 schema 不支持");return false;}
    r.algorithmVersion=v.value("algorithmVersion").toString(); r.ok=v.value("ok").toBool(); r.handoffAllowed=v.value("handoffAllowed").toBool();
    r.hardwareValidated=v.value("hardwareValidated").toBool(); r.simulated=v.value("simulated").toBool(); r.status=v.value("status").toString();
    r.error=v.value("error").toString(); r.profileId=v.value("profileId").toString(); r.robotModel=v.value("robotModel").toString();
    r.modelDigest=v.value("modelDigest").toString(); r.startSnapshotDigest=v.value("startSnapshotDigest").toString();
    r.toolDigest=v.value("toolDigest").toString(); r.pathDigest=v.value("pathDigest").toString();
    const QVariantList pts=v.value("points").toList(); if(pts.size()>kMaxPathTotalPoints){error=QStringLiteral("关节路径点数超过上限");return false;}
    for(const QVariant &pv:pts){ JointPathPoint pt; if(!JointPathPoint::fromVariant(pv.toMap(),pt,error))return false; r.points.push_back(std::move(pt)); }
    r.issues=v.value("issues").toList(); r.metrics=v.value("metrics").toMap(); r.summary=v.value("summary").toString();
    if(!r.validate(error,false)) return false;
    result=std::move(r); return true;
}

Kr210JointPathResult planKr210JointPath(const JointPathSolveRequest &request,quint64,const std::shared_ptr<std::atomic_bool> &cancel){
    Kr210JointPathResult result;
    result.simulated=request.profile.simulated; result.profileId=request.profile.profileId; result.robotModel=request.profile.robotModel;
    result.modelDigest=kr210ModelDigest(request.profile); result.pathDigest=request.pathDigest; result.toolDigest=request.toolDigest;
    if(request.hasStartJoints) result.startSnapshotDigest=kr210JointSnapshotDigest(request.startJoints);
    auto fail=[&](const QString &code,const QString &msg,int index=-1,const QVariantMap &extra={}){
        result.ok=false; result.handoffAllowed=false; result.status=QStringLiteral("BLOCKED"); result.error=msg;
        QVariantMap ex=extra; ex.insert("failedIndex",index); ex.insert("segmentIndex",index);
        result.issues.push_back(issueMap(code,"path",msg,ex));
        result.points.clear();
        result.metrics=QVariantMap{{"failedIndex",index},{"failedSegmentIndex",index},{"code",code},{"timeKnown",false},{"estimatedTimeSec",-1.0}};
        result.summary=QStringLiteral("连续关节路径阻断：")+msg;
        return result;
    };
    if(cancel&&cancel->load()){result.status="CANCELLED";result.error=QStringLiteral("关节路径求解已取消");result.summary=result.error;return result;}
    QVariantList profileIssues; if(!request.profile.validate(&profileIssues)){
        const QString msg=profileIssues.isEmpty()?QStringLiteral("模型档案非法"):profileIssues.first().toMap().value("message").toString();
        result.ok=false; result.status="INVALID_MODEL"; result.error=msg; result.issues=profileIssues; result.metrics=QVariantMap{{"timeKnown",false},{"estimatedTimeSec",-1.0}};
        result.summary=QStringLiteral("模型档案缺失/非法，阻断求解：")+msg; return result;
    }
    if(!request.hasStartJoints){ return fail("START_JOINT_MISSING",QStringLiteral("缺少起始关节快照，不能求解连续路径"),0); }
    if(request.baseToFlangeTargets.empty()){ return fail("TARGET_SEQUENCE_EMPTY",QStringLiteral("目标法兰位姿序列为空"),0); }
    if(request.baseToFlangeTargets.size()>size_t(kMaxPathTotalPoints)){ return fail("TARGET_SEQUENCE_TOO_LARGE",QStringLiteral("目标序列超过上限"),0); }
    for(size_t i=0;i<request.baseToFlangeTargets.size();++i){
        QString e; const auto &p=request.baseToFlangeTargets[i];
        if(!p.validate(e)||p.fromFrame!="flange"||p.toFrame!="base") return fail("TARGET_POSE_INVALID",QStringLiteral("目标法兰位姿非法：")+e,int(i),{{"targetIndex",int(i)}});
    }
    const double maxStep=request.maxJointStepDeg>=0?request.maxJointStepDeg:request.profile.maxJointStepDeg;
    const double margin=request.softLimitMarginDeg>=0?request.softLimitMarginDeg:request.profile.softLimitMarginDeg;
    const int maxSol=request.maxSolutionsPerPoint>0?request.maxSolutionsPerPoint:request.profile.maxSolutionsPerPoint;
    qint64 totalChecks=0; const qint64 budget=std::min(request.profile.maxChecks,request.maxChecks>0?request.maxChecks:request.profile.maxChecks);
    KrJointVector prev=request.startJoints;
    if(!jointsWithinLimits(request.profile,prev,margin)) return fail("START_JOINT_OUT_OF_LIMITS",QStringLiteral("起始关节超出软限位"),0);
    for(size_t i=0;i<request.baseToFlangeTargets.size();++i){
        if(cancel&&cancel->load()){result.status="CANCELLED";result.error=QStringLiteral("关节路径求解已取消");result.points.clear();result.summary=result.error;return result;}
        if(totalChecks>budget){result.status="BUDGET_EXCEEDED";result.error=QStringLiteral("关节路径求解预算耗尽");result.points.clear();result.summary=result.error;return result;}
        InverseKinematicsRequest ikReq;
        ikReq.profile=request.profile; ikReq.baseToFlange=request.baseToFlangeTargets[i]; ikReq.seedJoints=prev;
        ikReq.maxSolutions=maxSol; ikReq.maxChecks=std::max<qint64>(1000,budget-totalChecks);
        InverseKinematicsResult ik=solveInverseKinematics(ikReq,cancel);
        totalChecks+=ik.checks;
        if(cancel&&cancel->load()){result.status="CANCELLED";result.error=QStringLiteral("关节路径求解已取消");result.points.clear();result.summary=result.error;return result;}
        if(ik.status=="CANCELLED"||ik.status=="BUDGET_EXCEEDED"){
            result.status=ik.status;result.error=ik.error;result.points.clear();result.summary=result.error;
            result.issues.push_back(issueMap(ik.status,"path",ik.error,{{"failedIndex",int(i)},{"segmentIndex",int(i)}}));
            result.metrics=QVariantMap{{"failedIndex",int(i)},{"failedSegmentIndex",int(i)},{"timeKnown",false},{"estimatedTimeSec",-1.0}};
            return result;
        }
        std::vector<InverseKinematicsSolution> candidates=ik.solutions;
        if(candidates.empty()) return fail("UNREACHABLE",QStringLiteral("首个异常段 %1：目标不可达（无逆解）").arg(i),int(i),{{"targetIndex",int(i)}});
        std::vector<const InverseKinematicsSolution*> valid;
        bool anyLimit=false, anySingular=false;
        for(const auto &s:candidates){
            if(!s.withinSoftLimits){ anyLimit=true; continue; }
            if(request.rejectSingular && s.singular){ anySingular=true; continue; }
            valid.push_back(&s);
        }
        if(valid.empty()){
            if(anySingular && !anyLimit) return fail("SINGULARITY",QStringLiteral("首个异常段 %1：仅存在奇异邻域逆解，拒绝跳点").arg(i),int(i),{{"targetIndex",int(i)}});
            return fail(anyLimit?QStringLiteral("JOINT_LIMIT"):QStringLiteral("SINGULARITY"),QStringLiteral("首个异常段 %1：所有逆解越出软限位或奇异").arg(i),int(i),{{"targetIndex",int(i)}});
        }
        const InverseKinematicsSolution *best=nullptr; double bestStep=1e18,bestScore=1e18;
        const bool hasPrev=(i>0);
        for(const auto *s:valid){
            const double step=jointStepMax(prev,s->joints);
            if(hasPrev && step>maxStep+1e-9) continue;
            const double score=step+0.05*s->score;
            if(score<bestScore){bestScore=score;bestStep=step;best=s;}
        }
        if(!best){
            // 无满足连续性的候选：区分腕部跳变与其他不连续。
            double minStep=1e18; bool wristOnly=true;
            for(const auto *s:valid){
                double wstep=0,otherStep=0;
                for(int j=0;j<6;++j){ const double d=std::abs(s->joints[size_t(j)]-prev[size_t(j)]); if(j>=3)wstep=std::max(wstep,d); else otherStep=std::max(otherStep,d); }
                minStep=std::min(minStep,std::max(wstep,otherStep));
                if(otherStep<=maxStep+1e-9 && wstep>maxStep+1e-9){} else if(std::max(wstep,otherStep)>maxStep+1e-9) wristOnly=false;
            }
            const QString code=(wristOnly && minStep>maxStep)?QStringLiteral("WRIST_JUMP"):QStringLiteral("NO_CONTINUOUS_SOLUTION");
            const QString msg=QStringLiteral("首个异常段 %1：%2（最小关节跳变 %3° 超过连续阈值 %4°）")
                .arg(i).arg(code==QStringLiteral("WRIST_JUMP")?QStringLiteral("腕部跳变"):QStringLiteral("无满足连续性的逆解"))
                .arg(minStep,0,'f',2).arg(maxStep,0,'f',2);
            return fail(code,msg,int(i),{{"targetIndex",int(i)},{"minJointStepDeg",minStep},{"maxJointStepDeg",maxStep}});
        }
        JointPathPoint point; point.index=int(i); point.targetFlange=request.baseToFlangeTargets[i];
        point.candidates=candidates; point.chosen=*best; point.hasChosen=true; point.jointStepMaxDeg=hasPrev?bestStep:0.0;
        result.points.push_back(std::move(point));
        prev=best->joints;
    }
    result.ok=true; result.status=request.profile.simulated?QStringLiteral("OFFLINE_ONLY"):QStringLiteral("PLANNED");
    result.handoffAllowed=!request.profile.simulated;
    double maxStepObserved=0,maxPosErr=0,maxRotErr=0;
    for(const auto &pt:result.points){ maxStepObserved=std::max(maxStepObserved,pt.jointStepMaxDeg); maxPosErr=std::max(maxPosErr,pt.chosen.positionErrorMm); maxRotErr=std::max(maxRotErr,pt.chosen.rotationErrorDeg); }
    result.metrics=QVariantMap{{"pointCount",int(result.points.size())},{"totalChecks",QVariant::fromValue<qlonglong>(totalChecks)},
        {"maxJointStepDeg",maxStepObserved},{"maxPositionErrorMm",maxPosErr},{"maxRotationErrorDeg",maxRotErr},
        {"simulated",request.profile.simulated},{"timeKnown",false},{"estimatedTimeSec",-1.0}};
    result.summary=request.profile.simulated?
        QStringLiteral("模拟档案仅离线验证：%1 点连续逆解（未定时、不可交接、未硬件验收）").arg(int(result.points.size())):
        QStringLiteral("连续逆解 %1 点，最大关节步长 %2°，最大回代误差 %3 mm / %4°").arg(int(result.points.size())).arg(maxStepObserved,0,'f',2).arg(maxPosErr,0,'f',4).arg(maxRotErr,0,'f',4);
    return result;
}

QVariantMap JointPathHandoffCheck::toVariant() const {
    return QVariantMap{{"ok",ok},{"code",code},{"reason",reason},{"invalidatedDependencies",invalidatedDependencies}};
}
JointPathHandoffCheck checkKr210JointPathHandoff(const Kr210JointPathResult &result,const Kr210ModelProfile &currentProfile,
                                                 const KrJointVector &currentStartJoints,const QString &currentToolDigest,
                                                 const QString &currentPathDigest){
    JointPathHandoffCheck out;
    if(!result.ok){ out.code="JOINT_PATH_NOT_SOLVED"; out.reason=result.error.isEmpty()?QStringLiteral("关节路径尚未成功求解"):result.error; return out; }
    const QString modelDigest=kr210ModelDigest(currentProfile);
    const QString startDigest=kr210JointSnapshotDigest(currentStartJoints);
    if(result.modelDigest!=modelDigest) out.invalidatedDependencies<<QStringLiteral("设备模型档案");
    if(result.startSnapshotDigest!=startDigest) out.invalidatedDependencies<<QStringLiteral("起始关节构型");
    if(result.toolDigest!=currentToolDigest) out.invalidatedDependencies<<QStringLiteral("工具位姿版本");
    if(result.pathDigest!=currentPathDigest) out.invalidatedDependencies<<QStringLiteral("工艺路径输入");
    if(!out.invalidatedDependencies.isEmpty()){
        out.ok=false; out.code="JOINT_PATH_STALE";
        out.reason=QStringLiteral("旧关节路径已拒绝交接；需重新求解依赖：")+out.invalidatedDependencies.join(QStringLiteral("、"));
        return out;
    }
    if(result.simulated){ out.ok=false; out.code="OFFLINE_ONLY"; out.reason=QStringLiteral("模拟模型档案只允许离线验证，不可交接"); return out; }
    if(!result.handoffAllowed){ out.ok=false; out.code="JOINT_PATH_NOT_HANDOFFABLE"; out.reason=QStringLiteral("关节路径存在阻断项，不可交接"); return out; }
    QString error; if(!result.validate(error,true)){ out.ok=false; out.code="JOINT_PATH_INVALID"; out.reason=error; return out; }
    out.ok=true; out.code="OK"; return out;
}

} // namespace sanding_ui
