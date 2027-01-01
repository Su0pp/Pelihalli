#include "online.h"
#include "database.h"
#include "emulators.h"
#include "launchers.h"
#include "library.h"
#include "secrets.h"
#include "specs.h"
#include "stores.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTextDocumentFragment>
#include <QUrlQuery>

#include <memory>

using namespace Qt::StringLiterals;

namespace {

constexpr int tagCount = 8;                         // the ones most players agree on
constexpr int storeGap = 1500;                      // ms; Steam's store allows about 200 requests in 5 minutes
constexpr qint64 refreshAfter = 60 * 24 * 60 * 60;  // seconds
constexpr qint64 biggestPicture = 40 * 1024 * 1024;

qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }

QString joined(const QJsonArray &a, const QString &key = {})
{
    QStringList out;
    for (const QJsonValue &v : a) {
        const QString s = key.isEmpty() ? v.toString() : v.toObject().value(key).toString();
        if (!s.isEmpty() && !out.contains(s))
            out << s;
    }
    return out.join(u", "_s);
}

QString igdbImage(const QJsonValue &image, const char *size)
{
    const QString id = image.toObject().value("image_id"_L1).toString();
    return id.isEmpty() ? QString() : u"https://images.igdb.com/igdb/image/upload/t_%1/%2.jpg"_s.arg(QLatin1String(size), id);
}

QJsonObject firstOf(const QByteArray &json) { return QJsonDocument::fromJson(json).array().at(0).toObject(); }

} // namespace

Online::Online(Database *db, const GameModel *games, QObject *parent) : QObject(parent), m_db(db), m_games(games)
{
    m_gridKey = Secrets::read(u"steamgriddb-key"_s);
    const QString igdb = Secrets::read(u"igdb-keys"_s);
    m_igdbId = igdb.section(u'\n', 0, 0);
    m_igdbSecret = igdb.section(u'\n', 1, 1);
    m_storeTimer.setSingleShot(true);
    connect(&m_storeTimer, &QTimer::timeout, this, &Online::nextStore);
    m_tagTimer.setSingleShot(true);
    m_tagTimer.setInterval(20000);
    connect(&m_tagTimer, &QTimer::timeout, this, [this] { askTags(std::exchange(m_tagApps, {})); });
}

const QJsonObject &Online::Kept::get() const
{
    if (!m_raw.isEmpty())
        m_json = QJsonDocument::fromJson(std::exchange(m_raw, {})).object();
    return m_json;
}

void Online::load()
{
    m_tags = m_db->tags();
    for (const Database::Info &i : m_db->infos())
        m_info.insert(i.gameId, { i.json.isEmpty() ? u"none"_s : u"ready"_s, i.match, Kept(i.json), i.fetched, i.chosen });
}

bool Online::enabled() { return QSettings().value(u"online"_s, true).toBool(); }

// PELIHALLI_ONLINE_API sends everything to a test server instead.
QString Online::address(const QString &service, const QString &path)
{
    static const QHash<QString, QString> hosts{
        { u"store"_s, u"https://store.steampowered.com"_s }, { u"steam"_s, u"https://api.steampowered.com"_s },
        { u"cdn"_s, u"https://shared.steamstatic.com/store_item_assets/"_s }, { u"grid"_s, u"https://www.steamgriddb.com/api/v2"_s },
        { u"igdb"_s, u"https://api.igdb.com/v4"_s }, { u"twitch"_s, u"https://id.twitch.tv"_s },
        { u"saves"_s, u"https://raw.githubusercontent.com"_s },
        { u"clan"_s, u"https://clan.akamai.steamstatic.com/images"_s }, // pictures in news
        { u"icons"_s, u"https://cdn.cloudflare.steamstatic.com/steamcommunity/public/images/apps"_s },
        { u"retro"_s, u"https://retroachievements.org"_s }, { u"badges"_s, u"https://media.retroachievements.org"_s },
        { u"boxes"_s, u"https://thumbnails.libretro.com"_s },
        { u"freegames"_s, u"https://www.freesteamgames.now"_s }, { u"gamerpower"_s, u"https://www.gamerpower.com"_s }, { u"ggdeals"_s, u"https://api.gg.deals"_s },
        { u"thunderstore"_s, u"https://thunderstore.io"_s }, { u"gamebanana"_s, u"https://gamebanana.com/apiv11"_s },
        { u"protondb"_s, u"https://www.protondb.com"_s }, { u"anticheat"_s, u"https://raw.githubusercontent.com/AreWeAntiCheatYet/AreWeAntiCheatYet/HEAD"_s },
    };
    const QString test = qEnvironmentVariable("PELIHALLI_ONLINE_API");
    return (test.isEmpty() ? hosts.value(service) : test + u'/' + service + (service == "cdn"_L1 ? u"/"_s : QString())) + path;
}

// ---- Requests

static QNetworkRequest requestFor(const QUrl &url)
{
    QNetworkRequest r(url);
    r.setTransferTimeout(20000);
    r.setHeader(QNetworkRequest::UserAgentHeader, u"Pelihalli"_s);
    r.setRawHeader("Accept", "application/json, image/*");
    return r;
}

static void answer(QNetworkReply *reply, const std::function<void(int, const QByteArray &)> &done)
{
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    done(status == 200 && reply->error() != QNetworkReply::NoError ? 0 : status, reply->readAll());
}

void Online::get(const QUrl &url, const Answer &done, const QByteArray &bearer)
{
    QNetworkRequest r = requestFor(url);
    if (!bearer.isEmpty())
        r.setRawHeader("Authorization", "Bearer " + bearer);
    QNetworkReply *reply = m_net.get(r);
    connect(reply, &QNetworkReply::finished, this, [reply, done] { answer(reply, done); });
}

void Online::store(const QUrl &url, const Answer &done)
{
    m_store.prepend({ url, done }); // the page that was just opened goes first
    nextStore();
}

void Online::nextStore()
{
    if (m_store.isEmpty() || m_storeTimer.isActive())
        return;
    const qint64 since = m_lastStore.isValid() ? m_lastStore.elapsed() : storeGap;
    if (since < storeGap) {
        m_storeTimer.start(int(storeGap - since));
        return;
    }
    m_lastStore.start();
    const Call c = m_store.takeFirst();
    get(c.url, c.done);
    nextStore();
}

void Online::igdbToken(const std::function<void(bool)> &done)
{
    if (!m_token.isEmpty() && nowSecs() < m_tokenUntil) {
        done(true);
        return;
    }
    QNetworkRequest r = requestFor(QUrl(address(u"twitch"_s, u"/oauth2/token"_s)));
    r.setHeader(QNetworkRequest::ContentTypeHeader, u"application/x-www-form-urlencoded"_s);
    QUrlQuery form{ { u"client_id"_s, m_igdbId }, { u"client_secret"_s, m_igdbSecret }, { u"grant_type"_s, u"client_credentials"_s } };
    QNetworkReply *reply = m_net.post(r, form.toString(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply, done] {
        answer(reply, [this, done](int, const QByteArray &body) {
            const QJsonObject o = QJsonDocument::fromJson(body).object();
            m_token = o.value("access_token"_L1).toString();
            m_tokenUntil = nowSecs() + o.value("expires_in"_L1).toInteger() - 60;
            done(!m_token.isEmpty());
        });
    });
}

void Online::igdb(const QString &endpoint, const QByteArray &query, const Answer &done)
{
    if (!hasIgdbKeys()) {
        done(401, {});
        return;
    }
    igdbToken([this, endpoint, query, done](bool ok) {
        if (!ok) {
            done(401, {});
            return;
        }
        QNetworkRequest r = requestFor(QUrl(address(u"igdb"_s, u'/' + endpoint)));
        r.setRawHeader("Client-ID", m_igdbId.toUtf8());
        r.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
        r.setHeader(QNetworkRequest::ContentTypeHeader, u"text/plain"_s);
        QNetworkReply *reply = m_net.post(r, query);
        connect(reply, &QNetworkReply::finished, this, [this, reply, done] {
            answer(reply, [this, done](int status, const QByteArray &body) {
                if (status == 401)
                    m_token.clear(); // a new one next time
                done(status, body);
            });
        });
    });
}

