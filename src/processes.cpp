#include "processes.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>

using namespace Qt::StringLiterals;

// Where a Windows program is here. Without a drive it's in the folder it runs in.
static QString local(const QString &program, const QString &prefix, const QString &process)
{
    if (program.size() < 3 || program[1] != u':')
        return QFileInfo(process + "/cwd"_L1).canonicalFilePath() + u'/' + program;
    const QChar drive = program[0].toLower();
    if (drive == u'z')
        return QDir::cleanPath(program.mid(2));
    const QString root = prefix.isEmpty() ? QString() : QFileInfo(prefix + (drive == u'c' ? u"/drive_c"_s : "/dosdevices/"_L1 + drive + u':')).canonicalFilePath();
    return root.isEmpty() ? QString() : QDir::cleanPath(root + program.mid(2));
}

QList<qint64> Processes::Running::in(const QString &folder) const
{
    QList<qint64> out;
    const QString real = QFileInfo(folder).canonicalFilePath();
    if (real.isEmpty())
        return out;
    const QString start = real.toLower() + u'/';
    for (const Program &p : programs)
        if (p.path.startsWith(start) && !p.path.contains("/__installer/"_L1))
            out << p.pid;
    return out;
}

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
        QString program;
        if (cmd.open(QIODevice::ReadOnly)) {
            const QList<QByteArray> args = cmd.read(16384).split('\0');
            const qsizetype at = args.indexOf("SteamLaunch");
            if (at > 0 && at + 1 < args.size() && args[at + 1].startsWith("AppId=")) {
                const QString id = QString::fromLatin1(args[at + 1].mid(6));
                const bool helper = std::any_of(args.begin() + at, args.end(), [](const QByteArray &a) { return a.toLower().endsWith("iscriptevaluator.exe"); })
                                    || args.value(at + 2).toLower().contains("install=");
                if (helper)
                    out.settingUp << id;
                else
                    out.steam[id] << pid;
            }
            // Wine shows a program under its Windows name
            if (args.first().toLower().endsWith(".exe") && !args.first().startsWith('/'))
                program = QString::fromUtf8(args.first()).replace(u'\\', u'/');
        }

        QFile env(base + "/environ"_L1); // only readable for our own processes
        if (!env.open(QIODevice::ReadOnly))
            continue;
        const QByteArray data = '\0' + env.readAll();
        if (!program.isEmpty()) {
            const qsizetype p = data.indexOf(QByteArray("\0WINEPREFIX=", 12));
            const QString prefix = p < 0 ? QString() : QString::fromUtf8(data.mid(p + 12, data.indexOf('\0', p + 12) - p - 12));
            if (const QString path = local(program, prefix, base); !path.isEmpty())
                out.programs << Program{ pid, path.toLower() };
        }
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
