#ifndef PERCEPTION_CONTROLLER_H
#define PERCEPTION_CONTROLLER_H
#include "sanding_ui/point_cloud_processing.h"
#include <QObject>
#include <QFutureWatcher>
#include <QPointer>
#include <QVariantMap>

namespace sanding_ui {
class CameraController;
class RecipeManager;
struct PointCloudPlanningInput {
    quint64 revision = 0, parametersRevision = 0, inputRevision = 0, calibrationRevision = 0, requestId = 0;
    QString sourceFrame, sourceUnit, ruleId, taskId, capturedAt, recipeName;
    PointCloudOptions preprocessing;
    PointCloudInspectionOptions options;
    std::shared_ptr<const BackendPointCloud> raw;
    std::shared_ptr<const PointCloudInspectionResult> result;
};

// 在线/离线共享同一异步处理链路；所有结果仅描述相机坐标系中的候选区域。
class PerceptionController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString processingState READ processingState NOTIFY processingStateChanged)
    Q_PROPERTY(int rawPointCount READ rawPointCount NOTIFY rawPointCountChanged)
    Q_PROPERTY(int filteredPointCount READ filteredPointCount NOTIFY filteredPointCountChanged)
    Q_PROPERTY(double coverageRatio READ coverageRatio NOTIFY coverageRatioChanged)
    Q_PROPERTY(double meanPointSpacing READ meanPointSpacing NOTIFY meanPointSpacingChanged)
    Q_PROPERTY(bool workpieceLocated READ isWorkpieceLocated NOTIFY workpieceLocatedChanged)
    Q_PROPERTY(double processingTimeMs READ processingTimeMs NOTIFY processingTimeMsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY processingStateChanged)
    Q_PROPERTY(bool exportBusy READ exportBusy NOTIFY processingStateChanged)
    Q_PROPERTY(bool inputAvailable READ inputAvailable NOTIFY inputChanged)
    Q_PROPERTY(QString inputSource READ inputSource NOTIFY inputChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY processingStateChanged)
    Q_PROPERTY(bool autoProcess READ autoProcess WRITE setAutoProcess NOTIFY autoProcessChanged)
    Q_PROPERTY(QVariantMap parameters READ parameters NOTIFY parametersChanged)
    Q_PROPERTY(QVariantMap statistics READ statistics NOTIFY statisticsChanged)
    Q_PROPERTY(QVariantList pipeline READ pipeline NOTIFY pipelineChanged)
    Q_PROPERTY(QVariantList operatorCatalog READ operatorCatalog CONSTANT)
    Q_PROPERTY(QVariantList stages READ stages NOTIFY inspectionChanged)
    Q_PROPERTY(QVariantMap inspectionParameters READ inspectionParameters NOTIFY inspectionChanged)
    Q_PROPERTY(QVariantMap qualityReport READ qualityReport NOTIFY inspectionChanged)
    Q_PROPERTY(bool canConfirmPlanning READ canConfirmPlanning NOTIFY inspectionChanged)
    Q_PROPERTY(bool planningInputValid READ planningInputValid NOTIFY inspectionChanged)
