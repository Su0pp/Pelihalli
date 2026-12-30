#pragma once

#include "game.h"

#include <QByteArray>
#include <QList>
#include <QStringList>

// Reads what Steam keeps on disk. Nothing here writes to Steam's folders; SteamLines does.
namespace Steam {

struct Install
{
    QString root;          // folder holding steamapps/ and userdata/
    bool flatpak = false;
    bool isValid() const { return !root.isEmpty(); }
};

struct User
{
    QString id64;          // for the Web API
    QString accountId;     // the folder name under userdata/
    QString name;
};

// The end of a log that goes on being written: what came since the last look, in whole lines
class LogTail
{
public:
    explicit LogTail(const QString &file = {});
    QList<QByteArray> lines();

private:
    QString m_file;
    qint64 m_at = 0;
};

// How a start is coming along, as Steam's logs tell it
struct Progress
{
    bool script = false; // it runs an install script first, which isn't the game
    bool active = false; // Steam is doing something for it: syncing saves, shaders…
    bool done = false;   // it's Steam's turn no more: the game should be there
    bool ended = false;  // the game was there and has closed
    bool failed = false; // Steam couldn't start it
};
Progress progress(const QList<QByteArray> &lines, const QString &app);

// The first Steam installation found under `home`: native, then Flatpak.
Install find(const QString &home);
// The account that signed in last.
User currentUser(const QString &root);
// Every folder games are installed to, on all drives.
QStringList libraryFolders(const QString &root);
// Everything installed, with its kind, playtime, last played and pictures.
QList<Game> installedGames(const QString &root, const User &user);
// Fills in playtime and last played from the account's localconfig.vdf.
void applyPlaytime(QList<Game> &games, const QString &root, const User &user);
// Fills in cover, hero and logo: your own from Steam's grid folder, else Steam's cache.
void applyPictures(Game &game, const QString &root, const User &user);
// Sorts entries into games, soundtracks and tools by what Steam says they are, or by name
// for anything Steam's own list doesn't have.
void applyKind(QList<Game> &games, const QString &root);
// Proton, Steam Linux Runtime and redistributables: nothing in them can be started.
bool isTool(const QString &appId, const QString &name);

// Where a game is installed inside one library folder, or "" when it isn't there.
QString installDir(const QString &folder, const QString &appId);

// The answer of IPlayerService/GetOwnedGames. `ok` is false when it isn't a list of
// games, which is what Steam sends for a profile whose game details are private.
QList<Game> parseOwned(const QByteArray &json, bool *ok);

// The command that makes Steam run or install an app.
QStringList program(const Install &install); // Steam itself
// Whether it's open, also while it's still starting or closing
bool isOpen(const QString &proc = QStringLiteral("/proc"));
QStringList command(const Install &install, const QString &verb, const QString &appId);
// Starts a game and tells it something. Without questions, unlike a steam: address with arguments.
QStringList launch(const Install &install, const QString &appId, const QStringList &arguments);

} // namespace Steam
