#include "achievements.h"
#include "library.h"
#include "secrets.h"
#include "vdf.h"

#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSaveFile>
#include <QThreadPool>
#include <QTimer>
#include <QUrlQuery>
#include <QXmlStreamReader>
#include <QtEndian>

#include <algorithm>

using namespace Qt::StringLiterals;

constexpr int freshFor = 600;            // seconds a list is shown before looking again
constexpr int settleDelay = 6000;        // for the platform to write down what was just achieved
constexpr int retroListDays = 7;         // RetroAchievements asks to keep its lists of games
constexpr qint64 mostToHash = 64 << 20;  // the biggest cartridges there are
const QString retroSecret = u"retroachievements"_s;

static qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }

int Achievements::List::done() const
{
    return int(std::count_if(items.begin(), items.end(), [](const Item &i) { return i.done; }));
}

Achievements::Achievements(const GameModel *games, Online *online, Stores *stores, QObject *parent)
    : QObject(parent), m_games(games), m_online(online), m_stores(stores)
{
    const QStringList saved = Secrets::read(retroSecret).split(u'\n');
    if (saved.size() == 2) {
        m_retroUser = saved.first();
        m_retroKey = saved.last();
    }
}

void Achievements::setSteam(const QString &root, const QString &account, const QString &id64, const QString &key)
{
    const bool other = root != m_root || account != m_account;
    m_root = root;
    m_account = account;
    m_id64 = id64;
    m_key = key;
    if (other && m_gathered) {
        m_gathered = false;
        gather();
    }
}

void Achievements::tell()
{
    ++m_revision;
    emit changed();
}

// ---- Kept on disk

static QString fileOf(const QString &id)
{
    return Stores::dataFolder(u"achievements/"_s + QString::fromLatin1(QUrl::toPercentEncoding(id)) + ".json"_L1);
}

Achievements::List Achievements::load(const QString &id)
{
    QFile f(fileOf(id));
    List list;
    if (!f.open(QIODevice::ReadOnly))
        return list;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    list.state = o.value("state"_L1).toString();
    list.from = o.value("from"_L1).toString();
    list.ref = o.value("ref"_L1).toString();
    list.fetched = o.value("fetched"_L1).toInteger();
    for (const QJsonValue &v : o.value("items"_L1).toArray()) {
        const QJsonObject i = v.toObject();
        list.items << Item{ i.value("key"_L1).toString(), i.value("name"_L1).toString(), i.value("text"_L1).toString(),
                            i.value("icon"_L1).toString(), i.value("grey"_L1).toString(), i.value("hidden"_L1).toBool(),
                            i.value("done"_L1).toBool(), i.value("when"_L1).toInteger(), i.value("rarity"_L1).toDouble(-1), i.value("worth"_L1).toString() };
    }
    return list;
}

void Achievements::save(const QString &id, const List &list)
{
    QJsonArray items;
    for (const Item &i : list.items)
        items << QJsonObject{ { u"key"_s, i.key }, { u"name"_s, i.name }, { u"text"_s, i.text }, { u"icon"_s, i.icon }, { u"grey"_s, i.grey },
                              { u"hidden"_s, i.hidden }, { u"done"_s, i.done }, { u"when"_s, i.when }, { u"rarity"_s, i.rarity }, { u"worth"_s, i.worth } };
    const QString path = fileOf(id);
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject{ { u"id"_s, id }, { u"state"_s, list.state }, { u"from"_s, list.from }, { u"ref"_s, list.ref },
                                           { u"fetched"_s, list.fetched }, { u"items"_s, items } }).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

// Everything there is without asking anyone: lists from before, and Steam's files for the games
// whose page was never opened
void Achievements::gather()
{
    if (std::exchange(m_gathered, true))
        return;
    const QString stats = m_root.isEmpty() ? QString() : m_root + "/appcache/stats/"_L1, account = m_account;
    QPointer<Achievements> me = this;
    QThreadPool::globalInstance()->start([me, stats, account, folder = Stores::dataFolder(u"achievements"_s)] {
        QHash<QString, List> out;
        for (const QFileInfo &f : QDir(folder).entryInfoList({ u"*.json"_s }, QDir::Files)) {
            const QString id = QUrl::fromPercentEncoding(f.completeBaseName().toLatin1());
            out.insert(id, load(id));
        }
        const QString prefix = "UserGameStats_"_L1 + account + u'_';
        if (!stats.isEmpty() && !account.isEmpty())
            for (const QString &name : QDir(stats).entryList({ prefix + "*.bin"_L1 }, QDir::Files)) {
                const QString app = name.sliced(prefix.size()).chopped(4), id = "steam:"_L1 + app;
                if (out.contains(id))
                    continue;
                const List list = steamFiles(Vdf::loadBinary(stats + "UserGameStatsSchema_"_L1 + app + ".bin"_L1), Vdf::loadBinary(stats + name), app);
                if (!list.items.isEmpty())
                    out.insert(id, list);
            }
        QMetaObject::invokeMethod(qApp, [me, out] {
            if (!me)
                return;
            for (auto it = out.begin(); it != out.end(); ++it)
                if (!me->m_lists.contains(it.key()))
                    me->m_lists.insert(it.key(), it.value());
            me->tell();
        });
    });
}

// ---- For QML

