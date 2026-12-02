#include "updater.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <QUuid>

#include <memory>

#ifdef Q_OS_UNIX
#include <signal.h>
#include <unistd.h>
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace mindarchy::updates {
namespace {

constexpr qint64 kMaxReleaseBytes = 2 * 1024 * 1024;
constexpr qint64 kMaxChecksumBytes = 1024 * 1024;

bool httpsBase(const QUrl &url)
{
    return url.isValid() && url.scheme() == QLatin1String("https") && url.userInfo().isEmpty()
        && !url.host().isEmpty() && !url.path().contains(QLatin1String(".."));
}

QString renderLinks(const QString &line)
{
    static const QRegularExpression link(QStringLiteral("!?\\[([^\\]]*)\\]\\(([^)]+)\\)"));
    QString result;
    qsizetype offset = 0;
    auto matches = link.globalMatch(line);
    while (matches.hasNext()) {
        const auto match = matches.next();
        result += line.mid(offset, match.capturedStart() - offset);
        const QString label = match.captured(1).trimmed();
        const QString url = match.captured(2).trimmed();
        const QString file = QUrl(url).fileName();
        if (label.isEmpty())
            result += url;
        else if (!file.isEmpty() && file == label)
            result += label;
        else
            result += label + QStringLiteral(" — ") + url;
        offset = match.capturedEnd();
    }
    result += line.mid(offset);
    result.replace(QStringLiteral("**"), QString());
    result.replace(QStringLiteral("__"), QString());
    result.remove(QLatin1Char('`'));
    return result.trimmed();
}

bool isTableSeparator(const QString &line)
{
    if (!line.contains(QLatin1String("---"))) return false;
    for (const QChar ch : line) {
        if (ch != QLatin1Char('|') && ch != QLatin1Char(':') && ch != QLatin1Char('-') && ch != QLatin1Char(' '))
            return false;
    }
    return true;
}

QString formatTableRow(const QString &line)
{
    QStringList cells;
    const QStringList parts = line.split(QLatin1Char('|'));
    for (QString cell : parts) {
        cell = renderLinks(cell.trimmed());
        if (!cell.isEmpty()) cells.append(cell);
    }
    return cells.join(QStringLiteral(" · "));
}

QString cleanNotes(QString text)
{
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    QString plain;
    plain.reserve(text.size());
    for (const QChar ch : text) {
        if (ch == QLatin1Char('\n') || ch == QLatin1Char('\t') || ch.category() != QChar::Other_Control)
            plain += ch;
    }
    QStringList paragraphs;
    QStringList block;
    const auto flush = [&] {
        if (block.isEmpty()) return;
        paragraphs.append(block.join(QLatin1Char('\n')));
        block.clear();
    };
    static const QRegularExpression heading(QStringLiteral("^#{1,6}\\s+"));
    for (QString line : plain.split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) {
            flush();
            continue;
        }
        if (isTableSeparator(trimmed)) continue;
        if (trimmed.startsWith(QLatin1Char('|'))) {
            const QString row = formatTableRow(trimmed);
            if (!row.isEmpty()) block.append(row);
            continue;
        }
        line = renderLinks(trimmed);
        line.remove(heading);
        if (line.startsWith(QLatin1String("> "))) line.remove(0, 2);
        if (!line.isEmpty()) block.append(line);
    }
    flush();
    QString out = paragraphs.join(QStringLiteral("\n\n"));
    if (out.size() > 8000) out.resize(8000);
    return out.trimmed();
}

bool usablePath(const QString &path)
{
    return !path.isEmpty() && !path.contains(QLatin1Char('\n')) && !path.contains(QLatin1Char('\r'))
        && !path.contains(QChar(0));
}

QStringList numericParts(const QString &text)
{
    return text.split(QLatin1Char('.'));
}

int comparePkgrel(const QString &left, const QString &right)
{
    const QStringList a = numericParts(left);
    const QStringList b = numericParts(right);
    const int count = qMax(a.size(), b.size());
    for (int i = 0; i < count; ++i) {
        const int av = i < a.size() ? a.at(i).toInt() : 0;
        const int bv = i < b.size() ? b.at(i).toInt() : 0;
        if (av != bv) return av < bv ? -1 : 1;
    }
    return 0;
}

int compressionRank(const QString &suffix)
{
    if (suffix == QLatin1String("zst")) return 0;
    if (suffix == QLatin1String("xz")) return 1;
    return 2;
}

} // namespace

Version parseVersion(const QString &text)
{
    static const QRegularExpression pattern(
        QStringLiteral(R"(^v?(\d+)\.(\d+)\.(\d+)(?:-([0-9A-Za-z.-]+))?(?:\+[0-9A-Za-z.-]+)?$)"));
    const auto match = pattern.match(text.trimmed());
    Version version;
    if (!match.hasMatch()) return version;
    version.major = match.captured(1).toInt();
    version.minor = match.captured(2).toInt();
    version.patch = match.captured(3).toInt();
    if (!match.captured(4).isEmpty())
        version.pre = match.captured(4).split(QLatin1Char('.'), Qt::SkipEmptyParts);
    version.valid = true;
    return version;
}

