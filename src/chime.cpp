#include "chime.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

static QString player()
{
    for (const char *name : { "pw-play", "paplay" })
        if (const QString found = QStandardPaths::findExecutable(QLatin1String(name)); !found.isEmpty())
            return found;
    return {};
}

bool Chime::canPlay() { return !player().isEmpty(); }

// The players want a file, and the sounds are in the program
static QString builtIn(const QString &name)
{
    QFile inside(":/data/sounds/"_L1 + name);
    const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/pelihalli/sounds/"_L1 + name;
    if (!inside.exists())
        return {};
    if (QFileInfo(path).size() != inside.size()) {
        QDir().mkpath(QFileInfo(path).path());
        QFile::remove(path);
        if (!inside.copy(path))
            return {};
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
    }
    return path;
}

void Chime::play(bool rare)
{
    const QSettings s;
    const QString program = player();
    if (program.isEmpty() || !s.value(u"achievementSound"_s, true).toBool())
        return;
    QString file = s.value(u"achievementSoundFile"_s).toString();
    if (!QFileInfo(file).isFile())
        file = builtIn(rare ? u"rare.flac"_s : u"unlocked.flac"_s);
    if (file.isEmpty())
        return;
    const double volume = qBound(0, s.value(u"achievementVolume"_s, 60).toInt(), 100) / 100.0;
    QProcess p;
    p.setProgram(program);
    p.setArguments({ u"--volume=%1"_s.arg(program.endsWith("paplay"_L1) ? QString::number(int(volume * 65536)) : QString::number(volume, 'f', 2)), file });
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.startDetached();
}
