#pragma once

#include <QJsonArray>
#include <QList>
#include <QString>
#include <QStringList>

// Where a mod's files belong in a game's folder, and putting them there so that they can be taken
// out again. Only touches files, so it can run in the background.
namespace ModFiles {

// One of the places Thunderstore says a game's mod loader looks in
struct Rule
{
    QString route;          // "BepInEx/plugins"
    QString tracking;       // "subdir": in a folder named after the mod; "state", "none": not
    QStringList extensions; // files that belong here wherever they are in the package
    bool fallback = false;  // and everything nobody else wants
};
QList<Rule> rules(const QJsonArray &json);

// Some archives made on Windows have "folder\file" as a name. Makes them folders.
void straighten(const QString &folder);

struct File { QString from, to; bool operator==(const File &) const = default; }; // both relative
// Whether packages for this loader can be set up here
bool knows(const QString &loader);
// A package from Thunderstore. `name` is "Author-Mod".
QList<File> package(const QString &folder, const QString &loader, const QList<Rule> &rules, const QStringList &leftOut, const QString &name);
// The package that is the loader itself. Its files are in `root` inside it.
QList<File> loaderPackage(const QString &folder, const QString &loader, const QString &root);
// Everything below `strip` in the folder, to `to` in the game's
QList<File> asIs(const QString &folder, const QString &strip, const QString &to);

// Where files without instructions could go, the likeliest first. Only the first can be `sure`.
struct Place { QString strip, to; bool sure = false; bool operator==(const Place &) const = default; };
QList<Place> places(const QString &folder, const QString &game, const QString &name, const QString &last);

// One mod that's on: its folder and what goes where. Later ones win.
struct Layer { QString key, folder; QList<File> files; };
// Makes the game's folder hold exactly these. What a mod replaces is kept in `keep` and comes back;
// settings that were changed are kept with the mod. Returns "" or what went wrong.
QString apply(const QString &game, const QString &keep, const QList<Layer> &layers, bool windows);
// The files that are there from mods now
QStringList placed(const QString &keep);

// Libraries that Wine only takes from the game's folder when it's told to
QStringList overrides(const QStringList &placed);
// The same for a Windows folder's user.reg, for games that are started by Steam
QByteArray withOverrides(const QByteArray &registry, const QStringList &libraries);

} // namespace ModFiles
