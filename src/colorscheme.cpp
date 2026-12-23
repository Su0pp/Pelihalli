// SPDX-FileCopyrightText: 2026 Kuva contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "colorscheme.h"
#include "scaledload.h"
#include "shellstate.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QThreadPool>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {

// ---- OKLab / OKLCH (Björn Ottosson's), for hue and chroma that match what eyes see.

struct Lab { double L, a, b; };
struct Lch { double L, C, h; };  // h in degrees

double toLinear(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
double toGamma(double c) { return c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055; }

Lab rgbToLab(double r, double g, double b)
{
    r = toLinear(r); g = toLinear(g); b = toLinear(b);
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return { 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
             1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
             0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s };
}

std::array<double, 3> labToLinear(const Lab &c)
{
    const double l = std::pow(c.L + 0.3963377774 * c.a + 0.2158037573 * c.b, 3);
    const double m = std::pow(c.L - 0.1055613458 * c.a - 0.0638541728 * c.b, 3);
    const double s = std::pow(c.L - 0.0894841775 * c.a - 1.2914855480 * c.b, 3);
    return { 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
            -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
            -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s };
}

Lch toLch(const QColor &c)
{
    const Lab lab = rgbToLab(c.redF(), c.greenF(), c.blueF());
    double h = std::atan2(lab.b, lab.a) * 180.0 / M_PI;
    if (h < 0) h += 360;
    return { lab.L, std::hypot(lab.a, lab.b), h };
}

bool inGamut(const std::array<double, 3> &rgb)
{
    for (double v : rgb) if (v < -1e-4 || v > 1.0001) return false;
    return true;
}

// Back to sRGB; chroma is lowered (hue and lightness kept) until it fits.
QColor fromLch(Lch c)
{
    auto lab = [](const Lch &x) {
        const double r = x.h * M_PI / 180.0;
        return Lab{ x.L, x.C * std::cos(r), x.C * std::sin(r) };
    };
    auto rgb = labToLinear(lab(c));
    if (!inGamut(rgb)) {
        double lo = 0, hi = c.C;
        for (int i = 0; i < 24; ++i) {
            const double mid = (lo + hi) / 2;
            if (inGamut(labToLinear(lab({ c.L, mid, c.h })))) lo = mid; else hi = mid;
        }
        c.C = lo;
        rgb = labToLinear(lab(c));
    }
    auto ch = [](double v) { return std::clamp(toGamma(std::clamp(v, 0.0, 1.0)), 0.0, 1.0); };
    return QColor::fromRgbF(float(ch(rgb[0])), float(ch(rgb[1])), float(ch(rgb[2])));
}

double wrap(double h) { h = std::fmod(h, 360.0); return h < 0 ? h + 360 : h; }
// Signed shortest turn from a to b, -180..180.
double turn(double a, double b) { double d = wrap(b - a); return d > 180 ? d - 360 : d; }

// ---- The Tokyo Night colours (Theme.qml), and how each follows a wallpaper.
enum Family { Neutral, Accent, Semantic };
struct Entry { const char *name; const char *hex; Family family; };

constexpr Entry base[] = {
    { "bgDark", "#16161e", Neutral },
    { "bg", "#1a1b26", Neutral },
    { "surface", "#1f2335", Neutral },
    { "surfaceHigh", "#24283b", Neutral },
    { "surfaceHighest", "#292e42", Neutral },
    { "outline", "#3b4261", Neutral },
    { "outlineDim", "#2a2f45", Neutral },
    { "text", "#c0caf5", Neutral },
    { "textDim", "#a9b1d6", Neutral },
    { "textMuted", "#737aa2", Neutral },
    { "textFaint", "#565f89", Neutral },
    { "primaryText", "#16161e", Neutral },
    { "blue", "#7aa2f7", Accent },
    { "cyan", "#7dcfff", Accent },
    { "purple", "#bb9af7", Accent },
    { "primaryContainer", "#2f3f6b", Accent },
    { "primaryContainerText", "#c8d8ff", Accent },
    { "secondaryContainer", "#3a3360", Accent },
    { "secondaryContainerText", "#e3d4ff", Accent },
    { "magenta", "#ff007c", Semantic },
    { "green", "#9ece6a", Semantic },
    { "yellow", "#e0af68", Semantic },
    { "orange", "#ff9e64", Semantic },
    { "red", "#f7768e", Semantic },
};

QColor decodeFrame(const QString &path)
{
    // Anything Qt can read; a video wallpaper gives one frame through ffmpeg.
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (size.isValid() && size.width() > 0 && scalesWhileLoading(reader))
        reader.setScaledSize(size.scaled(160, 160, Qt::KeepAspectRatio));
    QImage img = reader.read();
    if (img.isNull()) {
        QProcess p;
        p.start(QStringLiteral("ffmpeg"), { QStringLiteral("-v"), QStringLiteral("quiet"), QStringLiteral("-ss"), QStringLiteral("1"),
                                           QStringLiteral("-i"), path, QStringLiteral("-frames:v"), QStringLiteral("1"),
                                           QStringLiteral("-vf"), QStringLiteral("scale=160:-2"), QStringLiteral("-f"),
                                           QStringLiteral("image2pipe"), QStringLiteral("-vcodec"), QStringLiteral("png"),
                                           QStringLiteral("-") });
        if (p.waitForFinished(8000)) img.loadFromData(p.readAllStandardOutput(), "PNG");
        else p.kill();
    }
    if (img.isNull()) return {};
    return ColorScheme::sourceFromImage(img);
}

} // namespace

