#include "library.h"
#include "trouble.h"
#include "windows.h"
#include "calibration.h"
#include "chime.h"
#include "secrets.h"
#include "host.h"

#include <QClipboard>
#include <QCollator>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QWindow>
#include <QJsonArray>
#include <QNetworkReply>
#include <QPointer>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>
#include <QThreadPool>
#include <QUrlQuery>
#include <QUuid>

#include <algorithm>
#include <csignal>
#include <tuple>

using namespace Qt::StringLiterals;

namespace {

constexpr int idlePoll = 5000, playingPoll = 2000;
constexpr int startingPoll = 500; // while Steam starts a game: one that crashes may be gone within a second
constexpr qint64 doneGrace = 8;   // seconds a game may take to show up once Steam is done with it
constexpr qint64 startGrace = 90;   // seconds Steam gets to bring a game up, counted from its last sign of work
constexpr qint64 launcherGrace = 600; // the others may first want to sign in, or update themselves or the game
constexpr qint64 launcherLook = 30; // seconds between looks at what an open launcher has installed
constexpr qint64 ownStartGrace = 6; // seconds an own game may take to show up in /proc

QString dataDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/pelihalli"_L1; }
const QString steamKeyName = u"steam-api-key"_s;
qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }

} // namespace

// ---- GameModel

const Game *GameModel::find(const QString &id) const
{
    const auto it = m_rows.constFind(id);
    return it == m_rows.cend() ? nullptr : &m_games.at(*it);
}

QVariant GameModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_games.size())
        return {};
    const Game &g = m_games.at(index.row());
    switch (role) {
    case IdRole: return g.id;
    case SourceRole: return g.source;
    case Qt::DisplayRole:
    case NameRole: return nameOf(g);
    case InstalledRole: return g.installed;
    case SizeRole: return g.size;
    case CoverRole: return art(g, u"cover");
    case HeroRole: return art(g, u"hero");
    case LogoRole: return art(g, u"logo");
    // The numbers of all its copies together
    case PlaytimeRole:
    case LastPlayedRole:
    case AddedRole:
    case FavoriteRole: {
        qint64 played = 0, last = 0, added = g.added;
        bool favorite = false;
        auto count = [&](const Game &c) {
            played += c.playtime;
            last = std::max(last, c.lastPlayed);
            added = std::min(added, c.added);
            favorite = favorite || c.favorite;
        };
        if (const QStringList *ids = group(g.id)) {
            for (const QString &id : *ids)
                count(*find(id));
        } else {
            count(g);
        }
        return role == PlaytimeRole ? QVariant(played) : role == LastPlayedRole ? QVariant(last) : role == AddedRole ? QVariant(added) : QVariant(favorite);
    }
    case StatusRole: return status(g.id);
    case CopiesRole: {
        const QStringList *ids = group(g.id);
        return ids ? int(ids->size()) : 1;
    }
    case HiddenRole: return g.hidden;
    case KindRole: return g.kind;
    case GoneRole: return g.absent && !g.installed;
    case UpdateRole: return g.hasUpdate();
    case StateRole:
        if (const QStringList *ids = group(g.id); ids && !m_states.contains(g.id))
            for (const QString &id : *ids)
                if (m_states.contains(id))
                    return m_states.value(id);
        return m_states.value(g.id);
    }
    return {};
}

QString GameModel::keyOf(const Game &g) const
{
    // A console's version of a game isn't the PC's, so those are only taken together by hand.
    // Regions, revisions and discs of the same one belong together, though.
    if (g.source == "rom"_L1 && g.merge.isEmpty() && m_merging && g.installed) {
        const QString set = Emulators::setOf(g);
        return set.isEmpty() ? QString() : u'#' + set;
    }
    if (g.merge == "-"_L1 || ((g.emulated() || g.minecraft()) && g.merge.isEmpty()) || g.isLauncher() || (g.absent && !g.installed))
        return {};
    if (!g.merge.isEmpty())
        return u'!' + g.merge;
    const QString plain = m_merging && g.kind == "game"_L1 ? Online::plainName(g.name) : QString();
    return plain.isEmpty() ? QString() : u'=' + plain;
}

const QStringList *GameModel::group(const QString &id) const
{
    const auto key = m_keys.constFind(id);
    if (key == m_keys.cend())
        return nullptr;
    const auto it = m_groups.constFind(*key);
    if (it == m_groups.cend() || it->size() < 2)
        return nullptr;
    if (key->startsWith(u'=')) {
        // Two of the same name in one store aren't the same game, and then nobody knows which
        // of them the other store's is
        QSet<QStringView> sources;
        for (const QString &one : *it)
            sources.insert(QStringView(one).left(one.indexOf(u':')));
        if (sources.size() != it->size())
            return nullptr;
    }
    return &*it;
}

QStringList GameModel::copies(const QString &id) const
{
    static const QStringList order{ u"steam"_s, u"gog"_s, u"epic"_s, u"itch"_s, u"humble"_s, u"ea"_s, u"ubisoft"_s, u"battlenet"_s, u"minecraft"_s, u"own"_s, u"rom"_s };
    const QStringList *ids = group(id);
    if (!ids)
        return { id };
    QStringList out = *ids;
    std::sort(out.begin(), out.end(), [this](const QString &a, const QString &b) {
        if (a.startsWith("rom:"_L1) && b.startsWith("rom:"_L1))
            return Emulators::before(*find(a), *find(b));
        const auto x = order.indexOf(a.section(u':', 0, 0)), y = order.indexOf(b.section(u':', 0, 0));
        return x != y ? x < y : a < b;
    });
    return out;
}

QString GameModel::lead(const QString &id) const
{
    if (!group(id))
        return id;
    const Game *best = nullptr;
    // Of a game's discs and versions, the one that was played last goes on
    const bool versions = m_keys.value(id).startsWith(u'#');
    auto worth = [versions](const Game &g) {
        // Hidden copies come last, so hiding one of them by hand keeps working
        const bool begun = (g.fromStore() || g.fromLauncher()) && !g.path.isEmpty();
        return std::tuple(!g.hidden, g.preferred, g.installed, begun, versions ? g.lastPlayed : g.playtime);
    };
    for (const QString &one : copies(id))
        if (const Game *g = find(one); !best || worth(*g) > worth(*best))
            best = g;
    return best->id;
}

qint64 GameModel::beat(const QString &id) const
{
    if (const qint64 own = m_beats.value(id))
        return own;
    if (const QStringList *all = group(id))
        for (const QString &copy : *all)
            if (const qint64 its = m_beats.value(copy))
                return its;
    return 0;
}

void GameModel::setBeats(const QHash<QString, qint64> &beats)
{
    if (m_beats == beats)
        return;
    m_beats = beats;
    if (!m_games.isEmpty())
        emit dataChanged(index(0), index(int(m_games.size()) - 1)); // sorted anew
}

QString GameModel::status(const QString &id) const
{
    const Game *g = find(id);
    if (const QStringList *ids = g && g->status.isEmpty() ? group(id) : nullptr)
        for (const QString &one : *ids)
            if (const QString status = find(one)->status; !status.isEmpty())
                return status;
    return g ? g->status : QString();
}

QString GameModel::art(const Game &game, QStringView kind) const
{
    if (const QStringList *ids = group(game.id); ids && Game(game).slot(kind, true).isEmpty())
        for (const QString &id : *ids)
            if (const QString picture = Game(*find(id)).slot(kind, true); !picture.isEmpty())
                return picture;
    return game.art(kind);
}

QString GameModel::nameOf(const Game &g) const
{
    if (g.source != "rom"_L1 || group(g.id) || m_versions.value(m_sets.value(g.id)) < 2)
        return g.name;
    const QString tags = Emulators::tags(g).join(u", "_s);
    return tags.isEmpty() ? g.name : g.name + " ("_L1 + tags + u')';
}

void GameModel::join(const Game &game)
{
    if (const QString set = game.installed ? Emulators::setOf(game) : QString(); !set.isEmpty()) {
        m_sets.insert(game.id, set);
        ++m_versions[set];
    }
    if (const QString key = keyOf(game); !key.isEmpty()) {
        m_keys.insert(game.id, key);
        m_groups[key] << game.id;
    }
}

void GameModel::leave(const QString &id)
{
    if (const QString set = m_sets.take(id); !set.isEmpty() && --m_versions[set] <= 0)
        m_versions.remove(set);
    const QString key = m_keys.take(id);
    if (const auto it = m_groups.find(key); it != m_groups.end()) {
        it->removeOne(id);
        if (it->isEmpty())
            m_groups.erase(it);
    }
}

// The other copies may have to come or go, or show another number
void GameModel::tell(const QString &key, const QString &except)
{
    for (const QString &id : m_groups.value(key)) {
        if (id != except) {
            const QModelIndex i = index(int(m_rows.value(id)));
            emit dataChanged(i, i);
        }
    }
}

void GameModel::setMerging(bool on)
{
    if (m_merging == on)
        return;
    m_merging = on;
    m_keys.clear();
    m_groups.clear();
    m_sets.clear();
    m_versions.clear();
    for (const Game &g : std::as_const(m_games))
        join(g);
    if (!m_games.isEmpty())
        emit dataChanged(index(0), index(int(m_games.size()) - 1));
}

// "state" and "source" would hide properties every QML item has, hence the longer names.
QHash<int, QByteArray> GameModel::roleNames() const
{
    return { { IdRole, "gameId" }, { SourceRole, "gameSource" }, { NameRole, "gameName" }, { InstalledRole, "installed" },
             { SizeRole, "diskSize" }, { CoverRole, "cover" }, { HeroRole, "hero" }, { LogoRole, "logo" },
             { PlaytimeRole, "playtime" }, { LastPlayedRole, "lastPlayed" }, { AddedRole, "added" },
             { FavoriteRole, "favorite" }, { HiddenRole, "concealed" }, { StateRole, "gameState" }, { KindRole, "kind" },
             { UpdateRole, "hasUpdate" }, { CopiesRole, "copies" }, { StatusRole, "status" } };
}

void GameModel::put(const Game &game)
{
    const auto it = m_rows.constFind(game.id);
    if (it == m_rows.cend()) {
        const int row = int(m_games.size());
        beginInsertRows({}, row, row);
        m_games << game;
        m_rows.insert(game.id, row);
        join(game);
        endInsertRows();
        tell(m_keys.value(game.id), game.id);
    } else if (m_games.at(*it) != game) {
        const int row = int(*it);
        const QString before = m_keys.value(game.id);
        const bool moves = keyOf(game) != before || (game.installed ? Emulators::setOf(game) : QString()) != m_sets.value(game.id);
        if (moves)
            leave(game.id);
        m_games[row] = game;
        if (moves)
            join(game);
        const QModelIndex i = index(row);
        emit dataChanged(i, i);
        tell(before, game.id);
        if (moves)
            tell(m_keys.value(game.id), game.id);
    }
}

void GameModel::remove(const QString &id)
{
    const auto it = m_rows.constFind(id);
    if (it == m_rows.cend())
        return;
    const int row = int(*it);
    const QString key = m_keys.value(id);
    beginRemoveRows({}, row, row);
    leave(id);
    m_games.removeAt(row);
    m_states.remove(id);
    m_rows.clear();
    for (qsizetype i = 0; i < m_games.size(); ++i)
        m_rows.insert(m_games.at(i).id, i);
    endRemoveRows();
    tell(key, {});
}

void GameModel::setState(const QString &id, const QString &state)
{
    if (m_states.value(id) == state || !m_rows.contains(id))
        return;
    if (state.isEmpty())
        m_states.remove(id);
    else
        m_states.insert(id, state);
    const QModelIndex i = index(int(m_rows.value(id)));
    emit dataChanged(i, i, { StateRole });
    tell(m_keys.value(id), id);
}

// ---- GameFilter

GameFilter::GameFilter(QObject *parent) : QSortFilterProxyModel(parent)
{
    setDynamicSortFilter(true);
    sort(0);
    connect(this, &QAbstractItemModel::rowsInserted, this, &GameFilter::countChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &GameFilter::countChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &GameFilter::countChanged);
}

template <typename T> void GameFilter::set(T &member, const T &value)
{
    if (member == value)
        return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
    member = value;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
    member = value;
    invalidateFilter();
#endif
    emit changed();
}

void GameFilter::setView(const QString &v) { set(m_view, v); }
void GameFilter::setSource(const QString &v) { set(m_source, v); }
void GameFilter::setKind(const QString &v) { set(m_kind, v); }
void GameFilter::setSearch(const QString &v) { set(m_search, v); }
void GameFilter::setShowHidden(bool v) { set(m_showHidden, v); }
void GameFilter::setLimited(bool v) { set(m_limited, v); }
void GameFilter::setWithin(const QStringList &v) { set(m_within, QSet<QString>(v.begin(), v.end())); }

void GameFilter::setOrder(const QString &v)
{
    if (m_order == v)
        return;
    m_order = v;
    invalidate();
    emit changed();
}

QString GameFilter::idAt(int row) const { return index(row, 0).data(GameModel::IdRole).toString(); }

int GameFilter::rowOf(const QString &id) const
{
    for (int i = 0; i < rowCount(); ++i)
        if (idAt(i) == id)
            return i;
    return -1;
}

