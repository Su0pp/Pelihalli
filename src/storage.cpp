#include "storage.h"
#include "library.h"
#include "steam.h"
#include "stores.h"
#include "vdf.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>
#include <QThreadPool>
#include <QTimer>

#include <algorithm>
#include <filesystem>

#include <fts.h>
#include <sys/stat.h>

using namespace Qt::StringLiterals;

namespace {

const QString unfinished = u".pelihalli-moving"_s;

QString plain(const QString &id)
{
    static const QRegularExpression odd(u"[^A-Za-z0-9._+-]"_s);
    return QString(id).replace(odd, u"-"_s);
}

QStringList folders(const QString &path)
{
    QStringList out;
    for (const QFileInfo &f : QDir(path).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks | QDir::Hidden, QDir::Name))
        out << f.absoluteFilePath();
    return out;
}

} // namespace

Storage::Storage(const GameModel *games, Stores *stores, QObject *parent) : QObject(parent), m_games(games), m_stores(stores)
{
    // A copy that was cut off when Pelihalli was closed. The game is still where it was.
    const QString half = QSettings().value(u"unfinishedMove"_s).toString();
    if (half.endsWith(unfinished) && QFileInfo(half).isDir() && !QFileInfo(half).isSymLink())
        QThreadPool::globalInstance()->start([half] { QDir(half).removeRecursively(); });
    QSettings().remove(u"unfinishedMove"_s);
}

Storage::~Storage()
{
    for (const Move &m : std::as_const(m_moves))
        m.copy->stop = true;
    for (QThread *t : std::as_const(m_threads)) {
        t->wait(5000);
        delete t;
    }
}

// ---- Looking

qint64 Storage::measure(const QString &path, const QSet<QString> &apart, QSet<QByteArray> *seen)
{
    QByteArray name = QFile::encodeName(path);
    char *roots[] = { name.data(), nullptr };
    FTS *tree = fts_open(roots, FTS_PHYSICAL | FTS_NOCHDIR, nullptr);
    if (!tree)
        return 0;
    qint64 sum = 0;
    while (FTSENT *e = fts_read(tree)) {
        if (e->fts_info == FTS_DP || !e->fts_statp || e->fts_info == FTS_NS || e->fts_info == FTS_ERR)
            continue;
        if (e->fts_info == FTS_D && e->fts_level > 0 && !apart.isEmpty() && apart.contains(QFile::decodeName(e->fts_path))) {
            fts_set(tree, e, FTS_SKIP);
            continue;
        }
        const struct stat &s = *e->fts_statp;
        if (seen && s.st_nlink > 1 && e->fts_info != FTS_D) {
            const QByteArray key = QByteArray::number(quint64(s.st_dev)) + ':' + QByteArray::number(quint64(s.st_ino));
            if (seen->contains(key))
                continue;
            seen->insert(key);
        }
        sum += qint64(s.st_blocks) * 512;
    }
    fts_close(tree);
    return sum;
}

