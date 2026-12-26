#include "sharetransport.h"

#include "sharesettings.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkCookie>
#include <QNetworkRequest>
#include <QUrl>

namespace {
constexpr int kBackoffBaseMs = 1000;
constexpr int kBackoffCapMs = 30000;
constexpr int kPingIntervalMs = 15000;
constexpr int kPresenceIntervalMs = 5000;
constexpr int kAccountEventsHeartbeatMs = 15000;

QJsonObject changesObject(const QString &mapId, const QString &deviceId, quint64 counter,
                          const QString &hash, const QByteArray &changes) {
    return QJsonObject{{"version", 1},
                       {"mapId", mapId},
                       {"deviceId", deviceId},
                       {"counter", static_cast<qint64>(counter)},
                       {"hash", hash},
                       {"changes", QString::fromLatin1(changes.toBase64())}};
}
}

ShareTransport::ShareTransport(QObject *parent)
    : QObject(parent),
      m_deviceId(QUuid::createUuid().toString(QUuid::WithoutBraces)),
      m_reconnectTimer(this),
      m_pingTimer(this),
      m_presenceTimer(this) {
    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, [this] {
        if (!m_mapId.isEmpty() && !m_connected) openSocket(m_mapId);
    });
    m_pingTimer.setInterval(kPingIntervalMs);
    connect(&m_pingTimer, &QTimer::timeout, this, [this] {
        if (m_connected) m_socket.ping();
    });
    m_presenceTimer.setInterval(kPresenceIntervalMs);
    connect(&m_presenceTimer, &QTimer::timeout, this, [this] {
        if (m_connected && !m_mapId.isEmpty()) sendPresence();
    });
    m_accountEventsReconnectTimer.setSingleShot(true);
    connect(&m_accountEventsReconnectTimer, &QTimer::timeout, this, [this] {
        if (m_wantsAccountEvents && m_accountEventsSocket.state() == QAbstractSocket::UnconnectedState)
            openAccountEventsSocket();
    });
    m_accountEventsHeartbeatTimer.setInterval(kAccountEventsHeartbeatMs);
    connect(&m_accountEventsHeartbeatTimer, &QTimer::timeout, this, [this] {
        if (m_accountEventsSocket.state() == QAbstractSocket::ConnectedState)
            m_accountEventsSocket.sendTextMessage(QStringLiteral("{\"type\":\"keepalive\"}"));
    });
    connect(&m_socket, &QWebSocket::connected, this, &ShareTransport::handleConnected);
    connect(&m_socket, &QWebSocket::textMessageReceived, this, &ShareTransport::handleMessage);
    connect(&m_socket, &QWebSocket::disconnected, this, [this] {
        const bool wasConnected = m_connected;
        m_connected = false;
        m_pingTimer.stop();
        m_presenceTimer.stop();
        emit connectedChanged();
        if (wasConnected && !m_mapId.isEmpty()) scheduleReconnect();
    });
    connect(&m_socket, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        if (!m_connected) {
            m_errorCode = m_socket.errorString();
            emit connectedChanged();
            if (!m_mapId.isEmpty()) scheduleReconnect();
        }
    });
    connect(&m_accountEventsSocket, &QWebSocket::connected, this, &ShareTransport::handleAccountEventsConnected);
    connect(&m_accountEventsSocket, &QWebSocket::textMessageReceived,
            this, &ShareTransport::handleAccountEventsMessage);
    connect(&m_accountEventsSocket, &QWebSocket::disconnected, this, [this] {
        m_accountEventsHeartbeatTimer.stop();
        scheduleAccountEventsReconnect();
    });
    connect(&m_accountEventsSocket, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        scheduleAccountEventsReconnect();
    });
}

void ShareTransport::setBaseUrl(const QString &url) {
    m_baseUrl = normalizeShareServerUrl(url);
    if (m_baseUrl.startsWith(QStringLiteral("https://"))) {
        m_baseUrl.replace(0, 8, QStringLiteral("wss://"));
    } else if (m_baseUrl.startsWith(QStringLiteral("http://"))) {
        m_baseUrl.replace(0, 7, QStringLiteral("ws://"));
    }
    if (m_baseUrl.endsWith('/')) m_baseUrl.chop(1);
}

void ShareTransport::setSessionCookie(const QString &value) {
    m_sessionCookie = value;
}

void ShareTransport::connectAccountEvents(const QString &deviceId) {
    m_eventsDeviceId = deviceId;
    m_wantsAccountEvents = !deviceId.isEmpty();
    m_accountEventsBackoffMs = 1000;
    m_accountEventsReconnectTimer.stop();
    if (m_wantsAccountEvents && m_accountEventsSocket.state() == QAbstractSocket::UnconnectedState)
        openAccountEventsSocket();
}

