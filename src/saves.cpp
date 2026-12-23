#include "saves.h"
#include "library.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThreadPool>
#include <QTimer>
#include <QTimeZone>
#include <QUrl>

#include <algorithm>
#include <cstdio>

using namespace Qt::StringLiterals;

namespace {

constexpr int copiesKept = 8;
// More than any game's saves; a folder this big holds something else too
constexpr qint64 mostBytes = qint64(2) << 30;
constexpr int mostFiles = 20000;
constexpr int patience = 180000; // ms for one step

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

bool writeJson(const QString &path, const QJsonObject &o)
{
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(o).toJson(QJsonDocument::Compact)) > 0 && f.commit();
}

// The user's folder in a Windows folder. Proton calls the user steamuser.
QString userFolder(const QString &prefix)
{
    const QString users = prefix + "/drive_c/users"_L1;
    if (QFileInfo(users + "/steamuser"_L1).isDir())
        return users + "/steamuser"_L1;
    for (const QString &u : QDir(users).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (u.compare("public"_L1, Qt::CaseInsensitive) != 0)
            return users + u'/' + u;
    return users + "/steamuser"_L1;
}

} // namespace

Saves::Saves(const GameModel *games, Stores *stores, QObject *parent) : QObject(parent), m_games(games), m_stores(stores)
{
    m_stores->beforeRemoving = [this](const QString &id) { beforeRemoving(id); };
}

// ---- What's known

QString Saves::folderOf(const QString &id) { return Stores::dataFolder("saves/"_L1 + QString(id).replace(u':', u'-').replace(u'/', u'-')); }

QJsonObject Saves::stored(const QString &id) const
{
    const auto it = m_stored.constFind(id);
    return it != m_stored.cend() ? *it : *m_stored.insert(id, readJson(folderOf(id) + "/state.json"_L1));
}

void Saves::store(const QString &id, const QJsonObject &values)
{
    QJsonObject o = stored(id);
    for (auto it = values.begin(); it != values.end(); ++it)
        o.insert(it.key(), it.value());
    m_stored.insert(id, o);
    QDir().mkpath(folderOf(id));
    writeJson(folderOf(id) + "/state.json"_L1, o);
    ++m_revision;
    emit changed();
}

// When each folder was last the same on both sides. It's kept in the game's Windows folder, so
// that a new Windows folder doesn't pass for one whose saves are known.
QJsonObject Saves::marker(const QString &id) const
{
    const Game *g = m_games->find(id);
    return g ? readJson(Library::markerOf(*g, u"saves"_s)) : QJsonObject();
}

void Saves::setMarker(const QString &id, const QString &place, qint64 time)
{
    QJsonObject o = marker(id);
    o.insert(place, time);
    if (const Game *g = m_games->find(id))
        writeJson(Library::markerOf(*g, u"saves"_s), o);
}

bool Saves::supported(const Game &g) const
{
    if (g.source == "epic"_L1)
        return !detailsOf(g).value("saves"_L1).toString().isEmpty();
    // Whether a GOG game has them is known after asking once
    return g.source == "gog"_L1 && g.platform != "linux"_L1 && now() - qint64(stored(g.id).value("noneSince"_L1).toDouble()) > 14 * 86400;
}

QVariantMap Saves::state(const QString &id, int) const
{
    const Game *g = m_games->find(id);
    if (!g || !g->fromStore())
        return { { u"supported"_s, false } };
    const QJsonObject o = stored(id);
    const bool asking = std::any_of(m_questions.cbegin(), m_questions.cend(), [&](const RunPtr &r) { return r->id == id; });
    return { { u"supported"_s, supported(*g) }, { u"on"_s, o.value("on"_L1).toBool(true) }, { u"busy"_s, m_runs.contains(id) && !asking },
             { u"state"_s, o.value("state"_L1).toString() }, { u"when"_s, o.value("when"_L1).toDouble() }, { u"error"_s, o.value("error"_L1).toString() } };
}

void Saves::setOn(const QString &id, bool on) { store(id, { { u"on"_s, on } }); }

QVariantMap Saves::question() const
{
    if (m_questions.isEmpty())
        return {};
    const RunPtr r = m_questions.first();
    const Game *g = m_games->find(r->id);
    return { { u"id"_s, r->id }, { u"name"_s, g ? g->name : QString() }, { u"local"_s, double(r->local) }, { u"cloud"_s, double(r->cloud) } };
}

