#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QSet>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

class Engine;
class ShareClient;
class ShareTransport;
class ShareSettings;
class CollaborationEngineBridge;
class CollaborationSession;

class ShareCoordinator : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool rememberedLogin READ rememberedLogin NOTIFY rememberedLoginChanged)
    Q_PROPERTY(bool reconnecting READ reconnecting NOTIFY reconnectingChanged)
    Q_PROPERTY(bool canInvite READ canInvite NOTIFY mapChanged)
    Q_PROPERTY(bool accessRemoved READ accessRemoved NOTIFY mapChanged)
    Q_PROPERTY(QString role READ role NOTIFY mapChanged)
    Q_PROPERTY(QString linkWarning READ linkWarning NOTIFY linkWarningChanged)
    Q_PROPERTY(QString accountNotice READ accountNotice NOTIFY accountNoticeChanged)
    Q_PROPERTY(QVariantList pendingInvitations READ pendingInvitations NOTIFY sharedMapsChanged)
    Q_PROPERTY(bool mapsLoading READ mapsLoading NOTIFY mapsStateChanged)
    Q_PROPERTY(QString mapsError READ mapsError NOTIFY mapsStateChanged)
    Q_PROPERTY(bool membersLoading READ membersLoading NOTIFY membersChanged)
    Q_PROPERTY(QString membersError READ membersError NOTIFY membersChanged)
    Q_PROPERTY(QString invitationCode READ invitationCode NOTIFY invitationCodeChanged)
    Q_PROPERTY(bool automaticInvitationDelivery READ automaticInvitationDelivery NOTIFY invitationCodeChanged)
    Q_PROPERTY(QString serverUrl READ serverUrl NOTIFY serverChanged)
    Q_PROPERTY(QStringList presets READ presets CONSTANT)
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY signedInChanged)
    Q_PROPERTY(QString accountName READ accountName NOTIFY signedInChanged)
    Q_PROPERTY(QString displayName READ displayName NOTIFY signedInChanged)
    Q_PROPERTY(QVariantList members READ members NOTIFY membersChanged)
    Q_PROPERTY(QString shareStatus READ shareStatus NOTIFY shareStatusChanged)
    Q_PROPERTY(QVariantList presence READ presence NOTIFY presenceChanged)
    Q_PROPERTY(QString mapId READ mapId NOTIFY mapChanged)
    Q_PROPERTY(QVariantList sharedMaps READ sharedMaps NOTIFY sharedMapsChanged)
    Q_PROPERTY(QVariantList recentSharedMaps READ recentSharedMaps NOTIFY recentSharedMapsChanged)
    Q_PROPERTY(QVariantList unreadSharedMaps READ unreadSharedMaps NOTIFY unreadSharedMapsChanged)
public:
    explicit ShareCoordinator(Engine *engine, QObject *parent = nullptr);
    ShareCoordinator(Engine *engine, ShareClient *client, ShareTransport *transport,
                     ShareSettings *settings, QObject *parent = nullptr);
    ~ShareCoordinator() override;

    bool rememberedLogin() const;
    bool reconnecting() const;
    bool canInvite() const { return m_role == "owner" && !m_accessRemoved; }
    bool accessRemoved() const { return m_accessRemoved; }
    QString role() const { return m_role; }
    QString linkWarning() const { return m_linkWarning; }
    QString accountNotice() const { return m_accountNotice; }
    QVariantList pendingInvitations() const;
    bool mapsLoading() const { return m_mapsLoading; }
    QString mapsError() const { return m_mapsError; }
    bool membersLoading() const { return m_membersLoading; }
    QString membersError() const { return m_membersError; }
    QString invitationCode() const { return m_invitationCode; }
    bool automaticInvitationDelivery() const { return !m_invitationCode.isEmpty() && m_automaticInvitationDelivery; }
    QString serverUrl() const;
    QStringList presets() const;
    bool signedIn() const;
    QString accountName() const;
    QString displayName() const;
    QVariantList members() const { return m_members; }
    QString shareStatus() const;
    QVariantList presence() const;
    QString mapId() const;
    QVariantList sharedMaps() const;
    QVariantList recentSharedMaps() const;
    QVariantList unreadSharedMaps() const;

    Q_INVOKABLE bool chooseServer(const QString &url);
    Q_INVOKABLE void signIn(const QString &name, const QString &password);
    Q_INVOKABLE void cancelSignIn();
    Q_INVOKABLE void signOut();
    Q_INVOKABLE QString currentMapTitle() const;
    Q_INVOKABLE void shareCurrentMap();
    Q_INVOKABLE void inviteOnMap(const QString &account, const QString &role);
    Q_INVOKABLE void acceptInvite(const QString &token);
    bool joinSharedMapOnServer(const QString &serverUrl, const QString &mapId);
    Q_INVOKABLE void cancelMapOpen();
    Q_INVOKABLE void joinSharedMap(const QString &mapId);
    // User-facing entry points: they join in place only when that cannot
    // discard local work, and otherwise ask the host for a separate window.
    Q_INVOKABLE void openSharedMap(const QString &mapId);
    Q_INVOKABLE void acceptInvitation(const QString &token);
    Q_INVOKABLE bool canReplaceCurrentDocument() const;
    Q_INVOKABLE bool disconnectSharing();
    Q_INVOKABLE void refreshSharedMaps();
    Q_INVOKABLE void refreshMembers();
    Q_INVOKABLE void clearSharedMapNotification(const QString &mapId);
    Q_INVOKABLE void dismissSharedMapNotifications();

    QString deviceId() const;
    bool attachMapId(const QString &mapId);
    void handleMapStateReadyForTest(const QString &mapId, const QByteArray &state, quint64 seq) {
        handleMapStateReady(mapId, state, seq);
    }

