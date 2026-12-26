#include "updater.h"

#include <QCryptographicHash>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

using namespace mindarchy::updates;

namespace {

QByteArray releaseJson(const QString &tag, const QJsonArray &assets, bool prerelease = false, const QString &body = QStringLiteral("Notes"))
{
    QJsonObject object{
        {QStringLiteral("tag_name"), tag},
        {QStringLiteral("draft"), false},
        {QStringLiteral("prerelease"), prerelease},
        {QStringLiteral("body"), body},
        {QStringLiteral("assets"), assets},
    };
    return QJsonDocument(object).toJson();
}

QJsonObject asset(const QString &name, const QString &url, int size = 10)
{
    return QJsonObject{
        {QStringLiteral("name"), name},
        {QStringLiteral("browser_download_url"), url},
        {QStringLiteral("size"), size},
    };
}

QString download(const QString &name)
{
    return QStringLiteral("https://github.com/kangu/mindarchy/releases/download/v1.2.0/%1").arg(name);
}

} // namespace

class UpdaterTest : public QObject {
    Q_OBJECT
private slots:
    void versionOrder()
    {
        QCOMPARE(compareVersions(parseVersion(QStringLiteral("0.1.0")), parseVersion(QStringLiteral("0.1.1"))), -1);
        QCOMPARE(compareVersions(parseVersion(QStringLiteral("v1.2.3")), parseVersion(QStringLiteral("1.2.3"))), 0);
        QCOMPARE(compareVersions(parseVersion(QStringLiteral("1.2.3-beta")), parseVersion(QStringLiteral("1.2.3"))), -1);
        QCOMPARE(compareVersions(parseVersion(QStringLiteral("1.2.3+build")), parseVersion(QStringLiteral("1.2.3"))), 0);
        QCOMPARE(compareVersions(parseVersion(QStringLiteral("1.0.0-alpha")), parseVersion(QStringLiteral("1.0.0-alpha.1"))), -1);
        QCOMPARE(compareVersions(parseVersion(QStringLiteral("1.0.0-1")), parseVersion(QStringLiteral("1.0.0-alpha"))), -1);
        QVERIFY(!parseVersion(QStringLiteral("1.2")).valid);
        QVERIFY(newerRelease(QStringLiteral("0.1.0"), QStringLiteral("v0.1.1")));
        QVERIFY(!newerRelease(QStringLiteral("0.2.0"), QStringLiteral("0.1.9")));
        QVERIFY(!newerRelease(QStringLiteral("0.1.0"), QStringLiteral("0.1.0")));
        QVERIFY(!newerRelease(QString(), QStringLiteral("1.0.0")));
    }

    void checkInterval()
    {
        const QDateTime now = QDateTime::fromString(QStringLiteral("2026-10-14T12:00:00Z"), Qt::ISODate);
        QVERIFY(checkDue({}, now));
        QVERIFY(!checkDue(now.addDays(-6), now));
        QVERIFY(!checkDue(now.addSecs(-(7 * 24 * 60 * 60) + 1), now));
        QVERIFY(checkDue(now.addSecs(-(7 * 24 * 60 * 60)), now));
        QVERIFY(!checkDue(now.addDays(1), now));
    }

