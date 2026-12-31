#pragma once

#include "direct.h"
#include "game.h"

#include <QDateTime>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QProcess>
#include <QQmlEngine>
#include <QSet>
#include <QStringList>
#include <QVariantMap>

#include <functional>
#include <memory>

class GameModel;

// The stores: signing in, listing what you own, installing, updating and starting. For Epic Games
// and GOG that's here; itch.io and Humble Bundle only give out files, which direct.h takes care of.
//
// Two programs do the talking to the first two: Legendary for Epic and gogdl for GOG, both
// from the people around the Heroic launcher. Pelihalli fetches them from their releases the
// first time a store is used and checks them against the published checksum. You sign in on
// the store's own page in your browser and bring back a one-time code, so Pelihalli never
// sees a password. What the programs keep about the account is in ~/.config/pelihalli/<store>,
// a folder only you can open.
class Stores : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    // store → { state: "out" | "working" | "in", name, listing }
    Q_PROPERTY(QVariantMap accounts READ accounts NOTIFY accountsChanged)
    // game id → { action: "install" | "update" | "repair" | "import" | "uninstall", step: "waiting" | "preparing" |
    //             "pausing" | "paused" | "downloading" | "checking" | "finishing" | "stopping", progress: 0–1, left,
    //             speed, peak, disk (bytes a second), done, total (bytes to download, 0 unknown) }
    Q_PROPERTY(QVariantMap jobs READ jobs NOTIFY jobsChanged)
    // The same jobs in order, the one being worked on first
    Q_PROPERTY(QStringList queue READ queue NOTIFY jobsChanged)
    // What finished lately, newest first: [{ id, name, action, when, error, size }]
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    // For the install window: { id, platform, state: "loading" | "ready" | "failed", error,
    //                           download, disk, dlc: [names], languages: [{ label, value }] }
    Q_PROPERTY(QVariantMap offer READ offer NOTIFY offerChanged)