QList<Storage::Thing> Storage::collect(const Input &in)
{
    QList<Thing> out;
    QSet<QString> taken; // folders that belong to something
    const auto add = [&](Thing t) {
        t.path = QDir::cleanPath(t.path);
        if (t.path.size() < 2 || !QFileInfo::exists(t.path) || (t.files.isEmpty() && taken.contains(t.path)))
            return;
        if (t.files.isEmpty())
            taken << t.path;
        out << t;
    };
    QHash<QString, const Game *> byId;
    for (const Game &g : in.games)
        byId.insert(g.id, &g);
    const auto steamName = [&](const QString &app) {
        const Game *g = byId.value("steam:"_L1 + app);
        return g ? g->name : tr("Steam app %1").arg(app);
    };

    // Steam's, from its own lists: also what is being downloaded or updated right now counts as in use
    QSet<QString> manual; // games added to Steam by hand, which have Proton folders as well
    const QStringList libraries = in.steam.isEmpty() ? QStringList() : Steam::libraryFolders(in.steam);
    for (const QString &user : in.steam.isEmpty() ? QStringList() : folders(in.steam + "/userdata"_L1)) {
        const Vdf file = Vdf::loadBinary(user + "/config/shortcuts.vdf"_L1);
        for (const Vdf &s : file[u"shortcuts"].children)
            manual << QString::number(quint32(s.number(u"appid")));
    }
    QSet<QString> here;
    for (const QString &lib : libraries)
        for (const QString &file : QDir(lib).entryList({ u"appmanifest_*.acf"_s }, QDir::Files))
            here << file.sliced(12).chopped(4);
    for (const QString &lib : libraries) {
        QSet<QString> claimed;
        bool readable = true;
        for (const QString &file : QDir(lib).entryList({ u"appmanifest_*.acf"_s }, QDir::Files)) {
            const QString app = file.sliced(12).chopped(4), dir = Steam::installDir(lib, app), id = "steam:"_L1 + app;
            if (dir.isEmpty()) {
                readable = false; // then nothing can be said to belong to nobody
                continue;
            }
            claimed << dir.section(u'/', -1).toLower();
            const Game *g = byId.value(id);
            const bool tool = g ? g->kind == "tool"_L1 : false;
            add({ tool ? u"tools"_s : u"files"_s, dir, g && !tool ? id : QString(), {}, {}, steamName(app) });
            add({ u"files"_s, lib + "/workshop/content/"_L1 + app, g ? id : QString(), {}, {}, steamName(app) });
        }
        for (const QString &dir : folders(lib + "/compatdata"_L1)) {
            const QString app = dir.section(u'/', -1);
            static const QRegularExpression number(u"^[1-9][0-9]*$"_s);
            if (!number.match(app).hasMatch())
                continue;
            const bool used = here.contains(app) || manual.contains(app);
            const QString id = "steam:"_L1 + app;
            add({ u"windows"_s, dir, here.contains(app) && byId.contains(id) ? id : QString(), {}, used ? QString() : u"windows"_s, steamName(app), true });
        }
        for (const QString &dir : folders(lib + "/shadercache"_L1)) {
            const QString app = dir.section(u'/', -1), id = "steam:"_L1 + app;
            add({ u"other"_s, dir, {}, {}, here.contains(app) || manual.contains(app) ? QString() : u"shaders"_s, steamName(app) });
        }
        if (readable && !claimed.isEmpty())
            for (const QString &dir : folders(lib + "/common"_L1))
                // Steam keeps controller layouts among the games
                if (!claimed.contains(dir.section(u'/', -1).toLower()) && !dir.endsWith("/Steam Controller Configs"_L1) && !dir.endsWith("/Steamworks Shared"_L1))
                    add({ u"files"_s, dir, {}, {}, u"game"_s, dir.section(u'/', -1), true });
    }

    // The others know their folders
    QSet<QString> prefixes, installed;
    for (const Game &g : in.games) {
        if (g.source == "steam"_L1)
            continue;
        if (g.installed && in.prefixOf) {
            const QString prefix = QDir::cleanPath(in.prefixOf(g));
            prefixes << prefix;
            if (!g.fromLauncher() || g.isLauncher()) // those games share their launcher's
                add({ u"windows"_s, prefix, g.id, {}, {}, g.name, true });
        }
        if (g.path.isEmpty() || (!g.installed && !g.fromStore()))
            continue;
        const QFileInfo file(g.path);
        if (g.emulated() && file.isFile()) {
            // A disc's description and its tracks are files next to each other
            QStringList files{ g.path };
            const QString suffix = file.suffix().toLower();
            if (suffix == "cue"_L1 || suffix == "gdi"_L1 || suffix == "ccd"_L1)
                for (const QFileInfo &f : file.dir().entryInfoList(QDir::Files))
                    if (f != file && f.fileName().startsWith(file.completeBaseName()))
                        files << f.filePath();
            add({ u"files"_s, file.path(), g.id, files, {}, g.name });
        } else if (g.emulated() || g.fromStore() || g.minecraft() || (g.fromLauncher() && !g.isLauncher())) {
            add({ u"files"_s, g.path, g.id, {}, {}, g.name });
        } else if (g.source == "own"_L1) {
            // In a folder like Downloads, the rest there isn't the game's
            const bool own = Stores::safeToDelete(file.path());
            add({ u"files"_s, file.path(), g.id, own ? QStringList() : QStringList{ g.path }, {}, g.name });
        }
    }
    for (const Game &g : in.games)
        if (g.installed)
            installed << plain(g.id);
    QHash<QString, const Game *> byFolder;
    for (const Game &g : in.games) {
        byFolder.insert(plain(g.id), &g);
        if (in.prefixOf && g.source != "steam"_L1)
            byFolder.insert(in.prefixOf(g).section(u'/', -1), &g);
    }
    for (const QString &dir : folders(Stores::dataFolder(u"prefixes"_s)))
        if (!prefixes.contains(dir)) {
            const Game *g = byFolder.value(dir.section(u'/', -1));
            add({ u"windows"_s, dir, {}, {}, u"windows"_s, g ? g->name : tr("A game that's no longer in the library"), true });
        }
    for (const QString &dir : folders(Stores::dataFolder(u"mods"_s))) {
        const QString name = dir.section(u'/', -1);
        const Game *g = byFolder.value(name);
        const bool used = g && installed.contains(name);
        add({ u"mods"_s, dir, used ? g->id : QString(), {}, used ? QString() : u"mods"_s, g ? g->name : tr("A game that's no longer in the library") });
    }
    // Backups are kept on purpose, also of games that are gone
    for (const QString &dir : in.backups.isEmpty() ? QStringList() : folders(in.backups)) {
        const Game *g = byFolder.value(dir.section(u'/', -1));
        add({ u"backups"_s, dir, g ? g->id : QString(), {}, {}, g ? g->name : dir.section(u'/', -1), true });
    }
    const QString home = QDir::homePath(), cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/pelihalli"_L1;
    for (const QString &dir : { (in.steam.isEmpty() ? home + "/.local/share/Steam"_L1 : in.steam) + "/compatibilitytools.d"_L1, home + "/.local/share/umu"_L1, Stores::dataFolder(u"tools"_s) })
        add({ u"tools"_s, dir, {}, {}, {}, dir.section(u'/', -1) });
    add({ u"other"_s, Stores::dataFolder(u"art"_s), {}, {}, {}, tr("Artwork") });
    add({ u"other"_s, cache + "/installers"_L1, {}, {}, u"installer"_s, tr("Installers of the EA app, Ubisoft Connect and Battle.net") });
    return out;
}

