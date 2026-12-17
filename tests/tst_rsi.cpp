/**
 * @file tst_rsi.cpp
 * @brief RSI 离线核心回归：协议、轨迹、校验、采样、会话/模拟器 loopback、配置。
 *
 * 不依赖相机 SDK、不访问真实硬件。
 */
#include <QtTest>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUdpSocket>

#include <limits>

#include "sanding_ui/joint_trajectory.h"
#include "sanding_ui/rsi_config_loader.h"
#include "sanding_ui/rsi_protocol.h"
#include "sanding_ui/rsi_runtime_client.h"
#include "sanding_ui/rsi_session.h"
#include "sanding_ui/rsi_simulator.h"

using namespace sanding_ui;

namespace
{
    MotionLimits makeLimits()
    {
        MotionLimits limits;
        for (AxisLimit &axis : limits.axis)
        {
            axis.minPosition = -1000.0;
            axis.maxPosition = 1000.0;
            axis.maxVelocity = 1000.0;
            axis.maxAcceleration = 5000.0;
            axis.maxJerk = 0.0;
            axis.valid = true;
        }
        return limits;
    }

    QByteArray makeTrajectoryJson(bool withDerivatives = true, bool valid = true)
    {
        QJsonObject root;
        root.insert(QStringLiteral("schema_version"), 1);
        root.insert(QStringLiteral("robot_model"), QStringLiteral("KR210-R2700-2"));
        QJsonArray names;
        for (int i = 1; i <= 6; ++i)
            names.append(QStringLiteral("A%1").arg(i));
        root.insert(QStringLiteral("joint_names"), names);
        root.insert(QStringLiteral("time_unit"), QStringLiteral("s"));
        root.insert(QStringLiteral("angle_unit"), QStringLiteral("deg"));
        root.insert(QStringLiteral("limit_profile"), QStringLiteral("test"));
        QJsonArray points;
        const double times[] = {0.0, 0.5, 1.0};
        for (double t : times)
        {
            QJsonObject point;
            point.insert(QStringLiteral("t"), t);
            QJsonArray q;
            for (int i = 0; i < 6; ++i)
                q.append(valid ? t * 10.0 : std::numeric_limits<double>::quiet_NaN());
            point.insert(QStringLiteral("q"), q);
            if (withDerivatives)
            {
                QJsonArray qd;
                QJsonArray qdd;
                for (int i = 0; i < 6; ++i)
                {
                    qd.append(10.0);
                    qdd.append(0.0);
                }
                point.insert(QStringLiteral("qd"), qd);
                point.insert(QStringLiteral("qdd"), qdd);
            }
            points.append(point);
        }
        root.insert(QStringLiteral("points"), points);
        return QJsonDocument(root).toJson(QJsonDocument::Compact);
    }
} // namespace

class RsiCoreTest : public QObject
{
    Q_OBJECT
private slots:
    void protocolRoundTrip()
    {
        RsiConfig config;
        config.maxMessageBytes = 4096;
        RsiProtocol protocol(config);
        JointVector actual{1, 2, 3, 4, 5, 6};
        const QByteArray request = protocol.buildRequest(actual, 42);
        RsiFrame frame;
        const RsiParseResult parsed = protocol.parse(request, frame);
        QVERIFY2(parsed.valid, qPrintable(parsed.message));
        QCOMPARE(frame.ipoc, quint64(42));
        QVERIFY(frame.hasActualPosition);
        QCOMPARE(frame.actualPosition[0], 1.0);

        const QByteArray response = protocol.buildResponse(JointVector{0.1, 0.2, 0.3, 0.4, 0.5, 0.6}, 42, true, "Stop");
        RsiResponseData data;
        QVERIFY(protocol.parseResponse(response, data).valid);
        QCOMPARE(data.ipoc, quint64(42));
        QVERIFY(data.stopRequest);
        QCOMPARE(data.corrections[5], 0.6);
    }

