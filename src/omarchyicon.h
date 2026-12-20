#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QIcon>
#include <QProcess>
#include <QStandardPaths>

namespace OmarchyIcon {
inline const QString name = QStringLiteral("org.mindarchy.app.svg");

// Omarchy merges the user's templates over each built-in set. Leave custom
// artwork, linked sets and any future icons shipped by Omarchy alone.
inline bool installTemplates(const QString &stock, const QString &user) {
    bool installed = false;
    for (const QString &set : {QStringLiteral("papercraft"), QStringLiteral("arcade")}) {
        const QDir builtin(stock + "/" + set), overlay(user + "/" + set);
        const QString file = name + ".tpl";
        if (!builtin.exists() || builtin.exists(name) || builtin.exists(file) ||
            QFileInfo(overlay.path()).isSymLink() || overlay.exists(".git") ||
            overlay.exists(name) || overlay.exists(file) || !overlay.mkpath("."))
            continue;
        const QString path = overlay.filePath(file);
        if (QFile::copy(":/assets/icons/omarchy/" + set + "/" + file, path)) {
            // Copies from Qt resources otherwise inherit read-only permissions.
            QFile::setPermissions(path, QFile::permissions(path) | QFile::WriteOwner);
            installed = true;
        }
    }
    return installed;
}

// The SVG is replaced atomically. Omarchy writes icons.revision after both
// the drawing and its hicolor link are ready, even for icon-only switches.
inline void followIcon(QFileSystemWatcher &watcher, const QString &revision,
                       const QString &path, const QIcon &fallback) {
    auto refresh = [&watcher, revision, path, fallback] {
        if (watcher.files().isEmpty() && QFile::exists(revision))
            watcher.addPath(revision);
        QIcon icon;
        if (QFile::exists(path)) icon = QIcon(path);
        QGuiApplication::setWindowIcon(icon.pixmap(32).isNull() ? fallback : icon);
    };
    QObject::connect(&watcher, &QFileSystemWatcher::fileChanged, &watcher, refresh);
    // On a fresh desktop the first render creates the revision file.
    watcher.addPath(QFileInfo(revision).absolutePath());
    QObject::connect(&watcher, &QFileSystemWatcher::directoryChanged, &watcher, [&watcher, refresh] {
        if (watcher.files().isEmpty()) refresh();
    });
    refresh();
}

inline void setup(QGuiApplication &app) {
    const QString root = qEnvironmentVariable("OMARCHY_PATH");
    // Match omarchy-theme-set-icons: state and overlays are relative to HOME,
    // while the generated hicolor link follows XDG_DATA_HOME.
    const QString current = QDir::homePath() + "/.local/state/omarchy/current";
    if (root.isEmpty() || !QFile::exists(current + "/theme/colors.toml") ||
        !QFileInfo(root + "/bin/omarchy-theme-set-icons").isExecutable())
        return;

    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString icon = data + "/icons/hicolor/scalable/apps/" + name;
    auto *watcher = new QFileSystemWatcher(&app);
    followIcon(*watcher, current + "/icons.revision", icon, app.windowIcon());
    if (QFile::exists(icon) && QFileInfo(icon).symLinkTarget() != current + "/icons/" + name)
        return;

    const QString user = QDir::homePath() + "/.config/omarchy/icons";
    installTemplates(root + "/icons", user);
    if (QFile::exists(icon)) return;
    QFile selection(current + "/icons.name");
    QString set;
    if (selection.open(QIODevice::ReadOnly)) set = QString::fromUtf8(selection.readLine()).trimmed();
    if (set.isEmpty()) set = "papercraft";
    if ((set == "papercraft" || set == "arcade") &&
        QFile::exists(user + "/" + set + "/" + name + ".tpl"))
        QProcess::startDetached(root + "/bin/omarchy", {"theme", "set", "icons"});
}
}