QVariantMap Achievements::of(const QString &id, int) const
{
    const List list = m_lists.value(id);
    QList<Item> items = list.items;
    std::stable_sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
        if (a.done != b.done)
            return a.done;
        if (a.done)
            return a.when > b.when;
        if (a.hidden != b.hidden)
            return b.hidden;
        return a.rarity > b.rarity;
    });
    QVariantList out;
    for (const Item &i : std::as_const(items))
        out << QVariantMap{ { u"key"_s, i.key }, { u"name"_s, i.name }, { u"text"_s, i.text }, { u"icon"_s, i.done || i.grey.isEmpty() ? i.icon : i.grey },
                            { u"faded"_s, !i.done && i.grey.isEmpty() }, { u"hidden"_s, i.hidden && !i.done }, { u"done"_s, i.done },
                            { u"when"_s, i.when }, { u"rarity"_s, i.rarity }, { u"worth"_s, i.worth } };
    return { { u"state"_s, list.state }, { u"from"_s, list.from }, { u"note"_s, list.note }, { u"busy"_s, m_busy.contains(id) },
             { u"done"_s, list.done() }, { u"total"_s, items.size() }, { u"items"_s, out } };
}

QVariantList Achievements::newest(int count, int) const
{
    const_cast<Achievements *>(this)->gather();
    struct Row { QString id; const Item *item; };
    QList<Row> rows;
    for (auto it = m_lists.cbegin(); it != m_lists.cend(); ++it) {
        const Game *g = m_games->find(it.key());
        if (!g || g->hidden)
            continue;
        for (const Item &i : it->items)
            if (i.done && i.when > 0)
                rows << Row{ it.key(), &i };
    }
    const qsizetype most = std::min<qsizetype>(count, rows.size());
    std::partial_sort(rows.begin(), rows.begin() + most, rows.end(), [](const Row &a, const Row &b) { return a.item->when > b.item->when; });
    QVariantList out;
    for (const Row &r : std::as_const(rows).first(most))
        out << QVariantMap{ { u"id"_s, r.id }, { u"game"_s, m_games->find(r.id)->name }, { u"name"_s, r.item->name }, { u"text"_s, r.item->text },
                            { u"icon"_s, r.item->icon }, { u"when"_s, r.item->when }, { u"rarity"_s, r.item->rarity } };
    return out;
}

QList<Achievements::Earned> Achievements::earned(qint64 from, qint64 to) const
{
    const_cast<Achievements *>(this)->gather();
    QList<Earned> out;
    for (auto it = m_lists.cbegin(); it != m_lists.cend(); ++it)
        if (const Game *g = m_games->find(it.key()); g && !g->hidden)
            for (const Item &i : it->items)
                if (i.done && i.when > 0 && i.when >= from && i.when < to)
                    out << Earned{ it.key(), i };
    std::sort(out.begin(), out.end(), [](const Earned &a, const Earned &b) { return a.item.when < b.item.when; });
    return out;
}

QHash<QString, qint64> Achievements::completed(qint64 from, qint64 to) const
{
    const_cast<Achievements *>(this)->gather();
    QHash<QString, qint64> out;
    for (auto it = m_lists.cbegin(); it != m_lists.cend(); ++it) {
        const Game *g = m_games->find(it.key());
        if (!g || g->hidden || it->items.isEmpty() || it->done() != it->items.size())
            continue;
        qint64 last = 0;
        for (const Item &i : it->items)
            last = std::max(last, i.when);
        if (last >= from && last < to)
            out.insert(it.key(), last);
    }
    return out;
}

QVariantMap Achievements::totals(int) const
{
    const_cast<Achievements *>(this)->gather();
    int done = 0, total = 0, games = 0, complete = 0;
    for (auto it = m_lists.cbegin(); it != m_lists.cend(); ++it) {
        const Game *g = m_games->find(it.key());
        const int d = it->done();
        if (!g || g->hidden || !d)
            continue;
        done += d;
        total += int(it->items.size());
        ++games;
        complete += d == it->items.size();
    }
    return { { u"done"_s, done }, { u"total"_s, total }, { u"games"_s, games }, { u"complete"_s, complete } };
}

// ---- Looking

void Achievements::open(const QString &id)
{
    if (!m_games->find(id))
        return;
    if (!m_lists.contains(id)) {
        const List kept = load(id);
        if (!kept.state.isEmpty())
            show(id, kept);
    }
    if (nowSecs() - m_lists.value(id).fetched > freshFor)
        fetch(id, false);
}

void Achievements::refresh(const QString &id) { fetch(id, false); }

void Achievements::afterPlay(const QString &id)
{
    QTimer::singleShot(settleDelay, this, [this, id] { fetch(id, true); });
}

bool Achievements::unlocked(const QString &id, const QString &from, Item &item)
{
    if (!m_lists.contains(id))
        m_lists.insert(id, load(id));
    List list = m_lists.value(id);
    item.done = true;
    item.when = nowSecs();
    const auto it = std::find_if(list.items.begin(), list.items.end(), [&](const Item &i) { return i.key == item.key; });
    if (it != list.items.end()) {
        if (it->done)
            return false;
        if (item.rarity < 0)
            item.rarity = it->rarity;
        *it = item;
    } else {
        list.items << item;
        list.fetched = 0; // the others aren't known yet
    }
    list.state = u"ready"_s;
    list.from = from;
    save(id, list);
    show(id, list);
    return true;
}