    void protocolRejectsMalformed()
    {
        RsiConfig config;
        RsiProtocol protocol(config);
        RsiFrame frame;
        // 根节点错误。
        QVERIFY(!protocol.parse("<Foo><IPOC>1</IPOC></Foo>", frame).valid);
        // 缺少 IPOC。
        QVERIFY(!protocol.parse("<Rob><AIPos A1=\"1\" A2=\"2\" A3=\"3\" A4=\"4\" A5=\"5\" A6=\"6\"/></Rob>", frame).valid);
        // 非有限数值。
        QVERIFY(!protocol.parse("<Rob><AIPos A1=\"nan\" A2=\"2\" A3=\"3\" A4=\"4\" A5=\"5\" A6=\"6\"/><IPOC>1</IPOC></Rob>", frame).valid);
        // 重复 IPOC。
        QVERIFY(!protocol.parse("<Rob><IPOC>1</IPOC><IPOC>2</IPOC></Rob>", frame).valid);
        // 超大报文。
        RsiConfig tiny;
        tiny.maxMessageBytes = 32;
        RsiProtocol strict(tiny);
        QVERIFY(!strict.parse(QByteArray(64, 'x'), frame).valid);
        // 缺省配置要求真实执行时缺对端/模型/档案。
        QString reason;
        QVERIFY(RsiProtocol::hasRealExecutionBlockers(config, reason));
        RsiConfig complete;
        complete.bindPort = 5000;
        complete.peerAddress = QStringLiteral("192.168.1.10");
        complete.peerPort = 5000;
        complete.sessionId = 7;
        complete.robotModel = QStringLiteral("KR210");
        complete.profileHash = QStringLiteral("abc");
        complete.profileName = QStringLiteral("site");
        QVERIFY(!RsiProtocol::hasRealExecutionBlockers(complete, reason));
    }

    void trajectoryParseAndValidate()
    {
        JointTrajectory trajectory;
        QString error;
        QVERIFY2(JointTrajectoryCodec::fromJson(makeTrajectoryJson(), trajectory, error), qPrintable(error));
        QCOMPARE(trajectory.points.size(), 3);
        QVERIFY(trajectory.points.first().hasVelocity);

        const TrajectoryValidationResult ok = TrajectoryValidator::validate(trajectory, makeLimits());
        QVERIFY2(ok.valid, qPrintable(ok.message));

        // NaN 位置被拒绝。
        QVERIFY(!JointTrajectoryCodec::fromJson(makeTrajectoryJson(true, false), trajectory, error));

        // 时间倒序被拒绝。
        QJsonObject root = QJsonDocument::fromJson(makeTrajectoryJson()).object();
        QJsonArray points = root.value(QStringLiteral("points")).toArray();
        points[1] = points[2];
        root.insert(QStringLiteral("points"), points);
        QVERIFY(!JointTrajectoryCodec::fromJson(QJsonDocument(root).toJson(), trajectory, error));

        // 内容校验不匹配被拒绝。
        root = QJsonDocument::fromJson(makeTrajectoryJson()).object();
        root.insert(QStringLiteral("content_sha256"), QStringLiteral("deadbeef"));
        QVERIFY(!JointTrajectoryCodec::fromJson(QJsonDocument(root).toJson(), trajectory, error));

        // 模型错误。
        root = QJsonDocument::fromJson(makeTrajectoryJson()).object();
        root.insert(QStringLiteral("robot_model"), QString());
        QVERIFY(!JointTrajectoryCodec::fromJson(QJsonDocument(root).toJson(), trajectory, error));
    }

    void validatorRejectsOutOfLimits()
    {
        JointTrajectory trajectory;
        QString error;
        QVERIFY(JointTrajectoryCodec::fromJson(makeTrajectoryJson(false), trajectory, error));
        // 只给位置时插值速度为 20 deg/s；把速度限制压到 1 应被拒绝。
        MotionLimits limits = makeLimits();
        for (AxisLimit &axis : limits.axis)
            axis.maxVelocity = 1.0;
        const TrajectoryValidationResult result = TrajectoryValidator::validate(trajectory, limits);
        QVERIFY(!result.valid);

        // 缺少限制档案直接拒绝。
        MotionLimits empty;
        QVERIFY(!TrajectoryValidator::validate(trajectory, empty).valid);

        // 起点不匹配拒绝。
        JointVector current{};
        current[0] = 999.0;
        QVERIFY(!TrajectoryValidator::validate(trajectory, makeLimits(), TrajectoryConfig(), &current).valid);
    }

    void samplerIsContinuous()
    {
        JointTrajectory trajectory;
        QString error;
        QVERIFY(JointTrajectoryCodec::fromJson(makeTrajectoryJson(), trajectory, error));
        const TrajectorySampler sampler(trajectory);
        QVERIFY(sampler.isValid());
        QCOMPARE(sampler.segmentCount(), 2);
        const JointTrajectoryPoint start = sampler.sample(0.0);
        const JointTrajectoryPoint end = sampler.sample(1.0);
        QVERIFY(qAbs(start.position[0] - 0.0) < 1e-9);
        QVERIFY(qAbs(end.position[0] - 10.0) < 1e-9);
        // 段边界连续。
        const JointTrajectoryPoint mid = sampler.sample(0.5);
        QVERIFY(qAbs(mid.position[0] - trajectory.points[1].position[0]) < 1e-9);
    }

