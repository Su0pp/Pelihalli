#include "backups.h"
#include "emulators.h"
#include "library.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cstdio>

using namespace Qt::StringLiterals;

namespace {

constexpr int copiesKept = 8;
// A folder this big holds more than saves
constexpr qint64 mostBytes = qint64(2) << 30;
constexpr int mostFiles = 20000;
constexpr int listDays = 14;

QString listFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/pelihalli/save-places.tsv"_L1; }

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

// The files of a place, which is one itself or a folder: names below it, "" for the file itself
QStringList filesOf(const QString &place)
{
    if (QFileInfo(place).isFile())
        return { QString() };
    QStringList out;
    QDirIterator it(place, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext() && out.size() <= mostFiles)
        out << it.next().mid(place.size());
    out.sort();
    return out;
}

// Written next to the old one first, so a full disk doesn't cost the save that's there
bool copyFile(const QString &from, const QString &to)
{
    QDir().mkpath(QFileInfo(to).path());
    const QString part = to + ".pelihalli-part"_L1;
    QFile::remove(part);
    if (!QFile::copy(from, part)) {
        QFile::remove(part);
        return false;
    }
    QFile out(part);
    out.setPermissions(out.permissions() | QFile::WriteOwner);
    if (out.open(QIODevice::ReadWrite)) {
        out.setFileTime(QFileInfo(from).lastModified(), QFileDevice::FileModificationTime);
        out.close();
    }
    if (::rename(QFile::encodeName(part).constData(), QFile::encodeName(to).constData()) == 0)
        return true;
    QFile::remove(part);
    return false;
}

} // namespace

// Everything find() needs, so that it can work in the background
struct Backups::Search
{
    QString steamId, gogId, name;
    SavePlaces::Where where;
    QStringList chosen;       // folders picked by hand; nothing else counts then
    QStringList beside;       // emulated: folders where files called like the game are its saves
    QString stem;             // and what it's called
    QStringList shared;       // or where the emulator keeps all of them
    bool emulated = false;
};

Backups::Backups(const GameModel *games, Online *online, const Saves *saves, const Emulators *emulators, QObject *parent)
    : QObject(parent), m_games(games), m_online(online), m_saves(saves), m_emulators(emulators)
{
}

// ---- Settings

bool Backups::automatic() const { return QSettings().value(u"backups"_s, true).toBool(); }

void Backups::setAutomatic(bool on)
{
    QSettings().setValue(u"backups"_s, on);
    touch();
}

QString Backups::folder() const
{
    const QString chosen = QSettings().value(u"backupFolder"_s).toString();
    return chosen.isEmpty() ? Stores::dataFolder(u"backups"_s) : chosen;
}

QVariantMap Backups::round() const
{
    return m_round.isEmpty() ? QVariantMap() : QVariantMap{ { u"at"_s, m_roundAt }, { u"count"_s, m_round.size() } };
}

void Backups::moveTo(const QString &chosen)
{
    const QString from = folder(), to = chosen.isEmpty() ? Stores::dataFolder(u"backups"_s) : QDir::cleanPath(chosen) + "/Pelihalli backups"_L1;
    if (from == to)
        return;
    if (busy()) {
        emit failed(tr("Backups are being made. Try again in a moment."));
        return;
    }
    if (!QDir().mkpath(to) || !QFileInfo(to).isWritable()) {
        emit failed(tr("%1 can't be written to.").arg(to));
        return;
    }
    m_busy.insert(u"moving"_s);
    touch();
    QPointer<Backups> self(this);
    QThreadPool::globalInstance()->start([self, from, to] {
        bool ok = true;
        for (const QString &game : QDir(from).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString a = from + u'/' + game, b = to + u'/' + game;
            if (QFileInfo::exists(b) || QDir().rename(a, b)) // the same drive
                continue;
            bool all = true;
            for (const QString &f : filesOf(a))
                all = all && copyFile(a + f, b + f);
            if (all)
                QDir(a).removeRecursively();
            else
                QDir(b).removeRecursively();
            ok = ok && all;
        }
        QMetaObject::invokeMethod(qApp, [self, to, ok, from] {
            if (!self)
                return;
            self->m_busy.remove(u"moving"_s);
            // Those that didn't make it can still be found by hand
            if (to == Stores::dataFolder(u"backups"_s))
                QSettings().remove(u"backupFolder"_s);
            else
                QSettings().setValue(u"backupFolder"_s, to);
            self->touch();
            if (ok)
                emit self->message(tr("Backups are kept in %1 now.").arg(to));
            else
                emit self->failed(tr("New backups go to %1, but not all the old ones could be moved. The rest are in %2.").arg(to, from));
        }, Qt::QueuedConnection);
    });
}