void Achievements::show(const QString &id, const List &list)
{
    m_lists.insert(id, list);
    tell();
}

void Achievements::fetch(const QString &id, bool played)
{
    const Game *found = m_games->find(id);
    if (!found || found->kind != "game"_L1 || found->isLauncher() || m_busy.contains(id))
        return;
    const Game g = *found;
    if (!m_lists.contains(id))
        m_lists.insert(id, load(id));
    const Finish done = [this, id, played](const List &list) { finish(id, list, played); };
    m_busy.insert(id);
    if (g.source == "steam"_L1)
        fetchSteam(g, done);
    else if (g.source == "epic"_L1)
        fetchEpic(g, done);
    else if (g.source == "gog"_L1)
        fetchGog(g, done);
    else if (g.emulated() && g.platform == "ps3"_L1)
        done(trophies(trophyFolder(g)));
    else if (g.emulated())
        fetchRetro(g, m_lists.value(id).ref, done);
    else
        done({ u"none"_s, {}, {}, {}, 0, {} });
    if (m_busy.contains(id))
        tell();
}

// An empty state means there was nothing to ask, so what's known stays without a word about it.
void Achievements::finish(const QString &id, List list, bool played)
{
    m_busy.remove(id);
    const List before = m_lists.value(id);
    if (list.state.isEmpty() || (list.state == "failed"_L1 && !before.items.isEmpty())) {
        if (!before.items.isEmpty())
            list = before;
        else if (list.state.isEmpty())
            list.state = u"none"_s;
        m_lists.insert(id, list);
        tell();
        return;
    }
    list.fetched = list.state == "failed"_L1 ? 0 : nowSecs();
    // Seen here a moment ago, but it isn't at the store yet
    for (Item &i : list.items)
        if (!i.done)
            for (const Item &b : before.items)
                if (b.key == i.key && b.done && b.when > nowSecs() - 1800) {
                    i.done = true;
                    i.when = b.when;
                }
    // Rarities may only be missing because the internet is
    for (Item &i : list.items)
        if (i.rarity < 0)
            for (const Item &b : before.items)
                if (b.key == i.key) {
                    i.rarity = b.rarity;
                    break;
                }
    if (list.state != "failed"_L1)
        save(id, list);
    show(id, list);

    const Game *g = m_games->find(id);
    if (!played || !g || before.items.isEmpty())
        return;
    QSet<QString> had;
    for (const Item &i : before.items)
        if (i.done)
            had.insert(i.key);
    QStringList got;
    for (const Item &i : std::as_const(list.items))
        // Something from long ago was only seen now
        if (i.done && !had.contains(i.key) && (!i.when || i.when > nowSecs() - 86400))
            got << i.name;
    if (got.size() == 1)
        emit message(tr("New achievement in %1: %2").arg(g->name, got.first()));
    else if (!got.isEmpty())
        emit message(tr("%1 new achievements in %2: %3").arg(QString::number(got.size()), g->name, got.first(std::min<qsizetype>(3, got.size())).join(", "_L1) + (got.size() > 3 ? u"…"_s : QString())));
}

void Achievements::json(const QUrl &url, const Object &done)
{
    m_online->get(url, [done](int status, const QByteArray &body) { done(status, QJsonDocument::fromJson(body)); });
}

// ---- Steam

Achievements::List Achievements::steamFiles(const Vdf &schema, const Vdf &stats, const QString &app)
{
    const auto word = [](const Vdf &v) { return v.children.isEmpty() ? v.value : v[u"english"].value; };
    const auto picture = [&app](const QString &name) {
        return name.isEmpty() ? QString() : Online::address(u"icons"_s, u"/%1/%2"_s.arg(app, name));
    };
    List list{ u"ready"_s, u"Steam"_s, {}, {}, 0, {} };
    const Vdf &top = schema.children.isEmpty() ? schema : schema.children.first();
    const Vdf &have = stats.children.isEmpty() ? stats : stats.children.first();
    for (const Vdf &group : top[u"stats"].children) {
        const Vdf &now = have[group.name];
        const quint32 bits = quint32(now.number(u"data"));
        for (const Vdf &bit : group[u"bits"].children) {
            const int n = bit.name.toInt();
            const Vdf &show = bit[u"display"];
            Item i;
            i.key = bit.text(u"name");
            i.name = word(show[u"name"]);
            i.text = word(show[u"desc"]);
            i.icon = picture(show.text(u"icon"));
            i.grey = picture(show.text(u"icon_gray"));
            i.hidden = show.number(u"hidden");
            i.done = n >= 0 && n < 32 && (bits >> n & 1);
            i.when = i.done ? now[u"AchievementTimes"].number(bit.name) : 0;
            if (i.name.isEmpty())
                i.name = i.key;
            if (!i.key.isEmpty())
                list.items << i;
        }
    }
    if (list.items.isEmpty())
        list.state = u"none"_s;
    return list;
}