    void releaseSelectionPrefersSignedNativePackage()
    {
        const QString version = QStringLiteral("1.2.0");
        QJsonArray assets{
            asset(QStringLiteral("Mindarchy-1.2.0-macos-arm64-unsigned.pkg"), download(QStringLiteral("Mindarchy-1.2.0-macos-arm64-unsigned.pkg"))),
            asset(QStringLiteral("Mindarchy-1.2.0-macos-universal.pkg"), download(QStringLiteral("Mindarchy-1.2.0-macos-universal.pkg"))),
            asset(QStringLiteral("Mindarchy-1.2.0-macos-arm64.dmg"), download(QStringLiteral("Mindarchy-1.2.0-macos-arm64.dmg"))),
            asset(QStringLiteral("Mindarchy-1.2.0-macos-arm64.pkg"), download(QStringLiteral("Mindarchy-1.2.0-macos-arm64.pkg"))),
            asset(QStringLiteral("Mindarchy-1.2.0-windows-x64-setup.exe"), download(QStringLiteral("Mindarchy-1.2.0-windows-x64-setup.exe"))),
            asset(QStringLiteral("mindarchy-1.2.0-1-x86_64.pkg.tar.gz"), download(QStringLiteral("mindarchy-1.2.0-1-x86_64.pkg.tar.gz"))),
            asset(QStringLiteral("mindarchy-1.2.0-2-x86_64.pkg.tar.zst"), download(QStringLiteral("mindarchy-1.2.0-2-x86_64.pkg.tar.zst"))),
            asset(QStringLiteral("mindarchy-1.2.0-1-aarch64.pkg.tar.zst"), download(QStringLiteral("mindarchy-1.2.0-1-aarch64.pkg.tar.zst"))),
            asset(QStringLiteral("mindarchy-share-linux-arm64.tar.gz"), download(QStringLiteral("mindarchy-share-linux-arm64.tar.gz"))),
            asset(QStringLiteral("mindarchy-share-linux-amd64.tar.gz"), download(QStringLiteral("mindarchy-share-linux-amd64.tar.gz"))),
            asset(QStringLiteral("SHA256SUMS"), download(QStringLiteral("SHA256SUMS"))),
            asset(QStringLiteral("Mindarchy-1.2.0-macos-arm64.pkg"), QStringLiteral("http://example.test/Mindarchy-1.2.0-macos-arm64.pkg")),
            asset(QStringLiteral("escape.pkg"), QStringLiteral("https://github.com/kangu/mindarchy/releases/download/v1.2.0/../Mindarchy.pkg")),
        };
        const Release release = parseGithubRelease(releaseJson(QStringLiteral("v") + version, assets, false, QStringLiteral("Hello\u0001 there")));
        QVERIFY(release.ok);
        QCOMPARE(release.version, version);
        QCOMPARE(release.notes, QStringLiteral("Hello there"));
        const auto mac = selectInstaller(release, QStringLiteral("macos"), QStringLiteral("arm64"));
        QVERIFY(mac);
        QCOMPARE(mac->name, QStringLiteral("Mindarchy-1.2.0-macos-arm64.pkg"));
        QCOMPARE(mac->kind, QStringLiteral("pkg"));
        QVERIFY(!mac->warnUnsigned);
        const auto intel = selectInstaller(release, QStringLiteral("macos"), QStringLiteral("x86_64"));
        QVERIFY(intel);
        QCOMPARE(intel->name, QStringLiteral("Mindarchy-1.2.0-macos-universal.pkg"));
        const auto windows = selectInstaller(release, QStringLiteral("windows"), QStringLiteral("x64"));
        QVERIFY(windows);
        QCOMPARE(windows->kind, QStringLiteral("exe"));
        QVERIFY(!selectInstaller(release, QStringLiteral("windows"), QStringLiteral("arm64")));
        const auto linuxInstaller = selectInstaller(release, QStringLiteral("omarchy"), QStringLiteral("x86_64"));
        QVERIFY(linuxInstaller);
        QCOMPARE(linuxInstaller->name, QStringLiteral("mindarchy-1.2.0-2-x86_64.pkg.tar.zst"));
        QCOMPARE(selectInstaller(release, QStringLiteral("omarchy"), QStringLiteral("aarch64"))->name, QStringLiteral("mindarchy-1.2.0-1-aarch64.pkg.tar.zst"));
        QVERIFY(!newerRelease(version, release.version));
        QVERIFY(newerRelease(QStringLiteral("1.1.0"), release.version));
    }

