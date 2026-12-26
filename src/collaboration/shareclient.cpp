#include "shareclient.h"

#include "sharesettings.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QSet>

namespace {
constexpr int kTransferTimeoutMs = 5000;
QSet<ShareClient *> clients;

QString friendlyError(QNetworkReply *reply, const QString &action);

}

ShareClient::ShareClient(QObject *parent)
    : QObject(parent), m_network(new QNetworkAccessManager(this)) {
    m_network->setCookieJar(new QNetworkCookieJar(m_network));
    m_network->setTransferTimeout(kTransferTimeoutMs);
    clients.insert(this);
    m_loginTimer.setSingleShot(true);
    connect(&m_loginTimer, &QTimer::timeout, this, [this] { restoreLogin(); });
}

ShareClient::~ShareClient() { clients.remove(this); }

void ShareClient::enableRememberedLogin(std::shared_ptr<ShareCredentialStore> store) {
    m_credentialStore = std::move(store);
}

bool ShareClient::restoreLogin() {
    if (!m_credentialStore || m_baseUrl.isEmpty() || m_loginInFlight) return false;
    QString error;
    const auto saved = m_credentialStore->read(m_baseUrl, &error);
    if (!error.isEmpty()) { emit sessionMessage(error); return false; }
    m_rememberedLogin = !saved.isEmpty();
    emit rememberedLoginChanged();
    if (saved.isEmpty()) return false;
    const auto object = QJsonDocument::fromJson(saved).object();
    const QString username = object.value("username").toString();
    const QString password = object.value("password").toString();
    if (username.isEmpty() || password.isEmpty()) {
        emit sessionMessage("The saved login is incomplete. Please sign in again.");
        return false;
    }
    performLogin(username, password, true);
    return true;
}

void ShareClient::setBaseUrl(const QString &url) {
    QString normalized = normalizeShareServerUrl(url);
    if (!normalized.endsWith('/')) normalized += '/';
    if (m_baseUrl == normalized) return;
    clearLocalSession();
    m_baseUrl = normalized;
    m_rememberedLogin = false;
    emit rememberedLoginChanged();
}

void ShareClient::signOut() {
    QString error;
    if (m_credentialStore && !m_baseUrl.isEmpty()) m_credentialStore->remove(m_baseUrl, &error);
    // Signing out on this device also stops other tabs from renewing this login.
    const auto peers = clients.values();
    for (auto *peer : peers) {
        if (peer == this || (m_credentialStore && peer->m_credentialStore == m_credentialStore && peer->m_baseUrl == m_baseUrl))
        {
            peer->clearLocalSession();
            peer->m_rememberedLogin = !error.isEmpty();
            emit peer->rememberedLoginChanged();
        }
    }
    if (!error.isEmpty()) emit sessionMessage(error);
}