void Achievements::fetchSteam(const Game &g, const Finish &done)
{
    const QString app = g.sourceId, folder = m_root + "/appcache/stats/"_L1;
    List disk{ u"none"_s, u"Steam"_s, {}, {}, 0, {} };
    if (!m_root.isEmpty())
        disk = steamFiles(Vdf::loadBinary(folder + "UserGameStatsSchema_"_L1 + app + ".bin"_L1),
                          Vdf::loadBinary(folder + "UserGameStats_"_L1 + m_account + u'_' + app + ".bin"_L1), app);
    if (!Online::enabled()) {
        done(disk.items.isEmpty() ? List() : disk);
        return;
    }
    if (m_key.isEmpty() || m_id64.isEmpty()) {
        if (disk.items.isEmpty()) {
            // Not known here isn't the same as none
            List none;
            none.state = u"none"_s;
            none.note = tr("Without a Steam Web API key, only the achievements of games played on this computer are known. Settings has a place for one.");
            done(none);
        } else {
            rarities(app, disk, done);
        }
        return;
    }
    // The list on disk is shown while the newest is on its way
    if (!disk.items.isEmpty() && m_lists.value(g.id).items.isEmpty())
        m_lists.insert(g.id, disk);

    const auto ask = [this](const QString &path, QUrlQuery query, const Object &answer) {
        query.addQueryItem(u"key"_s, m_key);
        query.addQueryItem(u"l"_s, u"english"_s);
        QUrl url(Online::address(u"steam"_s, path));
        url.setQuery(query);
        json(url, answer);
    };
    ask(u"/ISteamUserStats/GetPlayerAchievements/v1/"_s, { { u"steamid"_s, m_id64 }, { u"appid"_s, app } },
        [this, ask, app, disk, done](int status, const QJsonDocument &doc) {
        const QJsonObject o = doc.object().value("playerstats"_L1).toObject();
        const QJsonArray have = o.value("achievements"_L1).toArray();
        if (have.isEmpty()) {
            if (!disk.items.isEmpty()) {
                rarities(app, disk, done);
                return;
            }
            List list{ u"none"_s, u"Steam"_s, {}, {}, 0, {} };
            if (status == 403 && o.value("error"_L1).toString().contains("not public"_L1, Qt::CaseInsensitive))
                list.note = tr("Steam only shares achievements while “Game details” is public in your profile's privacy settings.");
            else if (status == 0 || status == 401 || status == 403 || status == 429 || status >= 500)
                list.state = u"failed"_s;
            done(list);
            return;
        }
        QHash<QString, QJsonObject> mine;
        for (const QJsonValue &v : have)
            mine.insert(v.toObject().value("apiname"_L1).toString(), v.toObject());
        const auto fill = [mine](List &list) {
            for (Item &i : list.items) {
                const auto it = mine.constFind(i.key);
                if (it == mine.constEnd())
                    continue;
                i.done = it->value("achieved"_L1).toInt() != 0;
                i.when = i.done ? it->value("unlocktime"_L1).toInteger() : 0;
            }
        };
        const bool all = std::all_of(mine.keyBegin(), mine.keyEnd(), [&](const QString &key) {
            return std::any_of(disk.items.begin(), disk.items.end(), [&](const Item &i) { return i.key == key; });
        });
        if (all) {
            List list = disk;
            fill(list);
            rarities(app, list, done);
            return;
        }
        // Names, pictures and what's hidden
        ask(u"/ISteamUserStats/GetSchemaForGame/v2/"_s, { { u"appid"_s, app } }, [this, app, mine, fill, done](int, const QJsonDocument &doc) {
            List list{ u"ready"_s, u"Steam"_s, {}, {}, 0, {} };
            const QJsonArray all = doc.object().value("game"_L1).toObject().value("availableGameStats"_L1).toObject().value("achievements"_L1).toArray();
            for (const QJsonValue &v : all) {
                const QJsonObject a = v.toObject();
                Item i;
                i.key = a.value("name"_L1).toString();
                i.name = a.value("displayName"_L1).toString(i.key);
                i.text = a.value("description"_L1).toString();
                i.icon = a.value("icon"_L1).toString();
                i.grey = a.value("icongray"_L1).toString();
                i.hidden = a.value("hidden"_L1).toInt() != 0;
                list.items << i;
            }
            if (list.items.isEmpty())
                for (const QJsonObject &a : mine) {
                    Item i;
                    i.key = a.value("apiname"_L1).toString();
                    i.name = a.value("name"_L1).toString(i.key);
                    i.text = a.value("description"_L1).toString();
                    list.items << i;
                }
            fill(list);
            rarities(app, list, done);
        });
    });
}

void Achievements::rarities(const QString &app, List list, const Finish &done)
{
    QUrl url(Online::address(u"steam"_s, u"/ISteamUserStats/GetGlobalAchievementPercentagesForApp/v2/"_s));
    url.setQuery(QUrlQuery{ { u"gameid"_s, app } });
    json(url, [list, done](int, const QJsonDocument &doc) mutable {
        QHash<QString, double> percent;
        for (const QJsonValue &v : doc.object().value("achievementpercentages"_L1).toObject().value("achievements"_L1).toArray())
            percent.insert(v.toObject().value("name"_L1).toString(), v.toObject().value("percent"_L1).toVariant().toDouble()); // a number, or one in quotes
        for (Item &i : list.items)
            i.rarity = percent.value(i.key, -1);
        done(list);
    });
}

// ---- Epic and GOG

