#pragma once

#include "achievements.h"
#include "collections.h"
#include "beats.h"
#include "compat.h"
#include "news.h"
#include "pace.h"
#include "database.h"
#include "deals.h"
#include "gamedisplay.h"
#include "archive.h"
#include "backups.h"
#include "emulators.h"
#include "shortcuts.h"
#include "stats.h"
#include "extras.h"
#include "batteries.h"
#include "captures.h"
#include "galaxy.h"
#include "game.h"
#include "gamemode.h"
#include "hotkey.h"
#include "media.h"
#include "notes.h"
#include "online.h"
#include "performance.h"
#include "recorder.h"
#include "processes.h"
#include "importer.h"
#include "launchers.h"
#include "mods.h"
#include "specs.h"
#include "storage.h"
#include "saves.h"
#include "steam.h"
#include "steamlines.h"
#include "minecraft.h"
#include "reports.h"
#include "layouts.h"
#include "stores.h"
#include "volume.h"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QHash>
#include <QNetworkAccessManager>
#include <QProcessEnvironment>
#include <QQmlEngine>
#include <QSettings>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QTimer>

#include <functional>

// Every game Pelihalli knows, as rows for QML. Rows are added, changed and removed one at
// a time and never reset, so the focused card keeps its focus while a scan comes in.
class GameModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS
public:
    enum Role {
        IdRole = Qt::UserRole + 1, SourceRole, NameRole, InstalledRole, SizeRole, CoverRole, HeroRole, LogoRole,
        PlaytimeRole, LastPlayedRole, AddedRole, FavoriteRole, HiddenRole, StateRole, KindRole,
        GoneRole, UpdateRole, CopiesRole, StatusRole
    };

    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_games.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    const QList<Game> &games() const { return m_games; }
    const Game *find(const QString &id) const;
    void put(const Game &game);
    void remove(const QString &id);
    // "" (not running), "starting" or "running"
    QString state(const QString &id) const { return m_states.value(id); }
    void setState(const QString &id, const QString &state);

    // Copies of one game from different stores. Only the first of them, its lead, is shown, with
    // the playtime of all. Alone in the list when there's no other.
    QStringList copies(const QString &id) const;
    // Two versions of one game that aren't shown as one have something added to tell them apart
    QString nameOf(const Game &game) const;
    // The copy to show and play: the one chosen by hand, or else an installed one
    QString lead(const QString &id) const;
    bool alone(const QString &id) const { return !group(id); } // quicker than looking at copies()
    // Whether same-named games of different stores are taken together by themselves
    bool merging() const { return m_merging; }
    void setMerging(bool on);
    // What was set for any of the copies
    QString status(const QString &id) const;
    // How long it takes, in seconds, by what's known of any copy; 0 when nothing is
    qint64 beat(const QString &id) const;
    void setBeats(const QHash<QString, qint64> &beats);
    // The picture to show: one chosen by hand for any of the copies counts for all
    QString art(const Game &game, QStringView kind) const;

private:
    QString keyOf(const Game &game) const;
    const QStringList *group(const QString &id) const; // null when it's the only copy
    void join(const Game &game);
    void leave(const QString &id);
    void tell(const QString &key, const QString &except);

    QList<Game> m_games;
    QHash<QString, qsizetype> m_rows;
    QHash<QString, QString> m_keys;       // id → the key of its group
    QHash<QString, QString> m_sets;       // emulated games: id → what its other versions have too
    QHash<QString, int> m_versions;       // and how many there are
    QHash<QString, QStringList> m_groups; // key → ids
    bool m_merging = true;
    QHash<QString, QString> m_states;
    QHash<QString, qint64> m_beats;
};