// ---- Info

QString Online::plainName(const QString &name)
{
    QString out;
    QString words = name;
    words.remove(u'™').remove(u'℠'); // KD would make letters of them
    for (const QChar c : words.normalized(QString::NormalizationForm_KD).toLower())
        if (c.isLetterOrNumber())
            out += c;
    return out;
}

QJsonObject Online::parseSteam(const QByteArray &json, const QString &appId)
{
    const QJsonObject app = QJsonDocument::fromJson(json).object().value(appId).toObject();
    const QJsonObject d = app.value("data"_L1).toObject();
    if (!app.value("success"_L1).toBool() || d.isEmpty())
        return {};
    QJsonArray shots;
    for (const QJsonValue &v : d.value("screenshots"_L1).toArray())
        shots << QJsonObject{ { u"thumb"_s, v.toObject().value("path_thumbnail"_L1) }, { u"full"_s, v.toObject().value("path_full"_L1) } };
    return {
        { u"name"_s, d.value("name"_L1) },
        // Sent as HTML: "&amp;" and the like
        { u"description"_s, QTextDocumentFragment::fromHtml(d.value("short_description"_L1).toString()).toPlainText().trimmed() },
        { u"developers"_s, joined(d.value("developers"_L1).toArray()) },
        { u"publishers"_s, joined(d.value("publishers"_L1).toArray()) },
        { u"released"_s, d.value("release_date"_L1).toObject().value("date"_L1) },
        { u"genres"_s, joined(d.value("genres"_L1).toArray(), u"description"_s) },
        { u"score"_s, d.value("metacritic"_L1).toObject().value("score"_L1).toInt() },
        { u"scoreFrom"_s, u"Metacritic"_s },
        { u"screenshots"_s, shots },
        { u"source"_s, u"Steam"_s },
        { u"url"_s, "https://store.steampowered.com/app/"_L1 + appId },
        { u"needs"_s, Specs::parse(d) },
    };
}

QJsonObject Online::parseIgdb(const QJsonObject &g)
{
    if (g.value("name"_L1).toString().isEmpty())
        return {};
    QJsonArray makers, publishers, shots;
    for (const QJsonValue &v : g.value("involved_companies"_L1).toArray()) {
        const QJsonObject c = v.toObject();
        const QJsonValue name = c.value("company"_L1).toObject().value("name"_L1);
        if (c.value("developer"_L1).toBool())
            makers << name;
        if (c.value("publisher"_L1).toBool())
            publishers << name;
    }
    for (const QJsonValue &v : g.value("screenshots"_L1).toArray())
        shots << QJsonObject{ { u"thumb"_s, igdbImage(v, "screenshot_med") }, { u"full"_s, igdbImage(v, "1080p") } };
    const qint64 released = g.value("first_release_date"_L1).toInteger();
    return {
        { u"name"_s, g.value("name"_L1) },
        { u"description"_s, g.value("summary"_L1) },
        { u"developers"_s, joined(makers) },
        { u"publishers"_s, joined(publishers) },
        { u"released"_s, released ? QLocale(QLocale::English).toString(QDateTime::fromSecsSinceEpoch(released).toUTC().date(), u"d MMM, yyyy"_s) : QString() },
        { u"genres"_s, joined(g.value("genres"_L1).toArray(), u"name"_s) },
        { u"score"_s, qRound(g.value("total_rating"_L1).toDouble()) },
        { u"scoreFrom"_s, u"IGDB"_s },
        { u"screenshots"_s, shots },
        { u"source"_s, u"IGDB"_s },
        { u"url"_s, g.value("url"_L1) },
        // Only for finding pictures
        { u"cover"_s, igdbImage(g.value("cover"_L1), "cover_big_2x") },
        { u"hero"_s, igdbImage(g.value("artworks"_L1).toArray().isEmpty() ? g.value("screenshots"_L1).toArray().at(0) : g.value("artworks"_L1).toArray().at(0), "1080p") },
    };
}

QVariantMap Online::info(const QString &id, int) const
{
    const Entry e = m_info.value(id);
    QVariantMap out = e.json.get().toVariantMap();
    out.insert(u"state"_s, e.state);
    out.insert(u"match"_s, e.match);
    return out;
}

QString Online::steamIdOf(const QString &id) const
{
    if (id.startsWith("steam:"_L1))
        return id.mid(6);
    const QString match = m_info.value(id).match;
    return match.startsWith("steam:"_L1) ? match.mid(6) : m_info.value(id).json.get().value("steamApp"_L1).toString();
}

void Online::open(const QString &id)
{
    const Game *g = m_games->find(id);
    if (!g || !enabled())
        return;
    const Entry e = m_info.value(id);
    if (e.state == "loading"_L1)
        return;
    const bool known = e.state == "ready"_L1 || e.state == "none"_L1;
    // Info from before the sources were compared is compared once
    const bool compared = e.chosen || g->source == "steam"_L1 || e.json.isEmpty() || e.json.get().contains("compared"_L1);
    if (known && compared && (e.chosen || nowSecs() - e.fetched < refreshAfter)) {
        if (const QString app = steamIdOf(id); !app.isEmpty() || g->fromStore() || g->fromLauncher() || g->emulated() || g->minecraft())
            missingPictures(id, app, { u"cover"_s, u"hero"_s, u"logo"_s });
        askNeeds(id);
        return;
    }
    if (g->source == "steam"_L1 && g->kind == "tool"_L1 && Steam::isTool(g->sourceId, g->name))
        return;
    if (g->isLauncher())
        return;
    look(id, g->source == "steam"_L1 ? "steam:"_L1 + g->sourceId : e.chosen ? e.match : QString());
}

void Online::askNeeds(const QString &id)
{
    const QString app = steamIdOf(id);
    if (app.isEmpty() || m_needsAsked.contains(id) || m_info.value(id).json.isEmpty() || m_info.value(id).json.get().contains("needs"_L1))
        return;
    m_needsAsked.insert(id);
    fetchSteam(app, [this, id](bool reached, const QJsonObject &info, const QString &) {
        m_needsAsked.remove(id);
        const auto it = m_info.find(id);
        if (!reached || it == m_info.end() || it->json.isEmpty())
            return;
        it->json.edit().insert(u"needs"_s, info.value("needs"_L1).toObject()); // also when there are none
        m_db->saveInfo({ id, it->match, QJsonDocument(it->json.get()).toJson(QJsonDocument::Compact), it->fetched, it->chosen });
        changed();
    });
}

void Online::places(const QByteArray &where, const std::function<void(bool, const QList<Place> &)> &done)
{
    igdb(u"games"_s, "fields name,slug,external_games.uid,external_games.external_game_source,websites.url; where " + where + "; limit 500;",
         [done](int status, const QByteArray &body) { done(status == 200, parsePlaces(body)); });
}

QList<Online::Place> Online::parsePlaces(const QByteArray &json)
{
    // The order they're shown in. Games on their maker's own launcher only have its web page there.
    static const QStringList order{ u"steam"_s, u"epic"_s, u"gog"_s, u"ea"_s, u"ubisoft"_s, u"battlenet"_s, u"itch"_s };
    QList<Place> out;
    const QJsonArray games = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &v : games) {
        const QJsonObject o = v.toObject();
        Place p{ o.value("name"_L1).toString(), o.value("slug"_L1).toString(), {}, {} };
        QSet<QString> found;
        const QJsonArray ids = o.value("external_games"_L1).toArray(), pages = o.value("websites"_L1).toArray();
        for (const QJsonValue &e : ids) {
            const int from = e.toObject().value("external_game_source"_L1).toInt();
            if (from == 1)
                p.steam << e.toObject().value("uid"_L1).toString();
            if (const QString s = from == 1 ? u"steam"_s : from == 5 ? u"gog"_s : from == 26 ? u"epic"_s : from == 30 ? u"itch"_s : QString(); !s.isEmpty())
                found << s;
        }
        for (const QJsonValue &w : pages) {
            const QString host = u'.' + QUrl(w.toObject().value("url"_L1).toString()).host().toLower();
            for (const auto &[end, s] : { std::pair(".store.steampowered.com"_L1, "steam"_L1), std::pair(".gog.com"_L1, "gog"_L1), std::pair(".epicgames.com"_L1, "epic"_L1), std::pair(".itch.io"_L1, "itch"_L1),
                                          std::pair(".ea.com"_L1, "ea"_L1), std::pair(".ubisoft.com"_L1, "ubisoft"_L1), std::pair(".battle.net"_L1, "battlenet"_L1), std::pair(".blizzard.com"_L1, "battlenet"_L1) })
                if (host.endsWith(end))
                    found << s;
        }
        for (const QString &s : order)
            if (found.contains(s))
                p.stores << s;
        out << p;
    }
    return out;
}

