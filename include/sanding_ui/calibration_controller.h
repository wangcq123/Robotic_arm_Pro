#ifndef CALIBRATION_CONTROLLER_H
#define CALIBRATION_CONTROLLER_H

/**
 * @file calibration_controller.h
 * @brief 标定控制器 — 工具 TCP 标定与手眼标定的样本采集、计算与应用
 *
 * 负责设备标定页的两类标定流程：
 * - 工具 TCP 标定：四点法采集法兰位姿，按 R_i * TCP + p_i = 接触点求最小二乘解；
 * - 手眼标定：采集法兰位姿与标定板位姿，求解相机与机器人之间的固定变换。
 *
 * 说明：TCP 与手眼均有数学实现；设备反馈、手动输入和合成样本分开记录。
 * 当前仅供离线计算和演示应用，结果始终 hardwareValidated=false，不代表硬件验收。
 */
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QVector3D>

namespace sanding_ui
{

    class MachineController;

    /**
     * @brief 标定控制器类
     *
     * 对 QML 暴露标定类型、步骤、样本数、误差与结果，并处理采集/计算/保存/应用。
     */
    class CalibrationController : public QObject
    {
        Q_OBJECT
        Q_PROPERTY(QString calibrationType READ calibrationType NOTIFY stateChanged)
        Q_PROPERTY(QString typeLabel READ typeLabel NOTIFY stateChanged)
        Q_PROPERTY(QVariantList steps READ steps NOTIFY stateChanged)
        Q_PROPERTY(int currentStep READ currentStep NOTIFY stateChanged)
        Q_PROPERTY(int sampleCount READ sampleCount NOTIFY stateChanged)
        Q_PROPERTY(int minSamples READ minSamples NOTIFY stateChanged)
        Q_PROPERTY(int maxSamples READ maxSamples NOTIFY stateChanged)
        Q_PROPERTY(bool targetPoseAvailable READ targetPoseAvailable NOTIFY stateChanged)
        Q_PROPERTY(QString sampleHint READ sampleHint NOTIFY stateChanged)
        Q_PROPERTY(QString mounting READ mounting WRITE setMounting NOTIFY stateChanged)
        Q_PROPERTY(QVariantList samples READ samples NOTIFY stateChanged)
        Q_PROPERTY(QVariantMap contactPoint READ contactPoint NOTIFY stateChanged)
        Q_PROPERTY(double toolMass READ toolMass WRITE setToolMass NOTIFY toolLoadChanged)
        Q_PROPERTY(double toolCogX READ toolCogX WRITE setToolCogX NOTIFY toolLoadChanged)
        Q_PROPERTY(double toolCogY READ toolCogY WRITE setToolCogY NOTIFY toolLoadChanged)
        Q_PROPERTY(double toolCogZ READ toolCogZ WRITE setToolCogZ NOTIFY toolLoadChanged)
        Q_PROPERTY(double currentError READ currentError NOTIFY stateChanged)
        Q_PROPERTY(QString errorUnit READ errorUnit NOTIFY stateChanged)
        Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
        Q_PROPERTY(QString resultSummary READ resultSummary NOTIFY stateChanged)
        Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
        Q_PROPERTY(bool resultReady READ resultReady NOTIFY stateChanged)
        Q_PROPERTY(bool canApply READ canApply NOTIFY stateChanged)
        Q_PROPERTY(bool applied READ applied NOTIFY stateChanged)
        Q_PROPERTY(QVariantMap result READ result NOTIFY stateChanged)
        Q_PROPERTY(double tcpErrorMm READ tcpErrorMm NOTIFY stateChanged)
        Q_PROPERTY(double handEyeErrorMm READ handEyeErrorMm NOTIFY stateChanged)
        // ── 两类独立会话摘要（互不覆盖）────────────────────────
        Q_PROPERTY(int tcpSampleCount READ tcpSampleCount NOTIFY stateChanged)
        Q_PROPERTY(int handEyeSampleCount READ handEyeSampleCount NOTIFY stateChanged)
        Q_PROPERTY(bool tcpResultReady READ tcpResultReady NOTIFY stateChanged)
        Q_PROPERTY(bool handEyeResultReady READ handEyeResultReady NOTIFY stateChanged)
        Q_PROPERTY(bool tcpApplied READ tcpApplied NOTIFY stateChanged)
        Q_PROPERTY(bool handEyeApplied READ handEyeApplied NOTIFY stateChanged)
        Q_PROPERTY(QString tcpResultSummary READ tcpResultSummary NOTIFY stateChanged)
        Q_PROPERTY(QString handEyeResultSummary READ handEyeResultSummary NOTIFY stateChanged)
        Q_PROPERTY(QString tcpInvalidReason READ tcpInvalidReason NOTIFY stateChanged)
        Q_PROPERTY(QString handEyeInvalidReason READ handEyeInvalidReason NOTIFY stateChanged)
        Q_PROPERTY(QString tcpOrientationNote READ tcpOrientationNote NOTIFY stateChanged)
        Q_PROPERTY(bool saved READ saved NOTIFY stateChanged)
        Q_PROPERTY(bool deviceConfirmed READ deviceConfirmed NOTIFY stateChanged)
        Q_PROPERTY(QString resultSource READ resultSource NOTIFY stateChanged)
        Q_PROPERTY(QVariantMap resultStatus READ resultStatus NOTIFY stateChanged)