// These two run for every game, and several times for each, so they look at the games themselves
// instead of asking for one role after the other.
bool GameFilter::filterAcceptsRow(int row, const QModelIndex &) const
{
    const auto *model = qobject_cast<const GameModel *>(sourceModel());
    if (!model)
        return false;
    const Game &g = model->games().at(row);
    if ((g.absent && !g.installed) || (!m_showHidden && g.hidden) || (!m_kind.isEmpty() && g.kind != m_kind))
        return false;
    const bool alone = model->alone(g.id);
    if (!alone && model->lead(g.id) != g.id)
        return false;
    const QStringList copies = alone ? QStringList() : model->copies(g.id);
    // Whether it's true for any of the copies this one stands for
    const auto any = [&](auto test) { return alone ? test(g) : std::any_of(copies.begin(), copies.end(), [&](const QString &c) { return test(*model->find(c)); }); };
    if (m_limited && !any([this](const Game &c) { return m_within.contains(c.id); }))
        return false;
    // A favourite is the game, so it's listed with the store it's played from
    if (m_view == "favorites"_L1 && (!any([](const Game &c) { return c.favorite; }) || (!m_source.isEmpty() && !g.isFrom(m_source))))
        return false;
    // One and the same copy has to be from there and installed
    const bool installed = m_view == "installed"_L1;
    if ((installed || !m_source.isEmpty())
        && !any([&](const Game &c) { return (!installed || c.installed) && (m_source.isEmpty() || c.isFrom(m_source)); }))
        return false;
    if (m_search.isEmpty())
        return true;
    // Every word has to be somewhere in the name
    const QString name = model->nameOf(g);
    const QStringList words = m_search.split(u' ', Qt::SkipEmptyParts);
    return std::all_of(words.begin(), words.end(), [&](const QString &w) { return name.contains(w, Qt::CaseInsensitive); });
}

bool GameFilter::lessThan(const QModelIndex &a, const QModelIndex &b) const
{
    const auto *model = static_cast<const GameModel *>(sourceModel());
    const Game &x = model->games().at(a.row()), &y = model->games().at(b.row());
    if (m_order == "length"_L1) { // the shortest first, and those nobody timed last
        if (const qint64 p = model->beat(x.id), q = model->beat(y.id); p != q)
            return p && (!q || p < q);
    }
    const int role = m_order == "recent"_L1 ? GameModel::LastPlayedRole
                   : m_order == "playtime"_L1 ? GameModel::PlaytimeRole
                   : m_order == "added"_L1 ? GameModel::AddedRole : 0;
    if (role) { // largest first
        // Those of all copies together, when there are any
        const auto of = [&](const Game &g, const QModelIndex &i) {
            return !model->alone(g.id) ? i.data(role).toLongLong() : role == GameModel::LastPlayedRole ? g.lastPlayed : role == GameModel::PlaytimeRole ? g.playtime : g.added;
        };
        if (const qint64 p = of(x, a), q = of(y, b); p != q)
            return p > q;
    }
    static const QCollator collator = [] {
        // The "C" collation doesn't know numbers
        QCollator c{ QLocale().language() == QLocale::C ? QLocale(QLocale::English) : QLocale() };
        c.setNumericMode(true); // "Portal 2" before "Portal 10"
        c.setCaseSensitivity(Qt::CaseInsensitive);
        return c;
    }();
    return collator.compare(model->nameOf(x), model->nameOf(y)) < 0;
}

// ---- Library

// In real pixels, whatever the desktop's scale
static QSize screenSize()
{
    const QWindowList windows = QGuiApplication::topLevelWindows(); // on Pelihalli's own screen, if there are several
    const QScreen *s = windows.isEmpty() ? QGuiApplication::primaryScreen() : windows.first()->screen();
    return s ? (QSizeF(s->size()) * s->devicePixelRatio()).toSize() : QSize();
}

// These launchers get along best with GE-Proton, which has fixes for each of them
static QString protonFor()
{
    return QSettings().value(u"defaultProton"_s).toString().isEmpty() ? u"GE-Proton"_s : QString();
}

// What Steam's store said settles what the files on the disk don't
static void applyType(Game &g)
{
    if (g.source == "steam"_L1 && !g.kindOwn && g.kind == "game"_L1 && detailsOf(g).value("type"_L1).toString() == "music"_L1)
        g.kind = u"soundtrack"_s;
}

Library::Library(QObject *parent) : QObject(parent), m_launchers([this](const QString &launcher, const QStringList &command, const QHash<QString, QString> &extra) -> QProcess * {
        Game g;
        g.id = Launchers::entryId(launcher);
        g.name = Launchers::nameOf(launcher);
        g.proton = protonFor();
        QProcessEnvironment env = gameEnvironment("setup-"_L1 + launcher);
        for (auto it = extra.cbegin(); it != extra.cend(); ++it)
            env.insert(it.key(), it.value());
        const QString umu = prepareWindows(g, env);
        if (umu.isEmpty())
            return nullptr;
        auto *p = new QProcess;
        p->setProgram(umu);
        p->setArguments(command);
        p->setWorkingDirectory(QFileInfo(command.first()).absolutePath());
        p->setProcessEnvironment(env);
        p->setStandardInputFile(QProcess::nullDevice());
        p->setStandardOutputFile(logPath(g.id + "-setup"_L1));
        p->setProcessChannelMode(QProcess::MergedChannels);
        return p;
    })
{
    QDir().mkpath(dataDir());
    if (!m_db.open(dataDir() + "/library.db"_L1)) {
        const QString why = m_db.error();
        QTimer::singleShot(0, this, [this, why] { emit failed(tr("The library couldn't be opened: %1").arg(why)); });
    }
    for (const Game &g : m_db.games())
        m_model.put(g);
    for (const Database::Session &s : m_db.openSessions()) {
        Session session;
        static_cast<Database::Session &>(session) = s;
        session.resumed = true;
        if (const Game *g = m_model.find(s.gameId)) {
            session.base = g->playtime; // as of when it was last seen
            m_sessions.insert(s.gameId, session);
            m_states.resume(s.gameId, s.token);
        } else {
            m_db.endSession(s.token, s.seen, s.before);
        }
    }

    m_online.load();
    m_collections.load();
    m_compat.load();
    m_beats.load();
    connect(&m_beats, &Beats::changed, this, [this] {
        ++m_revision; // collections may go by it
        emit revisionChanged();
    });
    m_extras = Extras::parse(QSettings().value(u"extras"_s).toByteArray());
    m_steamKey = Secrets::read(steamKeyName);
    connect(&m_online, &Online::message, this, &Library::message);
    connect(&m_online, &Online::failed, this, &Library::failed);
    connect(&m_online, &Online::pictureReady, this, [this](const QString &id, const QString &kind, const QString &path, bool chosen) {
        if (const Game *g = m_model.find(id)) {
            Game next = *g;
            next.slot(kind, chosen) = path;
            update(next);
        }
    });

    connect(&m_online, &Online::typesReady, this, [this](const QHash<QString, QString> &types) {
        QList<Game> out;
        for (auto it = types.begin(); it != types.end(); ++it) {
            if (const Game *g = m_model.find(it.key())) {
                Game next = *g;
                QJsonObject d = detailsOf(next);
                d.insert(u"type"_s, it.value());
                next.details = QJsonDocument(d).toJson(QJsonDocument::Compact);
                applyType(next);
                out << next;
            }
        }
        put(out);
    });
    connect(&m_online, &Online::gridGameChosen, this, [this](const QString &id, const QString &gridId, const QString &name) {
        if (const Game *g = m_model.find(id)) {
            Game next = *g;
            next.gridId = gridId;
            next.gridName = name;
            update(next);
        }
    });
    m_steamLines.switches = [this](const Game &g) { return Extras::steamWrap(steamSwitches(g), Extras::tools(), screenSize()); };
    m_steamLines.playing = [this] {
        for (const QString &id : m_sessions.keys() + m_starting.keys())
            if (id.startsWith("steam:"_L1))
                if (const Game *g = m_model.find(id))
                    return m_model.nameOf(*g);
        return QString();
    };
    connect(&m_reports, &Reports::made, this, [this](const QString &id, const QVariantMap &r) {
        const Game *g = m_model.find(id);
        if (!g || r.value(u"seconds"_s).toInt() < 300)
            return;
        QStringList parts;
        if (r.contains(u"fps"_s))
            parts << tr("%1 frames a second on average").arg(r.value(u"fps"_s).toInt());
        const int hot = std::max(r.value(u"cpuTemp"_s).toInt(), r.value(u"gpuTemp"_s).toInt());
        if (hot > 0)
            parts << tr("up to %1 °C").arg(hot);
        if (!parts.isEmpty())
            emit message(m_model.nameOf(*g) + ": "_L1 + parts.join(u", "_s));
    });
    connect(&m_steamLines, &SteamLines::message, this, &Library::message);
    connect(&m_steamLines, &SteamLines::failed, this, &Library::failed);
    connect(this, &Library::steamChanged, &m_steamLines, [this] { m_steamLines.setSteam(m_steam, m_user.accountId); });
    connect(this, &Library::extrasChanged, &m_steamLines, &SteamLines::follow);
    connect(&m_collections, &Collections::message, this, &Library::message);
    connect(&m_collections, &Collections::failed, this, &Library::failed);
    connect(&m_stores, &Stores::message, this, &Library::message);
    connect(&m_stores, &Stores::failed, this, &Library::failed);
    connect(&m_saves, &Saves::message, this, &Library::message);
    connect(&m_saves, &Saves::failed, this, &Library::failed);
    m_backups.gameFolder = [this](const Game &g) { return folderOf(g); };
    connect(&m_backups, &Backups::message, this, &Library::message);
    connect(&m_backups, &Backups::failed, this, &Library::failed);
    m_mods.gameFolder = m_backups.gameFolder;
    m_mods.isWindows = [](const Game &g) { return isWindowsGame(g); };
    m_mods.gameBusy = [this](const QString &id) { return m_stores.busy(id) || m_storage.moves(id); };
    m_storage.prefixOf = [](const Game &g) { return prefixOf(g); };
    m_storage.backupsFolder = [this] { return m_backups.folder(); };
    m_stores.held = [this](const QString &id) { return m_storage.moves(id); };
    connect(this, &Library::steamChanged, &m_storage, [this] { m_storage.steam = m_steam.root; });
    connect(&m_storage, &Storage::message, this, &Library::message);
    connect(&m_storage, &Storage::failed, this, &Library::failed);
    QTimer::singleShot(30000, &m_mods, &Mods::checkAll); // after everything that's more urgent
    connect(&m_mods, &Mods::message, this, &Library::message);
    connect(&m_mods, &Mods::failed, this, &Library::failed);
    connect(&m_achievements, &Achievements::message, this, &Library::message);
    connect(&m_achievements, &Achievements::failed, this, &Library::failed);
    m_captures.sessions = [this] { return m_db.played(); };
    m_captures.playing = [this] { return playing(); };
    m_pace.playing = [this] { return playing(); };
    m_stores.waits = [this] { return !m_pace.held().isEmpty(); };
    connect(&m_pace, &Pace::changed, &m_stores, &Stores::look);
    connect(&m_stores, &Stores::jobsChanged, &m_pace, [this] { m_pace.watch(!m_stores.queue().isEmpty()); });
    QTimer::singleShot(0, &m_pace, &Pace::look);
    connect(&m_captures, &Captures::message, this, &Library::message);
    connect(&m_captures, &Captures::failed, this, &Library::failed);
    connect(&m_states, &States::failed, this, &Library::failed);
    connect(&m_layouts, &Layouts::failed, this, &Library::failed);
    connect(this, &Library::steamChanged, &m_captures, [this] { m_captures.setSteam(m_steam.root, m_user.accountId); });
    connect(&m_display, &GameDisplay::failed, this, &Library::failed);
    connect(&m_deals, &Deals::message, this, &Library::message);
    connect(&m_deals, &Deals::failed, this, &Library::failed);
    connect(this, &Library::steamChanged, &m_deals, [this] { m_deals.setSteam(m_user.id64); });
    m_deals.load();
    m_specs.folders = [this] {
        QStringList out{ QSettings().value(u"gamesFolder"_s).toString(), QDir::homePath() };
        if (!m_steam.root.isEmpty())
            out += Steam::libraryFolders(m_steam.root);
        out.removeAll(QString());
        return out;
    };
    connect(&m_archive, &Archive::message, this, &Library::message);
    connect(&m_archive, &Archive::failed, this, &Library::failed);
    m_archive.collect = [this](const QString &path) {
        flush();
        m_notes.flush();
        m_deals.flush();
        QSettings().sync();
        return m_db.copyTo(path);
    };
    m_hotkey.isGame = [this](qint64 pid) { return isGameProcess(pid); };
    m_volume.processes = [this] {
        const QList<qint64> own = m_gamePids.values();
        return own + Processes::descendants(own);
    };
    connect(&m_volume, &Volume::gameSet, this, [this](int percent) {
        if (m_loudGame.isEmpty())
            return;
        QSettings().setValue("gameVolume/"_L1 + m_loudGame, percent);
        m_volume.keep(percent);
    });
    m_notes.copies = [this](const QString &id) { return m_model.copies(id); };
    connect(&m_notes, &Notes::failed, this, &Library::failed);
    m_captures.unfinished = [this] { return m_recorder.file(); };
    const auto show = [this] {
        const QString movies = QFileInfo(Recorder::folder()).path();
        if (const QStringList all = m_captures.folders(); !all.contains(movies) && !all.contains(Recorder::folder()))
            m_captures.addFolder(Recorder::folder()); // looks as well
        else
            m_captures.look();
    };
    connect(&m_recorder, &Recorder::saved, this, show);
    connect(&m_recorder, &Recorder::replaySaved, this, show);
    m_recorder.onGame = [this] { return m_hotkey.onGame(); };
    if (const QString was = QDir::homePath() + "/Pelihalli"_L1; Recorder::bringHome(was, Recorder::folder()) && m_captures.folders().contains(was)) {
        m_captures.removeFolder(was);
        show();
    }
    m_recorder.monitor = &Captures::focusedMonitor;
    m_recorder.game = [this] {
        const Game *g = m_model.find(playing());
        return g ? g->name : QString();
    };
    m_recorder.programs = [this](const auto &done) {
        // The player is only known while the overlay is open
        const auto known = [this, done](const QStringList &game, const QStringList &music) {
            // A player that's silent now may play later
            const QString player = m_media.now().value(u"player"_s).toString();
            done(game, music.isEmpty() && !player.isEmpty() ? QStringList{ player } : music);
        };
        if (m_media.watching()) {
            m_volume.names(known);
            return;
        }
        m_media.setWatching(true);
        QTimer::singleShot(400, this, [this, known] {
            m_volume.names([this, known](const QStringList &game, const QStringList &music) {
                known(game, music);
                if (!m_hotkey.held()) // the overlay may have opened meanwhile, and needs it
                    m_media.setWatching(false);
            });
        });
    };
    m_volume.player = [this] { return QPair(m_media.pid(), m_media.now().value(u"player"_s).toString()); };
    connect(&m_galaxy, &Galaxy::unlocked, this, &Library::achieved);
    connect(&m_galaxy, &Galaxy::message, this, &Library::message);
    connect(&m_galaxy, &Galaxy::failed, this, &Library::failed);
    connect(this, &Library::steamChanged, &m_achievements, [this] { m_achievements.setSteam(m_steam.root, m_user.accountId, m_user.id64, m_steamKey); });
    connect(&m_shortcuts, &Shortcuts::message, this, &Library::message);
    connect(&m_shortcuts, &Shortcuts::failed, this, &Library::failed);
    connect(this, &Library::revisionChanged, &m_shortcuts, &Shortcuts::follow);
    connect(&m_launchers, &Launchers::message, this, &Library::message);
    connect(&m_launchers, &Launchers::failed, this, &Library::failed);
    connect(&m_launchers, &Launchers::owned, this, &Library::scanLaunchers);
    connect(&m_launchers, &Launchers::installed, this, [this](const QString &launcher, const QString &program) {
        if (!adoptLauncher(launcher, program, {}))
            return;
        const QString id = Launchers::entryId(launcher), token = "setup-"_L1 + launcher;
        if (Processes::scan().tokens.contains(token)) { // its installer has opened it
            Session s;
            s.token = token;
            s.gameId = id;
            s.started = s.seen = nowSecs();
            m_sessions.insert(id, s);
            m_db.startSession(s);
            m_model.setState(id, u"running"_s);
            m_pollTimer.start(playingPoll);
        } else {
            startLauncher(launcher, {});
        }
        ++m_revision;
        emit revisionChanged();
        emit message(tr("%1 is set up. Sign in and install games in its window; they show up here by themselves.").arg(Launchers::nameOf(launcher)));
    });
    auto ready = [this] {
        QHash<QString, bool> out;
        for (const QString &l : Launchers::ids())
            if (const Game *g = m_model.find(Launchers::entryId(l)); g && g->installed)
                out.insert(l, g->prefix.isEmpty());
        m_launchers.setReady(out);
    };
    ready();
    connect(this, &Library::revisionChanged, this, ready);
    connect(&m_stores, &Stores::edited, this, &Library::update);
    connect(&m_stores, &Stores::listed, this, &Library::mergeStore);
    connect(&m_emulators, &Emulators::found, this, &Library::mergeEmulated);

    m_rescanTimer.setSingleShot(true);
    m_rescanTimer.setInterval(3000);
    connect(&m_rescanTimer, &QTimer::timeout, this, &Library::rescan);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_rescanTimer, qOverload<>(&QTimer::start));

    m_clock.start();
    m_pollTimer.setInterval(idlePoll);
    connect(&m_pollTimer, &QTimer::timeout, this, &Library::poll);
    m_pollTimer.start();

    rescan(); // then the owned games, once the account is known
    poll();
}