ColorScheme::ColorScheme(QObject *parent) : QObject(parent)
{
    m_to = m_shown = tokyoNight();
    m_anim.setStartValue(0.0);
    m_anim.setEndValue(1.0);
    m_anim.setDuration(450);
    m_anim.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        const double t = v.toDouble();
        QVariantMap out;
        for (auto it = m_to.cbegin(); it != m_to.cend(); ++it) {
            const QColor a = m_from.value(it.key(), it.value()).value<QColor>();
            const QColor b = it.value().value<QColor>();
            out.insert(it.key(), QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t),
                                                  float(a.greenF() + (b.greenF() - a.greenF()) * t),
                                                  float(a.blueF() + (b.blueF() - a.blueF()) * t)));
        }
        m_shown = out;
        emit colorsChanged();
    });

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(250);
    connect(&m_debounce, &QTimer::timeout, this, &ColorScheme::refresh);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_debounce, qOverload<>(&QTimer::start));
    connect(&m_watch, &QFileSystemWatcher::fileChanged, &m_debounce, qOverload<>(&QTimer::start));
}

QString ColorScheme::stateDir() const
{
    return ShellState::dir();
}

void ColorScheme::setMode(const QString &mode)
{
    const QString m = mode == QLatin1String("tokyonight") ? mode : QStringLiteral("wallpaper");
    if (m == m_mode) return;
    m_mode = m;
    emit modeChanged();
    refresh();
}

void ColorScheme::setScreenName(const QString &name)
{
    if (name == m_screen) return;
    m_screen = name;
    emit screenNameChanged();
    if (m_mode == QLatin1String("wallpaper")) m_debounce.start();
}

void ColorScheme::refresh()
{
    // Keep an eye on NewShell's state folder (or where it will appear).
    const QString dir = stateDir();
    const QStringList watched = m_watch.directories() + m_watch.files();
    if (!watched.isEmpty()) m_watch.removePaths(watched);
    QStringList paths;
    for (QString d = dir; !d.isEmpty() && d != QLatin1String("/"); d = QFileInfo(d).path()) {
        if (QFileInfo(d).isDir()) { paths << d; break; }
    }
    // Still on the folder's old name: notice when NewShell moves it to the new one.
    if (dir.endsWith(QLatin1String("/shell-new")) && !paths.contains(ShellState::root()))
        paths << ShellState::root();
    for (const char *f : { "/wallpapers", "/palette.json" })
        if (QFileInfo::exists(dir + QLatin1String(f))) paths << dir + QLatin1String(f);
    if (!paths.isEmpty()) m_watch.addPaths(paths);

    ++m_generation;
    if (m_mode != QLatin1String("wallpaper")) {
        m_busy = false;
        setTarget(tokyoNight(), true);
        emit stateChanged();
        return;
    }
    findWallpaper();
}