    public:
        explicit CalibrationController(MachineController *machine = nullptr, QObject *parent = nullptr);

        QString calibrationType() const;
        QString typeLabel() const;
        QVariantList steps() const;
        int currentStep() const;
        int sampleCount() const { return m_type == Type::None ? 0 : active().samples.size(); }
        int minSamples() const;
        int maxSamples() const;
        /** @brief 是否已设置待配对的标定板位姿（仅手眼采样使用） */
        bool targetPoseAvailable() const { return m_type == Type::None ? false : active().hasTargetPose; }
        QString sampleHint() const;
        /** @brief 手眼安装方式："eye_in_hand"（眼在手上）/ "eye_to_hand"（眼在手外） */
        QString mounting() const { return m_mounting; }
        void setMounting(const QString &mounting);
        /** @brief 已采集样本集合，供界面显示（法兰位姿 + 标定板位姿） */
        QVariantList samples() const;
        /** @brief TCP 四点法拟合得到的接触点（基准点）坐标，无结果时 valid=false */
        QVariantMap contactPoint() const;
        /** @brief 工具负载：质量(kg)与质心(mm) */
        double toolMass() const { return m_toolMass; }
        double toolCogX() const { return m_toolCogX; }
        double toolCogY() const { return m_toolCogY; }
        double toolCogZ() const { return m_toolCogZ; }
        void setToolMass(double v);
        void setToolCogX(double v);
        void setToolCogY(double v);
        void setToolCogZ(double v);
        double currentError() const { return m_type == Type::None ? 0.0 : active().currentError; }
        QString errorUnit() const { return QStringLiteral("mm"); }
        QString statusText() const { return m_statusText; }
        QString resultSummary() const { return m_type == Type::None ? QString() : active().resultSummary; }
        bool busy() const { return m_busy; }
        bool resultReady() const { return m_type == Type::None ? false : active().resultReady; }
        bool canApply() const;
        bool applied() const { return m_type == Type::None ? false : active().applied; }
        QVariantMap result() const { return m_type == Type::None ? QVariantMap() : active().result; }
        double tcpErrorMm() const { return m_tcp.resultReady ? m_tcp.currentError : 0.0; }
        double handEyeErrorMm() const { return m_handEye.resultReady ? m_handEye.currentError : 0.0; }
        // ── 两类独立会话摘要 ────────────────────────────────
        int tcpSampleCount() const { return m_tcp.samples.size(); }
        int handEyeSampleCount() const { return m_handEye.samples.size(); }
        bool tcpResultReady() const { return m_tcp.resultReady; }
        bool handEyeResultReady() const { return m_handEye.resultReady; }
        bool tcpApplied() const { return m_tcp.applied; }
        bool handEyeApplied() const { return m_handEye.applied; }
        QString tcpResultSummary() const { return m_tcp.resultSummary; }
        QString handEyeResultSummary() const { return m_handEye.resultSummary; }
        QString tcpInvalidReason() const { return m_tcp.invalidReason; }
        QString handEyeInvalidReason() const { return m_handEye.invalidReason; }
        /** @brief TCP 结果姿态可用性说明；四点法只解位置，姿态不可用 */
        QString tcpOrientationNote() const;
        bool saved() const { return m_type == Type::None ? false : active().saved; }
        bool deviceConfirmed() const;
        QString resultSource() const;
        /** @brief 计算/保存/局部应用/设备确认/现场验收分离状态（现场验收恒 false） */
        QVariantMap resultStatus() const;

