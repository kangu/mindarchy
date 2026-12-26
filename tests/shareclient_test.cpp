#include <QtTest>
#include <QtNetwork>
#include <QSignalSpy>
#include <QScopeGuard>
#include "../src/collaboration/shareclient.h"

class StubHttpServer : public QObject {
    Q_OBJECT
public:
    explicit StubHttpServer(QObject *parent = nullptr) : QObject(parent) {
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *socket = m_server.nextPendingConnection();
            m_buffers.insert(socket, QByteArray());
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                m_buffers[socket] += socket->readAll();
                if (!m_buffers.value(socket).contains("\r\n\r\n")) return;
                const QString request = QString::fromUtf8(m_buffers.take(socket));
                m_requests.append(request);
                const QString path = request.section('\n', 0, 0).section(' ', 1, 1);
                const bool isPost = request.startsWith("POST");
                int status = 200;
                QByteArray body;
                if (path.endsWith("/v1/auth/session")) {
                    if (m_loginStatus != 200) status = m_loginStatus;
                    else if (m_validLogin) body = "{\"accountId\":\"ada\"}";
                    else status = 401;
                } else if (path.endsWith("/v1/me")) {
                    body = "{\"accountId\":\"ada\"}";
                } else if (path == "/v1/maps" && !isPost) {
                    body = R"([{"ID":"a1b2c3","Owner":"ada"}])";
                } else if (path == "/v1/maps" && isPost) {
                    body = "{\"id\":\"m-123\",\"role\":\"owner\"}";
                } else if (path.contains("/invites") && path.contains("/accept")) {
                    body = "{\"id\":\"m-123\",\"role\":\"editor\"}";
                } else if (path.contains("/invites")) {
                    body = "{\"token\":\"tok-9\"}";
                } else if (path.contains("/v1/maps/")) {
                    body = "{\"ID\":\"m-123\",\"Owner\":\"ada\",\"Snapshot\":\"aGVsbG8=\"}";
                }
                if (m_invalidResponse) body = "<html>Sign in to Wi-Fi</html>";
                const QByteArray statusText = status == 200 ? "200 OK" : (status == 503 ? "503 Service Unavailable" : "401 Unauthorized");
                const QByteArray setCookie = (path.endsWith("/v1/auth/session") && status == 200)
                    ? QByteArray("Set-Cookie: AuthSession=tok-ada; Path=/; HttpOnly\r\n") : QByteArray();
                socket->write("HTTP/1.1 " + statusText + "\r\nContent-Type: application/json\r\n" + setCookie
                              + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
            connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
        });
    }
    void start() { m_server.listen(QHostAddress::LocalHost); }
    int port() const { return m_server.serverPort(); }
    int m_loginStatus = 200;
    bool m_validLogin = false;
    bool m_invalidResponse = false;
    QStringList m_requests;
private:
    QTcpServer m_server;
    QHash<QTcpSocket *, QByteArray> m_buffers;
};

class MemoryCredentialStore : public ShareCredentialStore {
public:
    QHash<QString, QByteArray> entries;
    QByteArray read(const QString &server, QString *) override { return entries.value(server); }
    bool write(const QString &server, const QByteArray &value, QString *) override { entries[server] = value; return true; }
    bool remove(const QString &server, QString *) override { entries.remove(server); return true; }
};

