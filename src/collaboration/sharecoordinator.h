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
    Q_PROPERTY(QString invitationCode READ invitationCode NOTIFY invitationCodeChanged)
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
    bool canInvite() const { return m_role == "owner"; }
    QString invitationCode() const { return m_invitationCode; }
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

    Q_INVOKABLE void chooseServer(const QString &url);
    Q_INVOKABLE void signIn(const QString &name, const QString &password);
    Q_INVOKABLE void signOut();
    Q_INVOKABLE void shareCurrentMap();
    Q_INVOKABLE void inviteOnMap(const QString &account, const QString &role);
    Q_INVOKABLE void acceptInvite(const QString &token);
    Q_INVOKABLE void joinSharedMap(const QString &mapId);
    // User-facing entry points: they join in place only when that cannot
    // discard local work, and otherwise ask the host for a separate window.
    Q_INVOKABLE void openSharedMap(const QString &mapId);
    Q_INVOKABLE void acceptInvitation(const QString &token);
    Q_INVOKABLE bool canReplaceCurrentDocument() const;
    Q_INVOKABLE void disconnectSharing();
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
    void ensureSession();
    bool captureLiveChanges();
    bool m_captureFailed = false;
    QJsonObject m_deferredHello;
    void recoverLegacySnapshots();
    QString liveStatus() const;
    QString m_legacyRecoveryPath;
    void handleLiveMessage(const QJsonObject &message);
    bool m_live = false;
    bool m_acceptIntoNewWindow = false;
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
    void setShareStatus(const QString &status);

    Engine *m_engine = nullptr;
    ShareClient *m_client = nullptr;
    ShareTransport *m_transport = nullptr;
    ShareSettings *m_settings = nullptr;
    CollaborationEngineBridge *m_bridge = nullptr;
    CollaborationSession *m_session = nullptr;
    QVariantList m_presence;
    QVariantList m_members;
    QTimer m_debounce;
    QString m_invitationCode;
    QString m_mapId;
    QString m_role;
    QString m_deviceId;
    QString m_notificationDeviceId;
    QString m_shareStatus = "Offline";
    QString m_notificationScope;
    QSet<QString> m_knownSharedMapIds;
    QSet<QString> m_unreadSharedMapIds;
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
