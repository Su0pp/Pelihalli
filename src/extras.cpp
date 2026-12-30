#include "extras.h"
#include "performance.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

QVariantMap Extras::tools()
{
    auto has = [](const char *name) { return !QStandardPaths::findExecutable(QLatin1String(name)).isEmpty(); };
    return { { u"mangohud"_s, has("mangohud") }, { u"mangoapp"_s, has("mangoapp") }, { u"gamemode"_s, has("gamemoderun") }, { u"gamescope"_s, has("gamescope") },
             { u"nvidia"_s, QFileInfo::exists(u"/proc/driver/nvidia/version"_s) } };
}

QVariantMap Extras::together(const QVariantMap &defaults, const QVariantMap &own)
{
    QVariantMap out = defaults;
    out.insert(own);
    return out;
}

QVariantMap Extras::parse(const QByteArray &json) { return QJsonDocument::fromJson(json).object().toVariantMap(); }

QByteArray Extras::write(const QVariantMap &extras)
{
    return extras.isEmpty() ? QByteArray() : QJsonDocument(QJsonObject::fromVariantMap(extras)).toJson(QJsonDocument::Compact);
}

Extras::Wrap Extras::wrap(const QVariantMap &x, const QVariantMap &tools, const QSize &screen, bool windows)
{
    Wrap out;
    const auto on = [&](const char *key) { return x.value(QLatin1String(key)).toBool(); };
    const auto has = [&](const char *key) { return tools.value(QLatin1String(key)).toBool(); };
    const int fps = std::clamp(x.value(u"fps"_s).toInt(), 0, 1000);
    const bool gamescope = on("gamescope") && has("gamescope");
    // The game has to be told that it may use HDR. DXVK's variable is for Gamescope and older
    // Protons; the others need Proton's own Wayland window, as X11 has no HDR.
    const bool hdr = !x.value(u"hdr"_s).toString().isEmpty();
    if (hdr) {
        out.env << std::pair(u"DXVK_HDR"_s, u"1"_s);
        if (!gamescope)
            out.env << std::pair(u"PROTON_ENABLE_WAYLAND"_s, u"1"_s) << std::pair(u"PROTON_ENABLE_HDR"_s, u"1"_s);
    }
    if (gamescope) {
        // Without a size it would open a small window and stretch that
        out.before << u"gamescope"_s;
        // Gamescope's Vulkan layer hands the game's pictures over directly. With NVIDIA's driver games
        // can't open their picture through it; without it they go through its X server. This
        // wins over the variable Gamescope turns the layer on with.
        if (has("nvidia"))
            out.env << std::pair(u"DISABLE_GAMESCOPE_WSI"_s, u"1"_s);
        // By itself it opens a Wayland window, and with NVIDIA's driver that one often takes it
        // down at once. Gamescope takes the variable away again before it starts the game.
        QString window = x.value(u"window"_s).toString();
        if (window.isEmpty() && has("nvidia"))
            window = u"x11"_s;
        if (window == "x11"_L1)
            out.env << std::pair(u"SDL_VIDEODRIVER"_s, u"x11"_s);
        if (window == "x11"_L1 || window == "sdl"_L1)
            out.before << u"--backend"_s << u"sdl"_s;
        else if (window == "wayland"_L1)
            out.before << u"--backend"_s << u"wayland"_s;
        out.before << u"-f"_s;
        if (hdr)
            out.before << u"--hdr-enabled"_s;
        if (screen.isValid())
            out.before << u"-W"_s << QString::number(screen.width()) << u"-H"_s << QString::number(screen.height());
        const QStringList size = x.value(u"size"_s).toString().split(u'x');
        const int w = size.value(0).toInt(), h = size.value(1).toInt();
        if (w > 0 && h > 0)
            out.before << u"-w"_s << QString::number(w) << u"-h"_s << QString::number(h);
        else if (screen.isValid())
            out.before << u"-w"_s << QString::number(screen.width()) << u"-h"_s << QString::number(screen.height());
        const QString upscale = x.value(u"upscale"_s).toString();
        if (upscale == "fsr"_L1 || upscale == "nis"_L1)
            out.before << u"-F"_s << upscale;
        else if (upscale == "integer"_L1)
            out.before << u"-S"_s << upscale;
        if (fps)
            out.before << u"--framerate-limit"_s << QString::number(fps);
        // Inside Gamescope MangoHud has a program of its own
        if (on("hud") && has("mangoapp"))
            out.before << u"--mangoapp"_s;
        out.before << u"--"_s;
    } else if ((on("hud") || fps || on("measure")) && has("mangohud")) {
        // MangoHud also does the limiting, with its numbers hidden when they aren't wanted. The
        // user's own MangoHud settings go on counting.
        QStringList config;
        if (on("measure"))
            config << Performance::config(on("hud") ? Performance::Everything : on("number") ? Performance::Number : Performance::Nothing);
        else if (!on("hud"))
            config << u"no_display"_s;
        if (fps)
            config << u"fps_limit=%1"_s.arg(fps);
        if (!config.isEmpty())
            out.env << std::pair(u"MANGOHUD_CONFIG"_s, "read_cfg,"_L1 + config.join(u','));
        // Windows games always draw with Vulkan, where the variable is enough. Others may need its
        // library loaded, which its script does.
        if (windows)
            out.env << std::pair(u"MANGOHUD"_s, u"1"_s);
        else
            out.before << u"mangohud"_s;
    } else if (fps && windows) {
        // The limiters built into Proton: DXVK's by its settings and, before it had those there,
        // a variable, and VKD3D's for DirectX 12
        const QString n = QString::number(fps);
        out.env << std::pair(u"DXVK_CONFIG"_s, "dxgi.maxFrameRate = "_L1 + n + ";d3d9.maxFrameRate = "_L1 + n)
                << std::pair(u"DXVK_FRAME_RATE"_s, n) << std::pair(u"VKD3D_FRAME_RATE"_s, n);
    }
    if (on("gamemode") && has("gamemode"))
        out.before << u"gamemoderun"_s;
    return out;
}

