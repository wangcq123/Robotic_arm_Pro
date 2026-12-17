/**
 * @file tst_eki.cpp
 * @brief EKI 协议、帧、会话与 loopback 模拟器离线回归。
 */
#include <QtTest>
#include <QSignalSpy>
#include <QTcpSocket>

#include "sanding_ui/eki_protocol.h"
#include "sanding_ui/eki_session.h"
#include "sanding_ui/eki_simulator.h"

using namespace sanding_ui;

namespace
{
EkiConfig testConfig(quint16 port, quint64 sessionId = 42)
{
    EkiConfig config;
    config.enabled = false;
    config.host = QStringLiteral("127.0.0.1");
    config.port = port;
    config.protocolVersion = QStringLiteral("1");
    config.connectTimeoutMs = 1000;
    config.feedbackTimeoutMs = 200;
    config.commandTimeoutMs = 1000;
    config.maxMessageBytes = 65536;
    config.sessionId = sessionId;
    config.profileName = QStringLiteral("test");
    config.profileHash = QStringLiteral("hash");
    return config;
}

bool hasOperationState(const QSignalSpy &spy, const QString &state,
                       const QString &id = QString())
{
    for (int i = 0; i < spy.count(); ++i)
    {
        if (spy.at(i).at(1).toString() == state
            && (id.isEmpty() || spy.at(i).at(0).toString() == id))
            return true;
    }
    return false;
}

bool hasError(const QSignalSpy &spy, const QString &code)
{
    for (int i = 0; i < spy.count(); ++i)
    {
        if (spy.at(i).at(0).toString() == code)
            return true;
    }
    return false;
}

EkiCommand stepCommand(const QString &id = QStringLiteral("op-1"))
{
    EkiCommand command;
    command.sessionId = 42;
    command.id = id;
    command.op = QStringLiteral("STEP");
    command.deadlineMs = 1000;
    command.params.insert(QStringLiteral("joint"), QStringLiteral("A1"));
    command.params.insert(QStringLiteral("delta_deg"), QStringLiteral("1.0"));
    command.params.insert(QStringLiteral("max_velocity_deg_s"), QStringLiteral("5.0"));
    return command;
}
} // namespace

class EkiTest : public QObject
{
    Q_OBJECT

private slots:
    void framerHandlesSplitAndCoalesced()
    {
        EkiFramer framer(1024);
        const QByteArray first("<First/>");
        const QByteArray second("<Second/>");
        const QByteArray stream = EkiFramer::frame(first) + EkiFramer::frame(second);

        framer.append(stream.left(3));
        QByteArray payload;
        QString error;
        QVERIFY(!framer.next(payload, error));
        QVERIFY(error.isEmpty());

        framer.append(stream.mid(3));
        QVERIFY(framer.next(payload, error));
        QVERIFY(error.isEmpty());
        QCOMPARE(payload, first);
        QVERIFY(framer.next(payload, error));
        QCOMPARE(payload, second);
        QVERIFY(!framer.next(payload, error));
        QVERIFY(error.isEmpty());

        EkiFramer invalid(8);
        QByteArray header(4, '\0');
        header[0] = static_cast<char>(0);
        header[1] = static_cast<char>(0);
        header[2] = static_cast<char>(0x10);
        header[3] = static_cast<char>(0x00);
        invalid.append(header);
        QVERIFY(!invalid.next(payload, error));
        QVERIFY(!error.isEmpty());
    }

