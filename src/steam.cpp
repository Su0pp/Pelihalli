#include "steam.h"
#include "appinfo.h"
#include "vdf.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QRegularExpression>
#include <QSet>
#include <limits>

using namespace Qt::StringLiterals;

namespace {

constexpr qint64 idBase = 76561197960265728; // id64 = base + account id

QString firstExisting(const QString &base, const QStringList &names)
{
    for (const QString &n : names)
        if (QFileInfo::exists(base + n))
            return base + n;
    return {};
}

} // namespace

Steam::LogTail::LogTail(const QString &file) : m_file(file), m_at(QFileInfo(file).size()) {}

QList<QByteArray> Steam::LogTail::lines()
{
    QFile f(m_file);
    if (m_file.isEmpty() || !f.open(QIODevice::ReadOnly))
        return {};
    if (f.size() < m_at) // Steam was started and began a new one
        m_at = 0;
    f.seek(m_at);
    QByteArray text = f.readAll();
    text.truncate(text.lastIndexOf('\n') + 1); // the rest is still being written
    m_at += text.size();
    return text.split('\n');
}

// gameprocess_log.txt:  "[time] AppID 620 adding PID 123 as a tracked process …"
//                       "[time] Remove 620 from running list"
// console_log.txt:      "[time] GameAction [AppID 620, ActionID 1] : LaunchApp changed task to Completed with …"
Steam::Progress Steam::progress(const QList<QByteArray> &lines, const QString &app)
{
    Progress out;
    const QByteArray id = app.toLatin1();
    for (const QByteArray &line : lines) {
        if (line.contains("AppID " + id + " adding PID"))
            out.active = true, out.ended = false;
        else if (line.contains("Remove " + id + " from running list"))
            out.ended = true;
        else if (line.contains("GameAction [AppID " + id + ",")) {
            out.active = true;
            out.done = line.contains("changed task to Completed");
            out.script = out.script || line.contains("ProcessingInstallScript");
            out.failed = line.contains("LaunchApp failed");
        }
    }
    return out;
}

Steam::Install Steam::find(const QString &home)
{
    struct Candidate { const char *path; bool flatpak; };
    static constexpr Candidate candidates[] = {
        { "/.local/share/Steam", false },
        { "/.steam/steam", false },
        { "/.steam/root", false },
        { "/.steam/debian-installation", false },
        { "/.var/app/com.valvesoftware.Steam/.local/share/Steam", true },
        { "/.var/app/com.valvesoftware.Steam/data/Steam", true },
    };
    for (const Candidate &c : candidates) {
        const QString root = QFileInfo(home + QLatin1String(c.path)).canonicalFilePath();
        if (!root.isEmpty() && QFileInfo(root + "/steamapps"_L1).isDir())
            return { root, c.flatpak };
    }
    return {};
}

Steam::User Steam::currentUser(const QString &root)
{
    const Vdf file = Vdf::load(root + "/config/loginusers.vdf"_L1);
    User best;
    qint64 bestTime = -1;
    for (const Vdf &u : file[u"users"].children) {
        const qint64 id = u.name.toLongLong();
        if (id <= idBase)
            continue;
        // The most recent account, or the latest sign-in when none is marked
        const qint64 time = u.number(u"MostRecent") ? std::numeric_limits<qint64>::max() : u.number(u"Timestamp");
        if (time > bestTime) {
            bestTime = time;
            best = { u.name, QString::number(id - idBase), u.text(u"PersonaName") };
        }
    }
    return best;
}

QStringList Steam::libraryFolders(const QString &root)
{
    QStringList out;
    QSet<QString> seen;
    auto add = [&](const QString &path) {
        const QString real = QFileInfo(path + "/steamapps"_L1).canonicalFilePath();
        if (!real.isEmpty() && !seen.contains(real)) {
            seen.insert(real);
            out << real;
        }
    };
    add(root);
    const Vdf file = Vdf::load(root + "/steamapps/libraryfolders.vdf"_L1);
    for (const Vdf &f : file[u"libraryfolders"].children) {
        bool isNumber = false;
        f.name.toInt(&isNumber);
        if (isNumber)
            add(f.children.isEmpty() ? f.value : f.text(u"path")); // plain value: old format
    }
    return out;
}