Library::~Library() { flush(); }

bool Library::umuFound() const { return !QStandardPaths::findExecutable(u"umu-run"_s).isEmpty(); }

QVariantMap Library::get(const QString &id, int) const
{
    const Game *g = m_model.find(id);
    if (!g)
        return {};
    // Everything in a launcher's Windows folder runs with the same Proton
    QVariantList copies;
    qint64 played = 0, last = 0;
    bool favorite = false;
    const QStringList ids = m_model.copies(id);
    QList<const Game *> roms;
    for (const QString &c : ids)
        if (const Game *copy = m_model.find(c); copy->source == "rom"_L1)
            roms << copy;
    const QStringList labels = roms.size() > 1 ? Emulators::labels(roms) : QStringList();
    const bool versions = roms.size() == ids.size(); // of one game for one console
    for (const QString &c : ids) {
        const Game &copy = *m_model.find(c);
        const QString console = copy.emulated() ? Emulators::consoleName(copy.platform) : QString(), label = labels.value(roms.indexOf(&copy));
        copies << QVariantMap{ { u"label"_s, versions ? label : label.isEmpty() ? console : console + u", "_s + label }, { u"id"_s, c }, { u"source"_s, copy.source }, { u"platform"_s, copy.platform }, { u"name"_s, copy.name }, { u"installed"_s, copy.installed }, { u"preferred"_s, copy.preferred } };
        played += copy.playtime;
        last = std::max(last, copy.lastPlayed);
        favorite = favorite || copy.favorite;
    }
    const Game *runner = g->fromLauncher() && !g->isLauncher() ? m_model.find(Launchers::entryId(g->source)) : g;
    return { { u"id"_s, g->id }, { u"source"_s, g->source }, { u"sourceId"_s, g->sourceId }, { u"name"_s, m_model.nameOf(*g) }, { u"versions"_s, versions && ids.size() > 1 },
             { u"installed"_s, g->installed }, { u"size"_s, g->size }, { u"cover"_s, m_model.art(*g, u"cover") }, { u"hero"_s, m_model.art(*g, u"hero") },
             { u"logo"_s, m_model.art(*g, u"logo") }, { u"ownCover"_s, g->cover }, { u"path"_s, g->path }, { u"options"_s, g->options },
             { u"playtime"_s, played }, { u"lastPlayed"_s, last }, { u"favorite"_s, favorite }, { u"copies"_s, copies }, { u"apart"_s, g->merge == "-"_L1 }, { u"status"_s, m_model.status(id) },
             { u"extras"_s, Extras::parse(g->extras) },
             { u"instance"_s, g->minecraft() ? g->version : QString() }, { u"hidden"_s, g->hidden }, { u"kind"_s, g->kind }, { u"proton"_s, runner ? runner->proton : g->proton }, { u"launcher"_s, g->isLauncher() },
             { u"windows"_s, isWindowsGame(*g) }, { u"platform"_s, g->platform }, { u"emulated"_s, g->emulated() }, { u"update"_s, g->hasUpdate() },
             { u"platforms"_s, detailsOf(*g).value("platforms"_L1).toArray().toVariantList() },
             { u"partial"_s, g->fromStore() && !g->installed && !g->path.isEmpty() && QFileInfo(g->path).isDir() },
             { u"prefix"_s, g->prefix }, { u"gridId"_s, g->gridId }, { u"gridName"_s, g->gridName },
             { u"startable"_s, g->kind != "soundtrack"_L1 && !Steam::isTool(g->sourceId, g->name) }, { u"state"_s, m_model.state(id) } };
}

bool Library::hasSource(const QString &source, int) const
{
    return std::any_of(m_model.games().cbegin(), m_model.games().cend(), [&](const Game &g) { return g.isFrom(source) && !g.isLauncher() && (!g.absent || g.installed); });
}

QStringList Library::withUpdates(int) const
{
    QStringList out;
    for (const Game &g : m_model.games())
        if (g.fromStore() && g.hasUpdate())
            out << g.id;
    return out;
}

QStringList Library::unfinished(int) const
{
    QStringList out;
    for (const Game &g : m_model.games())
        if (g.fromStore() && !g.installed && !g.path.isEmpty() && QFileInfo(g.path).isDir())
            out << g.id;
    return out;
}

void Library::update(const Game &game) { put({ game }); }

void Library::put(const QList<Game> &games)
{
    QList<Game> changed;
    for (const Game &g : games) {
        const Game *old = m_model.find(g.id);
        if (!old || *old != g)
            changed << g;
    }
    if (changed.isEmpty())
        return;
    if (!m_db.saveAll(changed))
        emit failed(tr("The library couldn't be saved: %1").arg(m_db.error()));
    for (const Game &g : changed)
        m_model.put(g);
    ++m_revision;
    emit revisionChanged();
}

// Takes what Steam knows and keeps what only Pelihalli knows. Playtime is the larger of the
// two: Steam's own number arrives late (it's written when Steam feels like it), and a
// session measured here is already in Steam's number once that catches up.
Game Library::merged(const Game &old, Game fresh)
{
    fresh.playtime = std::max(old.playtime, fresh.playtime);
    fresh.lastPlayed = std::max(old.lastPlayed, fresh.lastPlayed);
    fresh.added = old.added;
    fresh.favorite = old.favorite;
    fresh.hidden = old.hidden;
    fresh.proton = old.proton;
    fresh.merge = old.merge;
    fresh.preferred = old.preferred;
    fresh.extras = old.extras;
    fresh.status = old.status;
    for (const QStringView kind : { u"cover", u"hero", u"logo" })
        for (const bool chosen : { true, false })
            fresh.slot(kind, chosen) = Game(old).slot(kind, chosen);
    if (old.kindOwn) {
        fresh.kind = old.kind;
        fresh.kindOwn = true;
    }
    if (fresh.details.isEmpty())
        fresh.details = old.details;
    applyType(fresh);
    return fresh;
}

void Library::mergeScan(const QList<Game> &found)
{
    QList<Game> out;
    QSet<QString> seen;
    const qint64 now = nowSecs();
    for (const Game &g : found) {
        seen.insert(g.id);
        const Game *old = m_model.find(g.id);
        Game next = old ? merged(*old, g) : g;
        if (!old)
            next.added = now;
        out << next;
    }
    for (const Game &g : m_model.games()) {
        if (g.source == "steam"_L1 && g.installed && !seen.contains(g.id)) {
            Game next = g; // uninstalled, but still yours
            next.installed = false;
            next.size = 0;
            out << next;
        }
    }
    put(out);
}

// A store's list: new games come in, known ones keep what Pelihalli knows about them, and
// ones no longer in the account leave the library until they're back.
void Library::mergeStore(const QString &store, const QSet<QString> &ids, const QList<Game> &games)
{
    QHash<QString, Game> out;
    for (const Game &g : games) {
        const Game *old = m_model.find(g.id);
        Game next = old ? *old : g;
        if (!old)
            next.added = nowSecs();
        next.name = g.name;
        if (!g.newest.isEmpty())
            next.newest = g.newest;
        QJsonObject details = detailsOf(next);
        const QJsonObject fresh = detailsOf(g);
        for (auto it = fresh.begin(); it != fresh.end(); ++it)
            details.insert(it.key(), it.value());
        next.details = QJsonDocument(details).toJson(QJsonDocument::Compact);
        out.insert(g.id, next);
    }
    for (const Game &g : m_model.games()) {
        if (g.source != store)
            continue;
        Game next = out.value(g.id, g);
        next.absent = !ids.contains(g.id);
        out.insert(g.id, next);
    }
    put(out.values());
    m_online.fillIn();
}

// What a launcher has installed, and for Ubisoft also what else you own.
void Library::mergeLauncher(const QString &launcher, const QList<Game> &games)
{
    QList<Game> out;
    QSet<QString> seen;
    for (const Game &g : games) {
        seen.insert(g.id);
        const Game *old = m_model.find(g.id);
        Game next = old ? *old : g;
        if (!old)
            next.added = nowSecs();
        next.name = g.name;
        next.path = g.path;
        next.prefix = g.prefix;
        next.version = g.version;
        next.platform = g.platform;
        next.installed = g.installed;
        if (!g.details.isEmpty())
            next.details = g.details;
        next.absent = false;
        out << next;
    }
    for (const Game &g : m_model.games()) {
        if (g.source != launcher || g.isLauncher() || seen.contains(g.id))
            continue;
        Game next = g; // uninstalled there: its playtime is kept for when it's back
        next.installed = false;
        next.absent = true;
        out << next;
    }
    put(out);
    m_online.fillIn();
}

// ---- Minecraft's instances

void Library::setMinecraft(bool on)
{
    if (on == m_minecraftOn)
        return;
    m_minecraftOn = on;
    QSettings().setValue(u"minecraft"_s, on);
    if (on)
        scanMinecraft();
    else
        mergeMinecraft(m_minecraft, {}); // their playtime is kept
    emit minecraftChanged();
}

QVariantList Library::minecraftLaunchers() const
{
    QVariantList out;
    for (const Minecraft::Launcher &l : m_minecraft) {
        const QString start = Minecraft::entryId(l, {});
        const auto count = std::count_if(m_model.games().cbegin(), m_model.games().cend(), [&](const Game &g) { return g.installed && g.id.startsWith(start); });
        out << QVariantMap{ { u"name"_s, l.name }, { u"flatpak"_s, l.flatpak }, { u"count"_s, int(count) } };
    }
    return out;
}

const Minecraft::Launcher *Library::launcherOf(const Game &g) const
{
    const QString id = g.sourceId.section(u'/', 0, 0);
    const auto it = std::find_if(m_minecraft.cbegin(), m_minecraft.cend(), [&](const Minecraft::Launcher &l) { return l.id == id; });
    return it == m_minecraft.cend() ? nullptr : &*it;
}

void Library::scanMinecraft()
{
    if (m_minecraftBusy)
        return;
    m_minecraftBusy = true;
    QPointer<Library> self(this);
    QThreadPool::globalInstance()->start([self] {
        const QList<Minecraft::Launcher> launchers = Minecraft::launchers(QDir::homePath());
        QList<Game> games;
        for (const Minecraft::Launcher &l : launchers)
            games << Minecraft::instances(l);
        QMetaObject::invokeMethod(qApp, [self, launchers, games] {
            if (!self)
                return;
            self->m_minecraftBusy = false;
            self->m_minecraft = launchers;
            for (const Minecraft::Launcher &l : launchers) // for new ones
                if (!self->m_watch.directories().contains(l.instances))
                    self->m_watch.addPath(l.instances);
            self->mergeMinecraft(launchers, self->m_minecraftOn ? games : QList<Game>());
            QHash<QString, QString> shots;
            for (const Game &g : games)
                shots.insert(g.id, Minecraft::gameFolder(g.path) + "/screenshots"_L1);
            if (std::exchange(self->m_captures.byGame, shots) != shots)
                self->m_captures.look();
            emit self->minecraftChanged();
        }, Qt::QueuedConnection);
    });
}

