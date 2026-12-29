#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QVariantList>

#include <functional>

class GameModel;
class Online;

// Games that are free to keep for a while, bundles, and what the games on a wishlist cost.
//
//  freesteamgames.now   free games and add-ons of Steam, Epic and GOG, with the exact end and a
//                       link to the store; needs no key
//  GamerPower           free games of those and other places; needs no key
//  GG.deals             prices, the lowest ones so far, and bundles; needs the user's key
//  Steam                the user's wishlist there, when the profile shows it
//
// The last two groups ask to be named with a link wherever their data is shown. GG.deals' terms
// don't let programs read its web pages, so a wishlist there comes in by copying the page.
//
// All of it is kept in ~/.local/share/pelihalli/deals.json.
class Deals : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool looking READ looking NOTIFY changed)
    Q_PROPERTY(bool hasKey READ hasKey NOTIFY keyChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY keyChanged)
    Q_PROPERTY(bool canImport READ canImport NOTIFY changed) // there's a Steam account
    Q_PROPERTY(int count READ count NOTIFY changed)          // of the wishlist
    Q_PROPERTY(QVariantList regions READ regions CONSTANT)   // [{ label, value }]
    Q_PROPERTY(qint64 priced READ priced NOTIFY changed)     // when the prices are from
    Q_PROPERTY(qint64 bundled READ bundled NOTIFY changed)
public:
    Deals(const GameModel *games, Online *online, QObject *parent = nullptr);

    void load();
    void flush() { if (m_loaded) save(); }
    void setSteam(const QString &id64);
    int revision() const { return m_revision; }
    bool looking() const { return m_busy > 0; }
    bool hasKey() const { return !m_key.isEmpty(); }
    bool checking() const { return m_checking; }
    bool canImport() const { return !m_steam.isEmpty(); }
    int count() const { return int(m_wishes.size()); }
    qint64 priced() const { return m_priced; }
    qint64 bundled() const { return m_bundled; }
    static QVariantList regions();

    // [{ id, title, store, storeName, dlc, code, base, worth, end, exact, image, url, page, owned }],
    // the ones that end first in front, then those without an end, then those in the library
    Q_INVOKABLE QVariantList free(int revision = 0) const;
    // [{ title, url, end, from, games, owned, wished, tiers: [{ price, choose, games: [{ title, url, owned, wished }] }] }]
    Q_INVOKABLE QVariantList bundles(int revision = 0) const;
    // [{ key, name, image, state: "" | "priced" | "unknown", price, low, value, shop, atLow, target,
    //    hit, owned, url, store, on: [the launchers it can be for] }]. `order` is "deal", "name", "price" or "added".
    Q_INVOKABLE QVariantList wishes(const QString &order, int revision = 0) const;

    // What's old is asked for again. With `now`, also what's only a little old.
    Q_INVOKABLE void look(bool now = false);
    Q_INVOKABLE void hide(const QString &id); // a free game that isn't wanted
    // `ref` is "steam:<id>" or "gg:<GG.deals' name for it>"
    Q_INVOKABLE bool add(const QString &ref, const QString &name, const QString &image = {});
    Q_INVOKABLE void remove(const QString &key);
    Q_INVOKABLE void clear();
    // Tells when it costs this much or less; 0 waits for the lowest price again
    Q_INVOKABLE void setTarget(const QString &key, double price);
    Q_INVOKABLE void importSteam();
    Q_INVOKABLE void paste(); // every link to a game that was copied
    // Tried out before it's kept. Empty removes it.
    Q_INVOKABLE void setKey(const QString &key);
    Q_INVOKABLE void regionChanged(); // or whether key shops count

    // Public for the tests
    struct Offer { QString id, title, store, storeName, base, worth, image, url, page, from; bool dlc = false, code = false, exact = false; qint64 end = 0; };
    static QList<Offer> parseOffers(const QByteArray &json);    // freesteamgames.now
    static QList<Offer> parseGiveaways(const QByteArray &json); // GamerPower
    static QList<Offer> joined(const QList<Offer> &first, const QList<Offer> &second);
    static QStringList linksIn(const QString &text); // as `ref`s
    static QString region();
    static QString money(double value, const QString &currency);
    static int minute; // ms