// What the library page shows: one view of the games, filtered and sorted.
class GameFilter : public QSortFilterProxyModel
{
    Q_OBJECT
    QML_ELEMENT
    // "all", "installed" or "favorites"
    Q_PROPERTY(QString view MEMBER m_view WRITE setView NOTIFY changed)
    // "", "own", or any other source, with "rom:<console>" for one console's games
    Q_PROPERTY(QString source MEMBER m_source WRITE setSource NOTIFY changed)
    // "game", "soundtrack" or "tool"; "" for all
    Q_PROPERTY(QString kind MEMBER m_kind WRITE setKind NOTIFY changed)
    Q_PROPERTY(QString search MEMBER m_search WRITE setSearch NOTIFY changed)
    // "recent", "name", "playtime", "added" or "length" (the shortest first)
    Q_PROPERTY(QString order MEMBER m_order WRITE setOrder NOTIFY changed)
    Q_PROPERTY(bool showHidden MEMBER m_showHidden WRITE setShowHidden NOTIFY changed)
    // With `limited`, only the games in `within`
    Q_PROPERTY(bool limited MEMBER m_limited WRITE setLimited NOTIFY changed)
    Q_PROPERTY(QStringList within READ within WRITE setWithin NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    explicit GameFilter(QObject *parent = nullptr);
    void setView(const QString &v);
    void setSource(const QString &v);
    void setKind(const QString &v);
    void setSearch(const QString &v);
    void setOrder(const QString &v);
    void setShowHidden(bool v);
    void setLimited(bool v);
    void setWithin(const QStringList &v);
    QStringList within() const { return m_within.values(); }
    int count() const { return rowCount(); }
    Q_INVOKABLE QString idAt(int row) const;
    Q_INVOKABLE int rowOf(const QString &id) const;

signals:
    void changed();
    void countChanged();

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;
    bool lessThan(const QModelIndex &a, const QModelIndex &b) const override;

private:
    template <typename T> void set(T &member, const T &value);
    QString m_view = QStringLiteral("all"), m_source, m_kind = QStringLiteral("game"), m_search, m_order = QStringLiteral("recent");
    bool m_showHidden = false, m_limited = false;
    QSet<QString> m_within;
};

// The library: scans Steam, keeps the database, starts games and measures playtime.
class Library : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(GameModel *games READ games CONSTANT)
    Q_PROPERTY(Online *online READ online CONSTANT)
    Q_PROPERTY(Stores *stores READ stores CONSTANT)
    Q_PROPERTY(Saves *saves READ saves CONSTANT)
    Q_PROPERTY(Launchers *launchers READ launchers CONSTANT)
    Q_PROPERTY(Collections *collections READ collections CONSTANT)
    Q_PROPERTY(Emulators *emulators READ emulators CONSTANT)
    Q_PROPERTY(Backups *backups READ backups CONSTANT)
    Q_PROPERTY(Shortcuts *shortcuts READ shortcuts CONSTANT)
    Q_PROPERTY(Stats *stats READ stats CONSTANT)
    Q_PROPERTY(Achievements *achievements READ achievements CONSTANT)
    Q_PROPERTY(Mods *mods READ mods CONSTANT)
    Q_PROPERTY(Storage *storage READ storage CONSTANT)
    Q_PROPERTY(Captures *captures READ captures CONSTANT)
    Q_PROPERTY(Deals *deals READ deals CONSTANT)
    Q_PROPERTY(GameDisplay *display READ display CONSTANT)
    Q_PROPERTY(Media *media READ media CONSTANT)
    Q_PROPERTY(Volume *volume READ volume CONSTANT)
    Q_PROPERTY(Hotkey *hotkey READ hotkey CONSTANT)
    Q_PROPERTY(Notes *notes READ notes CONSTANT)
    Q_PROPERTY(Recorder *recorder READ recorder CONSTANT)
    Q_PROPERTY(Performance *performance READ performance CONSTANT)
    Q_PROPERTY(Batteries *batteries READ batteries CONSTANT)
    Q_PROPERTY(Specs *specs READ specs CONSTANT)
    Q_PROPERTY(Archive *archive READ archive CONSTANT)
    // Whether copies of a game from different stores are shown as one
    Q_PROPERTY(bool merging READ merging WRITE setMerging NOTIFY revisionChanged)
    Q_PROPERTY(Compat *compat READ compat CONSTANT)
    Q_PROPERTY(Beats *beats READ beats CONSTANT)
    Q_PROPERTY(News *news READ news CONSTANT)
    Q_PROPERTY(Pace *pace READ pace CONSTANT)
    // The switches of games that don't choose their own, and which programs for them are there;
    // see Extras
    Q_PROPERTY(QVariantMap extras READ extras NOTIFY extrasChanged)
    Q_PROPERTY(SteamLines *steamLines READ steamLines CONSTANT)
    Q_PROPERTY(Reports *reports READ reports CONSTANT)
    Q_PROPERTY(States *states READ states CONSTANT)
    Q_PROPERTY(Layouts *layouts READ layouts CONSTANT)
    // Whether instances of Minecraft launchers are in the library, and those there are: [{ name, flatpak, count }]
    Q_PROPERTY(bool minecraft READ minecraft WRITE setMinecraft NOTIFY minecraftChanged)
    Q_PROPERTY(QVariantList minecraftLaunchers READ minecraftLaunchers NOTIFY minecraftChanged)
    Q_PROPERTY(QVariantMap extraTools READ extraTools CONSTANT)
    // Whether NewShell is told about running games
    Q_PROPERTY(bool tellShell READ tellShell WRITE setTellShell NOTIFY tellShellChanged)
    Q_PROPERTY(bool shellFound READ shellFound CONSTANT)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY scanningChanged) // the first scan is done
    Q_PROPERTY(QString steamFolder READ steamFolder NOTIFY steamChanged)
    Q_PROPERTY(QString steamUser READ steamUser NOTIFY steamChanged)
    Q_PROPERTY(QString steamAccount READ steamAccount NOTIFY steamChanged) // the name of its folder
    Q_PROPERTY(bool hasSteamKey READ hasSteamKey NOTIFY steamChanged)
    Q_PROPERTY(bool umuFound READ umuFound CONSTANT)
    // Goes up when any game changes
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    explicit Library(QObject *parent = nullptr);
    ~Library() override;

    GameModel *games() { return &m_model; }
    Online *online() { return &m_online; }
    Stores *stores() { return &m_stores; }
    Saves *saves() { return &m_saves; }
    Launchers *launchers() { return &m_launchers; }
    Emulators *emulators() { return &m_emulators; }
    Backups *backups() { return &m_backups; }
    Shortcuts *shortcuts() { return &m_shortcuts; }
    Stats *stats() { return &m_stats; }
    Achievements *achievements() { return &m_achievements; }
    // Achievements that unlock are handed to the interface as achieved(), or else they're notifications
    Q_INVOKABLE void showsCards(bool on) { m_galaxy.setCards(on); }
    Q_INVOKABLE void sampleAchievement(bool rare) { m_galaxy.sample(rare); }
    Q_INVOKABLE static void chime(bool rare);
    Q_INVOKABLE static bool canChime();
    Mods *mods() { return &m_mods; }
    Storage *storage() { return &m_storage; }
    Captures *captures() { return &m_captures; }
    Deals *deals() { return &m_deals; }
    GameDisplay *display() { return &m_display; }
    Media *media() { return &m_media; }
    Volume *volume() { return &m_volume; }
    Hotkey *hotkey() { return &m_hotkey; }
    Notes *notes() { return &m_notes; }
    Recorder *recorder() { return &m_recorder; }
    Performance *performance() { return &m_performance; }
    Batteries *batteries() { return &m_batteries; }
    Specs *specs() { return &m_specs; }
    Archive *archive() { return &m_archive; }
    // How long a game has been on this time, in seconds
    Q_INVOKABLE int sessionSeconds(const QString &id) const;
    bool isGameProcess(qint64 pid) const;
    // Nothing is running, starting, downloading or having its saves copied
    Q_INVOKABLE bool idle() const;
    // A game that's starting or running, not counting launchers that stay open; "" when there's none
    Q_INVOKABLE QString playing(int revision = 0) const;
    // A game by its id or its name; "" when there's none
    Q_INVOKABLE QString findGame(const QString &what) const;
    Collections *collections() { return &m_collections; }
    Compat *compat() { return &m_compat; }
    Beats *beats() { return &m_beats; }
    News *news() { return &m_news; }
    Pace *pace() { return &m_pace; }
    QVariantMap extras() const { return m_extras; }
    QVariantMap extraTools() const { return Extras::tools(); }
    // Sets one switch, for a game or (without an id) as the default. An undefined value goes
    // back to the default.
    Q_INVOKABLE void setExtra(const QString &id, const QString &key, const QVariant &value);
    SteamLines *steamLines() { return &m_steamLines; }
    Reports *reports() { return &m_reports; }
    States *states() { return &m_states; }
    Layouts *layouts() { return &m_layouts; }
    bool minecraft() const { return m_minecraftOn; }
    void setMinecraft(bool on);
    QVariantList minecraftLaunchers() const;
    Q_INVOKABLE void showInstance(const QString &id); // in its launcher
    // Why a game may not start: { steam, windows, repairable, log: [lines], file, detailed: Proton's own log is
    // among it, found: see Trouble::look(), switches: something is put around it that could be left out }
    Q_INVOKABLE QVariantMap trouble(const QString &id) const;
    // Once without switches and launch options, or with Proton writing down everything
    Q_INVOKABLE QString playOnce(const QString &id, bool plain, bool detailed);
    Q_INVOKABLE QString troubleText(const QString &id) const; // to show somebody: without the home folder's name
    // Whether a game that closes right away opens the help, or only a message
    Q_INVOKABLE bool helps(const QString &id) const;
    Q_INVOKABLE void setHelps(const QString &id, bool on);
    Q_INVOKABLE void copyText(const QString &text) const;
    Q_INVOKABLE static QString picturesFolder(); // made when it isn't there
    // Where the user is with a game: "next", "playing", "finished", "dropped" or ""
    Q_INVOKABLE void setStatus(const QString &id, const QString &status);
    bool merging() const { return m_model.merging(); }
    void setMerging(bool on);
    bool tellShell() const { return m_gameMode.enabled(); }
    void setTellShell(bool on);
    bool shellFound() const { return !GameMode::program().isEmpty(); }
    // A Windows game's own Windows folder, and a small file of ours in it. Other launchers let
    // several games share one, so there the file is named after the game.
    static QString prefixOf(const Game &game);
    static QString markerOf(const Game &game, const QString &name);
    bool scanning() const { return m_scanning; }
    bool ready() const { return m_ready; }
    QString steamFolder() const { return m_steam.root; }
    QString steamUser() const { return m_user.name; }
    QString steamAccount() const { return m_user.accountId; }
    bool hasSteamKey() const { return !m_steamKey.isEmpty(); }
    bool umuFound() const;
    int revision() const { return m_revision; }

    // Everything about one game; empty when it's gone. A binding that should follow changes
    // passes `revision` along: reading it is what makes the binding run again.
    Q_INVOKABLE QVariantMap get(const QString &id, int revision = 0) const;

    // Whether there are games from a source to show
    Q_INVOKABLE bool hasSource(const QString &source, int revision = 0) const;

    // The games played last that can be played now, for the tray: [{ id, name }]
    Q_INVOKABLE QVariantList recent(int count, int revision = 0) const;
    Q_INVOKABLE QVariantList pictured(int count) const; // games with a background: [{ id, name, hero }], in any order
    // The consoles there are games for: [{ id, name }]
    Q_INVOKABLE QVariantList consoles(int revision = 0) const;

    // Epic and GOG games with a newer version, and ones whose download was stopped
    Q_INVOKABLE QStringList withUpdates(int revision = 0) const;
    Q_INVOKABLE QStringList unfinished(int revision = 0) const;

    Q_INVOKABLE void rescan();
    // Asks Steam's Web API for every owned game. With `quiet` only errors are reported.
    Q_INVOKABLE void fetchOwned(bool quiet = false);
    // An empty key removes it. Kept in its own file that only you can read.
    Q_INVOKABLE void setSteamKey(const QString &key);

    // Plays a game, or has Steam install it. Returns "" when started, "notExecutable" when
    // the file first needs permission to run, or "error" (after failed() with the reason).
    Q_INVOKABLE QString play(const QString &id);
    Q_INVOKABLE void stop(const QString &id); // asked again, it isn't asked nicely
    Q_INVOKABLE bool makeExecutable(const QString &id);

    Q_INVOKABLE void setFavorite(const QString &id, bool on);
    Q_INVOKABLE void setHidden(const QString &id, bool on);
    // Moves an entry among the games, soundtracks or tools for good.
    // Copies of one game: the one to show for any of them, which one to play ("" chooses by
    // itself), taking two games together, and showing each copy on its own again.
    Q_INVOKABLE QString leadOf(const QString &id) const { return m_model.lead(id); }
    Q_INVOKABLE void prefer(const QString &id, const QString &copy);
    Q_INVOKABLE void mergeWith(const QString &id, const QString &other);
    Q_INVOKABLE void separate(const QString &id);
    Q_INVOKABLE void setKind(const QString &id, const QString &kind);
    // Launch options, as in Steam: "VARIABLE=1 wrapper %command% -option"
    Q_INVOKABLE void setOptions(const QString &id, const QString &options);
    // Which Proton a Windows game uses; see Game::proton.
    Q_INVOKABLE void setProton(const QString &id, const QString &choice);
    // Puts every game that uses this build back to the default.
    Q_INVOKABLE void dropProton(const QString &path);
    // How many games use a Proton build
    Q_INVOKABLE int usesOf(const QString &path, int revision = 0) const;
    // Runs something in a Windows game's prefix: "winecfg", "winetricks <what to install>",
    // or the path of a program.
    Q_INVOKABLE void runInPrefix(const QString &id, const QString &what);
    Q_INVOKABLE void openPrefix(const QString &id);
    // Adds an own game, or changes it when `id` is given. Fields: path, name, options,
    // cover, proton, console.
    // Returns its id, or "" when the fields aren't usable.
    Q_INVOKABLE QString saveOwn(const QString &id, const QVariantMap &fields);
    // Games installed with Heroic, Legendary, Lutris or Bottles that aren't here yet:
    // [{ key, name, launcher, source, path, windows, keeps, problem }]. `keeps` is true when the
    // Windows folder with its saves comes along; `problem` says why one can't be added.
    // `lost` is true when only its folder is missing: tell placeFound() where it is and search again.
    Q_INVOKABLE QVariantList findInstalled();
    Q_INVOKABLE void placeFound(const QString &key, const QString &folder);
    // Adds the chosen ones from the last search. Nothing is moved or copied but notes about them.
    Q_INVOKABLE void importFound(const QStringList &keys);
    Q_INVOKABLE void removeOwn(const QString &id);
    // Takes the EA app, Ubisoft Connect or Battle.net out of the library with its games. With
    // `everything` its Windows folder is deleted too, if it's Pelihalli's.
    Q_INVOKABLE void removeLauncher(const QString &launcher, bool everything);
    Q_INVOKABLE void openFolder(const QString &id);
    Q_INVOKABLE static QString nameFromPath(const QString &path);
    Q_INVOKABLE static bool isWindowsProgram(const QString &path);

    // Playtime. Called with what is running now and the seconds passed since the last call
    // (time asleep not counted). Public for the tests.
    void track(const Processes::Running &running, qint64 now, qint64 elapsed);
    void mergeScan(const QList<Game> &installed);
    void mergeOwned(const QList<Game> &owned);
    void mergeLauncher(const QString &launcher, const QList<Game> &games);
    void mergeEmulated(const QList<Game> &games);
    void mergeStore(const QString &store, const QSet<QString> &ids, const QList<Game> &games);

