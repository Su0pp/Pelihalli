#include "beats.h"

#include "library.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace Qt::StringLiterals;

namespace {
constexpr qint64 day = 24 * 60 * 60;
constexpr qint64 keepFor = 120 * day, tryAgainAfter = 30 * day; // when there was nothing
constexpr qsizetype atOnce = 100;
constexpr int between = 1000; // ms; IGDB takes four requests a second

QByteArray quoted(const QStringList &all)
{
    QByteArrayList out;
    for (const QString &s : all)
        out << '"' + QString(s).remove(u'"').remove(u'\\').toUtf8() + '"';
    return '(' + out.join(',') + ')';
}
}

Beats::Beats(Database *db, GameModel *games, Online *online, QObject *parent) : QObject(parent), m_db(db), m_games(games), m_online(online)
{
    m_later.setSingleShot(true);
    m_later.setInterval(4000); // after what's in sight
    connect(&m_later, &QTimer::timeout, this, &Beats::fillIn);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &Beats::next);
    connect(online, &Online::filling, &m_later, qOverload<>(&QTimer::start));
    connect(online, &Online::keysChanged, &m_later, qOverload<>(&QTimer::start));
}

void Beats::load()
{
    m_known.clear();
    for (const Database::Beat &b : m_db->beats())
        m_known.insert(b.gameId, { b.story, b.extras, b.all, b.count, b.fetched });
    share();
}

QString Beats::length(qint64 s)
{
    return s <= 0 ? QString() : s < 5 * 3600 ? u"short"_s : s < 20 * 3600 ? u"medium"_s : s < 50 * 3600 ? u"long"_s : u"huge"_s;
}

bool Beats::any() const
{
    return std::any_of(m_known.cbegin(), m_known.cend(), [](const Times &t) { return t.typical() > 0; });
}

QVariantMap Beats::of(const QString &id, int) const
{
    Times t = m_known.value(id);
    if (!t.typical())
        for (const QString &copy : m_games->copies(id))
            if (const Times other = m_known.value(copy); other.typical()) {
                t = other;
                break;
            }
    QVariantMap out;
    for (const auto &[key, value] : { std::pair(u"story"_s, t.story), std::pair(u"extras"_s, t.extras), std::pair(u"all"_s, t.all) })
        if (value > 0)
            out.insert(key, value);
    if (!out.isEmpty())
        out.insert(u"count"_s, t.count);
    return out;
}

bool Beats::wanted(const Game &g) const
{
    if (g.kind != "game"_L1 || g.isLauncher() || g.minecraft() || (g.absent && !g.installed))
        return false;
    const auto it = m_known.constFind(g.id);
    return it == m_known.cend() || QDateTime::currentSecsSinceEpoch() - it->fetched > (it->typical() ? keepFor : tryAgainAfter);
}

void Beats::open(const QString &id)
{
    const Game *g = m_games->find(id);
    if (!g || !Online::enabled() || !m_online->hasIgdbKeys() || !wanted(*g))
        return;
    m_queue.removeAll(id);
    m_queue.prepend(id);
    if (!m_busy)
        m_timer.start(0);
}

void Beats::fillIn()
{
    if (!Online::enabled() || !m_online->hasIgdbKeys())
        return;
    const QSet<QString> has(m_queue.cbegin(), m_queue.cend());
    for (const Game &g : m_games->games())
        if (wanted(g) && !has.contains(g.id))
            m_queue << g.id;
    if (!m_busy && !m_queue.isEmpty() && !m_timer.isActive())
        m_timer.start(0);
}

// First which games these are on IGDB, by their number in Steam or GOG
void Beats::next()
{
    if (m_busy || m_queue.isEmpty() || !Online::enabled())
        return;
    m_busy = true;
    Batch batch;
    QHash<QString, QStringList> steam, gog; // number → games
    while (!m_queue.isEmpty() && batch.ids.size() < atOnce) {
        const QString id = m_queue.takeFirst();
        const Game *g = m_games->find(id);
        if (!g)
            continue;
        batch.ids << id;
        if (const QString match = m_online->info(id).value(u"match"_s).toString(); match.startsWith("igdb:"_L1))
            batch.igdb.insert(id, match.mid(5).toLongLong());
        else if (const QString app = m_online->steamIdOf(id); !app.isEmpty())
            steam[app] << id;
        else if (g->source == "gog"_L1)
            gog[g->sourceId] << id;
    }
    if (batch.ids.isEmpty()) {
        m_busy = false;
        return;
    }
    if (steam.isEmpty() && gog.isEmpty()) {
        names(batch);
        return;
    }
    QByteArrayList where;
    if (!steam.isEmpty())
        where << "(external_game_source = 1 & uid = " + quoted(steam.keys()) + ')';
    if (!gog.isEmpty())
        where << "(external_game_source = 5 & uid = " + quoted(gog.keys()) + ')';
    m_online->igdb(u"external_games"_s, "fields game,uid,external_game_source; where " + where.join(" | ") + "; limit 500;", [this, batch, steam, gog](int status, const QByteArray &body) {
        if (status != 200) {
            m_busy = false; // the next start, or the next game that's opened
            return;
        }
        Batch b = batch;
        for (const QJsonValue &v : QJsonDocument::fromJson(body).array()) {
            const QJsonObject o = v.toObject();
            const auto &from = o.value("external_game_source"_L1).toInt() == 5 ? gog : steam;
            for (const QString &id : from.value(o.value("uid"_L1).toString()))
                if (o.value("game"_L1).toInteger() > 0)
                    b.igdb.insert(id, o.value("game"_L1).toInteger());
        }
        names(b);
    });
}

