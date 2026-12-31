#include "collections.h"
#include "library.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QUuid>

#include <algorithm>

using namespace Qt::StringLiterals;

static QVariantMap ruleOf(const Database::Collection &c) { return QJsonDocument::fromJson(c.rule).object().toVariantMap(); }

static QByteArray written(const QVariantMap &rule)
{
    return rule.isEmpty() ? QByteArray() : QJsonDocument(QJsonObject::fromVariantMap(rule)).toJson(QJsonDocument::Compact);
}

Collections::Collections(Database *db, const GameModel *games, const Online *online, QObject *parent)
    : QObject(parent), m_db(db), m_games(games), m_online(online)
{
    connect(online, &Online::tagsChanged, this, &Collections::changed);
}

void Collections::load()
{
    m_list = m_db->collections();
    emit changed();
}

qsizetype Collections::at(const QString &id) const
{
    return std::find_if(m_list.begin(), m_list.end(), [&](const auto &c) { return c.id == id; }) - m_list.begin();
}

QVariantList Collections::list() const
{
    QVariantList out;
    for (const auto &c : m_list)
        out << QVariantMap{ { u"id"_s, c.id }, { u"name"_s, c.name }, { u"auto"_s, !c.rule.isEmpty() }, { u"rule"_s, ruleOf(c) } };
    return out;
}

bool Collections::matches(const Game &lead, const QStringList &copies, const QVariantMap &rule) const
{
    if (lead.kind != "game"_L1)
        return false;
    qint64 played = 0, last = 0;
    bool installed = false, sourced = false, tagged = false;
    const bool asksInstalled = rule.contains(u"installed"_s), wantInstalled = rule.value(u"installed"_s).toBool();
    const QString source = rule.value(u"source"_s).toString();
    const QStringList tags = rule.value(u"tags"_s).toStringList();
    for (const QString &id : copies) {
        const Game &g = *m_games->find(id);
        played += g.playtime;
        last = std::max(last, g.lastPlayed);
        installed = installed || g.installed;
        // With both, it's that store's copy that has to be installed or not
        sourced = sourced || (g.isFrom(source) && (!asksInstalled || g.installed == wantInstalled));
        if (!tags.isEmpty() && !tagged) {
            const QStringList has = m_online->tags(id);
            tagged = std::any_of(tags.begin(), tags.end(), [&](const QString &t) { return has.contains(t, Qt::CaseInsensitive); });
        }
    }
    const QString want = rule.value(u"played"_s).toString();
    const QString status = rule.value(u"status"_s).toString();
    const QString length = rule.value(u"length"_s).toString();
    if (!length.isEmpty() && Beats::length(m_games->beat(lead.id)) != length)
        return false;
    return (status.isEmpty() || m_games->status(lead.id) == status) && (source.isEmpty() || sourced) && (tags.isEmpty() || tagged)
        && (want != "never"_L1 || (played == 0 && last == 0)) && (want != "little"_L1 || (played < 2 * 3600 && (played > 0 || last > 0)))
        && (want != "yes"_L1 || played > 0 || last > 0)
        && (!asksInstalled || !source.isEmpty() || wantInstalled == installed);
}

// The entries to show for it, one for each game however many copies there are
QStringList Collections::leads(const Database::Collection &c) const
{
    QStringList out;
    if (c.rule.isEmpty()) {
        QSet<QString> seen;
        for (const QString &id : c.games) {
            const Game *g = m_games->find(id);
            if (!g)
                continue;
            const QString lead = m_games->lead(id);
            g = m_games->find(lead);
            if (seen.contains(lead) || (g->absent && !g->installed))
                continue;
            seen.insert(lead);
            out << lead;
        }
        return out;
    }
    const QVariantMap rule = ruleOf(c);
    for (const Game &g : m_games->games())
        if ((!g.absent || g.installed) && m_games->lead(g.id) == g.id && matches(g, m_games->copies(g.id), rule))
            out << g.id;
    return out;
}

QStringList Collections::games(const QString &id, int) const
{
    const Database::Collection c = find(id);
    return c.id.isEmpty() ? QStringList() : leads(c);
}

Database::Collection Collections::find(const QString &id) const
{
    if (id.startsWith("status:"_L1))
        return { id, {}, written({ { u"status"_s, id.mid(7) } }), {} };
    const auto i = at(id);
    return i < m_list.size() ? m_list.at(i) : Database::Collection();
}

QString Collections::surprise(const QVariantMap &rule, const QString &last) const
{
    QStringList ids = leads({ {}, {}, rule.isEmpty() ? QByteArray("{}") : written(rule), {} });
    ids.removeIf([&](const QString &id) {
        const QString status = m_games->status(id);
        return m_games->find(id)->hidden || (!rule.contains(u"status"_s) && (status == "finished"_L1 || status == "dropped"_L1));
    });
    if (ids.size() > 1)
        ids.removeAll(last);
    return ids.isEmpty() ? QString() : ids.at(QRandomGenerator::global()->bounded(ids.size()));
}

QVariantMap Collections::summary(const QString &id, int) const
{
    QList<const Game *> found;
    for (const QString &g : games(id))
        if (const Game *game = m_games->find(g); !game->hidden)
            found << game;
    // The ones you know best, and with a picture
    std::stable_sort(found.begin(), found.end(), [this](const Game *a, const Game *b) {
        const bool x = !m_games->art(*a, u"cover").isEmpty(), y = !m_games->art(*b, u"cover").isEmpty();
        return x != y ? x : a->playtime > b->playtime;
    });
    QVariantList covers;
    for (qsizetype i = 0; i < std::min<qsizetype>(3, found.size()); ++i)
        covers << QVariantMap{ { u"cover"_s, m_games->art(*found[i], u"cover") }, { u"name"_s, found[i]->name } };
    return { { u"count"_s, found.size() }, { u"covers"_s, covers } };
}

