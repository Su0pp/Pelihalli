#pragma once

#include "game.h"
#include "modfiles.h"

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QSet>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>

class GameModel;
class Online;
class QNetworkReply;
class QProcess;

// Mods for games on this computer.
//
//   Thunderstore  says itself which games it has and how their mods are put together
//   GameBanana    has games of all kinds; where files go is worked out from them, or asked
//   mod.io        the same, with the user's key
//   Workshop      only shown: Steam downloads those
//
// Each mod is unpacked in ~/.local/share/pelihalli/mods/<game>/files and copied into the game's
// folder while it's on; see ModFiles. One game's changes are made one after the other.
class Mods : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool hasModio READ hasModio NOTIFY keysChanged)
    Q_PROPERTY(bool modioChecking READ modioChecking NOTIFY keysChanged)
public:
    Mods(const GameModel *games, Online *online, QObject *parent = nullptr);
    ~Mods() override;

    int revision() const { return m_revision; }
    bool hasModio() const { return !m_modioKey.isEmpty(); }
    bool modioChecking() const { return m_modioChecking; }
    bool busy() const { return !m_tasks.isEmpty() || !m_sharing.isEmpty(); }
    bool working(const QString &id) const { return m_tasks.contains(id); }

    // Whether a game can have any
    Q_INVOKABLE bool covers(const QString &id, int revision = 0) const;
    // { on, count, updates, step, progress, folder, options: what Steam has to be told, note,
    //   mods: [{ key, site, name, by, version, newest, icon, page, on, automatic, neededBy: [name] }],
    //   question: { kind: "file" | "place", title, options: [{ label, about }] },
    //   workshop: [{ name, icon, size, when, page }], profile, profiles: [{ id, name, count, active }],
    //   starts: whether Steam has to be told more than once, sharing, code: the last one made }
    Q_INVOKABLE QVariantMap state(const QString &id, int revision = 0) const;
    // A game's place on a site: { state: "" | "loading" | "ready" | "none" | "failed" | "key",
    //   id, name, note, page, candidates: [{ id, name }] }
    Q_INVOKABLE QVariantMap site(const QString &id, const QString &site, int revision = 0) const;
    // { state, more, items: [{ key, name, by, about, icon, page, downloads, likes, when, installed }] }
    Q_INVOKABLE QVariantMap results(const QString &id, const QString &site, int revision = 0) const;

    Q_INVOKABLE void open(const QString &id);
    Q_INVOKABLE void findSite(const QString &id, const QString &site, const QString &name = {});
    Q_INVOKABLE void chooseSite(const QString &id, const QString &site, const QString &there, const QString &name);
    // `sort` is "popular", "updated" or "new"
    Q_INVOKABLE void browse(const QString &id, const QString &site, const QString &text, const QString &sort, bool more = false);

    Q_INVOKABLE void install(const QString &id, const QString &key);
    Q_INVOKABLE void update(const QString &id, const QString &key = {}); // "" for all of them
    Q_INVOKABLE void remove(const QString &id, const QString &key);
    Q_INVOKABLE void setOn(const QString &id, const QString &key, bool on);
    Q_INVOKABLE void setAllOn(const QString &id, bool on); // off plays the game as it came
    // An archive or a single file of the user's own
    Q_INVOKABLE void installFile(const QString &id, const QString &path);

    // Each profile has its own mods, their versions and their settings. One is in the game at a time.
    Q_INVOKABLE void switchProfile(const QString &id, const QString &profile);
    Q_INVOKABLE void addProfile(const QString &id, const QString &name, bool copy); // and switches to it
    Q_INVOKABLE void renameProfile(const QString &id, const QString &name);         // the active one
    Q_INVOKABLE void removeProfile(const QString &id);                              // the same; another one takes over
    // r2modman's codes and files. Importing makes a new profile.
    Q_INVOKABLE void importCode(const QString &id, const QString &code);
    Q_INVOKABLE void importFile(const QString &id, const QString &path);
    Q_INVOKABLE void share(const QString &id, bool withSettings);

    // Newer versions for all games: [{ id, count, names }]
    Q_INVOKABLE QVariantList updates(int revision = 0) const;
    Q_INVOKABLE void checkAll();
    Q_INVOKABLE void updateAll(const QString &only = {});

    Q_INVOKABLE void answer(const QString &id, int option);
    Q_INVOKABLE void answerFolder(const QString &id, const QString &folder);
    Q_INVOKABLE void cancel(const QString &id);
    Q_INVOKABLE void repair(const QString &id); // puts missing files back
    Q_INVOKABLE void openFolder(const QString &id) const;
    // Tried out first. `path` is the address mod.io gives with the key; both empty remove it.
    Q_INVOKABLE void setModio(const QString &path, const QString &key);

    void afterPlay(const QString &id);
    // Libraries a game that Pelihalli starts with Proton has to be told about
    QStringList overrides(const QString &id) const;
    // What the mod loader has to be told when the game starts
    bool active(const QString &id) const; // any is switched on
    QStringList arguments(const QString &id) const;
    // For the tests: { name, mods: [{ name, version, on }] } of a r2modman profile
    static QVariantMap readExport(const QString &yaml);
    static QByteArray writeExport(const QVariantMap &profile);
    static QUrl modioAddress(const QString &typed); // what's typed or pasted, or invalid
    // What Steam has to be told, when that couldn't be set in the game's Windows folder
    QString steamOptions(const QString &id) const;

    // From the library, which knows these
    std::function<QString(const Game &)> gameFolder;
    std::function<bool(const Game &)> isWindows;
    std::function<bool(const QString &)> gameBusy; // being downloaded or updated

