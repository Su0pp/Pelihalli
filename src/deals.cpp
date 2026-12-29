#include "deals.h"
#include "library.h"
#include "online.h"
#include "secrets.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QMimeData>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimeZone>
#include <QUrlQuery>

#include <algorithm>

using namespace Qt::StringLiterals;

int Deals::minute = 60000;

namespace {

constexpr qint64 hour = 3600;
constexpr qint64 placeAge = 60 * 24 * hour;
constexpr qint64 freeAge = 3 * hour, dealsAge = 12 * hour;   // when they're asked for again
constexpr qint64 freeAgeNow = 60, dealsAgeNow = hour / 2;    // the same for the button
constexpr int perMinute = 100, perHour = 1000, perRequest = 100;
constexpr int mostWishes = 3000;
const QString keyName = u"gg-deals-key"_s;

qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }
QString file() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/pelihalli/deals.json"_L1; }

// Links are opened in the browser and pictures are loaded, so only from the web
QString web(const QString &url, const char *host = nullptr)
{
    if (const QString test = qEnvironmentVariable("PELIHALLI_ONLINE_API"); !test.isEmpty() && url.startsWith(test))
        return url;
    const QUrl u(url, QUrl::StrictMode);
    if (!u.isValid() || u.scheme() != "https"_L1 || u.host().isEmpty())
        return {};
    if (host && u.host() != QLatin1String(host) && !u.host().endsWith(u'.' + QLatin1String(host)))
        return {};
    return url;
}

QString nameOf(const QString &store)
{
    static const QHash<QString, QString> names{ { u"steam"_s, u"Steam"_s }, { u"epic"_s, u"Epic Games"_s }, { u"gog"_s, u"GOG"_s },
                                                { u"itch"_s, u"itch.io"_s }, { u"ubisoft"_s, u"Ubisoft"_s }, { u"ea"_s, u"EA"_s }, { u"battlenet"_s, u"Battle.net"_s } };
    return names.value(store);
}

double number(const QJsonValue &v) { return v.isString() ? v.toString().toDouble() : v.toDouble(); }

QString few(const QStringList &names)
{
    constexpr int most = 6;
    return names.size() <= most ? names.join(u", "_s) : QStringList(names.first(most)).join(u", "_s) + u' ' + Deals::tr("and %1 more").arg(names.size() - most);
}

} // namespace

Deals::Deals(const GameModel *games, Online *online, QObject *parent) : QObject(parent), m_games(games), m_online(online)
{
    m_key = Secrets::read(keyName);
    m_clock.start();
    connect(m_online, &Online::keysChanged, this, [this] { if (m_loaded) lookPlaces(); });
    m_ggTimer.setSingleShot(true);
    connect(&m_ggTimer, &QTimer::timeout, this, &Deals::nextGg);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1000);
    connect(&m_saveTimer, &QTimer::timeout, this, &Deals::save);
    m_timer.setInterval(20 * 60 * 1000);
    connect(&m_timer, &QTimer::timeout, this, &Deals::lookByItself);
    QDBusConnection::sessionBus().connect(u"org.freedesktop.Notifications"_s, u"/org/freedesktop/Notifications"_s, u"org.freedesktop.Notifications"_s,
                                          u"ActionInvoked"_s, this, SLOT(notificationClicked(uint, QString)));
}

// Only what there's a notice for; the page asks for the rest when it's opened
void Deals::lookByItself()
{
    const QSettings s;
    if (!Online::enabled())
        return;
    m_ggFailed = true; // nobody is looking, so what goes wrong isn't said
    if (s.value(u"freeNotices"_s, true).toBool())
        lookFree();
    if (s.value(u"wishNotices"_s, true).toBool() && !m_wishes.isEmpty() && hasKey())
        lookPrices(false);
}

// ---- What's kept

QJsonObject Deals::write(const Offer &o)
{
    return { { u"id"_s, o.id }, { u"title"_s, o.title }, { u"store"_s, o.store }, { u"storeName"_s, o.storeName }, { u"base"_s, o.base }, { u"worth"_s, o.worth },
             { u"image"_s, o.image }, { u"url"_s, o.url }, { u"page"_s, o.page }, { u"from"_s, o.from }, { u"dlc"_s, o.dlc }, { u"code"_s, o.code }, { u"exact"_s, o.exact }, { u"end"_s, o.end } };
}

Deals::Offer Deals::readOffer(const QJsonObject &o)
{
    Offer f;
    for (auto [member, key] : std::initializer_list<std::pair<QString *, QLatin1String>>{ { &f.id, "id"_L1 }, { &f.title, "title"_L1 }, { &f.store, "store"_L1 }, { &f.storeName, "storeName"_L1 },
             { &f.base, "base"_L1 }, { &f.worth, "worth"_L1 }, { &f.image, "image"_L1 }, { &f.url, "url"_L1 }, { &f.page, "page"_L1 }, { &f.from, "from"_L1 } })
        *member = o.value(key).toString();
    f.dlc = o.value("dlc"_L1).toBool();
    f.code = o.value("code"_L1).toBool();
    f.exact = o.value("exact"_L1).toBool();
    f.end = o.value("end"_L1).toInteger();
    return f;
}