void Library::mergeMinecraft(const QList<Minecraft::Launcher> &launchers, const QList<Game> &games)
{
    QList<Game> out;
    QSet<QString> seen;
    for (const Game &g : games) {
        seen.insert(g.id);
        const Game *old = m_model.find(g.id);
        Game next = old ? *old : g;
        if (!old)
            next.added = nowSecs();
        next.name = g.name;
        next.path = g.path;
        next.version = g.version;
        next.platform = g.platform;
        next.installed = true;
        next.absent = false;
        // The launcher counts as well. While it's on, that's behind.
        if (!m_sessions.contains(g.id))
            next.playtime = std::max(next.playtime, g.playtime);
        next.lastPlayed = std::max(next.lastPlayed, g.lastPlayed);
        out << next;
    }
    // Of a launcher that isn't there now, such as on another drive, everything stays as it was
    for (const Game &g : m_model.games()) {
        if (!g.minecraft() || seen.contains(g.id) || !(g.installed || !g.absent)
            || std::none_of(launchers.cbegin(), launchers.cend(), [&](const Minecraft::Launcher &l) { return g.id.startsWith(Minecraft::entryId(l, {})); }))
            continue;
        Game next = g;
        next.installed = false;
        next.absent = true;
        out << next;
    }
    put(out);
    m_online.fillIn();
}

void Library::showInstance(const QString &id)
{
    const Game *g = m_model.find(id);
    const Minecraft::Launcher *l = g ? launcherOf(*g) : nullptr;
    if (!l)
        return;
    const QString folder = g->sourceId.section(u'/', 1), name = g->name;
    const bool open = !Minecraft::running(*l).isEmpty();
    const QStringList cmd = Minecraft::showCommand(*l, folder);
    QProcess p;
    p.setProgram(cmd.first());
    p.setArguments(cmd.mid(1));
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    if (!p.startDetached()) {
        emit failed(tr("%1 couldn't be started.").arg(l->name));
        return;
    }
    if (!open)
        emit message(tr("Opening %1").arg(l->name));
    // It can't bring itself to the front, and a new window may open behind one that fills the screen
    QPointer<Library> self(this);
    QThreadPool::globalInstance()->start([self, launcher = *l, name, open] {
        bool instance = false;
        QElapsedTimer waited;
        waited.start();
        while (Windows::works() && waited.elapsed() < (open ? 3000 : 20000)) {
            QThread::msleep(300);
            const QList<qint64> pids = Minecraft::running(launcher);
            QList<Windows::Window> its = Windows::list();
            its.removeIf([&](const Windows::Window &w) { return !pids.contains(w.pid); });
            if (its.isEmpty())
                continue;
            // The instance's own window, when that's among them, has its name in the title
            const auto own = std::find_if(its.cbegin(), its.cend(), [&](const Windows::Window &w) { return w.title.endsWith(name); });
            instance = own != its.cend();
            if (const Windows::Window &w = instance ? *own : its.first(); !w.focused)
                Windows::focus(w);
            break;
        }
        if (open && !instance && !launcher.takesShow())
            QMetaObject::invokeMethod(qApp, [self, name, launcher] {
                if (self)
                    emit self->message(tr("%1 is open already, and can't be told which instance to show then. Choose %2 there and press Edit.").arg(launcher.name, name));
            }, Qt::QueuedConnection);
    });
}

void Library::scanLaunchers()
{
    QHash<QString, QString> prefixes;
    for (const QString &l : Launchers::ids())
        if (const Game *g = m_model.find(Launchers::entryId(l)); g && g->installed)
            prefixes.insert(l, prefixOf(*g));
    m_launchersSeen = nowSecs();
    if (prefixes.isEmpty())
        return;
    if (m_launchersBusy) {
        m_launchersAgain = true;
        return;
    }
    m_launchersBusy = true;
    QPointer<Library> self(this);
    QThreadPool::globalInstance()->start([self, prefixes] {
        QHash<QString, QList<Game>> found;
        for (auto it = prefixes.cbegin(); it != prefixes.cend(); ++it)
            if (!Launchers::program(it.key(), it.value()).isEmpty()) // not on a drive that isn't there
                found.insert(it.key(), Launchers::games(it.key(), it.value()));
        QMetaObject::invokeMethod(qApp, [self, found, prefixes] {
            if (!self)
                return;
            self->m_launchersBusy = false;
            for (auto it = found.cbegin(); it != found.cend(); ++it)
                if (const Game *g = self->m_model.find(Launchers::entryId(it.key())); g && g->installed && prefixOf(*g) == prefixes.value(it.key())) // removed meanwhile
                    self->mergeLauncher(it.key(), it.value());
            if (std::exchange(self->m_launchersAgain, false))
                self->scanLaunchers();
        }, Qt::QueuedConnection);
    });
}

bool Library::adoptLauncher(const QString &launcher, const QString &program, const QString &prefix)
{
    if (program.isEmpty())
        return false;
    const QString id = Launchers::entryId(launcher);
    const Game *old = m_model.find(id);
    Game g = old ? *old : Game();
    if (!old) {
        g.id = id;
        g.source = launcher;
        g.sourceId = u"launcher"_s;
        g.kind = u"tool"_s;
        g.added = nowSecs();
        g.proton = protonFor();
    }
    g.name = Launchers::nameOf(launcher);
    g.path = program;
    g.prefix = prefix;
    g.platform = u"windows"_s;
    g.installed = true;
    g.absent = false;
    update(g);
    scanLaunchers();
    return true;
}

// Opens a launcher, or hands the open one something to do.
bool Library::startLauncher(const QString &launcher, const QStringList &arguments)
{
    const QString name = Launchers::nameOf(launcher);
    const Game *found = m_model.find(Launchers::entryId(launcher));
    if (!found || !found->installed) {
        emit failed(tr("%1 has to be set up first, in Settings.").arg(name));
        return false;
    }
    Game g = *found;
    const QString program = Launchers::program(launcher, prefixOf(g)); // the EA app moves when it's updated
    if (program.isEmpty()) {
        emit failed(tr("%1 isn't in its folder any more: %2").arg(name, prefixOf(g)));
        return false;
    }
    if (g.path != program) {
        g.path = program;
        update(g);
    }
    const bool open = m_sessions.contains(g.id);
    const QString token = open ? m_sessions.value(g.id).token : QUuid::createUuid().toString(QUuid::WithoutBraces);
    QProcessEnvironment env = gameEnvironment(token);
    const QHash<QString, QString> extra = Launchers::environment(launcher);
    for (auto it = extra.cbegin(); it != extra.cend(); ++it)
        env.insert(it.key(), it.value());
    // Otherwise Proton first waits for everything in the Windows folder to be closed
    if (open)
        env.insert(u"PROTON_VERB"_s, u"runinprefix"_s);
    const QString umu = prepareWindows(g, env);
    if (umu.isEmpty())
        return false;
    const QStringList command = QStringList{ umu, program } + arguments;
    if (!open)
        return start(g, token, command, QFileInfo(program).absolutePath(), env);
    QProcess p;
    p.setProgram(command.first());
    p.setArguments(command.mid(1));
    p.setWorkingDirectory(QFileInfo(program).absolutePath());
    p.setProcessEnvironment(env);
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(logPath(g.id), QIODevice::Append);
    p.setProcessChannelMode(QProcess::MergedChannels);
    if (p.startDetached())
        return true;
    emit failed(tr("%1 couldn't be started.").arg(name));
    return false;
}

void Library::removeLauncher(const QString &launcher, bool everything)
{
    const Game *found = m_model.find(Launchers::entryId(launcher));
    if (!found)
        return;
    const Game g = *found;
    if (!m_model.state(g.id).isEmpty()) {
        emit failed(tr("Close %1 first.").arg(g.name));
        return;
    }
    QList<Game> out;
    for (const Game &o : m_model.games()) {
        if (o.source == launcher) {
            Game next = o;
            next.installed = false;
            next.absent = true;
            out << next;
        }
    }
    put(out);
    m_launchers.forget(launcher);
    if (everything && g.prefix.isEmpty())
        QThreadPool::globalInstance()->start([folder = prefixOf(g)] { QDir(folder).removeRecursively(); });
}

void Library::mergeOwned(const QList<Game> &owned)
{
    QList<Game> out;
    const qint64 now = nowSecs();
    bool isNew = false;
    for (const Game &g : owned) {
        const Game *old = m_model.find(g.id);
        Game next = old ? *old : g;
        next.playtime = std::max(next.playtime, g.playtime);
        next.lastPlayed = std::max(next.lastPlayed, g.lastPlayed);
        if (!old) {
            next.added = now;
            isNew = true;
        }
        out << next;
    }
    put(out);
    if (isNew)
        rescan(); // for their kinds and pictures
}

void Library::rescan()
{
    m_emulators.scan();
    if (m_scanning) {
        m_scanAgain = true;
        return;
    }
    m_scanning = true;
    emit scanningChanged();

    struct Result { Steam::Install install; Steam::User user; QList<Game> games; };
    // Games that aren't installed get their pictures looked up again too: Steam downloads
    // them as you browse your library there.
    QList<Game> others;
    for (const Game &g : m_model.games())
        if (g.source == "steam"_L1)
            others << g;
    QPointer<Library> self(this);
    QThreadPool::globalInstance()->start([self, others]() {
        Result r;
        r.install = Steam::find(QDir::homePath());
        QList<Game> pictures;
        if (r.install.isValid()) {
            r.user = Steam::currentUser(r.install.root);
            r.games = Steam::installedGames(r.install.root, r.user);
            QSet<QString> installed;
            for (const Game &g : r.games)
                installed.insert(g.id);
            for (Game g : others) {
                if (installed.contains(g.id))
                    continue;
                Steam::applyPictures(g, r.install.root, r.user);
                pictures << g;
            }
            Steam::applyPlaytime(pictures, r.install.root, r.user);
            Steam::applyKind(pictures, r.install.root);
        }
        QMetaObject::invokeMethod(qApp, [self, r, pictures]() {
            if (!self)
                return;
            Library *me = self;
            me->m_steam = r.install;
            me->m_backups.steam = r.install.root;
            me->m_storage.steam = r.install.root;
            me->m_user = r.user;
            // Without Steam (say, a drive that isn't mounted) everything stays as it was.
            if (r.install.isValid()) {
                me->mergeScan(r.games);
                QList<Game> out;
                for (const Game &p : pictures) {
                    if (const Game *now = me->m_model.find(p.id)) {
                        Game g = *now;
                        g.cover = p.cover;
                        g.hero = p.hero;
                        g.logo = p.logo;
                        if (!g.kindOwn)
                            g.kind = p.kind;
                        applyType(g);
                        g.playtime = std::max(g.playtime, p.playtime);
                        g.lastPlayed = std::max(g.lastPlayed, p.lastPlayed);
                        out << g;
                    }
                }
                me->put(out);
            }
            const bool first = !me->m_ready;
            me->m_scanning = false;
            me->m_ready = true;
            me->watchSteam();
            emit me->steamChanged();
            emit me->scanningChanged();
            me->m_stores.scan();
            me->scanLaunchers();
            me->scanMinecraft();
            if (first) {
                me->fetchOwned(true);
                for (const QString &store : { u"epic"_s, u"gog"_s, u"itch"_s, u"humble"_s })
                    me->m_stores.refresh(store, true);
            }
            me->m_online.fillIn();
            if (std::exchange(me->m_scanAgain, false))
                me->m_rescanTimer.start();
        }, Qt::QueuedConnection);
    });
}

void Library::watchSteam()
{
    if (!m_steam.isValid())
        return;
    const QStringList watched = m_watch.directories();
    QStringList paths;
    for (const QString &d : Steam::libraryFolders(m_steam.root))
        if (!watched.contains(d))
            paths << d;
    if (!paths.isEmpty())
        m_watch.addPaths(paths);
}

void Library::setSteamKey(const QString &key)
{
    const QString k = key.trimmed();
    static const QRegularExpression valid(u"^[0-9A-Fa-f]{32}$"_s);
    if (!k.isEmpty() && !valid.match(k).hasMatch()) {
        emit failed(tr("That doesn't look like a Steam Web API key. It has 32 characters, 0–9 and A–F."));
        return;
    }
    if (!Secrets::write(steamKeyName, k)) {
        emit failed(tr("The key couldn't be saved."));
        return;
    }
    m_steamKey = k;
    emit steamChanged();
    if (!k.isEmpty())
        fetchOwned();
}

void Library::fetchOwned(bool quiet)
{
    if (m_steamKey.isEmpty() || m_user.id64.isEmpty()) {
        if (!quiet)
            emit failed(m_steamKey.isEmpty() ? tr("Add your Steam Web API key first.") : tr("Sign in to Steam first, so Pelihalli knows which account is yours."));
        return;
    }
    // PELIHALLI_STEAM_API points this at a test server.
    QUrl url(qEnvironmentVariable("PELIHALLI_STEAM_API", u"https://api.steampowered.com"_s) + "/IPlayerService/GetOwnedGames/v1/"_L1);
    url.setQuery(QUrlQuery{ { u"key"_s, m_steamKey }, { u"steamid"_s, m_user.id64 }, { u"include_appinfo"_s, u"1"_s },
                            { u"include_played_free_games"_s, u"1"_s }, { u"format"_s, u"json"_s } });
    QNetworkRequest request(url);
    request.setTransferTimeout(20000);
    QNetworkReply *reply = m_net.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, quiet] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // Qt's own error text would show the address, and the key is in it.
        if (status == 401 || status == 403) {
            emit failed(tr("Steam didn't accept the Web API key. Check it in Settings."));
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            if (!quiet)
                emit failed(status ? tr("Steam answered with an error (%1). Try again later.").arg(status)
                                   : tr("Steam couldn't be reached."));
            return;
        }
        bool ok = false;
        const QList<Game> owned = Steam::parseOwned(reply->readAll(), &ok);
        if (!ok) {
            emit failed(tr("Steam didn't share the list of games. Check that the key belongs to the account you're signed in with."));
            return;
        }
        mergeOwned(owned);
        if (!quiet)
            emit message(tr("%n game(s) in your Steam library", nullptr, int(owned.size())));
    });
}