signals:
    void scanningChanged();
    void steamChanged();
    void revisionChanged();
    void minecraftChanged();
    void stumbled(const QString &id, const QString &text); // a game closed right after starting
    void tellShellChanged();
    void extrasChanged();
    void achieved(const QVariantMap &what); // see Galaxy::unlocked
    void message(const QString &text);
    void failed(const QString &text);

private:
    struct Session : Database::Session { qint64 seconds = 0; bool seenOnce = false; bool resumed = false; bool fromHere = false; };
    // A Steam game that was asked for, until it shows up
    struct Waiting { Steam::LogTail games, console; qint64 done = 0; bool script = false; };
    void watchSteam(const QSet<QString> &up, const QSet<QString> &settingUp, qint64 now);
    QHash<QString, Waiting> m_waiting;
    // umu-run with a game's prefix and Proton set in `env`; empty (after failed()) when it can't
    QString prepareWindows(const Game &game, QProcessEnvironment &env);
    static bool isWindowsGame(const Game &game);
    static QProcessEnvironment gameEnvironment(const QString &token);
    static QProcessEnvironment storeEnvironment(const Game &game, const QString &token, const Stores::Launch &launch);
    void setUp(const QString &id, const QString &token, const Stores::Launch &launch, qsizetype step);
    void launch(const QString &id, const QString &token, const Stores::Launch &launch);
    void stopPreparing(const QString &id);
    bool start(const Game &game, const QString &token, const QStringList &command, const QString &workdir, const QProcessEnvironment &env, bool flatpak = false);
    // A launcher in `prefix`, or with an empty one in Pelihalli's own folder for it
    bool adoptLauncher(const QString &launcher, const QString &program, const QString &prefix);
    bool startLauncher(const QString &launcher, const QStringList &arguments);
    void scanLaunchers();
    static Game merged(const Game &old, Game fresh);
    void update(const Game &game);
    void each(const QString &id, const std::function<void(Game &)> &change);
    void put(const QList<Game> &games);
    void poll();
    void flush();
    void watchSteam();
    QString logPath(const QString &id) const;
    QString detailFolder(const QString &id) const; // for Proton's own log
    void stumble(const QString &id, const QString &text);
    struct Once { bool plain = false, detailed = false; };
    Once m_next;                 // for the play() that follows
    QHash<QString, Once> m_once; // for games on their way
    QVariantMap steamSwitches(const Game &game) const;
    // Starts a command with the switches and launch options around it, its output in the log
    bool run(const Game &game, const QStringList &command, const QString &workdir, const QProcessEnvironment &environment, bool flatpak);
    void scanMinecraft();
    void mergeMinecraft(const QList<Minecraft::Launcher> &launchers, const QList<Game> &games);
    const Minecraft::Launcher *launcherOf(const Game &game) const;
    void stopMissed(const QString &id, const QString &token, const QList<qint64> &told, qint64 when, int after);
    static QList<qint64> pidsOf(const Game &game, const Processes::Running &running, const QString &token);
    QList<Minecraft::Launcher> m_minecraft;
    bool m_minecraftOn = QSettings().value(QStringLiteral("minecraft"), true).toBool(), m_minecraftBusy = false;
    QString folderOf(const Game &game) const;

    Database m_db;
    GameModel m_model;
    Online m_online{ &m_db, &m_model };
    Pace m_pace;
    Stores m_stores{ &m_model };
    Saves m_saves{ &m_model, &m_stores };
    Launchers m_launchers;
    Emulators m_emulators;
    Backups m_backups{ &m_model, &m_online, &m_saves, &m_emulators };
    Shortcuts m_shortcuts{ &m_model };
    Stats m_stats{ &m_db, &m_model, &m_achievements, &m_online };
    Achievements m_achievements{ &m_model, &m_online, &m_stores };
    Galaxy m_galaxy{ &m_model, &m_stores, &m_achievements };
    Mods m_mods{ &m_model, &m_online };
    Storage m_storage{ &m_model, &m_stores };
    Captures m_captures{ &m_model };
    Deals m_deals{ &m_model, &m_online };
    GameDisplay m_display;
    Media m_media;
    Volume m_volume;
    Hotkey m_hotkey;
    Notes m_notes{ &m_model };
    Recorder m_recorder;
    Performance m_performance;
    SteamLines m_steamLines{ &m_model };
    Reports m_reports{ &m_db };
    States m_states;
    Layouts m_layouts;
    QHash<QString, QString> m_emulatorsOn; // what runs the emulated games that are on, in words
    Batteries m_batteries;
    Specs m_specs;
    Archive m_archive;
    QString m_loudGame; // the one whose volume is kept
    void followVolume();
    QSet<qint64> m_gamePids; // of the games that are on, as of the last look
    void beginDisplay(const Game &game);
    void followDisplay();
    Collections m_collections{ &m_db, &m_model, &m_online };
    Compat m_compat{ &m_db, &m_model, &m_online };
    Beats m_beats{ &m_db, &m_model, &m_online };
    News m_news{ &m_model, &m_online };
    GameMode m_gameMode;
    QVariantMap m_extras;
    qint64 m_launchersSeen = 0; // when their games were last looked for
    bool m_launchersBusy = false, m_launchersAgain = false;
    Steam::Install m_steam;
    Steam::User m_user;
    QString m_steamKey;
    bool m_scanning = false, m_scanAgain = false, m_ready = false, m_polling = false;
    int m_revision = 0;

    QList<Importer::Found> m_found;
    QHash<QString, QString> m_places; // "epic:<id>" → the folder chosen for it
    QHash<QString, Session> m_sessions; // by game id
    QHash<QString, QString> m_preparing; // store games on their way: the session's token
    QHash<QString, qint64> m_starting;  // games asked for from Steam or a launcher, and when
    QElapsedTimer m_clock;              // monotonic, so it stands still while asleep
    qint64 m_counted = 0;               // ms of m_clock already given to track()
    qint64 m_lastFlush = 0;
    QTimer m_pollTimer, m_rescanTimer;
    QFileSystemWatcher m_watch;
    QNetworkAccessManager m_net;
};
