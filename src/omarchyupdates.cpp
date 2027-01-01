#include "omarchyupdates.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRegularExpression>
#include <chrono>
#include <unistd.h>

using namespace std::chrono_literals;

OmarchyUpdates::OmarchyUpdates(QObject *parent) : QObject(parent)
{
    if (QGuiApplication::platformName() == "offscreen") return;
    m_query.setStandardInputFile(QProcess::nullDevice());
    connect(&m_query, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        const auto output = m_query.readAllStandardOutput();
        const auto version = code == 0 && status == QProcess::NormalExit ? pendingVersion(output) : QString();
        if (m_version == version) return;
        m_version = version;
        emit versionChanged();
    });
    connect(&m_timer, &QTimer::timeout, this, &OmarchyUpdates::refresh);
    m_timer.start(15min);
    QTimer::singleShot(2s, this, &OmarchyUpdates::refresh);
}

QString OmarchyUpdates::pendingVersion(const QByteArray &packages)
{
    static const QRegularExpression package(QStringLiteral(R"(^omarchy mindarchy ([0-9][A-Za-z0-9.:_+~-]{0,63})$)"));
    for (const auto &line : packages.split('\n')) {
        const auto match = package.match(QString::fromLatin1(line));
        if (match.hasMatch()) return match.captured(1);
    }
    return {};
}

void OmarchyUpdates::refresh()
{
    if (m_query.state() != QProcess::NotRunning) return;
    // Omarchy's system update service already refreshes checkupdates' separate
    // database. Ask pacman to print its plan without syncing or installing.
    QStringList args{"--sync", "--sysupgrade", "--print", "--print-format", "%r %n %v", "--color", "never"};
    const auto cache = qEnvironmentVariable("CHECKUPDATES_DB");
    const QDir db(cache.isEmpty() ? QDir::temp().filePath(QStringLiteral("checkup-db-%1").arg(getuid())) : cache);
    const QFileInfo dir(db.path());
    if (dir.isAbsolute() && !dir.isSymLink() && dir.ownerId() == getuid() &&
        db.exists("sync/omarchy.db") && db.exists("local"))
        args << "--dbpath" << db.absolutePath();
    m_query.start("/usr/bin/pacman", args);
    QTimer::singleShot(20s, &m_query, &QProcess::kill);
}

bool OmarchyUpdates::openSystemUpdate()
{
    // Same interactive launcher as Omarchy's system update widget. Never
    // pass package metadata to the terminal or request privileges here.
    if (m_version.isEmpty() || !QFileInfo("/usr/bin/omarchy-update").isExecutable()) return false;
    return QProcess::startDetached("/usr/bin/omarchy-launch-floating-terminal-with-presentation",
                                   {"/usr/bin/omarchy-update"});
}