void Online::findOnSteam(const QString &name, const std::function<void(bool, const QString &)> &done)
{
    QUrl url(address(u"store"_s, u"/api/storesearch/"_s));
    url.setQuery(QUrlQuery{ { u"term"_s, QString::fromUtf8(QUrl::toPercentEncoding(name)) }, { u"l"_s, u"english"_s }, { u"cc"_s, u"US"_s } });
    m_store.append({ url, [name = plainName(name), done](int status, const QByteArray &body) {
        QString app;
        const QJsonArray items = QJsonDocument::fromJson(body).object().value("items"_L1).toArray();
        for (const QJsonValue &v : items)
            if (const QJsonObject o = v.toObject(); app.isEmpty() && o.value("type"_L1).toString(u"app"_s) == "app"_L1 && plainName(o.value("name"_L1).toString()) == name)
                app = QString::number(o.value("id"_L1).toInteger());
        done(status == 200, app);
    } });
    nextStore();
}

void Online::look(const QString &id, const QString &match)
{
    if (match == "none"_L1)
        return;
    m_info[id].state = u"loading"_s;
    changed();
    if (match.startsWith("steam:"_L1))
        lookSteam(id, match.mid(6));
    else if (match.startsWith("igdb:"_L1))
        lookIgdb(id, "where id = " + QByteArray::number(match.mid(5).toLongLong()) + ";");
    else if (const Game *g = m_games->find(id))
        guess(id, searchName(*g));
}

// Stores the outcome. Failures aren't kept, so they're tried again next time.
void Online::settle(const QString &id, const QString &state, const QJsonObject &json, const QString &match)
{
    if (!m_games->find(id))
        return; // removed meanwhile
    // An Epic or GOG game that Steam doesn't have: its own store said something about it too
    if (const Game *g = m_games->find(id); g->fromStore() && json.isEmpty() && (state == "none"_L1 || (state == "failed"_L1 && m_info.value(id).json.isEmpty()))) {
        if (const QJsonObject own = storeInfo(*g); !own.isEmpty()) {
            if (state == "failed"_L1) { // shown for now, and looked up again next time
                m_info[id].json = own;
                m_info[id].state = u"ready"_s;
                changed();
            } else {
                settle(id, u"ready"_s, own, match);
            }
            return;
        }
    }
    Entry &e = m_info[id];
    if (state == "failed"_L1) {
        e.state = e.json.isEmpty() ? state : u"ready"_s; // old info is better than none
        changed();
        return;
    }
    e.state = state;
    e.json = json;
    if (!json.isEmpty())
        e.json.edit().insert(u"compared"_s, true);
    if (!match.isEmpty())
        e.match = match;
    e.fetched = nowSecs();
    m_db->saveInfo({ id, e.match, json.isEmpty() ? QByteArray() : QJsonDocument(e.json.get()).toJson(QJsonDocument::Compact), e.fetched, e.chosen });
    changed();
}

QString Online::storePicture(const Game &g, const QString &kind)
{
    const QString url = g.fromStore() || g.fromLauncher() ? detailsOf(g).value(kind).toString() : QString();
    return url.startsWith("https://"_L1) || !qEnvironmentVariableIsEmpty("PELIHALLI_ONLINE_API") ? url : QString();
}

QJsonObject Online::storeInfo(const Game &g)
{
    const QJsonObject d = detailsOf(g);
    if (d.value("description"_L1).toString().isEmpty() && d.value("developers"_L1).toString().isEmpty())
        return {};
    QJsonObject out{ { u"name"_s, g.name }, { u"source"_s, Stores::nameOf(g.source) } };
    for (const QString &k : { u"description"_s, u"developers"_s, u"publishers"_s, u"genres"_s, u"released"_s })
        out.insert(k, d.value(k));
    return out;
}

// How much there is to read about a game: what its page would show, longer descriptions and more
// screenshots counting for more up to a point.
int Online::richness(const QJsonObject &info)
{
    if (info.isEmpty())
        return 0;
    int points = std::min<int>(info.value("description"_L1).toString().size() / 50, 6);
    for (const char *k : { "developers", "publishers", "released" })
        points += !info.value(QLatin1String(k)).toString().isEmpty();
    points += info.value("genres"_L1).toString().isEmpty() ? 0 : 2;
    points += info.value("score"_L1).toInt() > 0 ? 2 : 0;
    return points + std::min<int>(info.value("screenshots"_L1).toArray().size(), 6);
}

void Online::fetchSteam(const QString &appId, const Found &done)
{
    QUrl url(address(u"store"_s, u"/api/appdetails"_s));
    url.setQuery(QUrlQuery{ { u"appids"_s, appId }, { u"l"_s, u"english"_s } });
    store(url, [appId, done](int status, const QByteArray &body) {
        const QJsonObject info = parseSteam(body, appId);
        done(status == 200, info, info.isEmpty() ? QString() : "steam:"_L1 + appId);
    });
}

void Online::fetchIgdb(const QByteArray &where, const Found &done)
{
    igdb(u"games"_s, "fields name,summary,first_release_date,genres.name,involved_companies.company.name,involved_companies.developer,"
                     "involved_companies.publisher,total_rating,cover.image_id,artworks.image_id,screenshots.image_id,url; " + where + " limit 1;",
         [done](int status, const QByteArray &body) {
        const QJsonObject game = firstOf(body), info = status == 200 ? parseIgdb(game) : QJsonObject();
        done(status == 200, info, info.isEmpty() ? QString() : "igdb:"_L1 + QString::number(game.value("id"_L1).toInteger()));
    });
}

void Online::lookSteam(const QString &id, const QString &appId)
{
    missingPictures(id, appId, { u"cover"_s, u"hero"_s, u"logo"_s });
    fetchSteam(appId, [this, id, appId](bool reached, const QJsonObject &info, const QString &match) {
        if (!info.isEmpty())
            settle(id, u"ready"_s, info, match);
        else if (!reached)
            settle(id, u"failed"_s);
        else if (hasIgdbKeys()) // no longer sold; IGDB remembers it. 1 is Steam there
            lookIgdb(id, "where external_games.external_game_source = 1 & external_games.uid = \"" + QByteArray::number(appId.toLongLong()) + "\";");
        else
            settle(id, u"none"_s);
    });
}

void Online::lookIgdb(const QString &id, const QByteArray &where)
{
    fetchIgdb(where, [this, id](bool reached, const QJsonObject &info, const QString &match) {
        settle(id, !reached ? u"failed"_s : info.isEmpty() ? u"none"_s : u"ready"_s, info, id.startsWith("steam:"_L1) ? QString() : match);
        igdbPictures(id, info);
    });
}

void Online::igdbPictures(const QString &id, const QJsonObject &info)
{
    const Game *g = m_games->find(id);
    for (const QString &kind : { u"cover"_s, u"hero"_s })
        if (g && g->art(kind).isEmpty() && !info.value(kind).toString().isEmpty())
            download(id, kind, info.value(kind).toString(), false);
}

