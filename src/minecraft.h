#pragma once

#include "game.h"

#include <QList>
#include <QStringList>

// The instances of Minecraft launchers, each shown as a game. They're only read here: the launcher
// starts them, and is where their mods and settings are.
//
// A launcher that's open already is only told what to start, so a running instance is recognised by
// Java working in its folder; see Processes.
namespace Minecraft {

struct Launcher
{
    QString id;        // "louhos", "prism" or "prism-flatpak"
    QString name;
    QString instances; // the folder with one for each
    QStringList program;
    bool flatpak = false;
    bool takesShow() const { return !id.startsWith(QLatin1String("prism")); } // also while it's open
};

// Those that are installed and have been used
QList<Launcher> launchers(const QString &home);
QList<Game> instances(const Launcher &launcher);

inline QString entryId(const Launcher &l, const QString &folder) { return QStringLiteral("minecraft:") + l.id + u'/' + folder; }
QStringList startCommand(const Launcher &launcher, const QString &folder);
QStringList showCommand(const Launcher &launcher, const QString &folder); // its window with mods, worlds and settings

// Its processes. While Prism Launcher is open it doesn't take showCommand(), and only comes up itself.
QList<qint64> running(const Launcher &launcher, const QString &proc = QStringLiteral("/proc"));

// What Minecraft itself uses in an instance: worlds, mods, screenshots and logs
QString gameFolder(const QString &instance);
// A crash report from after `since`, or ""
QString crashReport(const QString &instance, qint64 since);

} // namespace Minecraft
