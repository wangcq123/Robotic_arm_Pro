#include "sanding_ui/point_cloud_processing.h"
#include <QElapsedTimer>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <queue>
#include <stdexcept>

namespace sanding_ui {
namespace {
using Point = std::array<double, 3>;
struct InspectionGuard {
    std::shared_ptr<std::atomic_bool> cancel;
    qint64 checks = 0, limit;
    void poll() const { if (cancel && cancel->load()) throw std::runtime_error("cancelled"); }
    void check() { if (++checks > limit) throw std::runtime_error("budget"); if ((checks & 1023) == 0) poll(); }
};
Point pointAt(const BackendPointCloud &c, int i) { return {{c.xyz[size_t(i)*3], c.xyz[size_t(i)*3+1], c.xyz[size_t(i)*3+2]}}; }
// 精确 k 近邻树，计算受统一预算与取消标志约束。
class NeighborTree {
    const BackendPointCloud &cloud;
    std::vector<int> indices;
    InspectionGuard &guard;
    int build(int begin, int end, int axis) {
        if (begin >= end) return -1;
        guard.poll();
        const int mid = (begin + end) / 2;
        std::nth_element(indices.begin()+begin, indices.begin()+mid, indices.begin()+end,
            [&](int a, int b) { return cloud.xyz[size_t(a)*3+axis] < cloud.xyz[size_t(b)*3+axis]; });
        build(begin, mid, (axis+1)%3); build(mid+1, end, (axis+1)%3);
        return mid;
    }
    using Heap = std::priority_queue<std::pair<double,int>>;
    void query(const Point &p, int excluded, int k, double maxD2, int begin, int end, int axis, Heap &heap) const {
        if (begin >= end) return;
        guard.check();
        const int mid=(begin+end)/2, index=indices[size_t(mid)];
        const auto q=pointAt(cloud,index);
        double d2=0; for(int a=0;a<3;++a) d2+=(q[a]-p[a])*(q[a]-p[a]);
        if (index!=excluded && d2<=maxD2 && (int(heap.size())<k || d2<heap.top().first)) {
            heap.emplace(d2,index); if (int(heap.size())>k) heap.pop();
        }
        const double delta=p[axis]-q[axis];
        const int next=(axis+1)%3;
        if(delta<0) query(p,excluded,k,maxD2,begin,mid,next,heap);
        else query(p,excluded,k,maxD2,mid+1,end,next,heap);
        const double bound=int(heap.size())==k?std::min(maxD2,heap.top().first):maxD2;
        if(delta*delta<=bound) {
            if(delta<0) query(p,excluded,k,maxD2,mid+1,end,next,heap);
            else query(p,excluded,k,maxD2,begin,mid,next,heap);
        }
    }
public:
    NeighborTree(const BackendPointCloud &c, InspectionGuard &g):cloud(c),guard(g) {
        indices.resize(c.xyz.size()/3); std::iota(indices.begin(),indices.end(),0); build(0,int(indices.size()),0);
    }
    std::vector<std::pair<double,int>> nearest(int index,int k,double radius=1e30) const {
        Heap heap; query(pointAt(cloud,index),index,k,radius*radius,0,int(indices.size()),0,heap);
        std::vector<std::pair<double,int>> values;
        while(!heap.empty()) {values.push_back(heap.top());heap.pop();} return values;
    }
};
// 对称 3×3 Jacobi 特征分解，最小特征向量作为局部 PCA 法向。
bool normalFor(const BackendPointCloud &cloud,int index,const std::vector<std::pair<double,int>> &neighbors,Point &normal) {
    if(neighbors.size()<3) return false;
    Point center=pointAt(cloud,index);
    for(const auto &n:neighbors) {const auto p=pointAt(cloud,n.second);for(int a=0;a<3;++a)center[a]+=p[a];}
    for(auto &v:center)v/=double(neighbors.size()+1);
    double matrix[3][3]={},vectors[3][3]={{1,0,0},{0,1,0},{0,0,1}};
    const auto accumulate=[&](const Point &p){for(int a=0;a<3;++a)for(int b=0;b<3;++b)matrix[a][b]+=(p[a]-center[a])*(p[b]-center[b]);};
    accumulate(pointAt(cloud,index));for(const auto &n:neighbors)accumulate(pointAt(cloud,n.second));
    for(int it=0;it<24;++it){
        int a=0,b=1; for(int i=0;i<3;++i)for(int j=i+1;j<3;++j)if(std::abs(matrix[i][j])>std::abs(matrix[a][b])){a=i;b=j;}
        if(std::abs(matrix[a][b])<1e-12)break;
        const double angle=0.5*std::atan2(2*matrix[a][b],matrix[b][b]-matrix[a][a]),c=std::cos(angle),s=std::sin(angle);
        const double aa=matrix[a][a],bb=matrix[b][b],ab=matrix[a][b];
        for(int k=0;k<3;++k)if(k!=a&&k!=b){double ka=matrix[k][a],kb=matrix[k][b];matrix[k][a]=matrix[a][k]=c*ka-s*kb;matrix[k][b]=matrix[b][k]=s*ka+c*kb;}
        matrix[a][a]=c*c*aa-2*c*s*ab+s*s*bb;matrix[b][b]=s*s*aa+2*c*s*ab+c*c*bb;matrix[a][b]=matrix[b][a]=0;
        for(int k=0;k<3;++k){double va=vectors[k][a],vb=vectors[k][b];vectors[k][a]=c*va-s*vb;vectors[k][b]=s*va+c*vb;}
    }
    std::array<int,3> order{{0,1,2}};std::sort(order.begin(),order.end(),[&](int a,int b){return matrix[a][a]<matrix[b][b];});
    if(matrix[order[2]][order[2]]<=1e-12 || matrix[order[1]][order[1]]<=matrix[order[2]][order[2]]*1e-6)return false;
    // 近似各向同性的邻域无法提供可靠法向。
    if(matrix[order[0]][order[0]]>matrix[order[1]][order[1]]*0.5)return false;
    for(int k=0;k<3;++k)normal[k]=vectors[k][order[0]];
    return true;
}
}
bool PointCloudInspectionOptions::validate(QString &error) const {
    const auto finite=[](double v){return std::isfinite(v)&&std::abs(v)<=1e7;};
    if (ruleType != QStringLiteral("plane_reference") && ruleType != QStringLiteral("surface_geometry")) {
        error="未知质量规则集：仅支持 plane_reference 或 surface_geometry";return false;
    }
    if(sourceFrame.isEmpty()||sourceFrame.size()>64||ruleId.isEmpty()||ruleId.size()>64
        ||!std::all_of(pose.begin(),pose.end(),finite)||statisticalK<3||statisticalK>128||normalK<3||normalK>128
        ||!finite(stddevMultiplier)||stddevMultiplier<=0||stddevMultiplier>10||!finite(normalRadiusMm)||normalRadiusMm<0.001||normalRadiusMm>10000
        ||!finite(referenceMinX)||!finite(referenceMaxX)||!finite(referenceMinY)||!finite(referenceMaxY)||!finite(referenceZ)
        ||referenceMinX>=referenceMaxX||referenceMinY>=referenceMaxY||!finite(referenceCellMm)||referenceCellMm<0.001
        ||!finite(toleranceMm)||toleranceMm<0.001||!finite(maxResidualMm)||maxResidualMm<=0
        ||!finite(minCoverage)||minCoverage<0||minCoverage>1||!finite(minNormalRatio)||minNormalRatio<0||minNormalRatio>1) {
        error="检查参数非法：请核对坐标、邻域、参考面范围和阈值";return false;
    }
    const double cells=std::ceil((referenceMaxX-referenceMinX)/referenceCellMm)*std::ceil((referenceMaxY-referenceMinY)/referenceCellMm);
    if(cells>1000000){error="参考面网格超过一百万格，请增大网格边长";return false;}
    for(int i=3;i<6;++i)if(std::abs(pose[size_t(i)])>360){error="夹具角度须位于 ±360°";return false;}
    return true;
}
Point inspectionTransform(const Point &p,const PointCloudInspectionOptions &o,bool inverse,bool vector){
    const double a=o.pose[3]*M_PI/180,b=o.pose[4]*M_PI/180,c=o.pose[5]*M_PI/180;
    const double ca=std::cos(a),sa=std::sin(a),cb=std::cos(b),sb=std::sin(b),cc=std::cos(c),sc=std::sin(c);
    const double r[3][3]={{ca*cb,ca*sb*sc-sa*cc,ca*sb*cc+sa*sc},{sa*cb,sa*sb*sc+ca*cc,sa*sb*cc-ca*sc},{-sb,cb*sc,cb*cc}};
    Point q=p,out{{0,0,0}};
    if(inverse&&!vector)for(int i=0;i<3;++i)q[i]-=o.pose[i];
    for(int i=0;i<3;++i){for(int j=0;j<3;++j)out[i]+=(inverse?r[j][i]:r[i][j])*q[j];if(!inverse&&!vector)out[i]+=o.pose[i];}return out;
}
PointCloudInspectionResult inspectPointCloudStage(int stage,const BackendPointCloud &input,const PointCloudOptions &options,
    const PointCloudInspectionOptions &o,const std::shared_ptr<const PointCloudInspectionResult> &upstream,
    const std::shared_ptr<std::atomic_bool> &cancel){
    PointCloudInspectionResult result;result.stage=stage;QElapsedTimer timer;timer.start();InspectionGuard guard{cancel,0,options.maxNeighborChecks};
    try{
        if(!o.validate(result.error)||!options.validate(result.error))return result;
        guard.poll();
        if(stage<0||stage>=kInspectionStageCount){result.error="未知处理阶段";return result;}
        if(!o.sourceConfirmed){result.pending=true;result.error="请确认源单位与来源坐标系";return result;}
        if(stage>0&&(!upstream||!upstream->ok||upstream->stage!=stage-1)){result.error="请先执行上游步骤";return result;}
        const BackendPointCloud &source=stage==0?input:upstream->cloud;
        if(stage<=2){
            auto settings=options;
            if(stage==0){
                // 首步固定体素质心降采样，不受通用算子列表的成员关系或顺序影响。
                settings.pipeline={PointCloudOperator::Voxel};
            } else if(stage==1){
                settings.pipeline=options.hasOperator(PointCloudOperator::Roi)
                    ?std::vector<PointCloudOperator>{PointCloudOperator::Roi}:std::vector<PointCloudOperator>{};
            } else {
                // 体素和 ROI 已在前两步完成，滤波阶段不得再次执行。
                settings.pipeline.erase(std::remove_if(settings.pipeline.begin(),settings.pipeline.end(),
                    [](PointCloudOperator op){return op==PointCloudOperator::Roi||op==PointCloudOperator::Voxel;}),settings.pipeline.end());
            }
            result.preprocessing=PointCloudProcessing::process(source,settings,cancel);
            if(!result.preprocessing.ok){result.cancelled=result.preprocessing.cancelled;result.error=result.preprocessing.error;return result;}
            result.cloud=std::move(result.preprocessing.cloud);
            if(stage==2&&o.statisticalEnabled){
                if(result.cloud.validCount<=o.statisticalK){result.error="统计滤波点数必须大于邻域点数";return result;}
                NeighborTree tree(result.cloud,guard);std::vector<double> means(size_t(result.cloud.validCount),0);
                double mean=0,variance=0;
                for(int i=0;i<result.cloud.validCount;++i){guard.poll();auto neighbors=tree.nearest(i,o.statisticalK);for(const auto &n:neighbors)means[size_t(i)]+=std::sqrt(n.first);means[size_t(i)]/=neighbors.size();mean+=means[size_t(i)];}
                mean/=means.size();for(double v:means)variance+=(v-mean)*(v-mean);variance/=means.size();
                BackendPointCloud clean;const double threshold=mean+o.stddevMultiplier*std::sqrt(variance);
                for(int i=0;i<result.cloud.validCount;++i){guard.poll();if(means[size_t(i)]<=threshold)clean.xyz.insert(clean.xyz.end(),result.cloud.xyz.begin()+size_t(i)*3,result.cloud.xyz.begin()+size_t(i)*3+3);}
                clean.width=clean.validCount=int(clean.xyz.size()/3);clean.height=1;result.cloud=std::move(clean);
                if(result.cloud.validCount<options.minRegionPoints){result.error="统计滤波后有效点不足";return result;}
                NeighborTree spacingTree(result.cloud,guard);
                double spacing=0;int samples=0;
                const int stride=std::max(1,(result.cloud.validCount+2047)/2048);
                for(int i=0;i<result.cloud.validCount;i+=stride){guard.poll();const auto nearest=spacingTree.nearest(i,1);if(!nearest.empty()){spacing+=std::sqrt(nearest.front().first);++samples;}}
                result.preprocessing.spacingSamples=samples;result.preprocessing.spacingMm=samples?spacing/samples:0;
            }
        }else{
            result.cloud=source;
            result.previewCloud=upstream->previewCloud;
            if(stage==3){
                result.previewCloud=std::shared_ptr<const BackendPointCloud>(upstream,&upstream->cloud);
                if(!o.fixtureConfirmed){result.pending=true;result.error="请确认已知夹具 T_workpiece_source；未进行自动配准";return result;}
                for(int i=0;i<source.validCount;++i){if((i&1023)==0)guard.poll();auto p=inspectionTransform(pointAt(source,i),o);for(int a=0;a<3;++a)result.cloud.xyz[size_t(i)*3+a]=float(p[a]);}
            }else if(stage==4){
                NeighborTree tree(source,guard);result.normals.resize(source.xyz.size(),0);
                for(int i=0;i<source.validCount;++i){guard.poll();Point normal;auto near=tree.nearest(i,o.normalK,o.normalRadiusMm);if(!normalFor(source,i,near,normal))continue;
                    const double sign=(normal[2]>=0)==o.normalPositiveZ?1:-1;for(int a=0;a<3;++a)result.normals[size_t(i)*3+a]=float(normal[a]*sign);++result.validNormals;}
                result.normalRatio=double(result.validNormals)/source.validCount;
            }else{
                result.normals=upstream->normals;result.validNormals=upstream->validNormals;result.normalRatio=upstream->normalRatio;
                result.ruleType=o.ruleType;
                if(o.ruleType==QStringLiteral("surface_geometry")){
                    // 无参考面规则：不得套用平面网格或伪造覆盖率，仅按数据与法向局部检查。
                    result.coverageAvailable=false;result.coverage=-1.0;result.residualMm=-1.0;
                    result.coverageStatus=o.requireCoverage?QStringLiteral("required_missing"):QStringLiteral("unavailable_no_reference");
                    if(o.requireCoverage){
                        result.qualityPassed=false;
                        result.error="规则要求参考覆盖，但 surface_geometry 无参考面；不能放行";
                    }else{
                        const bool enoughPoints=source.validCount>=3;
                        const bool normalsOk=result.validNormals>0&&result.normalRatio>=o.minNormalRatio;
                        result.qualityPassed=enoughPoints&&normalsOk;
                        if(!result.qualityPassed)
                            result.error=QString("质量未通过：有效点 %1，法向有效 %2%；无参考面，未计算覆盖率").arg(source.validCount).arg(result.normalRatio*100,0,'f',1);
                    }
                    result.qualityState=result.qualityPassed?"PASSED":"FAILED";
                }else{
                    result.coverageAvailable=true;result.coverageStatus=QStringLiteral("available");
                    if(!o.referenceDefined){result.pending=true;result.error="待定义参考面：工件坐标系 XY 平面矩形";return result;}
                    const int nx=int(std::ceil((o.referenceMaxX-o.referenceMinX)/o.referenceCellMm)),ny=int(std::ceil((o.referenceMaxY-o.referenceMinY)/o.referenceCellMm));
                    std::vector<unsigned char> observed(size_t(nx)*ny,0);result.referenceCells=nx*ny;
                    double sum=0;int inside=0;
                    for(int i=0;i<source.validCount;++i){guard.poll();auto p=pointAt(source,i);if(p[0]<o.referenceMinX||p[0]>o.referenceMaxX||p[1]<o.referenceMinY||p[1]>o.referenceMaxY)continue;
                        const double dz=p[2]-o.referenceZ;sum+=dz*dz;++inside;if(std::abs(dz)>o.toleranceMm)continue;
                        const int x=std::min(nx-1,int((p[0]-o.referenceMinX)/(o.referenceMaxX-o.referenceMinX)*nx)),y=std::min(ny-1,int((p[1]-o.referenceMinY)/(o.referenceMaxY-o.referenceMinY)*ny));observed[size_t(y)*nx+x]=1;}
                    result.residualSamples=inside;
                    result.residualMm=inside?std::sqrt(sum/inside):0;
                    for(int y=0;y<ny;++y)for(int x=0;x<nx;++x){guard.poll();if(observed[size_t(y)*nx+x])continue;++result.missingCells;
                        if(result.missing.size()<30000){result.missing.push_back(float(o.referenceMinX+(x+0.5)*(o.referenceMaxX-o.referenceMinX)/nx));result.missing.push_back(float(o.referenceMinY+(y+0.5)*(o.referenceMaxY-o.referenceMinY)/ny));result.missing.push_back(float(o.referenceZ));}}
                    result.coverage=1-double(result.missingCells)/result.referenceCells;
                    result.qualityPassed=inside>0&&result.validNormals>0&&result.coverage>=o.minCoverage&&result.normalRatio>=o.minNormalRatio&&result.residualMm<=o.maxResidualMm;
                    result.qualityState=result.qualityPassed?"PASSED":"FAILED";
                    if(!result.qualityPassed)result.error=QString("质量未通过：覆盖 %1%，法向有效 %2%，平面残差 %3 mm；请检查定位/法向或重扫").arg(result.coverage*100,0,'f',1).arg(result.normalRatio*100,0,'f',1).arg(result.residualMm,0,'f',3);
                }
            }
        }
        if(stage==2){
            result.preprocessing.center={{0,0,0}};
            result.preprocessing.min=result.preprocessing.max=pointAt(result.cloud,0);
            for(int i=0;i<result.cloud.validCount;++i){if((i&1023)==0)guard.poll();const auto p=pointAt(result.cloud,i);for(int a=0;a<3;++a){result.preprocessing.center[a]+=p[a];result.preprocessing.min[a]=std::min(result.preprocessing.min[a],p[a]);result.preprocessing.max[a]=std::max(result.preprocessing.max[a],p[a]);}}
            for(double &v:result.preprocessing.center)v/=result.cloud.validCount;
        }
        guard.poll();result.ok=true;
    }catch(...){result.cancelled=cancel&&cancel->load();result.error=result.cancelled?"处理已取消":"邻域计算超预算或资源不足，请调整点数/邻域";result.cloud={};}
    result.neighborChecks=guard.checks;result.elapsedMs=timer.nsecsElapsed()/1000000.0;return result;
}
}