// For games that aren't from Steam. Every source is asked, and the one that knows most is shown.
// A game is taken for one with the very same name; anything less sure is left to the user.
void Online::guess(const QString &id, const QString &name)
{
    struct Search { int open = 1; bool failed = false; QJsonObject best, igdb, needs; QString match, app; };
    auto s = std::make_shared<Search>();
    const Game *about = m_games->find(id);
    const Emulators::Console *console = about && about->emulated() ? Emulators::console(about->platform) : nullptr;
    if (about && about->fromStore())
        s->best = storeInfo(*about);
    auto took = [this, id, s](bool reached, const QJsonObject &info, const QString &match) {
        s->failed = s->failed || !reached;
        if (match.startsWith("steam:"_L1))
            s->app = match.mid(6), s->needs = info.value("needs"_L1).toObject();
        else if (!info.isEmpty())
            s->igdb = info;
        // Steam's texts are written for the game's own page, so a draw goes to Steam
        if (const int mine = richness(info), other = richness(s->best); mine > other || (mine && mine == other && match.startsWith("steam:"_L1))) {
            s->best = info;
            s->match = match;
        }
        if (--s->open > 0 || !m_games->find(id))
            return;
        QJsonObject best = s->best;
        if (!best.isEmpty() && !s->app.isEmpty()) {
            best.insert(u"steamApp"_s, s->app); // for pictures, whoever the text is from
            best.insert(u"needs"_s, s->needs);
        }
        m_info[id].match.clear();
        settle(id, !best.isEmpty() && !(s->failed && s->match.isEmpty()) ? u"ready"_s : s->failed ? u"failed"_s : u"none"_s, best, s->match);
        missingPictures(id, s->app, { u"cover"_s, u"hero"_s, u"logo"_s });
        if (s->app.isEmpty())
            igdbPictures(id, s->igdb);
    };
    const bool minecraft = about && about->minecraft(); // which isn't on Steam, though others with the name are
    const auto same = [name, minecraft](const QJsonObject &o) {
        const QString found = plainName(o.value("name"_L1).toString());
        return found == plainName(name) || (minecraft && found == plainName(u"Minecraft: Java Edition"_s));
    };

    // Steam would tell about the PC's version
    if (console || minecraft) {
        if (!hasIgdbKeys()) {
            took(true, {}, {});
            return;
        }
        s->open = 0;
    }
    QUrl url(address(u"store"_s, u"/api/storesearch/"_s));
    url.setQuery(QUrlQuery{ { u"term"_s, QString::fromUtf8(QUrl::toPercentEncoding(name)) }, { u"l"_s, u"english"_s }, { u"cc"_s, u"US"_s } });
    if (!console && !minecraft) store(url, [this, same, took](int status, const QByteArray &body) {
        for (const QJsonValue &v : QJsonDocument::fromJson(body).object().value("items"_L1).toArray()) {
            const QJsonObject o = v.toObject();
            if (o.value("type"_L1).toString(u"app"_s) == "app"_L1 && same(o)) {
                fetchSteam(QString::number(o.value("id"_L1).toInteger()), took);
                return;
            }
        }
        took(status == 200, {}, {});
    });

    if (!hasIgdbKeys())
        return;
    ++s->open;
    QByteArray quoted = QString(name).remove(u'"').remove(u'\\').remove(u'™').remove(u'®').simplified().toUtf8();
    // The search ranks by its own idea of likeness and can miss the very name, so that's asked for next
    auto find = [this, same, took](const QByteArray &query, const std::function<void(bool)> &nothing) {
        igdb(u"games"_s, query, [this, same, took, nothing](int status, const QByteArray &answer) {
            for (const QJsonValue &v : QJsonDocument::fromJson(answer).array()) {
                if (same(v.toObject())) {
                    fetchIgdb("where id = " + QByteArray::number(v.toObject().value("id"_L1).toInteger()) + ";", took);
                    return;
                }
            }
            nothing(status == 200);
        });
    };
    const QByteArray on = console ? " & platforms = (" + console->igdb + ")" : QByteArray();
    find("search \"" + quoted + "\"; fields name; where version_parent = null" + on + "; limit 20;", [find, quoted, took, on](bool reached) {
        if (!reached) {
            took(false, {}, {});
            return;
        }
        find("fields name; where name ~ \"" + quoted + "\"" + on + "; limit 10;", [took](bool again) { took(again, {}, {}); });
    });
}

QStringList Online::tags(const QString &id) const
{
    if (const QStringList known = m_tags.value(id); !known.isEmpty())
        return known;
    QString genres = m_info.value(id).json.get().value("genres"_L1).toString();
    if (const Game *g = m_games->find(id); genres.isEmpty() && g && g->fromStore())
        genres = storeInfo(*g).value("genres"_L1).toString();
    return genres.split(u", "_s, Qt::SkipEmptyParts);
}

void Online::saveTags(const QHash<QString, QStringList> &tags)
{
    m_tags.insert(tags);
    m_db->saveTags(tags);
    emit tagsChanged();
}

// Steam's tags for every game that's sold there, a batch at a time. Games of other stores are
// first looked for by name, one after the other behind anything more urgent.
void Online::fetchTags()
{
    const auto wanted = [this](const Game &g) {
        return g.kind == "game"_L1 && !g.absent && !m_tags.contains(g.id) && !m_tagsAsked.contains(g.id) && ((g.source != "own"_L1 && !g.emulated() && !g.minecraft()) || !steamIdOf(g.id).isEmpty());
    };
    if (std::none_of(m_games->games().begin(), m_games->games().end(), wanted))
        return;
    if (m_tagNames.isEmpty()) {
        if (m_tagsBusy)
            return;
        m_tagsBusy = true;
        get(QUrl(address(u"store"_s, u"/tagdata/populartags/english"_s)), [this](int, const QByteArray &body) {
            m_tagsBusy = false;
            for (const QJsonValue &v : QJsonDocument::fromJson(body).array())
                m_tagNames.insert(v.toObject().value("tagid"_L1).toInteger(), v.toObject().value("name"_L1).toString());
            if (!m_tagNames.isEmpty()) // otherwise the next start tries again
                fetchTags();
        });
        return;
    }
    QHash<QString, QStringList> apps; // app → the games it stands for
    for (const Game &g : m_games->games()) {
        if (!wanted(g))
            continue;
        m_tagsAsked.insert(g.id);
        if (const QString app = steamIdOf(g.id); !app.isEmpty()) {
            apps[app] << g.id;
        } else {
            QUrl url(address(u"store"_s, u"/api/storesearch/"_s));
            url.setQuery(QUrlQuery{ { u"term"_s, QString::fromUtf8(QUrl::toPercentEncoding(g.name)) }, { u"l"_s, u"english"_s }, { u"cc"_s, u"US"_s } });
            m_store.append({ url, [this, id = g.id, name = plainName(g.name)](int status, const QByteArray &body) {
                if (status != 200)
                    return;
                for (const QJsonValue &v : QJsonDocument::fromJson(body).object().value("items"_L1).toArray()) {
                    const QJsonObject o = v.toObject();
                    if (o.value("type"_L1).toString(u"app"_s) == "app"_L1 && plainName(o.value("name"_L1).toString()) == name) {
                        m_tagApps[QString::number(o.value("id"_L1).toInteger())] << id;
                        if (!m_tagTimer.isActive()) // several of them in one go
                            m_tagTimer.start();
                        return;
                    }
                }
                saveTags({ { id, {} } });
            } });
        }
    }
    nextStore();
    askTags(apps);
}