void Deals::load()
{
    m_loaded = true;
    m_region = region();
    QFile f(file());
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        const auto set = [&](const char *key) {
            QSet<QString> out;
            const QJsonArray a = o.value(QLatin1String(key)).toArray();
            for (const QJsonValue &v : a)
                out.insert(v.toString());
            return out;
        };
        const QJsonArray offers = o.value("free"_L1).toArray(), wishes = o.value("wishes"_L1).toArray();
        for (const QJsonValue &v : offers)
            m_free << readOffer(v.toObject());
        m_seen = set("seen");
        m_hidden = set("hidden");
        m_unwanted = set("unwanted");
        m_seenAny = o.contains("seen"_L1);
        m_freed = o.value("freed"_L1).toInteger();
        m_bundles = o.value("bundles"_L1).toArray();
        m_bundled = o.value("bundled"_L1).toInteger();
        m_priced = o.value("priced"_L1).toInteger();
        m_wished = o.value("wished"_L1).toInteger();
        m_follow = o.value("follow"_L1).toBool();
        for (const QJsonValue &v : wishes) {
            const QJsonObject w = v.toObject();
            Wish x;
            x.key = w.value("key"_L1).toString();
            x.name = w.value("name"_L1).toString();
            x.image = w.value("image"_L1).toString();
            x.url = w.value("url"_L1).toString();
            x.currency = w.value("currency"_L1).toString();
            x.steam = w.value("steam"_L1).toBool();
            x.named = w.value("named"_L1).toBool();
            x.told = w.value("told"_L1).toBool();
            x.added = w.value("added"_L1).toInteger();
            x.asked = w.value("asked"_L1).toInteger();
            x.on = w.value("on"_L1).toVariant().toStringList();
            x.placed = w.value("placed"_L1).toInteger();
            x.sought = w.value("sought"_L1).toInteger();
            x.retail = w.value("retail"_L1).toDouble();
            x.keyshop = w.value("keyshop"_L1).toDouble();
            x.retailLow = w.value("retailLow"_L1).toDouble();
            x.keyshopLow = w.value("keyshopLow"_L1).toDouble();
            x.target = w.value("target"_L1).toDouble();
            x.before = w.value("before"_L1).toDouble();
            if (!x.key.isEmpty())
                m_wishes << x;
        }
    }
    m_timer.start();
    QTimer::singleShot(40000, this, &Deals::lookByItself); // after everything that's more urgent
    touch();
}

void Deals::saveSoon() { if (m_loaded) m_saveTimer.start(); }

void Deals::save()
{
    QJsonArray offers, wishes;
    for (const Offer &o : std::as_const(m_free))
        offers << write(o);
    for (const Wish &w : std::as_const(m_wishes))
        wishes << QJsonObject{ { u"key"_s, w.key }, { u"name"_s, w.name }, { u"image"_s, w.image }, { u"url"_s, w.url }, { u"currency"_s, w.currency }, { u"steam"_s, w.steam },
                               { u"named"_s, w.named }, { u"told"_s, w.told }, { u"added"_s, w.added }, { u"asked"_s, w.asked }, { u"retail"_s, w.retail }, { u"keyshop"_s, w.keyshop },
                               { u"retailLow"_s, w.retailLow }, { u"keyshopLow"_s, w.keyshopLow }, { u"target"_s, w.target }, { u"before"_s, w.before },
                               { u"on"_s, QJsonArray::fromStringList(w.on) }, { u"placed"_s, w.placed }, { u"sought"_s, w.sought } };
    const auto list = [](const QSet<QString> &s) { return QJsonArray::fromStringList(s.values()); };
    QJsonObject o{ { u"free"_s, offers }, { u"hidden"_s, list(m_hidden) }, { u"unwanted"_s, list(m_unwanted) }, { u"freed"_s, m_freed }, { u"bundles"_s, m_bundles },
                   { u"bundled"_s, m_bundled }, { u"priced"_s, m_priced }, { u"wished"_s, m_wished }, { u"follow"_s, m_follow }, { u"wishes"_s, wishes } };
    if (m_seenAny)
        o.insert(u"seen"_s, list(m_seen));
    QDir().mkpath(QFileInfo(file()).path());
    QSaveFile f(file());
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson(QJsonDocument::Compact)) < 0 || !f.commit())
        emit failed(tr("The wishlist couldn't be saved: %1").arg(f.errorString()));
}

void Deals::setSteam(const QString &id64)
{
    if (m_steam == id64)
        return;
    m_steam = id64;
    touch();
}

// ---- Where the user is

QString Deals::region()
{
    static const QStringList all{ u"au"_s, u"be"_s, u"br"_s, u"ca"_s, u"ch"_s, u"de"_s, u"dk"_s, u"es"_s, u"eu"_s, u"fi"_s,
                                  u"fr"_s, u"gb"_s, u"ie"_s, u"it"_s, u"nl"_s, u"no"_s, u"pl"_s, u"se"_s, u"us"_s };
    const QString chosen = QSettings().value(u"dealsRegion"_s).toString();
    if (all.contains(chosen))
        return chosen;
    // The time zone knows better than the language, which is often English anywhere
    for (const QLocale::Territory t : { QTimeZone::systemTimeZone().territory(), QLocale::system().territory() }) {
        const QString code = QLocale::territoryToCode(t).toLower();
        if (all.contains(code))
            return code;
        static const QStringList euro{ u"at"_s, u"cy"_s, u"ee"_s, u"gr"_s, u"hr"_s, u"lt"_s, u"lu"_s, u"lv"_s, u"mt"_s, u"pt"_s, u"si"_s, u"sk"_s };
        if (euro.contains(code))
            return u"eu"_s;
    }
    return u"us"_s;
}

QVariantList Deals::regions()
{
    QVariantList out{ QVariantMap{ { u"label"_s, tr("Automatic") }, { u"value"_s, QString() } } };
    for (const char *code : { "au", "be", "br", "ca", "dk", "eu", "fi", "fr", "de", "ie", "it", "nl", "no", "pl", "es", "se", "ch", "gb", "us" })
        out << QVariantMap{ { u"label"_s, qstrcmp(code, "eu") ? QLocale::territoryToString(QLocale::codeToTerritory(QLatin1String(code).toString())) : tr("Other euro countries") },
                            { u"value"_s, QString::fromLatin1(code) } };
    return out;
}

QString Deals::money(double value, const QString &currency)
{
    static const QHash<QString, QString> symbols{ { u"EUR"_s, u"€"_s }, { u"USD"_s, u"$"_s }, { u"GBP"_s, u"£"_s }, { u"PLN"_s, u"zł"_s }, { u"BRL"_s, u"R$"_s }, { u"CAD"_s, u"CA$"_s },
                                                  { u"AUD"_s, u"A$"_s }, { u"SEK"_s, u"kr"_s }, { u"NOK"_s, u"kr"_s }, { u"DKK"_s, u"kr"_s } };
    return QLocale().toCurrencyString(value, symbols.value(currency, currency), 2);
}

bool Deals::keyshops() { return QSettings().value(u"keyshops"_s, false).toBool(); }

