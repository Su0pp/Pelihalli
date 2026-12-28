#include "recorder.h"
#include "captures.h"
#include "processes.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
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
    m_replaySoon.setInterval(3000);
    connect(&m_replaySoon, &QTimer::timeout, this, &Recorder::tryReplay);
    m_replayLook.setInterval(400);
    connect(&m_replayLook, &QTimer::timeout, this, &Recorder::lookForReplay);
}

Recorder::~Recorder()
{
    if (m_replay) {
        m_replay->disconnect(this);
        signal(m_replay, SIGINT);
        m_replay->waitForFinished(3000);
    }
    if (!m_process)
        return;
    // The end of the file is written when it's asked to stop, and without it the rest can't be played
    m_process->disconnect(this);
    signal(m_process, SIGINT);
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

QString Recorder::folder() { return Captures::userFolder(QStandardPaths::MoviesLocation) + "/Pelihalli"_L1; }

QStringList Recorder::sounds()
{
    const QSettings s;
    if (s.contains(u"recordSounds"_s))
        return s.value(u"recordSounds"_s).toStringList();
    const QString was = s.value(u"recordSound"_s, u"all"_s).toString();
    QStringList all = was == "game"_L1 ? QStringList{ u"game"_s } : was == "others"_L1 ? QStringList{ u"game"_s, u"others"_s } : was == "none"_L1 ? QStringList() : QStringList{ u"game"_s, u"music"_s, u"others"_s };
    if (s.value(u"recordMicrophone"_s, false).toBool())
        all << u"microphone"_s;
    return all;
}

QStringList Recorder::audio(const Options &o, const QStringList &games, const QStringList &music)
{
    // A name with | in it would be read as two
    const auto named = [](const QStringList &all, const QString &how) {
        QStringList out;
        for (const QString &n : all)
            if (!n.isEmpty() && !n.contains(u'|') && !out.contains(how + n))
                out << how + n;
        return out;
    };
    const bool game = o.sounds.contains("game"_L1), tunes = o.sounds.contains("music"_L1), others = o.sounds.contains("others"_L1), microphone = o.sounds.contains("microphone"_L1);
    // One track has either the programs that are in it or those that aren't, not both
    QStringList mix;
    if (others)
        mix = named((game ? QStringList() : games) + (tunes ? QStringList() : music), u"app-inverse:"_s);
    else
        mix = named((game ? games : QStringList()) + (tunes ? music : QStringList()), u"app:"_s);
    if (mix.isEmpty() && (game || tunes || others)) // all of it, or none of them is known
        mix << u"default_output"_s;
    if (microphone)
        mix << u"default_input"_s;
    QStringList tracks;
    if (!mix.isEmpty())
        tracks << mix.join(u'|');
    if (!o.tracks || o.sounds.size() < 2)
        return tracks;
    const auto add = [&](const QStringList &programs) {
        if (!programs.isEmpty())
            tracks << programs.join(u'|');
    };
    if (game)
        add(named(games, u"app:"_s));
    if (tunes)
        add(named(music, u"app:"_s));
    if (others)
        add(named(games + music, u"app-inverse:"_s));
    if (microphone)
        tracks << u"default_input"_s;
    return tracks;
}

QStringList Recorder::arguments(const Options &o, const QStringList &games, const QStringList &music, const QString &file)
{
    QStringList a{ u"-w"_s, o.monitor.isEmpty() ? u"screen"_s : o.monitor, u"-f"_s, QString::number(o.fps), u"-q"_s, o.quality, u"-fallback-cpu-encoding"_s, u"yes"_s };
    for (const QString &track : audio(o, games, music))
        a << u"-a"_s << track;
    if (o.replay > 0)
        a << u"-c"_s << u"mp4"_s << u"-r"_s << QString::number(o.replay);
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

Recorder::Options Recorder::options()
{
    Options o;
    const QSettings s;
    o.fps = s.value(u"recordFps"_s, o.fps).toInt();
    o.quality = s.value(u"recordQuality"_s, o.quality).toString();
    o.sounds = sounds();
    o.tracks = s.value(u"recordTracks"_s, false).toBool();
    return o;
}

// Whether it doesn't matter which program makes which sound
static bool audioIsPlain(const Recorder::Options &o)
{
    int programs = 0;
    for (const char *k : { "game", "music", "others" })
        programs += o.sounds.contains(QLatin1String(k));
    return programs == 0 || (programs == 3 && !o.tracks);
}

QString Recorder::nameNow() const { return Captures::fileName(game ? game() : QString()) + u' ' + QDateTime::currentDateTime().toString(u"yyyy-MM-dd HH-mm-ss"_s) + ".mp4"_L1; }

QProcess *Recorder::run(const QStringList &arguments)
{
    auto *p = new QProcess(this);
    p->setStandardInputFile(QProcess::nullDevice());
    p->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGINT); }); // it doesn't go on without us
    QStringList all = command() + arguments;
    const QString program = all.isEmpty() ? QString() : all.takeFirst();
    p->setProgram(program);
    p->setArguments(all);
    return p;
}

