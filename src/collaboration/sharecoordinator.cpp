#include "sharecoordinator.h"

#include "../documentsession.h"
#include "../engine.h"
#include "enginebridge.h"
#include "session.h"
#include "liveoperations.h"
#include <QJsonArray>
#include <QSettings>
#include <QSaveFile>
#include "shareclient.h"
#include "sharesettings.h"
#include "sharetransport.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QUrl>
#include <QJsonObject>
#include <QNetworkCookie>
#include <QUuid>
#include <QGuiApplication>
#include <QTextDocument>

namespace {
QSet<ShareCoordinator *> shareCoordinators;
QString invitationFingerprint(const QString &id) {
    if (id.isEmpty()) return {};
    return QString::fromLatin1(QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex());
}

QString plainShareTitle(const QString &text) {
    if (!Qt::mightBeRichText(text)) return text.trimmed();
    QTextDocument document;
    document.setHtml(text);
    return document.toPlainText().simplified();
}
QVariantList plainShareTitles(QVariantList entries) {
    for (QVariant &entry : entries) {
        QVariantMap map = entry.toMap();
        for (const QString &key : {QStringLiteral("name"), QStringLiteral("title")})
            if (map.contains(key)) map.insert(key, plainShareTitle(map.value(key).toString()));
        entry = map;
    }
    return entries;
}
}

ShareCoordinator::ShareCoordinator(Engine *engine, QObject *parent)
    : ShareCoordinator(engine, nullptr, nullptr, nullptr, parent) {}

ShareCoordinator::ShareCoordinator(Engine *engine, ShareClient *client, ShareTransport *transport,
                                   ShareSettings *settings, QObject *parent)
    : QObject(parent),
      m_engine(engine),
      m_client(client ? client : new ShareClient(this)),
      m_transport(transport ? transport : new ShareTransport(this)),
      m_settings(settings ? settings : new ShareSettings(this)),
      m_deviceId(QUuid::createUuid().toString(QUuid::WithoutBraces)) {
    shareCoordinators.insert(this);
    m_bridge = new CollaborationEngineBridge(m_engine, this);
    m_transport->setDeviceId(m_deviceId);
    QSettings deviceSettings(QSettings::defaultFormat(), QSettings::UserScope, "Mindarchy", "Mindarchy");
    m_notificationDeviceId = deviceSettings.value("sharing/notificationDeviceId").toString();
    if (m_notificationDeviceId.isEmpty()) {
        m_notificationDeviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        deviceSettings.setValue("sharing/notificationDeviceId", m_notificationDeviceId);
    }
    m_client->setNotificationDeviceId(m_notificationDeviceId);
    m_invitationExpiry.setSingleShot(true);
    connect(&m_invitationExpiry, &QTimer::timeout, this, [this] { reconcileInvitations(); });
    // A cached Live v2 map needs a fresh handshake before it can replace
    // Welcome. A working HTTP endpoint alone doesn't guarantee a working room.
    m_openTimeout.setSingleShot(true);
    m_openTimeout.setInterval(12000);
    connect(&m_openTimeout, &QTimer::timeout, this, [this] {
        if (m_openingBlank && signedIn())
            mapOpenFailed("Couldn’t connect to this map. Check your connection and try again.");
    });
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(300);
    connect(&m_debounce, &QTimer::timeout, this, [this] {
        if (!signedIn() || m_mapId.isEmpty() || m_engine->viewOnly() || m_accessRemoved) return;
        ensureSession();
        if (m_live) { captureLiveChanges(); return; }
        const QByteArray bytes = m_engine->documentBytes();
        const QString hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        if (hash == m_lastQueuedHash) return;
        ++m_deviceCounter;
        m_pendingHash = hash;
        m_pendingChanges = bytes;
        ensureSession();
        if (!m_session || !m_session->queueChange(m_deviceCounter, m_pendingHash, m_pendingChanges)) {
            setShareStatus("Could not save changes for synchronization");
            emit operationFailed(shareStatus());
            return;
        }
        m_lastQueuedHash = m_pendingHash;
        if (m_transport->connected()) {
            m_submitAttempts = 1;
            submitPayload(m_deviceCounter, m_pendingHash, m_pendingChanges);
            setShareStatus("Syncing");
        } else {
            const int queued = m_session ? m_session->pendingForSubmit().count() : 0;
            setShareStatus(QStringLiteral("Offline · %1 queued").arg(queued));
        }
    });
    connect(m_engine, &Engine::changed, this, [this] {
        if (m_bridge->applyingRemote() || m_engine->viewOnly() || m_accessRemoved) return;
        if (signedIn() && !m_mapId.isEmpty()) { if(m_live) captureLiveChanges(); else m_debounce.start(); }
    });
    connect(m_engine, &Engine::documentOpening, this, [this] {
        if (m_bridge->applyingRemote()) return;
        // Switching local documents leaves the room, but must not delete the
        // previous document's saved sharing attachment.
        m_debounce.stop();
        m_transport->leave();
        if (m_session) { delete m_session; m_session = nullptr; }
        m_openingBlank = false;
        m_openedFromServer = false;
        m_openTimeout.stop();
        m_liveReady = m_accessRemoved = false;
        setLinkWarning({});
        m_mapId.clear(); m_role.clear(); m_invitationCode.clear(); m_presence.clear();
        m_live = false; m_epoch.clear(); m_revision = 0;
        m_baseline = {}; m_visible = {}; m_applied.clear(); m_deferredHello = {};
        m_captureFailed = false; m_legacyRecoveryPath.clear(); m_lastQueuedHash.clear();
        m_pendingChanges.clear(); m_pendingHash.clear();
        m_lastSubmitChanges.clear(); m_lastSubmitHash.clear();
        m_lastSubmitCounter = 0; m_submitAttempts = 0;
        emit mapChanged(); emit invitationCodeChanged(); emit presenceChanged();
        setShareStatus(signedIn() ? "Online" : "Offline");
    });
    connect(m_engine, &Engine::documentOpened, this, [this] {
        if (m_bridge->applyingRemote()) return;
        adoptAttachedMap();
        if (m_mapId.isEmpty()) return;
        if (signedIn()) {
            ensureSession();
            m_transport->setBaseUrl(serverUrl());
            m_transport->join(m_mapId);
            m_client->fetchMapState(m_mapId);
        } else {
            setShareStatus("Shared · offline");
        }
    });
    connect(m_engine, &Engine::documentSaved, this, [this] {
        if (!m_mapId.isEmpty()) attachMapId(m_mapId);
    });
    wireCookie();
    connect(m_client, &ShareClient::rememberedLoginChanged, this, &ShareCoordinator::rememberedLoginChanged);
    connect(m_client, &ShareClient::reconnectingChanged, this, &ShareCoordinator::reconnectingChanged);
    connect(m_client, &ShareClient::sessionMessage, this, [this](const QString &message) {
        // Background authentication has no pending dialog action. Keep its
        // progress in the live status, which successful sign-in replaces.
        setAccountNotice(message);
        if (!signedIn() || m_mapId.isEmpty()) setShareStatus(message);
    });
    connect(m_client, &ShareClient::sessionRenewed, this, [this] {
        setAccountNotice({});
        m_transport->reconnectAccountEvents();
        if (!m_mapId.isEmpty()) {
            m_transport->leave();
            m_transport->join(m_mapId);
        } else setShareStatus("Online");
    });
    connect(m_client, &ShareClient::signedInChanged, this, &ShareCoordinator::handleSignedIn);
    connect(m_client, &ShareClient::loginFailed, this, [this](const QString &code) {
        setShareStatus("Sign in failed");
        if (code == "401" || code == "403")
            emit operationFailed("Check your username and password, then try again.");
        else if (code.startsWith('5') && code.size() == 3)
            emit operationFailed("The sharing server is unavailable. Try again in a moment.");
        else
            emit operationFailed("Couldn’t sign in. Check your connection and the server address.");
        emit signedInChanged();
    });
    connect(m_client, &ShareClient::invitationReady, this, [this](const QString &code, bool automaticDelivery) {
        m_invitationCode = code;
        m_automaticInvitationDelivery = automaticDelivery;
        emit invitationCodeChanged();
    });
    connect(m_client, &ShareClient::inviteSent, this, [this] { emit operationSucceeded("invite"); refreshMembers(); });
    connect(m_client, &ShareClient::membersReady, this, [this](const QString &mapId, const QVariantList &list) {
        if (mapId != m_mapId || !signedIn() || m_accessRemoved) return;
        m_membersLoading = false;
        m_membersError.clear();
        m_members = list;
        // A new window may join before its map list arrives. The roster also
        // identifies the current user's role when the handshake omitted it.
        for (const auto &row : list) {
            const auto member = row.toMap();
            if (member.value("accountId") != accountName() || member.value("pending").toBool()) continue;
            const auto role = member.value("role").toString();
            if (!role.isEmpty() && role != m_role) {
                m_role = role;
                emit mapChanged();
            }
            break;
        }
        emit membersChanged();
    });
    connect(m_client, &ShareClient::membersFailed, this, [this](const QString &mapId) {
        if (mapId != m_mapId || !signedIn() || m_accessRemoved) return;
        m_membersLoading = false;
        m_membersError = "Couldn’t refresh the list of people.";
        emit membersChanged();
    });
    connect(this, &ShareCoordinator::mapChanged, this, [this] {
        m_engine->setViewOnly(!m_mapId.isEmpty() && (m_role == "viewer" || m_accessRemoved));
        if (m_engine->viewOnly()) m_debounce.stop();
        if (m_membersMapId == m_mapId) return;
        m_membersMapId = m_mapId;
        m_engine->setSharedDocumentName({});
        m_membersLoading = false;
        m_membersError.clear();
        m_members.clear();
        emit membersChanged();
        refreshMembers();
    });
    connect(m_client, &ShareClient::mapsFailed, this, [this](const QString &message) {
        m_mapsLoading = false;
        m_mapsError = message;
        emit mapsStateChanged();
    });
    connect(m_client, &ShareClient::mapStateFailed, this, [this](const QString &mapId, const QString &message) {
        if (mapId != m_mapId || m_accessRemoved || m_liveReady) return;
        mapOpenFailed(message);
    });
    connect(m_client, &ShareClient::mapCreated, this, &ShareCoordinator::handleMapCreated);
    connect(m_client, &ShareClient::inviteAccepted, this, &ShareCoordinator::handleInviteAccepted);
    connect(m_client, &ShareClient::invitationUnavailable, this, [this](const QString &token) {
        // A replacement may already be visible by the time the reply arrives.
        for (auto it = m_pendingMapInvitations.begin(); it != m_pendingMapInvitations.end(); ++it) {
            if (it->value("inviteToken") != token) continue;
            m_unreadSharedMapIds.remove(it.key());
            m_readInvitationIds.remove(it->value("fingerprint").toString());
            m_pendingMapInvitations.erase(it);
            saveNotificationState();
            emit sharedMapsChanged();
            emit unreadSharedMapsChanged();
            m_transport->reconnectAccountEvents();
            refreshSharedMaps();
            return;
        }
    });
    connect(m_client, &ShareClient::mapStateReady, this, &ShareCoordinator::handleMapStateReady);
    connect(m_client, &ShareClient::mapsReady, this, &ShareCoordinator::handleMapsReady);
    // A rejected invite does not change the live connection to the map.
    connect(m_client, &ShareClient::error, this, &ShareCoordinator::operationFailed);
    connect(m_transport, &ShareTransport::connectedChanged, this, &ShareCoordinator::handleTransportConnected);
    connect(m_transport, &ShareTransport::joined, this, &ShareCoordinator::handleJoined);
    connect(m_transport, &ShareTransport::liveMessage, this, &ShareCoordinator::handleLiveMessage);
    connect(m_transport, &ShareTransport::committed, this, &ShareCoordinator::handleCommitted);
    connect(m_transport, &ShareTransport::presence, this, &ShareCoordinator::handlePresence);
    connect(m_transport, &ShareTransport::rejected, this, &ShareCoordinator::handleRejected);
    connect(m_transport, &ShareTransport::accountEventReceived, this, &ShareCoordinator::handleSharedMapEvent);

    // Headless rendering/tests never access a user's credential vault.
    if (!client && QGuiApplication::platformName() != "offscreen") {
        m_client->enableRememberedLogin();
        m_client->setBaseUrl(m_settings->serverUrl());
        QTimer::singleShot(0, m_client, [client = m_client] { client->restoreLogin(); });
    }
    adoptAttachedMap();
    setShareStatus(m_client->signedIn() ? "Signed in" : "Offline");
    if (!m_mapId.isEmpty() && m_client->signedIn()) {
        m_transport->setBaseUrl(m_settings->serverUrl());
        ensureSession();
        m_transport->join(m_mapId);
        m_client->fetchMapState(m_mapId);
    }
}