// ---- Which saves

bool Backups::covers(const QString &id, int) const
{
    const Game *g = m_games->find(id);
    if (!g || !g->installed || g->kind != "game"_L1 || g->isLauncher() || g->minecraft() || // worlds can be many gigabytes
         Steam::isTool(g->sourceId, g->name))
        return false;
    const QVariantMap cloud = m_saves->state(id);
    return !cloud.value(u"supported"_s).toBool() || !cloud.value(u"on"_s).toBool();
}

static QString emulatorOf(const Game &g, const Emulators *emulators)
{
    QString use = emulators->choice(g.platform);
    for (const QVariant &v : emulators->choices(g.platform))
        if (v.toMap().value(u"id"_s) == g.proton)
            use = g.proton;
    return use.section(u':', 0, 0);
}

QString Backups::keyOf(const Game &g) const
{
    if (g.emulated())
        if (const QString e = emulatorOf(g, m_emulators); !sharedPlaces(e, true).isEmpty())
            return "emulator-"_L1 + e;
    return QString(g.id).replace(u':', u'-').replace(u'/', u'-');
}

QStringList Backups::sharedPlaces(const QString &emulator, bool sandboxed)
{
    static const QHash<QString, QString> apps{ { u"pcsx2"_s, u"net.pcsx2.PCSX2"_s }, { u"ppsspp"_s, u"org.ppsspp.PPSSPP"_s }, { u"rpcs3"_s, u"net.rpcs3.RPCS3"_s },
                                               { u"dolphin"_s, u"org.DolphinEmu.dolphin-emu"_s }, { u"eden"_s, u"dev.eden_emu.eden"_s },
                                               { u"duckstation"_s, u"org.duckstation.DuckStation"_s }, { u"cemu"_s, u"info.cemu.Cemu"_s }, { u"azahar"_s, u"org.azahar_emu.Azahar"_s }, { u"scummvm"_s, u"org.scummvm.ScummVM"_s },
                                               { u"shadps4"_s, u"net.shadps4.shadPS4"_s }, { u"vita3k"_s, {} }, { u"xenia"_s, {} } };
    if (!apps.contains(emulator))
        return {};
    const QString app = QDir::homePath() + "/.var/app/"_L1 + apps.value(emulator);
    const QString config = sandboxed ? app + "/config"_L1 : QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation),
                  data = sandboxed ? app + "/data"_L1 : QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (emulator == "pcsx2"_L1)
        return { config + "/PCSX2/memcards"_L1 };
    if (emulator == "ppsspp"_L1)
        return { config + "/ppsspp/PSP/SAVEDATA"_L1 };
    if (emulator == "rpcs3"_L1)
        return { config + "/rpcs3/dev_hdd0/home/00000001/savedata"_L1 };
    if (emulator == "eden"_L1)
        return { data + "/eden/nand/user/save"_L1 };
    if (emulator == "duckstation"_L1)
        return { config + "/duckstation/memcards"_L1, data + "/duckstation/memcards"_L1 };
    if (emulator == "cemu"_L1)
        return { data + "/Cemu/mlc01/usr/save/00050000"_L1 };
    if (emulator == "xenia"_L1) { // a folder for each profile; the one of zeros has the games' add-ons and updates
        const QString content = data + "/Xenia/content"_L1;
        static const QRegularExpression profile(u"^(?!0+$)[0-9A-Fa-f]{16}$"_s);
        QStringList out;
        for (const QString &d : QDir(content).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (profile.match(d).hasMatch())
                out << content + u'/' + d;
        return out.isEmpty() ? QStringList{ content + "/E000000000000000"_L1 } : out;
    }
    if (emulator == "azahar"_L1)
        return { data + "/azahar-emu/sdmc/Nintendo 3DS"_L1 };
    if (emulator == "scummvm"_L1)
        return { data + "/scummvm/saves"_L1 };
    if (emulator == "shadps4"_L1)
        return { data + "/shadPS4/home"_L1, data + "/shadPS4/savedata"_L1 };
    if (emulator == "vita3k"_L1)
        return { data + "/Vita3K/Vita3K/ux0/user/00/savedata"_L1 };
    // Wii discs and WiiWare; the rest there belongs to the console
    return { data + "/dolphin-emu/GC"_L1, data + "/dolphin-emu/Wii/title/00010000"_L1, data + "/dolphin-emu/Wii/title/00010001"_L1, data + "/dolphin-emu/Wii/title/00010004"_L1 };
}