void ShareTransport::disconnectAccountEvents() {
    m_wantsAccountEvents = false;
    m_accountEventsReconnectTimer.stop();
    m_accountEventsHeartbeatTimer.stop();
    m_accountEventsSocket.abort();
}

void ShareTransport::reconnectAccountEvents() {
    if (!m_wantsAccountEvents) return;
    m_accountEventsReconnectTimer.stop();
    m_accountEventsSocket.abort();
    QTimer::singleShot(0, this, [this] {
        if (m_wantsAccountEvents) openAccountEventsSocket();
    });
}

void ShareTransport::join(const QString &mapId) {
    if (m_connected && mapId == m_mapId) return;
    if (m_connected || m_mapId != mapId) m_socket.abort();
    m_mapId = mapId;
    m_errorCode.clear();
    m_accounts.clear();
    m_reconnectTimer.stop();
    openSocket(mapId);
}

void ShareTransport::leave() {
    m_reconnectTimer.stop();
    m_mapId.clear();
    m_accounts.clear();
    m_presenceTimer.stop();
    m_socket.abort();
}

void ShareTransport::setDeviceId(const QString &id) {
    if (!id.isEmpty()) m_deviceId = id;
}

QString ShareTransport::deviceId() const { return m_deviceId; }

void ShareTransport::submit(quint64 counter, const QString &hash, const QByteArray &changes) {
    if (!m_connected || m_protocol != 1) return;
    const QJsonObject envelope{{"type", "submit"},
                               {"changes", changesObject(m_mapId, m_deviceId, counter, hash, changes)}};
    m_socket.sendTextMessage(QString::fromUtf8(QJsonDocument(envelope).toJson(QJsonDocument::Compact)));
}

bool ShareTransport::connected() const {
    return m_connected;
}

void ShareTransport::sendPresence() {
    const QJsonObject envelope{{"type", "presence"}};
    m_socket.sendTextMessage(QString::fromUtf8(QJsonDocument(envelope).toJson(QJsonDocument::Compact)));
}

QString ShareTransport::errorCode() const {
    return m_errorCode;
}

QByteArray ShareTransport::encodeSubmit(const QString &mapId, const QString &deviceId, quint64 counter,
                                        const QString &hash, const QByteArray &changes) {
    const QJsonObject envelope{{"type", "submit"},
                               {"changes", changesObject(mapId, deviceId, counter,
                                                         QString::fromLatin1(
                                                             QCryptographicHash::hash(changes, QCryptographicHash::Sha256).toHex()),
                                                         changes)}};
    return QJsonDocument(envelope).toJson(QJsonDocument::Compact);
}

QUrl ShareTransport::liveUrl(const QString &mapId) const {
    return QUrl(m_baseUrl + QStringLiteral("/v1/maps/%1/live?protocol=2").arg(mapId));
}

QUrl ShareTransport::accountEventsUrl() const {
    return QUrl(m_baseUrl + QStringLiteral("/v1/events"));
}

void ShareTransport::openAccountEventsSocket() {
    if (!m_wantsAccountEvents || m_baseUrl.isEmpty() || m_eventsDeviceId.isEmpty()) return;
    QNetworkRequest request{accountEventsUrl()};
    if (!m_sessionCookie.isEmpty()) {
        const QNetworkCookie cookie(QByteArrayLiteral("AuthSession"), m_sessionCookie.toUtf8());
        request.setHeader(QNetworkRequest::CookieHeader, QVariant::fromValue(QList<QNetworkCookie>{cookie}));
    }
    m_accountEventsSocket.open(request);
}

void ShareTransport::handleAccountEventsConnected() {
    const QJsonObject subscribe{{"type", "subscribe"}, {"deviceId", m_eventsDeviceId}};
    m_accountEventsSocket.sendTextMessage(QString::fromUtf8(QJsonDocument(subscribe).toJson(QJsonDocument::Compact)));
    m_accountEventsHeartbeatTimer.start();
}

void ShareTransport::handleAccountEventsMessage(const QString &message) {
    const QJsonObject event = QJsonDocument::fromJson(message.toUtf8()).object();
    if (event.value("type").toString() == QStringLiteral("ready")) {
        m_accountEventsBackoffMs = 1000;
        if (event.value("invitationIds").isArray()) emit accountEventReceived(event);
    } else if (event.value("type").toString() == QStringLiteral("shared_map") ||
        event.value("type").toString() == QStringLiteral("map_invitation"))
        emit accountEventReceived(event);
    else if (event.value("type").toString() == QStringLiteral("rejected") &&
             event.value("code").toString() == QStringLiteral("authentication_expired"))
        m_accountEventsSocket.abort();
}