static qint64 timeOf(QString text)
{
    const QDateTime t = QDateTime::fromString(text.replace(u' ', u'T'), Qt::ISODateWithMs);
    return t.isValid() ? t.toSecsSinceEpoch() : 0;
}

void Achievements::fetchEpic(const Game &g, const Finish &done)
{
    if (!Online::enabled() || !m_stores->signedIn(u"epic"_s)) {
        done({});
        return;
    }
    m_stores->run(u"epic"_s, { u"achievements"_s, g.sourceId, u"--hidden"_s, u"--json"_s }, [done](const Stores::Result &r) {
        List list{ r.code == 0 ? u"none"_s : u"failed"_s, u"Epic Games"_s, {}, {}, 0, {} };
        const QJsonObject o = QJsonDocument::fromJson(r.out).object();
        for (const auto &group : { "completed"_L1, "in_progress"_L1, "uninitiated"_L1, "hidden"_L1 })
            for (const QJsonValue &v : o.value(group).toArray()) {
                const QJsonObject a = v.toObject();
                Item i;
                i.key = a.value("name"_L1).toString();
                i.name = a.value("display_name"_L1).toString(i.key);
                i.text = a.value("description"_L1).toString();
                i.icon = a.value("icon_link"_L1).toString();
                i.grey = a.value("unlocked"_L1).toBool() ? QString() : i.icon;
                i.hidden = a.value("hidden"_L1).toBool();
                i.done = a.value("unlocked"_L1).toBool();
                i.when = i.done ? timeOf(a.value("unlock_date"_L1).toString()) : 0;
                i.rarity = a.value("rarity"_L1).toObject().value("percent"_L1).toDouble(-1);
                if (const int xp = a.value("xp"_L1).toInt())
                    i.worth = tr("%1 XP").arg(xp);
                list.items << i;
            }
        if (!list.items.isEmpty())
            list.state = u"ready"_s;
        done(list);
    });
}

// Each game has an id and a password of its own with GOG, which come with its list of files.
void Achievements::gogClient(const Game &g, const std::function<void(const QString &, const QString &)> &done)
{
    QFile f(Stores::configFolder(u"gog"_s) + "/heroic_gogdl/manifests/"_L1 + g.sourceId);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        if (const QString id = o.value("clientId"_L1).toString(), secret = o.value("clientSecret"_L1).toString(); !id.isEmpty() && !secret.isEmpty()) {
            done(id, secret);
            return;
        }
    }
    m_stores->web(QUrl(Stores::address(u"content"_s, u"/products/%1/os/windows/builds?generation=2&_version=2"_s.arg(g.sourceId))),
                  [this, done](int, const QByteArray &body) {
        const QJsonArray builds = QJsonDocument::fromJson(body).object().value("items"_L1).toArray();
        const QUrl link(builds.isEmpty() ? QString() : builds.first().toObject().value("link"_L1).toString());
        if (!link.isValid() || link.isEmpty()) {
            done({}, {});
            return;
        }
        m_stores->web(link, [done](int, const QByteArray &body) {
            QJsonObject o = QJsonDocument::fromJson(body).object();
            if (o.isEmpty()) // compressed; Qt wants to be told a size, but goes past it
                o = QJsonDocument::fromJson(qUncompress(QByteArray("\0\0\x10\0", 4) + body)).object();
            done(o.value("clientId"_L1).toString(), o.value("clientSecret"_L1).toString());
        });
    });
}

void Achievements::fetchGog(const Game &g, const Finish &done)
{
    if (!Online::enabled() || !m_stores->signedIn(u"gog"_s)) {
        done({});
        return;
    }
    gogClient(g, [this, done](const QString &client, const QString &secret) {
        List none{ u"none"_s, u"GOG"_s, {}, {}, 0, {} };
        if (client.isEmpty() || secret.isEmpty()) {
            done(none);
            return;
        }
        m_stores->run(u"gog"_s, { u"auth"_s, u"--client-id"_s, client, u"--client-secret"_s, secret }, [this, client, none, done](const Stores::Result &r) {
            const QJsonObject o = QJsonDocument::fromJson(r.out).object();
            const QString token = o.value("access_token"_L1).toString(), user = o.value("user_id"_L1).toString();
            List list = none;
            if (token.isEmpty() || user.isEmpty()) {
                list.state = u"failed"_s;
                done(list);
                return;
            }
            m_stores->web(QUrl(Stores::address(u"gameplay"_s, u"/clients/%1/users/%2/achievements"_s.arg(client, user))), [list, done](int status, const QByteArray &body) mutable {
                for (const QJsonValue &v : QJsonDocument::fromJson(body).object().value("items"_L1).toArray()) {
                    const QJsonObject a = v.toObject();
                    Item i;
                    i.key = a.value("achievement_key"_L1).toString();
                    i.name = a.value("name"_L1).toString(i.key);
                    i.text = a.value("description"_L1).toString();
                    i.icon = a.value("image_url_unlocked"_L1).toString();
                    i.grey = a.value("image_url_locked"_L1).toString();
                    i.hidden = !a.value("visible"_L1).toBool(true);
                    i.when = timeOf(a.value("date_unlocked"_L1).toString());
                    i.done = i.when > 0;
                    i.rarity = a.value("rarity"_L1).toDouble(-1);
                    list.items << i;
                }
                if (!list.items.isEmpty())
                    list.state = u"ready"_s;
                else if (status == 0 || status == 429 || status >= 500)
                    list.state = u"failed"_s;
                done(list);
            }, token.toLatin1());
        });
    });
}