int compareVersions(const Version &left, const Version &right)
{
    if (left.major != right.major) return left.major < right.major ? -1 : 1;
    if (left.minor != right.minor) return left.minor < right.minor ? -1 : 1;
    if (left.patch != right.patch) return left.patch < right.patch ? -1 : 1;
    if (left.pre.isEmpty() && right.pre.isEmpty()) return 0;
    if (left.pre.isEmpty()) return 1;
    if (right.pre.isEmpty()) return -1;
    const int count = qMax(left.pre.size(), right.pre.size());
    for (int i = 0; i < count; ++i) {
        if (i >= left.pre.size()) return -1;
        if (i >= right.pre.size()) return 1;
        bool leftNumber = false;
        bool rightNumber = false;
        const int ln = left.pre.at(i).toInt(&leftNumber);
        const int rn = right.pre.at(i).toInt(&rightNumber);
        if (leftNumber && rightNumber) {
            if (ln != rn) return ln < rn ? -1 : 1;
        } else if (leftNumber != rightNumber) {
            return leftNumber ? -1 : 1;
        } else if (left.pre.at(i) != right.pre.at(i)) {
            return left.pre.at(i) < right.pre.at(i) ? -1 : 1;
        }
    }
    return 0;
}

bool newerRelease(const QString &current, const QString &remote)
{
    const Version local = parseVersion(current);
    const Version published = parseVersion(remote);
    if (!local.valid || !published.valid) return false;
    return compareVersions(published, local) > 0;
}

Release parseGithubRelease(const QByteArray &json)
{
    Release release;
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        release.error = QStringLiteral("GitHub returned an unreadable release.");
        return release;
    }
    const QJsonObject object = document.object();
    if (object.value(QStringLiteral("draft")).toBool() || object.value(QStringLiteral("prerelease")).toBool()) {
        release.error = QStringLiteral("The latest GitHub entry is not a public release.");
        return release;
    }
    const QString tag = object.value(QStringLiteral("tag_name")).toString();
    const Version version = parseVersion(tag);
    if (!version.valid || version.pre.size() || tag != QStringLiteral("v%1.%2.%3").arg(version.major).arg(version.minor).arg(version.patch)) {
        release.error = QStringLiteral("The latest GitHub release has an unsupported version.");
        return release;
    }
    release.version = QStringLiteral("%1.%2.%3").arg(version.major).arg(version.minor).arg(version.patch);
    release.notes = cleanNotes(object.value(QStringLiteral("body")).toString());
    const QJsonArray assets = object.value(QStringLiteral("assets")).toArray();
    QSet<QString> names;
    for (const QJsonValue &value : assets) {
        const QJsonObject asset = value.toObject();
        const QString name = asset.value(QStringLiteral("name")).toString();
        const QUrl url(asset.value(QStringLiteral("browser_download_url")).toString());
        if (name.isEmpty() || name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) || name.contains(QLatin1String("..")))
            continue;
        if (!isReleaseAssetUrl(url) || url.fileName() != name)
            continue;
        if (names.contains(name)) {
            release.error = QStringLiteral("The release lists duplicate files.");
            release.files.clear();
            return release;
        }
        names.insert(name);
        RemoteFile file;
        file.name = name;
        file.url = url.toString(QUrl::FullyEncoded);
        file.size = asset.value(QStringLiteral("size")).toInteger(-1);
        release.files.append(file);
    }
    release.ok = true;
    return release;
}