public:
    void setRecipeManager(RecipeManager *recipes);
    Q_INVOKABLE bool loadQualityRecipe(const QString &name);
    Q_INVOKABLE void useDefaultQualityRules();
    void setTaskId(const QString &id) { m_taskId = id; }
    QString taskId() const { return m_taskId; }
    QVariantList stages() const;
    QVariantMap inspectionParameters() const;
    QVariantMap qualityReport() const;
    bool canConfirmPlanning() const;
    bool planningInputValid() const;
    std::shared_ptr<const PointCloudPlanningInput> planningInput() const { return m_planningInput; }
    bool validatePlanningInput(const std::shared_ptr<const PointCloudPlanningInput> &input) const;
    Q_INVOKABLE bool setStageParameters(int stage, const QVariantMap &values);
    Q_INVOKABLE void startStage(int stage, bool following = true);
    Q_INVOKABLE bool confirmPlanningInput();
    Q_INVOKABLE void invalidateCalibration();
    Q_INVOKABLE void showInspectionPreview(const QString &mode, bool roi, bool normals, bool candidate, bool missing, int normalStride = 32);
    explicit PerceptionController(QObject *parent = nullptr);
    ~PerceptionController() override;
    void setCameraController(CameraController *camera);
    void loadConfiguration(const QString &path = QString());
    QString processingState() const { return m_state; }
    int rawPointCount() const { return m_result.rawCount; }
    int filteredPointCount() const { return m_output ? m_output->validCount : 0; }
    double coverageRatio() const { return m_result.retention; }
    double meanPointSpacing() const { return m_result.spacingMm; }
    // 兼容扫描页的旧预处理就绪属性；真实的夹具定位/质量状态使用 stages/qualityReport。
    bool isWorkpieceLocated() const { return m_result.ok; }
    double processingTimeMs() const { return m_result.elapsedMs; }
    bool busy() const { return m_running || m_inspectionRunning; }
    bool exportBusy() const { return m_exporting; }
    bool inputAvailable() const { return bool(m_input); }
    QString inputSource() const { return m_source; }
    QString statusMessage() const { return m_message; }
    bool autoProcess() const { return m_auto; }
    void setAutoProcess(bool enabled);
    QVariantMap parameters() const;
    QVariantMap statistics() const;
    std::shared_ptr<const BackendPointCloud> processedSnapshot() const { return m_output; }
    Q_INVOKABLE bool setParameters(const QVariantMap &values);
    QVariantList pipeline() const;
    QVariantList operatorCatalog() const;
    Q_INVOKABLE bool addOperator(const QString &name);
    Q_INVOKABLE bool removeOperator(const QString &name);
    Q_INVOKABLE bool moveOperator(const QString &name, int delta);
public slots:
    void startProcessing();
    void stopProcessing();
    void resetResult();
    void showProcessedPointCloud();
    void saveProcessedPointCloud(const QString &fileUrl);
signals:
    void inspectionChanged();
    void inspectionInvalidated();
    void planningInputConfirmed();
    void processingStateChanged();
    void rawPointCountChanged();
    void filteredPointCountChanged();
    void coverageRatioChanged();
    void meanPointSpacingChanged();
    void workpieceLocatedChanged();
    void processingTimeMsChanged();
    void processingCompleted();
    void processingError(const QString &code, const QString &message);
    void inputChanged();
    void parametersChanged();
    void statisticsChanged();
    void autoProcessChanged();
    void pointCloudSaved(const QString &filePath);
    void pipelineChanged();
private:
    void invalidateInspection(int from);
    void resetPreprocessingResult(int inspectionFrom);
    void finishInspection();
    void loadInspectionConfiguration(const QString &path);
    QPointer<RecipeManager> m_recipes;
    QString m_taskId, m_recipeName;
    bool m_qualityRulesReady = true;
    QVariantMap m_defaultQualityRules;
    PointCloudInspectionOptions m_inspection;
    std::array<std::shared_ptr<const PointCloudInspectionResult>, kInspectionStageCount> m_stages;
    std::array<QString, kInspectionStageCount> m_stageStates{{"PENDING", "PENDING", "PENDING", "PENDING", "PENDING", "PENDING"}};
    QFutureWatcher<std::shared_ptr<const PointCloudInspectionResult>> m_inspectionWorker;
    std::shared_ptr<std::atomic_bool> m_inspectionCancel;
    std::shared_ptr<const PointCloudPlanningInput> m_planningInput;
    quint64 m_parametersRevision = 0, m_inspectionRevision = 0, m_activeInspectionRevision = 0, m_requestId = 0, m_calibrationRevision = 0;
    int m_inspectionStage = -1;
    bool m_inspectionRunning = false, m_following = false;
    bool commitPipeline(const PointCloudOptions &candidate);
    void syncInput();
    void finishProcessing();
    void notifyResult();
    void scheduleLatest();
    QPointer<CameraController> m_camera;
    std::shared_ptr<const BackendPointCloud> m_input, m_output;
    PointCloudOptions m_options;
    PointCloudResult m_result;
    QFutureWatcher<PointCloudResult> m_worker;
    QFutureWatcher<QString> m_exportWorker;
    std::shared_ptr<std::atomic_bool> m_cancel;
    quint64 m_revision = 0, m_activeRevision = 0;
    QString m_state = "IDLE", m_message = "请加载离线点云或采集在线点云", m_source, m_exportPath;
    bool m_auto = false, m_running = false, m_requested = false, m_exporting = false;
};
} // namespace sanding_ui
#endif