double Deals::price(const Wish &w) const { return keyshops() && w.keyshop > 0 && (w.retail <= 0 || w.keyshop < w.retail) ? w.keyshop : w.retail; }
double Deals::low(const Wish &w) const { return keyshops() && w.keyshopLow > 0 && (w.retailLow <= 0 || w.keyshopLow < w.retailLow) ? w.keyshopLow : w.retailLow; }

bool Deals::cheap(const Wish &w) const
{
    const double now = price(w);
    return now > 0 && (w.target > 0 ? now <= w.target : low(w) > 0 && now <= low(w));
}

// ---- What the library has

const QHash<QString, QStringList> &Deals::library() const
{
    const QList<Game> &games = m_games->games();
    if (m_librarySize != games.size()) {
        m_librarySize = games.size();
        m_library.clear();
        for (const Game &g : games)
            if (g.kind == "game"_L1 && !g.emulated()) {
                QStringList &at = m_library[Online::plainName(g.name)];
                if (!at.contains(g.source))
                    at << g.source;
            }
    }
    return m_library;
}

QStringList Deals::owned(const QString &name) const
{
    const QString plain = Online::plainName(name);
    return plain.isEmpty() ? QStringList() : library().value(plain);
}

// ---- Free games

QList<Deals::Offer> Deals::parseOffers(const QByteArray &json)
{
    QList<Offer> out;
    const QJsonArray offers = QJsonDocument::fromJson(json).object().value("offers"_L1).toArray();
    for (const QJsonValue &v : offers) {
        const QJsonObject o = v.toObject();
        Offer f;
        f.title = o.value("title"_L1).toString().simplified();
        f.store = o.value("store"_L1).toString().toLower();
        f.url = web(o.value("claimUrl"_L1).toString());
        if (f.title.isEmpty() || f.url.isEmpty() || o.value("category"_L1).toString() != "keep"_L1 || nameOf(f.store).isEmpty())
            continue;
        f.storeName = nameOf(f.store);
        f.page = web(o.value("detailUrl"_L1).toString());
        f.image = web(o.value("image"_L1).toString());
        f.worth = o.value("originalPrice"_L1).toString();
        f.base = o.value("baseGame"_L1).toObject().value("title"_L1).toString();
        f.dlc = o.value("offerType"_L1).toString().contains("dlc"_L1, Qt::CaseInsensitive);
        // "2026-12-17T18:37:38.339Z", or only the day
        const QString end = o.value("end"_L1).toString();
        f.exact = end.contains(u'T');
        const QDateTime at = f.exact ? QDateTime::fromString(end, Qt::ISODateWithMs) : QDateTime(QDate::fromString(end, Qt::ISODate), QTime(23, 59), QTimeZone::utc());
        f.end = at.isValid() ? at.toSecsSinceEpoch() : 0;
        f.from = u"freesteamgames"_s;
        f.id = f.store + u':' + Online::plainName(f.title);
        out << f;
    }
    return out;
}

QList<Deals::Offer> Deals::parseGiveaways(const QByteArray &json)
{
    // "Moonrise Fall (Steam) Giveaway", "Old Tide (IndieGala) Giveaway", "Fern Steam Key Giveaway"
    static const QRegularExpression tail(u"\\s*(?:\\(([^()]*)\\))?\\s*((?:Steam |GOG |Epic Games )?Keys?)?\\s*Giveaway\\s*$"_s, QRegularExpression::CaseInsensitiveOption);
    static const std::pair<const char *, const char *> stores[] = { { "steam", "steam" }, { "epic", "epic" }, { "gog", "gog" }, { "itch", "itch" }, { "ubisoft", "ubisoft" }, { "origin", "ea" }, { "battle.net", "battlenet" } };
    QList<Offer> out;
    const QJsonArray all = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &v : all) {
        const QJsonObject o = v.toObject();
        Offer f;
        f.title = o.value("title"_L1).toString().simplified();
        const auto m = tail.match(f.title);
        f.code = !m.captured(2).isEmpty();
        const QString place = m.captured(1);
        if (m.hasMatch() && m.capturedStart() > 0)
            f.title.truncate(m.capturedStart());
        f.url = web(o.value("open_giveaway_url"_L1).toString(), "gamerpower.com");
        const QString type = o.value("type"_L1).toString(), status = o.value("status"_L1).toString();
        const QString platforms = o.value("platforms"_L1).toString();
        if (f.title.isEmpty() || f.url.isEmpty() || (!status.isEmpty() && status != "Active"_L1) || !(type == "Game"_L1 || type == "Full Game"_L1 || type == "Early Access"_L1))
            continue;
        const QString where = place + u' ' + platforms;
        for (const auto &[name, store] : stores)
            if (where.contains(QLatin1String(name), Qt::CaseInsensitive)) {
                f.store = QLatin1String(store);
                break;
            }
        f.storeName = f.store.isEmpty() ? (place.isEmpty() ? tr("Other sites") : place) : nameOf(f.store);
        // A site that isn't a store hands out keys for one
        if (!f.store.isEmpty() && !place.isEmpty() && !nameOf(f.store).contains(place, Qt::CaseInsensitive) && !place.contains(nameOf(f.store), Qt::CaseInsensitive))
            f.code = true;
        f.page = web(o.value("gamerpower_url"_L1).toString(), "gamerpower.com");
        f.image = web(o.value("image"_L1).toString());
        f.worth = o.value("worth"_L1).toString();
        if (f.worth == "N/A"_L1)
            f.worth.clear();
        QDateTime at = QDateTime::fromString(o.value("end_date"_L1).toString(), u"yyyy-MM-dd HH:mm:ss"_s);
        at.setTimeZone(QTimeZone::utc());
        f.end = at.isValid() ? at.toSecsSinceEpoch() : 0;
        f.from = u"gamerpower"_s;
        f.id = (f.store.isEmpty() ? u"other"_s : f.store) + u':' + Online::plainName(f.title);
        out << f;
    }
    return out;
}

