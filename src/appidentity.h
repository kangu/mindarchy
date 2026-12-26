#pragma once
#include <QDir>
#include <QSettings>
#include <QStandardPaths>

namespace AppIdentity {
// The organization/application overload always uses NativeFormat, even when
// tests have selected a temporary INI store.
inline QSettings *windowSettings() {
    return new QSettings(QSettings::defaultFormat(), QSettings::UserScope, "Mindarchy", "Mindarchy");
}
// Per-window snapshots can outlive an account change. Only carry placement
// values back to the application, never an old sharing server or login scope.
inline bool isWindowPlacementKey(const QString &key) {
    return key.startsWith("windowPlacement/") || key.startsWith("panels/");
}
inline QString sessionDirectory() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
        .filePath("Mindarchy/session");
}
}
