#pragma once
#include <QSettings>
#include <QTemporaryDir>

inline void isolateTestSettings() {
    static QTemporaryDir directory;
    Q_ASSERT(directory.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, directory.path());
}
