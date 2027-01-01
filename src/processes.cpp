#include "processes.h"

#include <QDir>
#include <QMultiHash>
#include <QFile>
#include <QFileInfo>

#include <algorithm>

#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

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

// Those of this user when they're `own`; the others' environment can't be read anyway. Straight from
// the system, as it's looked through every few seconds while a game runs.
static QList<qint64> running(const QString &proc, bool own)
{
    QList<qint64> out;
    DIR *dir = ::opendir(QFile::encodeName(proc).constData());
    if (!dir)
        return out;
    const uid_t me = ::geteuid();
    while (const dirent *e = ::readdir(dir)) {
        if (e->d_name[0] < '1' || e->d_name[0] > '9')
            continue;
        struct stat s;
        if (own && (::fstatat(::dirfd(dir), e->d_name, &s, 0) != 0 || s.st_uid != me))
            continue;
        bool ok = false;
        if (const qint64 pid = QByteArrayView(e->d_name).toLongLong(&ok); ok)
            out << pid;
    }
    ::closedir(dir);
    return out;
}

QList<qint64> Processes::Running::in(const QString &folder) const
{
    QList<qint64> out;
    const QString real = QFileInfo(folder).canonicalFilePath();
    if (real.isEmpty())
        return out;
    const QString start = real.toLower() + u'/';
    for (const Program &p : programs)
        if (p.path.startsWith(start) && !p.path.contains("/__installer/"_L1) && !out.contains(p.pid))
            out << p.pid;
    return out;
}

Processes::Running Processes::scan(const QString &proc)
{
    static const QByteArray key("PELIHALLI_SESSION=");
    Running out;
    for (const qint64 pid : running(proc, true)) {
        const QString base = proc + u'/' + QString::number(pid);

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
            // Minecraft's launchers start it in the instance's folder, and its libraries are unpacked there
            else if (const QByteArray name = args.first().mid(args.first().lastIndexOf('/') + 1); name == "java" || name == "javaw") {
                QSet<QString> where{ QFile::symLinkTarget(base + "/cwd"_L1) };
                for (const QByteArray &a : args)
                    if (a.startsWith("-Djava.library.path="))
                        where << QFileInfo(QString::fromUtf8(a.mid(20)).section(u':', 0, 0)).canonicalFilePath();
                where.remove(QString());
                for (const QString &w : std::as_const(where))
                    out.programs << Program{ pid, w.toLower() + "/java"_L1 };
            }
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

static qint64 parentOf(qint64 pid, const QString &proc)
{
    QFile f(proc + u'/' + QString::number(pid) + "/stat"_L1);
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    // "12 (name) S 1 …", where the name may hold anything, brackets too
    const QByteArray line = f.readAll();
    return line.mid(line.lastIndexOf(')') + 2).split(' ').value(1).toLongLong();
}

QList<qint64> Processes::ancestors(qint64 pid, const QString &proc)
{
    QList<qint64> out;
    while (pid > 1 && out.size() < 64) {
        pid = parentOf(pid, proc);
        if (pid > 1)
            out << pid;
    }
    return out;
}

QList<qint64> Processes::descendants(const QList<qint64> &pids, const QString &proc)
{
    QMultiHash<qint64, qint64> children;
    for (const qint64 p : running(proc, false))
        children.insert(parentOf(p, proc), p);
    QList<qint64> out, next = pids;
    next.removeIf([](qint64 p) { return p <= 1; });
    while (!next.isEmpty())
        for (const qint64 c : children.values(next.takeFirst()))
            if (!out.contains(c)) {
                out << c;
                next << c;
            }
    return out;
}

QPair<qint64, QStringList> Processes::boxed(qint64 pid, const QString &proc)
{
    const QString at = proc + u'/' + QString::number(pid);
    QFile status(at + "/status"_L1);
    if (!status.open(QIODevice::ReadOnly))
        return {};
    QStringList names;
    for (const QByteArray &line : status.readAll().split('\n')) {
        if (line.startsWith("Name:"))
            names << QString::fromUtf8(line.mid(5).trimmed());
        if (!line.startsWith("NSpid:"))
            continue;
        const QList<QByteArray> numbers = line.mid(6).simplified().split(' '); // from the outside in
        if (numbers.size() < 2)
            return {};
        names << QFileInfo(QFile::symLinkTarget(at + "/exe"_L1)).fileName();
        return { numbers.last().toLongLong(), names };
    }
    return {};
}

qint64 Processes::began(qint64 pid, const QString &proc)
{
    QFile f(proc + u'/' + QString::number(pid) + "/stat"_L1);
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    // "12 (name) S 1 …", where the name may hold anything, brackets too. The 22nd is when it began.
    const QByteArray line = f.readAll();
    return line.mid(line.lastIndexOf(')') + 2).split(' ').value(19).toLongLong() * 1000 / ::sysconf(_SC_CLK_TCK);
}

qint64 Processes::sinceBoot()
{
    timespec t{};
    ::clock_gettime(CLOCK_BOOTTIME, &t);
    return qint64(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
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
