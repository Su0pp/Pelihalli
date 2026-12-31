#include "database.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

using namespace Qt::StringLiterals;

Database::~Database()
{
    if (m_name.isEmpty())
        return;
    m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_name);
}

bool Database::run(const QString &sql, const QVariantList &args)
{
    QSqlQuery q(m_db);
    bool ok = q.prepare(sql);
    for (const QVariant &a : args)
        q.addBindValue(a);
    ok = ok && q.exec();
    if (!ok)
        m_error = q.lastError().text();
    return ok;
}

bool Database::open(const QString &path)
{
    m_name = QUuid::createUuid().toString();
    m_db = QSqlDatabase::addDatabase(u"QSQLITE"_s, m_name);
    m_db.setDatabaseName(path);
    if (!m_db.open()) {
        m_error = m_db.lastError().text();
        return false;
    }
    run(u"PRAGMA journal_mode=WAL"_s);
    return run(u"CREATE TABLE IF NOT EXISTS games ("
               "id TEXT PRIMARY KEY, source TEXT NOT NULL, source_id TEXT, name TEXT NOT NULL,"
               "installed INTEGER, size INTEGER, cover TEXT, hero TEXT, logo TEXT,"
               "path TEXT, options TEXT, workdir TEXT,"
               "playtime INTEGER, last_played INTEGER, added INTEGER, favorite INTEGER, hidden INTEGER)"_s)
        && run(u"CREATE TABLE IF NOT EXISTS sessions ("
               "token TEXT PRIMARY KEY, game_id TEXT NOT NULL, started INTEGER, seen INTEGER,"
               "base INTEGER, open INTEGER)"_s)
        && migrate();
}

bool Database::copyTo(const QString &path) { return run(u"VACUUM INTO ?"_s, { path }); }

// Version 1 is the first stage's; each step below brings a file one version further.
bool Database::migrate()
{
    QSqlQuery q(m_db);
    int version = q.exec(u"PRAGMA user_version"_s) && q.next() ? q.value(0).toInt() : 0;
    q.finish();
    if (version < 2) {
        m_db.transaction();
        const bool ok = run(u"ALTER TABLE games ADD COLUMN kind TEXT DEFAULT 'game'"_s)
                     && run(u"ALTER TABLE games ADD COLUMN kind_own INTEGER DEFAULT 0"_s)
                     && run(u"ALTER TABLE games ADD COLUMN proton TEXT DEFAULT ''"_s)
                     && run(u"PRAGMA user_version=2"_s);
        if (!ok) {
            m_db.rollback();
            return false;
        }
        if (!m_db.commit())
            return false;
    }
    if (version < 3) {
        m_db.transaction();
        bool ok = run(u"CREATE TABLE info (game_id TEXT PRIMARY KEY, match TEXT, json BLOB, fetched INTEGER, chosen INTEGER)"_s);
        for (const char *column : { "chosen_cover", "chosen_hero", "chosen_logo", "found_cover", "found_hero", "found_logo" })
            ok = ok && run(u"ALTER TABLE games ADD COLUMN %1 TEXT DEFAULT ''"_s.arg(QLatin1String(column)));
        if (!ok || !run(u"PRAGMA user_version=3"_s)) {
            m_db.rollback();
            return false;
        }
        if (!m_db.commit())
            return false;
    }
    if (version < 4) {
        m_db.transaction();
        bool ok = run(u"ALTER TABLE games ADD COLUMN absent INTEGER DEFAULT 0"_s) && run(u"ALTER TABLE games ADD COLUMN details BLOB"_s);
        for (const char *column : { "platform", "version", "newest", "grid_id", "grid_name" })
            ok = ok && run(u"ALTER TABLE games ADD COLUMN %1 TEXT DEFAULT ''"_s.arg(QLatin1String(column)));
        if (!ok || !run(u"PRAGMA user_version=4"_s)) {
            m_db.rollback();
            return false;
        }
        if (!m_db.commit())
            return false;
    }
    if (version < 5) {
        m_db.transaction();
        if (!run(u"ALTER TABLE games ADD COLUMN prefix TEXT DEFAULT ''"_s) || !run(u"PRAGMA user_version=5"_s)) {
            m_db.rollback();
            return false;
        }
        if (!m_db.commit())
            return false;
    }
    if (version < 6) {
        m_db.transaction();
        if (!run(u"ALTER TABLE games ADD COLUMN merge TEXT DEFAULT ''"_s) || !run(u"ALTER TABLE games ADD COLUMN preferred INTEGER DEFAULT 0"_s)
            || !run(u"CREATE TABLE collections (id TEXT PRIMARY KEY, name TEXT, rule BLOB, place INTEGER)"_s)
            || !run(u"CREATE TABLE collection_games (collection TEXT, game_id TEXT, PRIMARY KEY (collection, game_id))"_s)
            || !run(u"CREATE TABLE tags (game_id TEXT PRIMARY KEY, names TEXT)"_s) || !run(u"PRAGMA user_version=6"_s)) {
            m_db.rollback();
            return false;
        }
        if (!m_db.commit())
            return false;
    }
    if (version < 7) {
        m_db.transaction();
        if (!run(u"ALTER TABLE games ADD COLUMN extras BLOB"_s) || !run(u"ALTER TABLE games ADD COLUMN status TEXT DEFAULT ''"_s)
            || !run(u"CREATE TABLE ratings (app TEXT PRIMARY KEY, json BLOB, fetched INTEGER)"_s) || !run(u"PRAGMA user_version=7"_s)) {
            m_db.rollback();
            return false;
        }
        if (!m_db.commit())
            return false;
    }
    if (version < 8) {
        m_db.transaction();
        if (!run(u"ALTER TABLE sessions ADD COLUMN seconds INTEGER DEFAULT 0"_s) || !run(u"UPDATE sessions SET seconds=MAX(0, seen-started)"_s)
            || !run(u"PRAGMA user_version=8"_s)) {
            m_db.rollback();
            return false;
        }
        if (!m_db.commit())
            return false;
    }
    if (version < 9) {
        m_db.transaction();
        if (!run(u"CREATE TABLE reports (token TEXT PRIMARY KEY, game_id TEXT NOT NULL, started INTEGER, seconds INTEGER, json BLOB)"_s) || !run(u"PRAGMA user_version=9"_s)) {
            m_db.rollback();
            return false;
        }
        if (!m_db.commit())
            return false;
    }
    if (version < 10)
        return run(u"CREATE TABLE IF NOT EXISTS beats (game_id TEXT PRIMARY KEY, story INTEGER, extras INTEGER, complete INTEGER, count INTEGER, fetched INTEGER)"_s) && run(u"PRAGMA user_version=10"_s);
    return true;
}

