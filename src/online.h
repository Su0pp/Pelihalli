#pragma once

#include "game.h"

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QVariantList>

#include <functional>

class Database;
class GameModel;
class QNetworkReply;

// Game info and pictures from the internet.
//
//  Steam's store   info and official pictures, for Steam games and for own games that are
//                  also sold there; needs no key
//  SteamGridDB     pictures made by its users, to choose from; needs the user's key
//  RetroArch's     covers of console games; needs no key
//  IGDB            info for games Steam doesn't have; needs the user's Twitch app keys
//
// Info is kept in the library file and pictures in ~/.local/share/pelihalli/art, so each
// game is only looked up once. Nothing is asked while the setting is off.
class Online : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool hasGridKey READ hasGridKey NOTIFY keysChanged)
    Q_PROPERTY(bool hasIgdbKeys READ hasIgdbKeys NOTIFY keysChanged)
    // Goes up when any game's info changes, for bindings that call info()
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    // { state: "" | "loading" | "ready" | "failed", list: [{ name, about, source, ref, thumb }] }
    Q_PROPERTY(QVariantMap matches READ matches NOTIFY matchesChanged)
    // Games on SteamGridDB with a name like the one searched for:
    // { state, list: [{ id, name, about }] }
    Q_PROPERTY(QVariantMap gridGames READ gridGames NOTIFY gridGamesChanged)
    // { state, kind, more, list: [{ url, thumb, about }] }
    Q_PROPERTY(QVariantMap pictures READ pictures NOTIFY picturesChanged)

public:
    Online(Database *db, const GameModel *games, QObject *parent = nullptr);

    void load(); // once the library file is open

    bool hasGridKey() const { return !m_gridKey.isEmpty(); }
    bool hasIgdbKeys() const { return !m_igdbId.isEmpty(); }
    int revision() const { return m_revision; }
    QVariantMap matches() const { return m_matches; }
    QVariantMap gridGames() const { return m_gridGames; }
    QVariantMap pictures() const { return m_pictures; }

    // What's known about a game: { state: "" | "loading" | "ready" | "none" | "failed", match,
    // name, description, developers, publishers, released, genres, score, source, url,
    // screenshots: [{ thumb, full }], needs: see Specs::parse }
    Q_INVOKABLE QVariantMap info(const QString &id, int revision = 0) const;
    // Looks a game up when that hasn't been done (or was long ago), with the pictures it lacks.
    Q_INVOKABLE void open(const QString &id);
    // Covers for every game without one, and info for own games.
    void fillIn();
    // What a game is, in a few words: "RPG", "Story Rich". From Steam's players when it's sold
    // there, otherwise the genres from wherever its info came.
    QStringList tags(const QString &id) const;
    void forget(const QString &id); // a removed game's info and pictures

    // Choosing by hand which game an own one is. `ref` is "steam:<id>", "igdb:<id>" or "none".
    Q_INVOKABLE void searchMatches(const QString &text);
    Q_INVOKABLE void setMatch(const QString &id, const QString &ref);

    // Which of SteamGridDB's games to show pictures of. An empty `gridId` finds it by itself again.
    Q_INVOKABLE void searchGridGames(const QString &text);
    Q_INVOKABLE void setGridGame(const QString &id, const QString &gridId, const QString &name);

    // Choosing a picture. `kind` is "cover", "hero" or "logo".
    Q_INVOKABLE void searchPictures(const QString &id, const QString &kind, bool more = false);
    Q_INVOKABLE void usePicture(const QString &id, const QString &kind, const QString &url);
    Q_INVOKABLE void useFile(const QString &id, const QString &kind, const QString &path);
    Q_INVOKABLE void resetPicture(const QString &id, const QString &kind);

    // Keys are tried out before they're kept. Empty removes them.
    Q_INVOKABLE void setGridKey(const QString &key);
    Q_INVOKABLE void setIgdbKeys(const QString &clientId, const QString &secret);

    // For Compat, which asks other places the same way
    using Answer = std::function<void(int status, const QByteArray &body)>; // status 0: not reached
    static bool enabled();
    static QString address(const QString &service, const QString &path);
    void get(const QUrl &url, const Answer &done, const QByteArray &bearer = {});
    // What some of Steam's apps are called, and a wide picture of each; for up to 50 at once
    struct App { QString name, header; };
    void apps(const QStringList &appIds, const std::function<void(bool reached, const QHash<QString, App> &)> &done);
    // Which stores games are on, by IGDB; `where` chooses them
    struct Place { QString name, slug; QStringList steam, stores; };
    void places(const QByteArray &where, const std::function<void(bool reached, const QList<Place> &)> &done);
    static QList<Place> parsePlaces(const QByteArray &json);
    // The app with that very name in Steam's store, or ""; after everything that's more urgent
    void findOnSteam(const QString &name, const std::function<void(bool reached, const QString &appId)> &done);
    // Any question to IGDB; the answer is 401 without keys
    void igdb(const QString &endpoint, const QByteArray &query, const Answer &done);
    static QString searchName(const Game &game);
    QString steamIdOf(const QString &id) const; // the app a game is on Steam, or ""

    // Public for the tests
    static QString plainName(const QString &name); // for comparing: "Portal™ 2" → "portal2"
    static QJsonObject parseSteam(const QByteArray &json, const QString &appId);
    static QJsonObject parseIgdb(const QJsonObject &game);
    static QImage portrait(const QImage &box); // a box of any shape as a cover
    // Names of covers by the title in them, and the one that's for the game in `file`
    using Boxes = QHash<QString, QStringList>;
    static Boxes boxes(const QStringList &names);
    static QString boxName(const Boxes &boxes, const QString &file);
    static int richness(const QJsonObject &info);

