#include "sanding_ui/perception_controller.h"
#include "sanding_ui/camera_controller.h"
#include "sanding_ui/config_loader.h"
#include "sanding_ui/recipe_manager.h"
#include <QJsonObject>
#include <QtConcurrent/QtConcurrentRun>
#include <QSettings>
#include <QRegularExpression>
#include <cmath>

namespace sanding_ui {
void PerceptionController::setRecipeManager(RecipeManager *recipes) {
    if(m_recipes)disconnect(m_recipes,nullptr,this,nullptr);
    m_recipes=recipes;
    if(!recipes)return;
    connect(recipes,&RecipeManager::recipeLoaded,this,[this](const QString &name){loadQualityRecipe(name);});
    connect(recipes,&RecipeManager::recipeSaved,this,[this](const QString &name){if(name==m_recipeName)loadQualityRecipe(name);});
    connect(recipes,&RecipeManager::recipeDeleted,this,[this](const QString &name){if(name==m_recipeName){m_qualityRulesReady=false;invalidateInspection(5);m_message="质检配方已删除，请选择有效规则";emit processingStateChanged();}});
    if(!recipes->currentRecipe().isEmpty())loadQualityRecipe(recipes->currentRecipe());
}
bool PerceptionController::loadQualityRecipe(const QString &name) {
    if(!m_recipes)return false;
    const auto rules=m_recipes->getRecipe(name).value("inspection").toObject().toVariantMap();
    // 显式规则集：缺省 ruleType 时仍按 plane_reference 处理（保留既有配方语义）。
    const QString ruleType=rules.value("ruleType").toString().trimmed();
    const QString effectiveType=ruleType.isEmpty()?QStringLiteral("plane_reference"):ruleType;
    const bool knownType=effectiveType==QStringLiteral("plane_reference")||effectiveType==QStringLiteral("surface_geometry");
    const QStringList required=effectiveType==QStringLiteral("surface_geometry")
        ?QStringList{"ruleId","minNormalRatio"}
        :QStringList{"ruleId","minCoverage","minNormalRatio","maxResidualMm","toleranceMm"};
    bool valid=knownType;for(const auto &key:required)if(!rules.contains(key))valid=false;
    m_recipeName=name;m_qualityRulesReady=false;invalidateInspection(5);
    QVariantMap merged=rules;
    merged["ruleType"]=effectiveType;
    merged["requireCoverage"]=rules.contains("requireCoverage")?rules.value("requireCoverage"):(effectiveType==QStringLiteral("plane_reference"));
    if(!valid||!setStageParameters(5,merged)){
        m_message=knownType?"配方缺少有效 inspection 质检规则，请补齐版本、覆盖率、法向、平面残差与容差":"配方包含未知质量规则集，仅支持 plane_reference 或 surface_geometry";
        emit processingStateChanged();emit inspectionChanged();return false;
    }
    m_qualityRulesReady=true;m_message="质检规则已从配方加载，请重新执行质量检查";emit processingStateChanged();emit inspectionChanged();return true;
}
void PerceptionController::useDefaultQualityRules() {
    m_recipeName.clear();m_qualityRulesReady=true;
    setStageParameters(5,m_defaultQualityRules);invalidateInspection(5);
    m_message="使用设备配置的离线默认规则，请重新执行质量检查";emit processingStateChanged();
}
QVariantMap PerceptionController::inspectionParameters() const {
    const auto &o=m_inspection;
    QVariantMap p{{"sourceConfirmed",o.sourceConfirmed},{"sourceFrame",o.sourceFrame},{"fixtureConfirmed",o.fixtureConfirmed},
        {"statisticalEnabled",o.statisticalEnabled},{"statisticalK",o.statisticalK},{"stddevMultiplier",o.stddevMultiplier},
        {"normalK",o.normalK},{"normalRadiusMm",o.normalRadiusMm},{"normalPositiveZ",o.normalPositiveZ},
        {"referenceDefined",o.referenceDefined},{"referenceMinX",o.referenceMinX},{"referenceMaxX",o.referenceMaxX},
        {"referenceMinY",o.referenceMinY},{"referenceMaxY",o.referenceMaxY},{"referenceZ",o.referenceZ},
        {"referenceCellMm",o.referenceCellMm},{"toleranceMm",o.toleranceMm},{"minCoverage",o.minCoverage},
        {"minNormalRatio",o.minNormalRatio},{"maxResidualMm",o.maxResidualMm},{"ruleId",o.ruleId},
        {"ruleType",o.ruleType},{"requireCoverage",o.requireCoverage}};
    const QStringList keys{"poseX","poseY","poseZ","poseA","poseB","poseC"};for(int i=0;i<6;++i)p[keys[i]]=o.pose[size_t(i)];return p;
}
void PerceptionController::loadInspectionConfiguration(const QString &path) {
    ConfigDocument doc;if(path.isEmpty())doc=ConfigLoader::load("device.yaml");else{QString error;doc.loadFile(path,&error);}
    // 只从配置加载算法默认值；来源、夹具和参考面必须由本次会话显式确认。
    QSettings settings;
    m_inspection.statisticalK=ConfigLoader::resolveInt({},settings,"inspection/statistical_k",doc,"inspection.statistical_k",16,3,128);
    m_inspection.normalK=ConfigLoader::resolveInt({},settings,"inspection/normal_k",doc,"inspection.normal_k",16,3,128);
    m_inspection.normalRadiusMm=ConfigLoader::resolveDouble({},settings,"inspection/normal_radius_mm",doc,"inspection.normal_radius_mm",5,0.001,10000);
    m_inspection.stddevMultiplier=ConfigLoader::resolveDouble({},settings,"inspection/stddev_multiplier",doc,"inspection.stddev_multiplier",1.5,0.01,10);
    m_inspection.minCoverage=ConfigLoader::resolveDouble({},settings,"inspection/min_coverage",doc,"inspection.min_coverage",0.95,0,1);
    m_inspection.minNormalRatio=ConfigLoader::resolveDouble({},settings,"inspection/min_normal_ratio",doc,"inspection.min_normal_ratio",0.9,0,1);
    m_inspection.maxResidualMm=ConfigLoader::resolveDouble({},settings,"inspection/max_residual_mm",doc,"inspection.max_residual_mm",1,0.001,10000);
    m_inspection.ruleType=ConfigLoader::resolveString({},settings,"inspection/rule_type",doc,"inspection.rule_type",QStringLiteral("plane_reference"));
    if(m_inspection.ruleType!=QStringLiteral("plane_reference")&&m_inspection.ruleType!=QStringLiteral("surface_geometry")){
        qWarning().noquote()<<"[config] inspection.rule_type 非法，回退 plane_reference";m_inspection.ruleType=QStringLiteral("plane_reference");}
    m_inspection.requireCoverage=ConfigLoader::resolveBool({},settings,"inspection/require_coverage",doc,"inspection.require_coverage",m_inspection.ruleType==QStringLiteral("plane_reference"));
    m_defaultQualityRules={{"ruleId","offline-plane-v1"},{"ruleType",m_inspection.ruleType},{"requireCoverage",m_inspection.requireCoverage},{"minCoverage",m_inspection.minCoverage},{"minNormalRatio",m_inspection.minNormalRatio},{"maxResidualMm",m_inspection.maxResidualMm},{"toleranceMm",m_inspection.toleranceMm}};
}
QVariantList PerceptionController::stages() const {
    const QStringList names{"降采样","区域裁剪","滤波去噪","工件定位","表面法向","质量检查"};QVariantList list;
    for(int i=0;i<kInspectionStageCount;++i){const auto r=m_stages[size_t(i)];list.append(QVariantMap{{"label",names[i]},{"state",m_stageStates[size_t(i)]},
        {"points",r?r->cloud.validCount:0},{"elapsedMs",r?r->elapsedMs:0}});}return list;
}
void PerceptionController::invalidateInspection(int from) {
    ++m_inspectionRevision;
    if(m_inspectionRunning && m_inspectionStage>=0 && m_inspectionStage<from) from=m_inspectionStage;
    if(m_inspectionCancel)m_inspectionCancel->store(true);
    m_following=false;m_planningInput.reset();
    for(int i=from;i<kInspectionStageCount;++i){if(m_stages[size_t(i)] || m_stageStates[size_t(i)]!="PENDING")m_stageStates[size_t(i)]="STALE";m_stages[size_t(i)].reset();}
    emit inspectionChanged();emit inspectionInvalidated();
}
bool PerceptionController::setStageParameters(int stage,const QVariantMap &values) {
    if(stage<0||stage>=kInspectionStageCount)return false;
    if(stage==0 && values.size()==1 && values.contains("voxelMm")) return setParameters(values);
    if(stage==1){
        for(auto it=values.begin();it!=values.end();++it)if(!it.key().startsWith("roi")){
            invalidateInspection(1);emit processingError("INVALID_INSPECTION_PARAMETER","裁剪步骤只接受 ROI 参数");return false;
        }
        return setParameters(values);
    }
    auto candidate=m_inspection;auto current=inspectionParameters();bool valid=true,changed=false;
    const QStringList sourceKeys{"sourceConfirmed","sourceFrame"},filterKeys{"statisticalEnabled","statisticalK","stddevMultiplier"},
        fixtureKeys{"fixtureConfirmed","poseX","poseY","poseZ","poseA","poseB","poseC"},normalKeys{"normalK","normalRadiusMm","normalPositiveZ"},
        qualityKeys{"referenceDefined","referenceMinX","referenceMaxX","referenceMinY","referenceMaxY","referenceZ","referenceCellMm","toleranceMm","minCoverage","minNormalRatio","maxResidualMm","ruleId","ruleType","requireCoverage"};
    const auto allowed=stage==0?sourceKeys:stage==2?filterKeys:stage==3?fixtureKeys:stage==4?normalKeys:qualityKeys;
    for(auto it=values.begin();it!=values.end();++it){
        if(!allowed.contains(it.key())){valid=false;break;}
        QVariant value;
        if(current[it.key()].type()==QVariant::Bool){const QString t=it.value().toString();if(t!="true"&&t!="false"&&t!="1"&&t!="0"){valid=false;break;}value=(t=="true"||t=="1");}
        else if(current[it.key()].type()==QVariant::String){const QString t=it.value().toString().trimmed();if(!QRegularExpression("^[A-Za-z0-9_./-]{1,64}$").match(t).hasMatch()){valid=false;break;}value=t;}
        else{bool ok=false;double n=it.value().toDouble(&ok);if(!ok||!std::isfinite(n)||(current[it.key()].type()==QVariant::Int&&n!=std::floor(n))){valid=false;break;}value=n;}
        if(current[it.key()]!=value){changed=true;current[it.key()]=value;}
    }
    auto &o=candidate;
    o.sourceConfirmed=current["sourceConfirmed"].toBool();o.sourceFrame=current["sourceFrame"].toString();o.fixtureConfirmed=current["fixtureConfirmed"].toBool();
    o.statisticalEnabled=current["statisticalEnabled"].toBool();o.statisticalK=current["statisticalK"].toInt();o.stddevMultiplier=current["stddevMultiplier"].toDouble();
    o.normalK=current["normalK"].toInt();o.normalRadiusMm=current["normalRadiusMm"].toDouble();o.normalPositiveZ=current["normalPositiveZ"].toBool();
    o.referenceDefined=current["referenceDefined"].toBool();o.referenceMinX=current["referenceMinX"].toDouble();o.referenceMaxX=current["referenceMaxX"].toDouble();
    o.referenceMinY=current["referenceMinY"].toDouble();o.referenceMaxY=current["referenceMaxY"].toDouble();o.referenceZ=current["referenceZ"].toDouble();
    o.referenceCellMm=current["referenceCellMm"].toDouble();o.toleranceMm=current["toleranceMm"].toDouble();o.minCoverage=current["minCoverage"].toDouble();
    o.minNormalRatio=current["minNormalRatio"].toDouble();o.maxResidualMm=current["maxResidualMm"].toDouble();o.ruleId=current["ruleId"].toString();o.ruleType=current["ruleType"].toString();o.requireCoverage=current["requireCoverage"].toBool();
    const QStringList keys{"poseX","poseY","poseZ","poseA","poseB","poseC"};for(int i=0;i<6;++i)o.pose[size_t(i)]=current[keys[i]].toDouble();
    QString error;if(!valid||!o.validate(error)){invalidateInspection(stage);m_message=error.isEmpty()?"字段无效，请输入有限数值或有效坐标名称":error;emit processingError("INVALID_INSPECTION_PARAMETER",m_message);emit processingStateChanged();return false;}
    if(!changed)return true;
    // 质量规则/阈值（第5步）变化撤销质检结果与规划输入，但不改变处理几何参数版本，
    // 使已有目标可在同一几何上按新规则重新评估，而不是被误判为点云版本变化。
    if (stage != 5) ++m_parametersRevision;
    m_inspection=candidate;invalidateInspection(stage);m_message="参数已修改，请从待更新步骤重新执行";emit processingStateChanged();return true;
}
void PerceptionController::startStage(int stage,bool following) {
    if(busy()||!m_input||!m_camera||m_camera->busy()||stage<0||stage>=kInspectionStageCount)return;
    if(stage==5 && !m_qualityRulesReady){m_stageStates[5]="PENDING";m_message="缺少有效质检规则，请加载配方或使用配置默认规则";emit processingStateChanged();emit inspectionChanged();return;}
    if(stage>0&&!m_stages[size_t(stage-1)]){m_message="请先执行有效的上游步骤";emit processingStateChanged();return;}
    if(m_auto){m_auto=false;emit autoProcessChanged();}
    invalidateInspection(stage);
    m_inspectionRunning=true;m_following=following;m_inspectionStage=stage;m_activeInspectionRevision=m_inspectionRevision;++m_requestId;
    m_stageStates[size_t(stage)]="RUNNING";m_state="PROCESSING";m_message="正在执行："+stages()[stage].toMap()["label"].toString();
    m_inspectionCancel=std::make_shared<std::atomic_bool>(false);
    const auto input=m_input;const auto options=m_options;const auto inspection=m_inspection;const auto cancel=m_inspectionCancel;
    const auto upstream=stage>0?m_stages[size_t(stage-1)]:nullptr;
    m_inspectionWorker.setFuture(QtConcurrent::run([stage,input,options,inspection,cancel,upstream]{return std::make_shared<const PointCloudInspectionResult>(inspectPointCloudStage(stage,*input,options,inspection,upstream,cancel));}));
    emit inspectionChanged();emit processingStateChanged();
}
void PerceptionController::finishInspection() {
    const auto shared=m_inspectionWorker.result();
    const auto &result=*shared; m_inspectionRunning=false;
    if(m_activeInspectionRevision!=m_inspectionRevision||result.cancelled){
        if(m_stageStates[size_t(m_inspectionStage)]=="CANCELLING")m_stageStates[size_t(m_inspectionStage)]="CANCELLED";
        m_state="IDLE";m_message="旧请求已取消或失效";emit inspectionChanged();emit processingStateChanged();return;
    }
    const int stage=m_inspectionStage;
    m_stages[size_t(stage)]=shared;
    m_stageStates[size_t(stage)]=result.pending?"PENDING":!result.ok?"FAILED":stage==5?result.qualityState:"SUCCESS";
    m_message=result.error.isEmpty()?"步骤完成："+stages()[stage].toMap()["label"].toString():result.error;
    m_state=result.ok?"COMPLETED":result.pending?"IDLE":"ERROR";
    if(stage<=2&&result.ok){
        m_result=result.preprocessing;
        m_result.rawCount=int(m_input->xyz.size()/3);
        m_result.retention=double(result.cloud.validCount)/m_result.rawCount;
        if(m_stages[0]){m_result.finiteCount=m_stages[0]->preprocessing.finiteCount;m_result.voxelCount=m_stages[0]->cloud.validCount;}
        if(m_stages[1])m_result.roiCount=m_stages[1]->cloud.validCount;
        m_result.elapsedMs=result.elapsedMs;
        m_output=std::shared_ptr<const BackendPointCloud>(shared,&shared->cloud);
        notifyResult();
    }
    emit inspectionChanged();emit processingStateChanged();
    if(result.ok&&stage<kInspectionStageCount-1&&m_following){startStage(stage+1,true);return;}
}
bool PerceptionController::canConfirmPlanning() const {
    return m_qualityRulesReady&&!busy()&&m_camera&&!m_camera->busy()&&m_input&&m_inspection.sourceConfirmed&&m_inspection.fixtureConfirmed
        &&m_stages[5]&&m_stages[5]->ok&&m_stages[5]->qualityPassed;
}
bool PerceptionController::validatePlanningInput(const std::shared_ptr<const PointCloudPlanningInput> &input) const {
    return input&&input==m_planningInput&&canConfirmPlanning()&&input->revision==m_inspectionRevision&&input->parametersRevision==m_parametersRevision
        &&input->calibrationRevision==m_calibrationRevision&&input->inputRevision==m_camera->pointCloudRevision();
}
bool PerceptionController::planningInputValid() const {return validatePlanningInput(m_planningInput);}
bool PerceptionController::confirmPlanningInput() {
    if(!canConfirmPlanning()){m_message="当前结果未通过质量检查，或输入/参数已更新，请重新处理";emit processingStateChanged();return false;}
    auto input=std::make_shared<PointCloudPlanningInput>();input->revision=m_inspectionRevision;input->parametersRevision=m_parametersRevision;input->inputRevision=m_camera->pointCloudRevision();
    input->calibrationRevision=m_calibrationRevision;input->requestId=m_requestId;input->sourceFrame=m_inspection.sourceFrame;
    input->sourceUnit=m_camera->pointCloudUnit();input->ruleId=m_inspection.ruleId;input->raw=m_input;input->result=m_stages[5];
    input->recipeName=m_recipeName;input->taskId=m_taskId;input->capturedAt=m_camera->pointCloudTimestamp();
    input->options=m_inspection;input->preprocessing=m_options;m_planningInput=input;emit inspectionChanged();emit planningInputConfirmed();return true;
}
void PerceptionController::invalidateCalibration(){++m_calibrationRevision;m_inspection.fixtureConfirmed=false;invalidateInspection(3);m_message="标定/设备坐标已变化，请复核夹具位姿并重新处理";emit processingStateChanged();}
QVariantMap PerceptionController::qualityReport() const {
    auto q=m_stages[5];double elapsed=0;for(const auto &r:m_stages)if(r)elapsed+=r->elapsedMs;
    return {{"rawCount",m_input?int(m_input->xyz.size()/3):0},{"state",q?q->qualityState:"PENDING"},{"coverage",q?q->coverage:-1.0},{"residualMm",q?q->residualMm:-1.0},
        {"ruleType",q?q->ruleType:m_inspection.ruleType},{"coverageAvailable",q?q->coverageAvailable:false},{"coverageStatus",q?q->coverageStatus:QStringLiteral("pending")},
        {"normalRatio",m_stages[4]?m_stages[4]->normalRatio:0},{"residualSamples",q?q->residualSamples:0},{"referenceCells",q?q->referenceCells:0},{"missingCells",q?q->missingCells:0},
        {"elapsedMs",elapsed},{"revision",QVariant::fromValue(m_inspectionRevision)},{"requestId",QVariant::fromValue(m_requestId)},
        {"parametersRevision",QVariant::fromValue(m_parametersRevision)},
        {"inputRevision",QVariant::fromValue(m_camera?m_camera->pointCloudRevision():0)},{"calibrationRevision",QVariant::fromValue(m_calibrationRevision)},
        {"recipeName",m_recipeName},{"rulesReady",m_qualityRulesReady},{"frameId",m_inspection.sourceFrame},{"unit","mm"},{"mode","offline"},{"hardwareValidated",false}};
}
// 几何显示始终回到来源坐标，保证原始/处理对比共用坐标链。
void PerceptionController::showInspectionPreview(const QString &mode,bool roi,bool normals,bool candidate,bool missing,int stride){
    if(!m_camera)return;
    std::shared_ptr<const PointCloudInspectionResult> result;for(int i=kInspectionStageCount-1;i>=0;--i)if(m_stages[size_t(i)]&&m_stages[size_t(i)]->ok){result=m_stages[size_t(i)];break;}
    std::shared_ptr<const BackendPointCloud> display;
    if(result)display=result->stage>=3?result->previewCloud:std::shared_ptr<const BackendPointCloud>(result,&result->cloud);
    m_camera->setInspectionPreview(mode,m_input,display);
    std::vector<std::array<double,6>> lines;
    const auto segment=[&](std::array<double,3> a,std::array<double,3> b){lines.push_back({{a[0],a[1],a[2],b[0],b[1],b[2]}});};
    if(roi&&m_options.hasOperator(PointCloudOperator::Roi))for(int axis=0;axis<3;++axis)for(int mask=0;mask<4;++mask){auto a=m_options.roiMin,b=a;int bit=0;for(int k=0;k<3;++k)if(k!=axis){a[k]=b[k]=(mask&(1<<bit++))?m_options.roiMax[k]:m_options.roiMin[k];}b[axis]=m_options.roiMax[axis];segment(a,b);}
    if(normals&&result&&!result->normals.empty())for(int i=0;i<result->cloud.validCount;i+=qBound(1,stride,10000)){if(lines.size()>12000)break;auto p=std::array<double,3>{{result->cloud.xyz[size_t(i)*3],result->cloud.xyz[size_t(i)*3+1],result->cloud.xyz[size_t(i)*3+2]}},end=p;for(int a=0;a<3;++a)end[a]+=result->normals[size_t(i)*3+a]*m_inspection.normalRadiusMm;segment(inspectionTransform(p,m_inspection,true),inspectionTransform(end,m_inspection,true));}
    if(missing&&result)for(size_t i=0;i<result->missing.size();i+=3){auto a=std::array<double,3>{{result->missing[i],result->missing[i+1],result->missing[i+2]}},b=a;a[0]-=m_inspection.referenceCellMm*0.3;b[0]+=m_inspection.referenceCellMm*0.3;segment(inspectionTransform(a,m_inspection,true),inspectionTransform(b,m_inspection,true));}
    if(candidate&&result&&m_inspection.referenceDefined){std::array<double,3> a{{m_inspection.referenceMinX,m_inspection.referenceMinY,m_inspection.referenceZ}},b{{m_inspection.referenceMaxX,m_inspection.referenceMinY,m_inspection.referenceZ}},c{{m_inspection.referenceMaxX,m_inspection.referenceMaxY,m_inspection.referenceZ}},d{{m_inspection.referenceMinX,m_inspection.referenceMaxY,m_inspection.referenceZ}};for(auto edge:std::vector<std::pair<std::array<double,3>,std::array<double,3>>>{{a,b},{b,c},{c,d},{d,a}})segment(inspectionTransform(edge.first,m_inspection,true),inspectionTransform(edge.second,m_inspection,true));}
    m_camera->setPointCloudOverlay(std::move(lines));
}
}