// The first list wins where both have a game, as it links to the store itself
QList<Deals::Offer> Deals::joined(const QList<Offer> &first, const QList<Offer> &second)
{
    QList<Offer> out;
    QHash<QString, qsizetype> at;
    for (const QList<Offer> *list : { &first, &second })
        for (const Offer &o : *list) {
            const auto it = at.constFind(o.id);
            if (it == at.cend()) {
                at.insert(o.id, out.size());
                out << o;
                continue;
            }
            Offer &there = out[*it];
            if (there.worth.isEmpty())
                there.worth = o.worth;
            if (there.image.isEmpty())
                there.image = o.image;
            if (!there.end) {
                there.end = o.end;
                there.exact = o.exact;
            }
        }
    return out;
}

void Deals::lookFree()
{
    if (m_freeBusy || nowSecs() - m_freed < freeAge)
        return;
    m_freeBusy = true;
    start();
    // When one of them can't be reached, what it had before stays
    struct Both { QList<Offer> lists[2]; bool reached[2] = { false, false }; int left = 2; };
    const auto both = std::make_shared<Both>();
    const auto got = [this, both](int which, int status, const QList<Offer> &list) {
        both->reached[which] = status == 200 || status == 201;
        both->lists[which] = list;
        if (--both->left)
            return;
        const char *names[] = { "freesteamgames", "gamerpower" };
        for (int i = 0; i < 2; ++i)
            if (!both->reached[i])
                for (const Offer &o : std::as_const(m_free))
                    if (o.from == QLatin1String(names[i]))
                        both->lists[i] << o;
        m_free = joined(both->lists[0], both->lists[1]);
        if (both->reached[0] || both->reached[1])
            m_freed = nowSecs();
        m_freeBusy = false;
        if (both->reached[0] || both->reached[1])
            tellFree();
        finish();
    };
    m_online->get(QUrl(Online::address(u"freegames"_s, u"/api/offers"_s)), [got](int status, const QByteArray &body) {
        // An answer that isn't the list counts as none
        got(0, QJsonDocument::fromJson(body).object().contains("offers"_L1) ? status : 0, parseOffers(body));
    });
    m_online->get(QUrl(Online::address(u"gamerpower"_s, u"/api/giveaways?platform=pc&type=game"_s)), [got](int status, const QByteArray &body) {
        // 201 says there are none
        got(1, status == 201 || QJsonDocument::fromJson(body).isArray() ? status : 0, parseGiveaways(body));
    });
}

QVariantList Deals::free(int) const
{
    const bool dlc = QSettings().value(u"freeDlc"_s, false).toBool();
    struct Row { const Offer *o; QStringList at; };
    QList<Row> rows;
    for (const Offer &o : m_free) {
        if (m_hidden.contains(o.id) || (o.dlc && !dlc) || (o.end && o.end < nowSecs()))
            continue;
        QStringList at = owned(o.title);
        // It's only had when it's had there; elsewhere it's still worth taking for some
        rows << Row{ &o, at };
    }
    const auto rank = [](const Row &r) { return r.at.contains(r.o->store) ? 2 : r.o->end ? 0 : 1; };
    std::stable_sort(rows.begin(), rows.end(), [&](const Row &a, const Row &b) {
        return std::pair(rank(a), rank(a) ? 0 : a.o->end) < std::pair(rank(b), rank(b) ? 0 : b.o->end);
    });
    QVariantList out;
    for (const Row &r : std::as_const(rows)) {
        const Offer &o = *r.o;
        out << QVariantMap{ { u"id"_s, o.id }, { u"title"_s, o.title }, { u"store"_s, o.store }, { u"storeName"_s, o.storeName }, { u"dlc"_s, o.dlc }, { u"code"_s, o.code }, { u"base"_s, o.base },
                            { u"worth"_s, o.worth }, { u"end"_s, o.end }, { u"exact"_s, o.exact }, { u"image"_s, o.image }, { u"url"_s, o.url }, { u"page"_s, o.page },
                            { u"owned"_s, r.at.contains(o.store) }, { u"elsewhere"_s, r.at.value(0) } };
    }
    return out;
}

void Deals::hide(const QString &id)
{
    m_hidden.insert(id);
    saveSoon();
    touch();
}

// The first time everything is new, so nothing is said then
void Deals::tellFree()
{
    QStringList names;
    QSet<QString> now;
    const bool dlc = QSettings().value(u"freeDlc"_s, false).toBool();
    for (const Offer &o : std::as_const(m_free)) {
        now.insert(o.id);
        // Keys from other sites are often gone within minutes, and want an account there
        if (!m_seen.contains(o.id) && !m_hidden.contains(o.id) && !o.code && (dlc || !o.dlc) && (!o.end || o.end > nowSecs()) && !owned(o.title).contains(o.store))
            names << tr("%1 (%2)").arg(o.title, o.storeName);
    }
    // Forgotten once they're over, so they're news again when they're back
    m_hidden.intersect(now);
    m_seen = now;
    if (std::exchange(m_seenAny, true) && !names.isEmpty() && QSettings().value(u"freeNotices"_s, true).toBool())
        notify(u"free"_s, names.size() == 1 ? tr("A game is free to keep") : tr("%1 games are free to keep").arg(names.size()), few(names));
}

// ---- GG.deals

void Deals::gg(const QString &path, QList<std::pair<QString, QString>> query, int records, const Answer &done)
{
    m_asks << Ask{ path, std::move(query), records, done };
    nextGg();
}

void Deals::nextGg()
{
    if (m_asking || m_asks.isEmpty() || m_ggTimer.isActive())
        return;
    const qint64 now = m_clock.elapsed();
    m_used.removeIf([&](const auto &u) { return u.first <= now - 60LL * minute; });
    int lately = 0, all = 0;
    qint64 wait = 0;
    const int records = m_asks.first().records;
    for (auto it = m_used.crbegin(); it != m_used.crend(); ++it) { // the newest first
        all += it->second;
        if (it->first > now - minute)
            lately += it->second;
        if (it->first > now - minute && lately + records > perMinute)
            wait = qMax(wait, it->first + minute - now + 1);
        if (all + records > perHour)
            wait = qMax(wait, it->first + 60LL * minute - now + 1);
    }
    if (wait > 0) {
        m_ggTimer.start(int(wait));
        return;
    }
    const Ask a = m_asks.takeFirst();
    m_used << std::pair(now, a.records);
    m_asking = true;
    QUrl url(Online::address(u"ggdeals"_s, a.path));
    QUrlQuery q;
    for (const auto &[k, v] : a.query)
        q.addQueryItem(k, QString::fromLatin1(QUrl::toPercentEncoding(v)));
    q.addQueryItem(u"key"_s, QString::fromLatin1(QUrl::toPercentEncoding(m_key)));
    url.setQuery(q);
    m_online->get(url, [this, a](int status, const QByteArray &body) {
        m_asking = false;
        if (status == 429 && a.tries < 3) { // others use the key too
            Ask again = a;
            ++again.tries;
            m_asks.prepend(again);
            m_ggTimer.start(minute);
            return;
        }
        a.done(status, body);
        nextGg();
    });
}