    void protocolRejectsMalformedState()
    {
        EkiConfig config;
        config.maxMessageBytes = 4096;
        EkiProtocol protocol(config);
        EkiFeedback valid;
        valid.version = QStringLiteral("1");
        valid.sessionId = 7;
        valid.seq = 1;
        valid.hasJoints = true;
        valid.joints = {0, 0, 90, 0, 90, 0};
        valid.flange = EkiFlange{1, 2, 3, 4, 5, 6, true};
        EkiFeedback parsed;
        QVERIFY(protocol.parseState(protocol.buildState(valid), parsed).valid);
        QCOMPARE(parsed.sessionId, quint64(7));
        QVERIFY(parsed.flange.valid);

        QString error;
        EkiParseResult result;
        result = protocol.parseState("<Other version=\"1\" session=\"1\" seq=\"1\"/>", parsed);
        QVERIFY(!result.valid);
        result = protocol.parseState("<EkiState version=\"1\" seq=\"1\"><Joints A1=\"0\" A2=\"0\" A3=\"0\" A4=\"0\" A5=\"0\" A6=\"0\"/></EkiState>", parsed);
        QVERIFY(!result.valid);
        result = protocol.parseState("<!DOCTYPE x [<!ENTITY e \"x\">]><EkiState version=\"1\" session=\"1\" seq=\"1\"><Joints A1=\"0\" A2=\"0\" A3=\"0\" A4=\"0\" A5=\"0\" A6=\"0\"/></EkiState>", parsed);
        QVERIFY(!result.valid);
        result = protocol.parseState("<EkiState version=\"1\" session=\"1\" seq=\"1\"><Joints A1=\"nan\" A2=\"0\" A3=\"0\" A4=\"0\" A5=\"0\" A6=\"0\"/></EkiState>", parsed);
        QVERIFY(!result.valid);
        result = protocol.parseState("<EkiState version=\"1\" session=\"1\" seq=\"1\"><Joints A1=\"0\" A2=\"0\" A3=\"0\" A4=\"0\" A5=\"0\" A6=\"0\"/><Joints A1=\"0\" A2=\"0\" A3=\"0\" A4=\"0\" A5=\"0\" A6=\"0\"/></EkiState>", parsed);
        QVERIFY(!result.valid);
        result = protocol.parseState("<EkiState version=\"1\" session=\"1\" seq=\"1\"><Operation id=\"op-1\" state=\"DONE\"/></EkiState>", parsed);
        QVERIFY(!result.valid);
        result = protocol.parseState(QByteArray(5000, 'x'), parsed);
        QVERIFY(!result.valid);
        Q_UNUSED(error);
    }

    void protocolValidatesCommands()
    {
        EkiConfig config;
        EkiProtocol protocol(config);
        const EkiCommand command = stepCommand();
        EkiCommand parsed;
        QVERIFY(protocol.parseCommand(protocol.buildCommand(command), parsed).valid);
        QCOMPARE(parsed.op, QString("STEP"));
        QCOMPARE(parsed.params.value("joint"), QString("A1"));

        EkiCommand invalid = command;
        invalid.id = "../evil";
        QVERIFY(!protocol.parseCommand(protocol.buildCommand(invalid), parsed).valid);
        invalid = command;
        invalid.op = QStringLiteral("RUN_KRL");
        QVERIFY(!protocol.parseCommand(protocol.buildCommand(invalid), parsed).valid);
        invalid = stepCommand();
        invalid.params.remove(QStringLiteral("delta_deg"));
        QVERIFY(!protocol.parseCommand(protocol.buildCommand(invalid), parsed).valid);
        invalid = stepCommand();
        invalid.params.insert(QStringLiteral("delta_deg"), QStringLiteral("100"));
        QVERIFY(!protocol.parseCommand(protocol.buildCommand(invalid), parsed).valid);
        invalid = stepCommand();
        invalid.params.insert(QStringLiteral("max_velocity_deg_s"), QStringLiteral("nan"));
        QVERIFY(!protocol.parseCommand(protocol.buildCommand(invalid), parsed).valid);
        invalid = command;
        invalid.deadlineMs = 0;
        QVERIFY(!protocol.parseCommand(protocol.buildCommand(invalid), parsed).valid);

        EkiCommand tool;
        tool.sessionId = 42;
        tool.id = QStringLiteral("tool-1");
        tool.op = QStringLiteral("SET_TOOL");
        tool.params = {{"x", "10"}, {"y", "20"}, {"z", "30"}, {"a", "0"}, {"b", "0"},
                       {"c", "0"}, {"mass", "2.5"}, {"cog_x", "1"}, {"cog_y", "2"},
                       {"cog_z", "3"}};
        QVERIFY(protocol.parseCommand(protocol.buildCommand(tool), parsed).valid);
    }

