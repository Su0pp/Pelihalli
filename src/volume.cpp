#include "volume.h"
#include "processes.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

Volume::Volume(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(1500);
    connect(&m_timer, &QTimer::timeout, this, &Volume::look);
    m_settle.setSingleShot(true);
    m_settle.setInterval(900);
    // It takes a moment until a new sound says whose it is, and longer until the game's processes are known
    m_soon.setSingleShot(true);
    m_soon.setInterval(150);
    m_later.setSingleShot(true);
    m_later.setInterval(2500);
    connect(&m_soon, &QTimer::timeout, this, &Volume::hold);
    connect(&m_later, &QTimer::timeout, this, &Volume::hold);
}

void Volume::keep(int percent)
{
    if (percent == m_keep || !works())
        return;
    const bool began = m_keep < 0;
    m_keep = percent;
    if (percent < 0) {
        m_soon.stop();
        m_later.stop();
        m_held.clear();
        if (m_events) {
            m_events->disconnect(this);
            m_events->kill();
            m_events->deleteLater();
            m_events = nullptr;
        }
    } else if (began) {
        m_events = new QProcess(this);
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(u"LC_ALL"_s, u"C.UTF-8"_s);
        m_events->setProcessEnvironment(env);
        m_events->setStandardErrorFile(QProcess::nullDevice());
        connect(m_events, &QProcess::readyRead, this, [this] {
            while (m_events->canReadLine())
                if (const QByteArray line = m_events->readLine(); line.contains("sink-input") && line.contains("'new'"))
                    again();
        });
        m_events->start(u"pactl"_s, { u"subscribe"_s }, QIODevice::ReadOnly);
        again();
    }
}

void Volume::again()
{
    if (m_keep < 0)
        return;
    m_soon.start();
    m_later.start();
}

void Volume::hold()
{
    if (m_keep < 0)
        return;
    ask([this](const QList<Stream> &streams) {
        if (m_keep < 0)
            return;
        const QList<qint64> mine = processes ? processes() : QList<qint64>();
        for (const Stream &s : streams) {
            if (m_held.contains(s.index) || !ofGame(s, mine))
                continue;
            m_held << s.index;
            if (s.level != m_keep)
                run(this, { u"set-sink-input-volume"_s, QString::number(s.index), QString::number(m_keep) + u'%' }, [](const QByteArray &) {});
        }
    });
}

bool Volume::works() { return !QStandardPaths::findExecutable(u"pactl"_s).isEmpty(); }

void Volume::run(QObject *owner, const QStringList &arguments, const std::function<void(const QByteArray &)> &done)
{
    auto *p = new QProcess(owner);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(u"LC_ALL"_s, u"C.UTF-8"_s); // it translates what it says, numbers too
    p->setProcessEnvironment(env);
    p->setStandardErrorFile(QProcess::nullDevice());
    const auto finish = [p, done] {
        if (p->property("done").toBool())
            return;
        p->setProperty("done", true);
        const QByteArray out = p->error() == QProcess::FailedToStart ? QByteArray() : p->readAllStandardOutput();
        p->deleteLater();
        done(out);
    };
    connect(p, &QProcess::finished, owner, finish);
    connect(p, &QProcess::errorOccurred, owner, finish);
    p->start(u"pactl"_s, arguments, QIODevice::ReadOnly);
}

void Volume::setWatching(bool on)
{
    if (on == m_timer.isActive() || (on && !works()))
        return;
    if (on) {
        m_timer.start();
        look();
    } else {
        m_timer.stop();
    }
    emit changed();
}

int Volume::percentIn(const QByteArray &text)
{
    static const QRegularExpression percent(u"(\\d+)%"_s);
    const auto m = percent.match(QString::fromUtf8(text));
    return m.hasMatch() ? m.captured(1).toInt() : -1;
}

QList<Volume::Stream> Volume::parse(const QByteArray &json, const QByteArray &clients)
{
    QHash<int, QJsonObject> who;
    const QJsonArray known = QJsonDocument::fromJson(clients).array();
    for (const QJsonValue &v : known)
        who.insert(v.toObject().value("index"_L1).toInt(-1), v.toObject().value("properties"_L1).toObject());
    QList<Stream> out;
    const QJsonArray all = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &v : all) {
        const QJsonObject o = v.toObject();
        Stream s;
        s.index = o.value("index"_L1).toInt(-1);
        if (s.index < 0)
            continue;
        const QJsonObject channels = o.value("volume"_L1).toObject();
        for (const QJsonValue &c : channels) // the loudest one
            s.level = std::max(s.level, percentIn(c.toObject().value("value_percent"_L1).toString().toUtf8()));
        bool ok = false;
        const int client = o.value("client"_L1).toVariant().toString().toInt(&ok);
        for (const QJsonObject &p : { o.value("properties"_L1).toObject(), ok ? who.value(client) : QJsonObject() }) {
            // The second is who PipeWire says it is, from the outside
            for (const char *key : { "application.process.id", "pipewire.sec.pid" })
                if (const qint64 pid = p.value(QLatin1String(key)).toVariant().toLongLong(); pid > 0 && !s.pids.contains(pid))
                    s.pids << pid;
            if (s.app.isEmpty())
                s.app = p.value("application.name"_L1).toString();
            if (s.binary.isEmpty())
                s.binary = p.value("application.process.binary"_L1).toString();
            for (const char *key : { "application.name", "application.process.binary", "pipewire.access.portal.app_id", "node.name" })
                if (const QString n = p.value(QLatin1String(key)).toString().toLower(); !n.isEmpty() && !s.names.contains(n))
                    s.names << n;
        }
        out << s;
    }
    return out;
}

