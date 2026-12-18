#include "sanding_ui/planning_ui_support.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <algorithm>
#include <cmath>

namespace sanding_ui {
namespace {
bool finiteN(double v){return std::isfinite(v);} 
QString digestMap(const QVariantMap &m){return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(m).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());}
QVariantMap issue(const QString &field,const QString &code,const QString &msg){return QVariantMap{{"field",field},{"code",code},{"message",msg}};}
QVariantMap snapshotCore(const PlanningParameterSnapshot &s){
    return QVariantMap{{"schemaVersion",s.schemaVersion},{"snapshotId",s.snapshotId},{"source",s.source},{"unit",s.unit},{"values",s.values}};
}
}

PlanningSourceReview reviewPlanningSources(bool handEyeTimeMatched,bool tcpOrientationAvailable,const QString &handEyeSource,const QString &toolOrientationSource)
{
    PlanningSourceReview r; r.handEyeTimeMatched=handEyeTimeMatched; r.tcpOrientationAvailable=tcpOrientationAvailable;
    r.handEyeSource=handEyeSource; r.toolOrientationSource=toolOrientationSource; return r;
}
QVariantMap PlanningSourceReview::toVariant() const
{
    QVariantList missing, reasons;
    if(!handEyeTimeMatched){ missing<<"handEyeTime"; reasons<<QStringLiteral("手眼采集时间不匹配，禁止使用"); }
    if(!tcpOrientationAvailable){ missing<<"tcpOrientation"; reasons<<QStringLiteral("四点法仅有位置，工具姿态缺失，禁止以零旋转补齐"); }
    if(handEyeSource.trimmed().isEmpty()){ missing<<"handEyeSource"; reasons<<QStringLiteral("缺少手眼来源标识"); }
    if(toolOrientationSource.trimmed().isEmpty() && !tcpOrientationAvailable){ missing<<"toolOrientationSource"; reasons<<QStringLiteral("缺少工具姿态来源"); }
    return QVariantMap{{"ok",missing.isEmpty()},{"missing",missing},{"reasons",reasons},{"handEyeSource",handEyeSource},{"toolOrientationSource",toolOrientationSource}};
}

