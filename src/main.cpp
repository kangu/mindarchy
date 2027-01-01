#include <QtGlobal>
#include "macapplication.h"
#include "shelltheme.h"
#ifdef Q_OS_LINUX
#include "omarchyicon.h"
#endif
#ifdef Q_OS_WIN
#include "windowsdialogs.h"
#include "windowmenubar.h"
#endif
#include "viewportstate.h"
#include "canvas.h"
#include "preview.h"
#include "recentpreview.h"
#include <QFileOpenEvent>
#include <QEventLoop>
#include <QProcess>
#include <functional>
#include "engine.h"
#include "documentsession.h"
#include "documentrecovery.h"
#include "windowplacement.h"
#include "collaboration/sharesettings.h"
#include "collaboration/sharecoordinator.h"
#ifdef MINDARCHY_OMARCHY_UPDATES
#include "omarchyupdates.h"
#else
#include "updater.h"
#endif
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTextDocument>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QSGRendererInterface>
#include <QTimer>
#include <algorithm>
#include <cstdio>
#include <memory>
class DocumentApplication : public QGuiApplication {
public:
    using QGuiApplication::QGuiApplication;
    QStringList pendingFiles;
    std::function<void(QString)> openFile;
    std::function<bool()> requestQuit;
    bool event(QEvent *event) override {
        if (event->type() == QEvent::Quit && requestQuit && requestQuit()) {
            event->ignore();
            return true;
        }
        if(event->type()==QEvent::FileOpen) {
            auto *file=static_cast<QFileOpenEvent *>(event);
            if(!file->url().isLocalFile()) return false;
            const auto path=file->url().toLocalFile();
            if(openFile) openFile(path); else pendingFiles.append(path);
            return true;
        }
        return QGuiApplication::event(event);
    }
};
int main(int argc, char **argv) {
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setSamples(4);
    QSurfaceFormat::setDefaultFormat(format);
    for(int i=1;i<argc;++i) if(QByteArray(argv[i])=="--render-preview") {
        qputenv("QT_QPA_PLATFORM","offscreen");
#ifdef Q_OS_WIN
        // Unlike the native Windows QPA plugin, offscreen needs a font path.
        if (!qEnvironmentVariableIsSet("QT_QPA_FONTDIR"))
            qputenv("QT_QPA_FONTDIR", (qEnvironmentVariable("WINDIR", "C:/Windows") + "/Fonts").toUtf8());
#endif
    }
    DocumentApplication app(argc, argv);
    app.setApplicationName("Mindarchy");
#ifdef MINDMAP_VERSION
    app.setApplicationVersion(MINDMAP_VERSION);
#else
    app.setApplicationVersion("0.1.0");
#endif
    app.setOrganizationName("Mindarchy");
    app.setDesktopFileName("org.mindarchy.app");
    QIcon applicationIcon;
#ifdef Q_OS_MACOS
    applicationIcon.addFile(":/assets/icons/mindarchy-macos-512.png");
#else
    for (int size : {16, 24, 32, 48, 64, 128, 256, 512})
        applicationIcon.addFile(QString(":/assets/icons/mindarchy-%1.png").arg(size));
#endif
    app.setWindowIcon(applicationIcon);
    QQuickStyle::setStyle("Basic");
    QCommandLineParser parser;
    parser.setApplicationDescription(
        "Mindarchy — mind maps, tasks, calendars and meeting notes");
    parser.addOption({"no-window-state", "Use default window geometry without saving placement"});
    parser.addOption({"recover", "Restore an internal recovery snapshot", "path"});
    parser.addOption({"new", "Start a new blank mindmap"});
    parser.addOption({"welcome", "Open a new Mindarchy welcome window"});
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption(
        {"render-benchmark", "Measure 120 pan frames with the complete QML interface"});
    parser.addOption({"benchmark", "Print layout benchmark JSON and exit"});
    parser.addOption({"nodes", "Initial fixture size", "count", "15"});
    parser.addOption({"screenshot", "Capture this application window after startup", "path"});
    parser.addOption({"quit-after", "Exit after milliseconds (test runs)", "ms"});
    parser.addOption({"theme", "Start with a theme ID and show Themes", "id"});
    parser.addOption({"document", "Open an .omm or legacy JSON document", "path"});
    parser.addOption({"share-server", "Server URL override for sharing", "url"});
    parser.addOption({"open-shared-map", "Open a shared map from the sharing server", "map-id"});
    parser.addPositionalArgument("file", "Document to open (.omm or legacy .json)", "[file...]");
    parser.addOption({"render-preview", "Render a document without opening a window", "path"});
    parser.addOption({"preview-output", "PNG output for --render-preview", "path"});
    parser.addOption({"preview-size", "Maximum preview dimension (32–4096 pixels)", "pixels", "1600"});
    parser.process(app);
    QString shareServer = parser.value("share-server");
    if (shareServer.isEmpty()) shareServer = shareServerOverride(argc, argv);
    ShareSettings::applyCommandLineOverride(shareServer);
    Engine document(nullptr, Engine::InitialContent::Blank);
    if(parser.isSet("render-preview")) {
        bool valid=false; int size=parser.value("preview-size").toInt(&valid);
        if(!valid || size<32 || size>4096 || !parser.isSet("preview-output")) {
            fprintf(stderr,"Preview requires --preview-output and size between 32 and 4096\n"); return 2;
        }
        if(!document.open(parser.value("render-preview"))) { fprintf(stderr,"%s\n",qPrintable(document.error())); return 1; }
        return renderMapPreview(document,QSize(size,size)).save(parser.value("preview-output"),"PNG") ? 0 : 1;
    }
    if (parser.isSet("benchmark")) {
        QJsonArray results;
        for (int count : {15, 1000, 10000}) {
            QElapsedTimer t;
            t.start();
            document.loadFixture(count);
            double creation = t.nsecsElapsed() / 1000000.;
            for (QString layout : {"Horizontal", "Vertical", "Compact"}) {
                document.setLayout(layout);
                results.append(QJsonObject{{"nodes", count},
                                           {"layout", layout},
                                           {"layout_ms", document.layoutMs()},
                                           {"fixture_build_ms", creation},
                                           {"visible", document.visibleCount()},
                                           {"width", document.bounds().width()},
                                           {"height", document.bounds().height()}});
            }
        }
        QJsonObject report{{"qt", qVersion()},
                           {"platform", QGuiApplication::platformName()},
                           {"results", results},
                           {"measurement", "Synchronous full layout CPU time, includes text "
                                           "measurement; not frame time or end-to-end latency"}};
        auto bytes = QJsonDocument(report).toJson();
        fwrite(bytes.constData(), 1, bytes.size(), stdout);
        return 0;
    }
    // Interactive Cocoa windows share one process. Diagnostic/headless modes
    // retain the isolated runner below so they never affect an open session.
    if(!parser.isSet("nodes") && !parser.isSet("screenshot") &&
       !parser.isSet("quit-after") && !parser.isSet("render-benchmark") && !parser.isSet("no-window-state")) {
        ShellTheme shellTheme;
        qmlRegisterSingletonInstance("Mindarchy",1,0,"ShellTheme",&shellTheme);
        qmlRegisterUncreatableType<Engine>("Mindarchy",1,0,"Engine","Provided by application");
        qmlRegisterType<MindCanvas>("Mindarchy",1,0,"MindCanvas");
        MacApplication desktop(DocumentSession::defaultDirectory());
        QStringList paths=parser.positionalArguments();
        if(parser.isSet("document")) paths.prepend(parser.value("document"));
        if(parser.isSet("recover")) paths.prepend(parser.value("recover"));
        paths.append(app.pendingFiles); app.pendingFiles.clear(); paths.removeDuplicates();
        // Finder and `open` deliver launch documents as FileOpen events once the
        // Cocoa event loop runs. Collect them BEFORE single-instance forwarding:
        // a second installed/build copy would otherwise forward an empty request
        // and exit before macOS supplies the file it was launched to open.
        if(paths.isEmpty() && !parser.isSet("new") && !parser.isSet("welcome") && QGuiApplication::platformName()=="cocoa") {
            QEventLoop settle;
            QTimer limit; limit.setSingleShot(true);
            QObject::connect(&limit,&QTimer::timeout,&settle,&QEventLoop::quit);
            QObject::connect(&app,&QGuiApplication::applicationStateChanged,&settle,[&](Qt::ApplicationState state) {
                if(state==Qt::ApplicationActive) settle.quit();
            });
            if(app.applicationState()!=Qt::ApplicationActive) { limit.start(1500); settle.exec(); }
            QCoreApplication::processEvents();
            paths.append(app.pendingFiles); app.pendingFiles.clear(); paths.removeDuplicates();
        }
        const auto launch=desktop.startOrForward(paths,parser.isSet("new"),parser.isSet("welcome"));
        if(launch==MacApplication::Launch::Forwarded) return 0;
        if(launch==MacApplication::Launch::Failed) { fprintf(stderr,"%s\n",qPrintable(desktop.error())); return 1; }
#ifdef Q_OS_LINUX
        if (app.platformName() == "wayland" || app.platformName() == "xcb")
            OmarchyIcon::setup(app);
#endif
        app.openFile=[&](QString path) { desktop.openExternal(path); };
        app.requestQuit=[&] { return desktop.requestQuit(); };
        desktop.start(paths,parser.isSet("new"),parser.value("theme"));
#ifndef MINDARCHY_OMARCHY_UPDATES
        desktop.checkForUpdatesOnStartup();
#endif
        return app.exec();
    }
    if (parser.isSet("nodes"))
        document.loadFixture(parser.value("nodes").toInt());
    QStringList files=parser.positionalArguments();
    if(parser.isSet("document")) files.prepend(parser.value("document"));
    files.append(app.pendingFiles); app.pendingFiles.clear(); files.removeDuplicates();
    const bool sessionEnabled = !parser.isSet("nodes") && !parser.isSet("screenshot") &&
        !parser.isSet("quit-after") && !parser.isSet("render-benchmark") && !parser.isSet("no-window-state");
    document.setRecentDirectory(DocumentSession::defaultDirectory());
    const bool recoveryEnabled = sessionEnabled && (QGuiApplication::platformName()=="cocoa" || QGuiApplication::platformName()=="windows");
    QString recoveryFile=parser.value("recover");
    if(!recoveryFile.isEmpty() && (!recoveryEnabled ||
       QFileInfo(recoveryFile).absolutePath()!=QFileInfo(DocumentSession::defaultDirectory()).absoluteFilePath() ||
       QUuid(QFileInfo(recoveryFile).completeBaseName()).isNull())) {
        fprintf(stderr,"Invalid recovery location\n"); return 1;
    }
    const bool restoring = sessionEnabled && files.isEmpty() && !parser.isSet("new") && recoveryFile.isEmpty();
    if (restoring) {
        // Validate before spawning any windows; a missing or corrupt map must
        // not prevent the remaining session (or a blank map) from opening.
        for (const auto &path : DocumentSession::restorePaths(DocumentSession::defaultDirectory(),recoveryEnabled)) {
            Engine candidate(nullptr, Engine::InitialContent::Blank);
            const bool snapshot=recoveryEnabled && path.endsWith(".recovery");
            if (snapshot ? candidate.openRecovery(path) : candidate.open(path)) files.append(path);
            else fprintf(stderr,"Could not restore %s: %s\n",qPrintable(path),qPrintable(candidate.error()));
        }
    }
    auto openInNewInstance=[](QString path) {
        QProcess::startDetached(QCoreApplication::applicationFilePath(), {path.endsWith(".recovery") ? "--recover" : "--document",path});
    };
    QObject::connect(&document,&Engine::openDocumentRequested,&app,openInNewInstance);
    if(recoveryFile.isEmpty() && !files.isEmpty() && recoveryEnabled && files.first().endsWith(".recovery"))
        recoveryFile=files.takeFirst();
    QVariantMap recoveredUi;
    const bool startedWithFile=!files.isEmpty() || !recoveryFile.isEmpty();
    if(!recoveryFile.isEmpty() && !document.openRecovery(recoveryFile,&recoveredUi)) {
        fprintf(stderr,"%s\n",qPrintable(document.error())); return 1;
    }
    if(recoveryFile.isEmpty() && !files.isEmpty() && !document.open(files.takeFirst())) {
        fprintf(stderr,"%s\n",qPrintable(document.error())); return 1;
    }
    std::unique_ptr<DocumentSession> session;
    if (sessionEnabled) {
        session = std::make_unique<DocumentSession>(DocumentSession::defaultDirectory(),recoveryFile);
        if(!session->locked()) { fprintf(stderr,"Document recovery is already open\n"); return 1; }
        session->setDocument(document.documentPath());
        QObject::connect(&document, &Engine::changed, &app, [&] {
            session->setDocument(document.documentPath());
        });
    }
    for(const auto &path:files) openInNewInstance(path);
    if (parser.isSet("theme")) {
        if (!Themes::contains(parser.value("theme"))) {
            fprintf(stderr, "Unknown theme: %s\n", qPrintable(parser.value("theme")));
            return 1;
        }
        document.setThemeId(parser.value("theme"));
    }
    ShellTheme shellTheme;
    const bool interactiveLaunch = !parser.isSet("nodes") && !parser.isSet("screenshot") &&
        !parser.isSet("quit-after") && !parser.isSet("render-benchmark");
#ifndef MINDARCHY_OMARCHY_UPDATES
    AppUpdater updater;
#endif
    qmlRegisterSingletonInstance("Mindarchy", 1, 0, "ShellTheme", &shellTheme);
    qmlRegisterUncreatableType<Engine>("Mindarchy", 1, 0, "Engine", "Provided by application");
    qmlRegisterType<MindCanvas>("Mindarchy", 1, 0, "MindCanvas");
    QQmlApplicationEngine qml;
    qml.addImageProvider("recent",new RecentPreviewProvider);
    qml.rootContext()->setContextProperty("engine", &document);
#ifdef MINDARCHY_OMARCHY_UPDATES
    if (interactiveLaunch)
        qml.rootContext()->setContextProperty("omarchyUpdates", new OmarchyUpdates(&qml));
#else
    qml.rootContext()->setContextProperty("appUpdater", &updater);
#endif
    ShareCoordinator shareCoordinator(&document);
    qml.rootContext()->setContextProperty("share", &shareCoordinator);
    qml.rootContext()->setContextProperty("deferWindowShow", true);
    qml.rootContext()->setContextProperty("nativeCloseAvailable", QGuiApplication::platformName() == "cocoa" || QGuiApplication::platformName() == "windows");
    QObject::connect(
        &qml, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
        Qt::QueuedConnection);
    QObject::connect(&qml, &QQmlEngine::warnings, [](const QList<QQmlError> &errors) {
        for (const auto &e : errors)
            fprintf(stderr, "QML: %s\n", qPrintable(e.toString()));
    });
    QObject::connect(&document,&Engine::newDocumentRequested,&app,[] {
        if(!QProcess::startDetached(QCoreApplication::applicationFilePath(), {"--welcome"}))
            fprintf(stderr,"Could not open a new welcome window\n");
    });
    QObject::connect(&shareCoordinator,&ShareCoordinator::sharedMapWindowRequested,&app,[](const QString &serverUrl,const QString &mapId) {
        if(!QProcess::startDetached(QCoreApplication::applicationFilePath(), {"--welcome","--share-server",serverUrl,"--open-shared-map",mapId}))
            fprintf(stderr,"Could not open the shared map in a new window\n");
    });
    qml.load(QUrl("qrc:/qml/Main.qml"));
    if (qml.rootObjects().isEmpty())
        return 1;
    auto *window = qobject_cast<QQuickWindow *>(qml.rootObjects().first());
    if(window && !startedWithFile && !parser.isSet("new") && !parser.isSet("nodes") && !parser.isSet("render-benchmark"))
        window->setProperty("welcomeVisible",true);
    if(window) {
        // Welcome stays up until a shared map opened from it (or from another
        // window via --open-shared-map) hydrates this document.
        QObject::connect(&shareCoordinator,&ShareCoordinator::sharedMapOpened,window,[window](const QString &,const QString &) {
            window->setProperty("welcomeErrorText",QString());
            window->setProperty("welcomeVisible",false);
        });
        QObject::connect(&shareCoordinator,&ShareCoordinator::operationFailed,window,[window](const QString &message) {
            if(window->property("welcomeVisible").toBool()) window->setProperty("welcomeErrorText",message);
        });
        if(parser.isSet("open-shared-map")) shareCoordinator.joinSharedMap(parser.value("open-shared-map"));
    }
    QSettings viewportSettings("Mindarchy", "Mindarchy");
    std::unique_ptr<ViewportState> viewportState;
    // Camera memory is independent of window geometry/session restoration.
    if (window && !parser.isSet("nodes") && !parser.isSet("render-benchmark")) {
        if (auto *canvas = window->findChild<MindCanvas *>("mindCanvas"))
            viewportState = std::make_unique<ViewportState>(canvas, &document, &viewportSettings);
    }
    std::unique_ptr<DocumentRecovery> recovery;
    if(recoveryEnabled && session && window) {
        if(auto *canvas=window->findChild<MindCanvas *>("mindCanvas"))
            recovery=std::make_unique<DocumentRecovery>(&document,window,canvas,session->recoveryPath(),recoveredUi);
    }
    QTimer sessionPoll;
    if (session && window) {
        document.setWindowNavigation([&] { return session->liveWindows(); }, [&](qint64 pid) { session->activateWindow(pid); });
        QObject::connect(&document, &Engine::windowCloseApproved, &app, [&](bool forget) {
            if (recovery) recovery->remove();
            if (forget) session->forgetDocument();
        });
        QObject::connect(&document, &Engine::quitRequested, &app, [&] { session->beginQuit(); });
        QObject::connect(&document, &Engine::quitDecision, &app, [&](bool accepted) { session->voteToQuit(accepted); });
        app.requestQuit = [&] {
            if (!window->isVisible() || window->property("allowClose").toBool()) return false;
            session->beginQuit(); return true;
        };
        QObject::connect(&sessionPoll, &QTimer::timeout, window, [&] {
            if (session->takeActivation()) {
                if (window->windowState() == Qt::WindowMinimized) window->showNormal();
                window->raise(); window->requestActivate();
            }
            switch (session->pollQuit()) {
            case DocumentSession::QuitAction::Confirm:
                if(recovery) {
                    session->voteToQuit(recovery->prepareQuit());
                    break;
                }
                window->raise(); window->requestActivate();
                QMetaObject::invokeMethod(window, "requestClose", Q_ARG(QVariant, false), Q_ARG(QVariant, true)); break;
            case DocumentSession::QuitAction::Cancel:
#ifndef MINDARCHY_OMARCHY_UPDATES
                updater.cancelInstall();
#endif
                QMetaObject::invokeMethod(window, "abortSessionQuit"); break;
            case DocumentSession::QuitAction::Close:
                QMetaObject::invokeMethod(window, "completeSessionQuit"); break;
            default: break;
            }
        });
        sessionPoll.start(150);
    }
#ifndef MINDARCHY_OMARCHY_UPDATES
    auto presentUpdate = [&] {
        QObject *workspace = window ? window->property("activeWorkspace").value<QObject *>() : nullptr;
        if (workspace) QMetaObject::invokeMethod(workspace, "showUpdateDialog");
    };
    QObject::connect(&updater, &AppUpdater::interfaceRequested, &app, presentUpdate);
    QObject::connect(&updater, &AppUpdater::offerReady, &app, presentUpdate);
    updater.setQuitHandler([&] {
        if (session) { session->beginQuit(); return true; }
        QObject *workspace = window ? window->property("activeWorkspace").value<QObject *>() : nullptr;
        if (!workspace) { QCoreApplication::quit(); return true; }
        return QMetaObject::invokeMethod(workspace, "requestClose", Q_ARG(QVariant, false), Q_ARG(QVariant, true));
    });
    QObject::connect(&document, &Engine::quitDecision, &updater, [&](bool accepted) {
        if (updater.phase() != QLatin1String("installing")) return;
        if (!accepted) updater.cancelInstall();
        else if (!session) QCoreApplication::quit();
    });
#endif
    if(window && !parser.isSet("no-window-state") && !parser.isSet("screenshot") &&
       !parser.isSet("quit-after") && !parser.isSet("render-benchmark")) {
        const QString placementFile=recovery ? session->recoveryPath()+".window.ini" : QString();
        if(recovery && !QFileInfo::exists(placementFile)) {
            std::unique_ptr<QSettings> defaults(AppIdentity::windowSettings());
            QSettings individual(placementFile,QSettings::IniFormat);
            for(const auto &key:defaults->allKeys())
                if(AppIdentity::isWindowPlacementKey(key)) individual.setValue(key,defaults->value(key));
            individual.sync();
        }
        auto *placement=new WindowPlacement(window,placementFile);
        if(recovery) QObject::connect(&app,&QCoreApplication::aboutToQuit,placement,[placement,placementFile] {
            placement->save();
            QSettings individual(placementFile,QSettings::IniFormat);
            std::unique_ptr<QSettings> defaults(AppIdentity::windowSettings());
            for(const auto &key:individual.allKeys())
                if(AppIdentity::isWindowPlacementKey(key)) defaults->setValue(key,individual.value(key));
            defaults->sync();
        });
    }
#ifdef Q_OS_WIN
    if (window && QGuiApplication::platformName() == "windows") {
        installWindowsDialogs(&document, window);
        new WindowMenuBar(window);
    }
#endif
#ifdef Q_OS_MACOS
    void installMacFileMenu(QWindow *, std::function<void(QString,QString)>, std::function<QVariantList()>);
    if(window && QGuiApplication::platformName()=="cocoa") {
        QTimer::singleShot(0,window,[&] {
            installMacFileMenu(window,[&](QString action,QString path) {
                if(action=="new") emit document.newDocumentRequested();
                else if(action=="open") QMetaObject::invokeMethod(window,"openDocumentMenu");
                else if(action=="save") QMetaObject::invokeMethod(window,"saveDocument",Q_ARG(QVariant,false));
                else if(action=="recent") document.requestOpenDocument(path);
                else if(action=="clear") document.clearRecentDocuments();
                else if(action=="close") QMetaObject::invokeMethod(window,"requestClose",Q_ARG(QVariant,true),Q_ARG(QVariant,false));
            },[&] { return document.recentDocuments(); });
        });
    }
    void installMacHelpMenu(QWindow *, std::function<void()>, std::function<void()>);
    if (window && QGuiApplication::platformName() == "cocoa")
        QTimer::singleShot(0, window, [window, &updater] { installMacHelpMenu(window, {}, [&updater] { updater.checkNow(); }); });
    void installMacToolbar(QWindow *window);
    if (window && QGuiApplication::platformName() == "cocoa") installMacToolbar(window);
    void installMacWindowMenu(QWindow *, std::function<QVariantList()>, std::function<void(qint64)>);
    if (window && session && QGuiApplication::platformName() == "cocoa") {
        QTimer::singleShot(0, window, [&] {
            installMacWindowMenu(window, [&] { return session->liveWindows(); },
                [&](qint64 pid) { session->activateWindow(pid); });
        });
    }
    void showMacCloseConfirmation(QWindow *, const QString &, std::function<void(int)>);
    void showMacSavePanel(QWindow *, const QString &, std::function<void(QString)>);
    void showMacParentFolderMenu(QWindow *, const QString &, double, double);
    QObject::connect(&document, &Engine::nativeFolderMenuRequested, window, [&, window](double x, double y) {
        if (!document.documentPath().isEmpty()) showMacParentFolderMenu(window, document.documentPath(), x, y);
    });
    bool saveSheetOpen = false;
    QObject::connect(&document, &Engine::nativeSaveRequested, window, [&, window] {
        if (saveSheetOpen) return;
        saveSheetOpen = true;
        QTextDocument title;
        title.setHtml(document.nodes().value(1).text);
        QString name = title.toPlainText().simplified().left(100);
        name.replace('/', '-'); name.replace(':', '-');
        if (name.isEmpty()) name = "Untitled";
        showMacSavePanel(window, name, [&, window](QString path) {
            QTimer::singleShot(0, window, [&, window, path] {
                saveSheetOpen = false;
                QMetaObject::invokeMethod(window, "finishSaveDialog", Q_ARG(QVariant, QVariant(path)));
            });
        });
    });
    bool closeSheetOpen = false;
    QObject::connect(&document, &Engine::nativeCloseRequested, window, [&, window] {
        if (closeSheetOpen) return;
        closeSheetOpen = true;
        QTextDocument rootTitle;
        rootTitle.setHtml(document.nodes().value(1).text);
        QString name = document.documentPath().isEmpty() ? rootTitle.toPlainText()
            : QFileInfo(document.documentPath()).fileName();
        if (name.trimmed().isEmpty()) name = "Untitled";
        showMacCloseConfirmation(window, name, [&, window](int choice) {
            // Let AppKit finish dismissing the sheet before saving or closing.
            QTimer::singleShot(0, window, [&, window, choice] {
                closeSheetOpen = false;
                if (choice == 1) QMetaObject::invokeMethod(window, "saveBeforeClosing");
                else QMetaObject::invokeMethod(window, choice == 2 ? "approveClose" : "cancelClose");
            });
        });
    });
#endif
    bool freshDocument=!startedWithFile && !parser.isSet("nodes") && !parser.isSet("new");
    QObject::connect(&document,&Engine::changed,&app,[&freshDocument] { freshDocument=false; });
    app.openFile=[&document,window,&freshDocument,openInNewInstance](QString path) {
        // A cold Finder launch uses the initial window. Later opens preserve
        // any work in it, including an unsaved new map.
        if(freshDocument) {
            freshDocument=false;
            if(document.open(path) && window)
                if(auto *canvas=window->findChild<MindCanvas *>("mindCanvas")) canvas->initializeView();
        } else openInNewInstance(path);
    };
    for(const auto &path:app.pendingFiles) app.openFile(path);
    app.pendingFiles.clear();
    // Preserve the state prepared by WindowPlacement; show() calls showNormal().
    if(window) window->setVisible(true);
    if(window && !window->property("welcomeVisible").toBool() && !startedWithFile && !parser.isSet("nodes") && !parser.isSet("render-benchmark")) {
        QTimer::singleShot(0,window,[window] {
            if(auto *canvas=window->findChild<MindCanvas *>("mindCanvas"); canvas && canvas->engine()->documentPath().isEmpty()) {
                canvas->fit(); canvas->beginEdit(1);
            }
        });
    }
    if (window && parser.isSet("theme")) {
        window->setProperty("inspectorVisible",true);
        if (auto *tabs=window->findChild<QQuickItem *>("inspectorTabs")) tabs->setProperty("currentIndex",2);
    }
    if (window)
        QObject::connect(
            window, &QQuickWindow::sceneGraphInitialized, window,
            [window] {
                fprintf(stderr,
                        "Scene graph initialized: API=%d (3=OpenGL,5=Vulkan,6=Metal,1=Software), "
                        "platform=%s\n",
                        int(window->rendererInterface()->graphicsApi()),
                        qPrintable(QGuiApplication::platformName()));
            },
            Qt::DirectConnection);
    if (window && parser.isSet("render-benchmark")) {
        QTimer::singleShot(1000, window, [window, &app, &document] {
            auto *canvas = window->findChild<MindCanvas *>("mindCanvas");
            if (!canvas) {
                fprintf(stderr, "Canvas not found for benchmark\n");
                app.exit(2);
                return;
            }
            canvas->fit();
            struct Sample {
                int frame = 0;
                QElapsedTimer clock;
                QVector<double> intervals, prepare, scene;
            };
            auto sample = std::make_shared<Sample>();
            sample->clock.start();
            QObject::connect(
                window, &QQuickWindow::frameSwapped, window,
                [sample, canvas, window, &app, &document] {
                    double interval = sample->clock.nsecsElapsed() / 1000000.;
                    sample->clock.restart();
                    if (sample->frame >= 10) {
                        sample->intervals << interval;
                        sample->scene << canvas->frameMs();
                    }
                    if (sample->frame++ >= 130) {
                        auto percentile = [](QVector<double> values, double p) {
                            std::sort(values.begin(), values.end());
                            return values.isEmpty()
                                       ? 0.
                                       : values[std::min(values.size() - 1,
                                                         qsizetype(values.size() * p))];
                        };
                        QJsonObject report{
                            {"nodes", document.nodeCount()},
                            {"visible_rendered", canvas->visibleRendered()},
                            {"zoom", canvas->zoom()},
                            {"platform", QGuiApplication::platformName()},
                            {"graphics_api", int(window->rendererInterface()->graphicsApi())},
                            {"samples", sample->intervals.size()},
                            {"pan_prepare_p95_ms", percentile(sample->prepare, .95)},
                            {"scene_build_p95_ms", percentile(sample->scene, .95)},
                            {"frame_interval_median_ms", percentile(sample->intervals, .5)},
                            {"frame_interval_p95_ms", percentile(sample->intervals, .95)},
                            {"measurement",
                             "Full QML app, fit view, scripted pan after10 warmup frames. Frame "
                             "intervals include compositor scheduling; labels omitted at overview "
                             "zoom. Not input latency."}};
                        auto bytes = QJsonDocument(report).toJson();
                        fwrite(bytes.constData(), 1, bytes.size(), stdout);
                        app.quit();
                        return;
                    }
                    QElapsedTimer preparation;
                    preparation.start();
                    canvas->panBy(sample->frame % 40 < 20 ? 2 : -2, 0);
                    if (sample->frame >= 10)
                        sample->prepare << preparation.nsecsElapsed() / 1000000.;
                },
                Qt::QueuedConnection);
            canvas->panBy(1, 0);
        });
    }
    if (window && parser.isSet("screenshot")) {
        QString path = parser.value("screenshot");
        QTimer::singleShot(1800, window, [window, path] {
            auto screenshot=window->grabWindow();
            if(auto *canvas=window->findChild<MindCanvas *>("mindCanvas"))
                screenshot.setText("MindarchyViewport",QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(canvas->persistentView())).toJson(QJsonDocument::Compact)));
            bool ok = screenshot.save(path);
            fprintf(stderr, "Application screenshot: %s (%s)\n", qPrintable(path),
                    ok ? "saved" : "FAILED");
        });
    }
    if (parser.isSet("quit-after"))
        QTimer::singleShot(parser.value("quit-after").toInt(), &app, [&app] { app.exit(0); });
#ifndef MINDARCHY_OMARCHY_UPDATES
    if (interactiveLaunch) updater.checkOnStartup();
#endif
    return app.exec();
}