signals:
    void filling(); // what's missing is being looked up
    void keysChanged();
    void revisionChanged();
    void matchesChanged();
    void picturesChanged();
    void gridGamesChanged();
    void gridGameChosen(const QString &id, const QString &gridId, const QString &name);
    // What Steam's store says some apps are: "game", "music" or something else
    void tagsChanged();
    void typesReady(const QHash<QString, QString> &types); // id → type
    // A picture was saved; `chosen` when picked by hand. An empty path clears it.
    void pictureReady(const QString &id, const QString &kind, const QString &path, bool chosen);
    void message(const QString &text);
    void failed(const QString &text);

private:
    // Info as it's kept in the library's file, read when it's asked for: that's for a few of all games
    class Kept
    {
    public:
        Kept() = default;
        Kept(const QJsonObject &o) : m_json(o) {}
        explicit Kept(const QByteArray &raw) : m_raw(raw) {}
        const QJsonObject &get() const;
        QJsonObject &edit() { get(); return m_json; }
        bool isEmpty() const { return m_raw.isEmpty() && m_json.isEmpty(); }

    private:
        mutable QByteArray m_raw;
        mutable QJsonObject m_json;
    };
    struct Entry { QString state, match; Kept json; qint64 fetched = 0; bool chosen = false; };

    void store(const QUrl &url, const Answer &done); // spaced out, newest first
    void nextStore();
    void igdbToken(const std::function<void(bool)> &done);

    void look(const QString &id, const QString &match);
    void lookSteam(const QString &id, const QString &appId);
    void lookIgdb(const QString &id, const QByteArray &where);
    // `match` is empty when there's no such game; `reached` tells that from not getting an answer
    using Found = std::function<void(bool reached, const QJsonObject &info, const QString &match)>;
    void fetchSteam(const QString &appId, const Found &done);
    void fetchIgdb(const QByteArray &where, const Found &done);
    void askNeeds(const QString &id); // what the game needs, for info that's from elsewhere or older
    void igdbPictures(const QString &id, const QJsonObject &info);
    void guess(const QString &id, const QString &name);
    void settle(const QString &id, const QString &state, const QJsonObject &json = {}, const QString &match = {});
    void changed() { ++m_revision; emit revisionChanged(); }

    // Steam's own pictures: app id → { cover, hero, logo } addresses
    void fetchTags();
    void askTags(const QHash<QString, QStringList> &apps);
    void saveTags(const QHash<QString, QStringList> &tags);
    static QUrl browse(const QStringList &appIds, bool assets); // Steam's store, many apps at once
    void assets(const QStringList &appIds, const std::function<void(const QHash<QString, QHash<QString, QString>> &)> &done);
    void missingPictures(const QString &id, const QString &appId, const QStringList &kinds);
    void gridPictures(const QString &id, const QString &kind, int page, const std::function<void(int status, const QJsonObject &)> &done);
    // What the game's own store has: Epic and GOG games come with addresses of pictures
    static QString storePicture(const Game &game, const QString &kind);
    static QJsonObject storeInfo(const Game &game);
    // For console games: SteamGridDB when there's a key, then RetroArch's covers, then IGDB's
    void consoleCover(const QString &id);
    void boxCover(const QString &id, int list = 0);
    void boxNames(const QString &console, const QString &called, const std::function<void(const Boxes &)> &done);
    void firstFromGrid(const QString &id, const QString &kind);
    void download(const QString &id, const QString &kind, const QString &url, bool chosen, bool box = false);
    void nextDownload();
    bool keep(const QString &id, const QString &kind, const QByteArray &data, const QString &from, bool chosen);
    static QString folderOf(const QString &id);

    Database *m_db;
    const GameModel *m_games;
    QNetworkAccessManager m_net;
    QHash<QString, Entry> m_info;
    QSet<QString> m_asked;  // Steam apps whose type was asked for
    QSet<QString> m_needsAsked;
    QSet<QString> m_tried;  // covers asked for since the start
    int m_revision = 0;
    QString m_gridKey, m_igdbId, m_igdbSecret, m_token;
    qint64 m_tokenUntil = 0;

    struct Call { QUrl url; Answer done; };
    QList<Call> m_store;
    QTimer m_storeTimer;

    QHash<QString, QStringList> m_tags; // by game
    QHash<qint64, QString> m_tagNames;  // Steam's own numbers for them
    QSet<QString> m_tagsAsked;
    QHash<QString, QStringList> m_tagApps; // app → games, found by name and not asked about yet
    QTimer m_tagTimer;
    bool m_tagsBusy = false;
    QElapsedTimer m_lastStore;

    QHash<QString, Boxes> m_boxes; // by console
    QHash<QString, QList<std::function<void(const Boxes &)>>> m_boxesAsked;

    struct Download { QString id, kind, url; bool chosen, box; };
    QList<Download> m_downloads;
    int m_downloading = 0;

    QVariantMap m_matches, m_pictures, m_gridGames;
    int m_gridSearch = 0;
    int m_matchSearch = 0, m_pictureSearch = 0; // so late answers to an older search are dropped
    int m_picturePage = 0;
};