void ShareClient::clearLocalSession() {
    m_loginTimer.stop();
    m_loginInFlight = false;
    emit reconnectingChanged();
    // Do not let an in-flight response restore credentials after signing out.
    for (auto *reply : m_network->findChildren<QNetworkReply *>()) {
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
    m_network->setCookieJar(new QNetworkCookieJar(m_network));
    m_network->clearAccessCache();
    m_signedIn = false;
    m_accountName.clear();
    m_displayName.clear();
    m_mapSummaries.clear();
    m_mapStates.clear();
    emit signedInChanged();
    emit mapsReady();
}

void ShareClient::login(const QString &username, const QString &password) {
    if (m_loginInFlight) return;
    performLogin(username, password, false);
}

void ShareClient::cancelLogin() {
    // Cancel this window's sign-in without forgetting its saved login or
    // signing out other windows on the same server.
    if (m_loginInFlight && !m_signedIn) clearLocalSession();
}

void ShareClient::performLogin(const QString &username, const QString &password, bool automatic) {
    m_loginTimer.stop();
    m_loginInFlight = true;
    emit reconnectingChanged();
    if (automatic && !m_signedIn) emit sessionMessage("Connecting to your sharing server…");
    QNetworkRequest request = makeRequest(QStringLiteral("v1/auth/session"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    const QByteArray body = QJsonDocument(QJsonObject{{"username", username}, {"password", password}}).toJson(QJsonDocument::Compact);
    QNetworkReply *reply = m_network->post(request, body);
    connect(reply, &QNetworkReply::finished, this, [this, reply, username, password, automatic] {
        reply->deleteLater();
        m_loginInFlight = false;
        emit reconnectingChanged();
        if (reply->error() != QNetworkReply::NoError) {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (automatic && (status == 401 || status == 403)) {
                signOut();
                emit sessionMessage("Your saved login is no longer valid. Please sign in again.");
            } else if (automatic) {
                m_loginTimer.start(30000);
                emit sessionMessage("Offline · will reconnect automatically");
            } else handleHttpError(reply, QStringLiteral("login"));
            return;
        }
        const QJsonObject identity = QJsonDocument::fromJson(reply->readAll()).object();
        const QString accountId = identity.value("accountId").toString();
        if (accountId.isEmpty()) {
            if (automatic) {
                m_loginTimer.start(30000);
                emit sessionMessage("Couldn’t reconnect. Check the sharing server address.");
            } else emit loginFailed(QStringLiteral("invalid_message"));
            return;
        }
        const bool wasSignedIn = m_signedIn;
        m_accountName = accountId;
        m_displayName = identity.value("name").toString(username);
        m_signedIn = true;
        QString storageError;
        if (m_credentialStore) {
            if (!automatic) m_credentialStore->write(m_baseUrl,
                QJsonDocument(QJsonObject{{"username", username}, {"password", password}}).toJson(QJsonDocument::Compact), &storageError);
            if (!automatic && storageError.isEmpty()) {
                m_rememberedLogin = true;
                emit rememberedLoginChanged();
            }
            // Renew the short-lived server session while this device is online.
            m_loginTimer.start(5 * 60 * 1000);
        }
        if (wasSignedIn) emit sessionRenewed();
        else emit signedInChanged();
        if (!storageError.isEmpty()) emit sessionMessage(storageError);
        if (!automatic && m_credentialStore && storageError.isEmpty()) {
            for (auto *peer : clients) {
                if (peer != this && peer->m_credentialStore == m_credentialStore && peer->m_baseUrl == m_baseUrl && !peer->m_signedIn)
                    peer->restoreLogin();
            }
        }
    });
}

void ShareClient::account() {
    QNetworkReply *reply = m_network->get(makeRequest(QStringLiteral("v1/me")));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (handleHttpError(reply, QStringLiteral("account check"))) return;
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        const QString accountId = doc.object().value("accountId").toString();
        if (accountId.isEmpty()) {
            emit error("Couldn’t check your account. Check the sharing server address.");
            return;
        }
        const QString name = doc.object().value("name").toString(m_displayName);
        const bool changed = accountId != m_accountName || name != m_displayName || !m_signedIn;
        m_accountName = accountId;
        m_displayName = name;
        m_signedIn = true;
        if (changed) emit signedInChanged();
    });
}

void ShareClient::maps() {
    QNetworkReply *reply = m_network->get(makeRequest(QStringLiteral("v1/maps")));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit mapsFailed(friendlyError(reply, QStringLiteral("listing maps")));
            return;
        }
        const auto document = QJsonDocument::fromJson(reply->readAll());
        if (!document.isArray()) {
            emit mapsFailed("Couldn’t load shared maps. Check the server address and try again.");
            return;
        }
        const QJsonArray array = document.array();
        QVariantList summaries;
        for (const QJsonValue &value : array) {
            const QJsonObject object = value.toObject();
            const QString mapId = object.value("ID").toString();
            if (mapId.isEmpty()) continue;
            const QByteArray snapshot = QByteArray::fromBase64(object.value("Snapshot").toString().toUtf8());
            const quint64 seq = static_cast<quint64>(object.value("Seq").toInteger(0));
            m_mapStates.insert(mapId, {snapshot, seq});
            const QString name = object.value("Name").toString();
            QVariantMap summary{{"id", mapId},
                                {"name", name.isEmpty() ? mapId : name},
                                {"owner", object.value("OwnerName").toString()},
                                {"ownerId", object.value("Owner").toString()},
                                {"role", object.value("ACL").toObject().value(m_accountName).toString()}};
            summaries.append(summary);
        }
        m_mapSummaries = summaries;
        emit mapsReady();
    });
}

QVariantList ShareClient::mapSummaries() const {
    return m_mapSummaries;
}