// ---- Playing

QString Library::logPath(const QString &id) const
{
    const QString state = qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + "/.local/state"_L1);
    const QString dir = state + "/pelihalli/logs"_L1;
    QDir().mkpath(dir);
    return dir + u'/' + QString(id).replace(u':', u'-').replace(u'/', u'-') + ".log"_L1;
}

QString Library::detailFolder(const QString &id) const
{
    return logPath(id).chopped(4) + "-proton"_L1;
}

bool Library::helps(const QString &id) const { return !QSettings().value(u"quietGames"_s).toStringList().contains(id); }

void Library::setHelps(const QString &id, bool on)
{
    QStringList quiet = QSettings().value(u"quietGames"_s).toStringList();
    quiet.removeAll(id);
    if (!on)
        quiet << id;
    QSettings().setValue(u"quietGames"_s, quiet);
}

void Library::stumble(const QString &id, const QString &text)
{
    if (helps(id))
        emit stumbled(id, text);
    else
        emit failed(text);
}

QString Library::playOnce(const QString &id, bool plain, bool detailed)
{
    m_next = { plain, detailed };
    const QString problem = play(id);
    m_next = {}; // when it didn't get that far
    return problem;
}

QVariantMap Library::trouble(const QString &id) const
{
    const Game *g = m_model.find(id);
    if (!g)
        return {};
    const bool steam = g->source == "steam"_L1, launched = g->fromLauncher() && !g->isLauncher();
    const QVariantMap extras = Extras::together(m_extras, Extras::parse(g->extras));
    const QVariantMap compat = m_compat.info(id);
    Trouble::Facts facts;
    facts.windows = isWindowsGame(*g);
    facts.steam = steam;
    facts.gamescope = !steam && !launched && extras.value(u"gamescope"_s).toBool() && Extras::tools().value(u"gamescope"_s).toBool();
    facts.mods = m_mods.active(id);
    if (steam || facts.windows) {
        facts.tier = compat.value(u"tier"_s).toString();
        facts.antiCheat = compat.value(u"antiCheat"_s).toString();
    }
    facts.missing = Trouble::missing(steam ? m_steamLines.state(id).value(u"now"_s).toString() : g->options);
    const QStorageInfo disk(steam || !facts.windows ? QDir::homePath() : QFileInfo::exists(prefixOf(*g)) ? prefixOf(*g) : dataDir());
    if (disk.isValid())
        facts.space = disk.bytesAvailable();

    // Steam and the launchers keep what their games say to themselves
    QString file = steam || launched ? QString() : logPath(id);
    QByteArray log = file.isEmpty() ? QByteArray() : Trouble::read(file);
    if (g->minecraft()) { // what's at logPath() is the launcher's
        facts.minecraft = true;
        file = Minecraft::gameFolder(g->path) + "/logs/latest.log"_L1;
        log = Trouble::read(file);
        if (const QString crash = Minecraft::crashReport(g->path, g->lastPlayed - 600); !crash.isEmpty()) {
            file = crash;
            log += '\n' + Trouble::read(crash);
        }
    }
    const QFileInfoList proton = file.isEmpty() ? QFileInfoList() : QDir(detailFolder(id)).entryInfoList({ u"*.log"_s }, QDir::Files, QDir::Time);
    const QByteArray detail = proton.isEmpty() ? QByteArray() : Trouble::read(proton.first().filePath());
    const Extras::Wrap w = Extras::wrap(extras, Extras::tools(), {}, facts.windows);
    return { { u"steam"_s, steam }, { u"windows"_s, facts.windows }, { u"launched"_s, launched }, { u"repairable"_s, g->fromStore() },
             { u"log"_s, Trouble::excerpt(log + '\n' + detail) }, { u"file"_s, detail.isEmpty() ? file : proton.first().filePath() },
             { u"detailed"_s, !detail.isEmpty() }, { u"found"_s, Trouble::look(log + '\n' + detail, facts) },
             { u"switches"_s, !steam && !launched && (!g->options.isEmpty() || !w.env.isEmpty() || !w.before.isEmpty()) } };
}

QString Library::troubleText(const QString &id) const
{
    const Game *g = m_model.find(id);
    QString text = (g ? m_model.nameOf(*g) + u'\n' : QString()) + trouble(id).value(u"log"_s).toStringList().join(u'\n');
    return text.replace(QDir::homePath(), "~"_L1);
}

QString Library::prefixOf(const Game &g)
{
    if (!g.prefix.isEmpty())
        return g.prefix;
    return dataDir() + "/prefixes/"_L1 + (g.id.startsWith("own:"_L1) ? g.id.mid(4) : QString(g.id).replace(u':', u'-').replace(u'/', u'-'));
}

QString Library::markerOf(const Game &g, const QString &name)
{
    return prefixOf(g) + "/.pelihalli-"_L1 + name + (g.prefix.isEmpty() ? QString() : u'-' + QString(g.id).replace(u':', u'-').replace(u'/', u'-'));
}

QString Library::prepareWindows(const Game &asked, QProcessEnvironment &env)
{
    const Game *launcher = asked.fromLauncher() && !asked.isLauncher() ? m_model.find(Launchers::entryId(asked.source)) : nullptr;
    const Game &game = launcher ? *launcher : asked;
    const QString umu = QStandardPaths::findExecutable(u"umu-run"_s);
    if (umu.isEmpty()) {
        emit failed(tr("Windows games need umu-launcher. Install it and try again."));
        return {};
    }
    const QString choice = game.proton.isEmpty() ? QSettings().value(u"defaultProton"_s).toString() : game.proton;
    if (choice.startsWith(u'/') && !QFileInfo::exists(choice + "/proton"_L1)) {
        emit failed(tr("%1 isn't installed any more. Choose another Proton version.").arg(QFileInfo(choice).fileName()));
        return {};
    }
    // Left unset, umu-launcher uses the newest UMU-Proton
    if (!choice.isEmpty())
        env.insert(u"PROTONPATH"_s, choice);
    // Each game has a Windows folder of its own
    if (!env.contains(u"WINEPREFIX"_s)) {
        QDir().mkpath(prefixOf(game));
        env.insert(u"WINEPREFIX"_s, prefixOf(game));
    }
    if (!env.contains(u"GAMEID"_s))
        env.insert(u"GAMEID"_s, u"umu-default"_s);
    // Mod loaders are libraries in the game's folder, which Wine would otherwise pass over
    if (const QStringList libraries = m_mods.overrides(asked.id); !libraries.isEmpty()) {
        const QString own = env.value(u"WINEDLLOVERRIDES"_s);
        env.insert(u"WINEDLLOVERRIDES"_s, libraries.join(u',') + "=n,b"_L1 + (own.isEmpty() ? QString() : u';' + own));
    }
    return umu;
}

void Library::runInPrefix(const QString &id, const QString &what)
{
    const Game *g = m_model.find(id);
    if (!g)
        return;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString umu = prepareWindows(*g, env);
    if (umu.isEmpty())
        return;
    const bool program = what.startsWith(u'/');
    QProcess p;
    p.setProgram(umu);
    p.setArguments(program ? QStringList{ what } : what.split(u' ', Qt::SkipEmptyParts));
    if (program)
        p.setWorkingDirectory(QFileInfo(what).absolutePath());
    p.setProcessEnvironment(env);
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(logPath(id + "-tools"_L1));
    p.setProcessChannelMode(QProcess::MergedChannels);
    if (p.startDetached())
        emit message(tr("Starting it with %1's Proton. The first time can take a while.").arg(g->name));
    else
        emit failed(tr("umu-launcher couldn't be started."));
}

void Library::openPrefix(const QString &id)
{
    const Game *g = m_model.find(id);
    if (!g)
        return;
    const QString drive = prefixOf(*g) + "/drive_c"_L1;
    if (QFileInfo::exists(drive))
        QDesktopServices::openUrl(QUrl::fromLocalFile(drive));
    else
        emit failed(tr("There's no Windows folder yet. It's made the first time the game runs."));
}

bool Library::isWindowsGame(const Game &g)
{
    if (g.fromLauncher())
        return g.isLauncher() || g.installed;
    return g.fromStore() ? g.platform == "windows"_L1 && (g.installed || !g.path.isEmpty()) : g.source == "own"_L1 && !g.emulated() && isWindowsProgram(g.path);
}

bool Library::isWindowsProgram(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    return ext == "exe"_L1 || ext == "msi"_L1 || ext == "bat"_L1;
}

QString Library::play(const QString &id)
{
    const Game *found = m_model.find(id);
    if (!found || !m_model.state(id).isEmpty() || m_stores.busy(id))
        return {};
    const Game g = *found;
    const Once once = std::exchange(m_next, {});
    m_once.remove(id);
    if (once.plain || once.detailed)
        m_once.insert(id, once);
    auto fail = [this](const QString &why) { emit failed(why); return u"error"_s; };

    if (m_storage.moves(id))
        return fail(tr("%1 is being moved.").arg(g.name));
    if (g.installed && m_mods.working(id))
        return fail(tr("The mods of %1 aren't ready yet.").arg(g.name));

    if (g.source == "steam"_L1) {
        if (!m_steam.isValid())
            return fail(tr("Steam wasn't found on this computer."));
        const QStringList loader = g.installed ? m_mods.arguments(id) : QStringList();
        const QStringList cmd = !loader.isEmpty() ? Steam::launch(m_steam, g.sourceId, loader) : Steam::command(m_steam, g.installed ? u"rungameid"_s : u"install"_s, g.sourceId);
        if (QStandardPaths::findExecutable(cmd.first()).isEmpty())
            return fail(tr("The “%1” command wasn't found.").arg(cmd.first()));
        QProcess p;
        p.setProgram(cmd.first());
        p.setArguments(cmd.mid(1));
        // From here on, so an earlier start isn't mistaken for this one
        const Waiting waiting{ Steam::LogTail(m_steam.root + "/logs/gameprocess_log.txt"_L1), Steam::LogTail(m_steam.root + "/logs/console_log.txt"_L1) };
        m_steamLines.apply(); // the last chance, if this opens Steam
        // Steam prints a lot, and may keep running after this
        p.setStandardOutputFile(QProcess::nullDevice());
        p.setStandardErrorFile(QProcess::nullDevice());
        if (g.installed)
            beginDisplay(g);
        if (!p.startDetached()) {
            followDisplay();
            return fail(tr("Steam couldn't be started."));
        }
        if (g.installed) {
            m_starting.insert(id, nowSecs());
            m_waiting.insert(id, waiting);
            m_model.setState(id, u"starting"_s);
            ++m_revision;
            emit revisionChanged();
            m_pollTimer.start(startingPoll);
        } else {
            emit message(tr("Steam is opening the install window for %1").arg(g.name));
        }
        return {};
    }

    if (g.isLauncher())
        return startLauncher(g.source, {}) ? QString() : u"error"_s;
    if (g.fromLauncher()) {
        if (g.installed)
            beginDisplay(g);
        if (!startLauncher(g.source, Launchers::arguments(g, !g.installed))) {
            followDisplay();
            return u"error"_s;
        }
        if (g.installed) { // it's running once its own program is
            m_starting.insert(id, nowSecs());
            m_model.setState(id, u"starting"_s);
            m_pollTimer.start(playingPoll);
            ++m_revision;
            emit revisionChanged();
        } else {
            emit message(tr("%1 is opening the install window for %2").arg(Launchers::nameOf(g.source), g.name));
        }
        return {};
    }

    if (g.minecraft()) {
        const Minecraft::Launcher *l = launcherOf(g);
        if (!l || !g.installed)
            return fail(tr("%1 isn't there any more.").arg(g.name));
        if (!run(g, Minecraft::startCommand(*l, g.sourceId.section(u'/', 1)), QDir::homePath(), QProcessEnvironment::systemEnvironment(), l->flatpak))
            return u"error"_s;
        m_starting.insert(id, nowSecs()); // it's running once Java is, which can take a while when there's something to download
        m_model.setState(id, u"starting"_s);
        m_pollTimer.start(playingPoll);
        ++m_revision;
        emit revisionChanged();
        return {};
    }

    if (g.fromStore()) {
        if (!g.installed)
            return fail(tr("%1 isn't installed.").arg(g.name));
        const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_preparing.insert(id, token);
        m_model.setState(id, u"starting"_s);
        ++m_revision;
        emit revisionChanged();
        m_stores.prepare(id, [this, id, token](const Stores::Launch &launch, const QString &error) {
            if (m_preparing.value(id) != token) // stopped meanwhile
                return;
            if (const Game *game = m_model.find(id); error.isEmpty() && game && m_galaxy.wanted(*game)) {
                m_achievements.open(id); // the names for what unlocks
                m_galaxy.begin(id, [this, id, token, launch](bool works) {
                    if (m_preparing.value(id) != token)
                        return;
                    Stores::Launch with = launch;
                    if (works)
                        with.setup << m_galaxy.steps();
                    setUp(id, token, with, 0);
                });
            } else if (error.isEmpty()) {
                setUp(id, token, launch, 0);
            } else {
                stopPreparing(id);
                if (const Game *game = m_model.find(id))
                    emit failed(game->name + ": "_L1 + error);
            }
        });
        return {};
    }

    const QFileInfo file(g.path);
    if (!Emulators::there(g))
        return fail(tr("%1 isn't there any more.").arg(g.path));
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QProcessEnvironment env = gameEnvironment(token);
    if (g.emulated()) {
        Emulators::Start how = m_emulators.start(g.platform, g.path, g.proton);
        if (!how.error.isEmpty())
            return fail(how.error);
        m_emulatorsOn.insert(id, how.name);
        if (how.retro && !once.plain)
            for (const QString &a : m_states.prepare(id, token, g.platform, g.path, how.about))
                how.command.insert(how.command.indexOf("-L"_L1), a);
        return start(g, token, how.command, file.absolutePath(), env, how.flatpak) ? QString() : u"error"_s;
    }
    QStringList cmd;
    if (isWindowsProgram(g.path)) {
        const QString umu = prepareWindows(g, env);
        if (umu.isEmpty())
            return u"error"_s;
        cmd << umu;
    } else if (!file.isExecutable()) {
        return u"notExecutable"_s;
    }
    cmd << file.absoluteFilePath() << m_mods.arguments(id);
    return start(g, token, cmd, g.workdir.isEmpty() ? file.absolutePath() : g.workdir, env) ? QString() : u"error"_s;
}