void ColorScheme::findWallpaper()
{
    const QString dir = stateDir();

    // A colour the shell picked itself wins, so the two always match.
    QFile pj(dir + QStringLiteral("/palette.json"));
    if (pj.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(pj.readAll()).object();
        QJsonValue v = o.value(QStringLiteral("source"));
        if (v.isObject()) v = v.toObject().value(m_screen).isString() ? v.toObject().value(m_screen)
                                                                      : v.toObject().value(QString());
        const QColor c(v.toString());
        if (c.isValid()) {
            m_wallpaper = o.value(QStringLiteral("wallpaper")).toString();
            sourceReady(m_wallpaper, c, m_generation);
            return;
        }
    }

    QFile wf(dir + QStringLiteral("/wallpapers"));
    if (wf.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QString mine, all, first;
        for (const QString &line : QString::fromUtf8(wf.readAll()).split(QLatin1Char('\n'))) {
            const int bar = line.indexOf(QLatin1Char('|'));
            if (bar < 0) continue;
            const QString mon = line.left(bar).trimmed(), path = line.mid(bar + 1).trimmed();
            if (path.isEmpty()) continue;
            if (first.isEmpty()) first = path;
            if (mon.isEmpty()) all = path;
            else if (mon == m_screen) mine = path;
        }
        const QString pick = !mine.isEmpty() ? mine : !all.isEmpty() ? all : first;
        if (!pick.isEmpty()) { useWallpaper(pick); return; }
    }

    // Not set through NewShell: ask hyprpaper.
    auto *p = new QProcess(this);
    const int gen = m_generation;
    connect(p, &QProcess::finished, this, [this, p, gen]() {
        p->deleteLater();
        if (gen != m_generation) return;
        QString mine, first;
        for (const QString &line : QString::fromUtf8(p->readAllStandardOutput()).split(QLatin1Char('\n'))) {
            const int eq = line.indexOf(QLatin1String(" = "));
            if (eq < 0) continue;
            const QString mon = line.left(eq).trimmed(), path = line.mid(eq + 3).trimmed();
            if (!QFileInfo::exists(path)) continue;
            if (first.isEmpty()) first = path;
            if (mon == m_screen) mine = path;
        }
        const QString pick = mine.isEmpty() ? first : mine;
        if (pick.isEmpty()) sourceReady(QString(), QColor(), gen);
        else useWallpaper(pick);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, gen](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        if (gen == m_generation) sourceReady(QString(), QColor(), gen);
    });
    p->start(QStringLiteral("hyprctl"), { QStringLiteral("hyprpaper"), QStringLiteral("listactive") });
}

void ColorScheme::useWallpaper(const QString &path)
{
    if (path == m_wallpaper && m_source.isValid() && !m_busy) {
        setTarget(derive(m_source), true);
        emit stateChanged();
        return;
    }
    m_busy = true;
    emit stateChanged();
    const int gen = m_generation;
    QPointer<ColorScheme> self(this);
    QThreadPool::globalInstance()->start([self, path, gen]() {
        const QColor c = decodeFrame(path);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, path, c, gen]() {
            if (self) self->sourceReady(path, c, gen);
        }, Qt::QueuedConnection);
    });
}

void ColorScheme::sourceReady(const QString &path, const QColor &source, int generation)
{
    if (generation != m_generation) return;
    m_busy = false;
    m_wallpaper = path;
    m_source = source;
    setTarget(source.isValid() ? derive(source) : tokyoNight(), true);
    emit stateChanged();
}

