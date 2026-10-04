#include "engine.h"
#include "handoff/handoffserver.h"

#include <QHostAddress>
#include <QTcpSocket>
#include <QElapsedTimer>
#include <QtTest>

using namespace mindarchy;

class HandoffServerTest final : public QObject {
    Q_OBJECT
private slots:
    void rejectsUnauthenticatedAndBrowserRequests();
    void bindsSessionToTheEngineThatStartedIt();
    void rejectsMalformedAndOversizedBodiesWithoutMutation();
    void allowsAnExplicitDestinationForQueuedStarts();
    void rateLimitsAcceptedEvents();
};

static QByteArray startJson()
{
    return R"({"protocol":"mindarchy.handoff.v1","sessionId":"s1","eventId":"e1","sequence":1,"type":"session.started","timestamp":"2026-09-23T10:00:00Z","task":{"title":"Test session"}})";
}

static QByteArray request(HandoffServer &server, const QByteArray &method, const QByteArray &path,
                          const QByteArray &body, const QByteArray &token, const QByteArray &extra = {},
                          qint64 declaredLength = -1)
{
    QTcpSocket socket;
    const QUrl endpoint(server.endpoint());
    socket.connectToHost(QHostAddress::LocalHost, endpoint.port());
    QElapsedTimer timer;
    timer.start();
    while (socket.state() != QAbstractSocket::ConnectedState && timer.elapsed() < 1500) QTest::qWait(1);
    if (socket.state() != QAbstractSocket::ConnectedState) return {};
    QByteArray data = method + " " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(endpoint.port())
        + "\r\nContent-Type: application/json\r\nContent-Length: "
        + QByteArray::number(declaredLength >= 0 ? declaredLength : body.size()) + "\r\n";
    if (!token.isEmpty()) data += "Authorization: Bearer " + token + "\r\n";
    data += extra + "Connection: close\r\n\r\n" + body;
    socket.write(data);
    socket.flush();
    QByteArray response;
    timer.restart();
    while (timer.elapsed() < 2000 && socket.state() != QAbstractSocket::UnconnectedState) {
        QTest::qWait(1);
        response += socket.readAll();
    }
    response += socket.readAll();
    return response;
}

static int status(const QByteArray &response)
{
    const QList<QByteArray> parts = response.left(response.indexOf("\r\n")).split(' ');
    return parts.size() > 1 ? parts[1].toInt() : 0;
}

void HandoffServerTest::rejectsUnauthenticatedAndBrowserRequests()
{
    Engine engine(nullptr, Engine::InitialContent::Blank);
    HandoffServer server(nullptr, [](QString *) { return QByteArray("test-token"); }, 0);
    server.setActiveEngineProvider([&] { return &engine; });
    QVERIFY(server.start());
    const int before = engine.nodeCount();
    QCOMPARE(status(request(server, "POST", "/v1/coding-sessions", startJson(), {})), 401);
    QCOMPARE(engine.nodeCount(), before);
    QCOMPARE(status(request(server, "POST", "/v1/coding-sessions", startJson(), "test-token", "Origin: https://attacker.invalid\r\n")), 400);
    QCOMPARE(engine.nodeCount(), before);
}

void HandoffServerTest::bindsSessionToTheEngineThatStartedIt()
{
    Engine first(nullptr, Engine::InitialContent::Blank), second(nullptr, Engine::InitialContent::Blank);
    Engine *active = &first;
    HandoffServer server(nullptr, [](QString *) { return QByteArray("test-token"); }, 0);
    server.setActiveEngineProvider([&] { return active; });
    QVERIFY(server.start());
    QCOMPARE(status(request(server, "POST", "/v1/coding-sessions", startJson(), "test-token")), 202);
    const int firstCount = first.nodeCount();
    active = &second;
    QCOMPARE(status(request(server, "POST", "/v1/coding-sessions", startJson(), "test-token")), 202);
    QCOMPARE(second.nodeCount(), 1);
    const QByteArray progress = R"({"protocol":"mindarchy.handoff.v1","sessionId":"s1","eventId":"e2","sequence":2,"type":"session.progress","timestamp":"2026-09-23T10:01:00Z","nodes":[{"key":"progress.one","parentKey":"section.progress","text":"Update"}]})";
    QCOMPARE(status(request(server, "POST", "/v1/coding-sessions/s1/events", progress, "test-token")), 202);
    QVERIFY(first.nodeCount() > firstCount);
    QCOMPARE(second.nodeCount(), 1);
}

void HandoffServerTest::rejectsMalformedAndOversizedBodiesWithoutMutation()
{
    Engine engine(nullptr, Engine::InitialContent::Blank);
    HandoffServer server(nullptr, [](QString *) { return QByteArray("test-token"); }, 0);
    server.setActiveEngineProvider([&] { return &engine; });
    QVERIFY(server.start());
    const int before = engine.nodeCount();
    QCOMPARE(status(request(server, "POST", "/v1/coding-sessions", "{bad", "test-token")), 400);
    QCOMPARE(status(request(server, "POST", "/v1/coding-sessions", "x", "test-token", {}, 256 * 1024 + 1)), 413);
    QCOMPARE(engine.nodeCount(), before);
}

void HandoffServerTest::allowsAnExplicitDestinationForQueuedStarts()
{
    Engine first(nullptr, Engine::InitialContent::Blank), selected(nullptr, Engine::InitialContent::Blank);
    HandoffServer server(nullptr, [](QString *) { return QByteArray("test-token"); }, 0);
    server.setActiveEngineProvider([&] { return &first; });
    server.setDocumentEngineResolver([&](const QString &id) { return id == QStringLiteral("doc-2") ? &selected : nullptr; });
    QVERIFY(server.start());
    QCOMPARE(status(request(server, "POST", "/v1/coding-sessions", startJson(), "test-token",
                            "X-Mindarchy-Document-ID: doc-2\r\n")), 202);
    QCOMPARE(first.nodeCount(), 1);
    QVERIFY(selected.nodeCount() > 1);
}

void HandoffServerTest::rateLimitsAcceptedEvents()
{
    Engine engine(nullptr, Engine::InitialContent::Blank);
    HandoffServer server(nullptr, [](QString *) { return QByteArray("test-token"); }, 0, 2);
    server.setActiveEngineProvider([&] { return &engine; });
    QVERIFY(server.start());
    QCOMPARE(status(request(server, "POST", "/v1/coding-sessions", startJson(), "test-token")), 202);
    const QByteArray progress2 = R"({"protocol":"mindarchy.handoff.v1","sessionId":"s1","eventId":"e2","sequence":2,"type":"session.progress","timestamp":"2026-09-23T10:01:00Z","nodes":[{"key":"p2","parentKey":"section.progress","text":"Two"}]})";
    QCOMPARE(status(request(server, "POST", "/v1/coding-sessions/s1/events", progress2, "test-token")), 202);
    const int count = engine.nodeCount();
    const QByteArray progress3 = R"({"protocol":"mindarchy.handoff.v1","sessionId":"s1","eventId":"e3","sequence":3,"type":"session.progress","timestamp":"2026-09-23T10:02:00Z","nodes":[{"key":"p3","parentKey":"section.progress","text":"Three"}]})";
    QCOMPARE(status(request(server, "POST", "/v1/coding-sessions/s1/events", progress3, "test-token")), 429);
    QCOMPARE(engine.nodeCount(), count);
}

QTEST_MAIN(HandoffServerTest)
#include "handoffserver_test.moc"