// ---- Folders

QString Saves::resolve(QString pattern, const QString &prefix, const QString &install, const QString &account)
{
    const QString user = userFolder(prefix);
    const QHash<QString, QString> places{
        { u"appdata"_s, user + "/AppData/Local"_L1 }, { u"userdir"_s, user + "/Documents"_L1 }, { u"userprofile"_s, user },
        { u"usersavedgames"_s, user + "/Saved Games"_L1 }, { u"installdir"_s, install }, { u"epicid"_s, account },
        { u"install"_s, install }, { u"saved_games"_s, user + "/Saved Games"_L1 }, { u"documents"_s, user + "/Documents"_L1 },
        { u"application_data_local"_s, user + "/AppData/Local"_L1 }, { u"application_data_local_low"_s, user + "/AppData/LocalLow"_L1 },
        { u"application_data_roaming"_s, user + "/AppData/Roaming"_L1 },
    };
    // Epic writes {AppData}, GOG <?APPLICATION_DATA_LOCAL?>
    static const QRegularExpression variable(u"\\{(\\w+)\\}|<\\?(\\w+)\\?>"_s);
    pattern.replace(u'\\', u'/');
    for (auto m = variable.match(pattern); m.hasMatch();) {
        const QString value = places.value((m.captured(1) + m.captured(2)).toLower());
        if (value.isEmpty())
            return {};
        pattern.replace(m.capturedStart(), m.capturedLength(), value);
        m = variable.match(pattern, m.capturedStart() + value.size());
    }
    const QString path = QDir::cleanPath(pattern);
    if (pattern.contains(u'%') || !path.startsWith(u'/'))
        return {};
    // Inside the game's own folders, and deeper than the ones programs share
    for (const QString &shared : { prefix, user + "/AppData/Local"_L1, user + "/AppData/Roaming"_L1, user + "/AppData/LocalLow"_L1, user + "/Documents"_L1,
                                   user + "/Documents/My Games"_L1, user + "/Saved Games"_L1, user, install })
        if ((shared + u'/').startsWith(path + u'/', Qt::CaseInsensitive))
            return {};
    for (const QString &base : { user, install, prefix })
        if (!base.isEmpty() && path.startsWith(base + u'/'))
            return Stores::findPath(base, path.mid(base.size() + 1));
    return {};
}

QList<Saves::Place> Saves::parseGogPlaces(const QByteArray &json, const QString &clientId, bool *enabled)
{
    const QJsonObject c = QJsonDocument::fromJson(json).object().value("content"_L1).toObject().value("Windows"_L1).toObject().value("cloudStorage"_L1).toObject();
    *enabled = c.value("enabled"_L1).toBool();
    QList<Place> out;
    static const QRegularExpression plain(u"^[\\w .-]+$"_s);
    for (const QJsonValue &v : c.value("locations"_L1).toArray())
        if (const QString name = v.toObject().value("name"_L1).toString(); plain.match(name).hasMatch() && name != "."_L1 && name != ".."_L1)
            out << Place{ name, v.toObject().value("location"_L1).toString() };
    if (out.isEmpty())
        out << Place{ u"__default"_s, "<?APPLICATION_DATA_LOCAL?>/GOG.com/Galaxy/Applications/"_L1 + clientId + "/Storage/Shared/Files"_L1 };
    return out;
}

void Saves::findPlaces(const RunPtr &run, const std::function<void(const QString &)> &done)
{
    const Game *g = m_games->find(run->id);
    if (!g) {
        done(tr("The game is gone."));
        return;
    }
    const QString prefix = Library::prefixOf(*g), install = g->path;
    const QString lost = tr("It isn't clear where this game keeps its saves.");
    if (g->source == "epic"_L1) {
        const QString account = readJson(Stores::configFolder(u"epic"_s) + "/user.json"_L1).value("account_id"_L1).toString();
        const QString path = resolve(detailsOf(*g).value("saves"_L1).toString(), prefix, install, account);
        run->places = { { u"saves"_s, path } };
        done(path.isEmpty() ? lost : QString());
        return;
    }
    QString client = readJson(Stores::configFolder(u"gog"_s) + "/heroic_gogdl/manifests/"_L1 + g->sourceId).value("clientId"_L1).toString();
    if (client.isEmpty())
        client = readJson(Stores::findPath(install, u"goggame-%1.info"_s.arg(g->sourceId))).value("clientId"_L1).toString();
    auto use = [this, run, prefix, install, client, done, lost](const QByteArray &json) {
        bool enabled = false;
        run->places = parseGogPlaces(json, client, &enabled);
        if (!enabled) {
            run->places.clear();
            done({});
            return;
        }
        for (Place &p : run->places) {
            p.path = resolve(p.path, prefix, install);
            if (p.path.isEmpty()) {
                done(lost);
                return;
            }
        }
        done({});
    };
    static const QRegularExpression digits(u"^\\d+$"_s);
    if (!digits.match(client).hasMatch()) { // older games have none, and no cloud saves
        done({});
        return;
    }
    m_stores->web(QUrl(Stores::address(u"remote"_s, u"/components/galaxy_client/clients/%1?component_version=2.0.45"_s.arg(client))),
                  [use, done](int status, const QByteArray &body) {
        if (status == 200)
            use(body);
        else
            done(tr("GOG couldn't be reached."));
    });
}