void Recorder::start()
{
    if (m_process || m_starting)
        return;
    if (!works()) {
        emit failed(tr("Recording needs GPU Screen Recorder, which isn't installed."));
        return;
    }
    Options o = options();
    if (monitor)
        o.monitor = monitor();
    m_starting = true;
    if (programs && !audioIsPlain(o))
        programs([this, o](const QStringList &games, const QStringList &music) { begin(o, games, music); });
    else
        begin(o, {}, {});
}

void Recorder::begin(const Options &o, const QStringList &games, const QStringList &music)
{
    if (!std::exchange(m_starting, false))
        return; // stopped before it began
    QDir().mkpath(folder());
    m_file = folder() + u'/' + nameNow();
    m_said.clear();
    m_seconds = 0;
    m_stopping = false;
    m_process = run(arguments(o, games, music, m_file));
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyRead, this, [this] { m_said = (m_said + m_process->readAll()).right(20000); });
    connect(m_process, &QProcess::finished, this, &Recorder::ended);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            ended();
    });
    m_process->start();
    m_since.start();
    m_tick.start();
    emit changed();
}

void Recorder::signal(const QProcess *process, int which)
{
    // Flatpak doesn't pass signals on, so the recorder in it is looked for
    bool found = false;
    const qint64 own = process->processId();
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
    signal(m_process, SIGINT);
    QTimer::singleShot(20000, m_process, [this] { signal(m_process, SIGKILL); });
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

// ---- The last while

void Recorder::setReplayWanted(bool on)
{
    if (on == m_replayWanted)
        return;
    m_replayWanted = on;
    m_replayTries = 0;
    if (on && works()) {
        m_replaySoon.start();
    } else {
        m_replaySoon.stop();
        endReplay();
    }
    emit changed();
}

void Recorder::follow()
{
    if (!replaying())
        return;
    Options now = options();
    now.monitor = m_replayOptions.monitor;
    now.replay = qBound(5, QSettings().value(u"replayLength"_s, 30).toInt(), 1800);
    if (now == m_replayOptions)
        return;
    endReplay(); // and again with what's set now
    m_replayTries = 0;
    m_replaySoon.start();
}

// Once the game has the focus, as that tells which screen it's on, and makes a sound if it's to be told
// from others. Some never do, so after a minute it begins anyway.
void Recorder::tryReplay()
{
    if (m_replay || m_replayAsking || (onGame && !onGame()))
        return;
    Options o = options();
    o.replay = qBound(5, QSettings().value(u"replayLength"_s, 30).toInt(), 1800);
    if (monitor)
        o.monitor = monitor();
    const auto go = [this, o](const QStringList &games, const QStringList &music) {
        m_replayAsking = false;
        if (!m_replayWanted || m_replay)
            return;
        if (games.isEmpty() && !audioIsPlain(o) && ++m_replayTries < 20)
            return;
        m_replaySoon.stop();
        const QString to = folder() + "/.replay"_L1; // out of sight until it's whole
        QDir().mkpath(to);
        m_replayOptions = o;
        m_replaySaid.clear();
        m_replayEnding = false;
        m_replay = run(arguments(o, games, music, to));
        connect(m_replay, &QProcess::readyReadStandardError, this, [this] { m_replaySaid = (m_replaySaid + m_replay->readAllStandardError()).right(20000); });
        connect(m_replay, &QProcess::finished, this, &Recorder::replayEnded);
        connect(m_replay, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart)
                replayEnded();
        });
        m_replay->start();
        emit changed();
    };
    if (programs && !audioIsPlain(o)) {
        m_replayAsking = true;
        programs(go);
    } else {
        go({}, {});
    }
}