std::optional<Installer> selectInstaller(const Release &release, const QString &platform, const QString &architecture)
{
    if (!release.ok || release.version.isEmpty() || platform.isEmpty() || architecture.isEmpty())
        return std::nullopt;
    const QString version = QRegularExpression::escape(release.version);
    const QString arch = QRegularExpression::escape(architecture);
    std::optional<Installer> best;
    int bestScore = 0;
    QString bestPkgrel;
    int bestCompression = 0;

    auto prefer = [&](const Installer &candidate, int score, const QString &pkgrel = {}, int compression = 0) {
        if (!best) {
            best = candidate;
            bestScore = score;
            bestPkgrel = pkgrel;
            bestCompression = compression;
            return;
        }
        if (platform == QLatin1String("omarchy")) {
            if (compression < bestCompression || (compression == bestCompression && comparePkgrel(pkgrel, bestPkgrel) > 0)) {
                best = candidate;
                bestPkgrel = pkgrel;
                bestCompression = compression;
            }
            return;
        }
        if (score < bestScore) {
            best = candidate;
            bestScore = score;
        }
    };

    for (const RemoteFile &file : release.files) {
        Installer installer;
        installer.name = file.name;
        installer.url = file.url;
        installer.size = file.size;
        if (platform == QLatin1String("macos")) {
            const QRegularExpression pattern(QStringLiteral("^Mindarchy-%1-macos-(%2|universal)(-unsigned)?\\.(pkg|dmg)$").arg(version, arch));
            const auto match = pattern.match(file.name);
            if (!match.hasMatch()) continue;
            const bool universal = match.captured(1) == QLatin1String("universal");
            const bool unsignedBuild = !match.captured(2).isEmpty();
            const bool package = match.captured(3) == QLatin1String("pkg");
            installer.kind = package ? QStringLiteral("pkg") : QStringLiteral("dmg");
            installer.warnUnsigned = unsignedBuild;
            prefer(installer, (package ? 0 : 10) + (unsignedBuild ? 2 : 0) + (universal ? 1 : 0));
        } else if (platform == QLatin1String("windows") && architecture == QLatin1String("x64")) {
            const QRegularExpression pattern(QStringLiteral("^Mindarchy-%1-windows-x64-setup\\.exe$").arg(version));
            if (!pattern.match(file.name).hasMatch()) continue;
            installer.kind = QStringLiteral("exe");
            prefer(installer, 0);
        } else if (platform == QLatin1String("omarchy")) {
            const QRegularExpression pattern(QStringLiteral("^mindarchy-%1-(\\d+(?:\\.\\d+)?)-%2\\.pkg\\.tar\\.(zst|xz|gz)$").arg(version, arch));
            const auto match = pattern.match(file.name);
            if (!match.hasMatch()) continue;
            installer.kind = QStringLiteral("pacman");
            prefer(installer, 0, match.captured(1), compressionRank(match.captured(2)));
        }
    }
    return best;
}

QHash<QString, QString> parseChecksums(const QString &text)
{
    QHash<QString, QString> sums;
    static const QRegularExpression linePattern(QStringLiteral("^([0-9a-fA-F]{64})\\s+\\*?(\\S.*)$"));
    for (QString line : text.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        const auto match = linePattern.match(line);
        if (!match.hasMatch()) continue;
        QString name = match.captured(2).trimmed();
        if (name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))) continue;
        sums.insert(name, match.captured(1).toLower());
    }
    return sums;
}

bool checksumMatches(const QString &actualHex, const QString &expectedHex)
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-fA-F]{64}$"));
    return hex.match(actualHex).hasMatch() && hex.match(expectedHex).hasMatch()
        && actualHex.compare(expectedHex, Qt::CaseInsensitive) == 0;
}

bool isLatestReleaseUrl(const QUrl &url)
{
    return url == latestReleaseUrl();
}

bool isReleaseAssetUrl(const QUrl &url)
{
    if (!httpsBase(url) || url.hasQuery() || url.hasFragment()) return false;
    const QString host = url.host().toLower();
    const QString path = url.path();
    if (host == QLatin1String("github.com"))
        return path.startsWith(QStringLiteral("/kangu/mindarchy/releases/download/"));
    if (host == QLatin1String("api.github.com"))
        return QRegularExpression(QStringLiteral("^/repos/kangu/mindarchy/releases/assets/\\d+$")).match(path).hasMatch();
    return false;
}

bool isTransferUrl(const QUrl &url)
{
    if (!httpsBase(url) || url.hasFragment()) return false;
    const QString host = url.host().toLower();
    if (host == QLatin1String("objects.githubusercontent.com") || host == QLatin1String("release-assets.githubusercontent.com"))
        return true;
    QUrl withoutQuery = url;
    withoutQuery.setQuery(QString());
    withoutQuery.setFragment(QString());
    return isReleaseAssetUrl(withoutQuery);
}

bool isGithubApiUrl(const QUrl &url)
{
    return httpsBase(url) && url.host().compare(QLatin1String("api.github.com"), Qt::CaseInsensitive) == 0
        && url.path().startsWith(QStringLiteral("/repos/kangu/mindarchy/"));
}

bool checkDue(const QDateTime &lastCheckUtc, const QDateTime &nowUtc)
{
    if (!lastCheckUtc.isValid() || !nowUtc.isValid()) return true;
    return lastCheckUtc.secsTo(nowUtc) >= qint64(kCheckIntervalDays) * 24 * 60 * 60;
}

QString hostPlatform()
{
#if defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#elif defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("omarchy");
#else
    return {};
#endif
}

QString hostArchitecture()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("x64");
#else
    const QString arch = QSysInfo::currentCpuArchitecture();
#if defined(Q_OS_LINUX)
    if (arch == QLatin1String("arm64") || arch == QLatin1String("aarch64"))
        return QStringLiteral("aarch64");
#endif
    return arch;
#endif
}

QUrl latestReleaseUrl()
{
    return QUrl(QStringLiteral("https://api.github.com/repos/kangu/mindarchy/releases/latest"));
}

QString shellQuote(const QString &path)
{
    return QStringLiteral("'") + QString(path).replace(QLatin1Char('\''), QStringLiteral("'\\''")) + QStringLiteral("'");
}