Saves::Stats Saves::look(const QString &folder)
{
    Stats s;
    QMap<QString, QString> all;
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo f = it.nextFileInfo();
        const qint64 time = f.lastModified().toSecsSinceEpoch();
        s.newest = std::max(s.newest, time);
        s.size += f.size();
        if (++s.files > mostFiles || s.size > mostBytes)
            break;
        all.insert(f.filePath().mid(folder.size()), QString::number(f.size()) + u'/' + QString::number(time));
    }
    QCryptographicHash h(QCryptographicHash::Sha256);
    for (auto i = all.cbegin(); i != all.cend(); ++i)
        h.addData((i.key() + u'\n' + i.value() + u'\n').toUtf8());
    s.mark = h.result().toHex();
    return s;
}

// `touch` gives the files today's date, so they count as the newest ones.
bool Saves::copyTree(const QString &from, const QString &to, bool touch)
{
    QDir().mkpath(to);
    QDirIterator it(from, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo f = it.nextFileInfo();
        const QString target = to + f.filePath().mid(from.size());
        QDir().mkpath(QFileInfo(target).path());
        // Written next to the old one first, so a full disk doesn't cost the save that's there
        const QString part = target + ".pelihalli-part"_L1;
        QFile::remove(part);
        if (!QFile::copy(f.filePath(), part))
            return false;
        QFile out(part);
        out.setPermissions(out.permissions() | QFile::WriteOwner);
        if (out.open(QIODevice::ReadWrite)) {
            out.setFileTime(touch ? QDateTime::currentDateTime() : f.lastModified(), QFileDevice::FileModificationTime);
            out.close();
        }
        if (::rename(QFile::encodeName(part).constData(), QFile::encodeName(target).constData()) != 0) {
            QFile::remove(part);
            return false;
        }
    }
    return true;
}

bool Saves::sameFiles(const QString &a, const QString &b)
{
    auto contents = [](const QString &folder) {
        QMap<QString, QByteArray> out;
        QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QFileInfo f = it.nextFileInfo();
            QFile file(f.filePath());
            QCryptographicHash h(QCryptographicHash::Sha256);
            if (file.open(QIODevice::ReadOnly))
                h.addData(&file);
            out.insert(f.filePath().mid(folder.size()), h.result());
        }
        return out;
    };
    return contents(a) == contents(b);
}

// ---- Copies

QString Saves::makeCopy(const QString &id, const QList<Place> &places, QString *error)
{
    QByteArray mark;
    bool any = false;
    for (const Place &p : places) {
        const Stats s = look(p.path);
        if (s.files > mostFiles || s.size > mostBytes) {
            *error = tr("Its save folder, %1, is too big to be only saves.").arg(p.path);
            return {};
        }
        any = any || s.files;
        mark += p.name.toUtf8() + '=' + s.mark + ';';
    }
    if (!any)
        return {};
    const QString base = folderOf(id);
    QStringList have = QDir(base).entryList({ u"20*"_s }, QDir::Dirs, QDir::Name | QDir::Reversed);
    for (const QString &old : std::as_const(have)) // nothing changed since that one
        if (!old.endsWith("cloud"_L1) && readJson(base + u'/' + old + "/about.json"_L1).value("mark"_L1).toString().toLatin1() == mark)
            return base + u'/' + old;

    QString name = QDateTime::currentDateTime().toString(u"yyyy-MM-dd HH-mm-ss"_s);
    while (QFileInfo::exists(base + u'/' + name))
        name += u'+';
    const QString to = base + u'/' + name;
    for (const Place &p : places) {
        if (!copyTree(p.path, to + u'/' + p.name)) {
            QDir(to).removeRecursively();
            *error = tr("The saves couldn't be copied to %1 first, so they were left alone.").arg(base);
            return {};
        }
    }
    writeJson(to + "/about.json"_L1, { { u"mark"_s, QString::fromLatin1(mark) }, { u"when"_s, now() } });
    have.prepend(name);
    for (qsizetype i = copiesKept; i < have.size(); ++i)
        QDir(base + u'/' + have[i]).removeRecursively();
    return to;
}