// ---- PlayStation 3

static QStringList trophyHomes()
{
    QStringList out;
    for (const QString &root : { QDir::homePath() + "/.config/rpcs3"_L1, QDir::homePath() + "/.var/app/net.rpcs3.RPCS3/config/rpcs3"_L1 })
        for (const QString &user : QDir(root + "/dev_hdd0/home"_L1).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            out << root + "/dev_hdd0/home/"_L1 + user + "/trophy/"_L1;
    return out;
}

static QByteArray trophyConf(const QString &folder)
{
    QFile f(folder + "/TROPCONF.SFM"_L1);
    const QByteArray all = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    const qsizetype from = all.indexOf("<trophyconf"); // a signature comes first
    return from < 0 ? QByteArray() : all.sliced(from);
}

// The game says which set of trophies is its own. A disc image can't be looked into, so there the
// name decides.
QString Achievements::trophyFolder(const Game &g)
{
    const QStringList homes = trophyHomes();
    const auto of = [&homes](const QString &set) {
        for (const QString &home : homes)
            if (QFile::exists(home + set + "/TROPCONF.SFM"_L1))
                return home + set;
        return QString();
    };
    QString at = QFileInfo(g.path).isDir() ? g.path : QFileInfo(g.path).path();
    for (int i = 0; i < 4 && at.size() > 1; ++i, at = QFileInfo(at).path())
        for (const auto &inside : { "/TROPDIR"_L1, "/PS3_GAME/TROPDIR"_L1 })
            for (const QString &set : QDir(at + inside).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                if (const QString found = of(set); !found.isEmpty())
                    return found;
    const QString name = Online::plainName(g.name);
    for (const QString &home : homes)
        for (const QString &set : QDir(home).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            QXmlStreamReader xml(trophyConf(home + set));
            while (xml.readNextStartElement() || !xml.atEnd())
                if (xml.isStartElement() && xml.name() == "title-name"_L1) {
                    if (Online::plainName(xml.readElementText()) == name)
                        return home + set;
                    break;
                }
        }
    return {};
}

Achievements::List Achievements::trophies(const QString &folder)
{
    List list{ u"none"_s, u"RPCS3"_s, {}, {}, 0, {} };
    if (folder.isEmpty()) {
        list.note = tr("RPCS3 sets up a game's trophies the first time it runs.");
        return list;
    }
    QHash<int, qint64> got; // trophy → when
    QFile f(folder + "/TROPUSR.DAT"_L1);
    if (f.open(QIODevice::ReadOnly) && f.size() < (4 << 20)) {
        const QByteArray d = f.readAll();
        const auto n32 = [&d](qint64 at) { return at >= 0 && at + 4 <= d.size() ? qFromBigEndian<quint32>(d.constData() + at) : 0; };
        const auto n64 = [&d](qint64 at) { return at >= 0 && at + 8 <= d.size() ? qFromBigEndian<quint64>(d.constData() + at) : 0; };
        const quint32 tables = n32(0) == 0x818F54AD ? std::min<quint32>(n32(8), 16) : 0;
        for (quint32 t = 0; t < tables; ++t) {
            const qint64 head = 48 + 32 * t; // the header, then one of these for each table
            const quint32 size = n32(head + 4), count = std::min<quint32>(n32(head + 12), 512);
            const qint64 from = qint64(n64(head + 16));
            if (n32(head) != 6)
                continue;
            for (quint32 i = 0; i < count; ++i) {
                const qint64 at = from + qint64(i) * (16 + size);
                if (n32(at) == 6 && n32(at + 20))
                    got.insert(int(n32(at + 16)), std::max<qint64>(0, qint64(n64(at + 40) / 1000000) - 62135596800)); // from the year 1
            }
        }
    }
    QXmlStreamReader xml(trophyConf(folder));
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != "trophy"_L1)
            continue;
        const auto a = xml.attributes();
        const int id = a.value("id"_L1).toInt();
        const QString kind = a.value("ttype"_L1).toString();
        Item i;
        i.key = QString::number(id);
        i.hidden = a.value("hidden"_L1) == "yes"_L1;
        i.worth = kind == "P"_L1 ? tr("Platinum") : kind == "G"_L1 ? tr("Gold") : kind == "S"_L1 ? tr("Silver") : tr("Bronze");
        while (xml.readNextStartElement()) {
            if (xml.name() == "name"_L1)
                i.name = xml.readElementText();
            else if (xml.name() == "detail"_L1)
                i.text = xml.readElementText();
            else
                xml.skipCurrentElement();
        }
        if (const QString icon = folder + u"/TROP%1.PNG"_s.arg(id, 3, 10, QChar(u'0')); QFile::exists(icon))
            i.icon = icon;
        i.done = got.contains(id);
        i.when = got.value(id);
        list.items << i;
    }
    if (!list.items.isEmpty())
        list.state = u"ready"_s;
    return list;
}

// ---- RetroAchievements

