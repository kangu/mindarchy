#include "handoffserver.h"

#include "engine.h"
#include "collaboration/credentialstore.h"
#include "handoffprotocol.h"

#include <QHostAddress>
#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSettings>
#include <QTcpSocket>

namespace mindarchy {
namespace {
constexpr quint16 Port = 47731;
constexpr qsizetype MaxHeaderBytes = 16 * 1024;
constexpr qsizetype MaxBodyBytes = 256 * 1024;
const QString CredentialKey = QStringLiteral("mindarchy-coding-agent-local-v1");
const QString EnabledKey = QStringLiteral("codingAgentHandoff/enabled");

QByteArray jsonBytes(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

int statusForError(const QString &error)
{
    if (error.contains(QStringLiteral("Unknown coding session"))) return 404;
    if (error.contains(QStringLiteral("already complete")) || error.contains(QStringLiteral("Stale"))
        || error.contains(QStringLiteral("already exists"))) return 409;
    if (error.contains(QStringLiteral("destination"))) return 410;
    return 400;
}

QByteArray newCredential()
{
    QByteArray random(32, Qt::Uninitialized);
    auto *rng = QRandomGenerator::system();
    for (qsizetype i = 0; i < random.size(); i += 4) {
        const quint32 value = rng->generate();
        const qsizetype count = qMin<qsizetype>(4, random.size() - i);
        memcpy(random.data() + i, &value, size_t(count));
    }
    return random.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}
}

QByteArray codingAgentCredential(QString *error)
{
    QString localError;
    auto store = systemShareCredentialStore();
    QByteArray token = store->read(CredentialKey, &localError);
    if (error) *error = localError;
    return token;
}

bool writeCodingAgentCredential(const QByteArray &credential, QString *error)
{
    QString localError;
    const bool result = systemShareCredentialStore()->write(CredentialKey, credential, &localError);
    if (error) *error = localError;
    return result;
}

bool removeCodingAgentCredential(QString *error)
{
    QString localError;
    const bool result = systemShareCredentialStore()->remove(CredentialKey, &localError);
    if (error) *error = localError;
    return result;
}

HandoffServer::HandoffServer(QObject *parent, CredentialReader credentialReader, quint16 port, int writeLimitPerMinute)
    : QObject(parent), m_credentialReader(std::move(credentialReader)), m_port(port),
      m_writeLimitPerMinute(qMax(1, writeLimitPerMinute))
{
    QSettings settings(QStringLiteral("Mindarchy"), QStringLiteral("Mindarchy"));
    m_enabled = settings.value(EnabledKey, false).toBool();
}

bool HandoffServer::enable()
{
    QString credentialError;
    if (codingAgentCredential(&credentialError).isEmpty()) {
        const QByteArray credential = newCredential();
        if (!writeCodingAgentCredential(credential, &credentialError)) {
            m_error = credentialError.isEmpty() ? QStringLiteral("Could not store the local handoff credential.") : credentialError;
            emit changed();
            return false;
        }
    } else if (!credentialError.isEmpty()) {
        m_error = credentialError;
        emit changed();
        return false;
    }
    if (!start(&m_error)) {
        emit changed();
        return false;
    }
    m_enabled = true;
    QSettings settings(QStringLiteral("Mindarchy"), QStringLiteral("Mindarchy"));
    settings.setValue(EnabledKey, true);
    m_error.clear();
    emit changed();
    return true;
}

void HandoffServer::disable()
{
    stop();
    m_enabled = false;
    QSettings settings(QStringLiteral("Mindarchy"), QStringLiteral("Mindarchy"));
    settings.setValue(EnabledKey, false);
    emit changed();
}

bool HandoffServer::rotateCredential()
{
    QString error;
    if (!writeCodingAgentCredential(newCredential(), &error)) {
        m_error = error.isEmpty() ? QStringLiteral("Could not rotate the local handoff credential.") : error;
        emit changed();
        return false;
    }
    m_error.clear();
    emit changed();
    return true;
}

QString HandoffServer::stateText() const
{
    return m_enabled ? QStringLiteral("Listening on this device only") : QStringLiteral("Off");
}

bool HandoffServer::start(QString *error)
{
    if (m_ipv4.isListening() && m_ipv6.isListening()) return true;
    if (!m_ipv4.listen(QHostAddress::LocalHost, m_port)) {
        m_error = QStringLiteral("Could not listen on 127.0.0.1:%1 (%2). The port may already be in use.").arg(m_port).arg(m_ipv4.errorString());
        m_enabled = false;
        if (error) *error = m_error;
        emit changed();
        return false;
    }
    if (m_port == 0) m_port = m_ipv4.serverPort();
    if (!m_ipv6.listen(QHostAddress::LocalHostIPv6, m_port)) {
        m_ipv4.close();
        m_error = QStringLiteral("Could not listen on the IPv6 loopback address (%1).").arg(m_ipv6.errorString());
        m_enabled = false;
        if (error) *error = m_error;
        emit changed();
        return false;
    }
    acceptConnections(&m_ipv4);
    acceptConnections(&m_ipv6);
    m_enabled = true;
    m_error.clear();
    emit changed();
    return true;
}

void HandoffServer::stop()
{
    m_ipv4.close();
    m_ipv6.close();
    m_sessions.clear();
}

void HandoffServer::acceptConnections(QTcpServer *server)
{
    connect(server, &QTcpServer::newConnection, this, [this, server] {
        while (server->hasPendingConnections()) {
            QTcpSocket *socket = server->nextPendingConnection();
            socket->setProperty("handoffRequest", QByteArray());
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readRequest(socket); });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        }
    });
}