QVariantMap Storage::describe(const Input &in)
{
    struct Drive { QString name, path; qint64 total = 0, free = 0; QHash<QString, qint64> use; };
    struct Sum { QString path, drive; QHash<QString, qint64> use; };
    const QList<Thing> things = collect(in);
    QSet<QString> apart;
    for (const Thing &t : things)
        if (t.files.isEmpty())
            apart << t.path;
    QSet<QByteArray> seen;
    QHash<QString, Drive> drives;
    QHash<QString, Sum> games;
    QVariantList leftovers;
    for (const Thing &t : things) {
        qint64 size = 0;
        if (t.files.isEmpty())
            size = measure(t.path, apart, &seen);
        for (const QString &f : t.files)
            size += measure(f, {}, &seen);
        // Folders of one disk can be mounted in several places
        const QStorageInfo disk(t.path);
        const QString key = QString::fromUtf8(disk.device());
        Drive &d = drives[key];
        if (d.path.isEmpty() || disk.rootPath().size() < d.path.size()) {
            d.path = disk.rootPath();
            d.name = disk.name();
            d.total = disk.bytesTotal();
            d.free = disk.bytesAvailable();
        }
        d.use[t.kind == "files"_L1 ? u"games"_s : t.kind] += size;
        if (!t.left.isEmpty()) {
            if (size > 0)
                leftovers << QVariantMap{ { u"path"_s, t.path }, { u"kind"_s, t.left }, { u"title"_s, t.title }, { u"size"_s, size }, { u"saves"_s, t.saves } };
        } else if (!t.game.isEmpty()) {
            Sum &s = games[t.game];
            s.use[t.kind] += size;
            if (t.kind == "files"_L1 && s.path.isEmpty()) {
                s.path = t.files.isEmpty() ? t.path : t.files.first();
                s.drive = key;
            }
        }
    }
    const auto sorted = [](QVariantList list, const QString &by) {
        std::stable_sort(list.begin(), list.end(), [&by](const QVariant &a, const QVariant &b) { return a.toMap().value(by).toLongLong() > b.toMap().value(by).toLongLong(); });
        return list;
    };
    QVariantList driveList, gameList;
    for (auto it = drives.cbegin(); it != drives.cend(); ++it) {
        const bool system = it->path == "/"_L1 || it->path == "/home"_L1;
        QVariantMap m{ { u"key"_s, it.key() }, { u"name"_s, !it->name.isEmpty() ? it->name : system ? tr("System drive") : it->path.section(u'/', -1) }, { u"path"_s, it->path },
                       { u"total"_s, it->total }, { u"free"_s, it->free } };
        for (const char *kind : { "games", "windows", "tools", "mods", "backups", "other" })
            m.insert(QString::fromLatin1(kind), it->use.value(QString::fromLatin1(kind)));
        driveList << m;
    }
    QHash<QString, const Game *> byId;
    for (const Game &g : in.games)
        byId.insert(g.id, &g);
    for (auto it = games.cbegin(); it != games.cend(); ++it) {
        const Game *g = byId.value(it.key());
        if (!g)
            continue;
        qint64 all = 0;
        for (const qint64 v : it->use)
            all += v;
        gameList << QVariantMap{ { u"id"_s, g->id }, { u"name"_s, g->name }, { u"drive"_s, it->drive }, { u"path"_s, it->path }, { u"size"_s, all }, { u"files"_s, it->use.value(u"files"_s) },
                                 { u"windows"_s, it->use.value(u"windows"_s) }, { u"mods"_s, it->use.value(u"mods"_s) }, { u"backups"_s, it->use.value(u"backups"_s) },
                                 { u"movable"_s, g->fromStore() && g->installed } };
    }
    return { { u"drives"_s, sorted(driveList, u"games"_s) }, { u"games"_s, sorted(gameList, u"size"_s) }, { u"leftovers"_s, sorted(leftovers, u"size"_s) } };
}

