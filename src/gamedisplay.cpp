#include "gamedisplay.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace {

GameDisplay::Mode modeFrom(const QString &text) // "2560x1440@165.00Hz"
{
    static const QRegularExpression shape(u"^(\\d+)x(\\d+)@([0-9.]+)(?:Hz)?$"_s);
    const auto m = shape.match(text);
    if (!m.hasMatch())
        return {};
    return { m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toDouble(), m.captured(1) + u'x' + m.captured(2) + u'@' + m.captured(3) };
}

// Their names go into a line of Lua
bool plain(const QString &name)
{
    static const QRegularExpression good(u"^[A-Za-z0-9_.:-]+$"_s);
    return good.match(name).hasMatch();
}

QString number(double v) { return QString::number(v, 'g', 8); }

} // namespace

GameDisplay::GameDisplay(QObject *parent) : QObject(parent)
{
    if (!qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE") && !QStandardPaths::findExecutable(u"hyprctl"_s).isEmpty())
        m_kind = Hyprland;
    else if (!qEnvironmentVariableIsEmpty("NIRI_SOCKET") && !QStandardPaths::findExecutable(u"niri"_s).isEmpty())
        m_kind = Niri;
    QFile f(file());
    if (f.open(QIODevice::ReadOnly)) {
        m_state = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        // After logging in again everything is as it's set up
        if (m_state.value("session"_L1).toString() != session()) {
            m_state = {};
            QFile::remove(file());
        }
    }
}

QString GameDisplay::session() { return qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE") + qEnvironmentVariable("NIRI_SOCKET"); }
QString GameDisplay::file() { return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/pelihalli/display.json"_L1; }

void GameDisplay::write()
{
    if (m_state.isEmpty()) {
        QFile::remove(file());
        return;
    }
    QDir().mkpath(QFileInfo(file()).path());
    QSaveFile f(file());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(m_state).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

QString GameDisplay::run(const QString &program, const QStringList &arguments, bool *ok)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start(program, arguments, QIODevice::ReadOnly);
    const bool done = p.waitForFinished(3000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    if (ok)
        *ok = done;
    return done ? QString::fromUtf8(p.readAllStandardOutput()) : QString();
}

// ---- What there is

GameDisplay::Screen GameDisplay::fromHyprland(const QByteArray &json)
{
    const QJsonArray all = QJsonDocument::fromJson(json).array();
    QJsonObject o = all.at(0).toObject();
    for (const QJsonValue &v : all)
        if (v.toObject().value("focused"_L1).toBool())
            o = v.toObject();
    Screen s;
    s.name = o.value("name"_L1).toString();
    s.width = o.value("width"_L1).toInt();
    s.height = o.value("height"_L1).toInt();
    s.hz = o.value("refreshRate"_L1).toDouble();
    s.x = o.value("x"_L1).toInt();
    s.y = o.value("y"_L1).toInt();
    s.scale = o.value("scale"_L1).toDouble(1);
    s.transform = o.value("transform"_L1).toInt();
    s.vrr = o.value("vrr"_L1).toBool();
    s.bits = o.value("currentFormat"_L1).toString().contains("2101010"_L1) ? 10 : 8;
    s.colors = o.value("colorManagementPreset"_L1).toString();
    s.brightness = o.value("sdrBrightness"_L1).toDouble(1);
    s.saturation = o.value("sdrSaturation"_L1).toDouble(1);
    const QJsonArray modes = o.value("availableModes"_L1).toArray();
    for (const QJsonValue &v : modes)
        if (const Mode m = modeFrom(v.toString()); m.width)
            s.modes << m;
    return s;
}

GameDisplay::Screen GameDisplay::fromNiri(const QByteArray &json, const QString &name)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object().value(name).toObject();
    Screen s;
    if (o.isEmpty())
        return s;
    s.name = name;
    s.vrr = o.value("vrr_enabled"_L1).toBool();
    const QJsonObject at = o.value("logical"_L1).toObject();
    s.scale = at.value("scale"_L1).toDouble(1);
    const QJsonArray modes = o.value("modes"_L1).toArray();
    for (const QJsonValue &v : modes) {
        const QJsonObject m = v.toObject();
        const int w = m.value("width"_L1).toInt(), h = m.value("height"_L1).toInt();
        const double hz = m.value("refresh_rate"_L1).toInt() / 1000.0;
        // niri wants all three decimals
        s.modes << Mode{ w, h, hz, u"%1x%2@%3"_s.arg(w).arg(h).arg(hz, 0, 'f', 3) };
    }
    const int now = o.value("current_mode"_L1).toInt(-1);
    if (now >= 0 && now < s.modes.size()) {
        s.width = s.modes[now].width;
        s.height = s.modes[now].height;
        s.hz = s.modes[now].hz;
    }
    return s;
}

GameDisplay::Screen GameDisplay::ask(const QString &name) const
{
    if (m_kind == Hyprland) {
        const QByteArray json = run(u"hyprctl"_s, { u"-j"_s, u"monitors"_s }).toUtf8();
        if (name.isEmpty())
            return fromHyprland(json);
        const QJsonArray all = QJsonDocument::fromJson(json).array();
        for (const QJsonValue &v : all)
            if (v.toObject().value("name"_L1).toString() == name)
                return fromHyprland(QJsonDocument(QJsonArray{ v }).toJson());
        return {};
    }
    if (m_kind == Niri) {
        const QString which = !name.isEmpty() ? name : QJsonDocument::fromJson(run(u"niri"_s, { u"msg"_s, u"-j"_s, u"focused-output"_s }).toUtf8()).object().value("name"_L1).toString();
        return fromNiri(run(u"niri"_s, { u"msg"_s, u"-j"_s, u"outputs"_s }).toUtf8(), which);
    }
    return {};
}

void GameDisplay::look()
{
    if (!works())
        return;
    m_seen = ask();
    emit looked();
}

QStringList GameDisplay::sizes() const
{
    QList<Mode> modes = m_seen.modes;
    std::stable_sort(modes.begin(), modes.end(), [](const Mode &a, const Mode &b) { return std::pair(a.width * a.height, a.width) > std::pair(b.width * b.height, b.width); });
    QStringList out;
    for (const Mode &m : std::as_const(modes))
        if (const QString s = u"%1x%2"_s.arg(m.width).arg(m.height); !out.contains(s))
            out << s;
    return out;
}

QVariantList GameDisplay::rates(const QString &size) const
{
    const QString at = size.isEmpty() ? u"%1x%2"_s.arg(m_seen.width).arg(m_seen.height) : size;
    QList<int> out;
    for (const Mode &m : m_seen.modes)
        if (const int hz = qRound(m.hz); u"%1x%2"_s.arg(m.width).arg(m.height) == at && !out.contains(hz))
            out << hz;
    std::sort(out.begin(), out.end(), std::greater<>());
    return QVariantList(out.begin(), out.end());
}

GameDisplay::Mode GameDisplay::choose(const Screen &s, const QString &size, int hz)
{
    const int w = size.isEmpty() ? s.width : size.section(u'x', 0, 0).toInt(), h = size.isEmpty() ? s.height : size.section(u'x', 1, 1).toInt();
    Mode best;
    for (const Mode &m : s.modes) {
        if (m.width != w || m.height != h)
            continue;
        // The highest one, or the one that's asked for: 60 is also 59.94, but rather 60. On a screen
        // without it, the highest.
        const auto rank = [&](const Mode &x) { return std::pair(hz > 0 && qRound(x.hz) == hz, hz > 0 && qRound(x.hz) == hz ? -std::abs(x.hz - hz) : x.hz); };
        if (!best.width || rank(m) > rank(best))
            best = m;
    }
    return best;
}

// ---- Changing it

// A rule for a screen that had none of its own starts from the defaults, so what it has now goes along
QString GameDisplay::lua(const Screen &s, const QString &mode, int vrr, bool hdr)
{
    QStringList f{ u"output = \"%1\""_s.arg(s.name), u"mode = \"%1\""_s.arg(mode), u"position = \"%1x%2\""_s.arg(s.x).arg(s.y), "scale = "_L1 + number(s.scale),
                   u"transform = %1"_s.arg(s.transform) };
    if (hdr)
        f << u"bitdepth = 10"_s << u"cm = \"hdr\""_s;
    else {
        if (s.bits == 10)
            f << u"bitdepth = 10"_s;
        if (plain(s.colors) && s.colors != "srgb"_L1)
            f << u"cm = \"%1\""_s.arg(s.colors);
    }
    if (s.brightness != 1)
        f << "sdrbrightness = "_L1 + number(s.brightness);
    if (s.saturation != 1)
        f << "sdrsaturation = "_L1 + number(s.saturation);
    if (vrr >= 0)
        f << u"vrr = %1"_s.arg(vrr);
    return "hl.monitor({ "_L1 + f.join(u", "_s) + " })"_L1;
}

QString GameDisplay::rule(const Screen &s, const QString &mode, int vrr, bool hdr)
{
    QString r = u"%1,%2,%3x%4,%5,transform,%6"_s.arg(s.name, mode).arg(s.x).arg(s.y).arg(number(s.scale)).arg(s.transform);
    if (hdr)
        r += ",bitdepth,10,cm,hdr"_L1;
    else {
        if (s.bits == 10)
            r += ",bitdepth,10"_L1;
        if (plain(s.colors) && s.colors != "srgb"_L1)
            r += ",cm,"_L1 + s.colors;
    }
    if (vrr >= 0)
        r += u",vrr,%1"_s.arg(vrr);
    return r;
}

// hyprctl says what went wrong in its answer, and still ends well
bool GameDisplay::change(const Screen &s, const QString &mode, int vrr, bool hdr, bool *old)
{
    if (!plain(s.name))
        return false;
    if (m_kind == Hyprland) {
        if (run(u"hyprctl"_s, { u"eval"_s, lua(s, mode, vrr, hdr) }).trimmed() == "ok"_L1)
            return true;
        if (old)
            *old = true;
        return run(u"hyprctl"_s, { u"keyword"_s, u"monitor"_s, rule(s, mode, vrr, hdr) }).trimmed() == "ok"_L1;
    }
    bool ok = true;
    if (const Mode m = modeFrom(mode); m.width != s.width || m.height != s.height || std::abs(m.hz - s.hz) > 0.01)
        run(u"niri"_s, { u"msg"_s, u"output"_s, s.name, u"mode"_s, mode }, &ok);
    if (ok && vrr >= 0)
        run(u"niri"_s, { u"msg"_s, u"output"_s, s.name, u"vrr"_s, vrr ? u"on"_s : u"off"_s }, &ok);
    return ok;
}

void GameDisplay::begin(const QString &game, const QString &gameName, const QVariantMap &x)
{
    if (!works() || !m_state.isEmpty())
        return;
    const QString size = x.value(u"screen"_s).toString(), sync = x.value(u"vrr"_s).toString();
    const int hz = x.value(u"hz"_s).toInt();
    const int vrr = sync == "on"_L1 ? 1 : sync == "full"_L1 ? (hdr() ? 2 : 1) : sync == "off"_L1 ? 0 : -1;
    const bool wide = hdr() && x.value(u"hdr"_s).toString() == "on"_L1;
    if (size.isEmpty() && hz <= 0 && vrr < 0 && !wide)
        return;
    const Screen s = ask();
    if (s.name.isEmpty() || s.modes.isEmpty()) {
        emit failed(tr("The screen couldn't be asked what it can do, so it stays as it is."));
        return;
    }
    const QString now = u"%1x%2@%3"_s.arg(s.width).arg(s.height).arg(s.hz, 0, 'f', 3);
    QString mode = now;
    int width = s.width, height = s.height;
    if (!size.isEmpty() || hz > 0) {
        const Mode m = choose(s, size, hz);
        if (!m.width) {
            emit failed(tr("%1 doesn't have %2, so it stays as it is.").arg(s.name, QString(size).replace(u'x', u" × "_s)));
            return;
        }
        // Already so
        if (m.width != s.width || m.height != s.height || std::abs(m.hz - s.hz) > 0.05) {
            mode = m.text;
            width = m.width;
            height = m.height;
        }
    }
    if (mode == now && vrr < 0 && !wide)
        return;
    // Hyprland doesn't tell which rule was there for these two, so afterwards it reads its settings again
    m_state = { { u"game"_s, game }, { u"session"_s, session() }, { u"screen"_s, s.name }, { u"mode"_s, now }, { u"set"_s, mode }, { u"width"_s, width }, { u"height"_s, height },
                { u"x"_s, s.x }, { u"y"_s, s.y }, { u"scale"_s, s.scale }, { u"transform"_s, s.transform }, { u"bits"_s, s.bits }, { u"colors"_s, s.colors },
                { u"brightness"_s, s.brightness }, { u"saturation"_s, s.saturation }, { u"vrr"_s, vrr < 0 ? -1 : int(s.vrr) }, { u"reload"_s, hdr() && (vrr >= 0 || wide) } };
    write();
    bool old = false;
    if (!change(s, mode, vrr, wide, &old)) {
        m_state = {};
        write();
        emit failed(tr("The screen couldn't be changed for %1.").arg(gameName));
        return;
    }
    if (old && !m_state.value("reload"_L1).toBool()) {
        m_state.insert(u"reload"_s, true);
        write();
    }
}

QSize GameDisplay::size() const { return m_state.isEmpty() ? QSize() : QSize(m_state.value("width"_L1).toInt(), m_state.value("height"_L1).toInt()); }

void GameDisplay::follow(const QSet<QString> &playing)
{
    if (!m_state.isEmpty() && !playing.contains(changedFor()))
        restore();
}

void GameDisplay::restore()
{
    const QJsonObject was = std::exchange(m_state, {});
    write();
    if (!works())
        return;
    const QString name = was.value("screen"_L1).toString();
    const Mode back = modeFrom(was.value("mode"_L1).toString()), set = modeFrom(was.value("set"_L1).toString());
    const auto is = [](const Screen &s, const Mode &m) { return s.width == m.width && s.height == m.height && std::abs(s.hz - m.hz) < 0.6; };
    Screen s = ask(name);
    if (s.name.isEmpty()) // unplugged; it comes back with its own settings
        return;
    const bool ours = is(s, set); // else it was changed by hand meanwhile, and that counts
    if (was.value("reload"_L1).toBool()) {
        run(u"hyprctl"_s, { u"reload"_s });
        s = ask(name);
    }
    if (!ours || is(s, back)) {
        if (m_kind == Niri && was.value("vrr"_L1).toInt() >= 0)
            change(s, u"%1x%2@%3"_s.arg(s.width).arg(s.height).arg(s.hz, 0, 'f', 3), was.value("vrr"_L1).toInt(), false);
        return;
    }
    s.x = was.value("x"_L1).toInt();
    s.y = was.value("y"_L1).toInt();
    s.scale = was.value("scale"_L1).toDouble(1);
    s.transform = was.value("transform"_L1).toInt();
    s.bits = was.value("bits"_L1).toInt(8);
    s.colors = was.value("colors"_L1).toString();
    s.brightness = was.value("brightness"_L1).toDouble(1);
    s.saturation = was.value("saturation"_L1).toDouble(1);
    if (!change(s, was.value("mode"_L1).toString(), m_kind == Niri ? was.value("vrr"_L1).toInt() : -1, false))
        emit failed(tr("The screen couldn't be put back as it was. Reloading the settings of Hyprland or niri does it."));
}
