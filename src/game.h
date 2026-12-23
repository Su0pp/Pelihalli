#pragma once

#include <QString>

// One entry in the library. `id` is "steam:<appid>" or "own:<uuid>".
struct Game
{
    QString id;
    QString source;      // "steam" or "own"
    QString sourceId;    // Steam app id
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
    // Own games
    QString path, options, workdir;
    QString proton;      // folder of a Proton build, "GE-Proton" for the newest, or "" for the default
    // History
    qint64 playtime = 0;   // seconds
    qint64 lastPlayed = 0; // seconds since 1970, 0 = never
    qint64 added = 0;
    bool favorite = false;
    bool hidden = false;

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