QList<Database::Beat> Database::beats() const
{
    QList<Beat> out;
    QSqlQuery q(m_db);
    q.exec(u"SELECT game_id, story, extras, complete, count, fetched FROM beats"_s);
    while (q.next())
        out << Beat{ q.value(0).toString(), q.value(1).toLongLong(), q.value(2).toLongLong(), q.value(3).toLongLong(), q.value(4).toInt(), q.value(5).toLongLong() };
    return out;
}

bool Database::saveBeats(const QList<Beat> &beats)
{
    m_db.transaction();
    for (const Beat &b : beats)
        run(u"INSERT OR REPLACE INTO beats VALUES (?,?,?,?,?,?)"_s, { b.gameId, b.story, b.extras, b.all, b.count, b.fetched });
    return m_db.commit();
}

QHash<QString, std::pair<QByteArray, qint64>> Database::ratings() const
{
    QHash<QString, std::pair<QByteArray, qint64>> out;
    QSqlQuery q(m_db);
    q.exec(u"SELECT app, json, fetched FROM ratings"_s);
    while (q.next())
        out.insert(q.value(0).toString(), { q.value(1).toByteArray(), q.value(2).toLongLong() });
    return out;
}

bool Database::saveRating(const QString &app, const QByteArray &json, qint64 fetched)
{
    return run(u"INSERT OR REPLACE INTO ratings VALUES (?,?,?)"_s, { app, json, fetched });
}

QList<Database::Collection> Database::collections() const
{
    QList<Collection> out;
    QHash<QString, QStringList> games;
    QSqlQuery q(m_db);
    q.exec(u"SELECT collection, game_id FROM collection_games ORDER BY rowid"_s);
    while (q.next())
        games[q.value(0).toString()] << q.value(1).toString();
    q.exec(u"SELECT id, name, rule FROM collections ORDER BY place, rowid"_s);
    while (q.next())
        out << Collection{ q.value(0).toString(), q.value(1).toString(), q.value(2).toByteArray(), games.value(q.value(0).toString()) };
    return out;
}