ShareCoordinator::~ShareCoordinator() {
    shareCoordinators.remove(this);
}

QString ShareCoordinator::serverUrl() const { return m_settings->serverUrl(); }

QStringList ShareCoordinator::presets() const { return m_settings->presets(); }

bool ShareCoordinator::rememberedLogin() const { return m_client->rememberedLogin(); }

bool ShareCoordinator::reconnecting() const { return m_client->reconnecting(); }

bool ShareCoordinator::signedIn() const { return m_client->signedIn(); }

QString ShareCoordinator::displayName() const { return m_client->displayName(); }

QString ShareCoordinator::accountName() const { return m_client->accountName(); }

QString ShareCoordinator::shareStatus() const { return m_shareStatus; }

QVariantList ShareCoordinator::presence() const { return m_presence; }

QString ShareCoordinator::mapId() const { return m_mapId; }

QVariantList ShareCoordinator::sharedMaps() const { return plainShareTitles(m_client->mapSummaries()); }

QVariantList ShareCoordinator::recentSharedMaps() const {
    if (!signedIn() && !(rememberedLogin() && reconnecting())) return {};
    const QString key = recentSharedMapsSettingsKey();
    if (key.isEmpty()) return {};
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Mindarchy", "Mindarchy");
    const QVariant stored = settings.value(key);
    if (stored.metaType().id() == QMetaType::QByteArray) {
        const QJsonDocument json = QJsonDocument::fromJson(stored.toByteArray());
        if (json.isArray()) {
            QVariantList entries = json.array().toVariantList();
            for (QVariant &entry : entries) {
                QVariantMap map = entry.toMap();
                const QVariant opened = map.value(QStringLiteral("lastOpenedUtc"));
                if (opened.metaType().id() == QMetaType::QString)
                    map.insert(QStringLiteral("lastOpenedUtc"), QDateTime::fromString(opened.toString(), Qt::ISODateWithMs));
                entry = map;
            }
            return plainShareTitles(entries);
        }
    }
    // Accept the original QVariantList representation for existing installs.
    return plainShareTitles(stored.toList());
}