void Online::askTags(const QHash<QString, QStringList> &apps)
{
    const QStringList all = apps.keys();
    for (qsizetype i = 0; i < all.size(); i += 50) {
        get(browse(all.mid(i, 50), false), [this, apps, some = all.mid(i, 50)](int, const QByteArray &body) {
            QHash<QString, QStringList> found;
            for (const QJsonValue &v : QJsonDocument::fromJson(body).object().value("response"_L1).toObject().value("store_items"_L1).toArray()) {
                const QJsonObject o = v.toObject();
                QStringList names;
                for (const QJsonValue &t : o.value("tags"_L1).toArray())
                    if (const QString name = m_tagNames.value(t.toObject().value("tagid"_L1).toInteger()); !name.isEmpty() && names.size() < tagCount)
                        names << name;
                if (names.isEmpty())
                    for (const QJsonValue &t : o.value("tagids"_L1).toArray())
                        if (const QString name = m_tagNames.value(t.toInteger()); !name.isEmpty() && names.size() < tagCount)
                            names << name;
                for (const QString &id : apps.value(QString::number(o.value("appid"_L1).toInteger())))
                    found.insert(id, names);
            }
            if (found.isEmpty())
                return;
            for (const QString &app : some) // ones it no longer knows, so they aren't asked about again
                for (const QString &id : apps.value(app))
                    if (!found.contains(id))
                        found.insert(id, {});
            saveTags(found);
        });
    }
}

void Online::fillIn()
{
    if (!enabled())
        return;
    emit filling();
    fetchTags();
    QStringList apps, unknown;
    for (const Game &g : m_games->games()) {
        if (g.source == "steam"_L1) {
            // Steam's own list on the disk doesn't know them all
            if (g.kind == "game"_L1 && !g.kindOwn && !m_asked.contains(g.id) && !detailsOf(g).contains("type"_L1)) {
                m_asked.insert(g.id);
                unknown << g.sourceId;
            }
            if (g.kind != "tool"_L1 && g.art(u"cover"_s).isEmpty() && !m_tried.contains(g.id)) {
                m_tried.insert(g.id);
                apps << g.sourceId;
            }
        } else if (g.isLauncher()) {
            continue;
        } else if (g.emulated()) { // hundreds as well
            if (!g.absent && g.art(u"cover"_s).isEmpty() && !m_tried.contains(g.id)) {
                m_tried.insert(g.id);
                consoleCover(g.id);
            }
        } else if (g.fromStore() || (g.fromLauncher() && !g.installed)) { // there may be hundreds, so only covers until one is opened
            if (!g.absent && g.art(u"cover"_s).isEmpty() && !m_tried.contains(g.id)) {
                m_tried.insert(g.id);
                missingPictures(g.id, steamIdOf(g.id), { u"cover"_s });
            }
        } else if (m_info.value(g.id).state.isEmpty()) {
            open(g.id);
        }
    }
    for (qsizetype i = 0; i < unknown.size(); i += 50) {
        get(browse(unknown.mid(i, 50), false), [this](int, const QByteArray &body) {
            QHash<QString, QString> types;
            for (const QJsonValue &v : QJsonDocument::fromJson(body).object().value("response"_L1).toObject().value("store_items"_L1).toArray()) {
                const QJsonObject o = v.toObject();
                const int type = o.value("type"_L1).toInt(); // left out when it's 0
                if (o.value("appid"_L1).toInteger() > 0 && o.value("success"_L1).toInt(1) == 1)
                    types.insert("steam:"_L1 + QString::number(o.value("appid"_L1).toInteger()), type == 0 ? u"game"_s : type == 11 ? u"music"_s : u"other"_s);
            }
            if (!types.isEmpty())
                emit typesReady(types);
        });
    }
    for (qsizetype i = 0; i < apps.size(); i += 50) {
        const QStringList some = apps.mid(i, 50);
        assets(some, [this, some](const auto &found) {
            for (const QString &app : some) {
                const QString id = "steam:"_L1 + app, url = found.value(app).value(u"cover"_s);
                if (!url.isEmpty())
                    download(id, u"cover"_s, url, false);
                else if (hasGridKey())
                    firstFromGrid(id, u"cover"_s);
            }
        });
    }
}

void Online::forget(const QString &id)
{
    m_info.remove(id);
    m_tags.remove(id);
    m_db->removeInfo(id);
    QDir(folderOf(id)).removeRecursively();
}

// ---- Matching by hand

void Online::searchMatches(const QString &text)
{
    const int search = ++m_matchSearch;
    if (text.trimmed().isEmpty()) {
        m_matches = {};
        emit matchesChanged();
        return;
    }
    m_matches = { { u"state"_s, u"loading"_s }, { u"list"_s, QVariantList() } };
    emit matchesChanged();

    auto waiting = std::make_shared<int>(hasIgdbKeys() ? 2 : 1);
    auto reached = std::make_shared<bool>(false);
    auto add = [this, search, waiting, reached](bool ok, const QVariantList &found) {
        if (search != m_matchSearch)
            return;
        *reached = *reached || ok;
        --*waiting;
        m_matches[u"list"_s] = m_matches[u"list"_s].toList() + found;
        if (*waiting == 0)
            m_matches[u"state"_s] = *reached ? u"ready"_s : u"failed"_s;
        emit matchesChanged();
    };
    QUrl url(address(u"store"_s, u"/api/storesearch/"_s));
    url.setQuery(QUrlQuery{ { u"term"_s, QString::fromUtf8(QUrl::toPercentEncoding(text)) }, { u"l"_s, u"english"_s }, { u"cc"_s, u"US"_s } });
    store(url, [add](int status, const QByteArray &body) {
        QVariantList found;
        for (const QJsonValue &v : QJsonDocument::fromJson(body).object().value("items"_L1).toArray()) {
            const QJsonObject o = v.toObject();
            found << QVariantMap{ { u"name"_s, o.value("name"_L1).toString() }, { u"source"_s, u"Steam"_s }, { u"about"_s, u"Steam"_s },
                                  { u"ref"_s, "steam:"_L1 + QString::number(o.value("id"_L1).toInteger()) }, { u"thumb"_s, o.value("tiny_image"_L1).toString() } };
        }
        add(status == 200, found);
    });
    if (!hasIgdbKeys())
        return;
    QString quoted = text;
    igdb(u"games"_s, "search \"" + quoted.remove(u'"').remove(u'\\').toUtf8() + "\"; fields name,first_release_date,cover.image_id; where version_parent = null; limit 15;",
         [add](int status, const QByteArray &body) {
        QVariantList found;
        for (const QJsonValue &v : QJsonDocument::fromJson(body).array()) {
            const QJsonObject o = v.toObject();
            const qint64 t = o.value("first_release_date"_L1).toInteger();
            found << QVariantMap{ { u"name"_s, o.value("name"_L1).toString() }, { u"source"_s, u"IGDB"_s },
                                  { u"about"_s, t ? u"IGDB  ·  %1"_s.arg(QDateTime::fromSecsSinceEpoch(t).toUTC().date().year()) : u"IGDB"_s },
                                  { u"ref"_s, "igdb:"_L1 + QString::number(o.value("id"_L1).toInteger()) }, { u"thumb"_s, igdbImage(o.value("cover"_L1), "thumb") } };
        }
        add(status == 200, found);
    });
}

void Online::setMatch(const QString &id, const QString &ref)
{
    if (!m_games->find(id))
        return;
    // Pictures of the game it was taken for go; ones chosen by hand stay
    for (const QString &kind : { u"cover"_s, u"hero"_s, u"logo"_s })
        emit pictureReady(id, kind, {}, false);
    m_info[id] = { {}, ref, {}, 0, true };
    if (ref == "none"_L1)
        settle(id, u"none"_s, {}, ref);
    else
        look(id, ref);
}

// ---- Pictures

QUrl Online::browse(const QStringList &appIds, bool assets)
{
    QJsonArray ids;
    for (const QString &a : appIds)
        ids << QJsonObject{ { u"appid"_s, a.toLongLong() } };
    const QJsonObject input{ { u"ids"_s, ids }, { u"context"_s, QJsonObject{ { u"language"_s, u"english"_s }, { u"country_code"_s, u"US"_s } } },
                             { u"data_request"_s, QJsonObject{ { u"include_assets"_s, assets }, { u"include_tag_count"_s, assets ? 0 : tagCount } } } };
    QUrl url(address(u"steam"_s, u"/IStoreBrowseService/GetItems/v1/"_s));
    url.setQuery("input_json="_L1 + QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(input).toJson(QJsonDocument::Compact)))));
    return url;
}