void ShareClient::upsertMapSummary(const QVariantMap &summary) {
    const QString id = summary.value("id").toString();
    if (id.isEmpty()) return;
    for (QVariant &existing : m_mapSummaries) {
        if (existing.toMap().value("id").toString() == id) {
            existing = summary;
            emit mapsReady();
            return;
        }
    }
    m_mapSummaries.append(summary);
    emit mapsReady();
}

void ShareClient::createMap(const QByteArray &snapshot, const QString &name) {
    const QString encoded = QString::fromLatin1(snapshot.toBase64());
    const QJsonObject envelope{{"name", name}, {"snapshot", encoded}};
    QNetworkRequest request = makeRequest(QStringLiteral("v1/maps"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QNetworkReply *reply = m_network->post(request, QJsonDocument(envelope).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, snapshot] {
        reply->deleteLater();
        if (handleHttpError(reply, QStringLiteral("creating map"))) return;
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        const QString mapId = doc.object().value("id").toString();
        if (mapId.isEmpty()) {
            emit error("The server did not return a shared map ID. Please try again.");
            return;
        }
        m_mapStates.insert(mapId, {snapshot, 0});
        emit mapCreated(mapId);
    });
}

void ShareClient::invite(const QString &mapId, const QString &account, const QString &role) {
    QNetworkRequest request = makeRequest(QStringLiteral("v1/maps/%1/invites").arg(mapId));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    const auto body = QJsonDocument(QJsonObject{{"account", account}, {"role", role}}).toJson(QJsonDocument::Compact);
    QNetworkReply *reply = m_network->post(request, body);
    connect(reply, &QNetworkReply::finished, this, [this, reply, account] {
        reply->deleteLater();
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 404) {
            emit error(QStringLiteral("No one named \u201c%1\u201d has signed in to this sharing server yet. "
                                      "Ask them to sign in to Mindarchy once, then invite them again.").arg(account));
            return;
        }
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 409) {
            emit error(QStringLiteral("%1 already has access to this map.").arg(account));
            return;
        }
        if (handleHttpError(reply, QStringLiteral("sending invite"))) return;
        const auto result = QJsonDocument::fromJson(reply->readAll()).object();
        const QString code = result.value("token").toString();
        if (code.isEmpty()) { emit error("The server did not return an invitation code. Please try again."); return; }
        emit invitationReady(code, result.value("automaticDelivery").toBool());
        emit inviteSent();
    });
}

void ShareClient::acceptInvite(const QString &token) {
    const auto code = token.trimmed();
    if (code.isEmpty() || code.contains('/') || code.contains('?') || code.contains('#')) {
        emit error("Paste the invitation code copied from Mindarchy.");
        return;
    }
    QNetworkRequest request = makeRequest(QStringLiteral("v1/invites/%1/accept").arg(QString::fromLatin1(QUrl::toPercentEncoding(code))));
    if (!m_notificationDeviceId.isEmpty())
        request.setRawHeader("X-Mindarchy-Device-ID", m_notificationDeviceId.toUtf8());
    QNetworkReply *reply = m_network->post(request, QByteArray());
    connect(reply, &QNetworkReply::finished, this, [this, reply, code] {
        reply->deleteLater();
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 404)
            emit invitationUnavailable(code);
        if (handleHttpError(reply, QStringLiteral("accepting invite"))) return;
        const QJsonObject object = QJsonDocument::fromJson(reply->readAll()).object();
        const QString mapId = object.value("id").toString();
        if (mapId.isEmpty()) {
            emit error(QStringLiteral("Couldn\u2019t accept the invitation. The server sent an unexpected reply."));
            return;
        }
        emit inviteAccepted(mapId, object.value("role").toString());
    });
}

void ShareClient::fetchMapState(const QString &mapId) {
    const auto request = ++m_mapStateRequest;
    QNetworkReply *reply = m_network->get(makeRequest(QStringLiteral("v1/maps/%1").arg(mapId)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, mapId, request] {
        reply->deleteLater();
        if (request != m_mapStateRequest) return;
        if (reply->error() != QNetworkReply::NoError) {
            emit mapStateFailed(mapId, friendlyError(reply, QStringLiteral("fetching map")));
            return;
        }
        const QJsonObject object = QJsonDocument::fromJson(reply->readAll()).object();
        const QByteArray state = QByteArray::fromBase64(object.value("Snapshot").toString().toUtf8());
        if (state.isEmpty()) {
            emit mapStateFailed(mapId, "Couldn’t open the shared map. The server sent an empty document.");
            return;
        }
        const quint64 seq = static_cast<quint64>(object.value("Seq").toInteger(0));
        m_mapStates.insert(mapId, {state, seq});
        emit mapStateReady(mapId, state, seq);
    });
}