signals:
    void changed();
    void keysChanged();
    void message(const QString &text);
    void failed(const QString &text);

private:
    struct Mod
    {
        QString key, site, name, by, version, stamp, icon, page, newest;
        QStringList needs;  // keys
        QString strip, to;  // for files without instructions
        bool on = true, automatic = false, packed = false; // packed: put in place by the mod loader's rules
    };
    struct Profile { QString id, name; QList<Mod> mods; };
    struct Link { QString id, name; };
    struct Shelf
    {
        QList<Mod> mods; // of the active profile
        QHash<QString, Link> links;
        QString last;
        bool on = true;
        QString profile, name; // the active one; the first one's id is ""
        QList<Profile> others;
        QStringList start;     // what the mod loader that's in the game has to be told
        QString base;          // where in the game's folder it is
    };
    struct SiteState { QString state, note; QList<Link> candidates; };
    struct Item { QString key, name, by, about, icon, page; qint64 downloads = -1, likes = -1, when = 0; };
    struct Results { QString state, text, sort; QList<Item> items; int page = 0; bool more = false; int asked = 0; };
    struct Community { QString label, name, loader; QList<ModFiles::Rule> rules; QStringList leftOut, steam; QString base, data; };
    struct Loader { QString loader, root; };
    struct Fetch { Mod mod; QUrl url; QString file, md5; qint64 size = 0; bool fresh = true; };
    struct Option { QString label, about; Fetch fetch; ModFiles::Place place; };
    // Something being done for a game
    struct Task
    {
        QString game, title;   // the mod it was started for
        QString step = QStringLiteral("looking"); // "looking", "downloading", "unpacking", "asking" or "placing"
        QList<Fetch> list, done;
        QSet<QString> seen;    // packages looked up
        QStringList missing;
        int pending = 0;       // answers on their way
        double progress = 0;
        QString kind;          // of the question
        QList<Option> options;
        QPointer<QNetworkReply> reply;
        QPointer<QProcess> process;
        bool cancelled = false;
        QString said;          // for the message at the end
        QString profile;       // whose mods these are
        bool quiet = false;    // nobody's there to be asked
        QStringList unsure;    // mods somebody would have to be asked about
        // For a profile that's being imported
        bool import = false;
        QString name, settings;
        QHash<QString, QString> versions;
        QSet<QString> off;
        // For changing to another profile
        bool change = false;
        QString before, copyFrom, drop;
    };
    using TaskPtr = std::shared_ptr<Task>;

    QString folderOf(const QString &id) const; // where a game's mods are kept
    QString folderOf(const QString &id, const QString &profile) const;
    QString filesOf(const TaskPtr &task, const QString &key) const;
    static QList<Mod> readMods(const QJsonArray &json);
    static QJsonArray writeMods(const QList<Mod> &mods);
    static bool packed(const Mod &m) { return m.packed || m.site == QLatin1String("thunderstore"); }
    static QString packageName(const Mod &m); // "Author-Mod"
    bool isLoader(const Mod &m) const;
    Shelf &shelf(const QString &id);
    const Shelf *known(const QString &id) const;
    void save(const QString &id);
    void touch() { ++m_revision; emit changed(); }
    bool usable(const QString &id); // says why not

    void withSchema(const std::function<void()> &done);
    void readSchema(const QByteArray &json);
    const Community *communityOf(const QString &id) const;
    void json(const QUrl &url, const std::function<void(int, const QJsonDocument &)> &done, int tries = 4);
    QUrl modio(const QString &path, QList<std::pair<QString, QString>> query = {}) const;
    void readWorkshop(const QString &id);
    void check(const QString &id); // for newer versions

    bool idle(const QString &id) const; // not running and nothing going on
    void choose(const TaskPtr &task, const QString &kind, const QList<Option> &options);
    void done(const TaskPtr &task); // one of its answers came
    TaskPtr begin(const QString &id, const QString &title);
    void look(const TaskPtr &task, const QString &key, bool automatic);
    void lookThunderstore(const TaskPtr &task, const QString &key, bool automatic);
    void lookGameBanana(const TaskPtr &task, const QString &key);
    void lookModio(const TaskPtr &task, const QString &key);
    void looked(const TaskPtr &task);
    void next(const TaskPtr &task);
    void unpack(const TaskPtr &task, const QString &archive);
    void unpacked(const TaskPtr &task);
    void settle(const TaskPtr &task); // into the shelf and the game
    void apply(const TaskPtr &task);
    void change(const TaskPtr &task, const QString &to); // of the profile
    void readImport(const TaskPtr &task, const QString &archive);
    void run(const TaskPtr &task, const QStringList &command, const std::function<void(bool)> &done);
    QString freeName(const QString &id, const QString &name) const;
    const QStringList &withMods() const;
    void nextUpdate();
    void end(const TaskPtr &task, const QString &error);
    void tellWine(const QString &id);
    QString registryOf(const Game &game) const;

    const GameModel *m_games;
    Online *m_online;
    QHash<QString, Shelf> m_shelves;
    QHash<QString, SiteState> m_sites;  // "<site> <game>"
    QHash<QString, Results> m_results;  // the same
    QHash<QString, QVariantList> m_workshop;
    QHash<QString, TaskPtr> m_tasks;
    QHash<QString, qint64> m_checked;
    mutable QStringList m_withMods;     // games that have some, once looked up
    mutable bool m_listed = false;
    QStringList m_queue;                // games whose mods are to be updated
    QSet<QString> m_sharing;
    QHash<QString, QString> m_codes;
    QSet<QString> m_missing;            // games that lost files of their mods
    // Worked out once, as the interface asks often. Cleared when a game's mods open or change.
    mutable QHash<QString, bool> m_wine;
    mutable QHash<QString, QString> m_options;
    QList<Community> m_communities;
    QHash<QString, Loader> m_loaders;   // "author-package", in lower case
    QList<std::function<void()>> m_waiting;
    bool m_schemaBusy = false;
    QString m_modioPath, m_modioKey;
    bool m_modioChecking = false;
    int m_revision = 0;
    QNetworkAccessManager m_net;
};