bool Steam::isTool(const QString &appId, const QString &name)
{
    static const QRegularExpression tool(
        u"^(Proton (\\d|Experimental|Hotfix|Next|EasyAntiCheat|BattlEye)|Steam Linux Runtime|Steamworks Common)"_s);
    return appId == "228980"_L1 || tool.match(name).hasMatch();
}

QList<Game> Steam::installedGames(const QString &root, const User &user)
{
    QList<Game> games;
    QSet<QString> seen;
    for (const QString &folder : libraryFolders(root)) {
        const QDir dir(folder);
        for (const QString &file : dir.entryList({ u"appmanifest_*.acf"_s }, QDir::Files, QDir::Name)) {
            const Vdf app = Vdf::load(dir.filePath(file))[u"AppState"];
            Game g;
            g.sourceId = app.text(u"appid");
            g.name = app.text(u"name");
            if (g.sourceId.isEmpty() || g.name.isEmpty() || seen.contains(g.sourceId))
                continue;
            if (!(app.number(u"StateFlags") & 4)) // 4 = fully installed; the rest is a download in progress
                continue;
            seen.insert(g.sourceId);
            g.id = "steam:"_L1 + g.sourceId;
            g.source = u"steam"_s;
            g.installed = true;
            g.size = app.number(u"SizeOnDisk");
            g.lastPlayed = app.number(u"LastPlayed");
            if (installDir(folder, g.sourceId).startsWith(folder + "/music/"_L1))
                g.kind = u"soundtrack"_s;
            applyPictures(g, root, user);
            games << g;
        }
    }
    applyPlaytime(games, root, user);
    applyKind(games, root);
    return games;
}

void Steam::applyKind(QList<Game> &games, const QString &root)
{
    // The file is big and rarely changes. Scans run on other threads, hence the lock.
    static QMutex mutex;
    static QHash<QString, AppInfo::App> apps;
    static QString readFrom;
    static QDateTime readAt;
    const QMutexLocker lock(&mutex);
    const QFileInfo file(root + "/appcache/appinfo.vdf"_L1);
    if (file.filePath() != readFrom || file.lastModified() != readAt) {
        apps = AppInfo::load(file.filePath());
        readFrom = file.filePath();
        readAt = file.lastModified();
    }
    // "EP" is a record, "EP 2" an episode
    static const QRegularExpression soundtrack(u"\\b(?i:soundtrack|OST|(official|original|game) score)\\b|\\bEP\\b(?!\\W*\\d)"_s);
    for (Game &g : games) {
        if (g.kindOwn)
            continue;
        const QString type = apps.value(g.sourceId).type;
        // Older soundtracks were sold as add-ons, and some still go by that here
        if (g.kind == "soundtrack"_L1 && g.installed && type != "game"_L1)
            continue; // it's in Steam's music folder
        if (type == "music"_L1 || ((type.isEmpty() || type == "dlc"_L1) && soundtrack.match(g.name).hasMatch()))
            g.kind = u"soundtrack"_s;
        else if (type == "tool"_L1 || type == "application"_L1 || type == "config"_L1 || isTool(g.sourceId, g.name))
            g.kind = u"tool"_s;
        else
            g.kind = u"game"_s;
    }
}

void Steam::applyPlaytime(QList<Game> &games, const QString &root, const User &user)
{
    if (user.accountId.isEmpty())
        return;
    const Vdf file = Vdf::load(root + "/userdata/"_L1 + user.accountId + "/config/localconfig.vdf"_L1);
    const Vdf &apps = file[u"UserLocalConfigStore"][u"Software"][u"Valve"][u"Steam"][u"apps"];
    QHash<QString, const Vdf *> byId;
    for (const Vdf &a : apps.children)
        byId.insert(a.name, &a);
    for (Game &g : games) {
        if (const Vdf *a = byId.value(g.sourceId)) {
            g.playtime = std::max(g.playtime, a->number(u"Playtime") * 60);
            g.lastPlayed = std::max(g.lastPlayed, a->number(u"LastPlayed"));
        }
    }
}