bool PlanningParameterSnapshot::validate(QVariantList *issues) const
{
    QVariantList local;
    if(schemaVersion!=1) local<<issue("schemaVersion","PARAM_SNAPSHOT_SCHEMA",QStringLiteral("参数快照 schema 不支持"));
    if(snapshotId.trimmed().isEmpty()) local<<issue("snapshotId","PARAM_SNAPSHOT_ID",QStringLiteral("缺少参数快照标识"));
    if(source.trimmed().isEmpty()) local<<issue("source","PARAM_SOURCE_MISSING",QStringLiteral("缺少参数来源"));
    if(unit!="mm_deg") local<<issue("unit","PARAM_UNIT_INVALID",QStringLiteral("参数单位必须为 mm_deg"));
    for(const char *k : {"baseToWorkpiece","tcpToFlange","tool","profile","startJoints","cycleTimeSec","limits","scene"})
        if(!values.contains(QString::fromLatin1(k))) local<<issue(QString::fromLatin1(k),"PARAM_FIELD_MISSING",QStringLiteral("缺少参数项：%1").arg(QString::fromLatin1(k)));
    const auto start=values.value("startJoints").toList();
    if(start.size()!=kJointCount) local<<issue("startJoints","PARAM_AXIS_MISSING",QStringLiteral("起始关节必须包含六轴"));
    else for(int i=0;i<kJointCount;++i){ bool ok=false; const double v=start[i].toDouble(&ok); if(!ok||!finiteN(v)) local<<issue(QStringLiteral("startJoints[%1]").arg(i),"PARAM_NONFINITE",QStringLiteral("起始关节包含非有限值")); }
    const auto limits=values.value("limits").toList();
    if(limits.size()!=kJointCount) local<<issue("limits","PARAM_LIMITS_MISSING",QStringLiteral("限值必须包含六轴"));
    else for(int i=0;i<kJointCount;++i){
        const auto m=limits[i].toMap();
        for(const char *k:{"minPosition","maxPosition","maxVelocity","maxAcceleration","maxJerk"}){ bool ok=false; const double v=m.value(k).toDouble(&ok); if(!ok||!finiteN(v)) local<<issue(QStringLiteral("limits[%1].%2").arg(i).arg(QString::fromLatin1(k)),"PARAM_LIMIT_INVALID",QStringLiteral("限值字段缺失或非法")); }
    }
    bool okC=false; const double cycle=values.value("cycleTimeSec").toDouble(&okC);
    if(!okC||!finiteN(cycle)||cycle<1e-6||cycle>10.0) local<<issue("cycleTimeSec","PARAM_CYCLE_INVALID",QStringLiteral("设备周期非法"));
    if(!local.isEmpty()){ if(issues) issues->append(local); return false; }
    return true;
}
QVariantMap PlanningParameterSnapshot::toVariant() const
{
    QVariantMap m=snapshotCore(*this); m["digest"]=digest; m["confirmed"]=confirmed; m["permissionGranted"]=permissionGranted; return m;
}
bool PlanningParameterSnapshot::fromVariant(const QVariantMap &v,PlanningParameterSnapshot &out,QVariantList *issues)
{
    PlanningParameterSnapshot p; p.schemaVersion=v.value("schemaVersion",0).toInt(); p.snapshotId=v.value("snapshotId").toString();
    p.source=v.value("source").toString(); p.unit=v.value("unit").toString(); p.values=v.value("values").toMap();
    p.digest=v.value("digest").toString(); p.confirmed=v.value("confirmed").toBool(); p.permissionGranted=v.value("permissionGranted").toBool();
    if(!p.validate(issues)) return false;
    if(p.digest.isEmpty()) p.digest=digestMap(snapshotCore(p));
    else if(p.digest!=digestMap(snapshotCore(p))){ if(issues) issues->push_back(issue("digest","PARAM_DIGEST_MISMATCH",QStringLiteral("参数快照摘要不匹配"))); return false; }
    out=p; return true;
}
ParameterFileResult importPlanningParameterFile(const QByteArray &bytes,qint64 maxBytes,const PlanningParameterSnapshot &current)
{
    ParameterFileResult r; r.snapshot=current; r.preservedOriginal=true;
    auto fail=[&](const QString &code,const QString &reason){ r.ok=false; r.code=code; r.reason=reason; r.issues<<issue("file",code,reason); r.snapshot=current; r.preservedOriginal=true; return r; };
    if(maxBytes<=0||maxBytes>64*1024*1024) return fail("PARAM_LIMIT_INVALID",QStringLiteral("参数文件大小上限非法"));
    if(bytes.isEmpty()) return fail("PARAM_EMPTY",QStringLiteral("参数文件为空"));
    if(bytes.size()>maxBytes) return fail("PARAM_FILE_TOO_LARGE",QStringLiteral("参数文件超过大小上限，保留原快照"));
    QJsonParseError pe{}; const QJsonDocument doc=QJsonDocument::fromJson(bytes,&pe);
    if(pe.error!=QJsonParseError::NoError||!doc.isObject()) return fail("PARAM_JSON_INVALID",QStringLiteral("参数文件 JSON 损坏"));
    PlanningParameterSnapshot parsed; QVariantList issues;
    if(!PlanningParameterSnapshot::fromVariant(doc.object().toVariantMap(),parsed,&issues)){
        r.ok=false; r.code="PARAM_FILE_INVALID"; r.reason=issues.isEmpty()?QStringLiteral("参数文件字段非法"):issues.first().toMap().value("message").toString();
        r.issues=issues; r.snapshot=current; r.preservedOriginal=true; return r;
    }
    // 禁止部分混用：整份校验通过后才替换。
    r.ok=true; r.code="PARAM_IMPORTED"; r.reason=QStringLiteral("参数快照校验通过"); r.snapshot=parsed; r.preservedOriginal=false; return r;
}
QVariantMap ParameterFileResult::toVariant() const
{
    return QVariantMap{{"ok",ok},{"code",code},{"reason",reason},{"issues",issues},{"snapshot",snapshot.toVariant()},{"preservedOriginal",preservedOriginal}};
}
ParameterApplyResult applyPlanningParameterSnapshot(const PlanningParameterSnapshot &current,const PlanningParameterSnapshot &draft,const QString &reportDigest,bool cancelEdit)
{
    ParameterApplyResult r; r.applied=current;
    if(cancelEdit){ r.ok=true; r.code="EDIT_CANCELLED"; r.reason=QStringLiteral("取消编辑，保留原快照"); return r; }
    QVariantList issues;
    if(!draft.validate(&issues)){ r.ok=false; r.code="PARAM_INVALID"; r.reason=issues.isEmpty()?QStringLiteral("参数非法"):issues.first().toMap().value("message").toString(); r.issues=issues; return r; }
    const QVariantMap oldCore=snapshotCore(current), newCore=snapshotCore(draft);
    const QStringList keys{"baseToWorkpiece","tcpToFlange","tool","profile","startJoints","cycleTimeSec","limits","scene","authorizedContacts"};
    for(const QString &k:keys){
        const QString oldD=digestMap(QVariantMap{{"v",oldCore.value("values").toMap().value(k)}});
        const QString newD=digestMap(QVariantMap{{"v",newCore.value("values").toMap().value(k)}});
        if(oldD!=newD) r.differences<<QVariantMap{{"field",k},{"oldDigest",oldD},{"newDigest",newD}};
    }
    PlanningParameterSnapshot applied=draft; applied.confirmed=false; applied.permissionGranted=false;
    if(applied.digest.isEmpty()) applied.digest=digestMap(snapshotCore(applied));
    r.reportInvalidated=!reportDigest.trimmed().isEmpty() && !r.differences.isEmpty();
    r.confirmationCarried=false; r.permissionCarried=false;
    r.ok=true; r.code="PARAM_APPLIED"; r.reason=r.reportInvalidated?QStringLiteral("参数已原子应用，版本差异已显示并撤销下游预检报告"):QStringLiteral("参数已原子应用");
    r.applied=applied; return r;
}
QVariantMap ParameterApplyResult::toVariant() const
{
    return QVariantMap{{"ok",ok},{"code",code},{"reason",reason},{"differences",differences},{"reportInvalidated",reportInvalidated},{"confirmationCarried",false},{"permissionCarried",false},{"applied",applied.toVariant()}};
}