QString powershellQuote(const QString &path)
{
    return QStringLiteral("'") + QString(path).replace(QLatin1Char('\''), QStringLiteral("''")) + QStringLiteral("'");
}

QString installScript(const InstallPlan &plan)
{
    if (!usablePath(plan.packagePath) || !usablePath(plan.readyPath) || !usablePath(plan.cancelPath) || !usablePath(plan.failurePath))
        return {};
    if (plan.waitPid <= 0) return {};
    const bool windows = plan.kind == QLatin1String("exe");
    const auto quote = windows ? powershellQuote : shellQuote;
    const QString package = quote(plan.packagePath);
    const QString ready = quote(plan.readyPath);
    const QString cancel = quote(plan.cancelPath);
    const QString failure = quote(plan.failurePath);
    const QString pid = QString::number(plan.waitPid);
    if (windows) {
        return QStringList{
            QStringLiteral("$ErrorActionPreference = 'Stop'"),
            QStringLiteral("Set-Content -LiteralPath %1 -Value 'ready' -Encoding ascii").arg(ready),
            QStringLiteral("try {"),
            QStringLiteral("  while (Get-Process -Id %1 -ErrorAction SilentlyContinue) {").arg(pid),
            QStringLiteral("    if (Test-Path -LiteralPath %1) { exit 0 }").arg(cancel),
            QStringLiteral("    Start-Sleep -Milliseconds 250"),
            QStringLiteral("  }"),
            QStringLiteral("  Start-Sleep -Milliseconds 400"),
            QStringLiteral("  $proc = Start-Process -FilePath %1 -ArgumentList @('/VERYSILENT','/NORESTART','/SP-') -Wait -PassThru").arg(package),
            QStringLiteral("  if ($null -eq $proc.ExitCode -or $proc.ExitCode -ne 0) { throw 'installer' }"),
            QStringLiteral("  $key = 'HKCU:\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{8BF45D6C-53F3-4AF0-B3D2-64A39CB58F1D}_is1'"),
            QStringLiteral("  $exe = Join-Path (Get-ItemProperty -Path $key).InstallLocation 'mindarchy.exe'"),
            QStringLiteral("  if (-not (Test-Path -LiteralPath $exe)) { throw 'missing' }"),
            QStringLiteral("  Start-Process -FilePath $exe"),
            QStringLiteral("} catch {"),
            QStringLiteral("  Set-Content -LiteralPath %1 -Value 'The installer did not finish.' -Encoding utf8").arg(failure),
            QStringLiteral("  exit 1"),
            QStringLiteral("}"),
        }.join(QLatin1Char('\n')) + QLatin1Char('\n');
    }
    if (plan.userId <= 0) return {};
    const QString uid = QString::number(plan.userId);
    QStringList lines{
        QStringLiteral("#!/bin/sh"),
        QStringLiteral("set -eu"),
        QStringLiteral("echo ready > %1").arg(ready),
        QStringLiteral("while kill -0 %1 2>/dev/null; do").arg(pid),
        QStringLiteral("  if [ -f %1 ]; then exit 0; fi").arg(cancel),
        QStringLiteral("  sleep 0.25"),
        QStringLiteral("done"),
        QStringLiteral("sleep 0.4"),
    };
    if (plan.kind == QLatin1String("pkg")) {
        lines << QStringLiteral("if ! /usr/sbin/installer -pkg %1 -target /; then").arg(package);
        lines << QStringLiteral("  echo 'The installer did not finish.' > %1").arg(failure);
        lines << QStringLiteral("  exit 1");
        lines << QStringLiteral("fi");
        lines << QStringLiteral("/bin/launchctl asuser %1 /usr/bin/open /Applications/Mindarchy.app").arg(uid);
    } else if (plan.kind == QLatin1String("dmg")) {
        lines << QStringLiteral("mount=$(mktemp -d)");
        lines << QStringLiteral("cleanup() { /usr/bin/hdiutil detach \"$mount\" >/dev/null 2>&1 || true; rmdir \"$mount\" >/dev/null 2>&1 || true; }");
        lines << QStringLiteral("trap cleanup EXIT");
        lines << QStringLiteral("/usr/bin/hdiutil attach -nobrowse -readonly -mountpoint \"$mount\" %1").arg(package);
        lines << QStringLiteral("app=\"\"");
        lines << QStringLiteral("if [ -d \"$mount/Mindarchy.app\" ]; then app=\"$mount/Mindarchy.app\"; fi");
        lines << QStringLiteral("if [ -z \"$app\" ]; then for candidate in \"$mount\"/*/Mindarchy.app; do if [ -d \"$candidate\" ]; then app=$candidate; break; fi; done; fi");
        lines << QStringLiteral("if [ -z \"$app\" ]; then echo 'The disk image does not contain Mindarchy.' > %1; exit 1; fi").arg(failure);
        lines << QStringLiteral("/usr/bin/ditto \"$app\" /Applications/Mindarchy.app");
        lines << QStringLiteral("/bin/launchctl asuser %1 /usr/bin/open /Applications/Mindarchy.app").arg(uid);
    } else if (plan.kind == QLatin1String("pacman")) {
        lines << QStringLiteral("if ! /usr/bin/pacman -U --noconfirm %1; then").arg(package);
        lines << QStringLiteral("  echo 'The package did not install.' > %1").arg(failure);
        lines << QStringLiteral("  exit 1");
        lines << QStringLiteral("fi");
        lines << QStringLiteral("target=/usr/bin/mindarchy");
        lines << QStringLiteral("if [ ! -x \"$target\" ]; then echo 'The update installed, but Mindarchy was not found.' > %1; exit 1; fi").arg(failure);
        lines << QStringLiteral("if command -v runuser >/dev/null 2>&1; then runuser -u \"#%1\" -- \"$target\" >/dev/null 2>&1 &").arg(uid);
        lines << QStringLiteral("else sudo -u \"#%1\" -- \"$target\" >/dev/null 2>&1 &").arg(uid);
        lines << QStringLiteral("fi");
    } else {
        return {};
    }
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

QString appleAdministratorCommand(const QString &scriptPath)
{
    if (!usablePath(scriptPath)) return {};
    QString escaped = scriptPath;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QStringLiteral("do shell script \"/bin/sh \" & quoted form of \"%1\" with administrator privileges").arg(escaped);
}

} // namespace mindarchy::updates