void Deals::setKey(const QString &key)
{
    const QString k = key.trimmed();
    if (k.isEmpty()) {
        if (!Secrets::write(keyName, {}))
            emit failed(tr("The key couldn't be removed."));
        m_key.clear();
        emit keyChanged();
        return;
    }
    if (m_checking)
        return;
    m_checking = true;
    emit keyChanged();
    QUrl url(Online::address(u"ggdeals"_s, u"/v1/prices/by-steam-app-id/"_s));
    url.setQuery(QUrlQuery{ { u"ids"_s, u"620"_s }, { u"key"_s, QString::fromLatin1(QUrl::toPercentEncoding(k)) } });
    m_online->get(url, [this, k](int status, const QByteArray &body) {
        m_checking = false;
        if (status == 200 && QJsonDocument::fromJson(body).object().value("success"_L1).toBool()) {
            if (Secrets::write(keyName, k)) {
                m_key = k;
                emit message(tr("GG.deals is set up"));
                look();
            } else {
                emit failed(tr("The key couldn't be saved."));
            }
        } else {
            emit failed(status == 0 ? tr("GG.deals couldn't be reached.") : status == 429 ? tr("GG.deals is busy. Try again in a minute.") : tr("GG.deals doesn't accept this key."));
        }
        emit keyChanged();
    });
}

void Deals::look(bool now)
{
    if (!m_loaded || !Online::enabled())
        return;
    m_ggFailed = false;
    if (now && nowSecs() - m_freed > freeAgeNow)
        m_freed = 0;
    lookFree();
    lookNames();
    lookPlaces();
    if (!hasKey()) {
        if (m_follow && nowSecs() - m_wished > (now ? dealsAgeNow : dealsAge))
            lookWishlist(false);
        return;
    }
    if (!m_bundlesBusy && nowSecs() - m_bundled > (now ? dealsAgeNow : dealsAge)) {
        m_bundlesBusy = true;
        start();
        lookBundles({}, {}, 0, {});
    }
    lookPrices(now);
}

void Deals::regionChanged()
{
    // Other shops only need the numbers that are here already; another country needs new ones
    const QString now = region();
    const bool moved = std::exchange(m_region, now) != now;
    if (moved)
        ++m_round;
    for (Wish &w : m_wishes) {
        if (moved) {
            w.retail = w.keyshop = w.retailLow = w.keyshopLow = w.target = 0;
            w.asked = 0;
        }
        w.before = 0;
        w.told = cheap(w);
    }
    if (moved)
        m_bundled = 0;
    saveSoon();
    touch();
    look();
}

// ---- Bundles

void Deals::lookBundles(const QString &cursor, const QString &offset, int page, QJsonArray so_far)
{
    QList<std::pair<QString, QString>> query{ { u"region"_s, region() } };
    if (!cursor.isEmpty())
        query << std::pair(u"cursor"_s, cursor);
    if (!offset.isEmpty())
        query << std::pair(u"offset"_s, offset);
    gg(u"/v1/bundles/active/"_s, query, 1, [this, page, so_far, round = m_round](int status, const QByteArray &body) mutable {
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        // The list may be beside "success" or in "data", as with the other addresses
        const QJsonObject data = o.value("bundles"_L1).isArray() ? o : o.value("data"_L1).toObject();
        if (status == 200 && data.value("bundles"_L1).isArray()) {
            const QJsonArray more = data.value("bundles"_L1).toArray();
            for (const QJsonValue &v : more)
                so_far << v;
            const QUrlQuery next(QUrl(data.value("next"_L1).toString()));
            const QString c = next.queryItemValue(u"cursor"_s, QUrl::FullyDecoded), at = next.queryItemValue(u"offset"_s, QUrl::FullyDecoded);
            if ((!c.isEmpty() || !at.isEmpty()) && !more.isEmpty() && page < 20 && round == m_round) {
                lookBundles(c, at, page + 1, so_far);
                return;
            }
            if (round == m_round) {
                m_bundles = so_far;
                m_bundled = nowSecs();
            }
        } else if (!std::exchange(m_ggFailed, true)) {
            emit failed(status == 401 || status == 403 ? tr("GG.deals doesn't accept the key any more.") : tr("GG.deals couldn't be asked for bundles. It's tried again later."));
        }
        m_bundlesBusy = false;
        finish();
        if (round != m_round)
            look(); // for the country that was chosen meanwhile
    });
}