bool Database::saveCollection(const Collection &c, int place)
{
    m_db.transaction();
    bool ok = run(u"INSERT OR REPLACE INTO collections VALUES (?,?,?,?)"_s, { c.id, c.name, c.rule, place })
           && run(u"DELETE FROM collection_games WHERE collection=?"_s, { c.id });
    for (const QString &g : c.games)
        ok = ok && run(u"INSERT OR IGNORE INTO collection_games VALUES (?,?)"_s, { c.id, g });
    if (!ok) {
        m_db.rollback();
        return false;
    }
    return m_db.commit();
}

bool Database::removeCollection(const QString &id)
{
    return run(u"DELETE FROM collection_games WHERE collection=?"_s, { id }) && run(u"DELETE FROM collections WHERE id=?"_s, { id });
}

QHash<QString, QStringList> Database::tags() const
{
    QHash<QString, QStringList> out;
    QSqlQuery q(m_db);
    q.exec(u"SELECT game_id, names FROM tags"_s);
    while (q.next())
        out.insert(q.value(0).toString(), q.value(1).toString().split(u'\n', Qt::SkipEmptyParts));
    return out;
}

bool Database::saveTags(const QHash<QString, QStringList> &tags)
{
    m_db.transaction();
    for (auto it = tags.begin(); it != tags.end(); ++it) {
        if (!run(u"INSERT OR REPLACE INTO tags VALUES (?,?)"_s, { it.key(), it->join(u'\n') })) {
            m_db.rollback();
            return false;
        }
    }
    return m_db.commit();
}

QList<Database::Info> Database::infos() const
{
    QList<Info> out;
    QSqlQuery q(m_db);
    q.exec(u"SELECT game_id, match, json, fetched, chosen FROM info"_s);
    while (q.next())
        out << Info{ q.value(0).toString(), q.value(1).toString(), q.value(2).toByteArray(), q.value(3).toLongLong(), q.value(4).toBool() };
    return out;
}

bool Database::saveInfo(const Info &i)
{
    return run(u"INSERT OR REPLACE INTO info VALUES (?,?,?,?,?)"_s, { i.gameId, i.match, i.json, i.fetched, int(i.chosen) });
}

bool Database::removeInfo(const QString &gameId) { return run(u"DELETE FROM info WHERE game_id=?"_s, { gameId }) && run(u"DELETE FROM beats WHERE game_id=?"_s, { gameId }); }

QList<Game> Database::games() const
{
    QList<Game> out;
    QSqlQuery q(m_db);
    q.exec(u"SELECT id, source, source_id, name, installed, size, cover, hero, logo, path, options, workdir,"
           " playtime, last_played, added, favorite, hidden, kind, kind_own, proton,"
           " chosen_cover, chosen_hero, chosen_logo, found_cover, found_hero, found_logo,"
           " platform, version, newest, absent, details, grid_id, grid_name, prefix, merge, preferred, extras, status FROM games"_s);
    while (q.next()) {
        Game g;
        int i = 0;
        g.id = q.value(i++).toString();
        g.source = q.value(i++).toString();
        g.sourceId = q.value(i++).toString();
        g.name = q.value(i++).toString();
        g.installed = q.value(i++).toBool();
        g.size = q.value(i++).toLongLong();
        g.cover = q.value(i++).toString();
        g.hero = q.value(i++).toString();
        g.logo = q.value(i++).toString();
        g.path = q.value(i++).toString();
        g.options = q.value(i++).toString();
        g.workdir = q.value(i++).toString();
        g.playtime = q.value(i++).toLongLong();
        g.lastPlayed = q.value(i++).toLongLong();
        g.added = q.value(i++).toLongLong();
        g.favorite = q.value(i++).toBool();
        g.hidden = q.value(i++).toBool();
        g.kind = q.value(i++).toString();
        g.kindOwn = q.value(i++).toBool();
        g.proton = q.value(i++).toString();
        for (QString *s : { &g.chosenCover, &g.chosenHero, &g.chosenLogo, &g.foundCover, &g.foundHero, &g.foundLogo })
            *s = q.value(i++).toString();
        g.platform = q.value(i++).toString();
        g.version = q.value(i++).toString();
        g.newest = q.value(i++).toString();
        g.absent = q.value(i++).toBool();
        g.details = q.value(i++).toByteArray();
        g.gridId = q.value(i++).toString();
        g.gridName = q.value(i++).toString();
        g.prefix = q.value(i++).toString();
        g.merge = q.value(i++).toString();
        g.preferred = q.value(i++).toBool();
        g.extras = q.value(i++).toByteArray();
        g.status = q.value(i++).toString();
        out << g;
    }
    return out;
}