bool HandoffServer::authenticated(const QByteArray &headers) const
{
    QByteArray authorization;
    for (const QByteArray &line : headers.split('\n')) {
        const QByteArray normalized = line.trimmed();
        const qsizetype colon = normalized.indexOf(':');
        if (colon > 0 && normalized.left(colon).trimmed().toLower() == "authorization")
            authorization = normalized.mid(colon + 1).trimmed();
    }
    if (!authorization.startsWith("Bearer ")) return false;
    QString error;
    const QByteArray token = m_credentialReader ? m_credentialReader(&error) : codingAgentCredential(&error);
    if (token.isEmpty() || !error.isEmpty()) return false;
    const QByteArray supplied = authorization.mid(7);
    if (supplied.size() != token.size()) return false;
    uchar difference = 0;
    for (qsizetype i = 0; i < token.size(); ++i)
        difference |= uchar(supplied[i]) ^ uchar(token[i]);
    return difference == 0;
}

void HandoffServer::readRequest(QTcpSocket *socket)
{
    QByteArray buffer = socket->property("handoffRequest").toByteArray();
    buffer += socket->readAll();
    const qsizetype divider = buffer.indexOf("\r\n\r\n");
    if (divider < 0) {
        if (buffer.size() > MaxHeaderBytes) respond(socket, 431, jsonBytes({{"error", "Request headers are too large."}}));
        else socket->setProperty("handoffRequest", buffer);
        return;
    }
    if (divider > MaxHeaderBytes) {
        respond(socket, 431, jsonBytes({{"error", "Request headers are too large."}}));
        return;
    }
    const QByteArray headerBytes = buffer.left(divider);
    const QList<QByteArray> lines = headerBytes.split('\n');
    const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
    if (request.size() != 3 || request[2] != "HTTP/1.1") {
        respond(socket, 400, jsonBytes({{"error", "Malformed HTTP request."}}));
        return;
    }
    QByteArray contentLengthHeader;
    QByteArray host;
    QByteArray explicitDocumentId;
    bool originPresent = false;
    bool transferEncoding = false;
    bool contentLengthSeen = false;
    bool hostSeen = false;
    for (int i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines[i].trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon < 1) { respond(socket, 400, jsonBytes({{"error", "Malformed HTTP header."}})); return; }
        const QByteArray key = line.left(colon).trimmed().toLower();
        const QByteArray value = line.mid(colon + 1).trimmed();
        if (key == "content-length") {
            if (contentLengthSeen) { respond(socket, 400, jsonBytes({{"error", "Duplicate Content-Length."}})); return; }
            contentLengthSeen = true;
            contentLengthHeader = value;
        } else if (key == "host") {
            if (hostSeen) { respond(socket, 400, jsonBytes({{"error", "Duplicate Host header."}})); return; }
            hostSeen = true;
            host = value.toLower();
        }
        else if (key == "x-mindarchy-document-id") explicitDocumentId = value;
        else if (key == "origin") originPresent = true;
        else if (key == "transfer-encoding") transferEncoding = true;
    }
    if (transferEncoding || originPresent) {
        respond(socket, 400, jsonBytes({{"error", "Browser-origin and transfer-encoded requests are not accepted."}}));
        return;
    }
    const QByteArray expectedHost = QByteArray::number(m_port);
    if (!host.isEmpty() && host != "127.0.0.1:" + expectedHost && host != "[::1]:" + expectedHost && host != "localhost:" + expectedHost) {
        respond(socket, 400, jsonBytes({{"error", "Invalid Host header."}}));
        return;
    }
    bool lengthOk = true;
    const qlonglong bodyLength = contentLengthHeader.isEmpty() ? 0 : contentLengthHeader.toLongLong(&lengthOk);
    if (!lengthOk || bodyLength < 0) { respond(socket, 400, jsonBytes({{"error", "Invalid Content-Length."}})); return; }
    if (bodyLength > MaxBodyBytes) { respond(socket, 413, jsonBytes({{"error", "Request body is too large."}})); return; }
    const qsizetype bodyStart = divider + 4;
    if (buffer.size() - bodyStart < bodyLength) {
        if (buffer.size() > MaxHeaderBytes + MaxBodyBytes) respond(socket, 413, jsonBytes({{"error", "Request body is too large."}}));
        else socket->setProperty("handoffRequest", buffer);
        return;
    }
    const QByteArray body = buffer.mid(bodyStart, bodyLength);
    bool hasJsonContentType = false;
    for (const QByteArray &line : lines) {
        const QByteArray normalized = line.trimmed().toLower();
        if (normalized.startsWith("content-type:") && normalized.mid(sizeof("content-type:") - 1).trimmed().startsWith("application/json"))
            hasJsonContentType = true;
    }
    const QByteArray method = request[0];
    const QByteArray path = request[1];
    if (method == "GET" && path == "/v1/status") {
        respond(socket, 200, jsonBytes({{"protocol", "mindarchy.handoff.v1"}, {"enabled", m_enabled}}));
        return;
    }
    if (!authenticated(headerBytes)) {
        respond(socket, 401, jsonBytes({{"error", "Bearer authentication is required."}}));
        return;
    }
    if (method == "POST" && !hasJsonContentType) {
        respond(socket, 400, jsonBytes({{"error", "Content-Type must be application/json."}}));
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    while (!m_recentWrites.isEmpty() && m_recentWrites.first() < now - 60'000)
        m_recentWrites.removeFirst();
    if (method == "POST" && m_recentWrites.size() >= m_writeLimitPerMinute) {
        respond(socket, 429, jsonBytes({{"error", "Local handoff event rate limit exceeded."}}));
        return;
    }
    if (method == "GET" && path == "/v1/documents") {
        respond(socket, 200, jsonBytes({{"documents", m_documents ? m_documents() : QJsonArray()}}));
        return;
    }
    mindarchy::HandoffEvent event;
    QString error;
    if (!parseHandoffEvent(QByteArrayView(body.constData(), body.size()), &event, &error)) {
        respond(socket, 400, jsonBytes({{"error", error}}));
        return;
    }
    Engine *engine = nullptr;
    if (method == "POST" && path == "/v1/coding-sessions" && event.type == HandoffEventType::Started) {
        if (m_sessions.contains(event.sessionId)) {
            engine = m_sessions.value(event.sessionId).data();
            if (!engine) { respond(socket, 410, jsonBytes({{"error", "The destination map for this session is closed."}})); return; }
        } else if (m_sessionEngine && (engine = m_sessionEngine(event.sessionId))) {
            m_sessions.insert(event.sessionId, engine);
        } else if (m_sessionKnown && m_sessionKnown(event.sessionId)) {
            respond(socket, 410, jsonBytes({{"error", "The original destination map for this session is not open."}}));
            return;
        } else if (!explicitDocumentId.isEmpty()) {
            engine = m_documentEngine ? m_documentEngine(QString::fromUtf8(explicitDocumentId)) : nullptr;
            if (!engine) { respond(socket, 404, jsonBytes({{"error", "The selected destination map is not open."}})); return; }
        } else {
            engine = m_activeEngine ? m_activeEngine() : nullptr;
        }
        if (!engine) { respond(socket, 503, jsonBytes({{"error", "No active map is open to receive this session."}})); return; }
    } else if (method == "POST" && path.startsWith("/v1/coding-sessions/") && path.endsWith("/events")) {
        const QString sessionId = QString::fromUtf8(path.mid(sizeof("/v1/coding-sessions/") - 1,
            path.size() - (sizeof("/v1/coding-sessions/") - 1) - sizeof("/events") + 1));
        if (sessionId != event.sessionId || event.type == HandoffEventType::Started) {
            respond(socket, 400, jsonBytes({{"error", "Session ID does not match the event."}}));
            return;
        }
        if (m_sessions.contains(event.sessionId)) {
            engine = m_sessions.value(event.sessionId).data();
        } else {
            engine = m_sessionEngine ? m_sessionEngine(event.sessionId) : nullptr;
            if (engine) m_sessions.insert(event.sessionId, engine);
        }
        if (!engine) { respond(socket, 410, jsonBytes({{"error", "The destination map for this session is closed."}})); return; }
    } else {
        respond(socket, 404, jsonBytes({{"error", "Unknown handoff endpoint."}}));
        return;
    }
    if (!engine->applyHandoffEvent(event, &error)) {
        respond(socket, statusForError(error), jsonBytes({{"error", error}}));
        return;
    }
    if (method == "POST") m_recentWrites.append(now);
    if (event.type == HandoffEventType::Started) {
        m_sessions.insert(event.sessionId, engine);
        if (m_sessionAccepted) m_sessionAccepted(event.sessionId, engine);
    }
    const int rootId = engine->handoffSessionRoot(event.sessionId);
    int newest = rootId;
    for (const auto &node : event.nodes) newest = engine->handoffNodeId(event.sessionId, node.key);
    const QString title = event.taskTitle.isEmpty() ? engine->nodes().value(rootId).text : event.taskTitle;
    emit updateAccepted(engine, rootId, newest, title);
    respond(socket, 202, jsonBytes(handoffAcknowledgement(event.sessionId, event.sequence, QStringLiteral("accepted"))));
}

void HandoffServer::respond(QTcpSocket *socket, int status, const QByteArray &body)
{
    static const QHash<int, QByteArray> reasons{{200, "OK"}, {202, "Accepted"}, {400, "Bad Request"},
        {401, "Unauthorized"}, {404, "Not Found"}, {409, "Conflict"}, {410, "Gone"},
        {413, "Content Too Large"}, {429, "Too Many Requests"}, {431, "Request Header Fields Too Large"}, {503, "Service Unavailable"}};
    QByteArray response = "HTTP/1.1 " + QByteArray::number(status) + " " + reasons.value(status, "Error")
        + "\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: "
        + QByteArray::number(body.size()) + "\r\n\r\n" + body;
    socket->write(response);
    socket->disconnectFromHost();
}
} // namespace mindarchy