void Steam::applyPictures(Game &g, const QString &root, const User &user)
{
    // Pictures you set yourself in Steam
    if (!user.accountId.isEmpty()) {
        const QString grid = root + "/userdata/"_L1 + user.accountId + "/config/grid/"_L1 + g.sourceId;
        g.cover = firstExisting(grid, { u"p.png"_s, u"p.jpg"_s, u"p.jpeg"_s, u"p.webp"_s });
        g.hero = firstExisting(grid, { u"_hero.png"_s, u"_hero.jpg"_s, u"_hero.jpeg"_s, u"_hero.webp"_s });
        g.logo = firstExisting(grid, { u"_logo.png"_s, u"_logo.webp"_s });
    }

    // Steam's cache. The current layout is <appid>/<name>, or <appid>/<hash>/<name> for
    // pictures replaced since; before 2024 it was <appid>_<name>.
    const QString cache = root + "/appcache/librarycache/"_L1 + g.sourceId;
    QStringList bases{ cache + u'/' };
    for (const QString &sub : QDir(cache).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time))
        bases << cache + u'/' + sub + u'/';
    bases << cache + u'_';
    auto pick = [&](QString &slot, const QStringList &names) {
        for (const QString &name : names)
            for (const QString &base : bases)
                if (slot.isEmpty() && QFileInfo::exists(base + name))
                    slot = base + name;
    };
    pick(g.cover, { u"library_600x900.jpg"_s, u"library_capsule.jpg"_s });
    pick(g.hero, { u"library_hero.jpg"_s });
    pick(g.logo, { u"logo.png"_s });
}

QString Steam::installDir(const QString &folder, const QString &appId)
{
    const QString name = Vdf::load(folder + "/appmanifest_"_L1 + appId + ".acf"_L1)[u"AppState"].text(u"installdir");
    if (name.isEmpty())
        return {};
    // Soundtracks have a folder of their own
    const QString music = folder + "/music/"_L1 + name, common = folder + "/common/"_L1 + name;
    return !QFileInfo::exists(common) && QFileInfo::exists(music) ? music : common;
}

QList<Game> Steam::parseOwned(const QByteArray &json, bool *ok)
{
    const QJsonObject response = QJsonDocument::fromJson(json).object().value("response"_L1).toObject();
    *ok = response.contains("game_count"_L1);
    QList<Game> games;
    for (const QJsonValue &v : response.value("games"_L1).toArray()) {
        const QJsonObject o = v.toObject();
        Game g;
        g.sourceId = QString::number(o.value("appid"_L1).toInteger());
        g.name = o.value("name"_L1).toString();
        if (g.name.isEmpty())
            continue;
        g.id = "steam:"_L1 + g.sourceId;
        g.source = u"steam"_s;
        g.playtime = o.value("playtime_forever"_L1).toInteger() * 60;
        g.lastPlayed = o.value("rtime_last_played"_L1).toInteger();
        games << g;
    }
    return games;
}

QStringList Steam::program(const Install &install)
{
    return install.flatpak ? QStringList{ u"flatpak"_s, u"run"_s, u"com.valvesoftware.Steam"_s } : QStringList{ u"steam"_s };
}

bool Steam::isOpen(const QString &proc)
{
    for (const QString &pid : QDir(proc).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (pid.at(0).isDigit())
            if (QFile f(proc + u'/' + pid + "/comm"_L1); f.open(QIODevice::ReadOnly))
                if (const QByteArray name = f.readAll().trimmed(); name == "steam" || name == "steam.sh")
                    return true;
    return false;
}

QStringList Steam::launch(const Install &install, const QString &appId, const QStringList &arguments)
{
    return program(install) + QStringList{ u"-applaunch"_s, appId } + arguments;
}

QStringList Steam::command(const Install &install, const QString &verb, const QString &appId)
{
    const QString url = "steam://"_L1 + verb + u'/' + appId;
    if (install.flatpak)
        return { u"flatpak"_s, u"run"_s, u"com.valvesoftware.Steam"_s, url };
    return { u"steam"_s, url };
}