    void releaseNotesStayReadable()
    {
        const QString body = QStringLiteral(
            "# Mindarchy 1.2.0\n\n"
            "[Website](https://mindarchy.xyz)\n\n"
            "## Downloads\n\n"
            "| Platform | Architecture | Download |\n"
            "| --- | --- | --- |\n"
            "| macos | arm64 | [Mindarchy-1.2.0-macos-arm64.pkg](https://github.com/kangu/mindarchy/releases/download/v1.2.0/Mindarchy-1.2.0-macos-arm64.pkg) |\n\n"
            "## Installation\n\n"
            "- macOS: use the PKG installer.\n");
        const Release release = parseGithubRelease(releaseJson(QStringLiteral("v1.2.0"), QJsonArray(), false, body));
        QVERIFY(release.ok);
        QCOMPARE(release.notes, QStringLiteral(
            "Mindarchy 1.2.0\n\n"
            "Website — https://mindarchy.xyz\n\n"
            "Downloads\n\n"
            "Platform · Architecture · Download\n"
            "macos · arm64 · Mindarchy-1.2.0-macos-arm64.pkg\n\n"
            "Installation\n\n"
            "- macOS: use the PKG installer."));
    }

    void unsignedPackageIsUsedWhenItIsTheOnlyBuild()
    {
        QJsonArray assets{
            asset(QStringLiteral("Mindarchy-1.2.0-macos-arm64-unsigned.dmg"), download(QStringLiteral("Mindarchy-1.2.0-macos-arm64-unsigned.dmg"))),
        };
        const Release release = parseGithubRelease(releaseJson(QStringLiteral("v1.2.0"), assets));
        const auto mac = selectInstaller(release, QStringLiteral("macos"), QStringLiteral("arm64"));
        QVERIFY(mac);
        QCOMPARE(mac->kind, QStringLiteral("dmg"));
        QVERIFY(mac->warnUnsigned);
    }

    void rejectsUnusableReleases()
    {
        QVERIFY(!parseGithubRelease(releaseJson(QStringLiteral("v1.2.0"), {}, true)).ok);
        QJsonArray assets{asset(QStringLiteral("SHA256SUMS"), download(QStringLiteral("SHA256SUMS")))};
        QVERIFY(!parseGithubRelease(releaseJson(QStringLiteral("1.2.0"), assets)).ok);
        QJsonArray duplicates{
            asset(QStringLiteral("SHA256SUMS"), download(QStringLiteral("SHA256SUMS"))),
            asset(QStringLiteral("SHA256SUMS"), download(QStringLiteral("SHA256SUMS"))),
        };
        QCOMPARE(parseGithubRelease(releaseJson(QStringLiteral("v1.2.0"), duplicates)).error, QStringLiteral("The release lists duplicate files."));
        QVERIFY(!isReleaseAssetUrl(QUrl(QStringLiteral("https://github.com/other/mindarchy/releases/download/v1/a.pkg"))));
        QVERIFY(!isReleaseAssetUrl(QUrl(QStringLiteral("https://user:pass@github.com/kangu/mindarchy/releases/download/v1/a.pkg"))));
        QVERIFY(isReleaseAssetUrl(QUrl(download(QStringLiteral("a.pkg")))));
        QVERIFY(isLatestReleaseUrl(latestReleaseUrl()));
        QVERIFY(isTransferUrl(QUrl(QStringLiteral("https://objects.githubusercontent.com/github-production-release-asset/1?token=abc"))));
        QVERIFY(!isTransferUrl(QUrl(QStringLiteral("https://evil.example/a"))));
    }