int Achievements::retroConsole(const QString &console)
{
    static const QHash<QString, int> numbers{
        { u"md"_s, 1 }, { u"n64"_s, 2 }, { u"snes"_s, 3 }, { u"gb"_s, 4 }, { u"gba"_s, 5 }, { u"gbc"_s, 6 }, { u"nes"_s, 7 }, { u"pce"_s, 8 },
        { u"segacd"_s, 9 }, { u"32x"_s, 10 }, { u"sms"_s, 11 }, { u"psx"_s, 12 }, { u"lynx"_s, 13 }, { u"ngpc"_s, 14 }, { u"gg"_s, 15 },
        { u"gc"_s, 16 }, { u"nds"_s, 18 }, { u"wii"_s, 19 }, { u"ps2"_s, 21 }, { u"a2600"_s, 25 }, { u"vb"_s, 28 }, { u"saturn"_s, 39 },
        { u"dreamcast"_s, 40 }, { u"psp"_s, 41 }, { u"a7800"_s, 51 }, { u"wswan"_s, 53 },
        { u"jaguar"_s, 17 }, { u"pokemini"_s, 24 }, { u"arcade"_s, 27 }, { u"neogeo"_s, 27 }, { u"msx"_s, 29 }, { u"sg1000"_s, 33 }, { u"3do"_s, 43 }, { u"coleco"_s, 44 },
        { u"intv"_s, 45 }, { u"vectrex"_s, 46 }, { u"neocd"_s, 56 }, { u"pcecd"_s, 76 },
    };
    return numbers.value(console);
}

// What a cartridge's file is known by there: its contents without what dumping tools put in front.
// Discs and archives aren't looked into, and go by their names.
QString Achievements::romHash(const QString &file, const QString &console)
{
    static const QSet<QString> plain{ u"md"_s, u"gb"_s, u"gba"_s, u"gbc"_s, u"32x"_s, u"sms"_s, u"gg"_s, u"vb"_s, u"ngpc"_s, u"wswan"_s, u"a2600"_s,
                                      u"jaguar"_s, u"pokemini"_s, u"msx"_s, u"sg1000"_s, u"coleco"_s, u"intv"_s, u"vectrex"_s };
    // An arcade game is known by its short name
    if (console == "arcade"_L1 || console == "neogeo"_L1)
        return QString::fromLatin1(QCryptographicHash::hash(QFileInfo(file).completeBaseName().toUtf8(), QCryptographicHash::Md5).toHex());
    static const QSet<QString> packed{ u"zip"_s, u"7z"_s, u"chd"_s, u"cue"_s, u"m3u"_s, u"gz"_s };
    const bool nes = console == "nes"_L1, snes = console == "snes"_L1, n64 = console == "n64"_L1;
    QFile f(file);
    if (!(plain.contains(console) || nes || snes || n64) || packed.contains(QFileInfo(file).suffix().toLower())
        || f.size() > mostToHash || !f.open(QIODevice::ReadOnly))
        return {};
    QByteArray d = f.readAll();
    if (nes && (d.startsWith("NES\x1a") || d.startsWith("FDS\x1a")))
        d.remove(0, 16);
    else if (snes && d.size() % 0x2000 == 512)
        d.remove(0, 512);
    else if (n64 && d.size() > 4) { // three orders of bytes are around; the first four tell which
        const uchar first = uchar(d.at(0));
        const int step = first == 0x37 ? 2 : first == 0x40 ? 4 : 0;
        for (qsizetype i = 0; step && i + step <= d.size(); i += step)
            std::reverse(d.begin() + i, d.begin() + i + step);
    }
    return QString::fromLatin1(QCryptographicHash::hash(d, QCryptographicHash::Md5).toHex());
}

void Achievements::setRetro(const QString &user, const QString &key)
{
    const QString u = user.trimmed(), k = key.trimmed();
    const auto keep = [this](const QString &u, const QString &k) {
        if (!Secrets::write(retroSecret, u.isEmpty() ? QString() : u + u'\n' + k)) {
            emit failed(tr("The key couldn't be saved."));
            return;
        }
        m_retroUser = u;
        m_retroKey = k;
        for (auto it = m_lists.begin(); it != m_lists.end(); ++it)
            it->fetched = 0; // look again
        emit retroChanged();
    };
    if (u.isEmpty() || k.isEmpty()) {
        keep({}, {});
        return;
    }
    if (m_retroChecking)
        return;
    m_retroChecking = true;
    emit retroChanged();
    QUrl url(Online::address(u"retro"_s, u"/API/API_GetUserProfile.php"_s));
    url.setQuery(QUrlQuery{ { u"y"_s, k }, { u"u"_s, u } });
    json(url, [this, u, k, keep](int status, const QJsonDocument &doc) {
        m_retroChecking = false;
        const QString name = doc.object().value("User"_L1).toString();
        if (!name.isEmpty()) {
            keep(name, k);
            emit message(tr("Achievements of emulated games come from RetroAchievements now."));
        } else {
            emit retroChanged();
            // The address has the key in it, so no more than this is said
            emit failed(status == 401 || status == 403 ? tr("RetroAchievements didn't accept the key.")
                        : status == 404 ? tr("RetroAchievements has no user called %1.").arg(u) : tr("RetroAchievements couldn't be reached."));
        }
    });
}

