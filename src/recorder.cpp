#include "recorder.h"
#include "captures.h"
#include "processes.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

#include <csignal>
#include <sys/prctl.h>

using namespace Qt::StringLiterals;

static const QString flatpakId = u"com.dec05eba.gpu_screen_recorder"_s;

Recorder::Recorder(QObject *parent) : QObject(parent)
{
    m_tick.setInterval(500);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        if (!m_stopping && std::exchange(m_seconds, int(m_since.elapsed() / 1000)) != m_seconds)
            emit changed();
    });
}

Recorder::~Recorder()
{
    if (!m_process)
        return;
    // The end of the file is written when it's asked to stop, and without it the rest can't be played
    m_process->disconnect(this);
    signal(SIGINT);
    m_process->waitForFinished(8000);
}

QStringList Recorder::command()
{
    if (const QString own = QStandardPaths::findExecutable(u"gpu-screen-recorder"_s); !own.isEmpty())
        return { own };
    const QString flatpak = QStandardPaths::findExecutable(u"flatpak"_s);
    if (flatpak.isEmpty())
        return {};
    const QString system = qEnvironmentVariable("FLATPAK_SYSTEM_DIR", u"/var/lib/flatpak"_s);
    const QString user = qEnvironmentVariable("FLATPAK_USER_DIR", QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/flatpak"_L1);
    for (const QString &at : { user, system })
        if (QFileInfo::exists(at + "/app/"_L1 + flatpakId))
            return { flatpak, u"run"_s, u"--command=gpu-screen-recorder"_s, flatpakId };
    return {};
}

QString Recorder::folder() { return QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/Pelihalli"_L1; }

QStringList Recorder::arguments(const Options &o, const QStringList &games, const QStringList &music, const QString &file)
{
    QStringList a{ u"-w"_s, o.monitor.isEmpty() ? u"screen"_s : o.monitor, u"-f"_s, QString::number(o.fps), u"-q"_s, o.quality, u"-fallback-cpu-encoding"_s, u"yes"_s };
    // A name with | in it would be read as two
    const auto named = [](const QStringList &all, const QString &how) {
        QStringList out;
        for (const QString &n : all)
            if (!n.isEmpty() && !n.contains(u'|') && !out.contains(how + n))
                out << how + n;
        return out;
    };
    QStringList sounds;
    if (o.sound == "game"_L1)
        sounds = named(games, u"app:"_s);
    else if (o.sound == "others"_L1) // only one can be left out, as the next would bring it back
        sounds = named(music, u"app-inverse:"_s).mid(0, 1);
    if (sounds.isEmpty() && o.sound != "none"_L1)
        sounds << u"default_output"_s;
    if (o.microphone)
        sounds << u"default_input"_s;
    if (!sounds.isEmpty())
        a << u"-a"_s << sounds.join(u'|'); // together in one track
    return a << u"-o"_s << file;
}

QString Recorder::reason(const QByteArray &said)
{
    QString last, error;
    for (const QByteArray &raw : said.split('\n')) {
        QString line = QString::fromUtf8(raw).trimmed();
        if (line.isEmpty())
            continue;
        const bool bad = line.contains("error"_L1, Qt::CaseInsensitive);
        if (line.startsWith("gsr "_L1))
            line = line.section(u':', 1).trimmed();
        last = line;
        if (bad && error.isEmpty()) // what comes after follows from the first
            error = line;
    }
    return (error.isEmpty() ? last : error).left(200);
}

void Recorder::start()
{
    if (m_process || m_starting)
        return;
    if (!works()) {
        emit failed(tr("Recording needs GPU Screen Recorder, which isn't installed."));
        return;
    }
    Options o;
    const QSettings s;
    o.fps = s.value(u"recordFps"_s, o.fps).toInt();
    o.quality = s.value(u"recordQuality"_s, o.quality).toString();
    o.sound = s.value(u"recordSound"_s, o.sound).toString();
    o.microphone = s.value(u"recordMicrophone"_s, false).toBool();
    if (monitor)
        o.monitor = monitor();
    m_starting = true;
    if (programs && (o.sound == "game"_L1 || o.sound == "others"_L1))
        programs([this, o](const QStringList &games, const QStringList &music) { begin(o, games, music); });
    else
        begin(o, {}, {});
}

void Recorder::begin(const Options &o, const QStringList &games, const QStringList &music)
{
    if (!std::exchange(m_starting, false))
        return; // stopped before it began
    QDir().mkpath(folder());
    m_file = folder() + u'/' + Captures::fileName(game ? game() : QString()) + u' ' + QDateTime::currentDateTime().toString(u"yyyy-MM-dd HH-mm-ss"_s) + ".mp4"_L1;
    m_said.clear();
    m_seconds = 0;
    m_stopping = false;
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    m_process->setStandardInputFile(QProcess::nullDevice());
    m_process->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGINT); }); // it doesn't go on without us
    connect(m_process, &QProcess::readyRead, this, [this] { m_said = (m_said + m_process->readAll()).right(20000); });
    connect(m_process, &QProcess::finished, this, &Recorder::ended);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            ended();
    });
    QStringList all = command() + arguments(o, games, music, m_file);
    const QString program = all.takeFirst();
    m_process->start(program, all);
    m_since.start();
    m_tick.start();
    emit changed();
}

void Recorder::signal(int which)
{
    // Flatpak doesn't pass signals on, so the recorder in it is looked for
    bool found = false;
    const qint64 own = m_process->processId();
    for (const qint64 pid : QList<qint64>{ own } + Processes::descendants({ own })) {
        QFile name(u"/proc/%1/comm"_s.arg(pid));
        if (pid > 1 && name.open(QIODevice::ReadOnly) && name.readAll().startsWith("gpu-screen-reco")) {
            ::kill(pid_t(pid), which);
            found = true;
        }
    }
    if (!found && own > 1)
        ::kill(pid_t(own), which);
}

void Recorder::stop()
{
    m_starting = false;
    if (!m_process || m_stopping)
        return;
    m_stopping = true;
    signal(SIGINT);
    QTimer::singleShot(20000, m_process, [this] { signal(SIGKILL); });
    emit changed();
}

void Recorder::ended()
{
    if (!m_process)
        return;
    m_said += m_process->readAll();
    const bool well = m_process->error() != QProcess::FailedToStart && m_process->exitStatus() == QProcess::NormalExit && (m_stopping || m_process->exitCode() == 0);
    m_process->deleteLater();
    m_process = nullptr;
    m_tick.stop();
    m_stopping = false;
    const bool there = QFileInfo(m_file).size() > 0;
    if (well && there) {
        emit saved(m_file, m_seconds);
    } else {
        const QString why = reason(m_said);
        if (QFileInfo::exists(m_file) && !there)
            QFile::remove(m_file);
        emit failed(why.isEmpty() ? tr("The recording didn't work.") : tr("The recording didn't work: %1").arg(why));
    }
    emit changed();
}