    void checksumFile()
    {
        const QByteArray bytes = "mindarchy";
        const QString hex = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        const auto sums = parseChecksums(QStringLiteral("# comment\n%1  Mindarchy.pkg\nnot-a-sum\n%2 *other.bin\n").arg(hex, QString(64, QLatin1Char('a'))));
        QCOMPARE(sums.value(QStringLiteral("Mindarchy.pkg")), hex);
        QCOMPARE(sums.value(QStringLiteral("other.bin")), QString(64, QLatin1Char('a')));
        QVERIFY(checksumMatches(hex, hex.toUpper()));
        QVERIFY(!checksumMatches(hex, QString(64, QLatin1Char('b'))));
        QVERIFY(!checksumMatches(hex, QStringLiteral("short")));
    }

    void installScriptsQuotePathsAndWait()
    {
        InstallPlan plan;
        plan.packagePath = QStringLiteral("/tmp/My Updates/Mindarchy-1.2.0.pkg");
        plan.readyPath = QStringLiteral("/tmp/My Updates/ready");
        plan.cancelPath = QStringLiteral("/tmp/My Updates/cancel");
        plan.failurePath = QStringLiteral("/tmp/My Updates/failure.txt");
        plan.waitPid = 4321;
        plan.userId = 501;
        plan.kind = QStringLiteral("pkg");
        const QString script = installScript(plan);
        QVERIFY(script.contains(QStringLiteral("#!/bin/sh")));
        QVERIFY(script.contains(shellQuote(plan.packagePath)));
        QVERIFY(script.contains(QStringLiteral("while kill -0 4321")));
        QVERIFY(script.contains(QStringLiteral("/usr/sbin/installer -pkg")));
        QVERIFY(script.contains(QStringLiteral("/bin/launchctl asuser 501")));
        QString stripped = script;
        stripped.replace(shellQuote(plan.packagePath), QString());
        QVERIFY(!stripped.contains(plan.packagePath));

        plan.kind = QStringLiteral("dmg");
        const QString disk = installScript(plan);
        QVERIFY(disk.contains(QStringLiteral("hdiutil attach")));
        QVERIFY(disk.contains(QStringLiteral("Mindarchy.app")));

        plan.kind = QStringLiteral("pacman");
        plan.packagePath = QStringLiteral("/tmp/mindarchy-1.2.0-1-x86_64.pkg.tar.zst");
        const QString package = installScript(plan);
        QVERIFY(package.contains(QStringLiteral("pacman -U --noconfirm")));
        QVERIFY(package.contains(QStringLiteral("runuser -u \"#501\"")));

        plan.kind = QStringLiteral("exe");
        plan.packagePath = QStringLiteral("C:/Users/Mindarchy Setup/Mindarchy-1.2.0-windows-x64-setup.exe");
        const QString windows = installScript(plan);
        QVERIFY(windows.contains(QStringLiteral("/VERYSILENT")));
        QVERIFY(windows.contains(QStringLiteral("{8BF45D6C-53F3-4AF0-B3D2-64A39CB58F1D}_is1")));
        QVERIFY(windows.contains(QStringLiteral("'C:/Users/Mindarchy Setup/Mindarchy-1.2.0-windows-x64-setup.exe'")));
        QVERIFY(windows.contains(QStringLiteral("Get-Process -Id 4321")));

        plan.packagePath = QStringLiteral("/tmp/bad\nname.pkg");
        plan.kind = QStringLiteral("pkg");
        QVERIFY(installScript(plan).isEmpty());
        QCOMPARE(appleAdministratorCommand(QStringLiteral("/tmp/My Updates/install.sh")),
                 QStringLiteral("do shell script \"/bin/sh \" & quoted form of \"/tmp/My Updates/install.sh\" with administrator privileges"));
    }

    void startupCheckStaysIdleOffscreen()
    {
        AppUpdater updater;
        QCOMPARE(updater.currentVersion(), QCoreApplication::applicationVersion());
        updater.checkOnStartup();
        QCOMPARE(updater.phase(), QStringLiteral("idle"));
        updater.dismiss();
        QCOMPARE(updater.phase(), QStringLiteral("idle"));
    }
};

QTEST_MAIN(UpdaterTest)
#include "updater_test.moc"
