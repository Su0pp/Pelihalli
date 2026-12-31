#include "performance.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QStandardPaths>

#include <dlfcn.h>

using namespace Qt::StringLiterals;

namespace {

QByteArray contents(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

constexpr double gib = 1024.0 * 1024 * 1024;

// NVIDIA's own library, which comes with its driver. Only what's needed of it.
struct Nvidia
{
    using Device = void *;
    struct Use { unsigned gpu, memory; };
    struct Memory { unsigned long long total, free, used; };
    int (*use)(Device, Use *) = nullptr;
    int (*temperature)(Device, int, unsigned *) = nullptr;
    int (*memory)(Device, Memory *) = nullptr;
    Device device = nullptr;

    Nvidia()
    {
        void *lib = ::dlopen("libnvidia-ml.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (!lib) // where NixOS has the driver's libraries
            lib = ::dlopen("/run/opengl-driver/lib/libnvidia-ml.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (!lib)
            return;
        const auto init = reinterpret_cast<int (*)()>(::dlsym(lib, "nvmlInit_v2"));
        const auto first = reinterpret_cast<int (*)(unsigned, Device *)>(::dlsym(lib, "nvmlDeviceGetHandleByIndex_v2"));
        use = reinterpret_cast<decltype(use)>(::dlsym(lib, "nvmlDeviceGetUtilizationRates"));
        temperature = reinterpret_cast<decltype(temperature)>(::dlsym(lib, "nvmlDeviceGetTemperature"));
        memory = reinterpret_cast<decltype(memory)>(::dlsym(lib, "nvmlDeviceGetMemoryInfo"));
        if (!init || !first || init() != 0 || first(0, &device) != 0)
            device = nullptr;
    }
    bool read(QVariantMap *out) const
    {
        if (!device)
            return false;
        if (Use u; use && use(device, &u) == 0)
            out->insert(u"gpu"_s, int(u.gpu));
        if (unsigned t; temperature && temperature(device, 0, &t) == 0)
            out->insert(u"gpuTemp"_s, int(t));
        if (Memory m; memory && memory(device, &m) == 0 && m.total) {
            out->insert(u"vram"_s, m.used / gib);
            out->insert(u"vramTotal"_s, m.total / gib);
        }
        return out->contains(u"gpu"_s);
    }
};

// The first temperature of a sensor with one of these names
int warmth(const QString &hwmon, const QStringList &names)
{
    const QDir dir(hwmon);
    for (const QString &h : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString at = dir.filePath(h);
        if (!names.isEmpty() && !names.contains(QString::fromLatin1(contents(at + "/name"_L1).trimmed())))
            continue;
        bool ok = false;
        const int t = contents(at + "/temp1_input"_L1).trimmed().toInt(&ok);
        if (ok && t > 0)
            return qRound(t / 1000.0);
    }
    return -1;
}

} // namespace

QVariantMap Performance::nvidia()
{
    // Asking wakes it up, and it would stay awake for as long as it's asked
    if (asleep())
        return {};
    static const Nvidia card;
    QVariantMap out;
    card.read(&out);
    return out;
}

bool Performance::asleep(const QString &root)
{
    const QDir all(root + "/sys/bus/pci/devices"_L1);
    bool any = false;
    for (const QString &d : all.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString at = all.filePath(d);
        if (contents(at + "/vendor"_L1).trimmed() != "0x10de" || !contents(at + "/class"_L1).startsWith("0x03"))
            continue; // a card has a device for sound as well
        if (contents(at + "/power/runtime_status"_L1).trimmed() != "suspended")
            return false;
        any = true;
    }
    return any;
}

Performance::Performance(QObject *parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(1);
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &Performance::look);
}

Performance::~Performance() { m_pool.waitForDone(); }

void Performance::setWatching(bool on)
{
    if (on == m_timer.isActive())
        return;
    if (on) {
        m_now.clear();
        m_last = busy(contents(u"/proc/stat"_s));
        m_timer.start();
        QTimer::singleShot(250, this, &Performance::look); // how busy it is takes two looks
    } else {
        m_timer.stop();
    }
    emit changed();
}

void Performance::look()
{
    if (!m_timer.isActive() || m_pool.activeThreadCount())
        return;
    m_pool.start([this, last = m_last]() mutable {
        QVariantMap found = system(QString(), &last);
        found.insert(nvidia());
        found.insert(latest(folder(), 6));
        QMetaObject::invokeMethod(this, [this, found, last] {
            m_last = last;
            m_now = found;
            emit changed();
        });
    });
}

Performance::Busy Performance::busy(const QByteArray &stat)
{
    Busy b;
    const QList<QByteArray> parts = stat.left(stat.indexOf('\n')).simplified().split(' ');
    for (int i = 1; i < parts.size() && i <= 8; ++i) { // what guests use is in the first already
        const quint64 v = parts.at(i).toULongLong();
        b.all += v;
        if (i == 4 || i == 5) // idle, and waiting for a drive
            b.idle += v;
    }
    return b;
}

QVariantMap Performance::system(const QString &root, Busy *last)
{
    QVariantMap out;
    const Busy now = busy(contents(root + "/proc/stat"_L1));
    if (now.all > last->all && now.idle >= last->idle)
        out[u"cpu"_s] = qBound(0, qRound(100.0 * (1.0 - double(now.idle - last->idle) / double(now.all - last->all))), 100);
    *last = now;
    if (const int t = warmth(root + "/sys/class/hwmon"_L1, { u"coretemp"_s, u"k10temp"_s, u"zenpower"_s, u"cpu_thermal"_s }); t > 0)
        out[u"cpuTemp"_s] = t;

    double total = 0, free = 0;
    for (const QByteArray &line : contents(root + "/proc/meminfo"_L1).split('\n')) {
        const double v = line.mid(line.indexOf(':') + 1).simplified().split(' ').first().toDouble() * 1024 / gib;
        if (line.startsWith("MemTotal:"))
            total = v;
        else if (line.startsWith("MemAvailable:"))
            free = v;
    }
    if (total > 0) {
        out[u"memory"_s] = total - free;
        out[u"memoryTotal"_s] = total;
    }

    // AMD's driver has files. With two cards, the one with more memory is what games use.
    const QDir cards(root + "/sys/class/drm"_L1);
    double most = -1;
    for (const QString &c : cards.entryList({ u"card?"_s }, QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString at = cards.filePath(c) + "/device"_L1;
        bool ok = false;
        const int load = contents(at + "/gpu_busy_percent"_L1).trimmed().toInt(&ok);
        const double has = contents(at + "/mem_info_vram_total"_L1).trimmed().toDouble() / gib;
        if (!ok || has <= most)
            continue;
        most = has;
        out[u"gpu"_s] = qBound(0, load, 100);
        out[u"vram"_s] = contents(at + "/mem_info_vram_used"_L1).trimmed().toDouble() / gib;
        out[u"vramTotal"_s] = has;
        out.remove(u"gpuTemp"_s);
        if (const int t = warmth(at + "/hwmon"_L1, {}); t > 0)
            out[u"gpuTemp"_s] = t;
    }
    return out;
}

// ---- The frame rate

bool Performance::canMeasure() { return !QStandardPaths::findExecutable(u"mangohud"_s).isEmpty(); }
QString Performance::folder() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/pelihalli/fps"_L1; }

QStringList Performance::config(Shown shown)
{
    // With no_display it never begins a log by itself, so it's seen through instead
    QStringList c;
    if (shown == Nothing)
        c << u"no_display=0"_s << u"alpha=0"_s << u"background_alpha=0"_s << u"text_outline=0"_s;
    else if (shown == Number)
        // While it writes a log it draws a red dot at its right edge, which this puts off the screen
        c << u"no_display=0"_s << u"gpu_stats=0"_s << u"cpu_stats=0"_s << u"frametime=0"_s << u"frame_timing=0"_s
          << u"background_alpha=0"_s << u"width=8000"_s << u"table_columns=64"_s;
    return c << u"autostart_log=1"_s << u"log_interval=1000"_s << "output_folder="_L1 + folder();
}

Performance::Shown Performance::wanted() { return QSettings().value(u"overlayFpsShown"_s, false).toBool() ? Number : Nothing; }

QString Performance::forSteam()
{
    QDir().mkpath(folder()); // MangoHud doesn't make it
    return "MANGOHUD_CONFIG=\"read_cfg,"_L1 + config(wanted()).join(u',') + "\" mangohud %command%"_L1;
}

void Performance::clean()
{
    const QDateTime old = QDateTime::currentDateTime().addSecs(-60);
    for (const QFileInfo &f : QDir(folder()).entryInfoList({ u"*.csv"_s }, QDir::Files))
        if (f.lastModified() < old)
            QFile::remove(f.filePath());
}

// Every process that draws has a log of its own: a launcher, a window that shows for a moment, the
// game. Of those with a frame rate in them it's the one begun last, which their names end with.
QVariantMap Performance::latest(const QString &folder, int within)
{
    QVariantMap found;
    QString begun;
    for (const QFileInfo &f : QDir(folder).entryInfoList({ u"*.csv"_s }, QDir::Files, QDir::Time)) {
        if (f.lastModified().secsTo(QDateTime::currentDateTime()) > within)
            break;
        const QString when = f.completeBaseName().right(19); // 2026-12-29_03-10-27
        if (f.fileName().endsWith("_summary.csv"_L1) || (!found.isEmpty() && when <= begun))
            continue;
        QFile log(f.filePath());
        if (!log.open(QIODevice::ReadOnly))
            continue;
        constexpr qint64 enough = 16 * 1024; // a line is some 150 characters
        if (log.size() > enough) {
            log.seek(log.size() - enough);
            log.readLine();
        }
        const QVariantMap frames = Performance::frames(log.readAll());
        if (frames.isEmpty())
            continue;
        found = frames;
        begun = when;
    }
    return found;
}

// Those in a log's lines
static QList<double> rates(const QByteArray &log)
{
    QList<double> all;
    QList<QByteArray> lines = log.split('\n');
    lines.removeLast(); // empty, or not whole yet
    for (const QByteArray &line : std::as_const(lines)) {
        const QList<QByteArray> parts = line.split(',');
        bool fps = false, time = false;
        const double v = parts.value(0).toDouble(&fps);
        parts.value(1).toDouble(&time);
        // Not the names of the columns, nor when it stood still, as while its window is hidden
        if (parts.size() > 10 && fps && time && v >= 1)
            all << v;
    }
    return all;
}

// As in latest(), several processes may have written one. The game's is the longest.
QList<double> Performance::session(const QString &folder, qint64 from)
{
    QList<double> found;
    for (const QFileInfo &f : QDir(folder).entryInfoList({ u"*.csv"_s }, QDir::Files, QDir::Time)) {
        if (f.lastModified().toSecsSinceEpoch() < from)
            break;
        // One of another game, that was on already
        const QDateTime begun = QDateTime::fromString(f.completeBaseName().right(19), u"yyyy-MM-dd_HH-mm-ss"_s);
        if (f.fileName().endsWith("_summary.csv"_L1) || (begun.isValid() && begun.toSecsSinceEpoch() < from - 10))
            continue;
        if (const QList<double> all = rates(contents(f.filePath())); all.size() > found.size())
            found = all;
    }
    return found;
}

QVariantMap Performance::frames(const QByteArray &log)
{
    QList<double> all = rates(log);
    if (all.isEmpty())
        return {};
    all = all.mid(std::max<qsizetype>(0, all.size() - 60));
    double sum = 0;
    for (const double v : std::as_const(all))
        sum += v;
    return { { u"fps"_s, qRound(all.last()) }, { u"average"_s, qRound(sum / double(all.size())) }, { u"lowest"_s, qRound(*std::min_element(all.cbegin(), all.cend())) } };
}
