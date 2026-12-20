#include "omarchyicon.h"
#include <QSaveFile>
#include <QTemporaryDir>
#include <QtTest>

class OmarchyIconTest : public QObject {
    Q_OBJECT
  private slots:
    void respectsCustomAndPackagedIcons() {
        QTemporaryDir home;
        const QString stock = home.filePath("stock"), user = home.filePath("user");
        QVERIFY(QDir().mkpath(stock + "/papercraft"));
        QVERIFY(QDir().mkpath(stock + "/arcade"));
        QVERIFY(QDir().mkpath(user + "/papercraft"));
        QFile custom(user + "/papercraft/org.mindarchy.app.svg");
        QVERIFY(custom.open(QIODevice::WriteOnly));
        custom.close();
        QFile packaged(stock + "/arcade/org.mindarchy.app.svg.tpl");
        QVERIFY(packaged.open(QIODevice::WriteOnly));
        packaged.close();
        QVERIFY(!OmarchyIcon::installTemplates(stock, user));
        QVERIFY(!QFile::exists(custom.fileName() + ".tpl"));
        QVERIFY(!QFile::exists(user + "/arcade"));
    }

    void followsTheRenderedIconAndRestoresOriginal() {
        QTemporaryDir home;
        const QString stock = home.filePath("stock"), user = home.filePath("user");
        QVERIFY(QDir().mkpath(stock + "/papercraft"));
        QVERIFY(QDir().mkpath(stock + "/arcade"));
        QVERIFY(OmarchyIcon::installTemplates(stock, user));
        QVERIFY(!OmarchyIcon::installTemplates(stock, user));
        QVERIFY(!QFile::exists(user + "/original"));

        QFile revision(home.filePath("icons.revision"));
        const QString icon = home.filePath("org.mindarchy.app.svg");
        const QIcon original(":/assets/icons/mindarchy-128.png");
        QFileSystemWatcher watcher;
        OmarchyIcon::followIcon(watcher, revision.fileName(), icon, original);
        QCOMPARE(QGuiApplication::windowIcon().cacheKey(), original.cacheKey());

        for (const QString &set : {QStringLiteral("papercraft"), QStringLiteral("arcade")}) {
            QFile source(user + "/" + set + "/org.mindarchy.app.svg.tpl");
            QVERIFY(QFileInfo(source).isWritable());
            QVERIFY(source.open(QIODevice::ReadOnly));
            const QByteArray mark = set == "papercraft" ? "#eed49f" : "#8839ef";
            auto svg = source.readAll();
            svg.replace("{{ icon_mark }}", mark).replace("{{ icon_main }}", "#8aadf4")
                .replace("{{ icon_main_end }}", "#9db8f4").replace("{{ icon_body }}", "#1e2030")
                .replace("{{ icon_edge }}", "#5b6078").replace("{{ icon_shadow }}", "#181926");
            QVERIFY(!svg.contains("{{"));
            QSaveFile output(icon);
            QVERIFY(output.open(QIODevice::WriteOnly));
            QCOMPARE(output.write(svg), svg.size());
            QVERIFY(output.commit());
            QVERIFY(revision.open(QIODevice::WriteOnly));
            QVERIFY(revision.write(set.toUtf8()) > 0);
            revision.close();
            auto image = [] { return QGuiApplication::windowIcon().pixmap(QSize(64, 64), 1.0).toImage(); };
            QTRY_COMPARE(image().pixelColor(32, 44), QColor(QString::fromLatin1(mark)));
            const auto rendered = image();
            const QColor body("#1e2030");
            QCOMPARE(rendered.pixelColor(32, 33), body);
            for (int x : {27, 36}) QVERIFY(rendered.pixelColor(x, 33) != body);
            for (int x : {19, 44}) QVERIFY(rendered.pixelColor(x, 20) != body);
            QCOMPARE(rendered.pixelColor(0, 0).alpha(), 0);
        }
        QVERIFY(QFile::remove(icon));
        QVERIFY(revision.open(QIODevice::WriteOnly));
        QVERIFY(revision.write("original") > 0);
        revision.close();
        QTRY_COMPARE(QGuiApplication::windowIcon().cacheKey(), original.cacheKey());
    }
};

QTEST_MAIN(OmarchyIconTest)
#include "omarchyicon_test.moc"
