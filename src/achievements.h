#pragma once

#include "game.h"

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class GameModel;
class Online;
class Stores;
struct Vdf;

// What was achieved in games. Every platform keeps its own:
//   Steam         files in its folder, for games played here, and the Web API with the user's key
//   Epic, GOG     the account, through the programs that are signed in to it
//   PlayStation 3 RPCS3's trophy folders
//   other consoles RetroAchievements, with the user's name and key
// Lists are kept in ~/.local/share/pelihalli/achievements and refreshed when a game's page opens
// and after it was played.
class Achievements : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QString retroUser READ retroUser NOTIFY retroChanged) // "" when not set up
    Q_PROPERTY(bool retroChecking READ retroChecking NOTIFY retroChanged)
public:
    struct Item
    {
        QString key, name, text, icon, grey; // pictures: an address, or a path on this computer
        bool hidden = false, done = false;
        qint64 when = 0;     // 0: not known
        double rarity = -1;  // percent of players who have it
        QString worth;       // "25 XP", "10 points", "Gold"
        bool operator==(const Item &) const = default;
    };
    struct List
    {
        QString state;       // "loading", "ready", "none" or "failed"
        QString from, note, ref;
        qint64 fetched = 0;
        QList<Item> items;
        int done() const;
    };

    Achievements(const GameModel *games, Online *online, Stores *stores, QObject *parent = nullptr);

    int revision() const { return m_revision; }
    QString retroUser() const { return m_retroUser; }
    bool retroChecking() const { return m_retroChecking; }
    // Which Steam to read, once that's known
    void setSteam(const QString &root, const QString &account, const QString &id64, const QString &key);

    // { state, from, note, busy, done, total, items: [{ name, text, icon, hidden, done, when, rarity, worth }] },
    // the newest first, then the ones most players have
    Q_INVOKABLE QVariantMap of(const QString &id, int revision = 0) const;
    // Shows what's known and looks for news
    Q_INVOKABLE void open(const QString &id);
    Q_INVOKABLE void refresh(const QString &id);
    void afterPlay(const QString &id);
    // One that was earned just now. False when it was known already.
    bool unlocked(const QString &id, const QString &from, Item &item);
    // Everything that was earned in a span of time, and the games whose last one was in it
    struct Earned { QString id; Item item; };
    QList<Earned> earned(qint64 from, qint64 to) const;
    QHash<QString, qint64> completed(qint64 from, qint64 to) const; // game → when
    // Over all games: [{ id, game, name, text, icon, when, rarity }] and { done, total, games, complete }
    Q_INVOKABLE QVariantList newest(int count, int revision = 0) const;
    Q_INVOKABLE QVariantMap totals(int revision = 0) const;
    // Checks them with RetroAchievements first. Empty ones remove what's saved.
    Q_INVOKABLE void setRetro(const QString &user, const QString &key);

    // Public for the tests
    static List steamFiles(const Vdf &schema, const Vdf &stats, const QString &app);
    static List trophies(const QString &folder); // of RPCS3
    static QString trophyFolder(const Game &game);
    static QString romHash(const QString &file, const QString &console);
    static int retroConsole(const QString &console); // its number there, 0 when it has none

signals:
    void changed();
    void retroChanged();
    void message(const QString &text);
    void failed(const QString &text);

private:
    using Finish = std::function<void(List)>;
    using Object = std::function<void(int status, const QJsonDocument &)>;

    void fetch(const QString &id, bool played);
    void finish(const QString &id, List list, bool played);
    void show(const QString &id, const List &list);
    void fetchSteam(const Game &game, const Finish &done);
    void rarities(const QString &app, List list, const Finish &done);
    void fetchEpic(const Game &game, const Finish &done);
    void fetchGog(const Game &game, const Finish &done);
    void gogClient(const Game &game, const std::function<void(const QString &id, const QString &secret)> &done);
    void fetchRetro(const Game &game, const QString &known, const Finish &done);
    void retroList(int console, const std::function<void(const QJsonArray &, const QString &problem)> &done);
    void retroProgress(const QString &ref, const Finish &done);
    void json(const QUrl &url, const Object &done);
    void tell();
    void gather(); // reads everything on disk, once
    static List load(const QString &id);
    static void save(const QString &id, const List &list);

    const GameModel *m_games;
    Online *m_online;
    Stores *m_stores;
    QString m_root, m_account, m_id64, m_key;
    QString m_retroUser, m_retroKey;
    bool m_retroChecking = false, m_gathered = false;
    QHash<QString, List> m_lists;
    QSet<QString> m_busy;
    int m_revision = 0;
};
