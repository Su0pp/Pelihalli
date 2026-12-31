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
    struct Report
    {
        QString token, gameId; // the session's
        qint64 started = 0, seconds = 0;
        QByteArray json;
    };
    struct Session
    {
        QString token;
        QString gameId;
        qint64 started = 0;
        qint64 seen = 0;  // last time the game was seen running
        qint64 base = 0;  // the game's playtime when the session started
        qint64 before = 0; // seconds of it that are known already, from before Pelihalli was closed
    };

    // What was found online about a game; `json` is empty when nothing was.
    struct Info { QString gameId, match; QByteArray json; qint64 fetched = 0; bool chosen = false; };

    ~Database();
    // Opens or creates the file; ":memory:" for tests. False with error() set when it can't.
    bool open(const QString &path);
    static constexpr int newest = 10; // the version of the file
    bool copyTo(const QString &path); // as it is now, while it stays open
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

    // How long games take, as Beats keeps it: seconds, 0 when it isn't known
    struct Beat { QString gameId; qint64 story = 0, extras = 0, all = 0; int count = 0; qint64 fetched = 0; };
    QList<Beat> beats() const;
    bool saveBeats(const QList<Beat> &beats);

    QList<Info> infos() const;
    bool saveInfo(const Info &i);
    bool removeInfo(const QString &gameId);

    bool startSession(const Session &s);
    // `seconds` is how long it was really played: a sleeping computer doesn't count
    bool touchSession(const QString &token, qint64 seen, qint64 seconds);
    bool saveReport(const Report &report, int keep); // and only the newest `keep` of that game
    QList<Report> reports(const QString &gameId) const; // newest first
    bool removeReport(const QString &token);
    bool endSession(const QString &token, qint64 seen, qint64 seconds);
    QList<Session> openSessions() const;
    struct Played { QString gameId; qint64 started = 0, seen = 0, seconds = 0; };
    QList<Played> played() const; // every session

private:
    bool migrate();
    bool run(const QString &sql, const QVariantList &args = {});
    QString m_name;
    QString m_error;
    QSqlDatabase m_db;
};
