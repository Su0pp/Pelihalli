#pragma once

#include <QList>
#include <QString>

// Finds games other launchers have installed, by reading their own lists. Nothing of theirs is
// changed.
namespace Importer {

struct Found
{
    QString key;       // for telling them apart in one search
    QString launcher;  // "Heroic", "Legendary", "Lutris" or "Bottles"
    QString source;    // "epic", "gog" or "own"
    QString sourceId, name;
    QString path;      // the game's folder; for "own" its program
    QString prefix;    // the Windows folder it has been played in, when that can go on being used
    QString options, workdir, language;
    QString config;    // where Legendary's or gogdl's notes about it are
    bool windows = true, dlc = false;
    qint64 playtime = 0, lastPlayed = 0;
};

QList<Found> find();

// Public for the tests
// The Windows folder in what another launcher calls one; empty when it isn't usable with Proton.
QString usablePrefix(const QString &path);
// Options as Pelihalli and Steam write them
QString options(const QList<std::pair<QString, QString>> &env, const QString &wrapper, const QString &arguments);
}