Storage::Input Storage::input() const { return { m_games->games(), steam, backupsFolder ? backupsFolder() : QString(), prefixOf }; }

void Storage::look()
{
    if (m_looking) {
        m_again = true;
        return;
    }
    m_looking = true;
    emit changed();
    QPointer<Storage> me(this);
    QThreadPool::globalInstance()->start([me, in = input()] {
        const QVariantMap found = describe(in);
        QMetaObject::invokeMethod(qApp, [me, found] {
            if (!me)
                return;
            me->m_found = found;
            me->m_looking = false;
            emit me->changed();
            if (std::exchange(me->m_again, false))
                me->look();
        }, Qt::QueuedConnection);
    });
}

void Storage::trash(const QStringList &paths)
{
    if (m_trashing || paths.isEmpty())
        return;
    m_trashing = true;
    QPointer<Storage> me(this);
    QThreadPool::globalInstance()->start([me, paths, in = input()] {
        // Looked up again: a game may have been installed since
        QSet<QString> left;
        for (const Thing &t : collect(in))
            if (!t.left.isEmpty())
                left << t.path;
        QStringList gone, stuck;
        for (const QString &p : paths) {
            if (!left.contains(p) || QFileInfo(p).isSymLink() || !Stores::safeToDelete(p))
                stuck << p;
            else
                (QFile::moveToTrash(p) ? gone : stuck) << p;
        }
        QMetaObject::invokeMethod(qApp, [me, gone, stuck] {
            if (!me)
                return;
            me->m_trashing = false;
            QVariantList rest;
            for (const QVariant &v : me->m_found.value(u"leftovers"_s).toList())
                if (!gone.contains(v.toMap().value(u"path"_s).toString()))
                    rest << v;
            me->m_found.insert(u"leftovers"_s, rest);
            emit me->changed();
            if (!stuck.isEmpty())
                emit me->failed(tr("%1 couldn't be put in the trash. It's still there.").arg(stuck.join(u", "_s)));
            else
                emit me->message(tr("In the trash now. Emptying it frees the space."));
            me->look();
        }, Qt::QueuedConnection);
    });
}