QProcessEnvironment Library::gameEnvironment(const QString &token)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(u"PELIHALLI_SESSION"_s, token);
    // Buttons set up in Pelihalli count in games that use SDL, and through Wine in most Windows games
    if (const QString pads = Calibration::saved().join(u'\n'); !pads.isEmpty() && !env.contains(u"SDL_GAMECONTROLLERCONFIG"_s))
        env.insert(u"SDL_GAMECONTROLLERCONFIG"_s, pads);
    return env;
}

QProcessEnvironment Library::storeEnvironment(const Game &g, const QString &token, const Stores::Launch &launch)
{
    QProcessEnvironment env = gameEnvironment(token);
    for (auto it = launch.env.cbegin(); it != launch.env.cend(); ++it)
        env.insert(it.key(), it.value());
    // The set-up program lives somewhere else than the game; both have to be visible to Proton
    const QString more = env.value(u"STEAM_COMPAT_LIBRARY_PATHS"_s);
    env.insert(u"STEAM_COMPAT_LIBRARY_PATHS"_s, more.isEmpty() ? g.path : more + u':' + g.path);
    return env;
}

// Runs what a store's game has to have run once in its Windows folder, one after the other,
// and then the game.
void Library::setUp(const QString &id, const QString &token, const Stores::Launch &asked, qsizetype step)
{
    const Game *found = m_model.find(id);
    if (!found)
        return;
    const Game g = *found;
    Stores::Launch launch = asked;
    QProcessEnvironment env = storeEnvironment(g, token, launch);
    const bool windows = isWindowsGame(g);
    QString umu;
    if (windows) {
        umu = prepareWindows(g, env);
        if (umu.isEmpty()) {
            stopPreparing(id);
            return;
        }
    }
    const QString marker = markerOf(g, u"setup"_s);
    if (windows && step == 0) {
        // What has been done already is left out
        QFile f(marker);
        const bool done = f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.readAll()) == launch.setupKey;
        launch.setup.removeIf([&](const Stores::Step &s) { return s.once.isEmpty() ? done : QFile::exists(markerOf(g, s.once)); });
        if (std::any_of(launch.setup.cbegin(), launch.setup.cend(), [](const Stores::Step &s) { return s.once.isEmpty(); }))
            emit message(tr("Setting up %1 for its first start. This can take a few minutes.").arg(g.name));
    }
    if (windows && step < launch.setup.size()) {
        const Stores::Step s = launch.setup.at(step);
        if (const QString to = prefixOf(g) + "/drive_c"_L1 + s.to; !s.file.isEmpty() && !QFile::exists(to)) {
            QDir().mkpath(QFileInfo(to).path());
            QFile::copy(s.file, to);
        }
        auto *p = new QProcess(this);
        p->setProgram(umu);
        p->setArguments(s.command);
        p->setWorkingDirectory(s.workdir);
        p->setProcessEnvironment(env);
        p->setStandardInputFile(QProcess::nullDevice());
        p->setStandardOutputFile(logPath(id + "-setup"_L1), step ? QIODevice::Append : QIODevice::Truncate);
        p->setProcessChannelMode(QProcess::MergedChannels);
        auto then = [this, p, id, token, launch, step, marker] {
            p->deleteLater();
            if (m_preparing.value(id) != token)
                return;
            // A step that didn't work is in the log; the game may well run without it
            const auto note = [](const QString &path, const QString &text) {
                if (QFile f(path); f.open(QIODevice::WriteOnly))
                    f.write(text.toUtf8());
            };
            const Game *now = m_model.find(id);
            const QString once = launch.setup.at(step).once, next = step + 1 < launch.setup.size() ? launch.setup.at(step + 1).once : u"."_s;
            if (once.isEmpty() && !next.isEmpty()) // the last of the game's own
                note(marker, launch.setupKey);
            else if (now && !once.isEmpty() && once != next)
                note(markerOf(*now, once), u"1"_s);
            setUp(id, token, launch, step + 1);
        };
        connect(p, &QProcess::finished, this, then);
        connect(p, &QProcess::errorOccurred, this, [then](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) then(); });
        p->start();
        return;
    }

    // The game is only there now
    if (launch.again) {
        m_stores.prepare(id, [this, id, token](const Stores::Launch &fresh, const QString &error) {
            if (m_preparing.value(id) != token)
                return;
            if (error.isEmpty() && !fresh.again) {
                setUp(id, token, fresh, 0);
                return;
            }
            stopPreparing(id);
            if (const Game *game = m_model.find(id))
                emit failed(game->name + ": "_L1 + (error.isEmpty() ? tr("Its installer couldn't be run.") : error));
        });
        return;
    }

    // The saves come right before the game. They can take a while, or ask something, and Epic's
    // pass for starting only lasts a few minutes, so an old one is asked for again.
    m_saves.beforePlay(id, [this, id, token, launch] {
        if (m_preparing.value(id) != token) // stopped meanwhile
            return;
        if (!id.startsWith("epic:"_L1) || launch.made.secsTo(QDateTime::currentDateTime()) < 60) {
            this->launch(id, token, launch);
            return;
        }
        m_stores.prepare(id, [this, id, token](const Stores::Launch &fresh, const QString &error) {
            if (m_preparing.value(id) != token)
                return;
            if (error.isEmpty()) {
                this->launch(id, token, fresh);
                return;
            }
            stopPreparing(id);
            if (const Game *game = m_model.find(id))
                emit failed(game->name + ": "_L1 + error);
        });
    });
}

void Library::launch(const QString &id, const QString &token, const Stores::Launch &launch)
{
    const Game *found = m_model.find(id);
    if (!found)
        return;
    const Game g = *found;
    QProcessEnvironment env = storeEnvironment(g, token, launch);
    const bool windows = isWindowsGame(g);
    QString umu;
    if (windows) {
        umu = prepareWindows(g, env);
        if (umu.isEmpty()) {
            stopPreparing(id);
            return;
        }
    }
    if (!windows) {
        QFile f(launch.command.first());
        if (!QFileInfo(f).isExecutable()) // GOG's archives sometimes lose the permission
            f.setPermissions(f.permissions() | QFile::ExeOwner | QFile::ExeUser);
    }
    m_preparing.remove(id);
    m_model.setState(id, {});
    if (!start(g, token, (windows ? QStringList{ umu } : QStringList()) + launch.command, launch.workdir, env)) {
        ++m_revision;
        emit revisionChanged();
    }
}

void Library::stopPreparing(const QString &id)
{
    m_preparing.remove(id);
    m_model.setState(id, {});
    ++m_revision;
    emit revisionChanged();
}

// Whether games write down their frame rate for the overlay
static bool measures()
{
    const QSettings s;
    return s.value(u"overlayFps"_s, false).toBool() && s.value(u"overlay"_s, true).toBool();
}

bool Library::run(const Game &g, const QStringList &command, const QString &workdir, const QProcessEnvironment &environment, bool flatpak)
{
    const QString id = g.id;
    const Once once = m_once.take(id);
    QVariantMap defaults = once.plain ? QVariantMap() : m_extras;
    if (g.emulated()) // they keep the console's own speed, which a limit for all games would upset
        defaults.remove(u"fps"_s);
    if (!once.plain)
        beginDisplay(g);
    const QSize screen = m_display.size().isValid() ? m_display.size() : screenSize();
    QVariantMap switches = Extras::together(defaults, once.plain ? QVariantMap() : Extras::parse(g.extras));
    if (measures() && !flatpak && !once.plain) { // which couldn't write there
        QDir().mkpath(Performance::folder());
        Performance::clean();
        switches[u"measure"_s] = true;
        switches[u"number"_s] = Performance::wanted() == Performance::Number;
    }
    // The launchers are left alone: the switches are for games
    const Extras::Wrap extras = g.isLauncher() ? Extras::Wrap()
        : Extras::wrap(switches, Extras::tools(), screen, isWindowsGame(g) || flatpak);
    QProcessEnvironment env = environment;
    if (!once.plain)
        m_layouts.begin(g, env);
    const QStringList cmd = extras.before + Host::fit(command, env);
    for (const auto &[key, value] : extras.env)
        env.insert(key, value);
    QDir(detailFolder(id)).removeRecursively();
    if (once.detailed && isWindowsGame(g)) {
        QDir().mkpath(detailFolder(id));
        env.insert(u"PROTON_LOG"_s, u"1"_s);
        env.insert(u"PROTON_LOG_DIR"_s, detailFolder(id));
    }
    QProcess p;
    p.setProgram(u"/bin/sh"_s);
    // The shell stays around a Flatpak: it can always be seen from here, whatever the sandbox hides
    p.setArguments({ u"-c"_s, Processes::shellCommand(once.plain ? QString() : g.options, cmd) + (flatpak ? "\nexit $?"_L1 : ""_L1) });
    p.setWorkingDirectory(workdir);
    p.setProcessEnvironment(env);
    const QString commands = m_states.input(id);
    p.setStandardInputFile(commands.isEmpty() ? QProcess::nullDevice() : commands);
    p.setStandardOutputFile(logPath(id));
    p.setProcessChannelMode(QProcess::MergedChannels);
    if (!p.startDetached()) {
        followDisplay();
        emit failed(tr("%1 couldn't be started.").arg(g.name));
        return false;
    }
    return true;
}

bool Library::start(const Game &g, const QString &token, const QStringList &command, const QString &workdir, const QProcessEnvironment &environment, bool flatpak)
{
    if (!run(g, command, workdir, environment, flatpak))
        return false;
    const QString id = g.id;
    Session s;
    s.token = token;
    s.gameId = id;
    s.started = s.seen = nowSecs();
    s.base = g.playtime;
    m_sessions.insert(id, s);
    m_db.startSession(s);
    m_achievements.open(id);
    Game played = g;
    played.lastPlayed = s.started;
    m_model.setState(id, u"running"_s);
    update(played);
    m_pollTimer.start(playingPoll);
    return true;
}

bool Library::makeExecutable(const QString &id)
{
    const Game *g = m_model.find(id);
    if (!g || g->source != "own"_L1)
        return false;
    QFile f(g->path);
    if (f.setPermissions(f.permissions() | QFile::ExeOwner | QFile::ExeUser))
        return true;
    emit failed(tr("The file's permissions couldn't be changed."));
    return false;
}

void Library::mergeEmulated(const QList<Game> &games)
{
    QList<Game> out;
    QSet<QString> seen;
    for (Game g : games) {
        seen.insert(g.id);
        if (const Game *old = m_model.find(g.id)) {
            Game next = merged(*old, g);
            next.options = old->options;
            next.gridId = old->gridId;
            next.gridName = old->gridName;
            out << next;
        } else {
            g.added = nowSecs();
            out << g;
        }
    }
    for (const Game &g : m_model.games()) {
        if (g.source != "rom"_L1 || seen.contains(g.id))
            continue;
        Game next = g; // its playtime is kept for when it's back
        next.installed = false;
        next.absent = true;
        out << next;
    }
    put(out);
    m_online.fillIn();
}

QVariantList Library::recent(int count, int) const
{
    QList<const Game *> played;
    for (const Game &g : m_model.games())
        if (g.lastPlayed > 0 && !g.hidden && g.kind == "game"_L1 && !g.isLauncher() && !Steam::isTool(g.sourceId, g.name))
            played << &g;
    std::sort(played.begin(), played.end(), [](const Game *a, const Game *b) { return a->lastPlayed > b->lastPlayed; });
    QVariantList out;
    QSet<QString> seen;
    for (const Game *g : std::as_const(played)) {
        const QString lead = m_model.lead(g->id);
        const Game *shown = m_model.find(lead);
        if (!shown || shown->hidden || seen.contains(lead))
            continue;
        if (!shown->installed) // another copy may be
            shown = g;
        if (!shown->installed)
            continue;
        seen.insert(lead);
        out << QVariantMap{ { u"id"_s, shown->id }, { u"name"_s, shown->name } };
        if (out.size() == count)
            break;
    }
    return out;
}

QVariantList Library::consoles(int) const
{
    QSet<QString> here;
    for (const Game &g : m_model.games())
        if (g.emulated() && (!g.absent || g.installed))
            here.insert(g.platform);
    QVariantList out;
    for (const Emulators::Console &c : Emulators::consoles())
        if (here.contains(c.id))
            out << QVariantMap{ { u"id"_s, c.id }, { u"name"_s, c.name } };
    return out;
}