    void sessionLoopbackWithSimulator()
    {
        RsiConfig config;
        config.bindAddress = QStringLiteral("127.0.0.1");
        config.bindPort = 0;
        config.peerAddress = QStringLiteral("127.0.0.1");
        config.peerPort = 0;
        config.cycleMs = 4;
        config.feedbackTimeoutMs = 200;
        config.maxMessageBytes = 65536;

        RsiSession session;
        session.configure(config);
        QString error;
        QVERIFY2(session.bind(error), qPrintable(error));
        QVERIFY(session.localPort() != 0);

        RsiSimulator simulator;
        QString simulatorError;
        QVERIFY2(simulator.start(QStringLiteral("127.0.0.1"), session.localPort(), 4, simulatorError),
                 qPrintable(simulatorError));

        QObject::connect(&session, &RsiSession::cycleReceived, &session, [&session](quint64 ipoc) {
            session.sendResponse(JointVector{0, 0, 0, 0, 0, 0}, false, QStringLiteral("Run"));
            Q_UNUSED(ipoc);
        });
        QTRY_VERIFY_WITH_TIMEOUT(session.isSynchronized(), 2000);
        QTRY_VERIFY_WITH_TIMEOUT(simulator.responseCount() >= 2, 2000);
        QVERIFY(session.lastIpoc() > 0);

        // 模拟器停止后反馈超时应锁定故障。
        simulator.stop();
        QTRY_VERIFY_WITH_TIMEOUT(session.state() == RsiSession::State::Fault, 2000);
        QVERIFY(session.metrics().timeouts >= 1);
    }

    void sessionRejectsDuplicateIpoc()
    {
        RsiConfig config;
        config.bindAddress = QStringLiteral("127.0.0.1");
        config.bindPort = 0;
        config.peerAddress = QStringLiteral("127.0.0.1");
        config.peerPort = 0;
        config.feedbackTimeoutMs = 5000;

        RsiSession session;
        session.configure(config);
        QString error;
        QVERIFY2(session.bind(error), qPrintable(error));

        QUdpSocket sender;
        QVERIFY(sender.bind(QHostAddress(QHostAddress::LocalHost), 0));
        RsiProtocol protocol;
        const QByteArray frame = protocol.buildRequest(JointVector{}, 100);
        sender.writeDatagram(frame, QHostAddress::LocalHost, session.localPort());
        QTRY_VERIFY_WITH_TIMEOUT(session.isSynchronized(), 2000);
        // 重复同一 IPOC 应触发故障。
        sender.writeDatagram(frame, QHostAddress::LocalHost, session.localPort());
        QTRY_VERIFY_WITH_TIMEOUT(session.state() == RsiSession::State::Fault, 2000);
        QVERIFY(session.metrics().duplicate >= 1);
    }

    void configLoaderReadsLimits()
    {        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("device.yaml");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"(
rsi:
  enabled: true
  profile_name: "test-profile"
  protocol_version: "v1"
  bind_address: "127.0.0.1"
  bind_port: 56800
  peer_address: "127.0.0.1"
  peer_port: 56801
  cycle_ms: 4
  feedback_timeout_ms: 100
  permit_timeout_ms: 500
  stop_confirm_timeout_ms: 2000
  session_id: 1
  correction_mode: "relative"
  robot_model: "KR210-R2700-2"
  profile_hash: "hash"
  limits:
    axis:
      - {min: -185, max: 185, max_velocity: 100, max_acceleration: 300, max_jerk: 0}
      - {min: -185, max: 185, max_velocity: 100, max_acceleration: 300, max_jerk: 0}
      - {min: -185, max: 185, max_velocity: 100, max_acceleration: 300, max_jerk: 0}
      - {min: -185, max: 185, max_velocity: 100, max_acceleration: 300, max_jerk: 0}
      - {min: -185, max: 185, max_velocity: 100, max_acceleration: 300, max_jerk: 0}
      - {min: -185, max: 185, max_velocity: 100, max_acceleration: 300, max_jerk: 0}
)");
        file.close();