QVariantList Saves::copies(const QString &id, int) const
{
    QVariantList out;
    for (const QString &name : QDir(folderOf(id)).entryList({ u"20*"_s }, QDir::Dirs, QDir::Name | QDir::Reversed)) {
        const QJsonObject about = readJson(folderOf(id) + u'/' + name + "/about.json"_L1);
        if (!about.isEmpty())
            out << QVariantMap{ { u"name"_s, name }, { u"when"_s, about.value("when"_L1).toDouble() }, { u"cloud"_s, name.endsWith("cloud"_L1) } };
    }
    return out;
}

void Saves::restore(const QString &id, const QString &name)
{
    const Game *g = m_games->find(id);
    const QString from = folderOf(id) + u'/' + name;
    if (!g || !g->installed || name.contains(u'/') || !QFileInfo::exists(from + "/about.json"_L1))
        return;
    if (m_runs.contains(id) || !m_games->state(id).isEmpty()) {
        emit failed(tr("%1 is running or its saves are being synced. Try again after that.").arg(g->name));
        return;
    }
    auto run = std::make_shared<Run>();
    run->id = id;
    m_runs.insert(id, run);
    ++m_revision;
    emit changed();
    findPlaces(run, [this, run, from, game = g->name](const QString &error) {
        QString why = error;
        // The copy may be the oldest one, and make way for the new one
        const QString held = from + "-held"_L1;
        if (why.isEmpty() && !run->places.isEmpty() && copyTree(from, held)) {
            makeCopy(run->id, run->places, &why);
            for (const Place &p : std::as_const(run->places)) {
                if (!why.isEmpty() || !QFileInfo(held + u'/' + p.name).isDir())
                    continue;
                // Only files are taken away that the game's folder has too many
                QDirIterator it(p.path, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
                QStringList extra;
                while (it.hasNext())
                    if (const QString f = it.next(); !QFileInfo::exists(held + u'/' + p.name + f.mid(p.path.size())))
                        extra << f;
                if (!copyTree(held + u'/' + p.name, p.path, true))
                    why = tr("Not every file could be written.");
                else if (!p.path.startsWith(m_games->find(run->id)->path + u'/'))
                    for (const QString &f : std::as_const(extra))
                        QFile::remove(f);
            }
        } else if (why.isEmpty()) {
            why = tr("The copy couldn't be read.");
        }
        QDir(held).removeRecursively();
        m_runs.remove(run->id);
        ++m_revision;
        emit changed();
        if (why.isEmpty())
            emit message(tr("The saves of %1 are back. They count as the newest ones now.").arg(game));
        else
            emit failed(game + ": "_L1 + why);
        for (const auto &d : std::as_const(run->done))
            d();
    });
}

void Saves::openFolder(const QString &id)
{
    QDir().mkpath(folderOf(id));
    QDesktopServices::openUrl(QUrl::fromLocalFile(folderOf(id)));
}

// Saves inside the game's own folder would go with it.
void Saves::beforeRemoving(const QString &id)
{
    const Game *g = m_games->find(id);
    if (!g || !g->installed)
        return;
    QList<Place> inside;
    for (const QJsonValue &v : stored(id).value("places"_L1).toArray()) {
        const Place p{ v.toObject().value("name"_L1).toString(), v.toObject().value("path"_L1).toString() };
        if (p.path.startsWith(g->path + u'/'))
            inside << p;
    }
    QString error;
    if (!inside.isEmpty())
        makeCopy(id, inside, &error);
}

// ---- Syncing

Saves::Side Saves::decide(qint64 local, qint64 cloud, qint64 last)
{
    auto same = [](qint64 a, qint64 b) { return std::abs(a - b) < 60; };
    if (local == 0 && cloud == 0)
        return Side::None;
    if (cloud == 0)
        return Side::Local;
    if (local == 0)
        return Side::Cloud;
    if (same(local, cloud))
        return Side::None;
    if (last == 0)
        return Side::Ask;
    const bool here = local > last && !same(local, last), there = cloud > last && !same(cloud, last);
    // Older than last time is odd too: something was put back or lost
    if ((local < last && !same(local, last)) || (cloud < last && !same(cloud, last)))
        return Side::Ask;
    return here && there ? Side::Ask : here ? Side::Local : there ? Side::Cloud : Side::None;
}

void Saves::beforePlay(const QString &id, const std::function<void()> &done) { begin(id, {}, true, done); }

void Saves::afterPlay(const QString &id)
{
    // The last files may still be on their way to the disk
    QTimer::singleShot(3000, this, [this, id] {
        if (m_games->state(id).isEmpty())
            begin(id, {}, true, [] {});
    });
}

void Saves::sync(const QString &id)
{
    if (const Game *g = m_games->find(id); g && !m_games->state(id).isEmpty()) {
        emit failed(tr("%1 is running. Its saves are synced when it closes.").arg(g->name));
        return;
    }
    begin(id, {}, false, [] {});
}

void Saves::begin(const QString &id, const QString &choice, bool quiet, const std::function<void()> &done)
{
    if (const auto it = m_runs.constFind(id); it != m_runs.cend()) { // wait for that one
        (*it)->done << done;
        return;
    }
    const Game *g = m_games->find(id);
    if (!g || !g->installed || !supported(*g) || !stored(id).value("on"_L1).toBool(true) || !m_stores->signedIn(g->source)
        || !QFileInfo(Library::prefixOf(*g) + "/drive_c"_L1).isDir()) { // no Windows folder yet, so not started yet either
        if (!quiet && g)
            emit failed(!m_stores->signedIn(g->source) ? tr("Sign in to the store first.") : tr("%1 has nothing to sync yet. Start it once first.").arg(g->name));
        done();
        return;
    }
    auto run = std::make_shared<Run>();
    run->id = id;
    run->choice = choice;
    run->quiet = quiet;
    run->done << done;
    m_runs.insert(id, run);
    ++m_revision;
    emit changed();
    findPlaces(run, [this, run](const QString &error) {
        if (!error.isEmpty()) {
            end(run, u"failed"_s, error);
        } else if (run->places.isEmpty()) {
            end(run, u"none"_s);
        } else {
            QJsonArray places;
            for (const Place &p : std::as_const(run->places))
                places << QJsonObject{ { u"name"_s, p.name }, { u"path"_s, p.path } };
            store(run->id, { { u"places"_s, places } });
            copyFirst(run);
        }
    });
}

void Saves::copyFirst(const RunPtr &run)
{
    QPointer<Saves> self(this);
    QThreadPool::globalInstance()->start([self, run, id = run->id, places = run->places] {
        QString error;
        const QString copy = makeCopy(id, places, &error); // touches only files
        QMetaObject::invokeMethod(qApp, [self, run, copy, error] {
            if (!self)
                return;
            run->copy = copy;
            if (error.isEmpty())
                self->next(run);
            else
                self->end(run, u"failed"_s, error);
        }, Qt::QueuedConnection);
    });
}

void Saves::next(const RunPtr &run)
{
    if (run->at < run->places.size()) {
        const Game *g = m_games->find(run->id);
        if (!g)
            end(run, u"failed"_s);
        else if (g->source == "epic"_L1)
            epic(run);
        else
            gog(run);
    } else if (!run->undecided.isEmpty()) {
        m_questions << run;
        ++m_revision;
        emit changed();
        emit questionChanged();
    } else {
        end(run, u"synced"_s);
    }
}

// The program is stopped when it takes too long; without internet it can hang for minutes.
void Saves::giveUpLater(const QPointer<QProcess> &p)
{
    QTimer::singleShot(patience, this, [p] { Stores::killAll(p); });
}

// Legendary first only says which side has what
void Saves::epic(const RunPtr &run)
{
    const Game *g = m_games->find(run->id);
    const Place place = run->places.at(run->at);
    QStringList arguments{ u"-y"_s, u"sync-saves"_s, g->sourceId, u"--skip-upload"_s, u"--skip-download"_s };
    // It remembers the folder, and can only change it while nothing's being installed
    if (readJson(Stores::configFolder(u"epic"_s) + "/installed.json"_L1).value(g->sourceId).toObject().value("save_path"_L1).toString() != place.path)
        arguments << u"--save-path"_s << place.path;
    m_stores->run(u"epic"_s, arguments, [this, run, place](const Stores::Result &r) {
        static const QRegularExpression date(u"- (Cloud|Local) save date: (\\d{4}-\\d\\d-\\d\\d \\d\\d:\\d\\d:\\d\\d)"_s);
        if (r.code != 0 || !r.err.contains("Checking \""_L1) || r.err.contains("Unable to lock"_L1) || r.err.contains("Traceback"_L1)) {
            end(run, u"failed"_s, r.err.contains("Unable to lock"_L1) ? tr("Epic Games is busy installing. They're synced next time.") : tr("Epic Games couldn't be reached."));
            return;
        }
        qint64 local = 0, cloud = 0;
        for (auto it = date.globalMatch(r.err); it.hasNext();) {
            const auto m = it.next();
            QDateTime t = QDateTime::fromString(m.captured(2), u"yyyy-MM-dd HH:mm:ss"_s);
            t.setTimeZone(QTimeZone::utc());
            (m.captured(1) == "Cloud"_L1 ? cloud : local) = t.toSecsSinceEpoch();
        }
        const bool same = r.err.contains("is up to date"_L1);
        Side side = same ? Side::None : decide(local, cloud, qint64(marker(run->id).value(place.name).toDouble()));
        if (side == Side::Ask && !run->choice.isEmpty())
            side = run->choice == "local"_L1 ? Side::Local : Side::Cloud;
        run->local = local;
        run->cloud = cloud;
        if (side == Side::Ask) {
            run->undecided << place.name;
            ++run->at;
            next(run);
        } else if (side == Side::None) {
            if (same || local || cloud)
                setMarker(run->id, place.name, same ? look(place.path).newest : std::max(local, cloud));
            ++run->at;
            next(run);
        } else {
            epicMove(run, side == Side::Local);
        }
    }, {}, &run->process);
    giveUpLater(run->process);
}

void Saves::epicMove(const RunPtr &run, bool upload)
{
    const Game *g = m_games->find(run->id);
    if (!g) {
        end(run, u"failed"_s);
        return;
    }
    run->moved = !upload;
    m_stores->run(u"epic"_s, { u"-y"_s, u"sync-saves"_s, g->sourceId, upload ? u"--force-upload"_s : u"--force-download"_s }, [this, run, upload](const Stores::Result &r) {
        const Place place = run->places.at(run->at);
        const bool nothing = upload && r.err.contains("No files to upload"_L1);
        const bool ok = r.code == 0 && (nothing || r.err.contains(upload ? "Finished uploading"_L1 : "Successfully completed savegame download"_L1))
            && !r.err.contains("ERROR"_L1) && !r.err.contains("CRITICAL"_L1);
        if (!ok) {
            end(run, u"failed"_s, upload ? tr("They couldn't be uploaded to Epic Games.") : tr("They couldn't be downloaded from Epic Games."));
            return;
        }
        run->moved = false;
        setMarker(run->id, place.name, look(place.path).newest);
        ++run->at;
        next(run);
    }, {}, &run->process);
    giveUpLater(run->process);
}

// gogdl compares by itself, with the time of the last sync
void Saves::gog(const RunPtr &run)
{
    const Game *g = m_games->find(run->id);
    const Place place = run->places.at(run->at);
    const double last = marker(run->id).value(place.name).toDouble();
    QStringList arguments{ u"save-sync"_s, place.path, g->sourceId, u"--os"_s, u"windows"_s, u"--ts"_s, QString::number(last, 'f', 0), u"--name"_s, place.name };
    // A choice is for the places that were asked about; the others are the same by now
    if (!run->choice.isEmpty() && run->undecided.contains(place.name))
        arguments << (run->choice == "local"_L1 ? u"--force-upload"_s : u"--force-download"_s);
    m_stores->run(u"gog"_s, arguments, [this, run, place](const Stores::Result &r) {
        static const QRegularExpression wrong(u"error uploading|Downloading file failed|ERROR:|Traceback"_s);
        if (r.code != 0 || r.err.contains(wrong)) {
            run->moved = r.err.contains("ownloading"_L1); // it had begun replacing files
            end(run, u"failed"_s, tr("GOG couldn't be reached, or didn't take them."));
            return;
        }
        if (r.err.contains("Files in conflict"_L1)) {
            gogCompare(run);
            return;
        }
        run->undecided.removeAll(place.name);
        // After the upload, as GOG dates files by when they arrived
        setMarker(run->id, place.name, std::max(now(), look(place.path).newest));
        ++run->at;
        next(run);
    }, {}, &run->process);
    giveUpLater(run->process);
}

// Both sides changed. GOG's saves are fetched into a copy of their own: to see whether they're
// different at all and how old they are, and so that choosing this computer's doesn't lose them.
void Saves::gogCompare(const RunPtr &run)
{
    const Game *g = m_games->find(run->id);
    if (!g) {
        end(run, u"failed"_s);
        return;
    }
    const Place place = run->places.at(run->at);
    const QString copy = folderOf(run->id) + u'/' + QDateTime::currentDateTime().toString(u"yyyy-MM-dd HH-mm-ss"_s) + " cloud"_L1, to = copy + u'/' + place.name;
    QDir().mkpath(to);
    m_stores->run(u"gog"_s, { u"save-sync"_s, to, g->sourceId, u"--os"_s, u"windows"_s, u"--ts"_s, u"0"_s, u"--name"_s, place.name, u"--skip-upload"_s },
                  [this, run, place, copy, to](const Stores::Result &r) {
        const Stats cloud = look(to), local = look(place.path);
        if (r.code != 0 || r.err.contains("ERROR:"_L1) || r.err.contains("Traceback"_L1) || !cloud.files) {
            QDir(copy).removeRecursively();
            end(run, u"failed"_s, tr("GOG's saves couldn't be fetched to compare them."));
            return;
        }
        if (sameFiles(to, place.path)) {
            QDir(copy).removeRecursively();
            setMarker(run->id, place.name, std::max({ now(), cloud.newest, local.newest }));
        } else {
            writeJson(copy + "/about.json"_L1, { { u"when"_s, now() } });
            run->fetched << copy;
            run->undecided << place.name;
            run->local = std::max(run->local, local.newest);
            run->cloud = std::max(run->cloud, cloud.newest);
        }
        ++run->at;
        next(run);
    }, {}, &run->process);
    giveUpLater(run->process);
}

void Saves::answer(const QString &choice)
{
    if (m_questions.isEmpty())
        return;
    const RunPtr run = m_questions.takeFirst();
    emit questionChanged();
    if (choice != "local"_L1 && choice != "cloud"_L1) {
        for (const QString &c : std::as_const(run->fetched)) // it's fetched again the next time it's asked
            QDir(c).removeRecursively();
        end(run, u"ask"_s);
        return;
    }
    run->choice = choice;
    run->at = 0;
    if (const Game *g = m_games->find(run->id); g && g->source == "epic"_L1)
        run->undecided.clear(); // it's compared again, with the choice at hand
    else
        run->places.removeIf([&](const Place &p) { return !run->undecided.contains(p.name); });
    ++m_revision;
    emit changed();
    next(run);
}

void Saves::end(const RunPtr &run, const QString &state, const QString &error)
{
    const Game *g = m_games->find(run->id);
    // Broken off while files were being replaced: the ones from before go back
    if (state == "failed"_L1 && run->moved && !run->copy.isEmpty())
        for (const Place &p : std::as_const(run->places))
            if (QFileInfo(run->copy + u'/' + p.name).isDir())
                copyTree(run->copy + u'/' + p.name, p.path);
    m_runs.remove(run->id);
    if (g) {
        QJsonObject o{ { u"state"_s, state }, { u"error"_s, error } };
        if (state == "synced"_L1)
            o.insert(u"when"_s, now());
        o.insert(u"noneSince"_s, state == "none"_L1 ? now() : 0);
        store(run->id, o);
        if (state == "failed"_L1)
            emit failed(tr("The saves of %1 weren't synced. %2").arg(g->name, error));
        else if (!run->quiet)
            emit message(state == "none"_L1 ? tr("%1 has no cloud saves").arg(g->name) : state == "synced"_L1 ? tr("The saves of %1 are synced").arg(g->name) : tr("The saves of %1 were left as they are").arg(g->name));
    }
    ++m_revision;
    emit changed();
    for (const auto &d : std::as_const(run->done))
        d();
}
