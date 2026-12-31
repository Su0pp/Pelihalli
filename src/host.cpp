#include "host.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace Host {

QString named(const char *variable)
{
    const QString path = qEnvironmentVariable(variable);
    return !path.isEmpty() && QFileInfo::exists(path) ? path : QString();
}

QString file()
{
    const QString named = Host::named("PELIHALLI_PROGRAM");
    return named.isEmpty() ? QCoreApplication::applicationFilePath() : named;
}

QString program()
{
    const QString found = QStandardPaths::findExecutable(u"pelihalli"_s);
    if (found.isEmpty())
        return file();
    const QString real = QFileInfo(found).canonicalFilePath();
    // Each version is somewhere else in Nix's store, and old ones are removed, so a path wouldn't last
    if (real == QFileInfo(file()).canonicalFilePath() || (!named("PELIHALLI_PROGRAM").isEmpty() && real.startsWith("/nix/store/"_L1)))
        return u"pelihalli"_s;
    return file();
}

QStringList fit(const QStringList &command, const QString &runner, const QString &store)
{
    if (runner.isEmpty() || command.isEmpty())
        return command;
    const auto foreign = [&store](const QString &path) {
        const QFileInfo f(path);
        return f.isFile() && !f.canonicalFilePath().startsWith(store);
    };
    const QString first = command.first(), path = first.contains(u'/') ? first : QStandardPaths::findExecutable(first);
    if (path.isEmpty())
        return command;
    bool wrap = foreign(path);
    // A script of the game, started by a shell from here
    static const QStringList shells{ u"sh"_s, u"bash"_s, u"env"_s };
    if (!wrap && shells.contains(QFileInfo(path).fileName()))
        for (const QString &a : command.mid(1))
            if (!a.startsWith(u'-')) {
                wrap = a.startsWith(u'/') && foreign(a);
                break;
            }
    return wrap ? QStringList{ runner } + command : command;
}

QStringList fit(const QStringList &command, QProcessEnvironment &env)
{
    const QStringList out = fit(command, named("PELIHALLI_RUN"));
    // It mounts itself otherwise, for which its helper would need rights that it doesn't have in there
    if (out.size() > command.size() && command.first().endsWith(".appimage"_L1, Qt::CaseInsensitive))
        env.insert(u"APPIMAGE_EXTRACT_AND_RUN"_s, u"1"_s);
    return out;
}

QString without(const QString &paths, const QString &store)
{
    QStringList all = paths.split(u':', Qt::SkipEmptyParts);
    all.removeIf([&store](const QString &p) { return p.startsWith(store); });
    return all.join(u':');
}

void tidy()
{
    if (named("PELIHALLI_PROGRAM").isEmpty())
        return;
    for (const char *name : { "QT_PLUGIN_PATH", "NIXPKGS_QT6_QML_IMPORT_PATH", "QML_IMPORT_PATH", "QML2_IMPORT_PATH" }) {
        if (!qEnvironmentVariableIsSet(name))
            continue;
        const QString left = without(qEnvironmentVariable(name), u"/nix/store/"_s);
        if (left.isEmpty())
            qunsetenv(name);
        else
            qputenv(name, left.toLocal8Bit());
    }
}

}