namespace {

using namespace mindarchy::updates;

QString hashFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) return {};
    return QString::fromLatin1(hash.result().toHex());
}

bool signatureAccepted(const Installer &installer, const QString &path)
{
#ifndef Q_OS_MACOS
    Q_UNUSED(installer)
    Q_UNUSED(path)
    return true;
#else
    if (installer.kind != QLatin1String("pkg") || installer.warnUnsigned) return true;
    QProcess process;
    process.start(QStringLiteral("/usr/sbin/pkgutil"), {QStringLiteral("--check-signature"), path});
    if (!process.waitForFinished(20000)) return false;
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
#endif
}

void terminateProcess(qint64 pid)
{
    if (pid <= 0) return;
#ifdef Q_OS_WIN
    HANDLE handle = OpenProcess(PROCESS_TERMINATE, FALSE, DWORD(pid));
    if (!handle) return;
    TerminateProcess(handle, 1);
    CloseHandle(handle);
#else
    ::kill(pid_t(pid), SIGTERM);
#endif
}

bool processAlive(qint64 pid)
{
    if (pid <= 0) return false;
#ifdef Q_OS_WIN
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (!handle) return false;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(handle, &code) && code == STILL_ACTIVE;
    CloseHandle(handle);
    return alive;
#else
    return ::kill(pid_t(pid), 0) == 0;
#endif
}

qint64 currentUserId()
{
#ifdef Q_OS_UNIX
    return qint64(::getuid());
#else
    return 1;
#endif
}

} // namespace