    void protocolToolReadbackValidation()
    {
        EkiConfig config;
        config.protocolVersion = QStringLiteral("1");
        EkiProtocol protocol(config);
        EkiFeedback feedback;
        feedback.version = QStringLiteral("1");
        feedback.sessionId = 42;
        feedback.seq = 3;
        feedback.tool.valid = true;
        feedback.tool.x = 10.5;
        feedback.tool.y = 20.25;
        feedback.tool.z = 30.0;
        feedback.tool.a = -5.0;
        feedback.tool.b = 0.0;
        feedback.tool.c = 90.0;
        feedback.tool.mass = 2.5;
        feedback.tool.cogX = 1.0;
        feedback.tool.cogY = -2.0;
        feedback.tool.cogZ = 3.5;
        feedback.tool.version = QStringLiteral("tool-rev-1");
        const QByteArray payload = protocol.buildState(feedback);
        EkiFeedback parsed;
        const EkiParseResult result = protocol.parseState(payload, parsed);
        QVERIFY2(result.valid, qPrintable(result.message));
        QVERIFY(parsed.tool.valid);
        QVERIFY(qAbs(parsed.tool.x - 10.5) < 1e-6);
        QVERIFY(qAbs(parsed.tool.y - 20.25) < 1e-6);
        QVERIFY(qAbs(parsed.tool.c - 90.0) < 1e-6);
        QVERIFY(qAbs(parsed.tool.mass - 2.5) < 1e-6);
        QVERIFY(qAbs(parsed.tool.cogZ - 3.5) < 1e-6);
        QCOMPARE(parsed.tool.version, QStringLiteral("tool-rev-1"));

        // 缺字段、重复节点与越界值均拒绝，不把不完整读回当作有效工具状态。
        const QByteArray missing =
            R"(<EkiState version="1" session="42" seq="4"><Tool X="1" Y="2"/></EkiState>)";
        QVERIFY(!protocol.parseState(missing, parsed).valid);
        const QByteArray duplicate = R"(<EkiState version="1" session="42" seq="5">)"
            R"(<Tool X="1" Y="2" Z="3" A="0" B="0" C="0" Mass="1" CogX="0" CogY="0" CogZ="0"/>)"
            R"(<Tool X="1" Y="2" Z="3" A="0" B="0" C="0" Mass="1" CogX="0" CogY="0" CogZ="0"/>)"
            R"(</EkiState>)";
        QVERIFY(!protocol.parseState(duplicate, parsed).valid);
        const QByteArray outOfRange = R"(<EkiState version="1" session="42" seq="6">)"
            R"(<Tool X="1" Y="2" Z="3" A="0" B="0" C="0" Mass="2000" CogX="0" CogY="0" CogZ="0"/>)"
            R"(</EkiState>)";
        const EkiParseResult rangeResult = protocol.parseState(outOfRange, parsed);
        QVERIFY(!rangeResult.valid);
        QCOMPARE(rangeResult.code, QStringLiteral("EKI_TOOL_RANGE"));
    }

    void sessionSynchronizesWithSimulator()
    {
        EkiSimulator simulator;
        QString error;
        QVERIFY(simulator.listen(0, error));
        simulator.setSessionId(77);
        simulator.setFeedbackIntervalMs(10);

        EkiSession session;
        session.configure(testConfig(simulator.port(), 77));
        QSignalSpy feedbackSpy(&session, &EkiSession::feedbackReceived);
        QSignalSpy syncSpy(&session, &EkiSession::synchronizedChanged);
        QVERIFY(session.start(error));
        QTRY_VERIFY_WITH_TIMEOUT(session.isSynchronized(), 3000);
        QVERIFY(!feedbackSpy.isEmpty());
        const EkiFeedback feedback = qvariant_cast<EkiFeedback>(feedbackSpy.last().at(0));
        QCOMPARE(feedback.sessionId, quint64(77));
        QVERIFY(feedback.hasJoints);
        QVERIFY(feedback.flange.valid);
        QVERIFY(feedback.capabilities.value(QStringLiteral("step")));
        QCOMPARE(session.sessionId(), quint64(77));
        QVERIFY(!syncSpy.isEmpty());
        QCOMPARE(syncSpy.last().at(0).toBool(), true);
    }