void Online::apps(const QStringList &appIds, const std::function<void(bool, const QHash<QString, App> &)> &done)
{
    get(browse(appIds, true), [done](int status, const QByteArray &body) {
        QHash<QString, App> out;
        const QJsonArray items = QJsonDocument::fromJson(body).object().value("response"_L1).toObject().value("store_items"_L1).toArray();
        for (const QJsonValue &v : items) {
            const QJsonObject o = v.toObject(), a = o.value("assets"_L1).toObject();
            const QString format = a.value("asset_url_format"_L1).toString(), file = a.value("header"_L1).toString();
            App app{ o.value("name"_L1).toString(), {} };
            if (format.startsWith("steam/apps/"_L1) && !file.isEmpty() && !format.contains(".."_L1) && !file.contains(".."_L1))
                app.header = Online::address(u"cdn"_s, QString(format).replace("${FILENAME}"_L1, file));
            out.insert(QString::number(o.value("appid"_L1).toInteger()), app);
        }
        done(status == 200, out);
    });
}

void Online::assets(const QStringList &appIds, const std::function<void(const QHash<QString, QHash<QString, QString>> &)> &done)
{
    get(browse(appIds, true), [done](int, const QByteArray &body) {
        QHash<QString, QHash<QString, QString>> out;
        for (const QJsonValue &v : QJsonDocument::fromJson(body).object().value("response"_L1).toObject().value("store_items"_L1).toArray()) {
            const QString id = QString::number(v.toObject().value("appid"_L1).toInteger());
            const QJsonObject a = v.toObject().value("assets"_L1).toObject();
            // "steam/apps/620/${FILENAME}?t=1", where a file name may have a folder in front
            const QString format = a.value("asset_url_format"_L1).toString();
            if (!format.startsWith("steam/apps/"_L1) || format.contains(".."_L1))
                continue;
            auto pick = [&](const char *kind, std::initializer_list<const char *> names) {
                for (const char *n : names) {
                    const QString file = a.value(QLatin1String(n)).toString();
                    if (file.isEmpty() || file.contains(".."_L1))
                        continue;
                    out[id][QLatin1String(kind)] = Online::address(u"cdn"_s, QString(format).replace("${FILENAME}"_L1, file));
                    return;
                }
            };
            pick("cover", { "library_capsule_2x", "library_capsule" });
            pick("hero", { "library_hero_2x", "library_hero" });
            pick("logo", { "library_logo_2x", "library_logo", "logo" });
        }
        done(out);
    });
}

void Online::missingPictures(const QString &id, const QString &appId, const QStringList &kinds)
{
    const Game *g = m_games->find(id);
    QStringList need;
    for (const QString &k : kinds)
        if (g && g->art(k).isEmpty())
            need << k;
    if (g && g->emulated() && need.removeOne(u"cover"_s))
        consoleCover(id);
    if (need.isEmpty())
        return;
    // The store's own cover fits best. For the rest Steam goes first, as its backgrounds have
    // no title on them. itch.io's are wide, so they get a frame, and Steam's is better there too.
    const bool wide = g->source == "itch"_L1;
    if (const QString own = storePicture(*g, u"cover"_s); need.contains(u"cover"_s) && !own.isEmpty() && (!wide || appId.isEmpty())) {
        download(id, u"cover"_s, own, false, wide);
        need.removeOne(u"cover"_s);
    }
    if (appId.isEmpty()) {
        for (const QString &kind : std::as_const(need)) {
            if (const QString own = storePicture(*g, kind); !own.isEmpty())
                download(id, kind, own, false);
            else if (hasGridKey())
                firstFromGrid(id, kind);
        }
        return;
    }
    if (need.isEmpty())
        return;
    assets({ appId }, [this, id, appId, need, wide](const auto &found) {
        for (const QString &kind : need) {
            QString url = found.value(appId).value(kind);
            const bool frame = wide && url.isEmpty() && kind == "cover"_L1;
            if (const Game *game = m_games->find(id); url.isEmpty() && game)
                url = storePicture(*game, kind);
            // The store doesn't list logos; older games have theirs at a fixed address
            if (url.isEmpty() && kind == "logo"_L1 && !hasGridKey())
                url = address(u"cdn"_s, "steam/apps/"_L1 + appId + "/logo.png"_L1);
            if (!url.isEmpty())
                download(id, kind, url, false, frame);
            else if (hasGridKey())
                firstFromGrid(id, kind);
        }
    });
}

void Online::gridPictures(const QString &id, const QString &kind, int page, const std::function<void(int, const QJsonObject &)> &done)
{
    const Game *g = m_games->find(id);
    if (!g || !hasGridKey()) {
        done(401, {});
        return;
    }
    QStringList mimes{ u"image/png"_s };
    if (kind != "logo"_L1)
        mimes << u"image/jpeg"_s;
    if (QImageReader::supportedImageFormats().contains("webp"))
        mimes << u"image/webp"_s;
    QUrlQuery q{ { u"types"_s, u"static"_s }, { u"nsfw"_s, u"false"_s }, { u"mimes"_s, mimes.join(u',') }, { u"page"_s, QString::number(page) } };
    if (kind == "cover"_L1)
        q.addQueryItem(u"dimensions"_s, u"600x900,342x482,660x930"_s);
    const QString list = kind == "cover"_L1 ? u"/grids/"_s : kind == "hero"_L1 ? u"/heroes/"_s : u"/logos/"_s;
    auto ask = [this, list, q, done](const QString &which, const std::function<void()> &otherwise) {
        QUrl url(address(u"grid"_s, list + which));
        url.setQuery(q);
        get(url, [done, otherwise](int status, const QByteArray &body) {
            const QJsonObject o = QJsonDocument::fromJson(body).object();
            if (status == 404 && otherwise)
                otherwise();
            else
                done(status, o);
        }, m_gridKey.toUtf8());
    };
    auto byName = [this, name = searchName(*g), ask, done] {
        get(QUrl(address(u"grid"_s, "/search/autocomplete/"_L1 + QString::fromLatin1(QUrl::toPercentEncoding(name)))), [name, ask, done](int status, const QByteArray &body) {
            const QJsonArray games = QJsonDocument::fromJson(body).object().value("data"_L1).toArray();
            qint64 pick = games.at(0).toObject().value("id"_L1).toInteger();
            for (const QJsonValue &v : games) {
                if (plainName(v.toObject().value("name"_L1).toString()) == plainName(name)) {
                    pick = v.toObject().value("id"_L1).toInteger();
                    break;
                }
            }
            if (pick)
                ask("game/"_L1 + QString::number(pick), nullptr);
            else
                done(status, {});
        }, m_gridKey.toUtf8());
    };
    if (!g->gridId.isEmpty()) // chosen by hand
        ask("game/"_L1 + g->gridId, nullptr);
    else if (const QString app = steamIdOf(id); !app.isEmpty())
        ask("steam/"_L1 + app, byName);
    else
        byName();
}

// ---- Console games

QString Online::searchName(const Game &g)
{
    static const QRegularExpression version(u"\\s*\\([^)]*\\)$"_s); // "Tetris (Europe)"
    return g.minecraft() ? u"Minecraft"_s : g.emulated() ? QString(g.name).remove(version) : g.name; // instances have names of their own
}

void Online::consoleCover(const QString &id)
{
    if (!hasGridKey()) {
        boxCover(id);
        return;
    }
    gridPictures(id, u"cover"_s, 0, [this, id](int, const QJsonObject &o) {
        const QString url = o.value("data"_L1).toArray().at(0).toObject().value("url"_L1).toString();
        if (url.isEmpty())
            boxCover(id);
        else if (const Game *g = m_games->find(id); g && g->art(u"cover"_s).isEmpty())
            download(id, u"cover"_s, url, false);
    });
}

Online::Boxes Online::boxes(const QStringList &names)
{
    Boxes out;
    for (const QString &n : names)
        out[plainName(Emulators::cleanName(n + u'.'))] << n;
    return out;
}