void ColorScheme::setTarget(const QVariantMap &target, bool animate)
{
    if (target == m_to) return;
    m_anim.stop();
    m_from = m_shown;
    m_to = target;
    if (!animate) {
        m_shown = target;
        emit colorsChanged();
        return;
    }
    m_anim.start();
}

QVariantMap ColorScheme::tokyoNight()
{
    QVariantMap m;
    for (const Entry &e : base) m.insert(QLatin1String(e.name), QColor(QLatin1String(e.hex)));
    return m;
}

QColor ColorScheme::sourceFromImage(const QImage &input)
{
    const QImage img = input.convertToFormat(QImage::Format_RGB32)
                           .scaled(96, 96, Qt::KeepAspectRatio, Qt::FastTransformation);
    struct Px { double C, h; };
    std::vector<Px> px;
    px.reserve(size_t(img.width()) * size_t(img.height()));
    std::array<double, 36> bins{};
    int total = 0;
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            ++total;
            const Lch c = toLch(QColor(row[x]));
            // Near-black, near-white and grey pixels say nothing about the colour.
            if (c.L < 0.22 || c.L > 0.95 || c.C < 0.035) continue;
            px.push_back({ c.C, c.h });
            // Vivid pixels count for more, as in Material's scoring.
            bins[size_t(c.h / 10) % 36] += c.C;
        }
    }
    // Hardly any colour: a grey source keeps Tokyo Night's hue but drains it.
    if (total == 0 || px.size() < size_t(total) / 50) {
        const Lch blue = toLch(QColor(0x7a, 0xa2, 0xf7));
        return fromLch({ 0.7, 0.02, blue.h });
    }
    int best = 0;
    double bestScore = -1;
    for (int i = 0; i < 36; ++i) {
        const double s = bins[size_t(i)] + 0.5 * (bins[size_t((i + 35) % 36)] + bins[size_t((i + 1) % 36)]);
        if (s > bestScore) { bestScore = s; best = i; }
    }
    // Weighted mean hue and chroma of the pixels around the winning hue.
    const double centre = best * 10 + 5;
    double sx = 0, sy = 0, sc = 0, w = 0;
    for (const Px &p : px) {
        if (std::abs(turn(centre, p.h)) > 20) continue;
        const double r = p.h * M_PI / 180;
        sx += std::cos(r) * p.C;
        sy += std::sin(r) * p.C;
        sc += p.C * p.C;
        w += p.C;
    }
    const double hue = wrap(std::atan2(sy, sx) * 180 / M_PI);
    return fromLch({ 0.7, w > 0 ? sc / w : 0.05, hue });
}

QVariantMap ColorScheme::derive(const QColor &source)
{
    const Lch src = toLch(source);
    const Lch blue = toLch(QColor(0x7a, 0xa2, 0xf7));
    const double rotate = turn(blue.h, src.h);
    // How colourful the wallpaper is decides how colourful the theme is. Accents stay
    // readable even for a dull picture; surfaces only pick up a tint.
    const double accentScale = std::clamp(src.C / 0.12, 0.55, 1.05);
    const double neutralScale = std::clamp(src.C / 0.12, 0.3, 0.8);

    QVariantMap m;
    for (const Entry &e : base) {
        Lch c = toLch(QColor(QLatin1String(e.hex)));
        switch (e.family) {
        case Neutral:
            c.h = wrap(c.h + rotate);
            c.C *= neutralScale;
            break;
        case Accent:
            c.h = wrap(c.h + rotate);
            c.C *= accentScale;
            break;
        case Semantic: {
            // Material's "harmonize": lean up to 15° towards the source, half the gap at most.
            const double d = turn(c.h, src.h);
            c.h = wrap(c.h + std::clamp(d * 0.5, -15.0, 15.0));
            break;
        }
        }
        m.insert(QLatin1String(e.name), fromLch(c));
    }
    return m;
}
