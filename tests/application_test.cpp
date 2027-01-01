#include "testsettings.h"
#include "macapplication.h"
#include "canvas.h"
#include "shelltheme.h"
#include "tabshortcuts.h"
#include "viewportstate.h"
#include "sharecoordinator.h"
#include "appidentity.h"
#include <QQuickStyle>
#include <QQmlContext>
#include <QQuickWindow>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QtTest>
#include <QTextDocument>
#include <QProcess>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
static QString testThemeDirectory;
class ApplicationTest : public QObject {
    Q_OBJECT
public:
    ApplicationTest() { isolateTestSettings(); }
private slots:
#ifdef Q_OS_LINUX
    void updaterFollowsBuildOption() {
        QTemporaryDir directory;
        MacApplication app(directory.path());
        app.start({}, true);
        auto *workspace = app.activeWorkspace();
        QVERIFY(workspace);
        auto *context = qmlContext(workspace);
        QVERIFY(context);
        auto *updater = context->contextProperty("appUpdater").value<QObject *>();
        auto *menu = workspace->findChild<QObject *>("applicationMenu");
        auto *help = workspace->findChild<QObject *>("desktopHelpMenu");
        auto *action = workspace->findChild<QQuickItem *>("checkForUpdatesAction");
        QVERIFY(menu && help && action);
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(help, "open"));
        QTRY_VERIFY(help->property("opened").toBool());
#ifdef MINDARCHY_OMARCHY_UPDATES
        QVERIFY(!updater);
        QVERIFY(context->contextProperty("omarchyUpdates").value<QObject *>());
        QVERIFY(!action->isVisible());
        QCOMPARE(action->implicitHeight(), 0);
#else
        QVERIFY(updater);
        QVERIFY(!context->contextProperty("omarchyUpdates").isValid());
        QVERIFY(action->isVisible());
        QVERIFY(action->implicitHeight() > 0);
#endif
    }