void Library::stop(const QString &id)
{
    if (const QString token = m_preparing.value(id); !token.isEmpty()) {
        stopPreparing(id);
        for (qint64 pid : Processes::scan().tokens.value(token))
            ::kill(pid_t(pid), SIGTERM);
        return;
    }
    const Game *g = m_model.find(id);
    const bool launched = g && g->startsElsewhere();
    if ((launched || id.startsWith("steam:"_L1)) && m_starting.remove(id)) { // no longer waited for; it may still come up
        m_model.setState(id, {});
        ++m_revision;
        emit revisionChanged();
    }
    if (!m_sessions.contains(id))
        return;
    // Looked up now rather than from the last poll, so a reused process id is never hit
    const Processes::Running running = Processes::scan();
    QList<qint64> pids;
    if (id.startsWith("steam:"_L1)) {
        // All but the one of Steam's that waits for the rest
        pids = Processes::descendants(running.steam.value(id.mid(6)));
    } else {
        pids = launched ? running.in(g->path) : running.tokens.value(m_sessions.value(id).token);
    }
    const bool again = m_model.state(id) == "stopping"_L1;
    if (g && g->emulated() && !again) {
        // The shell and the sandbox around it would take the emulator down with them, before it
        // could save. They end by themselves once it's gone.
        static const QStringList around{ u"sh"_s, u"bash"_s, u"dash"_s, u"busybox"_s, u"bwrap"_s, u"flatpak"_s, u"flatpak-bwrap"_s, u"xdg-dbus-proxy"_s, u"flatpak-dbus-proxy"_s };
        QList<qint64> inner = pids;
        inner.removeIf([](qint64 pid) { return around.contains(QFile::symLinkTarget(u"/proc/%1/exe"_s.arg(pid)).section(u'/', -1)); });
        if (!inner.isEmpty())
            pids = inner;
    }
    for (qint64 pid : pids)
        ::kill(pid_t(pid), again ? SIGKILL : SIGTERM);
    if (!(g && g->emulated()))
        stopMissed(id, m_sessions.value(id).token, pids, Processes::sinceBoot(), 300);
    m_model.setState(id, u"stopping"_s);
    ++m_revision;
    emit revisionChanged();
    m_pollTimer.start(500);
}

// A process that was just beginning when the others were told to close isn't among them, and would keep
// the game going. What only began afterwards is left alone: it may be saving something.
void Library::stopMissed(const QString &id, const QString &token, const QList<qint64> &told, qint64 when, int after)
{
    QTimer::singleShot(after, this, [=, this] {
        if (m_sessions.value(id).token != token || m_model.state(id) != "stopping"_L1)
            return;
        const Game *g = m_model.find(id);
        if (!g)
            return;
        const Processes::Running running = Processes::scan();
        QList<qint64> all = told;
        const QList<qint64> now = id.startsWith("steam:"_L1) ? Processes::descendants(running.steam.value(id.mid(6))) : pidsOf(*g, running, token);
        for (qint64 pid : now) {
            if (told.contains(pid))
                continue;
            if (const qint64 began = Processes::began(pid); began && began <= when) {
                ::kill(pid_t(pid), SIGTERM);
                all << pid;
            }
        }
        if (after < 3000)
            stopMissed(id, token, all, when, after * 4);
    });
}

void Library::poll()
{
    if (m_polling || (m_sessions.isEmpty() && m_starting.isEmpty() && !m_steam.isValid() && m_minecraft.isEmpty()))
        return;
    m_polling = true;
    QPointer<Library> self(this);
    QThreadPool::globalInstance()->start([self]() {
        const Processes::Running running = Processes::scan();
        QMetaObject::invokeMethod(qApp, [self, running]() {
            if (!self)
                return;
            self->m_polling = false;
            const qint64 ms = self->m_clock.elapsed();
            // Whole seconds; the remainder stays on the clock for next time
            const qint64 elapsed = (ms - self->m_counted) / 1000;
            self->m_counted += elapsed * 1000;
            self->track(running, nowSecs(), elapsed);
        }, Qt::QueuedConnection);
    });
}

// Whether Steam games that are being started still are. Steam writes down when one closes again, also
// when that was too quick to be seen running, and when it gives up.
void Library::watchSteam(const QSet<QString> &up, const QSet<QString> &settingUp, qint64 now)
{
    for (auto it = m_waiting.begin(); it != m_waiting.end();) {
        const QString id = it.key();
        if (up.contains(id) || !m_starting.contains(id)) {
            it = m_waiting.erase(it);
            continue;
        }
        const Steam::Progress p = Steam::progress(it->games.lines() + it->console.lines(), id.mid(6));
        // An install script comes before the game, can take minutes and ends like a game does
        const bool script = settingUp.contains(id.mid(6));
        it->script = it->script || script || p.script;
        if (p.active || script) {
            m_starting[id] = now;
            it->done = p.done && !script ? now : 0;
        }
        const bool missed = it->done && now - it->done >= doneGrace;
        if (!(p.ended && !it->script) && !p.failed && !missed) {
            ++it;
            continue;
        }
        const Game *g = m_model.find(id);
        const QString name = g ? g->name : QString();
        m_starting.remove(id);
        m_model.setState(id, QString());
        it = m_waiting.erase(it);
        ++m_revision;
        emit revisionChanged();
        stumble(id, p.failed ? tr("Steam couldn't start %1").arg(name) : tr("%1 closed right after starting").arg(name));
    }
}

void Library::track(const Processes::Running &running, qint64 now, qint64 elapsed)
{
    bool changed = false;
    QList<Game> updates;

    // Games of Steam and the launchers that have come up, whether started here or there
    QSet<QString> up;
    for (auto it = running.steam.cbegin(); it != running.steam.cend(); ++it)
        up.insert("steam:"_L1 + it.key());
    if (!running.programs.isEmpty())
        for (const Game &g : m_model.games())
            if (g.startsElsewhere() && g.installed && !running.in(g.path).isEmpty())
                up.insert(g.id);
    for (const QString &id : std::as_const(up)) {
        const Game *g = m_model.find(id);
        if (!g || m_sessions.contains(id))
            continue;
        Session s;
        s.token = QUuid::createUuid().toString(QUuid::WithoutBraces);
        s.gameId = id;
        s.started = s.seen = now;
        s.base = g->playtime;
        s.fromHere = m_starting.contains(id);
        s.seconds = -elapsed; // it started some time after the last look, so this round doesn't count
        m_sessions.insert(id, s);
        m_db.startSession(s);
        m_achievements.open(id); // to know afterwards what's new
        beginDisplay(*g); // nothing new when it was started from here
    }

    watchSteam(up, running.settingUp, now);
    for (auto it = m_sessions.begin(); it != m_sessions.end();) {
        Session &s = *it;
        const QString id = it.key();
        const Game *g = m_model.find(id);
        const bool steam = id.startsWith("steam:"_L1), launched = g && g->startsElsewhere();
        const bool alive = steam || launched ? up.contains(id) : running.tokens.contains(s.token);
        if (alive && g) {
            // Picked up again after Pelihalli was closed: it kept running all along
            s.seconds += s.resumed ? std::max<qint64>(0, now - s.seen) : elapsed;
            s.resumed = false;
            s.seenOnce = true;
            s.seen = now;
            Game next = *g;
            next.playtime = std::max(next.playtime, s.base + s.seconds);
            next.lastPlayed = now;
            if (next != *g)
                m_model.put(next); // saved by flush()
            m_starting.remove(id);
            if (m_model.state(id) != "stopping"_L1)
                m_model.setState(id, u"running"_s);
            changed = true;
            ++it;
            continue;
        }
        if (g && !steam && !launched && !s.seenOnce && !s.resumed && now - s.started < ownStartGrace) {
            ++it;
            continue;
        }
        const bool stopped = m_model.state(id) == "stopping"_L1;
        const bool shortLived = (steam ? s.fromHere : !launched) && !s.resumed && !stopped && s.seconds < 5;
        m_db.endSession(s.token, s.seen, std::min(s.before + s.seconds, s.seen - s.started));
        if (g) {
            updates << *g;
            m_model.setState(id, QString());
            if (g->fromStore())
                m_saves.afterPlay(id);
            m_backups.afterPlay(id);
            m_achievements.afterPlay(id);
            m_captures.look();
            m_mods.afterPlay(id);
            if (g->minecraft() && !stopped && !Minecraft::crashReport(g->path, s.started).isEmpty())
                stumble(id, tr("%1 crashed").arg(g->name));
            if (shortLived)
                stumble(id, tr("%1 closed right after starting").arg(g->name));
        }
        changed = true;
        if (id.endsWith(":launcher"_L1))
            m_launchersSeen = 0; // it may have installed something
        if (steam)
            QTimer::singleShot(15000, this, &Library::rescan); // Steam has its own number by then
        it = m_sessions.erase(it);
    }
    if (!updates.isEmpty())
        m_db.saveAll(updates);
    // What was waiting to be played no longer is
    for (const QString &id : m_sessions.keys())
        if (m_model.status(id) == "next"_L1 && m_sessions.value(id).seenOnce)
            setStatus(id, u"playing"_s);
    {
        QHash<QString, QList<qint64>> playing;
        for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it) {
            const Game *g = m_model.find(it.key());
            if (!g || g->kind != "game"_L1)
                continue;
            const QList<qint64> pids = pidsOf(*g, running, it->token);
            if (!pids.isEmpty())
                playing.insert(it.key(), pids);
        }
        QSet<qint64> all;
        for (const QList<qint64> &pids : std::as_const(playing))
            all.unite(QSet<qint64>(pids.cbegin(), pids.cend()));
        if (std::exchange(m_gamePids, all) != all) {
            m_hotkey.refresh(); // its window may have been there first
            m_volume.again();
        }
        followVolume();
        if (m_gameMode.enabled())
            m_gameMode.follow(playing);
        QHash<QString, Reports::Running> reported;
        for (auto it = playing.cbegin(); it != playing.cend(); ++it)
            if (const Session &s = m_sessions[it.key()]; true)
                reported.insert(it.key(), { s.token, s.started, s.seconds, *it, m_emulatorsOn.value(it.key()), m_display.size().isValid() ? m_display.size() : screenSize() });
        m_reports.follow(reported);
        m_states.follow(QSet<QString>(m_sessions.keyBegin(), m_sessions.keyEnd()));
        QList<Game> on;
        for (const QString &id : m_sessions.keys() + m_starting.keys())
            if (const Game *g = m_model.find(id))
                on << *g;
        m_layouts.follow(on);
    }

    for (auto it = m_starting.begin(); it != m_starting.end();) {
        if (now - *it > (it.key().startsWith("steam:"_L1) ? startGrace : launcherGrace)) { // cancelled in Steam, or it never started
            m_model.setState(it.key(), QString());
            m_waiting.remove(it.key());
            it = m_starting.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }

    followDisplay();
    if (now - m_lastFlush >= 30)
        flush();
    const bool launcherOpen = std::any_of(m_sessions.keyBegin(), m_sessions.keyEnd(), [](const QString &id) { return id.endsWith(":launcher"_L1); });
    if (!m_launchersSeen || (launcherOpen && now - m_launchersSeen >= launcherLook))
        scanLaunchers();
    m_pollTimer.setInterval(!m_waiting.isEmpty() ? startingPoll : m_sessions.isEmpty() && m_starting.isEmpty() ? idlePoll : playingPoll);
    if (changed) {
        ++m_revision;
        emit revisionChanged();
    }
}

QList<qint64> Library::pidsOf(const Game &g, const Processes::Running &running, const QString &token)
{
    return g.source == "steam"_L1 ? running.steam.value(g.sourceId) : g.startsElsewhere() ? running.in(g.path) : running.tokens.value(token);
}

void Library::chime(bool rare) { Chime::play(rare); }
bool Library::canChime() { return Chime::canPlay(); }

// How loud a game was made in the overlay counts the next time as well. It's kept by game and not by
// program, as many share a name for that, such as Wine's.
void Library::followVolume()
{
    QString id;
    for (auto it = m_sessions.cbegin(); it != m_sessions.cend() && id.isEmpty(); ++it)
        if (const Game *g = m_model.find(it.key()); g && g->kind == "game"_L1)
            id = it.key();
    if (id == m_loudGame)
        return;
    m_loudGame = id;
    m_volume.keep(-1);
    if (!id.isEmpty())
        m_volume.keep(QSettings().value("gameVolume/"_L1 + id, -1).toInt());
}

int Library::sessionSeconds(const QString &id) const
{
    const auto it = m_sessions.constFind(id);
    return it == m_sessions.cend() ? 0 : int(it->before + std::max<qint64>(0, it->seconds));
}

bool Library::isGameProcess(qint64 pid) const
{
    if (pid <= 1)
        return false;
    if (m_gamePids.contains(pid))
        return true;
    const QList<qint64> above = Processes::ancestors(pid);
    if (std::any_of(above.cbegin(), above.cend(), [this](qint64 p) { return m_gamePids.contains(p); }))
        return true;
    // In Steam's launch options Gamescope starts the game, and shows its window
    QFile name(u"/proc/%1/comm"_s.arg(pid));
    return name.open(QIODevice::ReadOnly) && name.readAll().startsWith("gamescope")
           && std::any_of(m_gamePids.cbegin(), m_gamePids.cend(), [pid](qint64 p) { return Processes::ancestors(p).contains(pid); });
}

void Library::beginDisplay(const Game &g)
{
    if (g.kind == "game"_L1 && !g.isLauncher())
        m_display.begin(g.id, g.name, Extras::together(m_extras, Extras::parse(g.extras)));
}

void Library::followDisplay()
{
    if (m_display.changedFor().isEmpty())
        return;
    QSet<QString> on(m_sessions.keyBegin(), m_sessions.keyEnd());
    on.unite(QSet<QString>(m_starting.keyBegin(), m_starting.keyEnd()));
    m_display.follow(on);
}

void Library::flush()
{
    m_lastFlush = nowSecs();
    QList<Game> games;
    for (const Session &s : std::as_const(m_sessions)) {
        if (s.resumed)
            continue;
        m_db.touchSession(s.token, s.seen, std::min(s.before + s.seconds, s.seen - s.started));
        if (const Game *g = m_model.find(s.gameId))
            games << *g;
    }
    if (!games.isEmpty())
        m_db.saveAll(games);
}

// ---- Editing

void Library::setMerging(bool on)
{
    if (on == m_model.merging())
        return;
    m_model.setMerging(on);
    ++m_revision;
    emit revisionChanged();
}

void Library::setTellShell(bool on)
{
    if (on == m_gameMode.enabled())
        return;
    m_gameMode.setEnabled(on);
    emit tellShellChanged();
}

// Changes every copy of a game
void Library::each(const QString &id, const std::function<void(Game &)> &change)
{
    if (!m_model.find(id))
        return;
    QList<Game> out;
    for (const QString &c : m_model.copies(id)) {
        out << *m_model.find(c);
        change(out.last());
    }
    put(out);
}