Extras::Wrap Extras::steamWrap(const QVariantMap &extras, const QVariantMap &tools, const QSize &screen)
{
    // Steam doesn't say whether a game runs with Proton, and MangoHud's script does for both
    return wrap(extras, tools, screen, !tools.value(u"mangohud"_s).toBool());
}

// In words, with their quotes left on
static QStringList words(const QString &line)
{
    QStringList out;
    QString word;
    QChar quote;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar c = line.at(i);
        if (quote.isNull() && c.isSpace()) {
            if (!word.isEmpty())
                out << std::exchange(word, {});
            continue;
        }
        word += c;
        if (c == u'\\' && quote != u'\'' && i + 1 < line.size())
            word += line.at(++i);
        else if (quote.isNull() ? c == u'"' || c == u'\'' : c == quote)
            quote = quote.isNull() ? c : QChar();
    }
    if (!word.isEmpty())
        out << word;
    return out;
}

QString Extras::without(const QString &own, const Wrap &ours)
{
    QStringList all = words(own);
    const qsizetype command = all.indexOf("%command%"_L1);
    if (command < 0) // only for the game itself
        return own.trimmed();
    QStringList out;
    for (qsizetype i = 0; i < command; ++i) {
        const QString &w = all.at(i);
        const qsizetype is = w.indexOf(u'=');
        const auto same = [&](const auto &variable) { return variable.first == w.left(is); };
        if (is > 0 && std::any_of(ours.env.cbegin(), ours.env.cend(), same))
            continue;
        if (w == "gamescope"_L1 && ours.before.contains(w)) {
            if (const qsizetype end = all.indexOf("--"_L1, i); end > i && end < command) {
                i = end;
                continue;
            }
        } else if ((w == "mangohud"_L1 || w == "gamemoderun"_L1) && ours.before.contains(w)) {
            continue;
        }
        out << w;
    }
    out += all.mid(command);
    return out.size() == 1 ? QString() : out.join(u' ');
}

QString Extras::combine(const Wrap &ours, const QString &own)
{
    if (ours.env.isEmpty() && ours.before.isEmpty())
        return own.trimmed();
    QStringList out;
    for (const auto &[key, value] : ours.env)
        out << key + u'=' + (value.contains(u' ') || value.contains(u';') ? u'"' + value + u'"' : value);
    QStringList rest = words(without(own, ours));
    if (!rest.contains("%command%"_L1))
        rest.prepend(u"%command%"_s);
    // Variables have to come first, so the programs go right in front of the game
    const qsizetype at = rest.indexOf("%command%"_L1);
    return (out + rest.first(at) + ours.before + rest.sliced(at)).join(u' ');
}

QString Extras::forSteam(const QVariantMap &extras, const QVariantMap &tools, const QSize &screen)
{
    return combine(steamWrap(extras, tools, screen), {});
}