AppUpdater::AppUpdater(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
    , m_poll(new QTimer(this))
{
    m_poll->setInterval(200);
    connect(m_poll, &QTimer::timeout, this, &AppUpdater::pollHelper);
}

AppUpdater::~AppUpdater()
{
    m_stop = true;
    if (m_reply) m_reply->abort();
}

QString AppUpdater::currentVersion() const
{
    return QCoreApplication::applicationVersion();
}

bool AppUpdater::busy() const
{
    return m_phase == QLatin1String("checking") || m_phase == QLatin1String("downloading")
        || m_phase == QLatin1String("verifying") || m_phase == QLatin1String("installing");
}

void AppUpdater::setQuitHandler(std::function<bool()> handler)
{
    m_quit = std::move(handler);
}

void AppUpdater::checkNow()
{
    emit interfaceRequested();
    if (busy()) return;
    startCheck(true);
}

void AppUpdater::checkOnStartup()
{
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
    QTimer::singleShot(2000, this, [this] {
        QFile failure(failurePath());
        if (failure.open(QIODevice::ReadOnly)) {
            const QString message = QString::fromUtf8(failure.read(500)).trimmed();
            failure.close();
            failure.remove();
            if (!message.isEmpty()) {
                assignPhase(QStringLiteral("error"), message);
                emit offerReady();
                return;
            }
        }
        startCheck(false);
    });
}

void AppUpdater::downloadAndInstall()
{
    if (m_phase != QLatin1String("available") || m_checksumUrl.isEmpty() || m_installer.url.isEmpty()) return;
    assignPhase(QStringLiteral("verifying"), QStringLiteral("Checking the release checksum…"));
    setProgress(0);
    get(QUrl(m_checksumUrl), Transfer::Asset, kMaxChecksumBytes, [this](const QByteArray &body) {
        const auto sums = parseChecksums(QString::fromUtf8(body));
        const QString expected = sums.value(m_installer.name);
        if (!checksumMatches(expected, expected) || expected.isEmpty()) {
            fail(QStringLiteral("The release checksum does not include this installer."));
            return;
        }
        m_checksum = expected;
        downloadInstaller();
    });
}

void AppUpdater::dismiss()
{
    if (m_phase == QLatin1String("installing")) return;
    m_stop = true;
    stopReply();
    assignPhase(QStringLiteral("idle"), {});
    setProgress(0);
}

void AppUpdater::cancelInstall()
{
    if (m_phase != QLatin1String("installing")) return;
    m_poll->stop();
    QFile cancel(m_cancelPath);
    if (cancel.open(QIODevice::WriteOnly)) cancel.write("cancel\n");
    if (!m_quitStarted) terminateProcess(m_helperPid);
    m_helperPid = 0;
    assignPhase(QStringLiteral("available"), QStringLiteral("Mindarchy stayed open, so the update did not install."));
}

void AppUpdater::startCheck(bool manual)
{
    if (busy()) return;
    m_manual = manual;
    m_version.clear();
    m_notes.clear();
    m_checksumUrl.clear();
    m_checksum.clear();
    m_installer = {};
    emit offerChanged();
    const Version local = parseVersion(currentVersion());
    if (!local.valid) {
        if (manual) fail(QStringLiteral("This build has no version number, so it cannot be compared with a release."));
        return;
    }
    if (!manual) {
        QSettings settings(QStringLiteral("Mindarchy"), QStringLiteral("Mindarchy"));
        const QDateTime last = QDateTime::fromString(settings.value(QStringLiteral("updates/lastCheck")).toString(), Qt::ISODate);
        if (!checkDue(last.toUTC(), QDateTime::currentDateTimeUtc())) return;
    }
    assignPhase(QStringLiteral("checking"), QStringLiteral("Checking GitHub for a new Mindarchy release…"));
    setProgress(0);
    get(latestReleaseUrl(), Transfer::Api, kMaxReleaseBytes, [this](const QByteArray &body) {
        const Release release = parseGithubRelease(body);
        if (!release.ok) {
            fail(release.error.isEmpty() ? QStringLiteral("GitHub returned an unreadable release.") : release.error);
            return;
        }
        recordCheck();
        m_version = release.version;
        m_notes = release.notes;
        for (const RemoteFile &file : release.files) {
            if (file.name == QLatin1String("SHA256SUMS")) m_checksumUrl = file.url;
        }
        emit offerChanged();
        if (!newerRelease(currentVersion(), release.version)) {
            const Version local = parseVersion(currentVersion());
            const Version published = parseVersion(release.version);
            const QString message = compareVersions(local, published) > 0
                ? QStringLiteral("Mindarchy %1 is newer than the latest release (%2).").arg(currentVersion(), release.version)
                : QStringLiteral("Mindarchy %1 is up to date.").arg(currentVersion());
            assignPhase(QStringLiteral("current"), message);
            finishOffer(false);
            return;
        }
        const auto installer = selectInstaller(release, hostPlatform(), hostArchitecture());
        if (!installer || m_checksumUrl.isEmpty()) {
            fail(QStringLiteral("No installer for this system is on the latest release."));
            return;
        }
        m_installer = *installer;
        QString message = QStringLiteral("Mindarchy %1 is available. You have %2.").arg(release.version, currentVersion());
        if (installer->warnUnsigned)
            message += QStringLiteral(" This macOS build is unsigned.");
        if (installer->kind == QLatin1String("pkg") || installer->kind == QLatin1String("dmg"))
            message += QStringLiteral(" Download and Install quits Mindarchy, installs to /Applications, and opens it again.");
        else if (installer->kind == QLatin1String("exe"))
            message += QStringLiteral(" Download and Install quits Mindarchy, runs the setup, and opens it again.");
        else
            message += QStringLiteral(" Download and Install quits Mindarchy, installs the package, and opens it again.");
        assignPhase(QStringLiteral("available"), message);
        finishOffer(true);
    });
}

void AppUpdater::recordCheck() const
{
    QSettings settings(QStringLiteral("Mindarchy"), QStringLiteral("Mindarchy"));
    settings.setValue(QStringLiteral("updates/lastCheck"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    settings.sync();
}

void AppUpdater::assignPhase(const QString &phase, const QString &message)
{
    const bool changed = m_phase != phase || m_message != message;
    m_phase = phase;
    m_message = message;
    if (changed) emit phaseChanged();
}

void AppUpdater::setProgress(qreal progress)
{
    if (m_progress == progress) return;
    m_progress = progress;
    emit progressChanged();
}

void AppUpdater::fail(const QString &message)
{
    m_stop = true;
    stopReply();
    if (!m_manual && m_phase != QLatin1String("downloading") && m_phase != QLatin1String("verifying") && m_phase != QLatin1String("installing")) {
        assignPhase(QStringLiteral("idle"), {});
        qWarning("Mindarchy update: %s", qPrintable(message));
        return;
    }
    assignPhase(QStringLiteral("error"), message);
    if (m_manual) emit interfaceRequested();
}

void AppUpdater::finishOffer(bool available)
{
    if (m_manual) emit interfaceRequested();
    else if (available) emit offerReady();
}

void AppUpdater::stopReply()
{
    if (!m_reply) return;
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    reply->abort();
    reply->deleteLater();
}

void AppUpdater::get(const QUrl &url, Transfer kind, qint64 maxBytes, const std::function<void(QByteArray)> &ok)
{
    const bool allowed = kind == Transfer::Api ? isLatestReleaseUrl(url) : isReleaseAssetUrl(url);
    if (!allowed) {
        fail(QStringLiteral("The release address was rejected."));
        return;
    }
    m_stop = true;
    stopReply();
    m_stop = false;
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mindarchy/%1").arg(currentVersion()));
    if (kind == Transfer::Api) {
        request.setRawHeader("Accept", "application/vnd.github+json");
        request.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    }
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(kind == Transfer::Api ? 20000 : 120000);
    QNetworkReply *reply = m_network->get(request);
    m_reply = reply;
    auto buffer = std::make_shared<QByteArray>();
    connect(reply, &QNetworkReply::readyRead, this, [reply, buffer, maxBytes] {
        buffer->append(reply->readAll());
        if (buffer->size() > maxBytes) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, buffer, kind, maxBytes, ok] {
        if (m_reply == reply) m_reply = nullptr;
        reply->deleteLater();
        if (m_stop) {
            m_stop = false;
            return;
        }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QUrl finalUrl = reply->url();
        const bool finalOk = kind == Transfer::Api ? isGithubApiUrl(finalUrl) : isTransferUrl(finalUrl);
        if (!finalOk || buffer->size() > maxBytes) {
            fail(QStringLiteral("The release download was rejected."));
            return;
        }
        if (reply->error() != QNetworkReply::NoError || status >= 400 || status == 0) {
            if (status == 404)
                fail(QStringLiteral("No published Mindarchy release was found."));
            else if (status == 403)
                fail(QStringLiteral("GitHub asked Mindarchy to wait before checking again."));
            else if (reply->error() == QNetworkReply::TimeoutError)
                fail(QStringLiteral("The update check timed out."));
            else if (reply->error() == QNetworkReply::SslHandshakeFailedError)
                fail(QStringLiteral("Could not verify the connection to GitHub."));
            else
                fail(QStringLiteral("Could not reach the GitHub release."));
            return;
        }
        ok(*buffer);
    });
}

void AppUpdater::downloadInstaller()
{
    assignPhase(QStringLiteral("downloading"), QStringLiteral("Downloading %1…").arg(m_installer.name));
    setProgress(-1);
    const QUrl url(m_installer.url);
    if (!isReleaseAssetUrl(url)) {
        fail(QStringLiteral("The release address was rejected."));
        return;
    }
    QDir().mkpath(stateDirectory());
    const QString directory = stateDirectory() + QLatin1Char('/') + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!QDir().mkpath(directory)) {
        fail(QStringLiteral("Could not prepare a folder for the download."));
        return;
    }
    QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    m_downloadPath = directory + QLatin1Char('/') + m_installer.name;
    stopReply();
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mindarchy/%1").arg(currentVersion()));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(600000);
    QNetworkReply *reply = m_network->get(request);
    m_reply = reply;
    auto file = std::make_shared<QSaveFile>(m_downloadPath);
    if (!file->open(QIODevice::WriteOnly)) {
        stopReply();
        fail(QStringLiteral("Could not save the installer."));
        return;
    }
    auto received = std::make_shared<qint64>(0);
    auto tooLarge = std::make_shared<bool>(false);
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, file, received, tooLarge] {
        const QByteArray chunk = reply->readAll();
        *received += chunk.size();
        const qint64 limit = m_installer.size > 0 ? qMin(m_installer.size, kMaxInstallerBytes) : kMaxInstallerBytes;
        if (*received > limit || *received > kMaxInstallerBytes) {
            *tooLarge = true;
            reply->abort();
            return;
        }
        if (file->write(chunk) != chunk.size()) reply->abort();
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (m_phase != QLatin1String("downloading")) return;
        setProgress(total > 0 ? qreal(received) / qreal(total) : -1);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, file, received, tooLarge] {
        if (m_reply == reply) m_reply = nullptr;
        reply->deleteLater();
        if (m_stop) {
            m_stop = false;
            file->cancelWriting();
            return;
        }
        const QUrl finalUrl = reply->url();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (*tooLarge || !isTransferUrl(finalUrl) || reply->error() != QNetworkReply::NoError || status >= 400) {
            file->cancelWriting();
            fail(*tooLarge ? QStringLiteral("The installer is larger than Mindarchy will download.")
                           : QStringLiteral("The installer download did not finish."));
            return;
        }
        if (m_installer.size > 0 && *received != m_installer.size) {
            file->cancelWriting();
            fail(QStringLiteral("The installer download was incomplete."));
            return;
        }
        if (!file->commit()) {
            fail(QStringLiteral("Could not save the installer."));
            return;
        }
        verifyAndInstall();
    });
}

