#pragma once

#include <QString>

// One entry in the library. `id` is "steam:<appid>" or "own:<uuid>".
struct Game
{
    QString id;
    QString source;      // "steam" or "own"
    QString sourceId;    // Steam app id
    QString name;
    bool installed = false;
    qint64 size = 0;     // bytes on disk
    // Pictures as local paths: portrait cover, wide background, transparent logo
    QString cover, hero, logo;
    // Own games
    QString path, options, workdir;
    // History
    qint64 playtime = 0;   // seconds
    qint64 lastPlayed = 0; // seconds since 1970, 0 = never
    qint64 added = 0;
    bool favorite = false;
    bool hidden = false;

    bool operator==(const Game &) const = default;
};