signals:
    void rememberedLoginChanged();
    void reconnectingChanged();
    void invitationCodeChanged();
    void mapsStateChanged();
    void linkWarningChanged();
    void accountNoticeChanged();
    void operationSucceeded(const QString &action);
    void operationFailed(const QString &message);
    void serverChanged();
    void signedInChanged();
    void shareStatusChanged();
    void presenceChanged();
    void mapChanged();
    void sharedMapsChanged();
    void recentSharedMapsChanged();
    void sharedMapOpened(const QString &mapId, const QString &title);
    void unreadSharedMapsChanged();
    void sharedMapWindowRequested(const QString &serverUrl, const QString &mapId);
    void membersChanged();

private:
    bool selectServer(const QString &url, bool remember);
    void setLinkWarning(const QString &message);
    void mapOpenFailed(const QString &message);
    void joinMap(const QString &mapId, const QString &invitedRole);
    void ensureSession();
    bool captureLiveChanges();
    bool m_captureFailed = false;
    QJsonObject m_deferredHello;
    void recoverLegacySnapshots();
    QString liveStatus() const;
    QString m_legacyRecoveryPath;
    void handleLiveMessage(const QJsonObject &message);
    bool m_live = false;
    bool m_liveReady = false;
    bool m_accessRemoved = false;
    bool m_acceptIntoNewWindow = false;
    bool m_openingBlank = false;
    bool m_openedFromServer = false;
    QString m_epoch;
    quint64 m_revision = 0;
    QJsonObject m_baseline, m_visible;
    QSet<QString> m_applied;
    void wireCookie();
    void handleSignedIn();
    void handleMapCreated(const QString &mapId);
    void handleInviteAccepted(const QString &mapId, const QString &role);
    void handleMapsReady();
    void handleSharedMapEvent(const QJsonObject &event);
    void reconcileInvitations(const QJsonValue &activeIds = {});
    void scheduleInvitationExpiry();
    void rememberReadInvitation(const QString &mapId);
    QString notificationSettingsKey() const;
    QString recentSharedMapsAccountName() const;
    QString recentSharedMapsSettingsKey() const;
    void recordRecentSharedMap(const QString &mapId);
    void loadNotificationState();
    void saveNotificationState();
    void markSharedMapRead(const QString &mapId);
    void handleMapStateReady(const QString &mapId, const QByteArray &state, quint64 seq);
    void handleJoined(const QString &mapId, const QString &role);
    void handleCommitted(quint64 seq, const QString &deviceId, quint64 counter,
                         const QString &hash, const QByteArray &state, const QString &sender);
    void handlePresence(const QVariantList &accounts);
    void handleTransportConnected();
    void handleRejected(const QString &code);
    bool applyRemote(const QByteArray &state, quint64 seq, quint64 nextCounter);
    void drainOutbox();
    void submitPayload(quint64 counter, const QString &hash, const QByteArray &changes);
    void adoptAttachedMap();
    void setAccountNotice(const QString &message);
    void setShareStatus(const QString &status);

    Engine *m_engine = nullptr;
    ShareClient *m_client = nullptr;
    ShareTransport *m_transport = nullptr;
    ShareSettings *m_settings = nullptr;
    CollaborationEngineBridge *m_bridge = nullptr;
    CollaborationSession *m_session = nullptr;
    QVariantList m_presence;
    QVariantList m_members;
    QString m_accountNotice;
    QString m_linkWarning;
    QString m_mapsError;
    bool m_mapsLoading = false;
    QString m_membersError;
    bool m_membersLoading = false;
    QString m_membersMapId;
    QTimer m_debounce;
    QTimer m_openTimeout;
    QTimer m_invitationExpiry;
    QString m_invitationCode;
    bool m_automaticInvitationDelivery = false;
    QString m_mapId;
    QString m_role;
    QString m_deviceId;
    QString m_notificationDeviceId;
    QString m_shareStatus = "Offline";
    QString m_notificationScope;
    QSet<QString> m_knownSharedMapIds;
    QSet<QString> m_unreadSharedMapIds;
    QSet<QString> m_readInvitationIds;
    QHash<QString, QVariantMap> m_pendingMapInvitations;
    quint64 m_deviceCounter = 0;
    QString m_pendingHash;
    QString m_lastQueuedHash;
    QByteArray m_pendingChanges;
    quint64 m_lastSubmitCounter = 0;
    QString m_lastSubmitHash;
    QByteArray m_lastSubmitChanges;
    int m_submitAttempts = 0;
};
