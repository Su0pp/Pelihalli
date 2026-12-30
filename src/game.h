#pragma once

#include <QByteArray>
#include <QString>

// One entry in the library. `id` is "steam:<appid>", "epic:<app name>", "gog:<product id>",
// "itch:<number>", "humble:<name>",
// "ea|ubisoft|battlenet:<its id there>" (with "launcher" for the launcher itself), "own:<uuid>",
// "minecraft:<launcher>/<folder>" for an instance of a Minecraft launcher, or
// "rom:<hash>" for a game in one of the folders for emulators.
struct Game
{
    QString id;
    QString source;      // "steam", "epic", "gog", "itch", "humble", "ea", "ubisoft", "battlenet", "minecraft", "own" or "rom"
    QString sourceId;    // the id its store uses
    QString name;
    QString kind = QStringLiteral("game"); // "game", "soundtrack" or "tool"
    bool kindOwn = false;                  // chosen by hand, so scans leave it alone
    bool installed = false;
    qint64 size = 0;     // bytes on disk
    // Pictures as local paths: portrait cover, wide background, transparent logo
    QString cover, hero, logo;
    // The same three, chosen by hand or found online. Chosen wins, found is the last resort.
    QString chosenCover, chosenHero, chosenLogo;
    QString foundCover, foundHero, foundLogo;
    // Own games and emulated ones: the file to start. Epic and GOG games: the folder, also of an unfinished download.
    QString path, options, workdir;
    QString proton;      // folder of a Proton build, "GE-Proton" for the newest, or "" for the default.
                         // Emulated games: which emulator, as in Emulators::choices()
    // Epic and GOG games
    QString platform;    // "windows" or "linux", once chosen. Emulated games: the console
    QString version, newest; // installed, and offered by the store; as the store writes them
    bool absent = false; // no longer in the account, or signed out
    QByteArray details;  // JSON: what the store told about it, and choices made when installing
    // The Windows folder of a game picked up from another launcher; empty for Pelihalli's own
    QString prefix;
    // The SteamGridDB game to take pictures from, chosen by hand; empty finds it by itself
    QString gridId, gridName;
    // Copies of one game from several stores are shown as one. "" goes by the name, "-" keeps it
    // apart, and anything else joins it with those that have the same here.
    QString merge;
    bool preferred = false; // the copy to play, chosen by hand
    QByteArray extras;      // switches that differ from the defaults; see Extras
    QString status;         // "next", "playing", "finished", "dropped" or ""
    // History
    qint64 playtime = 0;   // seconds
    qint64 lastPlayed = 0; // seconds since 1970, 0 = never
    qint64 added = 0;
    bool favorite = false;
    bool hidden = false;

    bool direct() const { return source == QLatin1String("itch") || source == QLatin1String("humble"); } // plain files, see direct.h
    bool fromStore() const { return source == QLatin1String("epic") || source == QLatin1String("gog") || direct(); }
    // Games that run through the EA app, Ubisoft Connect or Battle.net, and those programs themselves
    bool fromLauncher() const { return source == QLatin1String("ea") || source == QLatin1String("ubisoft") || source == QLatin1String("battlenet"); }
    bool isLauncher() const { return fromLauncher() && sourceId == QLatin1String("launcher"); }
    // An instance of a launcher like Prism Launcher; see minecraft.h. `path` is its folder.
    bool minecraft() const { return source == QLatin1String("minecraft"); }
    // Started by a program that may be open already, so it's recognised by what runs in its folder
    bool startsElsewhere() const { return (fromLauncher() && !isLauncher()) || minecraft(); }
    // Run by an emulator: from a folder of them, or an own game with a console set
    bool emulated() const { return source == QLatin1String("rom") || (source == QLatin1String("own") && !platform.isEmpty()); }
    // Whether it counts as from `where`: a source, "rom" for all emulated games, or "rom:<console>"
    bool isFrom(QStringView where) const
    {
        if (where.startsWith(QLatin1String("rom")))
            return emulated() && (where.size() == 3 || where.mid(4) == platform);
        return source == where;
    }
    bool hasUpdate() const { return installed && !newest.isEmpty() && !version.isEmpty() && newest != version; }

    // The picture to show. `kind` is "cover", "hero" or "logo".
    QString art(QStringView kind) const
    {
        const bool c = kind == u"cover", h = kind == u"hero";
        for (const QString *s : { c ? &chosenCover : h ? &chosenHero : &chosenLogo, c ? &cover : h ? &hero : &logo, c ? &foundCover : h ? &foundHero : &foundLogo })
            if (!s->isEmpty())
                return *s;
        return {};
    }
    QString &slot(QStringView kind, bool chosen)
    {
        const bool c = kind == u"cover", h = kind == u"hero";
        return chosen ? (c ? chosenCover : h ? chosenHero : chosenLogo) : (c ? foundCover : h ? foundHero : foundLogo);
    }

    bool operator==(const Game &) const = default;
};
