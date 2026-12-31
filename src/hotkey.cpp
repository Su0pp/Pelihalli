#include "hotkey.h"
#include "host.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

static QByteArray ask(const QString &program, const QStringList &arguments)
{
    QProcess p;
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(program, arguments, QIODevice::ReadOnly);
    return p.waitForFinished(2000) ? p.readAllStandardOutput() : QByteArray();
}

static QByteArray hyprctl(const QStringList &arguments) { return ask(u"hyprctl"_s, arguments); }
static QByteArray niriMsg(const QString &what) { return ask(u"niri"_s, { u"msg"_s, u"--json"_s, what }); }

static QStringList parts(const QString &keys)
{
    QStringList out = keys.split(u'+', Qt::SkipEmptyParts);
    for (QString &p : out)
        p = p.trimmed();
    return out;
}

bool Hotkey::works() { return !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE") && !QStandardPaths::findExecutable(u"hyprctl"_s).isEmpty(); }
bool Hotkey::niri() { return !qEnvironmentVariableIsEmpty("NIRI_SOCKET") && !QStandardPaths::findExecutable(u"niri"_s).isEmpty(); }
QString Hotkey::file() { return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/pelihalli/hotkey"_L1; }
// Hyprland may look for programs elsewhere than Pelihalli does, so it gets the whole path where that lasts
QString Hotkey::command() { return u'\'' + QString(Host::named("PELIHALLI_PROGRAM").isEmpty() ? QCoreApplication::applicationFilePath() : Host::program()).replace(u'\'', "'\\''"_L1) + "' --overlay"_L1; }

Hotkey::Hotkey(QObject *parent) : QObject(parent)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(120); // several come at once when windows change
    m_watch.setInterval(500); // niri is asked instead
    connect(&m_watch, &QTimer::timeout, this, &Hotkey::look);
    connect(&m_soon, &QTimer::timeout, this, &Hotkey::look);
    connect(&m_socket, &QLocalSocket::readyRead, this, [this] {
        while (m_socket.canReadLine()) {
            const QByteArray event = m_socket.readLine();
            // While the overlay has the keyboard, Hyprland keeps the window that had it as the active one
            if (event.startsWith("activewindow") || (m_held && (event.startsWith("workspace>>") || event.startsWith("activespecial>>") || event.startsWith("movewindow>>")))) {
                m_soon.start(m_held ? 20 : 120);
            } else if (event.startsWith("configreloaded")) { // which forgets what was set in between
                m_bound = m_checked = false;
                update();
            }
        }
    });
    if (works())
        clean();
}

Hotkey::~Hotkey()
{
    if (m_bound)
        bind(m_keys, false);
}

void Hotkey::setKeys(const QString &keys)
{
    if (keys == m_keys)
        return;
    if (std::exchange(m_bound, false))
        bind(m_keys, false);
    m_keys = keys;
    m_checked = m_taken = false;
    update();
    emit changed();
}

void Hotkey::setHeld(bool on)
{
    if (on == m_held)
        return;
    m_held = on;
    if (!on)
        m_soon.start(120);
    if (on && !works() && niri())
        m_watch.start();
    else
        m_watch.stop();
    emit changed();
}

void Hotkey::setActive(bool on)
{
    if (on == m_active)
        return;
    m_active = on;
    m_socket.abort();
    m_game = false;
    if (on && works()) {
        m_socket.connectToServer(qEnvironmentVariable("XDG_RUNTIME_DIR") + "/hypr/"_L1 + qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE") + "/.socket2.sock"_L1, QIODevice::ReadOnly);
        m_soon.start();
    }
    update();
    emit changed();
}

qint64 Hotkey::focused() const
{
    return QJsonDocument::fromJson(works() ? hyprctl({ u"-j"_s, u"activewindow"_s }) : niriMsg(u"focused-window"_s)).object().value("pid"_L1).toInteger();
}

bool Hotkey::onGame() const
{
    if (!works() && !niri())
        return true;
    const qint64 pid = focused();
    return pid > 0 && isGame && isGame(pid);
}

bool Hotkey::outOfSight(const QByteArray &windows, const QByteArray &places) const
{
    QList<QJsonValue> shown;
    const QJsonArray all = QJsonDocument::fromJson(places).array();
    for (const QJsonValue &v : all) {
        const QJsonObject o = v.toObject();
        if (o.contains("is_active"_L1)) { // niri's workspaces
            if (o.value("is_active"_L1).toBool())
                shown << o.value("id"_L1);
        } else { // a special workspace is on top of the usual one
            const QString special = o.value("specialWorkspace"_L1).toObject().value("name"_L1).toString();
            shown << (special.isEmpty() ? o.value("activeWorkspace"_L1).toObject().value("name"_L1) : QJsonValue(special));
        }
    }
    bool found = false;
    const QJsonArray open = QJsonDocument::fromJson(windows).array();
    for (const QJsonValue &v : open) {
        const QJsonObject o = v.toObject();
        if (!isGame || !isGame(o.value("pid"_L1).toInteger()))
            continue;
        found = true;
        if (shown.contains(o.contains("workspace_id"_L1) ? o.value("workspace_id"_L1) : o.value("workspace"_L1).toObject().value("name"_L1)))
            return false;
    }
    return found && !shown.isEmpty(); // when they don't answer, it stays
}

void Hotkey::look()
{
    if (!m_active)
        return;
    if (m_held) {
        const qint64 pid = focused();
        if ((pid > 0 && isGame && !isGame(pid))
            || (works() ? outOfSight(hyprctl({ u"-j"_s, u"clients"_s }), hyprctl({ u"-j"_s, u"monitors"_s })) : outOfSight(niriMsg(u"windows"_s), niriMsg(u"workspaces"_s))))
            emit left();
        return;
    }
    m_game = works() && onGame();
    update();
}

void Hotkey::update()
{
    const bool want = m_active && (m_game || m_held) && !m_keys.isEmpty();
    if (want == m_bound || !works())
        return;
    if (want) {
        // Hyprland does both when a key is set twice, and taking ours away would take the other as well
        if (!std::exchange(m_checked, true)) {
            if (std::exchange(m_taken, isTaken(hyprctl({ u"-j"_s, u"binds"_s }), m_keys)) != m_taken)
                emit changed();
        }
        if (m_taken)
            return;
    }
    m_bound = bind(m_keys, want) && want;
}

int Hotkey::mask(const QString &keys)
{
    int m = 0;
    for (const QString &p : parts(keys).mid(0, qMax(0, parts(keys).size() - 1))) {
        const QString k = p.toUpper();
        m |= k == "SHIFT"_L1 ? 1 : k == "CTRL"_L1 ? 4 : k == "ALT"_L1 ? 8 : k == "SUPER"_L1 ? 64 : 0;
    }
    return m;
}

bool Hotkey::isTaken(const QByteArray &binds, const QString &keys)
{
    const QJsonArray all = QJsonDocument::fromJson(binds).array();
    const QString key = parts(keys).value(parts(keys).size() - 1);
    for (const QJsonValue &v : all) {
        const QJsonObject b = v.toObject();
        // Which way the key is written depends on how it was set
        const QString there = parts(b.value("key"_L1).toString()).value(parts(b.value("key"_L1).toString()).size() - 1);
        if (b.value("modmask"_L1).toInt() == mask(keys) && !there.compare(key, Qt::CaseInsensitive) && b.value("submap"_L1).toString().isEmpty())
            return true;
    }
    return false;
}

bool Hotkey::bind(const QString &keys, bool on)
{
    static const QRegularExpression good(u"^[A-Za-z0-9_ +]+$"_s);
    if (!good.match(keys).hasMatch())
        return false;
    // Written down first, for clean()
    if (on) {
        QDir().mkpath(QFileInfo(file()).path());
        QFile f(file());
        if (f.open(QIODevice::WriteOnly))
            f.write((keys + u'\n' + qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE")).toUtf8());
    }
    const QString lua = on ? u"hl.bind(\"%1\", hl.dsp.exec_cmd(\"%2\"))"_s.arg(keys, command().replace(u'\\', "\\\\"_L1).replace(u'"', "\\\""_L1)) : u"hl.unbind(\"%1\")"_s.arg(keys);
    bool ok = hyprctl({ u"eval"_s, lua }).trimmed() == "ok";
    if (!ok) { // before 0.55
        const QStringList p = parts(keys);
        const QString old = QStringList(p.mid(0, p.size() - 1)).join(u' ') + u',' + p.last();
        ok = hyprctl(on ? QStringList{ u"keyword"_s, u"bind"_s, old + ",exec,"_L1 + command() } : QStringList{ u"keyword"_s, u"unbind"_s, old }).trimmed() == "ok";
    }
    if (on ? !ok : ok)
        QFile::remove(file()); // nothing of ours is set
    return ok;
}

void Hotkey::clean()
{
    QFile f(file());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QStringList was = QString::fromUtf8(f.readAll()).split(u'\n');
    f.close();
    // After logging in again it's gone by itself
    if (was.value(1) != qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE") || !works() || !bind(was.value(0), false))
        QFile::remove(file());
}