#endif
    void failedExternalOpenShowsError_data() {
        QTest::addColumn<int>("mode");
        QTest::newRow("startup") << 0;
        QTest::newRow("welcome") << 1;
        QTest::newRow("existing-document") << 2;
    }
    void failedExternalOpenShowsError() {
        QFETCH(int, mode);
        QTemporaryDir directory;
        Engine saved;
        const auto path=directory.filePath("Disconnected map.omm");
        QVERIFY(saved.save(path));
        QFile file(path); QVERIFY(file.open(QIODevice::ReadOnly));
        auto document=QJsonDocument::fromJson(file.readAll()).object(); file.close();
        auto nodes=document["nodes"].toArray();
        auto root=nodes[0].toObject(); auto children=root["children"].toArray();
        const auto detachedId=children.takeAt(0).toInt(); root["children"]=children; nodes[0]=root;
        for(int i=1;i<nodes.size();++i) {
            auto node=nodes[i].toObject();
            if(node["id"].toInt()==detachedId) { node["parent"]=-1; nodes[i]=node; }
        }
        document["nodes"]=nodes;
        QVERIFY(file.open(QIODevice::WriteOnly|QIODevice::Truncate));
        file.write(QJsonDocument(document).toJson()); file.close();
        MacApplication app(directory.path());
        Engine *original=nullptr;
        if(mode==0) app.start({path},false);
        else {
            app.start({},mode==2);
            if(mode==2) { original=app.activeDocument(); QVERIFY(original->setText(1,"Keep my work")); }
            QVERIFY(!app.openExternal(path));
        }
        auto *home=app.activeWindow(); QVERIFY(home);
        QVERIFY(home->property("welcomeVisible").toBool());
        const auto message=home->property("welcomeErrorText").toString();
        QVERIFY2(message.contains("Disconnected map.omm"),qPrintable(message));
        QVERIFY2(message.contains("disconnected"),qPrintable(message));
        if(original) QCOMPARE(original->nodes().value(1).text,QString("Keep my work"));
    }
    void windowPlacementDoesNotRestoreAnOldSharingServer() {
        QTemporaryDir directory;
        QScopedPointer<QSettings> settings(AppIdentity::windowSettings());
        settings->setValue("sharing/serverUrl", "https://first.example");
        settings->sync();
        {
            MacApplication app(directory.path()); app.start({}, false);
            auto *home = app.activeWindow(); QVERIFY(home);
            QSettings snapshot(home->property("placementFile").toString(), QSettings::IniFormat);
            QVERIFY(!snapshot.contains("sharing/serverUrl"));
            // Older sessions copied all application settings into each window.
            snapshot.setValue("sharing/serverUrl", "https://old.example");
            snapshot.sync();
            auto *share = qobject_cast<ShareCoordinator *>(home->property("sharingCoordinator").value<QObject *>());
            QVERIFY(share && share->chooseServer("https://selected.example"));
            app.tabAction("new");
        }
        settings->sync();
        QCOMPARE(settings->value("sharing/serverUrl").toString(), "https://selected.example");
        settings->remove("sharing/serverUrl");
    }

    void sharedHistoryOpensIntoWelcomeWorkspaceWithoutChangingLocalDocument() {
        QTemporaryDir directory;
        Engine saved; const auto path=directory.filePath("Kept open.omm"); QVERIFY(saved.save(path));
        MacApplication app(directory.path()); app.start({path},false);
        auto *original = app.activeDocument(); QVERIFY(original);
        QVERIFY(original->setText(1, "Unsaved local work"));
        auto *home = app.openWelcomeWindow(); QVERIFY(home); QVERIFY(home->property("welcomeVisible").toBool());
        auto *coordinator = qobject_cast<ShareCoordinator *>(home->property("sharingCoordinator").value<QObject *>());
        QVERIFY(coordinator);
        Engine remote(nullptr, Engine::InitialContent::Blank);
        QVERIFY(remote.setText(1, "Remote shared map"));

        app.openSharedMap("http://share-test.local", "remote-map");
        coordinator->handleMapStateReadyForTest("remote-map", remote.documentBytes(), 1);
        QTRY_VERIFY(!home->property("welcomeVisible").toBool());
        QCOMPARE(app.windows().size(), 2);
        QCOMPARE(original->nodes().value(1).text, QStringLiteral("Unsaved local work"));
        QCOMPARE(app.activeDocument()->nodes().value(1).text, QStringLiteral("Remote shared map"));
        QVERIFY(app.activeDocument() != original);
    }

    void failedSharedHistoryOpenKeepsWelcomeAndExistingDocument() {
        QTemporaryDir directory;
        Engine saved; const auto path=directory.filePath("Kept open.omm"); QVERIFY(saved.save(path));
        MacApplication app(directory.path()); app.start({path},false);
        auto *original = app.activeDocument(); QVERIFY(original);
        QVERIFY(original->setText(1, "Unsaved local work"));
        auto *home = app.openWelcomeWindow(); QVERIFY(home); QVERIFY(home->property("welcomeVisible").toBool());
        auto *coordinator = qobject_cast<ShareCoordinator *>(home->property("sharingCoordinator").value<QObject *>());
        QVERIFY(coordinator);

        app.openSharedMap("http://share-test.local", "invalid-map");
        coordinator->handleMapStateReadyForTest("invalid-map", QByteArray("not a map"), 1);
        QVERIFY(home->property("welcomeVisible").toBool());
        QVERIFY(!home->property("welcomeErrorText").toString().isEmpty());
        QCOMPARE(original->nodes().value(1).text, QStringLiteral("Unsaved local work"));
        QCOMPARE(app.windows().size(), 2);
    }

    void welcomeLaunchReusesHost() {
        QTemporaryDir directory;
        MacApplication app(directory.path()); app.start({},false);
        auto *home=app.activeWindow(); QVERIFY(home);
        QVERIFY(home->property("welcomeVisible").toBool());
        QTest::qWait(100);
        auto *canvas=app.activeWorkspace()->findChild<MindCanvas *>("mindCanvas"); QVERIFY(canvas);
        QVERIFY(!canvas->editing());
        QCOMPARE(app.open(),home);
        QVERIFY(!home->property("welcomeVisible").toBool());
        QCOMPARE(app.windows().size(),1);
        QVERIFY(canvas->editing());
    }

    void welcomeFileOpenReusesHost() {
        QTemporaryDir directory;
        Engine saved; const auto path=directory.filePath("Saved map.omm"); QVERIFY(saved.save(path));
        QSettings views("Mindarchy","Mindarchy");
        const QVariantList expectedView{1.25,345.,-210.};
        views.setValue(ViewportState::keyFor(path),expectedView); views.sync();
        MacApplication app(directory.path()); app.start({},false);
        auto *home=app.activeWindow(); QVERIFY(home->property("welcomeVisible").toBool());
        QCOMPARE(app.open(path),home); QCOMPARE(app.windows().size(),1);
        QVERIFY(!home->property("welcomeVisible").toBool());
        QCOMPARE(app.activeDocument()->nodeCount(),saved.nodeCount());
        auto *canvas=app.activeWorkspace()->findChild<MindCanvas *>("mindCanvas"); QVERIFY(canvas);
        const auto actualView=canvas->persistentView();
        for(int i=0;i<3;++i) QVERIFY(qAbs(actualView[i].toDouble()-expectedView[i].toDouble())<1e-8);
        views.remove(ViewportState::keyFor(path)); views.sync();
    }
    void externalFileOpenKeepsWelcomeAndCreatesDocumentWindow() {
        QTemporaryDir directory;
        Engine saved; const auto path=directory.filePath("Finder open.omm"); QVERIFY(saved.save(path));
        MacApplication app(directory.path()); app.start({},false);
        auto *home=app.activeWindow(); QVERIFY(home && home->property("welcomeVisible").toBool());
        auto *opened=app.openExternal(path); QVERIFY(opened); QVERIFY(opened!=home);
        QVERIFY(home->property("welcomeVisible").toBool());
        QVERIFY(!opened->property("welcomeVisible").toBool());
        QCOMPARE(app.windows().size(),2);
        QCOMPARE(QFileInfo(app.activeDocument()->documentPath()).canonicalFilePath(),QFileInfo(path).canonicalFilePath());
    }
    void applicationLaunchWithAssociatedFileSkipsWelcome() {
        QTemporaryDir directory;
        Engine saved; const auto path=directory.filePath("Opened from shell.omm"); QVERIFY(saved.save(path));
        MacApplication app(directory.path()); app.start({path},false);
        QCOMPARE(app.windows().size(),1);
        QVERIFY(app.activeDocument());
        QCOMPARE(QFileInfo(app.activeDocument()->documentPath()).canonicalFilePath(),QFileInfo(path).canonicalFilePath());
        QVERIFY(!app.activeWindow()->property("welcomeVisible").toBool());
    }
    void externalFileOpenUsesExistingTabGroup() {
        QTemporaryDir directory;
        Engine first; const auto firstPath=directory.filePath("First.omm"); QVERIFY(first.save(firstPath));
        Engine second; const auto secondPath=directory.filePath("Second.omm"); QVERIFY(second.save(secondPath));
        Engine third; const auto thirdPath=directory.filePath("Third.omm"); QVERIFY(third.save(thirdPath));
        MacApplication app(directory.path()); app.start({firstPath,secondPath},true);
        auto *host=app.activeWindow(); QVERIFY(host);
        QCOMPARE(app.windows().size(),2);
        app.tabAction("merge");
        QTRY_COMPARE(host->property("documentTabs").toList().size(),2);
        auto *opened=app.openExternal(thirdPath); QCOMPARE(opened,host);
        QTRY_COMPARE(host->property("documentTabs").toList().size(),3);
        QCOMPARE(app.windows().size(),3);
        QCOMPARE(QFileInfo(app.activeDocument()->documentPath()).canonicalFilePath(),QFileInfo(thirdPath).canonicalFilePath());
    }
    void transientWelcomeEscapeReturnsWithoutCreatingAMap() {
        QTemporaryDir directory;
        MacApplication app(directory.path()); app.start({},true);
        auto *previous=app.activeWindow(); QVERIFY(previous);
        const auto previousId=previous->property("documentTabId").toLongLong();
        QTest::keyClick(previous,Qt::Key_N,Qt::ControlModifier);
        auto *welcome=app.activeWindow(); QVERIFY(welcome && welcome!=previous);
        QTRY_VERIFY(welcome->property("welcomeVisible").toBool());
        QCOMPARE(welcome->property("welcomeReturnDocumentId").toLongLong(),previousId);
        QCOMPARE(app.windows().size(),2);
        QTest::keyClick(welcome,Qt::Key_Escape);
        QTRY_COMPARE(app.windows().size(),1);
        QCOMPARE(app.activeWindow(),previous);
        QCOMPARE(app.activeDocument()->documentPath(),QString());
        QCOMPARE(app.activeWindow()->property("documentTabId").toLongLong(),previousId);
        auto *welcomeWithBack=app.openWelcomeWindow(true); QVERIFY(welcomeWithBack && welcomeWithBack!=previous);
        welcomeWithBack->resize(1380,900);
        QTRY_VERIFY(welcomeWithBack->property("welcomeVisible").toBool());
        auto *back=welcomeWithBack->findChild<QQuickItem *>("welcomeBack"); QVERIFY(back && back->isVisible());
        QTest::mouseClick(welcomeWithBack,Qt::LeftButton,Qt::NoModifier,back->mapToItem(welcomeWithBack->contentItem(),back->boundingRect().center()).toPoint());
        QTRY_COMPARE(app.windows().size(),1);
        QCOMPARE(app.activeWindow(),previous);
    }
    void welcomeWindowPreservesActiveDocument() {
        QTemporaryDir directory;
        Engine saved; const auto path=directory.filePath("Kept open.omm"); QVERIFY(saved.save(path));
        MacApplication app(directory.path()); app.start({path},false);
        auto *documentWindow=app.activeWindow(); QVERIFY(documentWindow);
        auto *document=app.activeDocument(); QVERIFY(document);
        document->setText(1,"Unsaved work stays open");
        auto *homeWindow=app.openWelcomeWindow();
        QVERIFY(homeWindow); QVERIFY(homeWindow!=documentWindow);
        QVERIFY(homeWindow->property("welcomeVisible").toBool());
        QVERIFY(documentWindow->isVisible());
        QCOMPARE(app.windows().size(),2);
        QCOMPARE(document->selectedText(),QString("Unsaved work stays open"));
        app.activate(documentWindow->property("documentTabId").toLongLong());
        QCOMPARE(app.activeWindow(),documentWindow);
        QCOMPARE(app.activeDocument(),document);
    }
    void standaloneHomepageRunnerRestoresCamera() {
        QTemporaryDir directory;
        Engine map; const auto path=directory.filePath("Viewport.omm"); QVERIFY(map.save(path));
        const QVariantList expected{1.75,345.,-210.};
        QSettings settings("Mindarchy","Mindarchy"); settings.setValue(ViewportState::keyFor(path),expected); settings.sync();
#ifdef Q_OS_MACOS
        const auto binary=QCoreApplication::applicationDirPath()+"/mindarchy.app/Contents/MacOS/mindarchy";
#elif defined(Q_OS_WIN)
        const auto binary=QCoreApplication::applicationDirPath()+"/mindarchy.exe";
#else
        const auto binary=QCoreApplication::applicationDirPath()+"/mindarchy";
#endif
        const auto imagePath=directory.filePath("view.png");
        QProcess process; auto environment=QProcessEnvironment::systemEnvironment();
        environment.insert("QT_QPA_PLATFORM","offscreen"); process.setProcessEnvironment(environment);
        process.start(binary,{"--no-window-state","--document",path,"--screenshot",imagePath,"--quit-after","2200"});
        QVERIFY(process.waitForStarted()); QVERIFY(process.waitForFinished(15000));
        QCOMPARE(process.exitCode(),0);
        const QImage screenshot(imagePath); QVERIFY(!screenshot.isNull());
        const auto actual=QJsonDocument::fromJson(screenshot.text("MindarchyViewport").toUtf8()).array().toVariantList();
        QCOMPARE(actual.size(),3);
        settings.remove(ViewportState::keyFor(path)); settings.sync();
        for(int i=0;i<3;++i) QVERIFY2(qAbs(actual[i].toDouble()-expected[i].toDouble())<1e-8,qPrintable(QString("Camera component %1: got %2, expected %3").arg(i).arg(actual[i].toDouble()).arg(expected[i].toDouble())));
    }
    void closeAndReopenThroughWelcomeRestoresCamera() {
        QTemporaryDir directory;
        Engine map; const auto path=directory.filePath("Camera roundtrip.omm"); QVERIFY(map.save(path));
        MacApplication app(directory.path()); app.start({path},false);
        auto *canvas=app.activeWorkspace()->findChild<MindCanvas *>("mindCanvas"); QVERIFY(canvas);
        QTest::qWait(150);
        canvas->resetZoom(); canvas->zoomIn(); canvas->panBy(267,-143);
        const auto expected=canvas->persistentView();
        // Close before the persistence debounce has fired.
        QMetaObject::invokeMethod(app.activeWindow(),"approveClose"); QTRY_COMPARE(app.windows().size(),0);
        QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        app.reopen(); QVERIFY(app.activeWindow()->property("welcomeVisible").toBool());
        auto *home=app.activeWindow()->findChild<QObject *>("welcomeScreen"); QVERIFY(home);
        QVERIFY(QMetaObject::invokeMethod(home,"openMap",Q_ARG(QVariant,path)));
        QTRY_VERIFY(!app.activeWindow()->property("welcomeVisible").toBool());
        canvas=app.activeWorkspace()->findChild<MindCanvas *>("mindCanvas"); QVERIFY(canvas);
        // Verify after delayed QML initialization, layout and persistence timers.
        QTest::qWait(700);
        QVERIFY(!canvas->editing());
        const auto actual=canvas->persistentView();
        for(int i=0;i<3;++i) QVERIFY(qAbs(actual[i].toDouble()-expected[i].toDouble())<1e-8);
    }
    void shortcutMapping_data() {
        QTest::addColumn<bool>("mac");
        QTest::newRow("Omarchy-Linux-Windows") << false;
        QTest::newRow("macOS") << true;
    }
    void shortcutMapping() {
        QFETCH(bool,mac);
        const auto cycle=mac?Qt::MetaModifier:Qt::ControlModifier;
        QCOMPARE(TabShortcuts::action(Qt::Key_T,Qt::ControlModifier,mac),QString("new"));
        QCOMPARE(TabShortcuts::action(Qt::Key_N,Qt::ControlModifier,mac),QString("window"));
        QCOMPARE(TabShortcuts::action(Qt::Key_W,Qt::ControlModifier,mac),QString("close"));
        QCOMPARE(TabShortcuts::action(Qt::Key_Tab,cycle,mac),QString("next"));
        QCOMPARE(TabShortcuts::action(Qt::Key_Tab,cycle|Qt::ShiftModifier,mac),QString("previous"));
        QCOMPARE(TabShortcuts::action(Qt::Key_Backtab,cycle|Qt::ShiftModifier,mac),QString("previous"));
        QVERIFY(TabShortcuts::action(Qt::Key_Tab,Qt::NoModifier,mac).isEmpty());
        QVERIFY(TabShortcuts::action(Qt::Key_T,Qt::ControlModifier|Qt::AltModifier,mac).isEmpty());
        if(mac) QVERIFY(TabShortcuts::action(Qt::Key_Tab,Qt::ControlModifier,mac).isEmpty());
        QCOMPARE(TabShortcuts::help(mac).size(),5);
    }
    void shortcutsFromFocusedEditors_data() {
        QTest::addColumn<QString>("target");
        for(const char *name:{"mindCanvas","titleEditor","notesEditor","mindmapSearchField","outlineSidebar","inspectorSidebar"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }
    void shortcutsFromFocusedEditors() {
        QFETCH(QString,target);
        QTemporaryDir directory;
        MacApplication app(directory.path()); app.start({},true); QTest::qWait(100);
        auto *host=app.activeWindow(); auto *first=app.activeDocument();
        auto *surface=app.activeWorkspace();
        const auto firstId=host->property("documentTabId").toLongLong();
        app.tabAction("new"); QTest::qWait(100); auto *second=app.activeDocument();
        app.activate(firstId); host->setProperty("outlineVisible",true); host->setProperty("inspectorVisible",true);
        auto *canvas=surface->findChild<MindCanvas *>("mindCanvas");
        if(target=="titleEditor") { canvas->beginEdit(1); surface->findChild<QQuickItem *>(target)->setProperty("text","Edited first"); }
        if(target=="notesEditor") surface->findChild<QQuickItem *>(target)->setProperty("text","Uncommitted notes");
        if(target=="mindmapSearchField") surface->setProperty("searchOpen",true);
        auto *focus=surface->findChild<QQuickItem *>(target); QVERIFY(focus);
        focus->forceActiveFocus(); QTRY_VERIFY(focus->hasActiveFocus());
        const auto cycle=TabShortcuts::nativeMac?Qt::MetaModifier:Qt::ControlModifier;
        QTest::keyClick(host,Qt::Key_Tab,cycle); QCOMPARE(app.activeDocument(),second);
        QTest::keyClick(host,Qt::Key_Backtab,cycle|Qt::ShiftModifier); QCOMPARE(app.activeDocument(),first);
        if(target=="titleEditor") { QTextDocument text; text.setHtml(first->selectedText()); QCOMPARE(text.toPlainText(),QString("Edited first")); }
        if(target=="notesEditor") QCOMPARE(focus->property("text").toString(),QString("Uncommitted notes"));
        focus->forceActiveFocus();
        QTest::keyClick(host,Qt::Key_T,Qt::ControlModifier); QCOMPARE(app.windows().size(),3);
        QTest::qWait(100); QTest::keyClick(host,Qt::Key_W,Qt::ControlModifier); QTRY_COMPARE(app.windows().size(),2);
        while(!app.windows().isEmpty()) { QMetaObject::invokeMethod(app.activeWindow(),"approveClose"); QTest::qWait(30); }
    }
    void rejectedEditAndModalBlockTabCommands() {
        QTemporaryDir directory;
        MacApplication app(directory.path()); app.start({},true); QTest::qWait(100);
        app.tabAction("new"); QTest::qWait(100);
        auto *host=app.activeWindow(); auto *document=app.activeDocument(); auto *surface=app.activeWorkspace();
        auto *canvas=surface->findChild<MindCanvas *>("mindCanvas");
        auto *editor=surface->findChild<QQuickItem *>("titleEditor");
        canvas->beginEdit(1); editor->setProperty("text",QString(17000,'x')); editor->forceActiveFocus();
        const auto cycle=TabShortcuts::nativeMac?Qt::MetaModifier:Qt::ControlModifier;
        QTest::keyClick(host,Qt::Key_Tab,cycle); QCOMPARE(app.activeDocument(),document);
        QTest::keyClick(host,Qt::Key_T,Qt::ControlModifier); QCOMPARE(app.windows().size(),2);
        QVERIFY(canvas->editing());
        editor->setProperty("text","Valid title"); QVERIFY(QMetaObject::invokeMethod(surface,"commitForTabSwitch"));
        auto *dialog=surface->findChild<QObject *>("closeConfirmation"); QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog,"open"));
        QTest::keyClick(host,Qt::Key_Tab,cycle); QCOMPARE(app.activeDocument(),document);
        QTest::keyClick(host,Qt::Key_T,Qt::ControlModifier); QCOMPARE(app.windows().size(),2);
        QVERIFY(QMetaObject::invokeMethod(dialog,"close"));
        surface->setProperty("nativeDialogPending",true);
        QVERIFY(app.requestQuit()); QVERIFY(!app.quitting());
        surface->setProperty("nativeDialogPending",false);
        QTest::keyClick(host,Qt::Key_Tab,cycle); QVERIFY(app.activeDocument()!=document);
        while(!app.windows().isEmpty()) { QMetaObject::invokeMethod(app.activeWindow(),"approveClose"); QTest::qWait(30); }
    }
    void closingTabSelectsNearestLeft_data() {
        QTest::addColumn<int>("closedIndex");
        QTest::addColumn<bool>("reorder");
        QTest::newRow("first-falls-right") << 0 << false;
        QTest::newRow("middle-selects-left") << 2 << false;
        QTest::newRow("last-selects-left") << 3 << false;
        QTest::newRow("respects-reordered-tabs") << 2 << true;
    }
    void closingTabSelectsNearestLeft() {
        QFETCH(int,closedIndex); QFETCH(bool,reorder);
        QTemporaryDir directory;
        MacApplication app(directory.path()); app.start({},true);
        auto *host=app.activeWindow();
        QList<qint64> ids;
        for(int i=0;i<4;++i) {
            if(i) app.tabAction("new");
            QTest::qWait(50);
            ids.append(host->property("documentTabId").toLongLong());
        }
        if(reorder) {
            QMetaObject::invokeMethod(host,"tabMoveRequested",Q_ARG(double,double(ids.last())),Q_ARG(int,1));
            ids.move(3,1);
        }
        // Another window must never become a neighbor in this group.
        QVERIFY(app.open()!=host);
        app.activate(ids[closedIndex]);
        const auto expected=ids[closedIndex ? closedIndex-1 : 1];
        app.tabAction("close");
        QTRY_COMPARE(app.windows().size(),4);
        QCOMPARE(app.activeWindow(),host);
        QCOMPARE(host->property("documentTabId").toLongLong(),expected);
        while(!app.windows().isEmpty()) { QMetaObject::invokeMethod(app.activeWindow(),"approveClose"); QTest::qWait(30); }
    }
    void switchingTabsDoesNotResizeHost() {
        QTemporaryDir directory;
        MacApplication app(directory.path()); app.start({},true); QTest::qWait(100);
        auto *host=app.activeWindow(); QVERIFY(host);
        const auto firstId=host->property("documentTabId").toLongLong();
        host->resize(1112,743); QTest::qWait(50);
        const auto expected=host->geometry();
        const auto state=host->windowState();
        app.tabAction("new"); QTest::qWait(100);
        QCOMPARE(app.activeWindow(),host);
        QCOMPARE(host->geometry(),expected);
        QCOMPARE(host->windowState(),state);
        const auto secondId=host->property("documentTabId").toLongLong();
        QVERIFY(secondId!=firstId);
        app.activate(firstId); QTest::qWait(50);
        QCOMPARE(app.activeWindow(),host);
        QCOMPARE(host->property("documentTabId").toLongLong(),firstId);
        QCOMPARE(host->geometry(),expected);
        QCOMPARE(host->windowState(),state);
        app.activate(secondId); QTest::qWait(50);
        QCOMPARE(host->property("documentTabId").toLongLong(),secondId);
        QCOMPARE(host->geometry(),expected);
        QCOMPARE(host->windowState(),state);
#ifdef Q_OS_MACOS
        if(QGuiApplication::platformName()=="cocoa") {
            host->showMaximized(); QTRY_VERIFY(host->windowState()==Qt::WindowMaximized || host->visibility()==QWindow::Maximized);
            const auto maximized=host->geometry();
            app.activate(firstId); QTest::qWait(50);
            QVERIFY(host->windowState()==Qt::WindowMaximized || host->visibility()==QWindow::Maximized);
            QCOMPARE(host->geometry(),maximized);
            host->showNormal(); QTest::qWait(50);
        }
#endif
        while(!app.windows().isEmpty()) { QMetaObject::invokeMethod(app.activeWindow(),"approveClose"); QTest::qWait(30); }
    }
    void inactiveDetachAndCancelledClose() {
        QTemporaryDir directory;
        MacApplication app(directory.path()); app.start({},true);
        QTest::qWait(150);
        auto *first=app.activeDocument();
        auto firstId=app.activeWindow()->property("documentTabId").toLongLong();
        app.tabAction("new"); QTest::qWait(100);
        auto *second=app.activeDocument();
        auto secondId=app.activeWindow()->property("documentTabId").toLongLong();
        app.activate(firstId);
        app.tabAction("detach",secondId);
        QCOMPARE(app.activeDocument(),second);
        QCOMPARE(app.activeWindow()->property("documentTabs").toList().size(),1);
        app.tabAction("merge");
        app.activate(firstId);
        QQmlEngine::contextForObject(app.activeWorkspace())->parentContext()->setContextProperty("nativeCloseAvailable",false);
        app.activate(secondId);
        QQmlEngine::contextForObject(app.activeWorkspace())->parentContext()->setContextProperty("nativeCloseAvailable",false);
        app.activate(firstId);
        second->setText(1,"Unsaved second");
        app.tabAction("close",secondId);
        QCOMPARE(app.activeDocument(),second);
        // Cancel the dialog through the document, retaining both docs and the
        // previously active map. Use QML confirmation for deterministic testing.
        QMetaObject::invokeMethod(app.activeWorkspace(),"cancelClose");
        QTRY_COMPARE(app.activeDocument(),first);
        QCOMPARE(app.windows().size(),2);
        while(!app.windows().isEmpty()) { QMetaObject::invokeMethod(app.activeWindow(),"approveClose"); QTest::qWait(30); }
    }
    void unfinishedTabsRecoverInOrder() {
        QTemporaryDir directory;
        QStringList expected;
        {
            MacApplication app(directory.path()); app.start({},true);
            for(int i=0;i<3;++i) {
                if(i) app.tabAction("new");
                QTest::qWait(100);
                app.activeWorkspace()->findChild<MindCanvas *>("mindCanvas")->commitEditing(QString("Map %1").arg(i));
                QVERIFY(app.activeDocument()->save(directory.filePath(QString("Map %1.omm").arg(i))));
                app.activeDocument()->setNotes("Unfinished notes");
            }
            auto *host=app.activeWindow();
            QMetaObject::invokeMethod(host,"tabMoveRequested",Q_ARG(double,host->property("documentTabId").toDouble()),Q_ARG(int,0));
            for(const auto &entry:host->property("documentTabs").toList()) expected.append(entry.toMap().value("title").toString());
            QCOMPARE(expected.first(),QString("Map 2"));
            QVERIFY(app.requestQuit()); QTRY_COMPARE(app.windows().size(),0);
            QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        }
        {
            MacApplication app(directory.path()); app.start({},false);
            QStringList actual;
            for(const auto &entry:app.activeWindow()->property("documentTabs").toList()) actual.append(entry.toMap().value("title").toString());
            QCOMPARE(actual,expected);
            QCOMPARE(app.activeDocument()->documentName(),QString("Map 2"));
            while(!app.windows().isEmpty()) { QMetaObject::invokeMethod(app.activeWindow(),"approveClose"); QTest::qWait(30); }
        }
    }
    void groupsCycleDetachCloseAndRecover() {
        QTemporaryDir directory;
        testThemeDirectory=directory.filePath("colors"); QDir().mkpath(testThemeDirectory+"/theme");
        {
            MacApplication app(directory.path()); app.start({},true);
            auto *host=app.activeWindow(); QVERIFY(host);
            auto *firstSurface=app.activeWorkspace();
            auto *firstCanvas=firstSurface->findChild<MindCanvas *>("mindCanvas");
            QTRY_VERIFY(firstCanvas->editing()); QVERIFY(firstCanvas->commitEditing("First"));
            const auto firstId=host->property("documentTabId").toLongLong();
            auto *firstEngine=app.activeDocument();
            QTest::keyClick(host,Qt::Key_T,Qt::ControlModifier); QTRY_COMPARE(app.windows().size(),2);
            QCOMPARE(app.activeWindow(),host);
            auto *secondSurface=app.activeWorkspace(); QVERIFY(secondSurface!=firstSurface);
            auto *secondCanvas=secondSurface->findChild<MindCanvas *>("mindCanvas");
            QTRY_VERIFY(secondCanvas->editing()); QVERIFY(secondCanvas->commitEditing("Second"));
            auto *secondEngine=app.activeDocument();
            QCOMPARE(host->property("documentTabs").toList().size(),2);
            const auto cycle=TabShortcuts::nativeMac?Qt::MetaModifier:Qt::ControlModifier;
            QTest::keyClick(host,Qt::Key_Tab,cycle); QCOMPARE(app.activeDocument(),firstEngine);
            QTest::keyClick(host,Qt::Key_Backtab,cycle|Qt::ShiftModifier); QCOMPARE(app.activeDocument(),secondEngine);
            QCOMPARE(app.activeWindow(),host); QVERIFY(host->isVisible());
            // Reordering changes navigation order without replacing documents.
            const auto secondId=host->property("documentTabId").toDouble();
            QMetaObject::invokeMethod(host,"tabMoveRequested",Q_ARG(double,secondId),Q_ARG(int,0));
            QCOMPARE(host->property("documentTabs").toList().first().toMap().value("id").toDouble(),secondId);
            QCOMPARE(app.activeDocument(),secondEngine);
            const auto previous=app.activeDocument();
            QTest::keyClick(host,Qt::Key_N,Qt::ControlModifier); QTRY_COMPARE(app.windows().size(),3);
            auto *third=app.activeWindow(); QVERIFY(third!=host); QVERIFY(third->property("welcomeVisible").toBool());
            QVERIFY(app.activeDocument()!=previous);
            auto *thirdSurface=app.activeWorkspace();
            auto *thirdCanvas=thirdSurface->findChild<MindCanvas *>("mindCanvas");
            QVERIFY(!thirdCanvas->editing());
            QVERIFY(QMetaObject::invokeMethod(third,"startWelcomeMap"));
            QTRY_VERIFY(!third->property("welcomeVisible").toBool());
            QTRY_VERIFY(thirdCanvas->editing()); QVERIFY(thirdCanvas->commitEditing("Third"));
            app.tabAction("merge"); QCOMPARE(third->property("documentTabs").toList().size(),3);
            app.tabAction("detach"); QCOMPARE(app.activeWindow()->property("documentTabs").toList().size(),1);
            QCOMPARE(app.activeWorkspace(),thirdSurface);
            app.activate(firstId); QCOMPARE(app.activeWorkspace(),firstSurface);
            app.tabAction("new");
            QMetaObject::invokeMethod(app.activeWindow(),"approveClose"); QTRY_COMPARE(app.windows().size(),3);
            app.activate(firstId); QCOMPARE(app.activeWindow()->property("documentTabs").toList().size(),2);
            QVERIFY(app.requestQuit()); QTRY_COMPARE(app.windows().size(),0);
            QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        }
        {
            MacApplication restored(directory.path()); restored.start({},false);
            QCOMPARE(restored.windows().size(),3);
            int grouped=0,visible=0;
            for(auto *window:QGuiApplication::allWindows()) if(!window->property("macDocumentWindowId").isNull()) {
                if(window->property("documentTabs").toList().size()==2) ++grouped;
                if(window->isVisible()) ++visible;
            }
            QCOMPARE(grouped,1); QCOMPARE(visible,2);
            while(!restored.windows().isEmpty()) { QMetaObject::invokeMethod(restored.activeWindow(),"approveClose"); QTest::qWait(30); }
        }
    }
};
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv); QQuickStyle::setStyle("Basic");
    qmlRegisterSingletonType<ShellTheme>("Mindarchy",1,0,"ShellTheme",[](QQmlEngine *,QJSEngine *) -> QObject * { return new ShellTheme(testThemeDirectory); });
    qmlRegisterUncreatableType<Engine>("Mindarchy",1,0,"Engine","Provided by application");
    qmlRegisterType<MindCanvas>("Mindarchy",1,0,"MindCanvas");
    ApplicationTest test; return QTest::qExec(&test,argc,argv);
}
#include "application_test.moc"