    void operationAcceptanceIsNotCompletion()
    {
        EkiSimulator simulator;
        QString error;
        QVERIFY(simulator.listen(0, error));
        simulator.setSessionId(42);
        simulator.setFeedbackIntervalMs(10);
        simulator.setCompleteAfterTicks(50);

        EkiSession session;
        session.configure(testConfig(simulator.port(), 42));
        QVERIFY(session.start(error));
        QTRY_VERIFY_WITH_TIMEOUT(session.isSynchronized(), 3000);

        QSignalSpy operations(&session, &EkiSession::operationUpdated);
        QVERIFY(session.sendCommand(stepCommand(), error));
        QTRY_VERIFY_WITH_TIMEOUT(hasOperationState(operations, QStringLiteral("ACCEPTED")), 2000);
        QVERIFY(!hasOperationState(operations, QStringLiteral("COMPLETED")));
        QTRY_VERIFY_WITH_TIMEOUT(hasOperationState(operations, QStringLiteral("COMPLETED")), 3000);
        QCOMPARE(simulator.commandCount(QStringLiteral("op-1")), 1);
        QCOMPARE(simulator.totalCommandCount(), 1);
    }

    void duplicateAndLateAcknowledgementIgnored()
    {
        EkiSimulator simulator;
        QString error;
        QVERIFY(simulator.listen(0, error));
        simulator.setSessionId(42);
        simulator.setFeedbackIntervalMs(10);
        simulator.setCompleteAfterTicks(1);

        EkiSession session;
        session.configure(testConfig(simulator.port(), 42));
        QVERIFY(session.start(error));
        QTRY_VERIFY_WITH_TIMEOUT(session.isSynchronized(), 3000);

        QSignalSpy operations(&session, &EkiSession::operationUpdated);
        QSignalSpy rejected(&session, &EkiSession::commandRejected);
        QSignalSpy errors(&session, &EkiSession::errorRaised);
        QVERIFY(session.sendCommand(stepCommand(), error));
        QTRY_VERIFY_WITH_TIMEOUT(hasOperationState(operations, QStringLiteral("COMPLETED")), 3000);
        QCOMPARE(simulator.commandCount(QStringLiteral("op-1")), 1);

        // 同一 ID 重放由会话拒绝，模拟器不再执行。
        QVERIFY(session.sendCommand(stepCommand(), error));
        QTRY_VERIFY_WITH_TIMEOUT(!rejected.isEmpty(), 2000);
        QCOMPARE(rejected.last().at(1).toString(), QString("EKI_DUPLICATE"));
        QCOMPARE(simulator.commandCount(QStringLiteral("op-1")), 1);

        // 迟到确认不改变当前操作，也不触发完成。
        simulator.sendOperationState(QStringLiteral("op-1"), QStringLiteral("ACCEPTED"));
        QTRY_VERIFY_WITH_TIMEOUT(!errors.isEmpty(), 2000);
        QCOMPARE(errors.last().at(0).toString(), QString("EKI_UNKNOWN_OPERATION"));
    }

    void stopRequestHasPriorityAndNeedsConfirmation()
    {
        EkiSimulator simulator;
        QString error;
        QVERIFY(simulator.listen(0, error));
        simulator.setSessionId(42);
        simulator.setFeedbackIntervalMs(10);
        simulator.setCompleteAfterTicks(50);

        EkiSession session;
        session.configure(testConfig(simulator.port(), 42));
        QVERIFY(session.start(error));
        QTRY_VERIFY_WITH_TIMEOUT(session.isSynchronized(), 3000);

        QSignalSpy operations(&session, &EkiSession::operationUpdated);
        QVERIFY(session.sendCommand(stepCommand(QStringLiteral("move-1")), error));
        QTRY_VERIFY_WITH_TIMEOUT(
            hasOperationState(operations, QStringLiteral("RUNNING"), QStringLiteral("move-1")), 2000);

        EkiCommand stop;
        stop.id = QStringLiteral("stop-1");
        stop.op = QStringLiteral("STOP");
        stop.deadlineMs = 1000;
        QVERIFY(session.sendCommand(stop, error));
        QTRY_VERIFY_WITH_TIMEOUT(
            hasOperationState(operations, QStringLiteral("STOPPED"), QStringLiteral("stop-1")), 3000);
        QVERIFY(hasOperationState(operations, QStringLiteral("UNKNOWN"), QStringLiteral("move-1")));
        QVERIFY(!hasOperationState(operations, QStringLiteral("COMPLETED"), QStringLiteral("stop-1")));
        QCOMPARE(simulator.commandCount(QStringLiteral("stop-1")), 1);
    }