bool Database::save(const Game &g)
{
    return run(u"INSERT OR REPLACE INTO games (id, source, source_id, name, installed, size, cover, hero, logo, path, options, workdir,"
               " playtime, last_played, added, favorite, hidden, kind, kind_own, proton,"
               " chosen_cover, chosen_hero, chosen_logo, found_cover, found_hero, found_logo,"
               " platform, version, newest, absent, details, grid_id, grid_name, prefix, merge, preferred, extras, status)"
               " VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"_s,
               { g.id, g.source, g.sourceId, g.name, int(g.installed), g.size, g.cover, g.hero, g.logo,
                 g.path, g.options, g.workdir, g.playtime, g.lastPlayed, g.added, int(g.favorite), int(g.hidden),
                 g.kind, int(g.kindOwn), g.proton,
                 g.chosenCover, g.chosenHero, g.chosenLogo, g.foundCover, g.foundHero, g.foundLogo,
                 g.platform, g.version, g.newest, int(g.absent), g.details, g.gridId, g.gridName, g.prefix, g.merge, int(g.preferred), g.extras, g.status });
}

bool Database::saveAll(const QList<Game> &games)
{
    m_db.transaction();
    for (const Game &g : games) {
        if (!save(g)) {
            m_db.rollback();
            return false;
        }
    }
    return m_db.commit();
}

bool Database::remove(const QString &id)
{
    return run(u"DELETE FROM reports WHERE game_id=?"_s, { id }) && run(u"DELETE FROM sessions WHERE game_id=?"_s, { id }) && run(u"DELETE FROM collection_games WHERE game_id=?"_s, { id })
        && run(u"DELETE FROM tags WHERE game_id=?"_s, { id }) && run(u"DELETE FROM games WHERE id=?"_s, { id });
}

bool Database::startSession(const Session &s)
{
    return run(u"INSERT OR REPLACE INTO sessions (token, game_id, started, seen, base, open, seconds) VALUES (?,?,?,?,?,1,0)"_s, { s.token, s.gameId, s.started, s.seen, s.base });
}

bool Database::touchSession(const QString &token, qint64 seen, qint64 seconds)
{
    return run(u"UPDATE sessions SET seen=?, seconds=? WHERE token=?"_s, { seen, std::max<qint64>(0, seconds), token });
}

bool Database::endSession(const QString &token, qint64 seen, qint64 seconds)
{
    return run(u"UPDATE sessions SET seen=?, seconds=?, open=0 WHERE token=?"_s, { seen, std::max<qint64>(0, seconds), token });
}

bool Database::saveReport(const Report &r, int keep)
{
    return run(u"INSERT OR REPLACE INTO reports VALUES (?,?,?,?,?)"_s, { r.token, r.gameId, r.started, r.seconds, r.json })
        && run(u"DELETE FROM reports WHERE game_id=? AND token NOT IN (SELECT token FROM reports WHERE game_id=? ORDER BY started DESC LIMIT ?)"_s, { r.gameId, r.gameId, keep });
}

QList<Database::Report> Database::reports(const QString &gameId) const
{
    QList<Report> out;
    QSqlQuery q(m_db);
    q.prepare(u"SELECT token, game_id, started, seconds, json FROM reports WHERE game_id=? ORDER BY started DESC"_s);
    q.addBindValue(gameId);
    q.exec();
    while (q.next())
        out << Report{ q.value(0).toString(), q.value(1).toString(), q.value(2).toLongLong(), q.value(3).toLongLong(), q.value(4).toByteArray() };
    return out;
}

bool Database::removeReport(const QString &token) { return run(u"DELETE FROM reports WHERE token=?"_s, { token }); }

QList<Database::Played> Database::played() const
{
    QList<Played> out;
    QSqlQuery q(m_db);
    q.exec(u"SELECT game_id, started, seen, seconds FROM sessions WHERE seconds > 0 ORDER BY started"_s);
    while (q.next())
        out << Played{ q.value(0).toString(), q.value(1).toLongLong(), q.value(2).toLongLong(), q.value(3).toLongLong() };
    return out;
}

QList<Database::Session> Database::openSessions() const
{
    QList<Session> out;
    QSqlQuery q(m_db);
    q.exec(u"SELECT token, game_id, started, seen, base, seconds FROM sessions WHERE open=1"_s);
    while (q.next())
        out << Session{ q.value(0).toString(), q.value(1).toString(), q.value(2).toLongLong(),
                        q.value(3).toLongLong(), q.value(4).toLongLong(), q.value(5).toLongLong() };
    return out;
}