QVariantList ShareCoordinator::pendingInvitations() const {
    QVariantList invitations;
    for (const auto &invitation : m_pendingMapInvitations) invitations.append(invitation);
    std::sort(invitations.begin(), invitations.end(), [](const QVariant &left, const QVariant &right) {
        return left.toMap().value("name").toString().localeAwareCompare(right.toMap().value("name").toString()) < 0;
    });
    return plainShareTitles(invitations);
}

QVariantList ShareCoordinator::unreadSharedMaps() const {
    QVariantList unread;
    QSet<QString> included;
    for (const QVariant &entry : sharedMaps()) {
        const QString id = entry.toMap().value("id").toString();
        if (m_unreadSharedMapIds.contains(id)) {
            unread.append(entry);
            included.insert(id);
        }
    }
    for (auto it = m_pendingMapInvitations.cbegin(); it != m_pendingMapInvitations.cend(); ++it)
        if (m_unreadSharedMapIds.contains(it.key()) && !included.contains(it.key())) unread.append(it.value());
    return unread;
}

QString ShareCoordinator::notificationSettingsKey() const {
    const QByteArray scope = QCryptographicHash::hash(
        (serverUrl() + QLatin1Char('\n') + accountName()).toUtf8(), QCryptographicHash::Sha256).toHex();
    return QStringLiteral("sharing/sharedMapNotifications/%1").arg(QString::fromLatin1(scope));
}

QString ShareCoordinator::recentSharedMapsSettingsKey() const {
    const QString historyAccount = recentSharedMapsAccountName();
    if (historyAccount.isEmpty()) return {};
    const QByteArray scope = QCryptographicHash::hash(
        (serverUrl() + QLatin1Char('\n') + historyAccount).toUtf8(), QCryptographicHash::Sha256).toHex();
    return QStringLiteral("sharing/recentSharedMaps/%1").arg(QString::fromLatin1(scope));
}

QString ShareCoordinator::recentSharedMapsAccountName() const {
    if (!accountName().isEmpty()) return accountName();
    if (!rememberedLogin() || !reconnecting()) return {};
    const QByteArray serverHash = QCryptographicHash::hash(serverUrl().toUtf8(), QCryptographicHash::Sha256).toHex();
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Mindarchy", "Mindarchy");
    return settings.value(QStringLiteral("sharing/recentSharedMapsLastAccount/%1").arg(QString::fromLatin1(serverHash))).toString();
}

void ShareCoordinator::recordRecentSharedMap(const QString &mapId) {
    if (mapId.isEmpty() || serverUrl().isEmpty() || accountName().isEmpty()) return;
    QVariantMap summary;
    for (const QVariant &entry : m_client->mapSummaries()) {
        const QVariantMap candidate = entry.toMap();
        if (candidate.value("id", candidate.value("mapId")).toString() == mapId) {
            summary = candidate;
            break;
        }
    }
    QString title = plainShareTitle(summary.value("name", summary.value("title")).toString());
    if (title.isEmpty()) title = plainShareTitle(m_engine->nodes().value(1).text);
    if (title.isEmpty() || title == mapId) title = currentMapTitle();
    m_engine->setSharedDocumentName(title);
    const QVariantMap item{{"serverUrl", serverUrl()}, {"accountName", accountName()}, {"mapId", mapId},
                           {"name", title}, {"owner", summary.value("owner").toString()},
                           {"role", summary.value("role", m_role).toString()},
                           {"lastOpenedUtc", QDateTime::currentDateTimeUtc()}};
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Mindarchy", "Mindarchy");
    QVariantList entries = recentSharedMaps();
    bool found = false;
    for (QVariant &entry : entries) {
        if (entry.toMap().value("mapId").toString() == mapId) {
            entry = item;
            found = true;
            break;
        }
    }
    if (!found) entries.append(item);
    std::stable_sort(entries.begin(), entries.end(), [](const QVariant &left, const QVariant &right) {
        return left.toMap().value("lastOpenedUtc").toDateTime() >
               right.toMap().value("lastOpenedUtc").toDateTime();
    });
    while (entries.size() > 15) entries.removeLast();
    settings.setValue(recentSharedMapsSettingsKey(),
                      QJsonDocument(QJsonArray::fromVariantList(entries)).toJson(QJsonDocument::Compact));
    settings.sync();
    emit recentSharedMapsChanged();
}

void ShareCoordinator::loadNotificationState() {
    const QString scope = notificationSettingsKey();
    m_notificationScope = scope;
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Mindarchy", "Mindarchy");
    const QStringList known = settings.value(scope + "/known").toStringList();
    m_knownSharedMapIds = QSet<QString>(known.cbegin(), known.cend());
    const QStringList unread = settings.value(scope + "/unread").toStringList();
    m_unreadSharedMapIds = QSet<QString>(unread.cbegin(), unread.cend());
    const QStringList read = settings.value(scope + "/readInvitations").toStringList();
    m_readInvitationIds = QSet<QString>(read.cbegin(), read.cend());
}

void ShareCoordinator::saveNotificationState() {
    if (m_notificationScope.isEmpty()) return;
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Mindarchy", "Mindarchy");
    QStringList known = m_knownSharedMapIds.values();
    QStringList unread = m_unreadSharedMapIds.values();
    known.sort();
    unread.sort();
    settings.setValue(m_notificationScope + "/known", known);
    settings.setValue(m_notificationScope + "/unread", unread);
    settings.setValue(m_notificationScope + "/readInvitations", m_readInvitationIds.values());
    settings.sync();
    scheduleInvitationExpiry();
    for (ShareCoordinator *coordinator : shareCoordinators) {
        if (coordinator == this || !coordinator->signedIn() || coordinator->m_notificationScope != m_notificationScope) continue;
        // The account inbox belongs to all its windows. Only fingerprints of
        // dismissed IDs are persisted, never invitation codes or references.
        const bool inboxChanged = coordinator->m_pendingMapInvitations != m_pendingMapInvitations;
        if (!inboxChanged && coordinator->m_knownSharedMapIds == m_knownSharedMapIds &&
            coordinator->m_readInvitationIds == m_readInvitationIds &&
            coordinator->m_unreadSharedMapIds == m_unreadSharedMapIds) continue;
        coordinator->m_pendingMapInvitations = m_pendingMapInvitations;
        coordinator->m_knownSharedMapIds = m_knownSharedMapIds;
        coordinator->m_unreadSharedMapIds = m_unreadSharedMapIds;
        coordinator->m_readInvitationIds = m_readInvitationIds;
        if (inboxChanged) {
            coordinator->scheduleInvitationExpiry();
            emit coordinator->sharedMapsChanged();
        }
        emit coordinator->unreadSharedMapsChanged();
    }
}

void ShareCoordinator::rememberReadInvitation(const QString &mapId) {
    const auto fingerprint = m_pendingMapInvitations.value(mapId).value("fingerprint").toString();
    if (!fingerprint.isEmpty()) m_readInvitationIds.insert(fingerprint);
}

void ShareCoordinator::scheduleInvitationExpiry() {
    m_invitationExpiry.stop();
    qint64 next = 0;
    for (const auto &invitation : std::as_const(m_pendingMapInvitations)) {
        const auto expiry = invitation.value("expiresAt").toLongLong();
        if (expiry > 0 && (!next || expiry < next)) next = expiry;
    }
    if (next) {
        const auto seconds = qBound(qint64{0}, next - QDateTime::currentSecsSinceEpoch(), qint64{7 * 86400});
        m_invitationExpiry.start(static_cast<int>(seconds * 1000));
    }
}