// RetroArch's covers go by the names the usual lists of games give the files
QString Online::boxName(const Boxes &boxes, const QString &file)
{
    const QStringList names = boxes.value(plainName(Emulators::cleanName(file)));
    static const QRegularExpression forbidden(u"[&*/:`<>?\\\\|\"]"_s);
    const QString whole = QFileInfo(file).completeBaseName().replace(forbidden, u"_"_s);
    if (names.contains(whole))
        return whole;
    QString best;
    int most = -1;
    for (const QString &n : names) {
        int points = n.contains("(USA"_L1) || n.contains("(World"_L1) ? 3 : n.contains("Europe"_L1) ? 2 : 1;
        if (n.contains("(Beta"_L1) || n.contains("(Demo"_L1) || n.contains("(Proto"_L1) || n.contains("[b"_L1) || n.contains("(Sample"_L1))
            points = 0;
        if (points > most) {
            most = points;
            best = n;
        }
    }
    return best;
}

// `console` is one of them for the files here, `called` its name there
void Online::boxNames(const QString &console, const QString &called, const std::function<void(const Boxes &)> &done)
{
    if (m_boxes.contains(console)) {
        done(m_boxes.value(console));
        return;
    }
    const QString file = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/pelihalli/covers/"_L1 + console + ".txt"_L1;
    const auto read = [file] {
        QFile f(file);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).split(u'\n', Qt::SkipEmptyParts) : QStringList();
    };
    if (const QFileInfo info(file); info.exists() && info.lastModified().daysTo(QDateTime::currentDateTime()) < 30) {
        m_boxes.insert(console, boxes(read()));
        done(m_boxes.value(console));
        return;
    }
    m_boxesAsked[console] << done;
    if (m_boxesAsked.value(console).size() > 1)
        return;
    get(QUrl(address(u"boxes"_s, u'/' + QString::fromLatin1(QUrl::toPercentEncoding(called)) + "/Named_Boxarts/"_L1)), [this, console, file, read](int status, const QByteArray &body) {
        QStringList names;
        static const QRegularExpression link(u"href=\"([^\"/?]+)\\.png\""_s);
        for (auto it = link.globalMatch(QString::fromUtf8(body)); it.hasNext();)
            names << QUrl::fromPercentEncoding(it.next().captured(1).replace("&amp;"_L1, "&"_L1).toUtf8());
        if (status == 200 && !names.isEmpty()) {
            QDir().mkpath(QFileInfo(file).path());
            QSaveFile f(file);
            if (f.open(QIODevice::WriteOnly)) {
                f.write(names.join(u'\n').toUtf8());
                f.commit();
            }
        } else {
            names = read(); // an old list is better than none
        }
        if (!names.isEmpty())
            m_boxes.insert(console, boxes(names));
        for (const auto &waiting : m_boxesAsked.take(console))
            waiting(m_boxes.value(console));
    });
}

void Online::boxCover(const QString &id, int list)
{
    const Game *g = m_games->find(id);
    const Emulators::Console *c = g ? Emulators::console(g->platform) : nullptr;
    if (!c || !g->art(u"cover"_s).isEmpty())
        return;
    // Arcade games are on more than one list
    const QStringList lists = c->covers.split(u'|', Qt::SkipEmptyParts);
    const auto otherwise = [this, id] {
        if (const Entry e = m_info.value(id); !e.json.isEmpty())
            igdbPictures(id, e.json.get());
    };
    if (list >= lists.size()) {
        otherwise();
        return;
    }
    boxNames(list ? c->id + u'-' + QString::number(list) : c->id, lists.at(list), [this, id, list, called = lists.at(list)](const Boxes &names) {
        const Game *g = m_games->find(id);
        if (!g || !g->art(u"cover"_s).isEmpty())
            return;
        // A PlayStation 3 game's file is called the same in all of them
        QString name = boxName(names, g->platform == "ps3"_L1 ? g->name + u'.' : Emulators::titled(g->platform, g->path));
        if (name.isEmpty())
            name = boxName(names, g->name + u'.');
        if (!name.isEmpty())
            download(id, u"cover"_s, address(u"boxes"_s, u'/' + QString::fromLatin1(QUrl::toPercentEncoding(called)) + "/Named_Boxarts/"_L1
                                                             + QString::fromLatin1(QUrl::toPercentEncoding(name)) + ".png"_L1), false, true);
        else
            boxCover(id, list + 1);
    });
}

QImage Online::portrait(const QImage &box)
{
    const QSize size(600, 900);
    const double shape = double(box.width()) / std::max(1, box.height());
    if (shape > 0.6 && shape < 0.76) // close enough to be cropped a little
        return box;
    // Itself behind it, blurred and darker, as boxes were wide, square and everything between
    QImage out = box.convertToFormat(QImage::Format_RGB32)
                     .scaled(size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation)
                     .copy(QRect(QPoint(int(std::max(0.0, size.height() * shape - size.width()) / 2), 0), size))
                     .scaled(6, 9, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                     .scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QPainter p(&out);
    p.fillRect(out.rect(), QColor(26, 27, 38, 130));
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QImage front = box.scaled(size - QSize(48, 48), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    p.drawImage((size.width() - front.width()) / 2, (size.height() - front.height()) / 2, front);
    return out;
}

void Online::firstFromGrid(const QString &id, const QString &kind)
{
    gridPictures(id, kind, 0, [this, id, kind](int, const QJsonObject &o) {
        const QString url = o.value("data"_L1).toArray().at(0).toObject().value("url"_L1).toString();
        const Game *g = m_games->find(id);
        if (!url.isEmpty() && g && g->art(kind).isEmpty())
            download(id, kind, url, false);
    });
}

void Online::searchPictures(const QString &id, const QString &kind, bool more)
{
    const int search = ++m_pictureSearch;
    m_picturePage = more ? m_picturePage + 1 : 0;
    if (!more)
        m_pictures = { { u"kind"_s, kind }, { u"list"_s, QVariantList() } };
    m_pictures[u"state"_s] = u"loading"_s;
    m_pictures[u"more"_s] = false;
    emit picturesChanged();
    if (!enabled()) {
        m_pictures[u"state"_s] = u"ready"_s;
        emit picturesChanged();
        return;
    }
    auto waiting = std::make_shared<int>(0);
    auto add = [this, search, waiting](const QVariantList &found, bool front) {
        if (search != m_pictureSearch)
            return;
        const QVariantList list = m_pictures[u"list"_s].toList();
        m_pictures[u"list"_s] = front ? found + list : list + found;
        if (--*waiting == 0 && m_pictures[u"state"_s] != u"failed"_s)
            m_pictures[u"state"_s] = u"ready"_s;
        emit picturesChanged();
    };
    const Game *g = m_games->find(id);
    // With another game chosen on SteamGridDB, the stores' pictures of this one are only in the way
    const bool official = g && g->gridId.isEmpty() && !more;
    const QString app = official ? steamIdOf(id) : QString();
    if (const QString own = official ? storePicture(*g, kind) : QString(); !own.isEmpty())
        m_pictures[u"list"_s] = QVariantList{ QVariantMap{ { u"url"_s, own }, { u"thumb"_s, own }, { u"about"_s, g->fromLauncher() ? Launchers::nameOf(g->source) : Stores::nameOf(g->source) } } };
    if (!app.isEmpty())
        ++*waiting;
    if (hasGridKey())
        ++*waiting;
    if (*waiting == 0) {
        *waiting = 1;
        add({}, false);
        return;
    }
    if (!app.isEmpty()) {
        assets({ app }, [add, app, kind](const auto &found) {
            const QString url = found.value(app).value(kind);
            add(url.isEmpty() ? QVariantList() : QVariantList{ QVariantMap{ { u"url"_s, url }, { u"thumb"_s, url }, { u"about"_s, u"Steam"_s } } }, true);
        });
    }
    if (!hasGridKey())
        return;
    gridPictures(id, kind, m_picturePage, [this, search, add](int status, const QJsonObject &o) {
        if (search != m_pictureSearch)
            return;
        QVariantList found;
        const QJsonArray data = o.value("data"_L1).toArray();
        for (const QJsonValue &v : data) {
            const QJsonObject p = v.toObject();
            found << QVariantMap{ { u"url"_s, p.value("url"_L1).toString() }, { u"thumb"_s, p.value("thumb"_L1).toString() },
                                  { u"about"_s, p.value("author"_L1).toObject().value("name"_L1).toString() } };
        }
        const int limit = o.value("limit"_L1).toInt(50);
        m_pictures[u"more"_s] = o.value("total"_L1).toInt() > (m_picturePage + 1) * limit;
        if (status == 401 || status == 403)
            emit failed(tr("SteamGridDB didn't accept the key. Check it in Settings."));
        else if (status != 200 && status != 404)
            m_pictures[u"state"_s] = u"failed"_s;
        add(found, false);
    });
}

void Online::searchGridGames(const QString &text)
{
    const int search = ++m_gridSearch;
    const bool ask = hasGridKey() && enabled() && !text.trimmed().isEmpty();
    m_gridGames = { { u"state"_s, ask ? u"loading"_s : u"ready"_s }, { u"list"_s, QVariantList() } };
    emit gridGamesChanged();
    if (!ask)
        return;
    get(QUrl(address(u"grid"_s, "/search/autocomplete/"_L1 + QString::fromLatin1(QUrl::toPercentEncoding(text.trimmed())))), [this, search](int status, const QByteArray &body) {
        if (search != m_gridSearch)
            return;
        QVariantList found;
        for (const QJsonValue &v : QJsonDocument::fromJson(body).object().value("data"_L1).toArray()) {
            const QJsonObject o = v.toObject();
            const qint64 released = o.value("release_date"_L1).toInteger();
            QStringList about;
            if (released)
                about << QString::number(QDateTime::fromSecsSinceEpoch(released).toUTC().date().year());
            if (o.value("types"_L1).toArray().contains(u"steam"_s))
                about << tr("on Steam");
            found << QVariantMap{ { u"id"_s, QString::number(o.value("id"_L1).toInteger()) }, { u"name"_s, o.value("name"_L1).toString() }, { u"about"_s, about.join(u"  ·  "_s) } };
        }
        if (status == 401 || status == 403)
            emit failed(tr("SteamGridDB didn't accept the key. Check it in Settings."));
        m_gridGames = { { u"state"_s, status == 200 || status == 404 ? u"ready"_s : u"failed"_s }, { u"list"_s, found } };
        emit gridGamesChanged();
    }, m_gridKey.toUtf8());
}

void Online::setGridGame(const QString &id, const QString &gridId, const QString &name)
{
    bool number = false;
    if (!gridId.isEmpty() && (gridId.toLongLong(&number) <= 0 || !number))
        return;
    emit gridGameChosen(id, gridId, gridId.isEmpty() ? QString() : name);
}

QString Online::folderOf(const QString &id)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/pelihalli/art/"_L1 + QString(id).replace(u':', u'-');
}

void Online::usePicture(const QString &id, const QString &kind, const QString &url) { download(id, kind, url, true); }

void Online::useFile(const QString &id, const QString &kind, const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > biggestPicture || !keep(id, kind, f.readAll(), path, true))
        emit failed(tr("%1 can't be used as a picture.").arg(QFileInfo(path).fileName()));
}