void Achievements::retroList(int console, const std::function<void(const QJsonArray &, const QString &)> &done)
{
    const QString path = Stores::dataFolder(u"retroachievements/%1.json"_s.arg(console));
    QFile f(path);
    const bool there = f.open(QIODevice::ReadOnly);
    const QJsonArray kept = there ? QJsonDocument::fromJson(f.readAll()).array() : QJsonArray();
    if (!kept.isEmpty() && QFileInfo(path).lastModified().daysTo(QDateTime::currentDateTime()) < retroListDays) {
        done(kept, {});
        return;
    }
    QUrl url(Online::address(u"retro"_s, u"/API/API_GetGameList.php"_s));
    url.setQuery(QUrlQuery{ { u"y"_s, m_retroKey }, { u"i"_s, QString::number(console) }, { u"h"_s, u"1"_s }, { u"f"_s, u"1"_s } });
    json(url, [path, kept, done](int status, const QJsonDocument &doc) {
        const QJsonArray list = doc.array();
        if (list.isEmpty()) {
            done(kept, status == 401 || status == 403 ? tr("RetroAchievements didn't accept the key.") : tr("RetroAchievements couldn't be reached."));
            return;
        }
        QDir().mkpath(QFileInfo(path).path());
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(doc.toJson(QJsonDocument::Compact));
            f.commit();
        }
        done(list, {});
    });
}

void Achievements::fetchRetro(const Game &g, const QString &known, const Finish &done)
{
    const int console = retroConsole(g.platform);
    if (!Online::enabled()) {
        done({});
        return;
    }
    if (!console || m_retroKey.isEmpty()) {
        List none;
        none.state = u"none"_s;
        if (console)
            none.note = tr("RetroAchievements has achievements for games of this console. Settings has a place for your key.");
        done(none);
        return;
    }
    if (!known.isEmpty()) {
        retroProgress(known, done);
        return;
    }
    retroList(console, [this, g, done](const QJsonArray &games, const QString &problem) {
        List list{ u"none"_s, u"RetroAchievements"_s, problem, {}, 0, {} };
        if (games.isEmpty()) {
            list.state = u"failed"_s;
            done(list);
            return;
        }
        QPointer<Achievements> me = this;
        QThreadPool::globalInstance()->start([me, g, games, list, done] {
            const QString hash = romHash(g.path, g.platform), name = Online::plainName(g.name), file = Online::plainName(Emulators::cleanName(QFileInfo(Emulators::titled(g.platform, g.path)).completeBaseName()));
            QString byName, ref;
            for (const QJsonValue &v : games) {
                const QJsonObject o = v.toObject();
                const QString title = o.value("Title"_L1).toString(), id = QString::number(o.value("ID"_L1).toInteger());
                if (!hash.isEmpty() && o.value("Hashes"_L1).toArray().contains(hash)) {
                    ref = id;
                    break;
                }
                // Hacks and extra sets are listed with a mark, and some titles have two names
                if (!byName.isEmpty() || title.startsWith(u'~') || title.contains("[Subset"_L1))
                    continue;
                for (const QString &t : title.split(" | "_L1))
                    if (const QString p = Online::plainName(t); !p.isEmpty() && (p == name || p == file))
                        byName = id;
            }
            if (ref.isEmpty())
                ref = byName;
            QMetaObject::invokeMethod(qApp, [me, ref, list, done] {
                if (!me)
                    return;
                if (ref.isEmpty())
                    done(list);
                else
                    me->retroProgress(ref, done);
            });
        });
    });
}

void Achievements::retroProgress(const QString &ref, const Finish &done)
{
    QUrl url(Online::address(u"retro"_s, u"/API/API_GetGameInfoAndUserProgress.php"_s));
    url.setQuery(QUrlQuery{ { u"y"_s, m_retroKey }, { u"u"_s, m_retroUser }, { u"g"_s, ref } });
    json(url, [ref, done](int status, const QJsonDocument &doc) {
        List list{ u"none"_s, u"RetroAchievements"_s, {}, ref, 0, {} };
        const QJsonObject o = doc.object();
        const double players = o.value("NumDistinctPlayers"_L1).toDouble();
        // PHP writes an empty list as [] and a filled one as {}
        const QJsonObject all = o.value("Achievements"_L1).toObject();
        for (const QJsonValue &v : all) {
            const QJsonObject a = v.toObject();
            const QString badge = Online::address(u"badges"_s, u"/Badge/"_s + a.value("BadgeName"_L1).toString()), date = a.value("DateEarned"_L1).toString();
            Item i;
            i.key = QString::number(a.value("ID"_L1).toInteger());
            i.name = a.value("Title"_L1).toString();
            i.text = a.value("Description"_L1).toString();
            i.icon = badge + ".png"_L1;
            i.grey = badge + "_lock.png"_L1;
            i.done = !date.isEmpty();
            i.when = i.done ? timeOf(date + u'Z') : 0;
            i.rarity = players > 0 ? 100 * a.value("NumAwarded"_L1).toDouble() / players : -1;
            i.worth = tr("%1 points").arg(a.value("Points"_L1).toInt());
            list.items << i;
        }
        if (!list.items.isEmpty())
            list.state = u"ready"_s;
        else if (o.isEmpty()) {
            list.state = u"failed"_s;
            if (status == 401 || status == 403)
                list.note = tr("RetroAchievements didn't accept the key.");
        }
        done(list);
    });
}