void ShareCoordinator::reconcileInvitations(const QJsonValue &activeIds) {
    if (!signedIn()) return;
    const auto now = QDateTime::currentSecsSinceEpoch();
    QSet<QString> active;
    for (const auto &id : activeIds.toArray()) active.insert(invitationFingerprint(id.toString()));
    const auto before = m_readInvitationIds.size();
    if (activeIds.isArray()) m_readInvitationIds.intersect(active);
    bool removed = false;
    for (auto it = m_pendingMapInvitations.begin(); it != m_pendingMapInvitations.end();) {
        const auto fingerprint = it->value("fingerprint").toString();
        const auto expiry = it->value("expiresAt").toLongLong();
        if ((expiry > 0 && expiry <= now) || (activeIds.isArray() && !active.contains(fingerprint))) {
            m_unreadSharedMapIds.remove(it.key());
            m_readInvitationIds.remove(fingerprint);
            it = m_pendingMapInvitations.erase(it);
            removed = true;
        } else ++it;
    }
    if (removed || before != m_readInvitationIds.size()) saveNotificationState();
    else scheduleInvitationExpiry();
    if (removed) {
        emit sharedMapsChanged();
        emit unreadSharedMapsChanged();
        // Another device may have accepted while this socket was offline.
        if (activeIds.isArray()) refreshSharedMaps();
    }
}

void ShareCoordinator::markSharedMapRead(const QString &mapId) {
    if (mapId.isEmpty()) return;
    loadNotificationState();
    const bool changed = m_unreadSharedMapIds.remove(mapId) > 0;
    if (m_pendingMapInvitations.remove(mapId)) emit sharedMapsChanged();
    m_knownSharedMapIds.insert(mapId);
    saveNotificationState();
    if (changed) emit unreadSharedMapsChanged();
}

bool ShareCoordinator::chooseServer(const QString &url) {
    return selectServer(url, true);
}

bool ShareCoordinator::selectServer(const QString &url, bool remember) {
    const QUrl address(normalizeShareServerUrl(url), QUrl::StrictMode);
    if (!address.isValid() || address.host().isEmpty() || !address.userInfo().isEmpty()
        || address.hasQuery() || address.hasFragment()
        || (address.scheme() != "https" && address.scheme() != "http")) return false;
    const QString normalized = address.toString(QUrl::StripTrailingSlash);
    const bool changed = address.adjusted(QUrl::StripTrailingSlash)
                         != QUrl(normalizeShareServerUrl(serverUrl())).adjusted(QUrl::StripTrailingSlash);
    if (changed && !m_mapId.isEmpty() && !disconnectSharing()) return false;
    if (changed) setAccountNotice({});
    if (remember) m_settings->setServerUrl(normalized);
    else m_settings->useDocumentServer(normalized);
    m_client->setBaseUrl(normalized);
    m_transport->setBaseUrl(normalized);
    if (changed) m_client->restoreLogin();
    emit serverChanged();
    emit recentSharedMapsChanged();
    return true;
}

void ShareCoordinator::signIn(const QString &name, const QString &password) {
    m_client->setBaseUrl(m_settings->serverUrl());
    setAccountNotice({});
    m_client->login(name, password);
}

void ShareCoordinator::cancelSignIn() {
    m_client->cancelLogin();
}

void ShareCoordinator::signOut() {
    m_lastQueuedHash.clear();
    m_debounce.stop();
    m_transport->leave();
    setAccountNotice({});
    m_client->signOut();
    m_invitationCode.clear();
    emit invitationCodeChanged();
    setShareStatus("Offline");
}

QString ShareCoordinator::currentMapTitle() const {
    if (!m_mapId.isEmpty()) {
        for (const auto &entry : m_client->mapSummaries()) {
            const auto summary = entry.toMap();
            if (summary.value("id") != m_mapId) continue;
            const auto name = plainShareTitle(summary.value("name").toString());
            if (!name.isEmpty() && name != m_mapId) return name;
        }
    }
    if (!m_engine->documentPath().isEmpty()) return m_engine->documentName();
    const auto root = plainShareTitle(m_engine->nodes().value(1).text).simplified();
    return root.isEmpty() ? m_engine->documentName() : root.left(120);
}

void ShareCoordinator::shareCurrentMap() {
    if (!m_mapId.isEmpty()) { emit operationSucceeded("share"); return; }
    m_client->createMap(m_engine->documentBytes(), currentMapTitle());
}

void ShareCoordinator::inviteOnMap(const QString &account, const QString &role) {
    if (m_mapId.isEmpty() || !canInvite()) {
        emit operationFailed("Only the owner can invite people to this map.");
        return;
    }
    if (account == displayName() || account == accountName()) {
        emit operationFailed("You already own this map. Enter someone else’s username.");
        return;
    }
    m_client->invite(m_mapId, account, role);
}

void ShareCoordinator::acceptInvite(const QString &token) {
    m_client->acceptInvite(token);
}

void ShareCoordinator::refreshSharedMaps() {
    if (!signedIn() || m_mapsLoading) return;
    m_mapsLoading = true;
    m_mapsError.clear();
    emit mapsStateChanged();
    m_client->maps();
}

void ShareCoordinator::refreshMembers() {
    if (!signedIn() || m_mapId.isEmpty() || m_accessRemoved) return;
    m_membersLoading = true;
    m_membersError.clear();
    emit membersChanged();
    m_client->members(m_mapId);
}

void ShareCoordinator::clearSharedMapNotification(const QString &mapId) {
    loadNotificationState();
    if (!m_unreadSharedMapIds.remove(mapId)) return;
    rememberReadInvitation(mapId);
    saveNotificationState();
    emit unreadSharedMapsChanged();
}

void ShareCoordinator::dismissSharedMapNotifications() {
    loadNotificationState();
    if (m_unreadSharedMapIds.isEmpty()) return;
    for (const auto &id : std::as_const(m_unreadSharedMapIds)) rememberReadInvitation(id);
    m_unreadSharedMapIds.clear();
    saveNotificationState();
    emit unreadSharedMapsChanged();
}

bool ShareCoordinator::joinSharedMapOnServer(const QString &url, const QString &mapId) {
    if (mapId.isEmpty() || !selectServer(url, false)) return false;
    joinSharedMap(mapId);
    return true;
}

void ShareCoordinator::cancelMapOpen() {
    // Only undo the temporary attachment to a pristine, empty window.
    if (!m_openingBlank || !m_engine->documentPath().isEmpty() || m_engine->hasUnsavedChanges()) return;
    disconnectSharing();
}

void ShareCoordinator::mapOpenFailed(const QString &message) {
    m_openTimeout.stop();
    setShareStatus(message);
    // Window hosts use the pending map ID to route the error to the right tab.
    emit operationFailed(message);
    cancelMapOpen();
}

void ShareCoordinator::joinSharedMap(const QString &mapId) {
    joinMap(mapId, {});
}

void ShareCoordinator::joinMap(const QString &mapId, const QString &invitedRole) {
    if (mapId.isEmpty()) return;
    m_openingBlank = canReplaceCurrentDocument() || m_openingBlank;
    if (!invitedRole.isEmpty()) m_role = invitedRole;
    else if (m_mapId != mapId) {
        m_role.clear();
        for (const auto &entry : sharedMaps()) {
            const auto summary = entry.toMap();
            if (summary.value("id") == mapId) {
                m_role = summary.value("role").toString();
                break;
            }
        }
    }
    attachMapId(mapId);
    if (m_openingBlank) m_openedFromServer = true;
    // A new window can be created before the device login has been restored.
    if (!signedIn()) {
        setShareStatus("Shared · offline");
        return;
    }
    markSharedMapRead(mapId);
    setShareStatus("Connecting");
    if (m_openingBlank) m_openTimeout.start();
    ensureSession();
    m_transport->setBaseUrl(m_settings->serverUrl());
    m_transport->join(mapId);
    m_client->fetchMapState(mapId);
}