QVariantList Deals::bundles(int) const
{
    QSet<QString> wishedNames, wishedUrls;
    for (const Wish &w : m_wishes) {
        wishedNames.insert(Online::plainName(w.name));
        if (!w.url.isEmpty())
            wishedUrls.insert(w.url);
    }
    wishedNames.remove(QString());
    QVariantList out;
    for (const QJsonValue &v : m_bundles) {
        const QJsonObject b = v.toObject();
        QDateTime until = QDateTime::fromString(QString(b.value("dateTo"_L1).toString()).replace(u' ', u'T'), Qt::ISODate);
        until.setTimeZone(QTimeZone::utc());
        const qint64 end = until.isValid() ? until.toSecsSinceEpoch() : 0;
        if (end && end < nowSecs())
            continue;
        QVariantList tiers;
        int games = 0, had = 0, wished = 0;
        double from = -1;
        QString currency;
        QSet<QString> counted; // in some a higher tier has the lower one's games as well
        const QJsonArray all = b.value("tiers"_L1).toArray();
        for (const QJsonValue &tv : all) {
            const QJsonObject t = tv.toObject();
            const double price = number(t.value("price"_L1));
            currency = t.value("currency"_L1).toString();
            if (from < 0 || price < from)
                from = price;
            QVariantList list;
            const QJsonArray in = t.value("games"_L1).toArray();
            for (const QJsonValue &gv : in) {
                const QString title = gv.toObject().value("title"_L1).toString(), url = web(gv.toObject().value("url"_L1).toString(), "gg.deals");
                if (title.isEmpty() || counted.contains(title))
                    continue;
                counted.insert(title);
                const bool mine = !owned(title).isEmpty(), want = wishedNames.contains(Online::plainName(title)) || (!url.isEmpty() && wishedUrls.contains(url));
                ++games;
                had += mine;
                wished += want && !mine;
                list << QVariantMap{ { u"title"_s, title }, { u"url"_s, url }, { u"owned"_s, mine }, { u"wished"_s, want && !mine } };
            }
            tiers << QVariantMap{ { u"price"_s, money(price, currency) }, { u"choose"_s, t.value("gamesCount"_L1).toInt() }, { u"games"_s, list } };
        }
        if (!games)
            continue;
        out << QVariantMap{ { u"title"_s, b.value("title"_L1).toString() }, { u"url"_s, web(b.value("url"_L1).toString()) }, { u"end"_s, end }, { u"from"_s, money(from, currency) },
                            { u"games"_s, games }, { u"owned"_s, had }, { u"wished"_s, wished }, { u"tiers"_s, tiers } };
    }
    // The ones with something that's wished for first
    std::stable_sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) { return a.toMap()[u"wished"_s].toInt() > b.toMap()[u"wished"_s].toInt(); });
    return out;
}

// ---- The wishlist

Deals::Wish *Deals::wish(const QString &key)
{
    const auto it = std::find_if(m_wishes.begin(), m_wishes.end(), [&](const Wish &w) { return w.key == key; });
    return it == m_wishes.end() ? nullptr : &*it;
}

QStringList Deals::linksIn(const QString &text)
{
    static const QRegularExpression link(u"(?:store\\.steampowered\\.com/app/(\\d{1,10}))|(?:gg\\.deals/(?:[a-z]{2}/)?game/([a-z0-9][a-z0-9-]*))"_s, QRegularExpression::CaseInsensitiveOption);
    QStringList out;
    for (auto it = link.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        const QString ref = m.captured(1).isEmpty() ? "gg:"_L1 + m.captured(2).toLower() : "steam:"_L1 + m.captured(1);
        if (!out.contains(ref))
            out << ref;
    }
    return out;
}

bool Deals::add(const QString &ref, const QString &name, const QString &image)
{
    static const QRegularExpression good(u"^(steam:[0-9]{1,10}|gg:[a-z0-9][a-z0-9-]{0,199})$"_s);
    if (!good.match(ref).hasMatch() || wish(ref) || m_wishes.size() >= mostWishes)
        return false;
    Wish w;
    w.key = ref;
    w.name = name;
    w.image = web(image);
    w.added = nowSecs();
    m_wishes << w;
    m_unwanted.remove(ref);
    saveSoon();
    touch();
    // Several may come at once
    QMetaObject::invokeMethod(this, [this] { if (Online::enabled()) { lookNames(); lookPrices(false); lookPlaces(); } }, Qt::QueuedConnection);
    return true;
}

void Deals::remove(const QString &key)
{
    const Wish *w = wish(key);
    if (!w)
        return;
    if (w->steam)
        m_unwanted.insert(key);
    m_wishes.removeIf([&](const Wish &x) { return x.key == key; });
    saveSoon();
    touch();
}

void Deals::clear()
{
    m_wishes.clear();
    m_unwanted.clear();
    m_follow = false;
    saveSoon();
    touch();
}

void Deals::setTarget(const QString &key, double price)
{
    Wish *w = wish(key);
    if (!w)
        return;
    w->target = qMax(0.0, price);
    w->told = cheap(*w);
    saveSoon();
    touch();
}

void Deals::paste()
{
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    // Copied from a page, the links are only in the HTML
    const QStringList refs = data ? linksIn((data->hasHtml() ? data->html() : QString()) + u'\n' + data->text()) : QStringList();
    int added = 0;
    for (const QString &r : refs)
        added += add(r, {});
    if (refs.isEmpty())
        emit failed(tr("There are no links to games on Steam or GG.deals in what you copied."));
    else
        emit message(added == 0 ? tr("They're on your wishlist already") : added == 1 ? tr("1 game is on your wishlist now") : tr("%1 games are on your wishlist now").arg(added));
}

void Deals::importSteam()
{
    if (!Online::enabled()) {
        emit failed(tr("Looking things up online is turned off in Settings."));
        return;
    }
    if (canImport() && !m_wishBusy) {
        m_unwanted.clear();
        lookWishlist(true);
    }
}

void Deals::lookWishlist(bool loud)
{
    if (m_wishBusy || m_steam.isEmpty())
        return;
    m_wishBusy = true;
    start();
    QUrl url(Online::address(u"steam"_s, u"/IWishlistService/GetWishlist/v1/"_s));
    url.setQuery(QUrlQuery{ { u"steamid"_s, m_steam } });
    m_online->get(url, [this, loud](int status, const QByteArray &body) {
        m_wishBusy = false;
        const QJsonArray items = QJsonDocument::fromJson(body).object().value("response"_L1).toObject().value("items"_L1).toArray();
        QSet<QString> there;
        int added = 0;
        for (const QJsonValue &v : items) {
            const qint64 app = v.toObject().value("appid"_L1).toInteger();
            if (app <= 0)
                continue;
            const QString key = "steam:"_L1 + QString::number(app);
            there.insert(key);
            if (Wish *w = wish(key)) {
                w->steam = true;
            } else if (!m_unwanted.contains(key) && m_wishes.size() < mostWishes) {
                Wish x;
                x.key = key;
                x.steam = true;
                x.added = v.toObject().value("date_added"_L1).toInteger();
                m_wishes << x;
                ++added;
            }
        }
        if (status == 200)
            m_wished = nowSecs();
        // An empty answer may also mean that the profile is hidden, so nothing is taken off then
        if (!there.isEmpty()) {
            m_follow = true;
            m_wishes.removeIf([&](const Wish &w) { return w.steam && !there.contains(w.key); });
            m_unwanted.intersect(there);
        }
        if (loud) {
            if (status != 200)
                emit failed(tr("Steam couldn't be reached."));
            else if (there.isEmpty())
                emit failed(tr("Steam shows no wishlist. Set “Game details” to public in your Steam profile's privacy settings, if there should be one."));
            else
                emit message(added == 1 ? tr("1 game came from Steam's wishlist") : tr("%1 games came from Steam's wishlist").arg(added));
        }
        finish();
        lookNames();
        lookPrices(false);
        lookPlaces();
    });
}

