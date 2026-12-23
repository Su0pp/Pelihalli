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
    // user_version is there for later stages to migrate from.
    return run(u"CREATE TABLE IF NOT EXISTS games ("
               "id TEXT PRIMARY KEY, source TEXT NOT NULL, source_id TEXT, name TEXT NOT NULL,"
               "installed INTEGER, size INTEGER, cover TEXT, hero TEXT, logo TEXT,"
               "path TEXT, options TEXT, workdir TEXT,"
               "playtime INTEGER, last_played INTEGER, added INTEGER, favorite INTEGER, hidden INTEGER)"_s)
        && run(u"CREATE TABLE IF NOT EXISTS sessions ("
               "token TEXT PRIMARY KEY, game_id TEXT NOT NULL, started INTEGER, seen INTEGER,"
               "base INTEGER, open INTEGER)"_s)
        && run(u"PRAGMA user_version=1"_s);
}

QList<Game> Database::games() const
{
    QList<Game> out;
    QSqlQuery q(m_db);
    q.exec(u"SELECT id, source, source_id, name, installed, size, cover, hero, logo, path, options, workdir,"
           " playtime, last_played, added, favorite, hidden FROM games"_s);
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
        out << g;
    }
    return out;
}

bool Database::save(const Game &g)
{
    return run(u"INSERT OR REPLACE INTO games VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"_s,
               { g.id, g.source, g.sourceId, g.name, int(g.installed), g.size, g.cover, g.hero, g.logo,
                 g.path, g.options, g.workdir, g.playtime, g.lastPlayed, g.added, int(g.favorite), int(g.hidden) });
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
    return run(u"DELETE FROM sessions WHERE game_id=?"_s, { id }) && run(u"DELETE FROM games WHERE id=?"_s, { id });
}

bool Database::startSession(const Session &s)
{
    return run(u"INSERT OR REPLACE INTO sessions VALUES (?,?,?,?,?,1)"_s, { s.token, s.gameId, s.started, s.seen, s.base });
}

bool Database::touchSession(const QString &token, qint64 seen)
{
    return run(u"UPDATE sessions SET seen=? WHERE token=?"_s, { seen, token });
}

bool Database::endSession(const QString &token, qint64 seen)
{
    return run(u"UPDATE sessions SET seen=?, open=0 WHERE token=?"_s, { seen, token });
}

QList<Database::Session> Database::openSessions() const
{
    QList<Session> out;
    QSqlQuery q(m_db);
    q.exec(u"SELECT token, game_id, started, seen, base FROM sessions WHERE open=1"_s);
    while (q.next())
        out << Session{ q.value(0).toString(), q.value(1).toString(), q.value(2).toLongLong(),
                        q.value(3).toLongLong(), q.value(4).toLongLong() };
    return out;
}