bool ShareCoordinator::canReplaceCurrentDocument() const {
    return m_mapId.isEmpty() && m_engine->documentPath().isEmpty() && !m_engine->hasUnsavedChanges();
}

void ShareCoordinator::openSharedMap(const QString &mapId) {
    if (mapId.isEmpty()) return;
    if (mapId == m_mapId) { markSharedMapRead(mapId); return; }
    if (canReplaceCurrentDocument()) { joinSharedMap(mapId); return; }
    markSharedMapRead(mapId);
    emit sharedMapWindowRequested(m_settings->serverUrl(), mapId);
}

void ShareCoordinator::acceptInvitation(const QString &token) {
    m_acceptIntoNewWindow = !canReplaceCurrentDocument();
    m_client->acceptInvite(token);
}

bool ShareCoordinator::disconnectSharing() {
    if (m_mapId.isEmpty()) return true;
    const QString link = m_engine->documentPath() + QStringLiteral(".share");
    if (!m_engine->documentPath().isEmpty() && QFile::exists(link) && !QFile::remove(link)) {
        emit operationFailed("Couldn’t remove the sharing link. Check that the map’s folder is writable.");
        return false;
    }
    m_debounce.stop();
    m_transport->leave();
    m_presence.clear();
    emit presenceChanged();
    m_invitationCode.clear();
    emit invitationCodeChanged();
    m_openingBlank = false;
    m_openTimeout.stop();
    m_role.clear();
    attachMapId({});
    setShareStatus(signedIn() ? "Signed in" : "Offline");
    return true;
}

QString ShareCoordinator::deviceId() const { return m_deviceId; }

bool ShareCoordinator::attachMapId(const QString &mapId) {
    if (mapId != m_mapId) {
        if(m_live)captureLiveChanges();
        m_openedFromServer = false;
        m_liveReady = m_accessRemoved = false;
        m_captureFailed = false; m_deferredHello = {}; m_legacyRecoveryPath.clear(); m_lastQueuedHash.clear(); m_live=false; m_epoch.clear(); m_visible={}; m_baseline={}; m_applied.clear();
        if(m_session){delete m_session;m_session=nullptr;}
    }
    // The server attachment is valid even when a local sidecar cannot be saved.
    // Publish it first so invitations and the outbox are not gated on file permissions.
    m_mapId = mapId;
    emit mapChanged();
    if (mapId.isEmpty() || m_engine->documentPath().isEmpty()) {
        setLinkWarning({});
        return true;
    }
    const QString path = m_engine->documentPath() + QStringLiteral(".share");
    QSaveFile file(path);
    const QByteArray payload = QJsonDocument(QJsonObject{{"serverUrl", m_settings->serverUrl()},
                                                         {"mapId", mapId},
                                                         {"role", m_role},
                                                         {"account", m_client->accountName()}})
                                   .toJson(QJsonDocument::Compact);
    const bool saved = file.open(QIODevice::WriteOnly) && file.write(payload) == payload.size() && file.commit();
    setLinkWarning(saved ? QString() : QStringLiteral("This map is shared, but its link couldn’t be saved beside the file. Reopen it from Shared maps."));
    return saved;
}

void ShareCoordinator::adoptAttachedMap() {
    if (m_engine->documentPath().isEmpty()) return;
    const QString path = m_engine->documentPath() + QStringLiteral(".share");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return;
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    if (object.value("mapId").toString().isEmpty()) return;
    const QString savedServer = object.value("serverUrl").toString();
    if (!savedServer.isEmpty() && savedServer != serverUrl()) {
        // Select the saved server without erasing credentials for the old one.
        m_settings->useDocumentServer(savedServer);
        m_client->setBaseUrl(savedServer);
        m_transport->setBaseUrl(savedServer);
        emit serverChanged();
        QTimer::singleShot(0, m_client, [client = m_client] { client->restoreLogin(); });
    }
    m_mapId = object.value("mapId").toString();
    m_role = object.value("role").toString();
    emit mapChanged();
}

void ShareCoordinator::ensureSession() {
    if (m_session || m_mapId.isEmpty()) return;
    m_session = new CollaborationSession(this);
    const QString scope=QString::fromLatin1(QCryptographicHash::hash((serverUrl()+"\n"+m_client->accountName()).toUtf8(),QCryptographicHash::Sha256).toHex());
    if(!m_session->openOffline(scope, DocumentSession::defaultDirectory(), m_mapId, m_role)) {delete m_session;m_session=nullptr;return;}
    m_deviceCounter=m_session->nextCounter()-1;
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Mindarchy", "Mindarchy");const QString key="collaboration/devices/"+scope+"/"+m_mapId;
    m_deviceId=settings.value(key).toString();if(m_deviceId.isEmpty()){m_deviceId=QUuid::createUuid().toString(QUuid::WithoutBraces);settings.setValue(key,m_deviceId);settings.sync();}
    m_transport->setDeviceId(m_deviceId);
    const auto saved=QJsonDocument::fromJson(m_session->accepted()).object();
    if(saved["liveProtocol"].toInt()==2){m_live=true;m_baseline=saved["canonical"].toObject();}
    m_visible=LiveOperations::normalize(m_engine->documentBytes());
    recoverLegacySnapshots();
}

void ShareCoordinator::wireCookie() {
    const auto updateCookie = [this] {
        const QUrl url(m_settings->serverUrl().startsWith("http") ? m_settings->serverUrl()
                                                                  : QStringLiteral("https://") + m_settings->serverUrl());
        const auto cookies = m_client->cookieJar()->cookiesForUrl(url);
        for (const QNetworkCookie &cookie : cookies) {
            if (cookie.name() != QByteArrayLiteral("AuthSession")) continue;
            m_transport->setSessionCookie(QString::fromUtf8(cookie.value()));
            return;
        }
        m_transport->setSessionCookie(QString());
    };
    connect(m_client, &ShareClient::signedInChanged, this, updateCookie);
    connect(m_client, &ShareClient::sessionRenewed, this, updateCookie);
}