public:
    explicit Stores(const GameModel *games, QObject *parent = nullptr);
    ~Stores() override;

    QVariantMap accounts() const;
    QVariantMap jobs() const;
    QStringList queue() const;
    QVariantList history() const { return m_history; }
    QVariantMap offer() const { return m_offer; }

    // Opens the store's sign-in page and gets its program ready meanwhile.
    Q_INVOKABLE void openSignIn(const QString &store);
    // Signs in with what was copied from the page: the code, the address or the whole text.
    // False when there's no code in it.
    Q_INVOKABLE bool signIn(const QString &store, const QString &text);
    // The same with the clipboard, but only when it holds exactly what that page gives.
    Q_INVOKABLE bool signInFromClipboard(const QString &store);
    Q_INVOKABLE void signOut(const QString &store);
    // Lists the account's games. With `quiet` only failures that matter are reported.
    Q_INVOKABLE void refresh(const QString &store, bool quiet = false);
    // What's on disk, without asking the stores.
    void scan();

    // What can be started in an installed game's folder, best first, for the stores that don't say:
    // [{ label, value }], and which one it is ("" for the first)
    Q_INVOKABLE QVariantList programs(const QString &id) const;
    Q_INVOKABLE QString program(const QString &id) const;
    Q_INVOKABLE void setProgram(const QString &id, const QString &value);

    // Sizes and choices for the install window, into `offer`. For itch.io and Humble Bundle the
    // languages are the files there are to choose from.
    Q_INVOKABLE void ask(const QString &id, const QString &platform, const QString &language = {});
    Q_INVOKABLE void install(const QString &id, const QString &folder, const QString &platform, const QString &language, bool dlc);
    Q_INVOKABLE void resume(const QString &id); // an unfinished download, the way it was chosen
    Q_INVOKABLE void update(const QString &id);
    Q_INVOKABLE void repair(const QString &id);
    Q_INVOKABLE void uninstall(const QString &id); // also what an unfinished download left
    Q_INVOKABLE void cancel(const QString &id);
    Q_INVOKABLE void updateAll();
    Q_INVOKABLE void next(const QString &id); // puts a waiting job right after the current one
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE void forget(const QString &id); // one line of it
    // Takes over a game that's already on the disk, from wherever it was installed: the folder with
    // the game in it. The first asks the store's program (Epic) or the files (GOG) what's there.
    Q_INVOKABLE void importFolder(const QString &id, const QString &folder);
    // From Heroic or Legendary itself, with everything it knows about the installation. `config` is
    // Legendary's folder, or gogdl's. False when it can't; `error` says why.
    bool adoptEpic(const QString &id, const QString &config, QString *error);
    bool adoptGog(const QString &id, const QString &folder, const QString &config, const QString &language, bool dlc, QString *error);
    // Notes that an installed game's folder is somewhere else now. Returns "" or what went wrong;
    // `later` when it has to be tried again in a moment.
    QString relocate(const QString &id, const QString &from, const QString &to, bool *later);
    std::function<bool(const QString &id)> held; // whether a game is being moved
    // Called before a game's folder goes, for the saves that may be in it
    std::function<void(const QString &id)> beforeRemoving;
    bool busy(const QString &id) const;
    // Whether downloads have to wait now. Uninstalling and looking at files don't.
    std::function<bool()> waits;
    void look(); // pauses what's running, or goes on, whichever it says now
    Q_INVOKABLE static double freeSpace(const QString &folder);
    Q_INVOKABLE static QString defaultFolder();

    // Everything needed to start an installed game.
    struct Step
    {
        QStringList command;
        QString workdir;
        QString once;     // a name of its own for it, when it doesn't belong to a version of the game
        QString file, to; // copied to a place on the Windows drive first
    };
    struct Launch
    {
        QStringList command; // the program first; Windows programs still need Proton in front
        QString workdir;
        QHash<QString, QString> env;
        QList<Step> setup;   // Windows programs to run once in a new prefix, before the first start
        QString setupKey;    // changes when the setup has to run again
        bool again = false;  // the set-up brings the game, so what to start is looked up after it
        QDateTime made = QDateTime::currentDateTime(); // Epic's pass for starting only lasts minutes
    };
    void prepare(const QString &id, const std::function<void(const Launch &launch, const QString &error)> &done);

    // Public for the tests
    struct Progress { double part = -1, speed = -1; int left = -1; double disk = -1, done = -1, total = -1; }; // speeds in MiB/s, sizes in MiB
    static QString nameOf(const QString &store);
    static QString codeIn(const QString &store, const QString &text, bool strict = false);
    static QList<Game> parseEpic(const QByteArray &json, bool *ok);
    static void applyEpicInstalled(QList<Game> &games, const QByteArray &installedJson);
    static Game parseGog(const QByteArray &json, const QString &id); // no id when it isn't a game
    static Progress parseProgress(const QString &line);
    static Launch epicLaunch(const QByteArray &json, QString *error);
    static Launch gogLaunch(const Game &game, const QByteArray &manifest, const QByteArray &redist, const QString &redistDir, const QString &supportDir, QString *error);
    static QString findPath(const QString &base, QString relative); // Windows paths don't mind upper and lower case
    static QString dataFolder(const QString &name);
    static QString configFolder(const QString &store); // only its owner may look inside
    static QString gogBuild(const QString &folder, const QString &app); // which version is in a folder
    static bool safeToDelete(const QString &path);
    static QStringList splitArguments(const QString &line);
    static QString lastError(const QString &output); // what a program said went wrong, without addresses

signals:
    void accountsChanged();
    void jobsChanged();
    void historyChanged();
    void offerChanged();
    // The account's whole list: ids of all games, and the ones there's something new to say about
    void listed(const QString &store, const QSet<QString> &ids, const QList<Game> &games);
    void edited(const Game &game);
    void message(const QString &text);
    void failed(const QString &text);