void Deals::lookNames()
{
    if (m_naming)
        return;
    QStringList ids;
    for (const Wish &w : std::as_const(m_wishes))
        if (!w.named && w.key.startsWith("steam:"_L1) && ids.size() < 50)
            ids << w.key.mid(6);
    if (ids.isEmpty())
        return;
    m_naming = true;
    start();
    m_online->apps(ids, [this, ids](bool reached, const QHash<QString, Online::App> &found) {
        m_naming = false;
        if (reached)
            for (const QString &id : ids)
                if (Wish *w = wish("steam:"_L1 + id)) {
                    const Online::App a = found.value(id);
                    if (!a.name.isEmpty())
                        w->name = a.name;
                    if (!a.header.isEmpty())
                        w->image = a.header;
                    w->named = true;
                }
        finish();
        if (reached)
            lookNames(); // the next ones
    });
}

void Deals::lookPlaces()
{
    if (m_placing || !Online::enabled())
        return;
    if (!m_online->hasIgdbKeys()) {
        placeRest();
        return;
    }
    // A name comes with the price, and without one there's nothing to compare
    QStringList keys;
    QByteArrayList apps, slugs, names;
    for (const Wish &w : std::as_const(m_wishes)) {
        if (nowSecs() - w.placed < placeAge || keys.size() >= 80)
            continue;
        if (w.key.startsWith("steam:"_L1)) {
            apps << '"' + w.key.mid(6).toUtf8() + '"';
        } else if (!w.name.isEmpty()) {
            slugs << '"' + w.key.mid(3).toUtf8() + '"';
            names << '"' + QString(w.name).remove(u'"').remove(u'\\').toUtf8() + '"';
        } else {
            continue;
        }
        keys << w.key;
    }
    if (keys.isEmpty()) {
        placeRest();
        return;
    }
    QByteArrayList any;
    if (!apps.isEmpty())
        any << "(external_games.external_game_source = 1 & external_games.uid = (" + apps.join(',') + "))";
    if (!slugs.isEmpty())
        any << "slug = (" + slugs.join(',') + ")" << "name = (" + names.join(',') + ")";
    m_placing = true;
    m_online->places(any.join(" | "), [this, keys](bool reached, const QList<Online::Place> &found) {
        m_placing = false;
        if (!reached)
            return; // the next look tries again
        for (const QString &key : keys) {
            Wish *w = wish(key);
            if (!w)
                continue;
            w->placed = nowSecs();
            QStringList on;
            const QString app = key.startsWith("steam:"_L1) ? key.mid(6) : QString(), name = Online::plainName(w->name);
            for (const Online::Place &p : found) // editions can be games of their own there
                if (app.isEmpty() ? Online::plainName(p.name) == name : p.steam.contains(app))
                    for (const QString &s : p.stores)
                        if (!on.contains(s))
                            on << s;
            if (!on.isEmpty())
                w->on = on;
        }
        saveSoon();
        touch();
        lookPlaces();
    });
}

// What nobody has said anything about: whether Steam's store has a game with that name
void Deals::placeRest()
{
    for (const Wish &w : std::as_const(m_wishes)) {
        if (w.key.startsWith("steam:"_L1) || w.name.isEmpty() || !w.on.isEmpty())
            continue;
        if (nowSecs() - w.sought < placeAge)
            continue;
        m_placing = true;
        m_online->findOnSteam(w.name, [this, key = w.key](bool reached, const QString &app) {
            m_placing = false;
            if (!reached)
                return;
            if (Wish *x = wish(key)) {
                x->sought = nowSecs();
                if (!app.isEmpty())
                    x->on = QStringList{ u"steam"_s };
            }
            saveSoon();
            touch();
            lookPlaces();
        });
        return;
    }
}

void Deals::lookPrices(bool now)
{
    if (m_follow && nowSecs() - m_wished > (now ? dealsAgeNow : dealsAge) && !m_wishBusy) {
        lookWishlist(false); // and then comes back here
        return;
    }
    if (m_pricing || !hasKey())
        return;
    QStringList steam, slugs;
    for (const Wish &w : std::as_const(m_wishes))
        if (nowSecs() - w.asked > (now ? dealsAgeNow : dealsAge))
            (w.key.startsWith("steam:"_L1) ? steam : slugs) << w.key;
    if (steam.isEmpty() && slugs.isEmpty())
        return;
    start();
    const auto ask = [this](const QString &path, const QString &kind, const QStringList &keys) {
        for (qsizetype i = 0; i < keys.size(); i += perRequest) {
            const QStringList some = keys.mid(i, perRequest);
            QStringList values;
            for (const QString &k : some)
                values << k.mid(k.indexOf(u':') + 1);
            ++m_pricing;
            gg(path, { { kind, values.join(u',') }, { u"region"_s, region() } }, int(some.size()), [this, some, round = m_round](int status, const QByteArray &body) {
                const QJsonObject o = QJsonDocument::fromJson(body).object();
                if (status == 200 && o.value("success"_L1).toBool()) {
                    if (round == m_round) {
                        take(some, body);
                        m_priced = nowSecs();
                        touch();
                    }
                } else if (!std::exchange(m_ggFailed, true)) {
                    emit failed(status == 401 || status == 403 ? tr("GG.deals doesn't accept the key any more.") : tr("GG.deals couldn't be asked for prices. It's tried again later."));
                }
                if (--m_pricing == 0) {
                    lookPlaces();
                    tellPrices();
                    finish();
                    if (round != m_round)
                        lookPrices(false);
                }
            });
        }
    };
    ++m_pricing; // so it isn't over before everything is asked
    ask(u"/v1/prices/by-steam-app-id/"_s, u"ids"_s, steam);
    ask(u"/v1/prices/by-slug/"_s, u"slugs"_s, slugs);
    --m_pricing;
}