bool ModelViewBinding::validate(QVariantList *issues) const
{
    QVariantList local;
    if(!profile.validate(&local)) local<<issue("profile","MODEL_BINDING_INVALID",QStringLiteral("机器人档案缺少连杆/单位/零位约定"));
    for(int i=0;i<kJointCount;++i) if(!finiteN(profile.links[size_t(i)].thetaOffsetDeg)||!finiteN(profile.links[size_t(i)].aMm)||!finiteN(profile.links[size_t(i)].dMm))
        local<<issue(QStringLiteral("links[%1]").arg(i),"MODEL_LINK_MISSING",QStringLiteral("缺少连杆参数"));
    QString e;
    if(!tcpToFlange.validate(e)||tcpToFlange.fromFrame!="tcp"||tcpToFlange.toFrame!="flange") local<<issue("tcpToFlange","MODEL_TOOL_INVALID",e.isEmpty()?QStringLiteral("工具变换必须为 tcp→flange"):e);
    if(baseFrame.trimmed().isEmpty()) local<<issue("baseFrame","MODEL_BASE_FRAME_MISSING",QStringLiteral("缺少基座坐标标识"));
    if(workpieceFrame.trimmed().isEmpty()) local<<issue("workpieceFrame","MODEL_WORKPIECE_FRAME_MISSING",QStringLiteral("缺少工件坐标标识"));
    if(zeroConvention.trimmed().isEmpty()) local<<issue("zeroConvention","MODEL_ZERO_CONVENTION_MISSING",QStringLiteral("缺少零位约定"));
    if(!local.isEmpty()){ if(issues) issues->append(local); return false; }
    return true;
}
QVariantMap ModelViewBinding::toVariant() const
{
    return QVariantMap{{"profile",profile.toVariant()},{"tcpToFlange",tcpToFlange.toVariant()},{"baseFrame",baseFrame},{"workpieceFrame",workpieceFrame},{"zeroConvention",zeroConvention}};
}
QVariantMap ModelViewFrame::toVariant() const
{
    QVariantList q; for(double v:joints)q.push_back(v);
    QVariantList links; for(const auto &p:linkPoses) links.push_back(p.toVariant());
    return QVariantMap{{"valid",valid},{"timeSec",timeSec},{"joints",q},{"linkPoses",links},{"baseToFlange",baseToFlange.toVariant()},{"baseToTcp",baseToTcp.toVariant()},{"baseFrame",baseFrame},{"workpieceFrame",workpieceFrame}};
}
ModelViewFrame sampleModelViewFrame(const ModelViewBinding &binding,const KrJointVector &joints,double timeSec)
{
    ModelViewFrame f; f.timeSec=timeSec; f.joints=joints; f.baseFrame=binding.baseFrame; f.workpieceFrame=binding.workpieceFrame;
    if(!binding.validate(nullptr)||!finiteN(timeSec)) return f;
    const auto fk=forwardKinematics(binding.profile,joints,&binding.tcpToFlange);
    if(!fk.ok) return f;
    f.linkPoses=fk.linkPoses; f.baseToFlange=fk.baseToFlange; f.baseToTcp=fk.baseToTcp; f.valid=true; return f;
}
QVariantMap ModelHierarchyCheck::toVariant() const { return QVariantMap{{"ok",ok},{"error",error},{"changedJoint",changedJoint},{"upstreamMaxErrorMm",upstreamMaxErrorMm},{"downstreamMaxErrorMm",downstreamMaxErrorMm}}; }
ModelHierarchyCheck checkModelJointHierarchy(const ModelViewBinding &binding,const KrJointVector &refJoints,int changedJoint,double deltaDeg)
{
    ModelHierarchyCheck r; r.changedJoint=changedJoint;
    if(changedJoint<0||changedJoint>=kJointCount||!finiteN(deltaDeg)){ r.error=QStringLiteral("关节索引或变化量非法"); return r; }
    if(!binding.validate(nullptr)){ r.error=QStringLiteral("模型绑定缺少连杆/单位/零位约定"); return r; }
    KrJointVector moved=refJoints; moved[size_t(changedJoint)]+=deltaDeg;
    const auto ref=sampleModelViewFrame(binding,refJoints,0.0), cur=sampleModelViewFrame(binding,moved,0.0);
    if(!ref.valid||!cur.valid){ r.error=QStringLiteral("正解失败"); return r; }
    const auto dist=[](const std::array<double,3>&a,const std::array<double,3>&b){return std::sqrt((a[0]-b[0])*(a[0]-b[0])+(a[1]-b[1])*(a[1]-b[1])+(a[2]-b[2])*(a[2]-b[2]));};
    const auto rotDiff=[](const RigidPose &a,const RigidPose &b){
        const auto qa=a.rotationQuaternion(), qb=b.rotationQuaternion();
        const double d=std::abs(qa[0]*qb[0]+qa[1]*qb[1]+qa[2]*qb[2]+qa[3]*qb[3]);
        return 2.0*std::acos(std::max(-1.0,std::min(1.0,d)))*180.0/3.14159265358979323846;
    };
    for(int i=0;i<changedJoint;++i) r.upstreamMaxErrorMm=std::max(r.upstreamMaxErrorMm,dist(ref.linkPoses[size_t(i)].translation,cur.linkPoses[size_t(i)].translation)+rotDiff(ref.linkPoses[size_t(i)],cur.linkPoses[size_t(i)]));
    for(int i=changedJoint;i<kJointCount;++i) r.downstreamMaxErrorMm=std::max(r.downstreamMaxErrorMm,dist(ref.linkPoses[size_t(i)].translation,cur.linkPoses[size_t(i)].translation)+rotDiff(ref.linkPoses[size_t(i)],cur.linkPoses[size_t(i)]));
    r.downstreamMaxErrorMm=std::max(r.downstreamMaxErrorMm,dist(ref.baseToFlange.translation,cur.baseToFlange.translation)+rotDiff(ref.baseToFlange,cur.baseToFlange));
    r.downstreamMaxErrorMm=std::max(r.downstreamMaxErrorMm,dist(ref.baseToTcp.translation,cur.baseToTcp.translation)+rotDiff(ref.baseToTcp,cur.baseToTcp));
    r.ok=r.upstreamMaxErrorMm<=1e-6;
    if(!r.ok) r.error=QStringLiteral("改变关节 %1 时上游连杆不应变化").arg(changedJoint+1);
    return r;
}
ModelLoadToken ModelLoadGate::begin(const QString &profileId)
{
    if(!m_profileId.isEmpty() && m_profileId!=profileId){ ++m_generation; m_loading=false; m_failed=false; }
    m_profileId=profileId; m_loading=true; m_failed=false; m_lastError.clear();
    const quint64 rid=++m_requestId; m_activeRequest=rid;
    return ModelLoadToken{rid,m_generation,profileId};
}
bool ModelLoadGate::accepts(const ModelLoadToken &t) const { return m_loading && t.requestId==m_activeRequest && t.generation==m_generation && t.profileId==m_profileId; }
bool ModelLoadGate::finish(const ModelLoadToken &t,const QString &profileId,bool success)
{
    if(!accepts(t)||profileId!=m_profileId){ return false; }
    m_loading=false; m_failed=!success; m_lastError=success?QString():QStringLiteral("模型加载失败，可重试"); return true;
}
void ModelLoadGate::replaceProfile(const QString &profileId)
{
    if(m_profileId==profileId) return;
    ++m_generation; m_loading=false; m_failed=false; m_profileId=profileId; m_activeRequest=0;
}

