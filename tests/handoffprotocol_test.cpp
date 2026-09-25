#include "handoff/handoffprotocol.h"

#include <QTest>

using namespace mindarchy;

class HandoffProtocolTest final : public QObject {
    Q_OBJECT
private slots:
    void parsesLifecycleEvents();
    void rejectsMalformedAndInvalidEvents();
    void rejectsDuplicateKeysUnknownParentsAndCycles();
    void rejectsOversizedEvent();
};

static QByteArray makeEvent(const QByteArray &type, qint64 sequence = 1)
{
    QByteArray result = QByteArray("{\"protocol\":\"mindarchy.handoff.v1\",\"sessionId\":\"s1\",\"eventId\":\"e")
        + QByteArray::number(sequence) + "\",\"sequence\":" + QByteArray::number(sequence)
        + ",\"type\":\"" + type + "\",\"timestamp\":\"2026-09-23T10:00:00Z\"}";
    if (type == "session.started")
        result.insert(result.size() - 1, ",\"task\":{\"title\":\"Task\"}");
    return result;
}

void HandoffProtocolTest::parsesLifecycleEvents()
{
    for (const auto &type : {QByteArray("session.started"), QByteArray("session.progress"),
                             QByteArray("session.completed"), QByteArray("session.cancelled")}) {
        HandoffEvent parsed;
        QString error;
        QVERIFY2(parseHandoffEvent(makeEvent(type), &parsed, &error), qPrintable(error));
        QCOMPARE(parsed.sessionId, QStringLiteral("s1"));
    }
}

void HandoffProtocolTest::rejectsMalformedAndInvalidEvents()
{
    HandoffEvent parsed;
    QString error;
    QVERIFY(!parseHandoffEvent("{", &parsed, &error));
    QVERIFY(!error.isEmpty());
    error.clear();
    QVERIFY(!parseHandoffEvent(R"({"protocol":"mindarchy.handoff.v1","sessionId":"s1","sequence":1,"type":"session.started"})", &parsed, &error));
    QVERIFY(error.contains("eventId"));
    error.clear();
    QVERIFY(!parseHandoffEvent(makeEvent("session.started", 0), &parsed, &error));
    QVERIFY(!error.isEmpty());
    error.clear();
    QVERIFY(!parseHandoffEvent(R"({"protocol":"mindarchy.handoff.v9","sessionId":"s1","eventId":"e1","sequence":1,"type":"session.started"})", &parsed, &error));
}

void HandoffProtocolTest::rejectsDuplicateKeysUnknownParentsAndCycles()
{
    HandoffEvent parsed;
    QString error;
    const QByteArray prefix = R"({"protocol":"mindarchy.handoff.v1","sessionId":"s1","eventId":"e2","sequence":2,"type":"session.progress","timestamp":"2026-09-23T10:00:00Z","nodes":)";
    QVERIFY(!parseHandoffEvent(prefix + R"([{"key":"x","parentKey":"section.progress","text":"a"},{"key":"x","parentKey":"section.progress","text":"b"}]})", &parsed, &error));
    error.clear();
    QVERIFY(!parseHandoffEvent(prefix + R"([{"key":"x","parentKey":"missing","text":"a"}]})", &parsed, &error));
    QVERIFY2(error.contains("parent"), qPrintable(error));
    error.clear();
    QVERIFY(!parseHandoffEvent(prefix + R"([{"key":"x","parentKey":"y","text":"a"},{"key":"y","parentKey":"x","text":"b"}]})", &parsed, &error));
}

void HandoffProtocolTest::rejectsOversizedEvent()
{
    QByteArray body = makeEvent("session.started");
    body.append(256 * 1024, ' ');
    HandoffEvent parsed;
    QString error;
    QVERIFY(!parseHandoffEvent(body, &parsed, &error));
    QVERIFY(!error.isEmpty());
}

QTEST_GUILESS_MAIN(HandoffProtocolTest)
#include "handoffprotocol_test.moc"
