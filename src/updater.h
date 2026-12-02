#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>
#include <optional>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

// Checks https://github.com/kangu/mindarchy/releases for a newer installer.
// Startup checks are recorded for seven days. Installing verifies SHA256SUMS
// before a platform installer replaces the app and reopens it.
namespace mindarchy::updates {

inline constexpr auto kRepository = "kangu/mindarchy";
inline constexpr int kCheckIntervalDays = 7;
inline constexpr qint64 kMaxInstallerBytes = 512LL * 1024 * 1024;

struct Version {
    int major = 0;
    int minor = 0;
    int patch = 0;
    QStringList pre;
    bool valid = false;
};

struct RemoteFile {
    QString name;
    QString url;
    qint64 size = -1;
};

struct Release {
    bool ok = false;
    QString error;
    QString version;
    QString notes;
    QList<RemoteFile> files;
};

struct Installer {
    QString name;
    QString url;
    QString kind;
    qint64 size = -1;
    bool warnUnsigned = false;
};

struct InstallPlan {
    QString kind;
    QString packagePath;
    QString readyPath;
    QString cancelPath;
    QString failurePath;
    qint64 waitPid = 0;
    qint64 userId = 0;
};

Version parseVersion(const QString &text);
int compareVersions(const Version &left, const Version &right);
bool newerRelease(const QString &current, const QString &remote);
Release parseGithubRelease(const QByteArray &json);
std::optional<Installer> selectInstaller(const Release &release, const QString &platform, const QString &architecture);
QHash<QString, QString> parseChecksums(const QString &text);
bool checksumMatches(const QString &actualHex, const QString &expectedHex);
bool isLatestReleaseUrl(const QUrl &url);
bool isReleaseAssetUrl(const QUrl &url);
bool isTransferUrl(const QUrl &url);
bool isGithubApiUrl(const QUrl &url);
bool checkDue(const QDateTime &lastCheckUtc, const QDateTime &nowUtc);
QString hostPlatform();
QString hostArchitecture();
QUrl latestReleaseUrl();
QString shellQuote(const QString &path);
QString installScript(const InstallPlan &plan);
QString appleAdministratorCommand(const QString &scriptPath);

} // namespace mindarchy::updates

class AppUpdater : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString phase READ phase NOTIFY phaseChanged)
    Q_PROPERTY(QString message READ message NOTIFY phaseChanged)
    Q_PROPERTY(QString notes READ notes NOTIFY offerChanged)
    Q_PROPERTY(QString version READ version NOTIFY offerChanged)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY phaseChanged)
public:
    explicit AppUpdater(QObject *parent = nullptr);
    ~AppUpdater() override;

    QString phase() const { return m_phase; }
    QString message() const { return m_message; }
    QString notes() const { return m_notes; }
    QString version() const { return m_version; }
    QString currentVersion() const;
    qreal progress() const { return m_progress; }
    bool busy() const;

    void setQuitHandler(std::function<bool()> handler);
    Q_INVOKABLE void checkNow();
    Q_INVOKABLE void checkOnStartup();
    Q_INVOKABLE void downloadAndInstall();
    Q_INVOKABLE void dismiss();
    void cancelInstall();

signals:
    void phaseChanged();
    void offerChanged();
    void progressChanged();
    void interfaceRequested();
    void offerReady();

private:
    enum class Transfer { Api, Asset };
    void startCheck(bool manual);
    void recordCheck() const;
    void assignPhase(const QString &phase, const QString &message);
    void setProgress(qreal progress);
    void fail(const QString &message);
    void finishOffer(bool available);
    void get(const QUrl &url, Transfer kind, qint64 maxBytes, const std::function<void(QByteArray)> &ok);
    void downloadInstaller();
    void verifyAndInstall();
    void beginPlatformInstall();
    void pollHelper();
    void stopReply();
    QString stateDirectory() const;
    QString failurePath() const;

    QNetworkAccessManager *m_network = nullptr;
    QNetworkReply *m_reply = nullptr;
    QTimer *m_poll = nullptr;
    QString m_phase = QStringLiteral("idle");
    QString m_message;
    QString m_notes;
    QString m_version;
    QString m_checksumUrl;
    QString m_checksum;
    QString m_downloadPath;
    QString m_readyPath;
    QString m_cancelPath;
    qreal m_progress = 0;
    bool m_manual = false;
    bool m_stop = false;
    bool m_quitStarted = false;
    qint64 m_helperPid = 0;
    QDateTime m_installDeadline;
    mindarchy::updates::Installer m_installer;
    std::function<bool()> m_quit;
};