void Library::setStatus(const QString &id, const QString &status)
{
    each(id, [&status](Game &g) { g.status = status; });
}

void Library::setExtra(const QString &id, const QString &key, const QVariant &value)
{
    auto change = [&](QVariantMap extras) {
        if (value.isValid() && !value.isNull())
            extras.insert(key, value);
        else
            extras.remove(key);
        return extras;
    };
    if (id.isEmpty()) {
        m_extras = change(m_extras);
        QSettings().setValue(u"extras"_s, Extras::write(m_extras));
        emit extrasChanged();
        return;
    }
    if (const Game *g = m_model.find(id)) {
        Game next = *g;
        next.extras = Extras::write(change(Extras::parse(g->extras)));
        update(next);
        m_steamLines.follow();
    }
}

QVariantMap Library::steamSwitches(const Game &g) const
{
    QVariantMap switches = Extras::together(m_extras, Extras::parse(g.extras));
    if (measures()) {
        QDir().mkpath(Performance::folder());
        switches[u"measure"_s] = true;
        switches[u"number"_s] = Performance::wanted() == Performance::Number;
    }
    return switches;
}

QString Library::picturesFolder()
{
    const QString path = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    QDir().mkpath(path);
    return path;
}

void Library::copyText(const QString &text) const
{
    if (QClipboard *c = QGuiApplication::clipboard())
        c->setText(text);
}

void Library::prefer(const QString &id, const QString &copy)
{
    each(id, [&copy](Game &g) { g.preferred = g.id == copy; });
}

void Library::mergeWith(const QString &id, const QString &other)
{
    if (id == other || !m_model.find(id) || !m_model.find(other))
        return;
    const QString key = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QList<Game> out;
    QStringList ids = m_model.copies(id) + m_model.copies(other);
    ids.removeDuplicates();
    for (const QString &c : std::as_const(ids)) {
        Game next = *m_model.find(c);
        next.merge = key;
        next.preferred = false;
        out << next;
    }
    put(out);
}

void Library::separate(const QString &id)
{
    each(id, [](Game &g) { g.merge = u"-"_s; g.preferred = false; });
}

void Library::setFavorite(const QString &id, bool on)
{
    each(id, [on](Game &g) { g.favorite = on; });
}

void Library::setHidden(const QString &id, bool on)
{
    each(id, [on](Game &g) { g.hidden = on; });
}

void Library::setKind(const QString &id, const QString &kind)
{
    if (const Game *g = m_model.find(id)) {
        Game next = *g;
        next.kind = kind;
        next.kindOwn = true;
        update(next);
    }
}

void Library::setProton(const QString &id, const QString &choice)
{
    const Game *g = m_model.find(id);
    if (g && g->fromLauncher() && !g->isLauncher())
        g = m_model.find(Launchers::entryId(g->source));
    if (g) {
        Game next = *g;
        next.proton = choice;
        update(next);
    }
}

void Library::setOptions(const QString &id, const QString &options)
{
    if (const Game *g = m_model.find(id)) {
        Game next = *g;
        next.options = options.trimmed();
        update(next);
    }
}

void Library::dropProton(const QString &path)
{
    QList<Game> changed;
    for (Game g : m_model.games()) {
        if (g.proton == path) {
            g.proton.clear();
            changed << g;
        }
    }
    put(changed);
}

int Library::usesOf(const QString &path, int) const
{
    return int(std::count_if(m_model.games().cbegin(), m_model.games().cend(), [&](const Game &g) { return g.proton == path; }));
}

QString Library::nameFromPath(const QString &path)
{
    QString name = QFileInfo(path).completeBaseName();
    // "Celeste.x86_64" → "Celeste", "start.sh" → the folder's name
    static const QRegularExpression arch(u"[-_. ](x86[-_]64|x64|amd64|linux(32|64)?|win(32|64)?|x86)$"_s,
                                         QRegularExpression::CaseInsensitiveOption);
    for (QString before; before != name;) {
        before = name;
        name.remove(arch);
    }
    static const QRegularExpression generic(u"^(start|run|launch|launcher|game|play|setup)$"_s,
                                            QRegularExpression::CaseInsensitiveOption);
    if (generic.match(name).hasMatch())
        name = QFileInfo(path).dir().dirName();
    name = name.replace(u'_', u' ').trimmed();
    if (name == name.toLower()) // "pixel quest" → "Pixel Quest"
        for (qsizetype i = 0; i < name.size(); ++i)
            if (i == 0 || name.at(i - 1) == u' ')
                name[i] = name.at(i).toUpper();
    return name;
}

QString Library::saveOwn(const QString &id, const QVariantMap &fields)
{
    QString path = fields.value(u"path"_s).toString().trimmed();
    if (path.startsWith("file://"_L1))
        path = QUrl(path).toLocalFile();
    if (path.startsWith("~/"_L1))
        path = QDir::homePath() + path.mid(1);
    if (!QFileInfo(path).isFile()) {
        emit failed(path.isEmpty() ? tr("Choose the game's file first.") : tr("%1 isn't a file.").arg(path));
        return {};
    }
    Game g;
    if (const Game *old = m_model.find(id)) {
        g = *old;
    } else {
        g.id = "own:"_L1 + QUuid::createUuid().toString(QUuid::WithoutBraces);
        g.source = u"own"_s;
        g.added = nowSecs();
    }
    g.path = QFileInfo(path).absoluteFilePath();
    g.name = fields.value(u"name"_s).toString().trimmed();
    if (fields.contains(u"console"_s)) {
        const QString console = fields.value(u"console"_s).toString();
        if (console != g.platform)
            g.proton.clear(); // that was a Proton version, or another console's emulator
        g.platform = console;
    }
    if (g.name.isEmpty())
        g.name = g.emulated() ? Emulators::gameName(g.platform, g.path) : nameFromPath(g.path);
    g.options = fields.value(u"options"_s).toString().trimmed();
    QString cover = fields.value(u"cover"_s).toString().trimmed();
    if (cover.startsWith("file://"_L1))
        cover = QUrl(cover).toLocalFile();
    g.cover = cover;
    if (fields.contains(u"proton"_s) && !g.emulated())
        g.proton = fields.value(u"proton"_s).toString();
    g.installed = true;
    update(g);
    m_online.open(g.id);
    return g.id;
}

QVariantList Library::findInstalled()
{
    m_found.clear();
    QVariantList out;
    QSet<QString> seen;
    QStringList programs;
    for (const Game &g : m_model.games())
        if (g.source == "own"_L1)
            programs << QFileInfo(g.path).canonicalFilePath();
    for (Importer::Found &f : Importer::find()) {
        if (const QString place = m_places.value(f.source + u':' + f.sourceId); f.lost && QFileInfo(place).isDir()) {
            f.path = place;
            f.lost = false;
            f.problem.clear();
        }
        QString problem = f.problem;
        if (Launchers::ids().contains(f.source)) {
            const QString id = Launchers::entryId(f.source);
            const Game *g = m_model.find(id);
            if ((g && g->installed) || (f.prefix.isEmpty() ? seen.contains(id + "-old"_L1) : seen.contains(id)))
                continue;
            seen.insert(f.prefix.isEmpty() ? id + "-old"_L1 : id);
            if (f.prefix.isEmpty())
                problem = tr("Its Windows folder is 32-bit, which Proton can't use");
        } else if (f.source == "own"_L1) {
            const QString file = QFileInfo(f.path).canonicalFilePath();
            if (programs.contains(file) || seen.contains(file))
                continue;
            seen.insert(file);
        } else {
            const QString id = f.source + u':' + f.sourceId;
            const Game *g = m_model.find(id);
            if ((g && g->installed) || seen.contains(id))
                continue;
            seen.insert(id);
            const QString store = Stores::nameOf(f.source);
            if (!problem.isEmpty())
                ; // nothing else matters
            else if (!g || g->absent)
                problem = m_stores.accounts()[f.source].toMap()[u"state"_s] == u"in"_s ? tr("Not in your %1 library").arg(store) : tr("Sign in to %1 in Settings first").arg(store);
            else if (m_stores.busy(id))
                problem = tr("Being installed here right now");
        }
        out << QVariantMap{ { u"key"_s, f.key }, { u"name"_s, f.name }, { u"launcher"_s, f.launcher }, { u"source"_s, f.source }, { u"path"_s, f.path },
                            { u"windows"_s, f.windows }, { u"keeps"_s, !f.prefix.isEmpty() }, { u"problem"_s, problem }, { u"lost"_s, f.lost } };
        m_found << f;
    }
    return out;
}

void Library::placeFound(const QString &key, const QString &folder)
{
    for (const Importer::Found &f : std::as_const(m_found))
        if (f.key == key)
            m_places.insert(f.source + u':' + f.sourceId, QDir::cleanPath(folder));
}

void Library::importFound(const QStringList &keys)
{
    int added = 0, later = 0;
    QStringList problems;
    // Games Legendary has to look into come last: while it does, its list can't be added to
    std::stable_partition(m_found.begin(), m_found.end(), [](const Importer::Found &f) { return f.source != "epic"_L1 || !f.config.isEmpty(); });
    for (const Importer::Found &f : std::as_const(m_found)) {
        if (!keys.contains(f.key))
            continue;
        QString id, error;
        if (Launchers::ids().contains(f.source)) {
            if (adoptLauncher(f.source, Launchers::program(f.source, f.prefix), f.prefix))
                ++added;
            else
                problems << f.name;
            continue;
        }
        if (f.source == "own"_L1) {
            id = saveOwn({}, { { u"path"_s, f.path }, { u"name"_s, f.name } });
        } else {
            id = f.source + u':' + f.sourceId;
            const bool noted = f.source == "epic"_L1 && f.config.isEmpty(); // only the folder is known, so Legendary looks into it
            if (noted)
                m_stores.importFolder(id, f.path);
            else if (!(f.source == "epic"_L1 ? m_stores.adoptEpic(id, f.config, &error) : m_stores.adoptGog(id, f.path, f.config, f.language, f.dlc, &error)))
                id.clear();
            later += noted;
            added -= noted;
        }
        const Game *g = m_model.find(id);
        if (!g) {
            problems << f.name + (error.isEmpty() ? QString() : ": "_L1 + error);
            continue;
        }
        ++added;
        Game next = *g;
        if (f.windows)
            next.prefix = f.prefix;
        if (next.options.isEmpty())
            next.options = f.options;
        if (f.source == "own"_L1)
            next.workdir = f.workdir;
        next.playtime = std::max(next.playtime, f.playtime);
        next.lastPlayed = std::max(next.lastPlayed, f.lastPlayed);
        update(next);
        // The other launcher has set that Windows folder up already
        if (f.windows && !f.prefix.isEmpty() && next.fromStore()) {
            QFile marker(markerOf(next, u"setup"_s));
            if (marker.open(QIODevice::WriteOnly))
                marker.write(f.source == "epic"_L1 ? "epic" : "gog-" + next.version.toUtf8());
        }
    }
    m_found.clear();
    m_online.fillIn();
    if (!problems.isEmpty())
        emit failed(tr("Not added: %1").arg(problems.join(u", "_s)));
    else if (added)
        emit message(added == 1 ? tr("1 game was added") : tr("%1 games were added").arg(added));
    else if (later)
        emit message(tr("Epic's files are being looked at. The games show up as they're done."));
}

void Library::removeOwn(const QString &id)
{
    if (!id.startsWith("own:"_L1) || !m_model.state(id).isEmpty())
        return;
    m_db.remove(id);
    m_model.remove(id);
    m_online.forget(id);
    m_beats.forget(id);
    ++m_revision;
    emit revisionChanged();
}

QString Library::folderOf(const Game &g) const
{
    if (g.source == "own"_L1 || g.emulated() || g.isLauncher())
        return QFileInfo(g.path).absolutePath();
    if (g.minecraft())
        return Minecraft::gameFolder(g.path);
    if (g.fromStore() || g.fromLauncher())
        return g.path;
    QString dir;
    for (const QString &f : Steam::libraryFolders(m_steam.root))
        if (const QString installDir = Steam::installDir(f, g.sourceId); !installDir.isEmpty())
            dir = installDir;
    return dir;
}

void Library::openFolder(const QString &id)
{
    const Game *g = m_model.find(id);
    if (!g)
        return;
    const QString dir = folderOf(*g);
    if (dir.isEmpty() || !QDir(dir).exists())
        emit failed(tr("The folder wasn't found."));
    else
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

bool Library::idle() const
{
    return m_sessions.isEmpty() && m_starting.isEmpty() && m_preparing.isEmpty() && !m_saves.busy() && !m_backups.busy() && !m_mods.busy() && !m_storage.busy() && m_stores.jobs().isEmpty();
}

QVariantList Library::pictured(int count) const
{
    QVariantList out;
    for (const Game &g : m_model.games())
        if (g.installed && !g.hidden && g.kind == "game"_L1 && !g.isLauncher())
            if (const QString hero = g.art(u"hero"_s); !hero.isEmpty())
                out << QVariantMap{ { u"id"_s, g.id }, { u"name"_s, g.name }, { u"hero"_s, hero } };
    std::shuffle(out.begin(), out.end(), *QRandomGenerator::global());
    return out.first(std::min<qsizetype>(count, out.size()));
}

QString Library::playing(int) const
{
    for (const QStringList &ids : { m_sessions.keys(), m_starting.keys(), m_preparing.keys() })
        for (const QString &id : ids)
            if (!id.endsWith(":launcher"_L1))
                return id;
    return {};
}

QString Library::findGame(const QString &what) const
{
    if (const Game *g = m_model.find(what))
        return g->id;
    const QString name = Online::plainName(what);
    QString found;
    if (name.isEmpty())
        return found;
    for (const Game &g : m_model.games())
        if (g.kind == "game"_L1 && Online::plainName(g.name) == name && (found.isEmpty() || g.installed))
            found = m_model.lead(g.id);
    return found;
}