bool Volume::ofGame(const Stream &s, const QList<qint64> &game, const QString &proc)
{
    if (std::any_of(s.pids.cbegin(), s.pids.cend(), [&](qint64 p) { return game.contains(p); }))
        return true;
    // Flatpaks and some browsers' engines number their processes from 1, so many share a number: the name has to fit too
    return !s.binary.isEmpty() && std::any_of(game.cbegin(), game.cend(), [&](qint64 p) {
        const auto [inside, names] = Processes::boxed(p, proc);
        return inside > 0 && s.pids.contains(inside)
               && std::any_of(names.cbegin(), names.cend(), [&](const QString &n) { return !n.isEmpty() && (n == s.binary || (n.size() == 15 && s.binary.startsWith(n))); }); // the kernel cuts them there
    });
}

bool Volume::belongs(const Stream &s, qint64 pid, const QString &name)
{
    // A browser plays in a process of its own, and its add-on for the desktop is another one
    if (pid > 1 && std::any_of(s.pids.cbegin(), s.pids.cend(), [pid](qint64 p) { return p > 1 && (pid == p || Processes::ancestors(p).contains(pid) || Processes::ancestors(pid).contains(p)); }))
        return true;
    const QString n = name.toLower();
    return n.size() > 2 && std::any_of(s.names.cbegin(), s.names.cend(), [&](const QString &x) { return x.contains(n) || (x.size() > 2 && n.contains(x)); });
}

void Volume::look()
{
    if (m_setting || m_settle.isActive())
        return;
    run(this, { u"get-sink-volume"_s, u"@DEFAULT_SINK@"_s }, [this](const QByteArray &text) {
        if (!m_setting && !m_settle.isActive() && std::exchange(m_levels[0], percentIn(text)) != m_levels[0])
            emit changed();
    });
    ask([this](const QList<Stream> &streams) {
        if (!m_setting && !m_settle.isActive())
            sort(streams);
    });
}

void Volume::ask(const std::function<void(const QList<Stream> &)> &done)
{
    run(this, { u"--format=json"_s, u"list"_s, u"sink-inputs"_s }, [this, done](const QByteArray &streams) {
        run(this, { u"--format=json"_s, u"list"_s, u"clients"_s }, [streams, done](const QByteArray &clients) { done(parse(streams, clients)); });
    });
}

int Volume::which(const Stream &s, const QList<qint64> &mine, const QPair<qint64, QString> &music) const
{
    return ofGame(s, mine) ? 1 : belongs(s, music.first, music.second) ? 2 : 0;
}

void Volume::names(const std::function<void(const QStringList &, const QStringList &)> &done)
{
    if (!works()) {
        done({}, {});
        return;
    }
    ask([this, done](const QList<Stream> &streams) {
        const auto music = player ? player() : QPair<qint64, QString>();
        const QList<qint64> mine = processes ? processes() : QList<qint64>();
        QStringList found[3];
        for (const Stream &s : streams)
            found[which(s, mine, music)] << s.app;
        done(found[1], found[2]);
    });
}

void Volume::sort(const QList<Stream> &streams)
{
    const auto music = player ? player() : QPair<qint64, QString>();
    const QList<qint64> mine = processes ? processes() : QList<qint64>();
    int levels[3] = { m_levels[0], -1, -1 };
    m_streams[1].clear();
    m_streams[2].clear();
    for (const Stream &s : streams) {
        const int whose = which(s, mine, music);
        if (!whose)
            continue;
        m_streams[whose] << s.index;
        levels[whose] = std::max(levels[whose], s.level);
    }
    if (levels[1] != m_levels[1] || levels[2] != m_levels[2]) {
        m_levels[1] = levels[1];
        m_levels[2] = levels[2];
        emit changed();
    }
}

void Volume::set(const QString &what, int percent)
{
    const int which = what == "all"_L1 ? 0 : what == "game"_L1 ? 1 : 2;
    if (m_levels[which] < 0)
        return;
    m_levels[which] = qBound(0, percent, 100);
    m_wanted[which] = m_levels[which];
    m_settle.start();
    emit changed();
    apply();
    if (which == 1)
        emit gameSet(m_levels[1]);
}

// One after the other. While a slider is dragged only the last place counts.
void Volume::apply()
{
    if (m_setting || m_wanted.isEmpty())
        return;
    const int which = m_wanted.cbegin().key(), level = m_wanted.take(which);
    const QString to = QString::number(level) + u'%';
    QList<QStringList> all;
    if (which == 0)
        all << QStringList{ u"set-sink-volume"_s, u"@DEFAULT_SINK@"_s, to };
    for (const int s : std::as_const(m_streams[which]))
        all << QStringList{ u"set-sink-input-volume"_s, QString::number(s), to };
    if (all.isEmpty())
        return;
    m_setting = true;
    const auto left = std::make_shared<int>(int(all.size()));
    for (const QStringList &a : std::as_const(all))
        run(this, a, [this, left](const QByteArray &) {
            if (--*left)
                return;
            m_setting = false;
            apply();
        });
}