Backups::Search Backups::searchFor(const Game &g) const
{
    Search s;
    for (const QJsonValue &v : about(pathOf(g)).value("places"_L1).toArray())
        s.chosen << v.toString();
    s.name = g.name;
    s.steamId = m_online->steamIdOf(g.id);
    s.gogId = g.source == "gog"_L1 ? g.sourceId : QString();
    s.where.source = g.source;
    s.where.storeId = g.sourceId;
    s.where.steam = steam;
    s.where.game = gameFolder ? gameFolder(g) : QString();
    if (g.emulated()) {
        const QString emulator = emulatorOf(g, m_emulators);
        bool sandboxed = true;
        for (const QVariant &v : m_emulators->list())
            if (v.toMap().value(u"id"_s) == emulator)
                sandboxed = v.toMap().value(u"way"_s) == "flatpak"_L1;
        s.emulated = true;
        s.shared = sharedPlaces(emulator, sandboxed);
        s.stem = QFileInfo(g.path).completeBaseName();
        s.beside << QFileInfo(g.path).absolutePath();
        if (emulator == "retroarch"_L1) {
            const QString config = sandboxed ? QDir::homePath() + "/.var/app/org.libretro.RetroArch/config"_L1 : QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
            s.beside << config + "/retroarch/saves"_L1 << config + "/retroarch/states"_L1;
        }
        return s;
    }
    if (g.source == "steam"_L1) {
        // Proton's folder is in the library that the game is in
        if (const qsizetype common = s.where.game.lastIndexOf("/common/"_L1); common > 0)
            if (const QString pfx = s.where.game.left(common) + "/compatdata/"_L1 + g.sourceId + "/pfx"_L1; QFileInfo(pfx + "/drive_c"_L1).isDir())
                s.where.prefix = pfx;
    } else {
        QString prefix = Library::prefixOf(g);
        if (g.fromLauncher() && !g.isLauncher()) // they're all in their launcher's
            if (const Game *launcher = m_games->find(Launchers::entryId(g.source)))
                prefix = Library::prefixOf(*launcher);
        if (QFileInfo(prefix + "/drive_c"_L1).isDir())
            s.where.prefix = prefix;
        s.where.native = s.where.prefix.isEmpty() || !Library::isWindowsProgram(g.path);
    }
    return s;
}

