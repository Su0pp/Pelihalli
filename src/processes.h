#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

// Finding and starting games' processes.
//
// Pelihalli's own launches carry PELIHALLI_SESSION=<token> in their environment. Everything
// a game starts inherits it, so launchers that hand over to another process are still
// followed, and a game is recognised again after Pelihalli itself has been restarted.
// Steam runs every game under `reaper SteamLaunch AppId=<id> -- …`, which shows games
// started from Steam as well. Its helper for install scripts, which it needs before a first start and
// when uninstalling, runs the same way: `reaper SteamLaunch AppId=<id> Install=1 -- … iscriptevaluator.exe …`.
namespace Processes {

// A Windows program, seen from here, or Java in the folder it works in
struct Program
{
    qint64 pid = 0;
    QString path; // the .exe as a path here, in lower case; Windows doesn't tell them apart. Java's is "<folder>/java"
};

struct Running
{
    QHash<QString, QList<qint64>> tokens; // session token → process ids
    QHash<QString, QList<qint64>> steam;  // app id → process ids
    QSet<QString> settingUp;              // app ids Steam runs its install script for, which isn't the game
    QList<Program> programs;

    // The programs in a folder, without the helpers EA's games are installed with
    QList<qint64> in(const QString &folder) const;
};
Running scan(const QString &proc = QStringLiteral("/proc"));

// The process a process came from, the one that came from, and so on
QList<qint64> ancestors(qint64 pid, const QString &proc = QStringLiteral("/proc"));

// Everything they started, and what that started
QList<qint64> descendants(const QList<qint64> &pids, const QString &proc = QStringLiteral("/proc"));
// The number a process has inside its box, such as a Flatpak's, and what it's called. 0 without one.
QPair<qint64, QStringList> boxed(qint64 pid, const QString &proc = QStringLiteral("/proc"));

// When a process began, in milliseconds since the computer started, and that time now. 0 when it's gone.
qint64 began(qint64 pid, const QString &proc = QStringLiteral("/proc"));
qint64 sinceBoot();

// Puts Steam-style launch options around a command: "%command%" stands for the command
// itself, and options without it are added at the end. The result is for /bin/sh.
QString shellCommand(const QString &options, const QStringList &command);

} // namespace Processes