// Those that aren't known by a number: only one with the very same name counts
void Beats::names(const Batch &batch)
{
    QHash<QString, QStringList> plain; // plain name → games
    QStringList ask;
    for (const QString &id : batch.ids) {
        const Game *g = m_games->find(id);
        if (!g || batch.igdb.contains(id))
            continue;
        const QString name = Online::searchName(*g).trimmed();
        if (Online::plainName(name).isEmpty())
            continue;
        plain[Online::plainName(name)] << id;
        ask << name;
        if (const QString bare = QString(name).remove(u'™').remove(u'®').simplified(); bare != name)
            ask << bare;
    }
    if (ask.isEmpty()) {
        times(batch);
        return;
    }
    m_online->igdb(u"games"_s, "fields name,platforms; where name = " + quoted(ask) + " & version_parent = null; limit 500;", [this, batch, plain](int status, const QByteArray &body) {
        if (status != 200) {
            m_busy = false;
            return;
        }
        Batch b = batch;
        for (const QJsonValue &v : QJsonDocument::fromJson(body).array()) {
            const QJsonObject o = v.toObject();
            QStringList platforms;
            for (const QJsonValue &p : o.value("platforms"_L1).toArray())
                platforms << QString::number(p.toInteger());
            for (const QString &id : plain.value(Online::plainName(o.value("name"_L1).toString()))) {
                const Game *g = m_games->find(id);
                if (!g || b.igdb.contains(id))
                    continue;
                // Another console may have a different game with that name
                if (g->emulated()) {
                    const Emulators::Console *c = Emulators::console(g->platform);
                    const QList<QByteArray> its = c ? c->igdb.split(',') : QList<QByteArray>();
                    if (std::none_of(its.cbegin(), its.cend(), [&](const QByteArray &p) { return platforms.contains(QString::fromLatin1(p.trimmed())); }))
                        continue;
                }
                b.igdb.insert(id, o.value("id"_L1).toInteger());
            }
        }
        times(b);
    });
}

QHash<qint64, Beats::Times> Beats::parse(const QByteArray &json)
{
    QHash<qint64, Times> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).array()) {
        const QJsonObject o = v.toObject();
        const auto time = [&](QLatin1StringView key) { return std::max<qint64>(0, o.value(key).toInteger()); };
        const Times t{ time("hastily"_L1), time("normally"_L1), time("completely"_L1), o.value("count"_L1).toInt(), 0 };
        const qint64 game = o.value("game_id"_L1).toInteger();
        if (game > 0 && t.count >= out.value(game).count)
            out.insert(game, t);
    }
    return out;
}

void Beats::times(const Batch &batch)
{
    const auto keep = [this, batch](const QHash<qint64, Times> &found) {
        QList<Database::Beat> rows;
        for (const QString &id : batch.ids) {
            if (!m_games->find(id))
                continue;
            Times t = found.value(batch.igdb.value(id));
            t.fetched = QDateTime::currentSecsSinceEpoch();
            m_known.insert(id, t);
            rows << Database::Beat{ id, t.story, t.extras, t.all, t.count, t.fetched };
        }
        m_db->saveBeats(rows);
        share();
        ++m_revision;
        emit changed();
        again(between);
    };
    QByteArrayList numbers;
    for (const qint64 n : QSet<qint64>(batch.igdb.cbegin(), batch.igdb.cend()))
        numbers << QByteArray::number(n);
    if (numbers.isEmpty()) {
        keep({});
        return;
    }
    m_online->igdb(u"game_time_to_beats"_s, "fields game_id,hastily,normally,completely,count; where game_id = (" + numbers.join(',') + "); limit 500;", [this, keep](int status, const QByteArray &body) {
        if (status == 200)
            keep(parse(body));
        else
            m_busy = false;
    });
}

void Beats::share()
{
    QHash<QString, qint64> all;
    for (auto it = m_known.cbegin(); it != m_known.cend(); ++it)
        if (it->typical())
            all.insert(it.key(), it->typical());
    m_games->setBeats(all);
}
