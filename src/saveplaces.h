#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

// Where games keep their saves, from the list of the Ludusavi project, which is made from
// PCGamingWiki. The list is a big YAML file; index() turns it into one line for each game that has
// saves, and find() looks a game up in that.
namespace SavePlaces {

struct Pattern
{
    QString path;                         // "<winAppData>/Game/*.sav"
    bool windows = true, linux_ = true;   // what it's for
    QStringList stores;                   // empty for all
};
struct Entry
{
    QString name;
    QStringList folders; // what its own folder is called
    QList<Pattern> patterns;
};
// What the names in a pattern stand for
struct Where
{
    QString source, storeId;  // "steam" and the app, for example
    QString game;             // the game's own folder
    QString prefix;           // its Windows folder; empty when it has none
    QString steam;            // Steam's folder
    bool native = true;       // whether it can be a Linux game
};

QByteArray index(const QByteArray &yaml);
// By the id on Steam or GOG, or else by its name
Entry find(const QByteArray &index, const QString &steam, const QString &gog, const QString &name);
// Those files and folders that are there. Anything so broad that other things are in it is left out.
QStringList expand(const Entry &entry, const Where &where);
// The user's folder in a Windows folder. Proton calls the user steamuser.
QString userFolder(const QString &prefix);
// Whether a folder is only one game's, and not where programs keep things in general
bool narrow(const QString &path, const Where &where);

} // namespace SavePlaces