// ---- Moving

QString Storage::copyFolder(const QString &from, const QString &to, Copy &state)
{
    QList<QFileInfo> all;
    qint64 total = 0;
    QDirIterator it(from, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo f = it.nextFileInfo();
        all << f;
        if (f.isFile() && !f.isSymLink())
            total += f.size();
    }
    state.total = total;
    if (!QDir().mkpath(to))
        return tr("%1 can't be written to.").arg(to);
    QByteArray block(1 << 20, Qt::Uninitialized);
    for (const QFileInfo &f : std::as_const(all)) {
        if (state.stop)
            return u"stopped"_s;
        const QString path = f.filePath(), target = to + path.sliced(from.size());
        if (f.isSymLink()) {
            std::error_code failed;
            QString link = QString::fromStdString(std::filesystem::read_symlink(QFile::encodeName(path).toStdString(), failed).string());
            if (failed)
                return tr("%1 couldn't be read.").arg(path);
            // As it's written, unless it points into the old folder
            if (link == from || link.startsWith(from + u'/'))
                link = to + link.sliced(from.size());
            if (!QFile::link(link, target))
                return tr("%1 couldn't be written.").arg(target);
        } else if (f.isDir()) {
            if (!QDir().mkpath(target))
                return tr("%1 couldn't be written.").arg(target);
        } else if (f.isFile()) {
            QFile in(path), out(target);
            if (!in.open(QIODevice::ReadOnly))
                return tr("%1 couldn't be read.").arg(path);
            if (!out.open(QIODevice::WriteOnly))
                return tr("%1 couldn't be written.").arg(target);
            for (;;) {
                const qint64 n = in.read(block.data(), block.size());
                if (n < 0)
                    return tr("%1 couldn't be read.").arg(path);
                if (n == 0)
                    break;
                if (out.write(block.constData(), n) != n || state.stop)
                    return state.stop ? u"stopped"_s : tr("%1 couldn't be written. Is the disk full?").arg(target);
                state.done += n;
            }
            if (!out.flush() || out.size() != in.size())
                return tr("%1 couldn't be written. Is the disk full?").arg(target);
            out.setFileTime(f.lastModified(), QFileDevice::FileModificationTime);
            out.setPermissions(f.permissions());
        } else {
            return tr("%1 can't be copied.").arg(path);
        }
    }
    // Folders last, as a read-only one couldn't have been filled
    for (const QFileInfo &f : std::as_const(all))
        if (f.isDir() && !f.isSymLink())
            QFile::setPermissions(to + f.filePath().sliced(from.size()), f.permissions() | QFile::WriteOwner);
    return {};
}

QVariantMap Storage::moving() const
{
    QVariantMap out;
    for (auto it = m_moves.cbegin(); it != m_moves.cend(); ++it) {
        const double done = double(it->copy->done.load()), total = double(it->copy->total.load());
        out.insert(it.key(), QVariantMap{ { u"progress"_s, total > 0 ? done / total : 0.0 }, { u"done"_s, done }, { u"total"_s, total }, { u"to"_s, it->to } });
    }
    return out;
}

bool Storage::movable(const QString &id) const
{
    const Game *g = m_games->find(id);
    return g && g->fromStore() && g->installed && !g->path.isEmpty();
}

