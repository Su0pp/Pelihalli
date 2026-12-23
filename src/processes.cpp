#include "processes.h"

#include <QDir>
#include <QFile>

using namespace Qt::StringLiterals;

Processes::Running Processes::scan(const QString &proc)
{
    static const QByteArray key("PELIHALLI_SESSION=");
    Running out;
    for (const QString &name : QDir(proc).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool isPid = false;
        const qint64 pid = name.toLongLong(&isPid);
        if (!isPid)
            continue;
        const QString base = proc + u'/' + name;

        QFile cmd(base + "/cmdline"_L1);
        if (cmd.open(QIODevice::ReadOnly)) {
            const QList<QByteArray> args = cmd.read(4096).split('\0');
            const qsizetype at = args.indexOf("SteamLaunch");
            if (at > 0 && at + 1 < args.size() && args[at + 1].startsWith("AppId="))
                out.steam[QString::fromLatin1(args[at + 1].mid(6))] << pid;
        }

        QFile env(base + "/environ"_L1); // only readable for our own processes
        if (!env.open(QIODevice::ReadOnly))
            continue;
        const QByteArray data = '\0' + env.readAll();
        const qsizetype at = data.indexOf('\0' + key);
        if (at < 0)
            continue;
        const qsizetype from = at + 1 + key.size();
        const qsizetype to = data.indexOf('\0', from);
        // A zombie has no environment left, so it never gets here.
        out.tokens[QString::fromLatin1(data.mid(from, to < 0 ? -1 : to - from))] << pid;
    }
    return out;
}

QString Processes::shellCommand(const QString &options, const QStringList &command)
{
    QStringList quoted;
    for (QString a : command)
        quoted << u'\'' + a.replace(u'\'', u"'\\''"_s) + u'\'';
    const QString cmd = quoted.join(u' ');
    QString opts = options.trimmed();
    if (opts.isEmpty())
        return cmd;
    if (!opts.contains("%command%"_L1))
        return cmd + u' ' + opts;
    return opts.replace("%command%"_L1, cmd);
}