CollisionSceneAudit auditCollisionScene(const CollisionScene &scene)
{
    CollisionSceneAudit r; QVariantList issues;
    r.ok=scene.validate(&issues); r.issues=issues; r.unknownSpace=!r.ok;
    for(const QVariant &iv:issues){ const QString f=iv.toMap().value("field").toString(); if(!r.missingObjects.contains(f)) r.missingObjects<<f; }
    r.sceneDigest=collisionSceneDigest(scene);
    return r;
}
QVariantMap CollisionSceneAudit::toVariant() const
{
    return QVariantMap{{"ok",ok},{"unknownSpace",unknownSpace},{"issues",issues},{"missingObjects",missingObjects},{"sceneDigest",sceneDigest}};
}
ViolationSelection selectCollisionViolation(const CollisionCheckResult &result,const std::vector<CollisionMotionWaypoint> &waypoints,int index)
{
    ViolationSelection s;
    if(index<0||index>=int(result.violations.size())) return s;
    const auto &v=result.violations[size_t(index)]; s.ok=true; s.violationIndex=index; s.objectA=v.objectA; s.objectB=v.objectB; s.code=v.code; s.message=v.message;
    s.segmentIndex=v.segmentIndex; s.pathIndexStart=v.pathIndexStart; s.pathIndexEnd=v.pathIndexEnd; s.minimumClearanceMm=v.minimumClearanceMm;
    // 定位对应姿态：优先路径索引区间内航点。
    for(const auto &w:waypoints) if(w.pathIndex>=v.pathIndexStart && w.pathIndex<=v.pathIndexEnd){ s.poseJoints=w.joints; s.hasPose=true; break; }
    if(!s.hasPose && !waypoints.empty()){ s.poseJoints=waypoints.front().joints; s.hasPose=true; }
    s.highlight=QVariantMap{{"objectA",v.objectA},{"objectB",v.objectB},{"segmentIndex",v.segmentIndex},{"pathIndexStart",v.pathIndexStart},{"pathIndexEnd",v.pathIndexEnd},{"minimumClearanceMm",v.minimumClearanceMm},{"code",v.code}};
    return s;
}
QVariantMap ViolationSelection::toVariant() const
{
    QVariantList q; for(double x:poseJoints)q.push_back(x);
    return QVariantMap{{"ok",ok},{"violationIndex",violationIndex},{"objectA",objectA},{"objectB",objectB},{"code",code},{"message",message},
        {"segmentIndex",segmentIndex},{"pathIndexStart",pathIndexStart},{"pathIndexEnd",pathIndexEnd},{"minimumClearanceMm",minimumClearanceMm},
        {"hasPose",hasPose},{"poseJoints",q},{"highlight",highlight}};
}
ContactAuthorizationAudit auditContactAuthorization(const CollisionCheckResult &result,const std::vector<AuthorizedContact> &rules)
{
    ContactAuthorizationAudit a;
    QVariantList unauthorized;
    for(const auto &v:result.violations){
        if(v.code=="UNAUTHORIZED_TOOL_CONTACT"||v.code=="SPINDLE_INTERFERENCE"){
            unauthorized<<QVariantMap{{"objectA",v.objectA},{"objectB",v.objectB},{"code",v.code},{"segmentIndex",v.segmentIndex},{"message",v.message}};
        }
    }
    a.unauthorized=unauthorized;
    QVariantMap expected; for(const auto &r:rules) expected.insert(QString::number(r.segmentIndex)+"|"+r.targetId+ "|" + r.workObjectId, r.authorized);
    QVariantList missingRules, extraRules;
    if(!result.violations.empty()&&rules.empty()) missingRules<<QStringLiteral("缺少授权接触规则");
    a.authorizationDiff=QVariantMap{{"rules",authorizedContactsToVariant(rules)},{"expected",expected},{"unauthorized",unauthorized},{"missingRules",missingRules}};
    a.ok=result.ok && unauthorized.isEmpty() && result.collisionFree && result.sceneComplete;
    return a;
}
QVariantMap ContactAuthorizationAudit::toVariant() const
{
    return QVariantMap{{"ok",ok},{"unauthorized",unauthorized},{"authorizationDiff",authorizationDiff}};
}
AvoidanceComparison compareAvoidance(const std::vector<CollisionMotionWaypoint> &original,const CollisionAvoidanceResult &avoided)
{
    AvoidanceComparison c; c.originalPoints=int(original.size()); c.newPoints=int(avoided.waypoints.size()); c.addedViaCount=avoided.addedViaCount;
    c.contactPreserved=avoided.contactPreserved; c.collisionFreeAfter=avoided.collisionFree&&avoided.postCheck.collisionFree;
    c.minimumClearanceBeforeMm=avoided.preCheck.minimumClearanceMm; c.minimumClearanceAfterMm=avoided.postCheck.minimumClearanceMm;
    c.changed=c.addedViaCount>0||c.newPoints!=c.originalPoints;
    for(const auto &w:avoided.waypoints) if(w.isVia){
        QVariantList q; for(double x:w.joints)q.push_back(x);
        c.addedViaPoints<<QVariantMap{{"joints",q},{"segmentIndex",w.segmentIndex},{"segmentType",w.segmentType}};
    }
    c.ok=avoided.ok&&avoided.handoffAllowed;
    c.canAdopt=c.ok&&c.changed&&c.contactPreserved&&c.collisionFreeAfter&&avoided.kinematicsRevalidated;
    if(!c.ok) c.reason=avoided.error.isEmpty()?QStringLiteral("无可行绕行，禁止直连端点回退"):avoided.error;
    else if(!c.contactPreserved) c.reason=QStringLiteral("绕行改变接触轨迹，禁止采纳");
    else if(!c.collisionFreeAfter) c.reason=QStringLiteral("绕行后仍存在碰撞，禁止采纳");
    else c.reason=QStringLiteral("绕行建议保持接触段并已重验，可采纳");
    return c;
}
QVariantMap AvoidanceComparison::toVariant() const
{
    return QVariantMap{{"ok",ok},{"changed",changed},{"contactPreserved",contactPreserved},{"collisionFreeAfter",collisionFreeAfter},{"canAdopt",canAdopt},
        {"originalPoints",originalPoints},{"newPoints",newPoints},{"addedViaCount",addedViaCount},{"minimumClearanceBeforeMm",minimumClearanceBeforeMm},
        {"minimumClearanceAfterMm",minimumClearanceAfterMm},{"addedViaPoints",addedViaPoints},{"reason",reason}};
}
std::vector<CollisionMotionWaypoint> adoptAvoidanceWaypoints(const CollisionAvoidanceResult &avoided,bool &ok,QString &reason)
{
    ok=avoided.ok&&avoided.handoffAllowed&&avoided.contactPreserved&&avoided.collisionFree&&avoided.kinematicsRevalidated;
    if(!ok){ reason=avoided.error.isEmpty()?QStringLiteral("绕行建议未通过复核，禁止直连端点回退"):avoided.error; return {}; }
    reason=QStringLiteral("已采纳绕行点并重新预检通过"); return avoided.waypoints;
}