void ShareTransport::scheduleAccountEventsReconnect() {
    if (!m_wantsAccountEvents || m_accountEventsReconnectTimer.isActive()) return;
    m_accountEventsReconnectTimer.start(m_accountEventsBackoffMs);
    m_accountEventsBackoffMs = qMin(m_accountEventsBackoffMs * 2, 30000);
}

void ShareTransport::openSocket(const QString &mapId) {
    m_protocol = 0;
    QNetworkRequest request{liveUrl(mapId)};
    if (!m_sessionCookie.isEmpty()) {
        const QNetworkCookie cookie(QByteArrayLiteral("AuthSession"), m_sessionCookie.toUtf8());
        request.setHeader(QNetworkRequest::CookieHeader, QVariant::fromValue(QList<QNetworkCookie>{cookie}));
    }
    m_socket.open(request);
}

void ShareTransport::handleConnected() {
    resetBackoff();
    m_connected = true;
    m_errorCode.clear();
    m_pingTimer.start();
    m_presenceTimer.start();
    emit connectedChanged();
}

void ShareTransport::handleMessage(const QString &message) {
    const QJsonObject object = QJsonDocument::fromJson(message.toUtf8()).object();
    const QString type = object.value("type").toString();
    if (type == QStringLiteral("hello")) {
        m_protocol = object.value("protocol").toInt(1);
        if (m_protocol == 2) emit liveMessage(object);
        emit joined(object.value("mapId").toString(), object.value("role").toString());
    } else if (m_protocol == 2 && (type == "applied" || type == "durable")) {
        emit liveMessage(object);
    } else if (type == QStringLiteral("committed") && m_protocol != 2) {
        const QJsonObject receipt = object.value("receipt").toObject();
        const QByteArray state = QByteArray::fromBase64(object.value("state").toString().toUtf8());
        emit committed(static_cast<quint64>(receipt.value("seq").toInteger(0)),
                       receipt.value("deviceId").toString(),
                       static_cast<quint64>(receipt.value("counter").toInteger(0)),
                       receipt.value("hash").toString(),
                       state,
                       object.value("sender").toString());
    } else if (type == QStringLiteral("presence")) {
        handlePresence(object);
    } else if (type == QStringLiteral("rejected")) {
        emit rejected(object.value("code").toString());
    }
}

void ShareTransport::handlePresence(const QJsonObject &object) {
    if (object.value("participants").isArray()) {
        m_accounts.clear();
        QSet<QString> seen;
        for (const QJsonValue &value : object.value("participants").toArray()) {
            if (!value.isObject()) continue;
            const QJsonObject participant = value.toObject();
            QString id = participant.value("accountId").toString();
            if (id.isEmpty()) id = participant.value("id").toString();
            if (id.isEmpty() || seen.contains(id)) continue;
            seen.insert(id);
            QString name = participant.value("name").toString().trimmed();
            if (name.isEmpty()) name = id;
            m_accounts.append(QVariantMap{{QStringLiteral("id"), id},
                                          {QStringLiteral("name"), name}});
        }
    } else if (object.contains("accounts")) {
        m_accounts.clear();
        QSet<QString> seen;
        for (const QJsonValue &value : object.value("accounts").toArray()) {
            const QString account = value.toString();
            if (account.isEmpty() || seen.contains(account)) continue;
            seen.insert(account);
            m_accounts.append(QVariantMap{{QStringLiteral("id"), account},
                                          {QStringLiteral("name"), account}});
        }
    } else {
        const QString account = object.value("accountId").toString();
        if (account.isEmpty()) return;
        for (const QVariant &entry : std::as_const(m_accounts)) {
            if (entry.toMap().value(QStringLiteral("id")).toString() == account) return;
        }
        QString name = object.value("name").toString().trimmed();
        if (name.isEmpty()) name = account;
        m_accounts.append(QVariantMap{{QStringLiteral("id"), account},
                                      {QStringLiteral("name"), name}});
    }
    emit presence(m_accounts);
}

void ShareTransport::scheduleReconnect() {
    m_reconnectTimer.start(m_backoffMs);
    m_backoffMs = qMin(m_backoffMs * 2, kBackoffCapMs);
}

void ShareTransport::resetBackoff() {
    m_backoffMs = kBackoffBaseMs;
}

QByteArray ShareTransport::encodeEdit(const QByteArray &payload, const QString &hash) {
 return QJsonDocument(QJsonObject{{"type","edit"},{"operation",QString::fromLatin1(payload.toBase64())},{"hash",hash}}).toJson(QJsonDocument::Compact);
}
void ShareTransport::submitEdit(const QByteArray &payload, const QString &hash) {
 if(m_connected && m_protocol==2) m_socket.sendTextMessage(QString::fromUtf8(encodeEdit(payload,hash)));
}