int Collections::countFor(const QVariantMap &rule) const
{
    const QStringList ids = leads({ {}, {}, rule.isEmpty() ? QByteArray("{}") : written(rule), {} });
    return int(std::count_if(ids.begin(), ids.end(), [this](const QString &id) { return !m_games->find(id)->hidden; }));
}

bool Collections::has(const QString &id, const QString &game) const
{
    const auto i = at(id);
    if (i == m_list.size())
        return false;
    const QStringList copies = m_games->copies(game);
    return std::any_of(copies.begin(), copies.end(), [&](const QString &c) { return m_list.at(i).games.contains(c); });
}

void Collections::save(qsizetype i)
{
    if (!m_db->saveCollection(m_list.at(i), int(i)))
        emit failed(tr("The collection couldn't be saved: %1").arg(m_db->error()));
    emit changed();
}

QString Collections::create(const QString &name, const QVariantMap &rule)
{
    if (name.trimmed().isEmpty())
        return {};
    m_list << Database::Collection{ QUuid::createUuid().toString(QUuid::WithoutBraces), name.trimmed(), written(rule), {} };
    const QString id = m_list.last().id;
    save(m_list.size() - 1);
    return id;
}

void Collections::edit(const QString &id, const QString &name, const QVariantMap &rule)
{
    const auto i = at(id);
    if (i == m_list.size())
        return;
    if (!name.trimmed().isEmpty())
        m_list[i].name = name.trimmed();
    m_list[i].rule = written(rule);
    save(i);
}

void Collections::remove(const QString &id)
{
    const auto i = at(id);
    if (i == m_list.size())
        return;
    m_list.removeAt(i);
    m_db->removeCollection(id);
    emit changed();
}

void Collections::put(const QString &id, const QStringList &games, bool in)
{
    const auto i = at(id);
    if (i == m_list.size() || !m_list.at(i).rule.isEmpty())
        return;
    for (const QString &game : games) {
        // Out means out with every copy; in needs only one of them
        for (const QString &c : m_games->copies(game))
            m_list[i].games.removeAll(c);
        if (in && m_games->find(game))
            m_list[i].games << game;
    }
    save(i);
}

void Collections::move(const QString &id, int by)
{
    const auto from = at(id), to = from + by;
    if (from == m_list.size() || to < 0 || to >= m_list.size())
        return;
    m_list.move(from, to);
    for (qsizetype i = std::min(from, to); i <= std::max(from, to); ++i)
        m_db->saveCollection(m_list.at(i), int(i));
    emit changed();
}

QVariantList Collections::tags() const
{
    QHash<QString, int> counts;
    for (const Game &g : m_games->games()) {
        if (g.kind != "game"_L1 || g.absent || g.hidden || m_games->lead(g.id) != g.id)
            continue;
        QSet<QString> all;
        for (const QString &c : m_games->copies(g.id))
            for (const QString &t : m_online->tags(c))
                all.insert(t);
        for (const QString &t : std::as_const(all))
            ++counts[t];
    }
    QStringList names = counts.keys();
    std::sort(names.begin(), names.end(), [&](const QString &a, const QString &b) { return counts[a] != counts[b] ? counts[a] > counts[b] : a < b; });
    QVariantList out;
    for (const QString &n : std::as_const(names))
        out << QVariantMap{ { u"name"_s, n }, { u"count"_s, counts[n] } };
    return out;
}

// Steam keeps them as [["user-collections.<id>", { value: "<JSON>", is_deleted }], …] in one of a
// few numbered files.
QVariantList Collections::inSteam(const QString &root, const QString &account) const
{
    QVariantList out;
    if (root.isEmpty() || account.isEmpty())
        return out;
    const QDir dir(root + "/userdata/"_L1 + account + "/config/cloudstorage"_L1);
    for (const QString &name : dir.entryList({ u"cloud-storage-namespace-*.json"_s }, QDir::Files, QDir::Name)) {
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::ReadOnly))
            continue;
        for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
            const QString key = v.toArray().at(0).toString();
            const QJsonObject entry = v.toArray().at(1).toObject();
            if (!key.startsWith("user-collections."_L1) || entry.value("is_deleted"_L1).toBool())
                continue;
            const QJsonObject c = QJsonDocument::fromJson(entry.value("value"_L1).toString().toUtf8()).object();
            const QString id = key.mid(17), title = c.value("name"_L1).toString().trimmed();
            if (title.isEmpty() || id == "favorite"_L1 || id == "hidden"_L1) // Steam's own two
                continue;
            QStringList games;
            for (const QJsonValue &app : c.value("added"_L1).toArray())
                if (const QString game = "steam:"_L1 + QString::number(app.toInteger()); m_games->find(game))
                    games << game;
            if (!games.isEmpty())
                out << QVariantMap{ { u"key"_s, id }, { u"name"_s, title }, { u"games"_s, games } };
        }
    }
    return out;
}

int Collections::takeFromSteam(const QString &root, const QString &account)
{
    const QVariantList all = inSteam(root, account);
    for (const QVariant &v : all) {
        const QVariantMap c = v.toMap();
        const QString id = "steam-"_L1 + c.value(u"key"_s).toString();
        auto i = at(id);
        if (i == m_list.size())
            m_list << Database::Collection{ id, c.value(u"name"_s).toString(), {}, {} };
        for (const QString &g : c.value(u"games"_s).toStringList())
            if (!m_list.at(i).games.contains(g))
                m_list[i].games << g;
        save(i);
    }
    if (!all.isEmpty())
        emit message(all.size() == 1 ? tr("1 collection is here from Steam") : tr("%1 collections are here from Steam").arg(all.size()));
    return int(all.size());
}