private:
    friend class Saves; // which talk to the same programs
    friend class Achievements;
    friend class Galaxy;
    struct Result { int code = -1; QByteArray out; QString err; };
    struct Account { QString name; bool working = false, listing = false; };
    struct Job
    {
        QString id, action, step = QStringLiteral("waiting");
        QStringList arguments;
        double progress = 0, speed = 0, peak = 0, disk = 0; // MiB a second
        double done = 0, total = 0, before = 0;             // MiB; `before` is of parts already finished
        int left = -1;
        QPointer<QProcess> process;
        bool cancelled = false;
        bool pausing = false; // its program is being stopped, to go on later
        double carried = 0;   // of `before`: from before the last pause, unless the program counts it as well
        bool told = false;    // it said how much there is since then
        bool relayed = false; // its connections can be slowed down
        bool downloads() const { return action != QLatin1String("uninstall") && action != QLatin1String("import"); }
        bool resting() const { return step == QLatin1String("waiting") || step == QLatin1String("paused"); }
        Direct::File file; // what was installed
    };
    using Lines = std::function<void(const QString &)>;
    using Done = std::function<void(const Result &)>;
    using Json = std::function<void(int status, const QByteArray &body)>;

    static QString address(const QString &service, const QString &path);
    bool signedIn(const QString &store) const { return !m_accounts.value(store).name.isEmpty(); }
    void readAccounts();
    void web(const QUrl &url, const Json &done, const QByteArray &token = {});

    // The programs
    void tool(const QString &store, const std::function<void(const QString &path)> &done);
    void toolReady(const QString &store, const QString &path);
    void run(const QString &store, const QStringList &arguments, const Done &done, const Lines &line = {}, QPointer<QProcess> *process = nullptr);
    static void killAll(QProcess *process);
    static void interrupt(QProcess *process, const QString &store);

    void listEpic(bool quiet);
    void listGog(bool quiet);
    void gogToken(const std::function<void(const QByteArray &token, const QString &user)> &done);
    void gogPage(const QString &user, const QByteArray &token, const QString &page, const std::shared_ptr<QStringList> &ids, const std::function<void(bool)> &done);
    // Looks up what GOG's list only has as numbers, a few at a time. `missing` counts the ones
    // to ask about again another day.
    struct Lookup
    {
        QStringList left, others;
        QList<Game> found;
        int open = 0, missing = 0;
        std::function<void(const QList<Game> &found, int missing)> done;
    };
    void gogDetails(const std::shared_ptr<Lookup> &lookup);
    void listDirect(const QString &store, bool quiet);
    void directUpdate(const QString &id, bool adopt);
    void askDirect(const Game &game, const QString &platform, const QString &file, const std::function<void(const QVariantMap &)> &answer);
    void installDirect(const std::shared_ptr<Job> &job, const Game &game);
    Launch directLaunch(const Game &game, QString *error) const;
    void gogUpdates(const QByteArray &token);
    void umuId(const QString &id);

    void add(const QString &id, const QString &action, const QStringList &arguments);
    void next();
    void suspend(const std::shared_ptr<Job> &job);
    void suspended(const std::shared_ptr<Job> &job);
    void finish(const std::shared_ptr<Job> &job, const QString &error);
    void gogExtras(const std::shared_ptr<Job> &job); // what a Windows game needs besides itself
    void removeFolder(const QString &path);
    void saveHistory();
    void remember(const Job &job, const QString &name, const QString &error);
    void edit(const QString &id, const std::function<void(Game &)> &change);

    const GameModel *m_games;
    QNetworkAccessManager m_net;
    Direct m_direct;
    QHash<QString, Account> m_accounts;
    QHash<QString, QList<std::function<void(const QString &)>>> m_wanted; // waiting for a program to arrive
    QList<QPointer<QProcess>> m_running;
    QList<std::shared_ptr<Job>> m_jobs; // the first is being worked on
    QVariantList m_history;
    QVariantMap m_offer;
    int m_asked = 0;
};

// JSON kept in Game::details
inline QJsonObject detailsOf(const Game &g) { return QJsonDocument::fromJson(g.details).object(); }