        RsiConfig config;
        MotionLimits limits;
        TrajectoryConfig trajectoryConfig;
        QString error;
        QVERIFY2(RsiConfigLoader::load(path, config, limits, trajectoryConfig, error), qPrintable(error));
        QVERIFY(config.enabled);
        QCOMPARE(config.profileName, QString("test-profile"));
        QCOMPARE(config.bindPort, quint16(56800));
        QVERIFY(limits.allValid());
        QCOMPARE(limits.axis[0].maxVelocity, 100.0);
    }

    void endToEndSimulatedTrajectory()
    {
        const QString executable = QDir(QCoreApplication::applicationDirPath())
                                       .filePath(QStringLiteral("sanding_rsi_runtime"));
        if (!QFile::exists(executable))
            QSKIP("未构建 sanding_rsi_runtime，跳过端到端测试");

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString configPath = dir.filePath("device.yaml");
        QFile config(configPath);
        QVERIFY(config.open(QIODevice::WriteOnly));
        config.write(R"(
rsi:
  enabled: true
  profile_name: "sim-profile"
  protocol_version: "v1"
  bind_address: "127.0.0.1"
  bind_port: 56123
  peer_address: "127.0.0.1"
  peer_port: 0
  cycle_ms: 4
  feedback_timeout_ms: 200
  permit_timeout_ms: 2000
  stop_confirm_timeout_ms: 2000
  session_id: 9
  correction_mode: "relative"
  robot_model: "KR210-R2700-2"
  profile_hash: "sim-hash"
  limits:
    axis:
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
)");
        config.close();

        RsiRuntimeClient client;
        const QString serverName = QStringLiteral("tst_rsi_e2e_%1").arg(QCoreApplication::applicationPid());
        QString error;
        QVERIFY2(client.startServer(serverName, executable,
                                    {QStringLiteral("--server"), serverName,
                                     QStringLiteral("--config"), configPath,
                                     QStringLiteral("--simulator")},
                                    error),
                 qPrintable(error));
        QTRY_VERIFY_WITH_TIMEOUT(client.isConnected(), 5000);

        QSignalSpy responses(&client, &RsiRuntimeClient::responseReceived);
        QSignalSpy events(&client, &RsiRuntimeClient::eventReceived);

        QFile trajectoryFile(dir.filePath("trajectory.json"));
        QVERIFY(trajectoryFile.open(QIODevice::WriteOnly));
        trajectoryFile.write(makeTrajectoryJson(true, true));
        trajectoryFile.close();
        JointTrajectory trajectory;
        QString parseError;
        QVERIFY(JointTrajectoryCodec::loadFile(trajectoryFile.fileName(), trajectory, parseError,
                                               1 << 20, TrajectoryConfig()));
        const QString trajectoryJson = QString::fromUtf8(JointTrajectoryCodec::toJson(trajectory));

        QVERIFY(client.sendCommand(QStringLiteral("load"),
                                   {{QStringLiteral("name"), QStringLiteral("demo")},
                                    {QStringLiteral("trajectory"), trajectoryJson}},
                                   error));
        QTRY_VERIFY_WITH_TIMEOUT(responses.count() >= 1, 3000);
        QCOMPARE(responses.last().at(1).toString(), QString("ok"));

        QVERIFY(client.sendCommand(QStringLiteral("prepare"), {}, error));
        QTRY_VERIFY_WITH_TIMEOUT(responses.count() >= 2, 3000);
        QCOMPARE(responses.last().at(1).toString(), QString("ok"));

        const QJsonObject permit{
            {QStringLiteral("source"), QStringLiteral("test")},
            {QStringLiteral("session_id"), 9.0},
            {QStringLiteral("expires_in_ms"), 2000.0},
            {QStringLiteral("profile_hash"), QStringLiteral("sim-hash")}};
        QVERIFY(client.sendCommand(QStringLiteral("start"),
                                   {{QStringLiteral("permit"), permit}}, error));
        QTRY_VERIFY_WITH_TIMEOUT(responses.count() >= 3, 3000);
        QCOMPARE(responses.last().at(1).toString(), QString("ok"));

        // 端到端：模拟机器人按周期反馈并最终确认停止，运行进程报告完成。
        bool completed = false;
        for (int i = 0; i < 600 && !completed; ++i)
        {
            QTest::qWait(10);
            for (int e = 0; e < events.count(); ++e)
            {
                if (events.at(e).at(0).toString() == QStringLiteral("completed"))
                    completed = true;
            }
        }
        QVERIFY(completed);

        client.stopServer();
        QVERIFY(!client.isConnected());
    }

    void runtimePermitRenewRevokeAndDisconnect()
    {
        const QString executable = QDir(QCoreApplication::applicationDirPath())
                                       .filePath(QStringLiteral("sanding_rsi_runtime"));
        if (!QFile::exists(executable))
            QSKIP("未构建 sanding_rsi_runtime，跳过端到端测试");

        auto writeConfig = [](const QString &path, int port) {
            QFile config(path);
            if (!config.open(QIODevice::WriteOnly)) return false;
            config.write(QStringLiteral(R"(
rsi:
  enabled: true
  profile_name: "sim-profile"
  protocol_version: "v1"
  bind_address: "127.0.0.1"
  bind_port: %1
  peer_address: "127.0.0.1"
  peer_port: 0
  cycle_ms: 4
  feedback_timeout_ms: 200
  permit_timeout_ms: 2000
  stop_confirm_timeout_ms: 2000
  session_id: 9
  correction_mode: "relative"
  robot_model: "KR210-R2700-2"
  profile_hash: "sim-hash"
  limits:
    axis:
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
)").arg(port).toUtf8());
            config.close();
            return true;
        };
        auto toJson = [](const QVariant &value) {
            if (value.userType() == qMetaTypeId<QJsonObject>()) return value.toJsonObject();
            return QJsonObject::fromVariantMap(value.toMap());
        };
        auto sendAndWait = [](RsiRuntimeClient &client, const QString &command,
                              const QJsonObject &args, QSignalSpy &responses,
                              QString &error) {
            const int before = responses.count();
            if (!client.sendCommand(command, args, error)) return QList<QVariant>();
            for (int i = 0; i < 300 && responses.count() <= before; ++i) QTest::qWait(10);
            if (responses.count() <= before) return QList<QVariant>();
            return responses.last();
        };
        auto startSequence = [&](RsiRuntimeClient &client, QSignalSpy &responses,
                                 const QString &trajectoryFile) {
            QString error;
            QFile trajectoryJson(trajectoryFile);
            if (!trajectoryJson.open(QIODevice::WriteOnly)) return false;
            trajectoryJson.write(makeTrajectoryJson(true, true));
            trajectoryJson.close();
            JointTrajectory trajectory;
            QString parseError;
            if (!JointTrajectoryCodec::loadFile(trajectoryFile, trajectory, parseError, 1 << 20,
                                                TrajectoryConfig()))
                return false;
            const QString json = QString::fromUtf8(JointTrajectoryCodec::toJson(trajectory));
            auto response = sendAndWait(client, QStringLiteral("load"),
                                        {{QStringLiteral("name"), QStringLiteral("demo")},
                                         {QStringLiteral("trajectory"), json}},
                                        responses, error);
            if (response.isEmpty() || response.at(1).toString() != QStringLiteral("ok")) return false;
            response = sendAndWait(client, QStringLiteral("prepare"), {}, responses, error);
            if (response.isEmpty() || response.at(1).toString() != QStringLiteral("ok")) return false;
            const QJsonObject permit{
                {QStringLiteral("source"), QStringLiteral("hmi")},
                {QStringLiteral("session_id"), 9.0},
                {QStringLiteral("expires_in_ms"), 2000.0},
                {QStringLiteral("profile_hash"), QStringLiteral("sim-hash")}};
            response = sendAndWait(client, QStringLiteral("start"),
                                   {{QStringLiteral("permit"), permit}}, responses, error);
            return !response.isEmpty() && response.at(1).toString() == QStringLiteral("ok");
        };
        auto hasStatusState = [&](QSignalSpy &events, const QString &state) {
            for (int i = 0; i < events.count(); ++i) {
                if (events.at(i).at(0).toString() != QStringLiteral("status")) continue;
                const QJsonObject data = toJson(events.at(i).at(1));
                if (data.value(QStringLiteral("state")).toString() == state) return true;
            }
            return false;
        };
        auto hasCompletedEvent = [&](QSignalSpy &events) {
            for (int i = 0; i < events.count(); ++i)
                if (events.at(i).at(0).toString() == QStringLiteral("completed")) return true;
            return false;
        };

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString configPath = dir.filePath(QStringLiteral("device.yaml"));
        QVERIFY(writeConfig(configPath, 56224));
        const QString trajectoryFile = dir.filePath(QStringLiteral("trajectory.json"));

        // 1) 许可续期绑定与跨进程撤销：撤销后请求停止并以停止确认进入停止态，不自动续跑。
        {
            RsiRuntimeClient client;
            const QString serverName = QStringLiteral("tst_rsi_revoke_%1").arg(QCoreApplication::applicationPid());
            QString error;
            QVERIFY2(client.startServer(serverName, executable,
                                        {QStringLiteral("--server"), serverName,
                                         QStringLiteral("--config"), configPath,
                                         QStringLiteral("--simulator")}, error),
                     qPrintable(error));
            QTRY_VERIFY_WITH_TIMEOUT(client.isConnected(), 5000);
            QSignalSpy responses(&client, &RsiRuntimeClient::responseReceived);
            QSignalSpy events(&client, &RsiRuntimeClient::eventReceived);
            QVERIFY2(startSequence(client, responses, trajectoryFile), qPrintable(error));

            auto response = sendAndWait(client, QStringLiteral("permit_renew"),
                                        {{QStringLiteral("source"), QStringLiteral("hmi")},
                                         {QStringLiteral("session_id"), 9.0},
                                         {QStringLiteral("profile_hash"), QStringLiteral("sim-hash")},
                                         {QStringLiteral("expires_in_ms"), 2000.0}},
                                        responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(1).toString(), QStringLiteral("ok"));
            response = sendAndWait(client, QStringLiteral("permit_renew"),
                                   {{QStringLiteral("source"), QStringLiteral("other")},
                                    {QStringLiteral("session_id"), 9.0},
                                    {QStringLiteral("profile_hash"), QStringLiteral("sim-hash")},
                                    {QStringLiteral("expires_in_ms"), 2000.0}},
                                   responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(1).toString(), QStringLiteral("error"));
            QCOMPARE(response.at(2).toString(), QStringLiteral("PERMIT_MISMATCH"));

            response = sendAndWait(client, QStringLiteral("revoke"),
                                   {{QStringLiteral("reason"), QStringLiteral("安全输入失效")}},
                                   responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(1).toString(), QStringLiteral("ok"));
            QVERIFY(hasStatusState(events, QStringLiteral("STOPPED")) || hasStatusState(events, QStringLiteral("PENDING_STOP")));
            QTRY_VERIFY_WITH_TIMEOUT(hasStatusState(events, QStringLiteral("STOPPED")), 3000);
            QVERIFY(!hasCompletedEvent(events));
            // 撤销后不能续期；复位后仍需重新准备与新许可，不自动续跑。
            response = sendAndWait(client, QStringLiteral("permit_renew"),
                                   {{QStringLiteral("source"), QStringLiteral("hmi")},
                                    {QStringLiteral("session_id"), 9.0},
                                    {QStringLiteral("profile_hash"), QStringLiteral("sim-hash")},
                                    {QStringLiteral("expires_in_ms"), 2000.0}},
                                   responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(1).toString(), QStringLiteral("error"));
            QCOMPARE(response.at(2).toString(), QStringLiteral("PERMIT_EXPIRED"));
            response = sendAndWait(client, QStringLiteral("reset"), {}, responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(1).toString(), QStringLiteral("ok"));
            QCOMPARE(toJson(response.at(3)).value(QStringLiteral("state")).toString(),
                     QStringLiteral("LOADED"));
            const QJsonObject permit{
                {QStringLiteral("source"), QStringLiteral("hmi")},
                {QStringLiteral("session_id"), 9.0},
                {QStringLiteral("expires_in_ms"), 2000.0},
                {QStringLiteral("profile_hash"), QStringLiteral("sim-hash")}};
            response = sendAndWait(client, QStringLiteral("start"),
                                   {{QStringLiteral("permit"), permit}}, responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(1).toString(), QStringLiteral("error"));
            QCOMPARE(response.at(2).toString(), QStringLiteral("NOT_PREPARED"));
            client.stopServer();
        }

        // 2) IPC 中断：运行中客户端断开后运行进程请求停止，不自动完成或续跑；重连仅见停止态。
        {
            const QString serverName = QStringLiteral("tst_rsi_ipc_%1").arg(QCoreApplication::applicationPid());
            QProcess process;
            process.start(executable, {QStringLiteral("--server"), serverName,
                                       QStringLiteral("--config"), configPath,
                                       QStringLiteral("--simulator")});
            QVERIFY(process.waitForStarted(3000));
            RsiRuntimeClient client;
            QString error;
            QVERIFY(client.connectToServer(serverName, error));
            QTRY_VERIFY_WITH_TIMEOUT(client.isConnected(), 5000);
            QSignalSpy responses(&client, &RsiRuntimeClient::responseReceived);
            QSignalSpy disconnected(&client, &RsiRuntimeClient::disconnected);
            QVERIFY2(startSequence(client, responses, trajectoryFile), qPrintable(error));
            client.disconnectFromServer();
            QTRY_VERIFY_WITH_TIMEOUT(disconnected.count() > 0, 3000);
            QTest::qWait(500); // 等待运行进程内部模拟器确认停止。
            QVERIFY(client.connectToServer(serverName, error));
            QTRY_VERIFY_WITH_TIMEOUT(client.isConnected(), 5000);
            auto response = sendAndWait(client, QStringLiteral("status"), {}, responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(1).toString(), QStringLiteral("ok"));
            const QJsonObject data = toJson(response.at(3));
            const QString state = data.value(QStringLiteral("state")).toString();
            QVERIFY2(state == QStringLiteral("STOPPED") || state == QStringLiteral("PENDING_STOP"),
                     qPrintable(state));
            QVERIFY(state != QStringLiteral("RUNNING"));
            QVERIFY(state != QStringLiteral("COMPLETED"));
            client.disconnectFromServer();
            process.terminate();
            if (!process.waitForFinished(3000)) process.kill();
            process.waitForFinished(1000);
        }
    }

    void runtimeStopConfirmTimeoutAndManualConfirm()
    {
        const QString executable = QDir(QCoreApplication::applicationDirPath())
                                       .filePath(QStringLiteral("sanding_rsi_runtime"));
        if (!QFile::exists(executable))
            QSKIP("未构建 sanding_rsi_runtime，跳过端到端测试");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto writeConfig = [](const QString &path, int port) {
            QFile config(path);
            if (!config.open(QIODevice::WriteOnly)) return false;
            config.write(QStringLiteral(R"(
rsi:
  enabled: true
  profile_name: "sim-profile"
  protocol_version: "v1"
  bind_address: "127.0.0.1"
  bind_port: %1
  peer_address: "127.0.0.1"
  peer_port: 0
  cycle_ms: 4
  feedback_timeout_ms: 200
  permit_timeout_ms: 4000
  stop_confirm_timeout_ms: 300
  session_id: 9
  correction_mode: "relative"
  robot_model: "KR210-R2700-2"
  profile_hash: "sim-hash"
  limits:
    axis:
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
      - {min: -1000, max: 1000, max_velocity: 1000, max_acceleration: 5000, max_jerk: 0}
)").arg(port).toUtf8());
            config.close();
            return true;
        };
        auto toJson = [](const QVariant &value) {
            if (value.userType() == qMetaTypeId<QJsonObject>()) return value.toJsonObject();
            return QJsonObject::fromVariantMap(value.toMap());
        };
        auto sendAndWait = [](RsiRuntimeClient &client, const QString &command,
                              const QJsonObject &args, QSignalSpy &responses,
                              QString &error) {
            const int before = responses.count();
            if (!client.sendCommand(command, args, error)) return QList<QVariant>();
            for (int i = 0; i < 300 && responses.count() <= before; ++i) QTest::qWait(10);
            if (responses.count() <= before) return QList<QVariant>();
            return responses.last();
        };
        auto hasStatusState = [&](QSignalSpy &events, const QString &state) {
            for (int i = 0; i < events.count(); ++i) {
                if (events.at(i).at(0).toString() != QStringLiteral("status")) continue;
                if (toJson(events.at(i).at(1)).value(QStringLiteral("state")).toString() == state)
                    return true;
            }
            return false;
        };
        auto hasFaultCode = [&](QSignalSpy &events, const QString &code) {
            for (int i = 0; i < events.count(); ++i) {
                if (events.at(i).at(0).toString() != QStringLiteral("fault")) continue;
                if (toJson(events.at(i).at(1)).value(QStringLiteral("code")).toString() == code)
                    return true;
            }
            return false;
        };
        auto hasCompletedEvent = [&](QSignalSpy &events) {
            for (int i = 0; i < events.count(); ++i)
                if (events.at(i).at(0).toString() == QStringLiteral("completed")) return true;
            return false;
        };
        const QString trajectoryFile = dir.filePath(QStringLiteral("trajectory.json"));
        {
            QFile file(trajectoryFile);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(makeTrajectoryJson(true, true));
        }
        auto startSequence = [&](RsiRuntimeClient &client, QSignalSpy &responses) {
            QString error;
            QFile file(trajectoryFile);
            if (!file.open(QIODevice::ReadOnly)) return false;
            const QByteArray json = file.readAll();
            file.close();
            auto response = sendAndWait(client, QStringLiteral("load"),
                                        {{QStringLiteral("name"), QStringLiteral("demo")},
                                         {QStringLiteral("trajectory"), QString::fromUtf8(json)}},
                                        responses, error);
            if (response.isEmpty() || response.at(1).toString() != QStringLiteral("ok")) return false;
            response = sendAndWait(client, QStringLiteral("prepare"), {}, responses, error);
            if (response.isEmpty() || response.at(1).toString() != QStringLiteral("ok")) return false;
            const QJsonObject permit{
                {QStringLiteral("source"), QStringLiteral("hmi")},
                {QStringLiteral("session_id"), 9.0},
                {QStringLiteral("expires_in_ms"), 4000.0},
                {QStringLiteral("profile_hash"), QStringLiteral("sim-hash")}};
            response = sendAndWait(client, QStringLiteral("start"),
                                   {{QStringLiteral("permit"), permit}}, responses, error);
            return !response.isEmpty() && response.at(1).toString() == QStringLiteral("ok");
        };

        // 1) 最后目标发送后缺少机器人停止确认：保持 PendingStop，超时锁定 STOP_UNCONFIRMED，不报告完成。
        {
            const QString configPath = dir.filePath(QStringLiteral("device1.yaml"));
            QVERIFY(writeConfig(configPath, 56241));
            RsiRuntimeClient client;
            const QString serverName = QStringLiteral("tst_rsi_stop_%1").arg(QCoreApplication::applicationPid());
            QString error;
            QVERIFY2(client.startServer(serverName, executable,
                                        {QStringLiteral("--server"), serverName,
                                         QStringLiteral("--config"), configPath,
                                         QStringLiteral("--simulator")}, error),
                     qPrintable(error));
            QTRY_VERIFY_WITH_TIMEOUT(client.isConnected(), 5000);
            QSignalSpy responses(&client, &RsiRuntimeClient::responseReceived);
            QSignalSpy events(&client, &RsiRuntimeClient::eventReceived);
            // 关闭自动停止确认，模拟机器人未确认停止。
            auto response = sendAndWait(client, QStringLiteral("sim_set_auto_stop_confirm"),
                                        {{QStringLiteral("enabled"), false}}, responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(1).toString(), QStringLiteral("ok"));
            QVERIFY2(startSequence(client, responses), qPrintable(error));
            for (int i = 0; i < 300 && !hasStatusState(events, QStringLiteral("PENDING_STOP")); ++i)
                QTest::qWait(20);
            QVERIFY(hasStatusState(events, QStringLiteral("PENDING_STOP")));
            QVERIFY(!hasCompletedEvent(events)); // 到达最后目标不等于完成，必须等待停止确认。
            for (int i = 0; i < 200 && !hasFaultCode(events, QStringLiteral("STOP_UNCONFIRMED")); ++i)
                QTest::qWait(20);
            QVERIFY(hasFaultCode(events, QStringLiteral("STOP_UNCONFIRMED")));
            QVERIFY(!hasCompletedEvent(events));
            response = sendAndWait(client, QStringLiteral("permit_renew"),
                                   {{QStringLiteral("source"), QStringLiteral("hmi")},
                                    {QStringLiteral("session_id"), 9.0},
                                    {QStringLiteral("profile_hash"), QStringLiteral("sim-hash")},
                                    {QStringLiteral("expires_in_ms"), 2000.0}},
                                   responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(1).toString(), QStringLiteral("error"));
            QCOMPARE(response.at(2).toString(), QStringLiteral("PERMIT_EXPIRED"));
            response = sendAndWait(client, QStringLiteral("reset"), {}, responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(1).toString(), QStringLiteral("ok"));
            QCOMPARE(toJson(response.at(3)).value(QStringLiteral("state")).toString(),
                     QStringLiteral("LOADED"));
            const QJsonObject permit{
                {QStringLiteral("source"), QStringLiteral("hmi")},
                {QStringLiteral("session_id"), 9.0},
                {QStringLiteral("expires_in_ms"), 4000.0},
                {QStringLiteral("profile_hash"), QStringLiteral("sim-hash")}};
            response = sendAndWait(client, QStringLiteral("start"),
                                   {{QStringLiteral("permit"), permit}}, responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(2).toString(), QStringLiteral("NOT_PREPARED"));
            client.stopServer();
        }

        // 2) 手动停止确认：只有机器人确认停止后才报告完成。
        {
            const QString configPath = dir.filePath(QStringLiteral("device2.yaml"));
            QVERIFY(writeConfig(configPath, 56242));
            RsiRuntimeClient client;
            const QString serverName = QStringLiteral("tst_rsi_confirm_%1").arg(QCoreApplication::applicationPid());
            QString error;
            QVERIFY2(client.startServer(serverName, executable,
                                        {QStringLiteral("--server"), serverName,
                                         QStringLiteral("--config"), configPath,
                                         QStringLiteral("--simulator")}, error),
                     qPrintable(error));
            QTRY_VERIFY_WITH_TIMEOUT(client.isConnected(), 5000);
            QSignalSpy responses(&client, &RsiRuntimeClient::responseReceived);
            QSignalSpy events(&client, &RsiRuntimeClient::eventReceived);
            auto response = sendAndWait(client, QStringLiteral("sim_set_auto_stop_confirm"),
                                        {{QStringLiteral("enabled"), false}}, responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(1).toString(), QStringLiteral("ok"));
            QVERIFY2(startSequence(client, responses), qPrintable(error));
            for (int i = 0; i < 300 && !hasStatusState(events, QStringLiteral("PENDING_STOP")); ++i)
                QTest::qWait(20);
            QVERIFY(hasStatusState(events, QStringLiteral("PENDING_STOP")));
            QTest::qWait(60);
            QVERIFY(!hasCompletedEvent(events));
            response = sendAndWait(client, QStringLiteral("sim_confirm_stop"), {}, responses, error);
            QVERIFY(!response.isEmpty());
            QCOMPARE(response.at(1).toString(), QStringLiteral("ok"));
            for (int i = 0; i < 200 && !hasCompletedEvent(events); ++i) QTest::qWait(20);
            QVERIFY(hasCompletedEvent(events));
            client.stopServer();
        }
    }
};

QTEST_MAIN(RsiCoreTest)
#include "tst_rsi.moc"