void ShareCoordinator::handleSignedIn() {
    if (signedIn()) {
        setAccountNotice({});
        emit operationSucceeded("signin");
    }
    setShareStatus(m_client->signedIn() ? "Online" : "Offline");
    if (!signedIn()) {
        m_openTimeout.stop();
        m_liveReady = false;
        m_transport->disconnectAccountEvents();
        m_notificationScope.clear();
        m_knownSharedMapIds.clear();
        m_pendingMapInvitations.clear();
        m_invitationExpiry.stop();
        m_readInvitationIds.clear();
        m_unreadSharedMapIds.clear();
        m_members.clear();
        m_membersError.clear();
        m_membersLoading = false;
        emit membersChanged();
        emit sharedMapsChanged();
        emit unreadSharedMapsChanged();
        m_debounce.stop();
        m_transport->leave();
        if (m_session) { m_session->deleteLater(); m_session = nullptr; }
        m_invitationCode.clear();
        emit invitationCodeChanged();
        m_presence.clear();
        emit presenceChanged();
    } else {
        loadNotificationState();
        // A newly opened Welcome window missed any earlier socket delivery.
        for (const auto *peer : shareCoordinators) {
            if (peer == this || !peer->signedIn() || peer->m_notificationScope != m_notificationScope) continue;
            m_pendingMapInvitations = peer->m_pendingMapInvitations;
            break;
        }
        if (!m_pendingMapInvitations.isEmpty()) {
            scheduleInvitationExpiry();
            emit sharedMapsChanged();
            emit unreadSharedMapsChanged();
        }
        const QByteArray serverHash = QCryptographicHash::hash(serverUrl().toUtf8(), QCryptographicHash::Sha256).toHex();
        QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Mindarchy", "Mindarchy");
        settings.setValue(QStringLiteral("sharing/recentSharedMapsLastAccount/%1").arg(QString::fromLatin1(serverHash)), accountName());
        settings.sync();
        m_transport->setBaseUrl(serverUrl());
        m_transport->connectAccountEvents(m_notificationDeviceId);
        ensureSession();
        refreshSharedMaps();
    }
    if (m_client->signedIn() && !m_mapId.isEmpty()) {
        markSharedMapRead(m_mapId);
        setShareStatus("Connecting");
        if (m_openingBlank) m_openTimeout.start();
        m_transport->setBaseUrl(m_settings->serverUrl());
        m_transport->join(m_mapId);
        m_client->fetchMapState(m_mapId);
    }
    emit signedInChanged();
    emit recentSharedMapsChanged();
    refreshMembers();
}

void ShareCoordinator::handleMapCreated(const QString &mapId) {
    if (mapId.isEmpty()) {
        emit operationFailed("The server did not return a shared map ID. Please try again.");
        return;
    }
    m_role = "owner";
    markSharedMapRead(mapId);
    setShareStatus("Connecting");
    attachMapId(mapId);
    m_client->upsertMapSummary({{"id", mapId}, {"name", currentMapTitle()}, {"owner", displayName()},
                                {"ownerId", accountName()}, {"role", m_role}});
    ensureSession();
    m_transport->setBaseUrl(m_settings->serverUrl());
    m_transport->join(mapId);
    emit operationSucceeded("share");
}

void ShareCoordinator::handleInviteAccepted(const QString &mapId, const QString &role) {
    markSharedMapRead(mapId);
    // The server skips this device when announcing our own acceptance.
    for (auto *peer : shareCoordinators)
        if (peer != this && peer->signedIn() && peer->m_notificationScope == m_notificationScope)
            peer->refreshSharedMaps();
    emit operationSucceeded("join");
    const bool separateWindow = m_acceptIntoNewWindow && mapId != m_mapId;
    m_acceptIntoNewWindow = false;
    if (separateWindow) {
        refreshSharedMaps();
        emit sharedMapWindowRequested(m_settings->serverUrl(), mapId);
        return;
    }
    joinMap(mapId, role);
    refreshSharedMaps();
}

void ShareCoordinator::handleMapsReady() {
    m_mapsLoading = false;
    m_mapsError.clear();
    emit mapsStateChanged();
    if (!signedIn()) {
        emit sharedMapsChanged();
        return;
    }
    loadNotificationState();
    QSet<QString> currentIds;
    for (const QVariant &entry : sharedMaps()) {
        const QString id = entry.toMap().value("id").toString();
        if (!id.isEmpty()) {
            currentIds.insert(id);
            m_pendingMapInvitations.remove(id);
            if (id == m_mapId) {
                const auto title = entry.toMap().value("name").toString();
                if (!title.isEmpty() && title != id) m_engine->setSharedDocumentName(title);
            }
        }
    }
    for (auto it = m_pendingMapInvitations.cbegin(); it != m_pendingMapInvitations.cend(); ++it)
        currentIds.insert(it.key());
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Mindarchy", "Mindarchy");
    const QString initializedKey = m_notificationScope + "/initialized";
    bool unreadChanged = false;
    if (!settings.value(initializedKey, false).toBool()) {
        m_knownSharedMapIds = currentIds;
        settings.setValue(initializedKey, true);
    } else {
        for (const QString &id : currentIds) {
            if (!m_knownSharedMapIds.contains(id)) {
                m_unreadSharedMapIds.insert(id);
                unreadChanged = true;
            }
            m_knownSharedMapIds.insert(id);
        }
    }
    for (auto it = m_unreadSharedMapIds.begin(); it != m_unreadSharedMapIds.end();) {
        if (!currentIds.contains(*it)) { it = m_unreadSharedMapIds.erase(it); unreadChanged = true; }
        else ++it;
    }
    saveNotificationState();
    emit sharedMapsChanged();
    if (unreadChanged) emit unreadSharedMapsChanged();
}

void ShareCoordinator::handleSharedMapEvent(const QJsonObject &event) {
    if (!signedIn()) return;
    const QString type = event.value("type").toString();
    if (type == QStringLiteral("ready")) {
        reconcileInvitations(event.value("invitationIds"));
        return;
    }
    const QString mapId = event.value("mapId").toString();
    if (mapId.isEmpty()) return;
    if (type == QStringLiteral("map_invitation")) {
        const QString token = event.value("token").toString();
        const auto expiry = event.value("expiresAt").toInteger();
        if (token.isEmpty() || (expiry > 0 && expiry <= QDateTime::currentSecsSinceEpoch())) return;
        const auto fingerprint = invitationFingerprint(event.value("invitationId").toString());
        const auto previous = m_pendingMapInvitations.value(mapId);
        if (previous.value("inviteToken") == token ||
            (!fingerprint.isEmpty() && previous.value("fingerprint") == fingerprint)) return;
        const auto title = plainShareTitle(event.value("name").toString());
        QVariantMap invitation{{"id", mapId},
                               {"name", title.isEmpty() ? mapId : title},
                               {"owner", event.value("ownerName").toString()},
                               {"ownerId", event.value("owner").toString()},
                               {"role", event.value("role").toString()},
                               {"expiresAt", expiry}, {"fingerprint", fingerprint},
                               {"inviteToken", token}};
        m_readInvitationIds.remove(previous.value("fingerprint").toString());
        m_pendingMapInvitations.insert(mapId, invitation);
        m_knownSharedMapIds.insert(mapId);
        if (m_readInvitationIds.contains(fingerprint)) m_unreadSharedMapIds.remove(mapId);
        else m_unreadSharedMapIds.insert(mapId);
        saveNotificationState();
        emit sharedMapsChanged();
        emit unreadSharedMapsChanged();
        return;
    }
    if (type != QStringLiteral("shared_map")) return;
    m_pendingMapInvitations.remove(mapId);
    QVariantMap summary{{"id", mapId},
                        {"name", event.value("name").toString().isEmpty()
                                     ? mapId : event.value("name").toString()},
                        {"owner", event.value("ownerName").toString()},
                        {"ownerId", event.value("owner").toString()},
                        {"role", event.value("role").toString()}};
    const bool unreadChanged = !m_unreadSharedMapIds.contains(mapId);
    m_knownSharedMapIds.insert(mapId);
    m_unreadSharedMapIds.insert(mapId);
    saveNotificationState();
    if (unreadChanged) emit unreadSharedMapsChanged();
    m_client->upsertMapSummary(summary);
    if (mapId == m_mapId) markSharedMapRead(mapId);
}

