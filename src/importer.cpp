#include "importer.h"
#include "launchers.h"
#include "steam.h"
#include "stores.h"
#include "yaml.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QStorageInfo>

#include <sys/xattr.h>

using namespace Qt::StringLiterals;

namespace {

using Importer::Found;

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

QString expand(QString path)
{
    path.replace("$HOME"_L1, QDir::homePath());
    return path.startsWith("~/"_L1) ? QDir::homePath() + path.mid(1) : path;
}

QString quoted(const QString &s)
{
    static const QRegularExpression plain(u"^[\\w@%+=:,./-]+$"_s);
    return plain.match(s).hasMatch() ? s : u'\'' + QString(s).replace(u'\'', "'\\''"_L1) + u'\'';
}

// A program that turns out to be a GOG or Epic game: both leave a note in the game's folder.
void recognise(Found &f)
{
    // The launchers themselves; games started through them come with the launcher
    if (const QString launcher = Launchers::launcherOf(f.path); !launcher.isEmpty() && f.windows) {
        f.source = launcher;
        f.sourceId = u"launcher"_s;
        f.name = Launchers::nameOf(launcher);
        f.options.clear();
        f.workdir.clear();
        f.playtime = f.lastPlayed = 0;
        return;
    }
    QString at = QFileInfo(f.path).path();
    for (int i = 0; i < 5 && at.count(u'/') > 2; ++i, at = QFileInfo(at).path()) {
        for (const QString &file : QDir(at).entryList({ u"goggame-*.info"_s }, QDir::Files)) {
            const QJsonObject o = readJson(at + u'/' + file);
            const QString id = o.value("rootGameId"_L1).toString(o.value("gameId"_L1).toString());
            if (id.isEmpty())
                continue;
            f.dlc = QDir(at).entryList({ u"goggame-*.info"_s }, QDir::Files).size() > 1;
            f.language = o.value("languages"_L1).toArray().at(0).toString();
            f.source = u"gog"_s;
            f.sourceId = id;
            f.path = at;
            return;
        }
        for (const QString &file : QDir(at + "/.egstore"_L1).entryList({ u"*.mancpn"_s }, QDir::Files)) {
            if (const QString app = readJson(at + "/.egstore/"_L1 + file).value("AppName"_L1).toString(); !app.isEmpty()) {
                f.source = u"epic"_s;
                f.sourceId = app;
                f.path = at;
                return;
            }
        }
    }
}

// Legendary's own list, which Heroic and Rare use too
QList<Found> legendary(const QString &config, const QString &launcher)
{
    QList<Found> out;
    const QJsonObject all = readJson(config + "/installed.json"_L1);
    for (auto it = all.begin(); it != all.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        if (o.value("is_dlc"_L1).toBool() || o.value("platform"_L1).toString() == "Mac"_L1)
            continue;
        Found f;
        f.launcher = launcher;
        f.source = u"epic"_s;
        f.sourceId = it.key();
        f.name = o.value("title"_L1).toString();
        f.path = o.value("install_path"_L1).toString();
        f.config = config;
        out << f;
    }
    return out;
}

void heroicSettings(Found &f, const QString &heroic, const QString &app, const QJsonObject &times)
{
    const QJsonObject all = readJson(heroic + "/GamesConfig/"_L1 + app + ".json"_L1), s = all.value(app).toObject();
    if (f.windows)
        f.prefix = Importer::usablePrefix(expand(s.value("winePrefix"_L1).toString()));
    QList<std::pair<QString, QString>> env;
    for (const QJsonValue &v : s.value("enviromentOptions"_L1).toArray()) // Heroic's spelling
        env << std::pair(v.toObject().value("key"_L1).toString(), v.toObject().value("value"_L1).toString());
    QStringList wrapper;
    for (const QJsonValue &v : s.value("wrapperOptions"_L1).toArray())
        wrapper << (quoted(v.toObject().value("exe"_L1).toString()) + u' ' + v.toObject().value("args"_L1).toString()).trimmed();
    if (s.value("useGameMode"_L1).toBool())
        wrapper.prepend(u"gamemoderun"_s);
    if (s.value("showMangohud"_L1).toBool())
        wrapper.prepend(u"mangohud"_s);
    f.options = Importer::options(env, wrapper.join(u' '), s.value("launcherArgs"_L1).toString());
    const QJsonObject t = times.value(app).toObject();
    f.playtime = t.value("totalPlayed"_L1).toInteger() * 60;
    f.lastPlayed = QDateTime::fromString(t.value("lastPlayed"_L1).toString(), Qt::ISODate).toSecsSinceEpoch();
    if (t.value("lastPlayed"_L1).toString().isEmpty())
        f.lastPlayed = 0;
}

QList<Found> heroic(const QString &folder)
{
    QList<Found> out;
    const QJsonObject times = readJson(folder + "/store/timestamp.json"_L1);
    const QJsonObject times2 = times.isEmpty() ? readJson(folder + "/timestamp.json"_L1) : times;
    for (Found f : legendary(folder + "/legendaryConfig/legendary"_L1, u"Heroic"_s)) {
        heroicSettings(f, folder, f.sourceId, times2);
        out << f;
    }

    QHash<QString, QString> names;
    for (const QJsonValue &v : readJson(folder + "/store_cache/gog_library.json"_L1).value("games"_L1).toArray())
        names.insert(v.toObject().value("app_name"_L1).toString(), v.toObject().value("title"_L1).toString());
    for (const QJsonValue &v : readJson(folder + "/gog_store/installed.json"_L1).value("installed"_L1).toArray()) {
        const QJsonObject o = v.toObject();
        const QString platform = o.value("platform"_L1).toString();
        if (o.value("is_dlc"_L1).toBool() || (platform != "windows"_L1 && platform != "linux"_L1))
            continue;
        Found f;
        f.launcher = u"Heroic"_s;
        f.source = u"gog"_s;
        f.sourceId = o.value("appName"_L1).toString();
        f.path = o.value("install_path"_L1).toString();
        f.name = names.value(f.sourceId, QFileInfo(f.path).fileName());
        f.windows = platform == "windows"_L1;
        f.language = o.value("language"_L1).toString();
        f.dlc = o.value("installedWithDLCs"_L1).toBool() || !o.value("installedDLCs"_L1).toArray().isEmpty();
        f.config = folder + "/gogdlConfig/heroic_gogdl"_L1;
        heroicSettings(f, folder, f.sourceId, times2);
        out << f;
    }

    // Games added to Heroic by hand
    for (const QJsonValue &v : readJson(folder + "/sideload_apps/library.json"_L1).value("games"_L1).toArray()) {
        const QJsonObject o = v.toObject(), install = o.value("install"_L1).toObject();
        const QString platform = install.value("platform"_L1).toString().toLower();
        if (platform == "browser"_L1 || platform == "mac"_L1)
            continue;
        Found f;
        f.launcher = u"Heroic"_s;
        f.source = u"own"_s;
        f.name = o.value("title"_L1).toString();
        f.path = expand(install.value("executable"_L1).toString());
        f.windows = platform != "linux"_L1;
        heroicSettings(f, folder, o.value("app_name"_L1).toString(), times2);
        recognise(f);
        out << f;
    }
    return out;
}

QList<Found> lutris(const QString &data, const QString &config)
{
    QList<Found> out;
    if (!QFile::exists(data + "/pga.db"_L1))
        return out;
    const QString connection = u"lutris"_s;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, connection);
        db.setDatabaseName(data + "/pga.db"_L1);
        db.setConnectOptions(u"QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=2000"_s);
        QSqlQuery q(db);
        if (db.open() && (q = QSqlQuery(db)).exec(u"SELECT name, runner, directory, configpath, playtime, lastplayed FROM games WHERE installed=1"_s)) {
            while (q.next()) {
                const QString runner = q.value(1).toString(), file = q.value(3).toString();
                if ((runner != "wine"_L1 && runner != "linux"_L1) || file.isEmpty())
                    continue;
                QVariantMap y;
                for (const QString &at : { config, data })
                    if (y.isEmpty())
                        y = Yaml::read(at + "/games/"_L1 + file + ".yml"_L1);
                const QVariantMap game = y.value(u"game"_s).toMap(), system = y.value(u"system"_s).toMap();
                const QString folder = expand(q.value(2).toString()), exe = expand(game.value(u"exe"_s).toString());
                Found f;
                f.launcher = u"Lutris"_s;
                f.source = u"own"_s;
                f.name = q.value(0).toString();
                f.windows = runner == "wine"_L1;
                f.workdir = expand(game.value(u"working_dir"_s).toString());
                // Sometimes written the Windows way, or in another case
                for (const QString &base : { folder, f.workdir, expand(game.value(u"prefix"_s).toString()) })
                    if (!QFileInfo(f.path).isFile() && !exe.isEmpty())
                        f.path = exe.startsWith(u'/') ? Stores::findPath(u"/"_s, exe.mid(1)).mid(1) : base.isEmpty() ? QString() : Stores::findPath(base, exe);
                if (f.windows)
                    f.prefix = Importer::usablePrefix(expand(game.value(u"prefix"_s).toString()));
                QList<std::pair<QString, QString>> env;
                const QVariantMap variables = system.value(u"env"_s).toMap();
                for (auto it = variables.begin(); it != variables.end(); ++it)
                    env << std::pair(it.key(), it.value().toString());
                QStringList wrapper;
                if (system.value(u"mangohud"_s).toString() == "true"_L1)
                    wrapper << u"mangohud"_s;
                if (system.value(u"gamemode"_s).toString() == "true"_L1)
                    wrapper << u"gamemoderun"_s;
                if (const QString command = system.value(u"prefix_command"_s).toString(); !command.isEmpty())
                    wrapper << command;
                f.options = Importer::options(env, wrapper.join(u' '), game.value(u"args"_s).toString());
                f.playtime = qint64(q.value(4).toDouble() * 3600);
                f.lastPlayed = q.value(5).toLongLong();
                recognise(f);
                if (f.source != "own"_L1)
                    f.workdir.clear();
                out << f;
            }
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return out;
}

QList<Found> bottles(const QString &folder)
{
    QList<Found> out;
    for (const QString &name : QDir(folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString bottle = folder + u'/' + name;
        const QVariantMap programs = Yaml::read(bottle + "/bottle.yml"_L1).value(u"External_Programs"_s).toMap();
        for (const QVariant &v : programs) {
            const QVariantMap p = v.toMap();
            if (p.value(u"removed"_s).toString() == "true"_L1)
                continue;
            Found f;
            f.launcher = u"Bottles"_s;
            f.source = u"own"_s;
            f.name = p.value(u"name"_s).toString();
            f.path = expand(p.value(u"path"_s).toString());
            f.prefix = Importer::usablePrefix(bottle);
            f.options = p.value(u"arguments"_s).toString().contains("%command%"_L1) ? p.value(u"arguments"_s).toString()
                                                                                    : Importer::options({}, {}, p.value(u"arguments"_s).toString());
            recognise(f);
            out << f;
        }
    }
    return out;
}

// A folder picked in a sandboxed program's file dialog reaches it under a stand-in path,
// …/doc/<number>/<name of the folder>/…, which is all it knows. The document portal knows the real one.
// When it has forgotten, the usual places are searched for `proof`, a file in the game's folder.
QString outside(const QString &path, const QString &proof)
{
    static const QRegularExpression portal(u"^/run/(?:user/\\d+|flatpak)/doc/(?:by-app/[^/]+/)?([^/]+)(?:/(.+))?$"_s);
    const auto m = portal.match(path);
    if (!m.hasMatch())
        return path;
    const QString number = m.captured(1), rest = m.captured(2), below = rest.section(u'/', 1);

    // The portal writes on the files themselves where they are
    char told[4096];
    if (const ssize_t n = getxattr(QFile::encodeName(path).constData(), "user.document-portal.host-path", told, sizeof told); n > 1) {
        const QString p = QFile::decodeName(QByteArray(told, told[n - 1] ? n : n - 1));
        if (p.startsWith(u'/') && QFileInfo::exists(p))
            return p;
    }

    QDBusMessage ask = QDBusMessage::createMethodCall(u"org.freedesktop.portal.Documents"_s, u"/org/freedesktop/portal/documents"_s,
                                                      u"org.freedesktop.portal.Documents"_s, u"Info"_s);
    ask << number;
    const QDBusMessage answer = QDBusConnection::sessionBus().call(ask, QDBus::Block, 2000);
    if (answer.type() == QDBusMessage::ReplyMessage && !answer.arguments().isEmpty()) {
        QByteArray real = answer.arguments().first().toByteArray();
        if (const qsizetype end = real.indexOf('\0'); end >= 0)
            real.truncate(end);
        const QString folder = QFile::decodeName(real);
        if (rest.isEmpty()) // a file was chosen, and this is where the portal shows it
            return folder.startsWith(u'/') && QFileInfo(folder).dir().exists() ? QFileInfo(folder).path() : path;
        if (folder.startsWith(u'/'))
            for (const QString &p : { below.isEmpty() ? folder : folder + u'/' + below, QFileInfo(folder).path() + u'/' + rest })
                if (QFileInfo::exists(p))
                    return p;
    }

    if (rest.isEmpty())
        return path;

    QStringList places{ QDir::homePath() };
    for (const QFileInfo &f : QDir(QDir::homePath()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        places << f.filePath();
    for (const QStorageInfo &v : QStorageInfo::mountedVolumes())
        if (v.isValid() && v.isReady() && v.device().startsWith("/dev/"))
            places << v.rootPath();
    for (const QString &place : std::as_const(places))
        if (const QString p = place + u'/' + rest; QFileInfo::exists(p + u'/' + proof))
            return p;
    return path;
}

// The launcher Epic made in 2026, which runs on Linux itself. It keeps a log: one line for every
// change, the last one about an installation counts.
QList<Found> epicLauncher(const QString &folder)
{
    QHash<QString, QJsonObject> last;
    QStringList order;
    QFile f(folder + "/installations.jsonl"_L1);
    if (!f.open(QIODevice::ReadOnly) || f.size() == 0) {
        f.setFileName(folder + "/installations.jsonl.prev"_L1);
        if (!f.open(QIODevice::ReadOnly))
            return {};
    }
    while (!f.atEnd()) {
        const QJsonObject o = QJsonDocument::fromJson(f.readLine()).object();
        const QString id = o.value("installationId"_L1).toString();
        if (id.isEmpty())
            continue;
        if (!last.contains(id))
            order << id;
        last.insert(id, o);
    }
    if (order.isEmpty())
        return {};
    const QJsonObject catalog = readJson(folder + "/cache/prod/catalog-cache.json"_L1).value("items"_L1).toObject();
    QList<Found> out;
    for (const QString &id : std::as_const(order)) {
        const QJsonObject o = last.value(id);
        if (o.value("deleted"_L1).toBool() || !o.value("complete"_L1).toBool(true) || !o.value("parentInstallationId"_L1).toString().isEmpty()
            || o.value("isFab"_L1).toBool())
            continue;
        Found g;
        g.launcher = u"Epic Games Launcher"_s;
        g.source = u"epic"_s;
        g.sourceId = o.value("artifactId"_L1).toString();
        g.path = outside(o.value("dir"_L1).toString(), ".egstore/"_L1 + id + ".manifest"_L1);
        if (o.value("platform"_L1).toString(u"Windows"_s).compare("Windows"_L1, Qt::CaseInsensitive) != 0)
            g.problem = QCoreApplication::translate("Importer", "Its %1 version isn't supported yet").arg(o.value("platform"_L1).toString());
        else if ((g.lost = !QFileInfo(g.path).isDir()))
            g.problem = QCoreApplication::translate("Importer", "Its folder wasn't found. Press here to choose it");
        g.name = catalog.value(o.value("itemId"_L1).toString()).toObject().value("item"_L1).toObject().value("title"_L1).toString();
        if (g.name.isEmpty())
            g.name = QFileInfo(g.path).fileName();
        for (const char *key : { "installationId", "artifactId", "itemId" })
            if (const QString name = o.value(QLatin1String(key)).toString(); g.prefix.isEmpty() && !name.isEmpty() && !name.contains(u'/'))
                for (const QString &n : { name, name.toLower(), QString(name).remove(u'-').toLower() })
                    if (g.prefix.isEmpty())
                        g.prefix = Importer::usablePrefix(folder + "/compat/compatdata/"_L1 + n);
        if (!g.sourceId.isEmpty())
            out << g;
    }
    return out;
}

// The launchers as non-Steam games. Steam numbers those from 2^31 up; its own games with one of these
// launchers inside have smaller numbers.
QList<Found> besideSteam(const QString &steam)
{
    QList<Found> out;
    const QString folder = steam + "/steamapps/compatdata"_L1;
    for (const QString &name : QDir(folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool number = false;
        const qulonglong id = name.toULongLong(&number);
        if (number && id < (1ull << 31))
            continue;
        const QString prefix = Importer::usablePrefix(folder + u'/' + name);
        for (const QString &launcher : Launchers::ids()) {
            Found f;
            f.path = Launchers::program(launcher, prefix);
            if (f.path.isEmpty())
                continue;
            f.launcher = u"Steam"_s;
            f.prefix = prefix;
            recognise(f);
            out << f;
        }
    }
    return out;
}

} // namespace

QString Importer::usablePrefix(const QString &path)
{
    if (path.isEmpty())
        return {};
    for (const QString &p : { path, path + "/pfx"_L1 }) {
        if (!QFileInfo(p + "/drive_c"_L1).isDir())
            continue;
        // Proton only has 64-bit ones
        QFile f(p + "/system.reg"_L1);
        if (f.open(QIODevice::ReadOnly) && f.read(400).contains("#arch=win32"))
            return {};
        return QFileInfo(p).absoluteFilePath();
    }
    return {};
}

QString Importer::options(const QList<std::pair<QString, QString>> &env, const QString &wrapper, const QString &arguments)
{
    static const QRegularExpression name(u"^[A-Za-z_]\\w*$"_s);
    QStringList before;
    for (const auto &[key, value] : env)
        if (name.match(key).hasMatch() && key != "WINEPREFIX"_L1 && key != "PROTONPATH"_L1)
            before << key + u'=' + quoted(value);
    if (!wrapper.trimmed().isEmpty())
        before << wrapper.trimmed();
    if (before.isEmpty())
        return arguments.trimmed();
    return (before.join(u' ') + " %command% "_L1 + arguments.trimmed()).trimmed();
}

QString Importer::realPath(const QString &path)
{
    return outside(path, QString());
}

QList<Found> Importer::find()
{
    const QString home = QDir::homePath(), config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation),
                  data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation), apps = home + "/.var/app/"_L1;
    QList<Found> out;
    out << heroic(config + "/heroic"_L1) << heroic(apps + "com.heroicgameslauncher.hgl/config/heroic"_L1);
    out << legendary(config + "/legendary"_L1, u"Legendary"_s) << legendary(apps + "io.github.dummerle.rare/config/legendary"_L1, u"Rare"_s);
    out << epicLauncher(data + "/com.epicgames.eglv2"_L1);
    // As a Flatpak it's packaged by several people, under names of their own
    for (const QString &app : QDir(apps).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        out << epicLauncher(apps + app + "/data/com.epicgames.eglv2"_L1);
    out << lutris(data + "/lutris"_L1, config + "/lutris"_L1) << lutris(apps + "net.lutris.Lutris/data/lutris"_L1, apps + "net.lutris.Lutris/config/lutris"_L1);
    out << bottles(data + "/bottles/bottles"_L1) << bottles(apps + "com.usebottles.bottles/data/bottles/bottles"_L1);
    if (const Steam::Install steam = Steam::find(home); steam.isValid())
        out << besideSteam(steam.root);
    // What a launcher still lists but isn't there any more, or is on a drive that isn't plugged in
    out.removeIf([](const Found &f) { return f.name.isEmpty() || f.path.isEmpty() || (f.problem.isEmpty() && !(f.source == "own"_L1 || f.sourceId == "launcher"_L1 ? QFileInfo(f.path).isFile() : QFileInfo(f.path).isDir())); });
    for (qsizetype i = 0; i < out.size(); ++i)
        out[i].key = QString::number(i);
    std::stable_sort(out.begin(), out.end(), [](const Found &a, const Found &b) { return a.name.localeAwareCompare(b.name) < 0; });
    return out;
}