QString timedStageColorToken(const QString &t){ if(t=="contact")return "green"; if(t=="approach"||t=="retract")return "yellow"; if(t=="transition")return "purple"; return "gray"; }
QString timedStageLabel(const QString &t){ if(t=="contact")return "接触"; if(t=="approach")return "进刀"; if(t=="retract")return "退刀"; if(t=="transition")return "转场/绕行"; return t; }
QVariantMap TimedSimulationStage::toVariant() const { return QVariantMap{{"type",type},{"colorToken",colorToken},{"label",label},{"startSample",startSample},{"endSample",endSample}}; }
bool TimedSimulationConsole::load(const TimedTrajectoryResult &timed,const TimedPreflightResult &preflight,const Kr210ModelProfile *profile,const RigidPose *tcpToFlange)
{
    QString e; if(!player.load(timed,profile,tcpToFlange,&e)){ loaded=false; status=e; return false; }
    loaded=true; trajectoryDigest=player.sourceDigest(); preflightIssues=preflight.issues; selectedIssue=-1; selectedIssueTimeSec=0.0;
    confirmAllowed=preflight.preflightPassed&&preflight.exportAllowed&&!preflight.hardwareValidated;
    stages.clear();
    for(size_t i=0;i<timed.samples.size();++i){
        const QString type=timed.samples[i].segmentType;
        if(stages.empty()||stages.back().type!=type){ TimedSimulationStage st; st.type=type; st.colorToken=timedStageColorToken(type); st.label=timedStageLabel(type); st.startSample=int(i); st.endSample=int(i); stages.push_back(st); }
        else stages.back().endSample=int(i);
    }
    status=confirmAllowed?QStringLiteral("定时仿真已载入：可查看，不可下发设备"):QStringLiteral("定时仿真已载入：预检未通过，不能确认通过");
    return true;
}
QVariantMap TimedSimulationConsole::currentFrame() const
{
    QVariantMap out{{"loaded",loaded},{"trajectoryDigest",trajectoryDigest},{"confirmAllowed",confirmAllowed},{"status",status},{"selectedIssue",selectedIssue},{"selectedIssueTimeSec",selectedIssueTimeSec}};
    if(!loaded) return out;
    const TimedPlayerFrame f=player.current();
    QVariantList q; for(double x:f.joints)q.push_back(x);
    out["timeSec"]=f.timeSec; out["joints"]=q; out["segmentIndex"]=f.segmentIndex; out["segmentType"]=f.segmentType; out["segmentLabel"]=timedStageLabel(f.segmentType);
    out["colorToken"]=timedStageColorToken(f.segmentType); out["rate"]=player.rate(); out["playing"]=player.playing(); out["durationSec"]=player.durationSec();
    if(f.hasToolPose){ out["baseToFlange"]=f.baseToFlange.toVariant(); out["baseToTcp"]=f.baseToTcp.toVariant(); }
    return out;
}
QVariantMap TimedSimulationConsole::seekToIssue(int index)
{
    if(index<0||index>=preflightIssues.size()) return QVariantMap{{"ok",false},{"reason",QStringLiteral("预检问题索引无效")}};
    selectedIssue=index; const auto m=preflightIssues[index].toMap();
    selectedIssueTimeSec=m.value("timeStartSec").toDouble();
    if(loaded) player.seek(selectedIssueTimeSec);
    confirmAllowed=false;
    return QVariantMap{{"ok",true},{"timeSec",selectedIssueTimeSec},{"axis",m.value("axis")},{"constraint",m.value("constraint")},
        {"objectA",m.value("objectA")},{"objectB",m.value("objectB")},{"message",m.value("message")},{"confirmAllowed",false}};
}
QVariantMap TimedSimulationConsole::validateReport(const TimedPreflightReport &report,const TimedPreflightContext &current)
{
    const PreflightReportValidation v=validateTimedPreflightReport(report,current);
    reportDigest=report.reportDigest;
    if(!v.valid) confirmAllowed=false;
    return v.toVariant();
}
bool TimedSimulationConsole::closePage()
{
    loaded=false; selectedIssue=-1; confirmAllowed=false; stages.clear(); status=QStringLiteral("页面已关闭，旧请求取消"); return true;
}
QVariantMap TimedSimulationConsole::toVariant() const
{
    QVariantList st; for(const auto &s:stages)st.push_back(s.toVariant());
    return QVariantMap{{"loaded",loaded},{"trajectoryDigest",trajectoryDigest},{"reportDigest",reportDigest},{"status",status},
        {"stages",st},{"preflightIssues",preflightIssues},{"selectedIssue",selectedIssue},{"selectedIssueTimeSec",selectedIssueTimeSec},
        {"confirmAllowed",confirmAllowed},{"frame",currentFrame()}};
}

} // namespace sanding_ui