signals:
    void changed();
    void keyChanged();
    void message(const QString &text);
    void failed(const QString &text);
    void asked(const QString &tab); // a notification was clicked: "free" or "wishes"

private slots:
    void notificationClicked(uint id, const QString &action);

private:
    struct Wish
    {
        QString key, name, image, url, currency;
        bool steam = false;       // it's there because it's on Steam's wishlist
        bool named = false;       // its name and picture were asked for
        bool told = false;        // that it's cheap was said already, or was so from the start
        qint64 added = 0, asked = 0;
        QStringList on;           // where it's played, see lookPlaces()
        qint64 placed = 0, sought = 0; // when IGDB was asked, and Steam's store
        double retail = 0, keyshop = 0, retailLow = 0, keyshopLow = 0, target = 0;
        double before = 0; // what it cost the last time
    };
    using Answer = std::function<void(int status, const QByteArray &body)>;
    void lookByItself();
    void lookFree();
    void lookBundles(const QString &cursor, const QString &offset, int page, QJsonArray so_far);
    void lookPrices(bool now);
    void lookNames();
    // Which launchers games are for. One from Steam's store is for Steam at least; IGDB knows the
    // others, with the user's keys. GG.deals' prices don't say what they're for.
    void lookPlaces();
    void placeRest();
    void lookWishlist(bool loud);
    void take(const QStringList &keys, const QByteArray &body);
    void tellFree();
    void tellPrices();
    // GG.deals counts what's asked for: 100 games a minute and 1,000 an hour
    void gg(const QString &path, QList<std::pair<QString, QString>> query, int records, const Answer &done);
    void nextGg();
    void notify(const QString &tab, const QString &title, const QString &text);
    void save();
    void saveSoon();
    void start() { ++m_busy; touch(); }
    void finish() { --m_busy; saveSoon(); touch(); }
    void touch() { ++m_revision; emit changed(); }
    Wish *wish(const QString &key);
    double price(const Wish &w) const;
    double low(const Wish &w) const;
    static bool keyshops();
    bool cheap(const Wish &w) const;
    static QJsonObject write(const Offer &o);
    static Offer readOffer(const QJsonObject &o);
    // Which stores a game is owned at, by its plain name
    const QHash<QString, QStringList> &library() const;
    QStringList owned(const QString &name) const;

    const GameModel *m_games;
    Online *m_online;
    QString m_key, m_steam, m_region;
    bool m_checking = false, m_loaded = false, m_follow = false;
    int m_busy = 0, m_revision = 0;

    QList<Offer> m_free;
    QSet<QString> m_seen, m_hidden;
    bool m_seenAny = false;
    qint64 m_freed = 0;
    bool m_freeBusy = false;

    QJsonArray m_bundles;
    qint64 m_bundled = 0;
    bool m_bundlesBusy = false;

    QList<Wish> m_wishes;
    QSet<QString> m_unwanted; // taken off here, though they're on Steam's list
    qint64 m_priced = 0, m_wished = 0;
    int m_pricing = 0;
    int m_round = 0; // so answers for another region are dropped
    bool m_placing = false, m_naming = false, m_wishBusy = false, m_ggFailed = true; // the last one: it was said

    struct Ask { QString path; QList<std::pair<QString, QString>> query; int records; Answer done; int tries = 0; };
    QList<Ask> m_asks;
    bool m_asking = false;
    QList<std::pair<qint64, int>> m_used; // when, how many
    QElapsedTimer m_clock;
    QTimer m_ggTimer, m_saveTimer, m_timer;

    QHash<uint, QString> m_notified;
    mutable QHash<QString, QStringList> m_library;
    mutable qsizetype m_librarySize = -1;
};