void Deals::take(const QStringList &keys, const QByteArray &body)
{
    const QJsonObject data = QJsonDocument::fromJson(body).object().value("data"_L1).toObject();
    for (const QString &key : keys) {
        Wish *w = wish(key);
        if (!w)
            continue;
        w->asked = nowSecs();
        const QJsonObject g = data.value(key.mid(key.indexOf(u':') + 1)).toObject();
        if (g.isEmpty())
            continue; // not known there
        if (w->name.isEmpty() || !key.startsWith("steam:"_L1))
            w->name = g.value("title"_L1).toString();
        w->url = web(g.value("url"_L1).toString(), "gg.deals");
        const QJsonObject p = g.value("prices"_L1).toObject();
        w->before = price(*w);
        w->retail = number(p.value("currentRetail"_L1));
        w->keyshop = number(p.value("currentKeyshops"_L1));
        w->retailLow = number(p.value("historicalRetail"_L1));
        w->keyshopLow = number(p.value("historicalKeyshops"_L1));
        w->currency = p.value("currency"_L1).toString();
    }
    // The same game by Steam's number and by GG.deals' name
    QHash<QString, QString> byUrl;
    for (const Wish &w : std::as_const(m_wishes))
        if (w.key.startsWith("steam:"_L1) && !w.url.isEmpty())
            byUrl.insert(w.url, w.key);
    for (const Wish &w : QList<Wish>(m_wishes))
        if (const QString other = byUrl.value(w.url); !w.key.startsWith("steam:"_L1) && !other.isEmpty()) {
            if (Wish *o = wish(other); w.target > 0 && o->target <= 0)
                o->target = w.target;
            m_wishes.removeIf([&](const Wish &x) { return x.key == w.key; });
        }
}

// Said once, when it gets there. What was cheap already when it came on the list isn't news, and
// neither is a game that never cost anything else.
void Deals::tellPrices()
{
    QStringList names;
    for (Wish &w : m_wishes) {
        const bool hit = cheap(w);
        const double now = price(w);
        if (hit && !w.told && w.before > 0 && now < w.before && owned(w.name).isEmpty())
            names << tr("%1 for %2").arg(w.name, money(now, w.currency));
        w.told = hit;
    }
    if (!names.isEmpty() && QSettings().value(u"wishNotices"_s, true).toBool())
        notify(u"wishes"_s, names.size() == 1 ? tr("A game on your wishlist is cheap now") : tr("%1 games on your wishlist are cheap now").arg(names.size()), few(names));
}

QVariantList Deals::wishes(const QString &order, int) const
{
    struct Row { const Wish *w; double now, low; QStringList at; };
    QList<Row> rows;
    for (const Wish &w : m_wishes)
        rows << Row{ &w, price(w), low(w), owned(w.name) };
    // How far a price is above the one that's waited for; 1 is there
    const auto far = [](const Row &r) { const double goal = r.w->target > 0 ? r.w->target : r.low; return r.now > 0 && goal > 0 ? qMax(1.0, r.now / goal) : 1e9; };
    std::stable_sort(rows.begin(), rows.end(), [&](const Row &a, const Row &b) {
        if (a.at.isEmpty() != b.at.isEmpty())
            return a.at.isEmpty(); // what's owned by now is last
        if (order == "added"_L1)
            return a.w->added > b.w->added;
        if (order == "price"_L1 && a.now != b.now)
            return (a.now > 0 ? a.now : 1e9) < (b.now > 0 ? b.now : 1e9);
        if (order == "deal"_L1 && far(a) != far(b))
            return far(a) < far(b);
        return a.w->name.localeAwareCompare(b.w->name) < 0;
    });
    QVariantList out;
    for (const Row &r : std::as_const(rows)) {
        const Wish &w = *r.w;
        const bool steam = w.key.startsWith("steam:"_L1);
        QStringList on = w.on;
        if (steam && !on.contains("steam"_L1))
            on.prepend(u"steam"_s);
        out << QVariantMap{ { u"key"_s, w.key }, { u"name"_s, w.name.isEmpty() ? w.key.mid(w.key.indexOf(u':') + 1) : w.name }, { u"image"_s, w.image },
                            { u"state"_s, r.now > 0 ? u"priced"_s : w.asked ? u"unknown"_s : QString() }, { u"price"_s, r.now > 0 ? money(r.now, w.currency) : QString() },
                            { u"low"_s, r.low > 0 ? money(r.low, w.currency) : QString() }, { u"value"_s, r.now }, { u"shop"_s, r.now > 0 && r.now != w.retail }, { u"atLow"_s, r.now > 0 && r.low > 0 && r.now <= r.low },
                            { u"target"_s, w.target }, { u"wanted"_s, w.target > 0 ? money(w.target, w.currency) : QString() }, { u"hit"_s, cheap(w) }, { u"owned"_s, r.at.value(0) }, { u"url"_s, w.url },
                            { u"store"_s, steam ? "https://store.steampowered.com/app/"_L1 + w.key.mid(6) : QString() }, { u"on"_s, on } };
    }
    return out;
}

// ---- Notifications

void Deals::notify(const QString &tab, const QString &title, const QString &text)
{
    QDBusMessage m = QDBusMessage::createMethodCall(u"org.freedesktop.Notifications"_s, u"/org/freedesktop/Notifications"_s, u"org.freedesktop.Notifications"_s, u"Notify"_s);
    m << u"Pelihalli"_s << uint(0) << u"pelihalli"_s << title << text.toHtmlEscaped() << QStringList{ u"default"_s, tr("Show") }
      << QVariantMap{ { u"desktop-entry"_s, u"pelihalli"_s } } << -1;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, tab](QDBusPendingCallWatcher *w) {
        const QDBusPendingReply<uint> reply = *w;
        if (reply.isValid())
            m_notified.insert(reply.value(), tab);
        w->deleteLater();
    });
}

void Deals::notificationClicked(uint id, const QString &)
{
    if (const QString tab = m_notified.take(id); !tab.isEmpty())
        emit asked(tab);
}
