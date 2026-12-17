#ifndef GRINDING_COLLISION_CHECK_H
#define GRINDING_COLLISION_CHECK_H

/**
 * @file grinding_collision_check.h
 * @brief V1.19 碰撞检测与空行程避障纯离线模块：版本化碰撞场景完整性、保守细分连续
 *        全段碰撞（含自碰/工具授权接触/主轴外壳）、最小间距证据、自由空间绕行重规划
 *        与不确定结果拒绝。不发送机器人指令、不声明硬件验收。
 */
#include "sanding_ui/kr210_kinematics.h"

#include <QVariantList>
#include <QVariantMap>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace sanding_ui {

constexpr int kCollisionSceneSchemaVersion = 1;

enum class CollisionShapeType { Box, Sphere, Capsule, Mesh };
QString collisionShapeTypeName(CollisionShapeType type);
bool collisionShapeTypeFromName(const QString &name, CollisionShapeType &type);

struct CollisionObject {
    QString id;
    QString category; ///< fixture / workpiece / support / environment
    CollisionShapeType shape = CollisionShapeType::Box;
    RigidPose pose; ///< 对象局部系→base
    std::array<double, 3> halfExtents{{0, 0, 0}}; ///< Box（局部 AABB 半尺寸）
    double radius = 0.0;   ///< Sphere/Capsule
    double length = 0.0;   ///< Capsule 沿局部 Z 轴总长
    std::vector<double> vertices;  ///< Mesh 局部顶点 xyz 平铺
    std::vector<int> triangles;    ///< Mesh 三角索引

    bool validate(QString &error) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, CollisionObject &object, QString &error);
};

/** @brief 版本化碰撞场景：夹具/工件/支架/环境 + 机器人连杆/工具/主轴几何参数。 */
struct CollisionScene {
    int schemaVersion = kCollisionSceneSchemaVersion;
    QString sceneId;
    QString units = QStringLiteral("mm");
    QString frame = QStringLiteral("base");
    QString geometryVersion;
    std::array<double, kJointCount> linkRadiiMm{{0, 0, 0, 0, 0, 0}};
    double baseRadiusMm = 0.0;
    double toolRadiusMm = 0.0;
    double toolEffectiveLengthMm = 0.0;
    double spindleRadiusMm = 0.0;
    double spindleStartFraction = 0.0;
    double spindleEndFraction = 0.6;
    bool checkSelfCollision = true;
    std::vector<CollisionObject> objects;

    bool validate(QVariantList *issues = nullptr) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, CollisionScene &scene,
                            QVariantList *issues = nullptr);
};
QString collisionSceneDigest(const CollisionScene &scene);

/** @brief 运动航点：带原路径段映射；接触段保持、空行程可增绕行点。 */
struct CollisionMotionWaypoint {
    KrJointVector joints{};
    int pathIndex = 0;
    int segmentIndex = -1;
    QString segmentType = QStringLiteral("contact"); ///< contact/transition/approach/retract
    QString targetId;
    QString workObjectId;
    bool isVia = false;
    bool hasFlangeTarget = false;
    RigidPose flangeTarget;

    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, CollisionMotionWaypoint &wp, QString &error);
};

/** @brief 授权工艺接触：仅 contact 段内指定工具有效面与目标工件对象允许接触。 */
struct AuthorizedContact {
    int segmentIndex = -1; ///< <0 表示不限制段号但仍须 contact + target/workObject 匹配
    QString targetId;
    QString workObjectId;
    bool authorized = false;
};
QString authorizedContactsDigest(const std::vector<AuthorizedContact> &contacts);
QVariantList authorizedContactsToVariant(const std::vector<AuthorizedContact> &contacts);
bool authorizedContactsFromVariant(const QVariantList &list, std::vector<AuthorizedContact> &contacts,
                                   QString &error);

struct CollisionCheckRequest {
    CollisionScene scene;
    Kr210ModelProfile profile;
    std::vector<CollisionMotionWaypoint> waypoints;
    RigidPose tcpToFlange; ///< tcp→flange（可选；空时使用恒等）
    bool hasTcpToFlange = false;
    std::vector<AuthorizedContact> authorizedContacts;
    QString sceneDigestExpected; ///< 非空时场景变化拒绝（环境变更）
    double sampleStepDeg = 1.0;  ///< 关节空间保守细分最大步进
    qint64 maxChecks = 5000000;
    bool enableSelfCollision = true;
    double contactAllowedToleranceMm = 0.0; ///< 授权接触仍不允许穿透超过该容差（负间距超过则异常）
};

struct CollisionViolation {
    QString objectA;
    QString objectB;
    QString code; ///< COLLISION/SELF_COLLISION/UNAUTHORIZED_TOOL_CONTACT/SPINDLE_INTERFERENCE
    int segmentIndex = -1;
    int pathIndexStart = -1;
    int pathIndexEnd = -1;
    double minimumClearanceMm = 0.0; ///< 中心线间距减半径（<=0 表示接触/穿透）
    QString message;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, CollisionViolation &violation,
                            QString &error);
};

struct CollisionCheckResult {
    int schemaVersion = 1;
    QString algorithmVersion = QStringLiteral("grinding-collision-v1");
    bool ok = false;             ///< 场景有效且检查完成（不代表无碰撞）
    bool sceneComplete = false;
    bool collisionFree = false;
    bool preflightPassed = false;
    bool handoffAllowed = false;
    bool hardwareValidated = false;
    bool cancelled = false;
    bool budgetExceeded = false;
    QString status;
    QString error;
    QString sceneDigest;
    QString modelDigest;
    QString motionDigest;
    QStringList missingObjects;
    std::vector<CollisionViolation> violations;
    double minimumClearanceMm = -1.0;
    double sampleStepDeg = 1.0;
    int checkedPoses = 0;
    int checkedPairs = 0;
    int addedViaCount = 0;
    qint64 checks = 0;
    QVariantMap metrics;
    QString summary;

    bool validate(QString &error, bool requireHandoff = false) const;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap &value, CollisionCheckResult &result,
                            QString &error);
};

/** @brief 全段碰撞检查：场景完整性 -> 连续保守细分 -> 最小间距与违规区间证据。 */
CollisionCheckResult checkMotionCollisions(const CollisionCheckRequest &request,
                                           quint64 requestId = 0,
                                           const std::shared_ptr<std::atomic_bool> &cancel = {});

struct CollisionAvoidanceRequest {
    CollisionCheckRequest check;
    int maxViaPoints = 3;
    int searchBudget = 512;
    double viaJointStepDeg = 15.0;
};
struct CollisionAvoidanceResult {
    bool ok = false;
    bool handoffAllowed = false;
    bool hardwareValidated = false;
    bool contactPreserved = false;
    bool kinematicsRevalidated = false;
    bool collisionFree = false;
    QString status;
    QString error;
    std::vector<CollisionMotionWaypoint> waypoints;
    int addedViaCount = 0;
    CollisionCheckResult preCheck;
    CollisionCheckResult postCheck;
    QVariantList issues;
    QVariantMap metrics;
    QString summary;
    QVariantMap toVariant() const;
};

/** @brief 仅重规划非接触空行程：保持接触轨迹不变，插入必要绕行点并全段复核；失败不回退直连端点。 */
CollisionAvoidanceResult avoidMotionCollisions(const CollisionAvoidanceRequest &request,
                                               quint64 requestId = 0,
                                               const std::shared_ptr<std::atomic_bool> &cancel = {});

} // namespace sanding_ui

#endif // GRINDING_COLLISION_CHECK_H