void Recorder::endReplay()
{
    if (!m_replay || m_replayEnding)
        return;
    m_replayEnding = true;
    signal(m_replay, SIGINT);
    QTimer::singleShot(8000, m_replay, [this, p = m_replay] { signal(p, SIGKILL); });
    emit changed();
}

void Recorder::replayEnded()
{
    if (!m_replay)
        return;
    if (m_replaySaving)
        lookForReplay(); // it may just have made it
    const bool meant = m_replayEnding;
    m_replaySaid += m_replay->readAllStandardError();
    m_replay->deleteLater();
    m_replay = nullptr;
    m_replayEnding = false;
    if (!meant) { // not tried again before the next game
        const QString why = reason(m_replaySaid);
        emit failed(why.isEmpty() ? tr("The instant replay stopped.") : tr("The instant replay stopped: %1").arg(why));
    }
    emit changed();
}

static QFileInfo onlyReplay()
{
    return QDir(Recorder::folder() + "/.replay"_L1).entryInfoList({ u"*.mp4"_s }, QDir::Files, QDir::Time).value(0);
}

void Recorder::saveReplay()
{
    if (!replaying() || m_replaySaving)
        return;
    // One that couldn't be moved the last time mustn't be taken for this one
    if (const QFileInfo old = onlyReplay(); !old.filePath().isEmpty())
        QFile::rename(old.filePath(), folder() + u'/' + old.fileName());
    m_replaySaving = true;
    m_replaySize = -1;
    m_replayAsked.start();
    signal(m_replay, SIGUSR1);
    m_replayLook.start();
    emit changed();
}

// It's whole once it's there and has stopped growing
void Recorder::lookForReplay()
{
    const QFileInfo f = onlyReplay();
    const qint64 size = f.filePath().isEmpty() ? 0 : f.size();
    const bool over = !m_replay || m_replay->state() == QProcess::NotRunning;
    if (size > 0 && (over || std::exchange(m_replaySize, size) == size)) {
        m_replayLook.stop();
        m_replaySaving = false;
        const QString to = folder() + u'/' + nameNow();
        const bool moved = QFile::rename(f.filePath(), to);
        emit changed();
        emit replaySaved(moved ? to : f.filePath(), m_replayOptions.replay);
    } else if (over || m_replayAsked.elapsed() > 60000) {
        m_replayLook.stop();
        m_replaySaving = false;
        const QString why = m_replay ? reason(m_replaySaid + m_replay->readAllStandardError()) : QString();
        emit failed(why.isEmpty() ? tr("The replay couldn't be saved.") : tr("The replay couldn't be saved: %1").arg(why));
        emit changed();
    }
}

int Recorder::bringHome(const QString &from, const QString &to)
{
    if (QDir::cleanPath(from) == QDir::cleanPath(to) || !QDir(from).exists())
        return 0;
    // Only what Pelihalli named itself: the folder may be something else, such as its own source
    static const QRegularExpression ours(u"^.+ \\d{4}-\\d\\d-\\d\\d \\d\\d-\\d\\d-\\d\\d\\.mp4$"_s);
    int moved = 0;
    for (const QString &name : QDir(from).entryList({ u"*.mp4"_s }, QDir::Files))
        if (ours.match(name).hasMatch() && QDir().mkpath(to) && !QFileInfo::exists(to + u'/' + name) && QFile::rename(from + u'/' + name, to + u'/' + name))
            ++moved;
    if (moved)
        QDir().rmdir(from); // when nothing else is in it
    return moved;
}