Backups::Found Backups::find(const Search &s)
{
    Found out;
    if (!s.chosen.isEmpty()) {
        for (const QString &p : s.chosen)
            if (QFileInfo::exists(p))
                out.places << p;
        if (out.places.isEmpty())
            out.error = tr("The chosen folder isn't there.");
        return out;
    }
    if (s.emulated) {
        if (!s.shared.isEmpty()) {
            for (const QString &p : s.shared)
                if (QFileInfo(p).isDir())
                    out.places << p;
        } else {
            static const QStringList kinds{ u"sav"_s, u"srm"_s, u"sa1"_s, u"sa2"_s, u"sa3"_s, u"sa4"_s, u"rtc"_s, u"dsv"_s, u"eep"_s, u"fla"_s, u"mpk"_s, u"sra"_s, u"mcr"_s, u"mcd"_s, u"bkr"_s, u"brm"_s };
            for (qsizetype i = 0; i < s.beside.size(); ++i) {
                QDirIterator it(s.beside[i], QDir::Files, i ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
                while (it.hasNext()) {
                    const QFileInfo f = it.nextFileInfo();
                    if (!f.fileName().startsWith(s.stem + u'.'))
                        continue;
                    const QString kind = f.fileName().mid(s.stem.size() + 1).section(u'.', 0, 0).toLower();
                    if (kinds.contains(kind) || kind.startsWith("state"_L1) || (kind.size() == 3 && kind.startsWith(u's') && kind.back().isDigit()))
                        out.places << f.filePath();
                }
            }
            out.places.sort();
        }
        if (out.places.isEmpty())
            out.error = tr("There are no saves yet, or the emulator keeps them somewhere else.");
        return out;
    }
    QFile list(listFile());
    if (!list.open(QIODevice::ReadOnly)) {
        out.error = tr("The list of where games keep their saves couldn't be fetched.");
        return out;
    }
    const SavePlaces::Entry entry = SavePlaces::find(list.readAll(), s.steamId, s.gogId, s.name);
    if (entry.patterns.isEmpty()) {
        out.error = tr("It isn't known where this game keeps its saves.");
        return out;
    }
    out.places = SavePlaces::expand(entry, s.where);
    if (out.places.isEmpty())
        out.error = tr("There are no saves yet, or they're somewhere else than usual.");
    return out;
}

// The list, fetched now and then. `done` comes in any case.
void Backups::withList(const std::function<void()> &done)
{
    const QFileInfo have(listFile());
    if ((have.exists() && have.lastModified().daysTo(QDateTime::currentDateTime()) < listDays) || !Online::enabled()) {
        done();
        return;
    }
    m_waiting << done;
    if (m_fetching)
        return;
    m_fetching = true;
    m_online->get(QUrl(Online::address(u"saves"_s, u"/mtkennerly/ludusavi-manifest/refs/heads/data/data/manifest.yaml"_s)), [this](int status, const QByteArray &body) {
        QPointer<Backups> self(this);
        QThreadPool::globalInstance()->start([self, status, body] {
            const QByteArray index = status == 200 ? SavePlaces::index(body) : QByteArray();
            const QString file = listFile();
            QDir().mkpath(QFileInfo(file).path());
            if (!index.isEmpty()) {
                QSaveFile f(file);
                if (f.open(QIODevice::WriteOnly) && f.write(index) == index.size())
                    f.commit();
            } else if (QFile old(file); old.exists() && old.open(QIODevice::ReadWrite)) { // it will do for another while
                old.setFileTime(QDateTime::currentDateTime().addDays(1 - listDays), QFileDevice::FileModificationTime);
            }
            QMetaObject::invokeMethod(qApp, [self] {
                if (!self)
                    return;
                self->m_fetching = false;
                for (const auto &d : std::exchange(self->m_waiting, {}))
                    d();
            }, Qt::QueuedConnection);
        });
    });
}

// ---- What's known

QJsonObject Backups::about(const QString &path) { return readJson(path + "/game.json"_L1); }

void Backups::remember(const Game &g, const QJsonObject &values)
{
    QJsonObject o = about(pathOf(g));
    for (auto it = values.begin(); it != values.end(); ++it)
        o.insert(it.key(), it.value());
    QDir().mkpath(pathOf(g));
    o.insert(u"name"_s, g.name); // for people who look in the folder
    writeJson(pathOf(g) + "/game.json"_L1, o);
    touch();
}

QVariantMap Backups::state(const QString &id, int) const
{
    const Game *g = m_games->find(id);
    if (!g)
        return {};
    const QJsonObject o = about(pathOf(*g));
    const Found found = m_found.value(id);
    const QVariantList all = copies(id);
    const QString key = keyOf(*g);
    QString shared;
    if (key.startsWith("emulator-"_L1))
        for (const QVariant &v : m_emulators->list())
            if (v.toMap().value(u"id"_s) == key.mid(9))
                shared = v.toMap().value(u"name"_s).toString();
    return { { u"on"_s, o.value("on"_L1).toBool(true) }, { u"busy"_s, m_busy.contains(key) }, { u"looked"_s, m_found.contains(id) },
             { u"places"_s, found.places }, { u"error"_s, found.error }, { u"chosen"_s, !o.value("places"_L1).toArray().isEmpty() }, { u"shared"_s, shared },
             { u"last"_s, all.isEmpty() ? 0.0 : all.first().toMap().value(u"when"_s).toDouble() } };
}

void Backups::look(const QString &id)
{
    if (!m_games->find(id))
        return;
    withList([this, id] {
        const Game *g = m_games->find(id);
        if (!g)
            return;
        QPointer<Backups> self(this);
        QThreadPool::globalInstance()->start([self, id, search = searchFor(*g)] {
            const Found found = find(search);
            QMetaObject::invokeMethod(qApp, [self, id, found] {
                if (!self)
                    return;
                self->m_found.insert(id, found);
                self->touch();
            }, Qt::QueuedConnection);
        });
    });
}

void Backups::setOn(const QString &id, bool on)
{
    if (const Game *g = m_games->find(id))
        remember(*g, { { u"on"_s, on } });
}

void Backups::choosePlace(const QString &id, const QString &folder)
{
    const Game *g = m_games->find(id);
    if (!g)
        return;
    const QString path = folder.isEmpty() ? QString() : QDir::cleanPath(folder);
    if (!path.isEmpty() && !SavePlaces::narrow(path, searchFor(*g).where)) {
        emit failed(tr("%1 has more than one game's saves in it. Choose a folder that's only for this game.").arg(path));
        return;
    }
    remember(*g, { { u"places"_s, path.isEmpty() ? QJsonArray() : QJsonArray{ path } } });
    m_found.remove(id);
    look(id);
}

QVariantList Backups::copies(const QString &id, int) const
{
    QVariantList out;
    const Game *g = m_games->find(id);
    if (!g)
        return out;
    const QString base = pathOf(*g);
    for (const QString &name : QDir(base).entryList({ u"20*"_s }, QDir::Dirs, QDir::Name | QDir::Reversed)) {
        const QJsonObject o = readJson(base + u'/' + name + "/about.json"_L1);
        if (!o.isEmpty())
            out << QVariantMap{ { u"name"_s, name }, { u"when"_s, o.value("when"_L1).toDouble() }, { u"size"_s, o.value("size"_L1).toDouble() } };
    }
    return out;
}

void Backups::openFolder(const QString &id)
{
    const Game *g = m_games->find(id);
    const QString path = g ? pathOf(*g) : folder();
    QDir().mkpath(path);
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

// ---- Copying

Backups::Result Backups::copy(const QString &base, const QStringList &places)
{
    // By size and date, to see whether anything changed since the last one
    QCryptographicHash h(QCryptographicHash::Sha256);
    qint64 size = 0;
    int count = 0;
    QHash<QString, QStringList> files;
    for (const QString &p : places) {
        files.insert(p, filesOf(p));
        for (const QString &f : std::as_const(files[p])) {
            const QFileInfo info(p + f);
            size += info.size();
            ++count;
            h.addData((p + f + u'\n' + QString::number(info.size()) + u'/' + QString::number(info.lastModified().toMSecsSinceEpoch()) + u'\n').toUtf8());
        }
    }
    if (count > mostFiles || size > mostBytes)
        return { tr("There's too much in its save folder for it to be only saves: %1").arg(places.join(u", "_s)) };
    if (!count)
        return { tr("There are no saves yet.") };
    const QString mark = QString::fromLatin1(h.result().toHex());
    QStringList have = QDir(base).entryList({ u"20*"_s }, QDir::Dirs, QDir::Name | QDir::Reversed);
    for (const QString &old : std::as_const(have))
        if (readJson(base + u'/' + old + "/about.json"_L1).value("mark"_L1).toString() == mark)
            return {};

    const QDateTime now = QDateTime::currentDateTime();
    QString name = now.toString(u"yyyy-MM-dd HH-mm-ss"_s);
    while (QFileInfo::exists(base + u'/' + name))
        name += u'+';
    const QString to = base + u'/' + name;
    QJsonArray list;
    for (qsizetype i = 0; i < places.size(); ++i) {
        const QString &p = places[i];
        const bool file = QFileInfo(p).isFile();
        for (const QString &f : std::as_const(files[p])) {
            if (!copyFile(p + f, to + u'/' + QString::number(i + 1) + (file ? u'/' + QFileInfo(p).fileName() : f))) {
                QDir(to).removeRecursively();
                return { tr("The saves couldn't be copied to %1.").arg(base) };
            }
        }
        list << QJsonObject{ { u"path"_s, p }, { u"file"_s, file } };
    }
    if (!writeJson(to + "/about.json"_L1, { { u"when"_s, now.toSecsSinceEpoch() }, { u"mark"_s, mark }, { u"size"_s, size }, { u"places"_s, list } })) {
        QDir(to).removeRecursively();
        return { tr("The saves couldn't be copied to %1.").arg(base) };
    }
    have.prepend(name);
    for (qsizetype i = copiesKept; i < have.size(); ++i)
        QDir(base + u'/' + have[i]).removeRecursively();
    return { {}, true };
}

QString Backups::putBack(const QString &from, const QStringList &placesNow, const QString &gameFolder)
{
    const QJsonArray places = readJson(from + "/about.json"_L1).value("places"_L1).toArray();
    if (places.isEmpty())
        return tr("The backup couldn't be read.");
    // The oldest one makes way for the one that's made now
    const QString held = QFileInfo(from).path() + "/held"_L1;
    QDir(held).removeRecursively();
    for (const QString &f : filesOf(from))
        if (!copyFile(from + f, held + f)) {
            QDir(held).removeRecursively();
            return tr("The backup couldn't be read.");
        }
    const auto done = qScopeGuard([&held] { QDir(held).removeRecursively(); });
    QStringList now = placesNow;
    for (const QJsonValue &v : places)
        if (const QString p = v.toObject().value("path"_L1).toString(); QFileInfo::exists(p) && !now.contains(p))
            now << p;
    bool any = false;
    for (const QString &p : std::as_const(now))
        any = any || !filesOf(p).isEmpty();
    if (any)
        if (const Result r = copy(QFileInfo(from).path(), now); !r.error.isEmpty())
            return r.error;
    for (qsizetype i = 0; i < places.size(); ++i) {
        const QString path = places[i].toObject().value("path"_L1).toString(), kept = held + u'/' + QString::number(i + 1);
        if (!path.startsWith(u'/'))
            continue;
        if (places[i].toObject().value("file"_L1).toBool()) {
            if (!copyFile(kept + u'/' + QFileInfo(path).fileName(), path))
                return tr("Not every file could be written.");
            continue;
        }
        QStringList extra;
        for (const QString &f : filesOf(path))
            if (!QFileInfo::exists(kept + f))
                extra << path + f;
        for (const QString &f : filesOf(kept))
            if (!copyFile(kept + f, path + f))
                return tr("Not every file could be written.");
        // Saves that were made since would confuse the game. They're in the backup made just now.
        if (gameFolder.isEmpty() || !path.startsWith(gameFolder + u'/'))
            for (const QString &f : std::as_const(extra))
                QFile::remove(f);
    }
    return {};
}

void Backups::run(const QString &id, bool quiet, const std::function<void(const Result &)> &done)
{
    const Game *g = m_games->find(id);
    const QString key = g ? keyOf(*g) : QString();
    if (!g || m_busy.contains(key)) {
        if (done)
            done({});
        return;
    }
    m_busy.insert(key);
    touch();
    withList([this, id, key, quiet, done] {
        const Game *g = m_games->find(id);
        if (!g) {
            m_busy.remove(key);
            touch();
            if (done)
                done({});
            return;
        }
        QPointer<Backups> self(this);
        QThreadPool::globalInstance()->start([self, id, key, quiet, done, name = g->name, to = pathOf(*g), search = searchFor(*g)] {
            const Found found = find(search);
            const Result r = found.places.isEmpty() ? Result{ found.error } : copy(to, found.places);
            QMetaObject::invokeMethod(qApp, [=] {
                if (!self)
                    return;
                self->m_busy.remove(key);
                self->m_found.insert(id, found);
                if (r.made)
                    if (const Game *game = self->m_games->find(id))
                        self->remember(*game, {});
                self->touch();
                if (!quiet && !r.error.isEmpty())
                    emit self->failed(name + ": "_L1 + r.error);
                else if (!quiet)
                    emit self->message(r.made ? tr("The saves of %1 are backed up.").arg(name) : tr("Nothing has changed since the last backup of %1.").arg(name));
                if (done)
                    done(r);
            }, Qt::QueuedConnection);
        });
    });
}

void Backups::backUp(const QString &id) { run(id, false); }

void Backups::afterPlay(const QString &id)
{
    if (!automatic() || !covers(id) || !state(id).value(u"on"_s).toBool() || m_soon.contains(id))
        return;
    m_soon.insert(id);
    // The last files may still be on their way to the disk
    QTimer::singleShot(4000, this, [this, id] {
        m_soon.remove(id);
        if (m_games->state(id).isEmpty() && covers(id))
            run(id, true);
    });
}

void Backups::backUpAll()
{
    if (!m_round.isEmpty())
        return;
    QSet<QString> seen;
    for (const Game &g : m_games->games())
        if (covers(g.id) && m_games->state(g.id).isEmpty() && !seen.contains(keyOf(g))) {
            seen.insert(keyOf(g));
            m_round << g.id;
        }
    m_roundAt = 0;
    m_roundMade = 0;
    touch();
    next();
}

void Backups::next()
{
    if (m_roundAt >= m_round.size()) {
        int have = 0;
        for (const QString &id : std::as_const(m_round))
            have += state(id).value(u"last"_s).toDouble() > 0;
        emit message(tr("%1 new backups. %2 of %3 installed games have one now.").arg(m_roundMade).arg(have).arg(m_round.size()));
        m_round.clear();
        touch();
        return;
    }
    run(m_round.at(m_roundAt), true, [this](const Result &r) {
        m_roundMade += r.made;
        ++m_roundAt;
        next();
    });
}

void Backups::restore(const QString &id, const QString &name)
{
    const Game *g = m_games->find(id);
    if (!g || name.contains(u'/'))
        return;
    const QString key = keyOf(*g), from = pathOf(*g) + u'/' + name;
    bool playing = false; // or another one of the emulator that has them all
    for (const Game &o : m_games->games())
        playing = playing || (!m_games->state(o.id).isEmpty() && keyOf(o) == key);
    if (playing || m_busy.contains(key)) {
        emit failed(playing ? tr("Close the game first.") : tr("Its saves are being backed up. Try again in a moment."));
        return;
    }
    m_busy.insert(key);
    touch();
    QPointer<Backups> self(this);
    QThreadPool::globalInstance()->start([self, key, from, game = g->name, folder = searchFor(*g).where.game, places = m_found.value(id).places] {
        const QString error = putBack(from, places, folder);
        QMetaObject::invokeMethod(qApp, [=] {
            if (!self)
                return;
            self->m_busy.remove(key);
            self->touch();
            if (error.isEmpty())
                emit self->message(tr("The saves of %1 are back. The ones from before are in a backup of their own.").arg(game));
            else
                emit self->failed(game + ": "_L1 + error);
        }, Qt::QueuedConnection);
    });
}