void ShareCoordinator::handleMapStateReady(const QString &mapId, const QByteArray &state, quint64 seq) {
    if (mapId != m_mapId || m_live || m_accessRemoved) return;
    if (m_transport->protocol() == 0 && (m_debounce.isActive() || (!m_visible.isEmpty() && m_visible != LiveOperations::normalize(m_engine->documentBytes())))) return;
    if (!applyRemote(state, seq, m_deviceCounter + 1)) return;
    m_openingBlank = false;
    m_openTimeout.stop();
    recordRecentSharedMap(mapId);
    emit sharedMapOpened(mapId, m_engine->nodes().value(1).text);
}

bool ShareCoordinator::applyRemote(const QByteArray &state, quint64 seq, quint64 nextCounter) {
    m_bridge->beginRemoteApply();
    const bool loaded = m_engine->loadDocumentBytes(state, m_engine->documentPath());
    m_bridge->endRemoteApply();
    if (!loaded) {
        mapOpenFailed("Could not open the shared map");
        return false;
    }
    m_visible = LiveOperations::normalize(m_engine->documentBytes());
    m_lastQueuedHash = QString::fromLatin1(QCryptographicHash::hash(m_engine->documentBytes(), QCryptographicHash::Sha256).toHex());
    if (m_session) m_session->saveLocal(state, seq, nextCounter);
    return true;
}

void ShareCoordinator::handleJoined(const QString &mapId, const QString &role) {
    if (mapId != m_mapId || m_mapId.isEmpty()) return;
    // The transport emits joined even if applying the preceding hello failed.
    // A failed handshake must never replace a useful error with "Saved".
    if (m_live && m_transport->protocol() == 1) { setShareStatus("This map requires a Live v2 server"); return; }
    if (m_live && !m_liveReady) return;
    if (m_accessRemoved || (!role.isEmpty() && m_role != role)) {
        m_accessRemoved = false;
        if (!role.isEmpty()) m_role = role;
        emit mapChanged();
        refreshMembers();
    }
    ensureSession();
    drainOutbox();
    setShareStatus(m_live ? liveStatus() : "Live");
}

void ShareCoordinator::drainOutbox() {
    if (!m_session || m_engine->viewOnly()) return;
    const auto pending = m_session->pendingForSubmit();
    for (const auto &row : pending) {
        const auto payload=QJsonDocument::fromJson(row.changes).object();
        if(payload["version"].toInt()==2 && payload.contains("ops")) {if(m_live)m_transport->submitEdit(row.changes,row.hash);continue;}
        if(m_live)continue; // Preserve legacy snapshots without interpreting them as operations.
        m_submitAttempts = 1;
        submitPayload(row.counter, row.hash, row.changes);
    }
}

void ShareCoordinator::submitPayload(quint64 counter, const QString &hash, const QByteArray &changes) {
    m_lastSubmitCounter = counter;
    m_lastSubmitHash = hash;
    m_lastSubmitChanges = changes;
    m_transport->submit(counter, hash, changes);
}

void ShareCoordinator::handleCommitted(quint64 seq, const QString &deviceId, quint64 counter,
                                       const QString &hash, const QByteArray &state, const QString &sender) {
    if(m_live)return;
    Q_UNUSED(hash);
    Q_UNUSED(sender);
    if (deviceId == m_deviceId) {
        if (m_session) m_session->clearPendingByCounter(m_mapId, counter);
        m_pendingHash.clear();
        m_pendingChanges.clear();
        m_lastSubmitCounter = 0;
        m_lastSubmitHash.clear();
        m_lastSubmitChanges.clear();
        m_submitAttempts = 0;
        setShareStatus("Live");
        return;
    }
    applyRemote(state, seq, counter + 1);
}

void ShareCoordinator::handlePresence(const QVariantList &accounts) {
    if (accounts == m_presence) return;
    const bool joined = std::any_of(accounts.cbegin(), accounts.cend(), [this](const QVariant &entry) {
        return entry.toMap().value("id") != accountName() && !m_presence.contains(entry);
    });
    m_presence = accounts;
    emit presenceChanged();
    // A newly accepted invitation should turn into a member while the sheet
    // stays open. Heartbeats with the same roster require no new request.
    if (joined && canInvite()) refreshMembers();
}

void ShareCoordinator::handleTransportConnected() {
    m_liveReady = false;
    if (m_mapId.isEmpty() || !signedIn()) return;
    if (m_transport->connected()) {
        setShareStatus("Connecting");
        return;
    }
    m_presence.clear();
    emit presenceChanged();
    if (!m_captureFailed && !m_accessRemoved && m_legacyRecoveryPath.isEmpty())
        setShareStatus("Offline · reconnecting");
}

void ShareCoordinator::handleRejected(const QString &code) {
    if (code == "access_revoked") {
        m_accessRemoved = true;
        m_debounce.stop();
        if (m_session) m_session->markAccessRemoved();
        m_transport->leave();
        m_presence.clear();
        m_members.clear();
        m_membersLoading = false;
        m_membersError.clear();
        emit membersChanged();
        emit presenceChanged();
        emit mapChanged();
        if (m_openingBlank) mapOpenFailed("You no longer have access to this map.");
        else setShareStatus("Access removed · local changes retained");
        return;
    }
    if(m_live) {
        static const QHash<QString,QString> reasons{{"storage_unavailable","server storage unavailable"},{"quota_exceeded","server storage is full"},
            {"invalid_message","server rejected an update"},{"upgrade_required","update Mindarchy to sync"}};
        if(reasons.contains(code)) {setShareStatus("Changes saved on this device · "+reasons.value(code));return;}
    }
    if (code == QStringLiteral("counter_reuse")) {
        if (m_lastSubmitCounter == 0) return;
        if (m_session) m_session->clearPendingByCounter(m_mapId, m_lastSubmitCounter);
        if (m_submitAttempts >= 2) {
            m_lastSubmitCounter = 0;
            m_lastSubmitHash.clear();
            m_lastSubmitChanges.clear();
            setShareStatus("Sync error (counter_reuse)");
            return;
        }
        ++m_submitAttempts;
        ++m_deviceCounter;
        m_pendingHash = m_lastSubmitHash;
        m_pendingChanges = m_lastSubmitChanges;
        if (!m_session || !m_session->queueChange(m_deviceCounter, m_pendingHash, m_pendingChanges)) {
            setShareStatus("Could not save changes for synchronization");
            emit operationFailed(shareStatus());
            return;
        }
        m_lastQueuedHash = m_pendingHash;
        submitPayload(m_deviceCounter, m_pendingHash, m_pendingChanges);
        return;
    }
    if (code == QStringLiteral("resync_required")) {
        if(m_live){m_transport->leave();m_transport->join(m_mapId);return;}
        m_client->fetchMapState(m_mapId);
    }
}

void ShareCoordinator::setLinkWarning(const QString &message) {
    if (m_linkWarning == message) return;
    m_linkWarning = message;
    emit linkWarningChanged();
}

void ShareCoordinator::setAccountNotice(const QString &message) {
    if (m_accountNotice == message) return;
    m_accountNotice = message;
    emit accountNoticeChanged();
}

void ShareCoordinator::setShareStatus(const QString &status) {
    if (m_shareStatus == status) return;
    m_shareStatus = status;
    emit shareStatusChanged();
}