void Online::resetPicture(const QString &id, const QString &kind)
{
    emit pictureReady(id, kind, {}, true);
    const Game *g = m_games->find(id);
    if (const QString app = steamIdOf(id); g && enabled() && (!app.isEmpty() || g->fromStore() || g->fromLauncher()))
        missingPictures(id, app, { kind });
}

void Online::download(const QString &id, const QString &kind, const QString &url, bool chosen, bool box)
{
    for (const Download &d : std::as_const(m_downloads))
        if (d.id == id && d.kind == kind && d.chosen == chosen)
            return;
    const Download d{ id, kind, url, chosen, box };
    chosen ? m_downloads.prepend(d) : m_downloads.append(d);
    nextDownload();
}

void Online::nextDownload()
{
    while (m_downloading < 4 && !m_downloads.isEmpty()) {
        const Download d = m_downloads.takeFirst();
        ++m_downloading;
        get(QUrl(d.url), [this, d](int status, const QByteArray &body) {
            --m_downloading;
            QByteArray picture = body;
            if (d.box && status == 200 && body.size() <= biggestPicture) {
                if (const QImage image = QImage::fromData(body); !image.isNull()) {
                    picture.clear();
                    QBuffer out(&picture);
                    out.open(QIODevice::WriteOnly);
                    portrait(image).save(&out, "PNG");
                }
            }
            const bool ok = status == 200 && body.size() <= biggestPicture && keep(d.id, d.kind, picture, d.url, d.chosen);
            if (!ok && d.chosen)
                emit failed(tr("The picture couldn't be downloaded."));
            nextDownload();
        });
    }
}

bool Online::keep(const QString &id, const QString &kind, const QByteArray &data, const QString &from, bool chosen)
{
    if (!m_games->find(id))
        return true; // removed meanwhile
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    if (!reader.canRead() || reader.size().width() < 16)
        return false;
    // A new name for every picture: Qt remembers pictures by their name
    const QString folder = folderOf(id), start = kind + (chosen ? "-chosen-"_L1 : "-found-"_L1);
    const QString name = start + QString::fromLatin1(QCryptographicHash::hash(from.toUtf8() + data.left(4096), QCryptographicHash::Sha1).toHex().left(12))
                       + u'.' + QString::fromLatin1(reader.format());
    QDir().mkpath(folder);
    QSaveFile f(folder + u'/' + name);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit())
        return false;
    for (const QString &old : QDir(folder).entryList({ start + u'*' }, QDir::Files))
        if (old != name)
            QFile::remove(folder + u'/' + old);
    emit pictureReady(id, kind, folder + u'/' + name, chosen);
    return true;
}

// ---- Keys

void Online::setGridKey(const QString &key)
{
    const QString k = key.trimmed();
    if (k.isEmpty()) {
        Secrets::write(u"steamgriddb-key"_s, {});
        m_gridKey.clear();
        emit keysChanged();
        return;
    }
    get(QUrl(address(u"grid"_s, u"/search/autocomplete/portal"_s)), [this, k](int status, const QByteArray &) {
        if (status != 200) {
            emit failed(status == 401 || status == 403 ? tr("SteamGridDB didn't accept that key.") : tr("SteamGridDB couldn't be reached, so the key wasn't saved."));
            return;
        }
        if (!Secrets::write(u"steamgriddb-key"_s, k)) {
            emit failed(tr("The key couldn't be saved."));
            return;
        }
        m_gridKey = k;
        emit keysChanged();
        emit message(tr("SteamGridDB is connected"));
        m_tried.clear();
        fillIn();
    }, k.toUtf8());
}

void Online::setIgdbKeys(const QString &clientId, const QString &secret)
{
    const QString oldId = m_igdbId, oldSecret = m_igdbSecret;
    m_token.clear();
    m_igdbId = clientId.trimmed();
    m_igdbSecret = secret.trimmed();
    if (m_igdbId.isEmpty() || m_igdbSecret.isEmpty()) {
        m_igdbId.clear();
        m_igdbSecret.clear();
        Secrets::write(u"igdb-keys"_s, {});
        emit keysChanged();
        return;
    }
    igdbToken([this, oldId, oldSecret](bool ok) {
        if (!ok || !Secrets::write(u"igdb-keys"_s, m_igdbId + u'\n' + m_igdbSecret)) {
            m_igdbId = oldId;
            m_igdbSecret = oldSecret;
            emit failed(ok ? tr("The keys couldn't be saved.") : tr("Twitch didn't accept those keys, or couldn't be reached."));
            return;
        }
        // Games nothing was found for get another chance
        for (auto it = m_info.begin(); it != m_info.end(); ++it)
            if (it->state == "none"_L1 && !it->chosen)
                *it = {};
            else if (!it->chosen && !it.key().startsWith("steam:"_L1)) // and the others are compared again
                it->json.edit().remove("compared"_L1);
        emit keysChanged();
        changed();
        emit message(tr("IGDB is connected"));
        fillIn();
    });
}