void Storage::move(const QString &id, const QString &folder)
{
    const Game *g = m_games->find(id);
    if (!g || !movable(id) || m_moves.contains(id))
        return;
    const QString from = QDir::cleanPath(g->path), into = QFileInfo(folder).canonicalFilePath(), to = into + u'/' + from.section(u'/', -1);
    QString why;
    if (!m_moves.isEmpty())
        why = tr("Another game is being moved. Try again after that.");
    else if (!m_games->state(id).isEmpty())
        why = tr("Close %1 first.").arg(g->name);
    else if (m_stores->busy(id))
        why = tr("Wait until %1 is downloaded.").arg(g->name);
    else if (into.isEmpty() || !QFileInfo(into).isWritable())
        why = tr("%1 can't be written to.").arg(folder);
    else if (QFileInfo(from).canonicalPath() == into)
        why = tr("It's there already.");
    else if (into.startsWith(QFileInfo(from).canonicalFilePath() + u'/') || into == QFileInfo(from).canonicalFilePath())
        why = tr("That's inside of the game's own folder.");
    else if (QFileInfo::exists(to))
        why = tr("There's already something called %1.").arg(to);
    else if (!Stores::safeToDelete(from))
        why = tr("%1 can't be moved by itself: it's not a folder of its own.").arg(from);
    if (!why.isEmpty()) {
        emit failed(why);
        return;
    }
    Move m{ from, to, g->name, std::make_shared<Copy>() };
    m_moves.insert(id, m);
    QSettings().setValue(u"unfinishedMove"_s, to + unfinished);
    emit movingChanged();

    auto *tick = new QTimer(this);
    connect(tick, &QTimer::timeout, this, [this, tick, id] {
        if (!m_moves.contains(id))
            tick->deleteLater();
        emit movingChanged();
    });
    tick->start(400);
    // Its own thread, as this can take many minutes
    QPointer<Storage> me(this);
    QThread *thread = QThread::create([me, m, id] {
        QString error;
        const QString half = m.to + unfinished;
        struct stat a, b;
        const bool same = ::stat(QFile::encodeName(m.from).constData(), &a) == 0 && ::stat(QFile::encodeName(QFileInfo(m.to).path()).constData(), &b) == 0 && a.st_dev == b.st_dev;
        if (!same || !QDir().rename(m.from, m.to)) {
            qint64 size = measure(m.from);
            if (size + (qint64(1) << 30) / 4 > QStorageInfo(QFileInfo(m.to).path()).bytesAvailable()) {
                error = tr("There isn't enough space for %1 there.").arg(m.name);
            } else {
                error = copyFolder(m.from, half, *m.copy);
                if (error.isEmpty() && !QDir().rename(half, m.to))
                    error = tr("%1 can't be written to.").arg(m.to);
                if (!error.isEmpty())
                    QDir(half).removeRecursively();
            }
        }
        QMetaObject::invokeMethod(qApp, [me, id, error] {
            if (me)
                me->settle(id, error);
        }, Qt::QueuedConnection);
    });
    m_threads.insert(id, thread);
    thread->start();
}

void Storage::stopMove(const QString &id)
{
    if (const auto it = m_moves.constFind(id); it != m_moves.cend())
        it->copy->stop = true;
}

void Storage::settle(const QString &id, const QString &error)
{
    const Move m = m_moves.value(id);
    if (QThread *t = m_threads.take(id)) {
        t->wait();
        t->deleteLater();
    }
    QString why = error;
    if (why.isEmpty()) {
        bool later = false;
        why = m_stores->relocate(id, m.from, m.to, &later);
        if (later) { // the store's own program is writing its list right now
            QTimer::singleShot(2000, this, [this, id] { settle(id, {}); });
            return;
        }
    }
    QSettings().remove(u"unfinishedMove"_s);
    if (why.isEmpty()) {
        // Everything is at the new place and noted, so the old one can go
        if (QFileInfo(m.from).isDir() && Stores::safeToDelete(m.from))
            QThreadPool::globalInstance()->start([from = m.from] { QDir(from).removeRecursively(); });
        emit message(tr("%1 is in %2 now").arg(m.name, QFileInfo(m.to).path()));
    } else if (why == "stopped"_L1) {
        emit message(tr("%1 stays where it was").arg(m.name));
    } else {
        // The list couldn't be changed: back to how it was
        if (error.isEmpty() && QFileInfo::exists(m.to)) {
            if (QFileInfo::exists(m.from))
                QThreadPool::globalInstance()->start([to = m.to] { QDir(to).removeRecursively(); });
            else
                QDir().rename(m.to, m.from);
        }
        emit failed(tr("%1 wasn't moved. %2").arg(m.name, why));
    }
    m_moves.remove(id);
    emit movingChanged();
    look();
}