class ShareClientTest : public QObject {
    Q_OBJECT
private slots:
    void deviceVaultSurvivesProcessRestart() {
        if (!qEnvironmentVariableIsSet("MINDARCHY_TEST_DEVICE_VAULT")) QSKIP("Opt-in device vault test; normal checks never access the OS keychain");
        auto vault = systemShareCredentialStore();
        const QByteArray fixture = R"({"username":"mindarchy-test","password":"synthetic-test-only"})";
        const QString inherited = qEnvironmentVariable("MINDARCHY_TEST_VAULT_CHILD_SERVER");
        QString error;
        if (!inherited.isEmpty()) {
            QCOMPARE(vault->read(inherited, &error), fixture);
            QVERIFY2(error.isEmpty(), qPrintable(error));
            return;
        }
        const QString server = "https://vault-test-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".invalid/";
        QVERIFY2(vault->write(server, fixture, &error), qPrintable(error));
        auto cleanup = qScopeGuard([&] { QString ignored; vault->remove(server, &ignored); });
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("MINDARCHY_TEST_VAULT_CHILD_SERVER", server);
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), {"deviceVaultSurvivesProcessRestart"});
        QVERIFY(child.waitForStarted());
        QTRY_COMPARE_WITH_TIMEOUT(child.state(), QProcess::NotRunning, 15000);
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QVERIFY2(child.exitCode() == 0, child.readAllStandardOutput().constData());
        QVERIFY2(vault->remove(server, &error), qPrintable(error));
        QVERIFY(vault->read(server, &error).isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }
    void rememberedLoginSurvivesClientRestart() {
        StubHttpServer server;
        server.start();
        server.m_validLogin = true;
        const QString url = QString("http://127.0.0.1:%1").arg(server.port());
        auto vault = std::make_shared<MemoryCredentialStore>();
        {
            ShareClient first;
            first.enableRememberedLogin(vault);
            first.setBaseUrl(url);
            first.login("ada", "secret");
            QTRY_VERIFY(first.signedIn());
        }
        ShareClient restarted;
        restarted.enableRememberedLogin(vault);
        restarted.setBaseUrl(url);
        QVERIFY(restarted.restoreLogin());
        QTRY_VERIFY(restarted.signedIn());
        restarted.account();
        QTRY_VERIFY(server.m_requests.last().startsWith("GET /v1/me"));
        QTRY_VERIFY(restarted.signedIn());
        QVERIFY(server.m_requests.last().contains("AuthSession="));
    }
    void signingOutForgetsLoginAcrossTabsAndRestarts() {
        StubHttpServer server;
        server.start(); server.m_validLogin = true;
        auto vault = std::make_shared<MemoryCredentialStore>();
        const QString url = QString("http://127.0.0.1:%1").arg(server.port());
        ShareClient first, second;
        for (auto *client : {&first, &second}) { client->enableRememberedLogin(vault); client->setBaseUrl(url); }
        first.login("ada", "secret");
        QTRY_VERIFY(first.signedIn());
        QTRY_VERIFY(second.signedIn());
        first.signOut();
        QVERIFY(!first.signedIn()); QVERIFY(!second.signedIn());
        QVERIFY(vault->entries.isEmpty());
        ShareClient restarted;
        restarted.enableRememberedLogin(vault); restarted.setBaseUrl(url);
        QVERIFY(!restarted.restoreLogin());
    }
    void savedLoginIsScopedToServerAndRejectsInvalidCredentials() {
        StubHttpServer server;
        server.start(); server.m_validLogin = true;
        auto vault = std::make_shared<MemoryCredentialStore>();
        const QString url = QString("http://127.0.0.1:%1").arg(server.port());
        ShareClient client;
        client.enableRememberedLogin(vault); client.setBaseUrl(url); client.login("ada", "secret");
        QTRY_VERIFY(client.signedIn());
        client.setBaseUrl("http://different.example");
        QVERIFY(!client.signedIn()); QVERIFY(!client.restoreLogin());
        client.setBaseUrl(url);
        server.m_validLogin = false;
        QVERIFY(client.restoreLogin());
        QTRY_VERIFY(!client.reconnecting());
        QVERIFY(!client.signedIn()); QVERIFY(vault->entries.isEmpty());
    }
    void temporaryServerFailureKeepsRememberedLogin() {
        StubHttpServer server;
        server.start(); server.m_validLogin = true;
        auto vault = std::make_shared<MemoryCredentialStore>();
        const QString url = QString("http://127.0.0.1:%1").arg(server.port());
        ShareClient client;
        client.enableRememberedLogin(vault); client.setBaseUrl(url); client.login("ada", "secret");
        QTRY_VERIFY(client.signedIn());
        server.m_loginStatus = 503;
        QVERIFY(client.restoreLogin());
        QTRY_VERIFY(!client.reconnecting());
        QVERIFY(!vault->entries.isEmpty());
        QVERIFY(client.rememberedLogin());
        server.m_loginStatus = 200;
        QSignalSpy renewed(&client, &ShareClient::sessionRenewed);
        QVERIFY(client.restoreLogin());
        QTRY_COMPARE(renewed.count(), 1);
        client.signOut();
    }
    void loginStoresCookieAndAccount() {
        StubHttpServer server;
        server.start();
        server.m_validLogin = true;
        ShareClient client;
        client.setBaseUrl(QString("http://127.0.0.1:%1").arg(server.port()));
        QSignalSpy signedSpy(&client, &ShareClient::signedInChanged);
        client.login("ada", "secret");
        QTRY_COMPARE(client.signedIn(), true);
        QCOMPARE(signedSpy.count(), 1);
        client.account();
        QTRY_COMPARE(client.accountName(), QString("ada"));
        QTRY_VERIFY(std::any_of(server.m_requests.cbegin(), server.m_requests.cend(),
                                [](const QString &r) { return r.startsWith("GET /v1/me"); }));
        const QString meRequest = *std::find_if(server.m_requests.cbegin(), server.m_requests.cend(),
                                                [](const QString &r) { return r.startsWith("GET /v1/me"); });
        QVERIFY(meRequest.contains("Cookie:"));
        QVERIFY(meRequest.contains("AuthSession="));
        QVERIFY(server.m_requests.first().contains("POST /v1/auth/session"));
    }
    void signOutClearsLocalSession() {
        StubHttpServer server;
        server.start();
        server.m_validLogin = true;
        ShareClient client;
        const QUrl url(QString("http://127.0.0.1:%1").arg(server.port()));
        client.setBaseUrl(url.toString());
        client.login("ada", "secret");
        QTRY_VERIFY(client.signedIn());
        QVERIFY(!client.cookieJar()->cookiesForUrl(url).isEmpty());
        client.maps();
        QTRY_VERIFY(!client.mapSummaries().isEmpty());
        client.signOut();
        QVERIFY(!client.signedIn());
        QVERIFY(client.accountName().isEmpty());
        QVERIFY(client.mapSummaries().isEmpty());
        QVERIFY(client.cookieJar()->cookiesForUrl(url).isEmpty());
        client.login("ada", "secret");
        client.signOut();
        QTest::qWait(100);
        QVERIFY(!client.signedIn());
    }
    void loginRejectsBadCredentials() {
        StubHttpServer server;
        server.start();
        ShareClient client;
        client.setBaseUrl(QString("http://127.0.0.1:%1").arg(server.port()));
        QSignalSpy failedSpy(&client, &ShareClient::loginFailed);
        QSignalSpy signedSpy(&client, &ShareClient::signedInChanged);
        client.login("ada", "wrong");
        QTRY_COMPARE(failedSpy.count(), 1);
        QCOMPARE(failedSpy.at(0).at(0).toString(), QString("401"));
        QCOMPARE(client.signedIn(), false);
        QCOMPARE(signedSpy.count(), 0);
    }
    void cancelledLoginCannotCompleteOrSaveCredentials() {
        StubHttpServer server;
        server.m_validLogin = true;
        server.start();
        ShareClient client;
        auto vault = std::make_shared<MemoryCredentialStore>();
        client.enableRememberedLogin(vault);
        client.setBaseUrl(QString("http://127.0.0.1:%1").arg(server.port()));
        QSignalSpy failure(&client, &ShareClient::loginFailed);
        client.login("ada", "secret");
        QVERIFY(client.reconnecting());
        client.cancelLogin();
        QVERIFY(!client.reconnecting());
        QVERIFY(!client.signedIn());
        QVERIFY(vault->entries.isEmpty());
        QVERIFY(failure.isEmpty());
        client.login("ada", "second");
        QTRY_VERIFY(client.signedIn());
        QCOMPARE(vault->entries.size(), 1);
        QCOMPARE(QJsonDocument::fromJson(vault->entries.constBegin().value()).object()["password"].toString(), "second");
    }

    void unexpectedServerPageNeverLooksLikeSuccessOrAnEmptyLibrary() {
        StubHttpServer server;
        server.m_validLogin = true;
        server.start();
        ShareClient client;
        client.setBaseUrl(QString("http://127.0.0.1:%1").arg(server.port()));
        QSignalSpy login(&client, &ShareClient::loginFailed);
        QSignalSpy errors(&client, &ShareClient::error);
        QSignalSpy ready(&client, &ShareClient::mapsReady);
        QSignalSpy maps(&client, &ShareClient::mapsFailed);
        QSignalSpy members(&client, &ShareClient::membersFailed);
        QSignalSpy state(&client, &ShareClient::mapStateFailed);
        QSignalSpy created(&client, &ShareClient::mapCreated);
        client.maps();
        QTRY_COMPARE(ready.size(), 1);
        const auto previous = client.mapSummaries();
        QVERIFY(!previous.isEmpty());
        server.m_invalidResponse = true;
        client.login("ada", "secret");
        QTRY_COMPARE(login.size(), 1);
        QVERIFY(!client.signedIn());
        client.maps();
        client.members("a1b2c3");
        client.fetchMapState("a1b2c3");
        QTRY_COMPARE(maps.size(), 1);
        QTRY_COMPARE(members.size(), 1);
        QTRY_COMPARE(state.size(), 1);
        QCOMPARE(ready.size(), 1);
        QCOMPARE(client.mapSummaries(), previous);
        QVERIFY(errors.isEmpty());
        client.createMap("{}", "Planning");
        client.account();
        QTRY_COMPARE(errors.size(), 2);
        QVERIFY(created.isEmpty());
        QVERIFY(!client.signedIn());
    }

    void listAndCreateMaps() {
        StubHttpServer server;
        server.start();
        ShareClient client;
        client.setBaseUrl(QString("http://127.0.0.1:%1").arg(server.port()));
        QSignalSpy readySpy(&client, &ShareClient::mapsReady);
        client.maps();
        QTRY_COMPARE(readySpy.count(), 1);
        QCOMPARE(client.mapState("a1b2c3"), QString());
        const QVariantList summaries = client.mapSummaries();
        QCOMPARE(summaries.size(), 1);
        QCOMPARE(summaries.first().toMap().value("id").toString(), QString("a1b2c3"));
        QVERIFY(!summaries.first().toMap().value("name").toString().isEmpty());
        QSignalSpy createdSpy(&client, &ShareClient::mapCreated);
        client.createMap(QByteArray("{\"nodes\":[]}"), QStringLiteral("Demo map"));
        QTRY_COMPARE(createdSpy.count(), 1);
        QCOMPARE(createdSpy.at(0).at(0).toString(), QString("m-123"));
        QVERIFY(server.m_requests.last().startsWith("POST /v1/maps"));
        QVERIFY(server.m_requests.last().contains("Demo map"));
    }
    void inviteAndAccept() {
        StubHttpServer server;
        server.start();
        ShareClient client;
        client.setBaseUrl(QString("http://127.0.0.1:%1").arg(server.port()));
        QSignalSpy codeSpy(&client, &ShareClient::invitationReady);
        QSignalSpy sentSpy(&client, &ShareClient::inviteSent);
        client.invite("m-123", "bo", "editor");
        QTRY_COMPARE(sentSpy.count(), 1);
        QCOMPARE(codeSpy.count(), 1);
        QCOMPARE(codeSpy.first().first().toString(), QString("tok-9"));
        QVERIFY(!codeSpy.first().at(1).toBool()); // Older servers only offer a code.
        QSignalSpy acceptedSpy(&client, &ShareClient::inviteAccepted);
        client.acceptInvite("tok-9");
        QTRY_COMPARE(acceptedSpy.count(), 1);
        QCOMPARE(acceptedSpy.at(0).at(0).toString(), QString("m-123"));
        QCOMPARE(acceptedSpy.at(0).at(1).toString(), QString("editor"));
    }
    void bareHostBaseURLDefaultsToHttpOnLoopback() {
        StubHttpServer server;
        server.start();
        server.m_validLogin = true;
        ShareClient client;
        client.setBaseUrl(QString("localhost:%1").arg(server.port()));
        QCOMPARE(client.baseUrl(), QString("http://localhost:%1/").arg(server.port()));
        QSignalSpy signedSpy(&client, &ShareClient::signedInChanged);
        client.login("ada", "secret");
        QTRY_COMPARE(client.signedIn(), true);
        QVERIFY(server.m_requests.first().startsWith("POST /v1/auth/session"));
    }

    void setBaseUrlNormalizesSchemes() {
        ShareClient client;
        client.setBaseUrl("share.mindarchy.xyz");
        QCOMPARE(client.baseUrl(), QString("https://share.mindarchy.xyz/"));
        client.setBaseUrl("192.168.1.10:8080");
        QCOMPARE(client.baseUrl(), QString("http://192.168.1.10:8080/"));
        client.setBaseUrl("http://localhost:8080");
        QCOMPARE(client.baseUrl(), QString("http://localhost:8080/"));
    }
    void fetchMapState() {
        StubHttpServer server;
        server.start();
        ShareClient client;
        client.setBaseUrl(QString("http://127.0.0.1:%1").arg(server.port()));
        QSignalSpy stateSpy(&client, &ShareClient::mapStateReady);
        client.fetchMapState("m-123");
        QTRY_COMPARE(stateSpy.count(), 1);
        QCOMPARE(stateSpy.at(0).at(0).toString(), QString("m-123"));
        QCOMPARE(stateSpy.at(0).at(1).toByteArray(), QByteArray("hello"));
        QCOMPARE(stateSpy.at(0).at(2).toULongLong(), quint64(0));
        QCOMPARE(client.mapState("m-123"), QString("hello"));
    }
};

QTEST_MAIN(ShareClientTest)
#include "shareclient_test.moc"
