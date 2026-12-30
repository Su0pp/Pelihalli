#include "minecraft.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

// Louhos keeps what it knows of an instance in one file, instance.json
static QList<Game> louhosInstances(const Minecraft::Launcher &launcher)
{
    static const QHash<QString, QString> loaders{ { u"fabric"_s, u"Fabric"_s }, { u"quilt"_s, u"Quilt"_s }, { u"forge"_s, u"Forge"_s }, { u"neoforge"_s, u"NeoForge"_s } };
    QList<Game> out;
    for (const QString &folder : QDir(launcher.instances).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString path = launcher.instances + u'/' + folder;
        QFile about(path + "/instance.json"_L1);
        if (QFileInfo::exists(path + "/.unfinished"_L1) || !about.open(QIODevice::ReadOnly))
            continue; // still being put together
        const QJsonObject o = QJsonDocument::fromJson(about.readAll()).object();
        if (o.isEmpty())
            continue;
        Game g;
        g.id = Minecraft::entryId(launcher, folder);
        g.source = u"minecraft"_s;
        g.sourceId = launcher.id + u'/' + folder;
        g.name = o.value("name"_L1).toString().trimmed();
        if (g.name.isEmpty())
            g.name = folder;
        g.path = path;
        g.installed = true;
        g.platform = u"linux"_s;
        g.playtime = std::max<qint64>(0, o.value("playSeconds"_L1).toInteger());
        const QDateTime last = QDateTime::fromString(o.value("lastPlayed"_L1).toString(), Qt::ISODate);
        g.lastPlayed = last.isValid() ? std::max<qint64>(0, last.toSecsSinceEpoch()) : 0;
        g.version = QStringList{ o.value("version"_L1).toString(), loaders.value(o.value("loader"_L1).toString()) }.join(u' ').trimmed();
        out << g;
    }
    return out;
}

QList<Minecraft::Launcher> Minecraft::launchers(const QString &home)
{
    static const QString app = u"org.prismlauncher.PrismLauncher"_s;
    struct Place { QString id, data; QStringList program; bool flatpak; };
    const QString native = home == QDir::homePath() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) : home + "/.local/share"_L1;
    const QList<Place> places{
        { u"prism"_s, native + "/PrismLauncher"_L1, { u"prismlauncher"_s }, false },
        { u"prism-flatpak"_s, home + "/.var/app/"_L1 + app + "/data/PrismLauncher"_L1, { u"flatpak"_s, u"run"_s, app }, true },
    };
    QList<Launcher> out;
    if (const QString all = native + "/louhos/instances"_L1; QFileInfo(all).isDir() && !QStandardPaths::findExecutable(u"louhos"_s).isEmpty())
        out << Launcher{ u"louhos"_s, u"Louhos"_s, all, { u"louhos"_s }, false };
    for (const Place &p : places) {
        if (!QFileInfo(p.data).isDir() || QStandardPaths::findExecutable(p.program.first()).isEmpty())
            continue;
        // The folder can be somewhere else, and is written relative to the launcher's own when it isn't
        const QString set = QSettings(p.data + "/prismlauncher.cfg"_L1, QSettings::IniFormat).value(u"InstanceDir"_s).toStringList().join(u", "_s); // written without quotes, a comma makes it a list
        const QString instances = QDir::cleanPath(QDir(p.data).absoluteFilePath(set.isEmpty() ? u"instances"_s : set));
        if (QFileInfo(instances).isDir())
            out << Launcher{ p.id, u"Prism Launcher"_s, instances, p.program, p.flatpak };
    }
    return out;
}

QList<Game> Minecraft::instances(const Launcher &launcher)
{
    if (launcher.id == "louhos"_L1)
        return louhosInstances(launcher);
    QList<Game> out;
    for (const QString &folder : QDir(launcher.instances).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString path = launcher.instances + u'/' + folder, about = path + "/instance.cfg"_L1;
        if (!QFileInfo::exists(about))
            continue; // such as .tmp, where new ones are put together
        const QSettings s(about, QSettings::IniFormat);
        Game g;
        g.id = entryId(launcher, folder);
        g.source = u"minecraft"_s;
        g.sourceId = launcher.id + u'/' + folder;
        g.name = s.value(u"name"_s).toStringList().join(u", "_s).trimmed();
        if (g.name.isEmpty())
            g.name = folder;
        g.path = path;
        g.installed = true;
        g.platform = u"linux"_s;
        g.playtime = std::max<qint64>(0, s.value(u"totalTimePlayed"_s).toLongLong());
        g.lastPlayed = std::max<qint64>(0, s.value(u"lastLaunchTime"_s).toLongLong() / 1000);

        QString version, loader;
        QFile pack(path + "/mmc-pack.json"_L1);
        if (pack.open(QIODevice::ReadOnly)) {
            static const QList<std::pair<QString, QString>> loaders{ { u"net.neoforged"_s, u"NeoForge"_s }, { u"net.minecraftforge"_s, u"Forge"_s },
                { u"net.fabricmc.fabric-loader"_s, u"Fabric"_s }, { u"org.quiltmc.quilt-loader"_s, u"Quilt"_s }, { u"com.mumfrey.liteloader"_s, u"LiteLoader"_s } };
            for (const QJsonValue &v : QJsonDocument::fromJson(pack.readAll()).object().value("components"_L1).toArray()) {
                const QJsonObject c = v.toObject();
                const QString uid = c.value("uid"_L1).toString();
                if (uid == "net.minecraft"_L1)
                    version = c.value("version"_L1).toString(c.value("cachedVersion"_L1).toString());
                for (const auto &[id, name] : loaders)
                    if (uid == id && !c.value("disabled"_L1).toBool())
                        loader = name;
            }
        }
        g.version = QStringList{ version, loader }.join(u' ').trimmed();
        out << g;
    }
    return out;
}

QStringList Minecraft::startCommand(const Launcher &l, const QString &folder) { return l.program + QStringList{ u"--launch"_s, folder }; }
QStringList Minecraft::showCommand(const Launcher &l, const QString &folder) { return l.program + QStringList{ u"--show"_s, folder }; }

QList<qint64> Minecraft::running(const Launcher &launcher, const QString &proc)
{
    QList<qint64> out;
    const QByteArray program = launcher.flatpak ? "prismlauncher" : launcher.program.value(0).toUtf8();
    for (const QString &pid : QDir(proc).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile name(proc + u'/' + pid + "/comm"_L1);
        if (!pid.at(0).isDigit() || !name.open(QIODevice::ReadOnly) || name.readAll().trimmed() != program)
            continue;
        // Its Flatpak is in /app, in there
        if (QFile::symLinkTarget(proc + u'/' + pid + "/exe"_L1).startsWith("/app/"_L1) == launcher.flatpak)
            out << pid.toLongLong();
    }
    return out;
}

QString Minecraft::gameFolder(const QString &instance)
{
    for (const QString &name : { u"/minecraft"_s, u"/.minecraft"_s })
        if (QFileInfo(instance + name).isDir())
            return instance + name;
    return instance + "/minecraft"_L1;
}

QString Minecraft::crashReport(const QString &instance, qint64 since)
{
    const QFileInfoList all = QDir(gameFolder(instance) + "/crash-reports"_L1).entryInfoList({ u"*.txt"_s }, QDir::Files, QDir::Time);
    return !all.isEmpty() && all.first().lastModified().toSecsSinceEpoch() >= since ? all.first().filePath() : QString();
}