void AppUpdater::verifyAndInstall()
{
    assignPhase(QStringLiteral("verifying"), QStringLiteral("Checking the download against the release checksum…"));
    const QString actual = hashFile(m_downloadPath);
    if (!checksumMatches(actual, m_checksum)) {
        QFile::remove(m_downloadPath);
        fail(QStringLiteral("The download did not match the release checksum."));
        return;
    }
    if (!signatureAccepted(m_installer, m_downloadPath)) {
        QFile::remove(m_downloadPath);
        fail(QStringLiteral("The installer is not signed by a trusted developer."));
        return;
    }
    beginPlatformInstall();
}

void AppUpdater::beginPlatformInstall()
{
    const QString directory = QFileInfo(m_downloadPath).absolutePath();
    m_readyPath = directory + QStringLiteral("/ready");
    m_cancelPath = directory + QStringLiteral("/cancel");
    QFile::remove(m_readyPath);
    QFile::remove(m_cancelPath);
    InstallPlan plan;
    plan.kind = m_installer.kind;
    plan.packagePath = m_downloadPath;
    plan.readyPath = m_readyPath;
    plan.cancelPath = m_cancelPath;
    plan.failurePath = failurePath();
    plan.waitPid = QCoreApplication::applicationPid();
    plan.userId = currentUserId();
    const QString script = installScript(plan);
    if (script.isEmpty()) {
        fail(QStringLiteral("Mindarchy cannot install updates on this system."));
        return;
    }
    const QString scriptPath = directory + (plan.kind == QLatin1String("exe") ? QStringLiteral("/install.ps1") : QStringLiteral("/install.sh"));
    QFile file(scriptPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(script.toUtf8()) != script.toUtf8().size()) {
        fail(QStringLiteral("Could not prepare the installer."));
        return;
    }
    file.close();
    QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QString program;
    QStringList arguments;
    if (plan.kind == QLatin1String("exe")) {
        program = QStringLiteral("powershell.exe");
        arguments = {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"), QStringLiteral("-File"), scriptPath};
    } else if (plan.kind == QLatin1String("pacman")) {
        program = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
        if (program.isEmpty()) {
            fail(QStringLiteral("Installing the update needs pkexec so Mindarchy can ask for permission."));
            return;
        }
        arguments = {QStringLiteral("/bin/sh"), scriptPath};
    } else {
        const QString command = appleAdministratorCommand(scriptPath);
        if (command.isEmpty()) {
            fail(QStringLiteral("Could not prepare the installer."));
            return;
        }
        program = QStringLiteral("/usr/bin/osascript");
        arguments = {QStringLiteral("-e"), command};
    }
    assignPhase(QStringLiteral("installing"), QStringLiteral("Confirm the system prompt if it appears. Mindarchy will then quit and install the update."));
    m_quitStarted = false;
    m_helperPid = 0;
    if (!QProcess::startDetached(program, arguments, directory, &m_helperPid) || m_helperPid <= 0) {
        m_helperPid = 0;
        fail(QStringLiteral("Could not start the installer."));
        return;
    }
    m_installDeadline = QDateTime::currentDateTimeUtc().addSecs(300);
    m_poll->start();
}

void AppUpdater::pollHelper()
{
    if (m_phase != QLatin1String("installing")) {
        m_poll->stop();
        return;
    }
    if (QFile::exists(m_readyPath)) {
        m_poll->stop();
        if (!m_quit) {
            cancelInstall();
            assignPhase(QStringLiteral("error"), QStringLiteral("Mindarchy could not quit to install the update."));
            return;
        }
        m_quitStarted = true;
        if (!m_quit()) {
            m_quitStarted = false;
            cancelInstall();
            assignPhase(QStringLiteral("available"), QStringLiteral("Close the open save dialog, then try the update again."));
        }
        return;
    }
    if (!processAlive(m_helperPid) || QDateTime::currentDateTimeUtc() > m_installDeadline) {
        const bool timedOut = processAlive(m_helperPid);
        terminateProcess(m_helperPid);
        m_helperPid = 0;
        m_poll->stop();
        QFile cancel(m_cancelPath);
        if (cancel.open(QIODevice::WriteOnly)) cancel.write("cancel\n");
        fail(timedOut ? QStringLiteral("The install confirmation timed out.")
                      : QStringLiteral("The update was cancelled."));
    }
}

QString AppUpdater::stateDirectory() const
{
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/updates");
    QDir().mkpath(directory);
    return directory;
}

QString AppUpdater::failurePath() const
{
    return stateDirectory() + QStringLiteral("/failure.txt");
}