bool ShareCoordinator::captureLiveChanges() {
    if (m_engine->viewOnly() || m_accessRemoved) return true;
    if (!m_live || !m_session)
        return false;
    const auto current = LiveOperations::normalize(m_engine->documentBytes());
    const auto operations = LiveOperations::diff(m_visible, current);
    if (operations.isEmpty()) {
        m_captureFailed = false;
        return true;
    }
    const QByteArray payload = QJsonDocument(QJsonObject{{"version", 2},
                                                         {"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                                                         {"ops", operations}})
                                   .toJson(QJsonDocument::Compact);
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex());
    if (!m_session->queueChange(++m_deviceCounter, hash, payload)) {
        m_captureFailed = true;
        setShareStatus("Could not save changes for synchronization");
        return false;
    }
    m_captureFailed = false;
    m_visible = current;
    m_transport->submitEdit(payload, hash);
    setShareStatus(m_transport->connected() ? liveStatus() : "Offline · changes saved locally");
    return true;
}
void ShareCoordinator::handleLiveMessage(const QJsonObject &message) {
    const QString type = message["type"].toString();
    if (m_mapId.isEmpty() || message["mapId"].toString(m_mapId) != m_mapId) return;
    if (type == "hello") m_liveReady = false;
    // The transport delivers the snapshot before joined(). Respect the server's
    // role before considering any queued edits from an earlier connection.
    const QString role = message["role"].toString();
    if (type == "hello" && !role.isEmpty() && role != m_role) {
        m_role = role;
        emit mapChanged();
    }
    const QString epoch = message["epoch"].toString();
    const quint64 revision = message["revision"].toInteger();
    ensureSession();
    m_live = true;
    if (!m_session) {
        mapOpenFailed("Couldn’t save changes on this device. Check your available disk space.");
        return;
    }
    // A live state may only replace the editor after every local edit is durable
    // in the outbox. Leave the baseline and revision untouched on storage failure.
    if (!captureLiveChanges()) {
        if (type == "hello") m_deferredHello = message;
        return;
    }
    // Storage may recover on a later applied/durable frame. Retain the original
    // handshake so that recovery does not depend on the server sending it twice.
    // Adopt only its negotiation metadata; the current frame supplies newer state.
    if (type != "hello" && !m_deferredHello.isEmpty()) {
        m_epoch = m_deferredHello["epoch"].toString();
        m_revision = m_deferredHello["revision"].toInteger();
        m_applied.clear();
        for (auto id : m_deferredHello["appliedIds"].toArray())
            m_applied.insert(id.toString());
    }
    m_deferredHello = {};
    if (type != "hello" && (epoch != m_epoch || revision < m_revision)) {
        // Historical retry acknowledgements still prove durability, but never replace current state.
        if (type == "durable")
            for (auto v : message["receipts"].toArray()) {
                auto r = v.toObject();
                if (r["account"].toString() == accountName())
                    m_session->clearOperation(r["id"].toString(), r["hash"].toString());
            }
        setShareStatus(liveStatus());
        return;
    }
    m_debounce.stop();
    if (type == "hello") recoverLegacySnapshots();
    if (type == "hello") {
        m_epoch = epoch;
        m_applied.clear();
        for (auto id : message["appliedIds"].toArray())
            m_applied.insert(id.toString());
    }
    if (type == "applied" && message["accountId"].toString() == accountName())
        m_applied.insert(message["opId"].toString());
    if (type == "durable")
        for (auto v : message["receipts"].toArray()) {
            auto r = v.toObject();
            if (r["account"].toString() == accountName())
                m_session->clearOperation(r["id"].toString(), r["hash"].toString());
        }
    const auto state = QJsonDocument::fromJson(QByteArray::fromBase64(message["state"].toString().toLatin1())).object();
    if (!state.contains("nodes") || !state.contains("props")) {
        if (type == "hello") {
            mapOpenFailed("Invalid shared document");
        }
        return;
    }
    m_baseline = state;
    m_revision = revision;
    auto overlay = m_baseline;
    const auto pending = m_session->pendingForSubmit();
    for (const auto &row : pending) {
        if (m_engine->viewOnly()) break;
        auto p = QJsonDocument::fromJson(row.changes).object();
        if (p["version"].toInt() != 2 || !p.contains("ops") || m_applied.contains(p["id"].toString()))
            continue;
        QString error;
        if (!LiveOperations::apply(overlay, p["ops"].toArray(), &error)) {
            setShareStatus("Synchronization needs attention: " + error);
            return;
        }
    }
    const auto bytes = LiveOperations::project(overlay);
    m_bridge->beginRemoteApply();
    const auto remoteOperations = LiveOperations::diff(m_visible, overlay);
    // An applied edit remains dirty until a matching durable receipt removes
    // it from the outbox. Starting sharing on a local draft never saves it.
    const bool savedOnServer = m_openedFromServer && pending.isEmpty() && m_legacyRecoveryPath.isEmpty();
    bool loaded = m_engine->applyRemoteDocumentBytes(bytes, [remoteOperations](const QByteArray &history) {
        auto canonical = LiveOperations::normalize(history);
        if (!LiveOperations::apply(canonical, remoteOperations))
            return QByteArray();
        return LiveOperations::project(canonical);
    });
    if (loaded && savedOnServer) m_engine->acknowledgeSharedSave();
    m_bridge->endRemoteApply();
    if (!loaded) {
        mapOpenFailed("Invalid shared document");
        return;
    }
    m_visible = LiveOperations::normalize(m_engine->documentBytes());
    m_session->saveLocal(
        QJsonDocument(QJsonObject{{"liveProtocol", 2}, {"canonical", m_baseline}}).toJson(QJsonDocument::Compact),
        message["seq"].toInteger(), m_deviceCounter + 1);
    if (type == "hello") {
        m_openingBlank = false;
        m_openTimeout.stop();
        m_liveReady = true;
        recordRecentSharedMap(m_mapId);
        emit sharedMapOpened(m_mapId, m_engine->nodes().value(1).text);
    }
    setShareStatus(liveStatus());
}

QString ShareCoordinator::liveStatus() const {
    if (m_captureFailed) return "Could not save changes for synchronization";
    if (!m_legacyRecoveryPath.isEmpty())
        return "Older offline edits need recovery: " + m_legacyRecoveryPath;
    if (!m_session || m_session->pendingForSubmit().isEmpty()) return "Saved";
    return m_engine->viewOnly() ? "You can only view this map. Earlier edits are saved locally." : "Live · saving";
}

void ShareCoordinator::recoverLegacySnapshots() {
    if (!m_session)
        return;
    auto rows = m_session->pendingForSubmit();
    // The previous client used account-only storage. Never submit those snapshots
    // into a new server scope: export them for explicit recovery and leave originals.
    const QString oldDatabase =
        QDir(DocumentSession::defaultDirectory()).filePath(accountName() + "/collaboration.sqlite");
    if (QFile::exists(oldDatabase)) {
        CollaborationLocalStore oldStore(accountName(), DocumentSession::defaultDirectory());
        if (oldStore.open())
            rows.append(oldStore.pending(m_mapId));
    }
    for (const auto &row : rows) {
        const auto document = QJsonDocument::fromJson(row.changes).object();
        if (!document.value("nodes").isArray())
            continue;
        const QString digest =
            QString::fromLatin1(QCryptographicHash::hash(row.changes, QCryptographicHash::Sha256).toHex());
        const QString directory = QDir(DocumentSession::defaultDirectory()).filePath("Recovered offline maps");
        if (!QDir().mkpath(directory))
            continue;
        const QString path = QDir(directory).filePath("offline-" + digest + ".omm");
        if (!QFile::exists(path)) {
            QSaveFile file(path);
            if (!file.open(QIODevice::WriteOnly) || file.write(row.changes) != row.changes.size() || !file.commit())
                continue;
        }
        m_legacyRecoveryPath = directory;
    }
}