        /** @brief 开始 TCP 标定，仅清空 TCP 会话，不影响手眼会话 */
        Q_INVOKABLE void startTcpCalibration();
        /** @brief 开始手眼标定，仅清空手眼会话，不影响 TCP 会话 */
        Q_INVOKABLE void startHandEyeCalibration();
        /** @brief 采集一个位姿样本：仅接受真实法兰反馈，读取失败时报错且不生成样本 */
        Q_INVOKABLE void addSample();
        /** @brief 追加一个显式演示样本（合成数据，非真实，仅用于离线演示与回归） */
        Q_INVOKABLE void addDemoSample();
        /** @brief 手动输入完整 6 自由度法兰位姿并添加 TCP 样本 */
        Q_INVOKABLE void addManualSample(double x, double y, double z,
                                         double a, double b, double c);
        /** @brief 手动输入法兰与标定板完整 6 自由度位姿并添加手眼样本 */
        Q_INVOKABLE void addManualHandEyeSample(double fx, double fy, double fz,
                                                double fa, double fb, double fc,
                                                double tx, double ty, double tz,
                                                double ta, double tb, double tc);
        /** @brief 提供相机检测到的标定板位姿，供手眼采样配对（相机→标定板） */
        Q_INVOKABLE void setTargetPose(double x, double y, double z, double a, double b, double c);
        /** @brief 设置待配对相机位姿的来源设备/会话/坐标版本（默认 camera/0/camera-v1） */
        Q_INVOKABLE void setTargetPoseMeta(const QString &source, quint64 sessionId,
                                           const QString &coordinateVersion);
        /** @brief 清除待配对的标定板位姿 */
        Q_INVOKABLE void clearTargetPose();
        /** @brief 撤销最近一个样本 */
        Q_INVOKABLE void removeLastSample();
        /** @brief 根据已采集样本计算标定结果 */
        Q_INVOKABLE void compute();
        /** @brief 将标定结果保存为本地 JSON 文件 */
        Q_INVOKABLE void saveResult(const QString &fileUrl);
        /** @brief 应用标定结果（骨架：仅标记状态，不写入真实设备） */
        Q_INVOKABLE void apply();
        /** @brief 清空当前标定类型的样本与结果，保留另一类会话 */
        Q_INVOKABLE void reset();
        /** @brief 设备/版本变更使指定类型结果失效（type: "tcp"/"hand_eye"/"all"） */
        Q_INVOKABLE void invalidateSession(const QString &type, const QString &reason);
        /** @brief 工具/共同设备变更：TCP 失效；基座/相机等共同变更时两类一并失效 */
        Q_INVOKABLE void notifyDeviceChanged(const QString &device, const QString &reason);

    signals:
        void stateChanged();
        void toolLoadChanged();
        void calibrationError(const QString &code, const QString &message);
        void calibrationApplied(const QString &type);

    private:
        enum class Type { None, Tcp, HandEye };
        /** @brief 单个标定样本：法兰位姿 + 可选标定板位姿（相机坐标系） */
        struct Sample
        {
            QVector3D position;
            double a = 0.0;
            double b = 0.0;
            double c = 0.0;
            QVector3D targetPosition;
            double targetA = 0.0;
            double targetB = 0.0;
            double targetC = 0.0;
            bool hasTarget = false;   ///< 是否含相机检测到的标定板位姿
            QString source = "synthetic"; ///< synthetic/manual/feedback，仅描述采样来源
            // 可追溯元数据：设备/协议来源、会话、工具版本、时间与配对偏差。
            QString deviceSource;
            quint64 sessionId = 0;
            QString toolVersion;
            qint64 capturedAtMs = 0;
            qint64 flangeAgeMs = 0;
            qint64 targetCapturedAtMs = 0;
            qint64 targetSkewMs = 0;
            QString targetSource;
            quint64 targetSessionId = 0;
            QString coordinateVersion;
        };

        /** @brief 单类标定的独立会话；TCP 与手眼各自维护，互不覆盖 */
        struct Session
        {
            QVector<Sample> samples;
            QVariantMap result;
            QString resultSummary;
            QString invalidReason;
            double currentError = 0.0;
            bool resultReady = false;
            bool saved = false;
            bool applied = false;
            bool hasContact = false;
            QVector3D contactPoint;
            bool hasTargetPose = false;
            QVector3D targetPosition;
            double targetA = 0.0;
            double targetB = 0.0;
            double targetC = 0.0;
            qint64 targetCapturedAtMs = 0;
            QString targetSource = QStringLiteral("camera");
            quint64 targetSessionId = 0;
            QString targetCoordinateVersion = QStringLiteral("camera-v1");

            void clear();
        };

        void loadConfig();
        void setType(Type type);
        void setStatus(const QString &text);
        void appendSyntheticSample();
        void updateSampleStatus();
        void invalidateResult();
        bool validateSample(const Sample &sample);
        bool readMachinePose(QVector3D &position, double &a, double &b, double &c) const;
        bool computeTcp();
        bool computeHandEye();
        double errorThreshold() const;
        /** @brief 当前活动会话；未选择类型时返回手眼会话占位 */
        Session &active() { return m_type == Type::Tcp ? m_tcp : m_handEye; }
        const Session &active() const { return m_type == Type::Tcp ? m_tcp : m_handEye; }

        MachineController *m_machine = nullptr;
        Type m_type = Type::None;
        Session m_tcp;
        Session m_handEye;
        QString m_statusText = QStringLiteral("请选择标定类型。");
        int m_tcpMinSamples = 4;
        int m_handEyeMinSamples = 10;
        int m_handEyeMaxSamples = 15;
        double m_tcpThresholdMm = 0.5;
        double m_handEyeThresholdMm = 1.0;
        int m_flangeMaxAgeMs = 2000;
        int m_pairMaxSkewMs = 500;
        QString m_mounting = QStringLiteral("eye_to_hand");
        double m_toolMass = 0.0;
        double m_toolCogX = 0.0;
        double m_toolCogY = 0.0;
        double m_toolCogZ = 0.0;
        bool m_busy = false;
    };

} // namespace sanding_ui

#endif // CALIBRATION_CONTROLLER_H
