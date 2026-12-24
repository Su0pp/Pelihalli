#pragma once

#include "game.h"

#include <QHash>
#include <QList>
#include <QSqlDatabase>
#include <QString>

// The library on disk (SQLite): games, and one row per play session.
class Database
{
public:
    // A session that is still open, or was when Pelihalli last ran.
    struct Session
    {
        QString token;
        QString gameId;
        qint64 started = 0;
        qint64 seen = 0;  // last time the game was seen running
        qint64 base = 0;  // the game's playtime when the session started
    };

    // What was found online about a game; `json` is empty when nothing was.
    struct Info { QString gameId, match; QByteArray json; qint64 fetched = 0; bool chosen = false; };

    ~Database();
    // Opens or creates the file; ":memory:" for tests. False with error() set when it can't.
    bool open(const QString &path);
    QString error() const { return m_error; }

    QList<Game> games() const;
    bool save(const Game &game);
    bool saveAll(const QList<Game> &games);
    bool remove(const QString &id); // the game and its sessions

    // `rule` is empty when its games are picked by hand (`games`), else a JSON object
    struct Collection { QString id, name; QByteArray rule; QStringList games; };
    QList<Collection> collections() const; // in their order
    bool saveCollection(const Collection &c, int place);
    bool removeCollection(const QString &id);

    // What Steam's players tagged a game with; an empty list when it was looked for in vain
    QHash<QString, QStringList> tags() const;
    bool saveTags(const QHash<QString, QStringList> &tags);

    // ProtonDB's ratings by Steam app: the JSON (empty when it has none) and when it was fetched
    QHash<QString, std::pair<QByteArray, qint64>> ratings() const;
    bool saveRating(const QString &app, const QByteArray &json, qint64 fetched);

    QList<Info> infos() const;
    bool saveInfo(const Info &i);
    bool removeInfo(const QString &gameId);

    bool startSession(const Session &s);
    bool touchSession(const QString &token, qint64 seen);
    bool endSession(const QString &token, qint64 seen);
    QList<Session> openSessions() const;

private:
    bool migrate();
    bool run(const QString &sql, const QVariantList &args = {});
    QString m_name;
    QString m_error;
    QSqlDatabase m_db;
};
