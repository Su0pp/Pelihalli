#pragma once

#include <QByteArray>
#include <QString>
#include <QVariantList>

// Reads what a game that didn't start left behind, and says what it means where that's known.
namespace Trouble {

// What's known besides the log
struct Facts
{
    bool windows = false;     // runs with Proton
    bool steam = false;       // Steam starts it
    bool minecraft = false;   // an instance of a Minecraft launcher
    bool gamescope = false;   // runs in one
    bool mods = false;        // with mods on
    QString tier;             // ProtonDB's rating, "" when it doesn't matter
    QString antiCheat;        // Are We Anti-Cheat Yet?'s, likewise
    QStringList missing;      // programs its launch options need that aren't installed
    qint64 space = -1;        // bytes left where its files go, -1 when that isn't known
};

// [{ text, about, action, value }], what's surest first. The actions:
//   components  install `value` with winetricks
//   allow       mark the file as a program
//   options     look at its launch options
//   check       have its files checked
//   steam       open Steam
//   mods, proton, storage
QVariantList look(const QByteArray &log, const Facts &facts);

// The end of a log, without the lines that every game has
QStringList excerpt(const QByteArray &log, int lines = 40);
// The beginning and end of a file, as Proton's detailed logs can be huge
QByteArray read(const QString &file, qint64 most = 1024 * 1024);
// Programs in front of %command% that aren't there
QStringList missing(const QString &options);

} // namespace Trouble
