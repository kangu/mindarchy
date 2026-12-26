#include <QtTest>
#include <QProcess>
#include <QTemporaryDir>
#include "../src/collaboration/sharesettings.h"
#include "../src/appidentity.h"

class ShareSettingsTest : public QObject {
    Q_OBJECT
    QTemporaryDir settingsDirectory;
private slots:
    void initTestCase() {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        const QString path = qEnvironmentVariable("MINDARCHY_SETTINGS_TEST_PATH", settingsDirectory.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, path);
        QScopedPointer<QSettings> settings(AppIdentity::windowSettings());
        QCOMPARE(QFileInfo(settings->fileName()).absoluteDir().absolutePath(), QDir(path).filePath("Mindarchy"));
    }
    void serverChoiceSurvivesProcessRestart() {
        const QString expected = "https://custom.example";
        if (qEnvironmentVariableIsSet("MINDARCHY_SETTINGS_TEST_PATH")) {
            QCOMPARE(ShareSettings().serverUrl(), expected);
            return;
        }
        ShareSettings share;
        share.setCustomUrl(expected);
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("MINDARCHY_SETTINGS_TEST_PATH", settingsDirectory.path());
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), {"serverChoiceSurvivesProcessRestart"});
        QVERIFY(child.waitForFinished(10000));
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QVERIFY2(child.exitCode() == 0, child.readAllStandardOutput().constData());
    }
    void defaultsAndPresets() {
        QSettings *settings = AppIdentity::windowSettings();
        settings->remove("sharing/serverUrl");
        settings->sync();
        ShareSettings share;
        QCOMPARE(share.presets(), (QStringList{"https://share.mindarchy.xyz", "http://localhost:8080"}));
        QCOMPARE(share.serverUrl(), "https://share.mindarchy.xyz");
    }
    void legacyDefaultIsMigrated() {
        QScopedPointer<QSettings> settings(AppIdentity::windowSettings());
        settings->setValue("sharing/serverUrl", "share.mindarchy.xyz");
        settings->sync();
        QCOMPARE(ShareSettings().serverUrl(), "https://share.mindarchy.xyz");
        settings->sync();
        QCOMPARE(settings->value("sharing/serverUrl").toString(), "https://share.mindarchy.xyz");
    }
    void persistenceAndCustom() {
        ShareSettings share;
        share.setServerUrl("http://localhost:8080");
        QCOMPARE(AppIdentity::windowSettings()->value("sharing/serverUrl").toString(), "http://localhost:8080");
        QCOMPARE(ShareSettings().serverUrl(), "http://localhost:8080");
        share.setCustomUrl("http://192.168.1.10:8080");
        QCOMPARE(share.serverUrl(), "http://192.168.1.10:8080");
        QCOMPARE(AppIdentity::windowSettings()->value("sharing/serverUrl").toString(), "http://192.168.1.10:8080");
        share.setServerUrl("http://localhost:8080");
    }
    void commandLineOverrideIsProcessOnly() {
        QSettings *settings = AppIdentity::windowSettings();
        const QString backup = settings->value("sharing/serverUrl", "https://share.mindarchy.xyz").toString();
        ShareSettings::applyCommandLineOverride("http://override.example:9999");
        QCOMPARE(ShareSettings().serverUrl(), QString("http://override.example:9999"));
        QCOMPARE(settings->value("sharing/serverUrl").toString(), backup);
        ShareSettings::applyCommandLineOverride(QString());
        QCOMPARE(ShareSettings().serverUrl(), backup);
    }
};
QTEST_MAIN(ShareSettingsTest)
#include "sharesettings_test.moc"