void ShareClient::members(const QString &mapId) {
    const auto request = ++m_membersRequest;
    QNetworkReply *reply = m_network->get(makeRequest(QStringLiteral("v1/maps/%1/members").arg(mapId)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, mapId, request] {
        reply->deleteLater();
        if (request != m_membersRequest) return;
        const auto document = QJsonDocument::fromJson(reply->readAll());
        if (reply->error() != QNetworkReply::NoError || !document.isArray()) {
            emit membersFailed(mapId);
            return;
        }
        QVariantList list;
        for (const QJsonValue &value : document.array()) {
            const QJsonObject object = value.toObject();
            list.append(QVariantMap{{"accountId", object.value("accountId").toString()},
                                    {"name", object.value("name").toString()},
                                    {"role", object.value("role").toString()},
                                    {"pending", object.value("pending").toBool()}});
        }
        emit membersReady(mapId, list);
    });
}

QString ShareClient::mapState(const QString &mapId) const {
    return QString::fromUtf8(m_mapStates.value(mapId).state);
}

bool ShareClient::signedIn() const {
    return m_signedIn;
}

QString ShareClient::accountName() const {
    return m_accountName;
}

QString ShareClient::displayName() const {
    return m_displayName;
}

namespace {
// Users see these sentences; the raw reason goes to the log for diagnosis.
QString friendlyError(QNetworkReply *reply, const QString &action) {
    // A reply URL can contain a private invitation code.
    qWarning("Sharing: %s failed (network error %d)", qPrintable(action), int(reply->error()));
    static const QHash<QString, QString> what{
        {QStringLiteral("sending invite"), QStringLiteral("Couldn\u2019t create the invitation.")},
        {QStringLiteral("accepting invite"), QStringLiteral("Couldn\u2019t accept the invitation.")},
        {QStringLiteral("listing maps"), QStringLiteral("Couldn\u2019t load shared maps.")},
        {QStringLiteral("creating map"), QStringLiteral("Couldn\u2019t start sharing this map.")},
        {QStringLiteral("fetching map"), QStringLiteral("Couldn\u2019t open the shared map.")},
        {QStringLiteral("account check"), QStringLiteral("Couldn\u2019t check your account.")}};
    const QString lead = what.value(action, QStringLiteral("Something went wrong with sharing."));
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QString reason;
    if (status == 401) reason = QStringLiteral("Your session has expired. Sign in again.");
    else if (status == 403) reason = action == QStringLiteral("sending invite")
        ? QStringLiteral("Only the map owner can invite people.")
        : QStringLiteral("You don\u2019t have access to this map.");
    else if (status == 404) reason = action == QStringLiteral("accepting invite")
        ? QStringLiteral("The invitation may have expired, been replaced, or been sent to another account.")
        : QStringLiteral("The server couldn\u2019t find it. It may have been removed.");
    else if (status == 413) reason = QStringLiteral("The map is too large for this server.");
    else if (status >= 500) reason = QStringLiteral("The sharing server is having trouble. Try again in a moment.");
    else if (status == 0) reason = QStringLiteral("Can\u2019t reach the sharing server. Check your connection and try again.");
    else reason = QStringLiteral("Please try again.");
    return lead + QLatin1Char(' ') + reason;
}
}

bool ShareClient::handleHttpError(QNetworkReply *reply, const QString &action) {
    if (reply->error() == QNetworkReply::NoError) return false;
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    if (action == QStringLiteral("login")) {
        emit loginFailed(status.isValid() ? status.toString() : QString::number(reply->error()));
    } else {
        emit error(friendlyError(reply, action));
    }
    return true;
}

QNetworkRequest ShareClient::makeRequest(const QString &path) const {
    QNetworkRequest request{QUrl(m_baseUrl + path)};
    request.setTransferTimeout(kTransferTimeoutMs);
    return request;
}