    void feedbackTimeoutMarksStale()
    {
        EkiSimulator simulator;
        QString error;
        QVERIFY(simulator.listen(0, error));
        simulator.setSessionId(42);
        simulator.setFeedbackIntervalMs(10);

        EkiSession session;
        EkiConfig config = testConfig(simulator.port(), 42);
        config.feedbackTimeoutMs = 100;
        session.configure(config);
        QSignalSpy states(&session, &EkiSession::stateChanged);
        QVERIFY(session.start(error));
        QTRY_VERIFY_WITH_TIMEOUT(session.isSynchronized(), 3000);

        simulator.pauseFeedback(true);
        QTRY_VERIFY_WITH_TIMEOUT(session.stateName() == QStringLiteral("STALE"), 3000);
        QVERIFY(states.last().at(0).toString() == QStringLiteral("STALE"));

        simulator.pauseFeedback(false);
        QTRY_VERIFY_WITH_TIMEOUT(session.isSynchronized(), 3000);
    }

    void commandTimeoutDoesNotResend()
    {
        EkiSimulator simulator;
        QString error;
        QVERIFY(simulator.listen(0, error));
        simulator.setSessionId(42);
        simulator.setFeedbackIntervalMs(20);
        simulator.setCompleteAfterTicks(1000);

        EkiSession session;
        EkiConfig config = testConfig(simulator.port(), 42);
        config.commandTimeoutMs = 150;
        session.configure(config);
        QVERIFY(session.start(error));
        QTRY_VERIFY_WITH_TIMEOUT(session.isSynchronized(), 3000);

        QSignalSpy errors(&session, &EkiSession::errorRaised);
        EkiCommand command = stepCommand(QStringLiteral("timeout-1"));
        command.deadlineMs = 120;
        QVERIFY(session.sendCommand(command, error));
        QTRY_VERIFY_WITH_TIMEOUT(session.stateName() == QStringLiteral("FAULT"), 3000);
        QVERIFY(hasError(errors, QStringLiteral("EKI_COMMAND_TIMEOUT")));
        QCOMPARE(simulator.commandCount(QStringLiteral("timeout-1")), 1);
        QCOMPARE(simulator.totalCommandCount(), 1);
    }

    void wrongSessionAndMalformedFeedbackIgnored()
    {
        EkiSimulator simulator;
        QString error;
        QVERIFY(simulator.listen(0, error));
        simulator.setSessionId(42);
        simulator.setFeedbackIntervalMs(20);

        EkiSession session;
        session.configure(testConfig(simulator.port(), 42));
        QVERIFY(session.start(error));
        QTRY_VERIFY_WITH_TIMEOUT(session.isSynchronized(), 3000);

        QSignalSpy errors(&session, &EkiSession::errorRaised);
        EkiFeedback wrong;
        wrong.version = QStringLiteral("1");
        wrong.sessionId = 999;
        wrong.seq = 1;
        wrong.hasJoints = true;
        wrong.joints = {0, 0, 0, 0, 0, 0};
        EkiConfig config;
        EkiProtocol protocol(config);
        simulator.sendRaw(EkiFramer::frame(protocol.buildState(wrong)));
        QTRY_VERIFY_WITH_TIMEOUT(!errors.isEmpty(), 2000);
        QCOMPARE(errors.last().at(0).toString(), QString("EKI_SESSION"));
        QVERIFY(session.isSynchronized());

        simulator.sendRaw(EkiFramer::frame("<!DOCTYPE x [<!ENTITY e \"x\">]><EkiState version=\"1\" session=\"42\" seq=\"999\"><Joints A1=\"0\" A2=\"0\" A3=\"0\" A4=\"0\" A5=\"0\" A6=\"0\"/></EkiState>"));
        QTRY_VERIFY_WITH_TIMEOUT(errors.count() >= 2, 2000);
        QCOMPARE(errors.last().at(0).toString(), QString("EKI_XML_FORBIDDEN"));
        QVERIFY(session.isSynchronized());
    }

    void invalidConfigurationRejected()
    {
        EkiSession session;
        EkiConfig config;
        config.host.clear();
        config.port = 0;
        session.configure(config);
        QString error;
        QVERIFY(!session.start(error));
        QVERIFY(!error.isEmpty());

        config.host = QStringLiteral("127.0.0.1");
        config.port = 12345;
        config.maxMessageBytes = 100;
        session.configure(config);
        QVERIFY(!session.start(error));
        QVERIFY(!error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(EkiTest)
#include "tst_eki.moc"
