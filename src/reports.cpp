#include "reports.h"

#include "performance.h"
#include "processes.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

constexpr int every = 5000;        // ms between looks
constexpr qint64 shortest = 60;    // seconds a session needs for a report
constexpr int kept = 50;           // reports for each game

Reports::Reports(Database *db, QObject *parent) : QObject(parent), m_db(db), m_on(QSettings().value(u"sessionReports"_s, true).toBool())
{
    m_pool.setMaxThreadCount(1);
    m_timer.setInterval(every);
    connect(&m_timer, &QTimer::timeout, this, &Reports::look);
}

Reports::~Reports() { m_pool.waitForDone(); }

void Reports::setOn(bool on)
{
    if (on == m_on)
        return;
    m_on = on;
    QSettings().setValue(u"sessionReports"_s, on);
    if (!on) {
        m_records.clear();
        m_timer.stop();
    }
    emit changed();
}

// ---- Numbers

void Reports::Series::add(double v)
{
    m_sum += v;
    m_highest = m_count ? std::max(m_highest, v) : v;
    ++m_count;
    m_part += v;
    if (++m_parts < m_each)
        return;
    m_points << m_part / double(m_parts);
    m_part = 0;
    m_parts = 0;
    if (m_points.size() < most)
        return;
    // Full: every two become one, and each stands for twice as long from here on
    QList<double> half;
    for (qsizetype i = 0; i + 1 < m_points.size(); i += 2)
        half << (m_points.at(i) + m_points.at(i + 1)) / 2;
    m_points = half;
    m_each *= 2;
}

QList<double> Reports::Series::points() const
{
    QList<double> out = m_points;
    if (m_parts > 0)
        out << m_part / double(m_parts);
    return out;
}

double Reports::low(QList<double> fps)
{
    if (fps.isEmpty())
        return 0;
    const qsizetype n = std::max<qsizetype>(1, fps.size() / 100);
    std::partial_sort(fps.begin(), fps.begin() + n, fps.end());
    double sum = 0;
    for (qsizetype i = 0; i < n; ++i)
        sum += fps.at(i);
    return sum / double(n);
}

// ---- While a game runs

void Reports::follow(const QHash<QString, Running> &games)
{
    for (auto it = m_records.begin(); it != m_records.end();) {
        const auto now = games.constFind(it.key());
        if (now != games.cend() && now->token == it->now.token) {
            it->now.seconds = now->seconds;
            it->now.pids = now->pids;
            ++it;
            continue;
        }
        const QString id = it.key();
        const Record done = *it;
        it = m_records.erase(it);
        finish(id, done);
    }
    if (m_on)
        for (auto it = games.cbegin(); it != games.cend(); ++it)
            if (!m_records.contains(it.key()))
                m_records.insert(it.key(), Record{ *it, {} });
    if (m_records.isEmpty()) {
        m_timer.stop();
    } else if (!m_timer.isActive()) {
        m_all = 0; // how busy it was before doesn't count
        m_timer.start();
    }
}

void Reports::look()
{
    if (m_records.isEmpty() || m_pool.activeThreadCount())
        return;
    // A game goes through a few programs until it's itself, so it's looked at a few times
    QList<std::pair<QString, Running>> early;
    for (auto it = m_records.cbegin(); it != m_records.cend(); ++it)
        if (it->setup.isEmpty() || it->now.seconds < 90)
            early.append({ it.key(), it->now });
    m_pool.start([this, early, all = m_all, idle = m_idle] {
        QHash<QString, QVariantMap> setups;
        for (const auto &[id, game] : early)
            if (const QVariantMap s = setupOf(game); !s.isEmpty())
                setups.insert(id, s);
        Performance::Busy last{ all, idle };
        QVariantMap found = Performance::system(QString(), &last);
        if (all == 0)
            found.remove(u"cpu"_s); // that would be since the computer was started
        found.insert(Performance::nvidia());
        QMetaObject::invokeMethod(this, [this, found, last, setups] {
            for (auto it = setups.cbegin(); it != setups.cend(); ++it)
                if (const auto r = m_records.find(it.key()); r != m_records.end())
                    r->setup = *it;
            m_all = last.all;
            m_idle = last.idle;
            for (Record &r : m_records) {
                for (const QString &key : { u"cpu"_s, u"cpuTemp"_s, u"gpu"_s, u"gpuTemp"_s, u"memory"_s, u"vram"_s })
                    if (found.contains(key))
                        r.series[key].add(found.value(key).toDouble());
                r.memoryTotal = found.value(u"memoryTotal"_s, r.memoryTotal).toDouble();
                r.vramTotal = found.value(u"vramTotal"_s, r.vramTotal).toDouble();
            }
        });
    });
}

static double rounded(double v, int digits)
{
    const double p = std::pow(10.0, digits);
    return std::round(v * p) / p;
}

void Reports::finish(const QString &id, const Record &r)
{
    if (r.now.seconds < shortest)
        return;
    // MangoHud's file of a long session has megabytes
    m_pool.start([this, id, r] {
        const QList<double> fps = Performance::session(Performance::folder(), r.now.started);
        QJsonObject o, points;
        const auto line = [](const QList<double> &values, int digits) {
            QJsonArray a;
            for (const double v : values)
                a << rounded(v, digits);
            return a;
        };
        for (auto it = r.series.cbegin(); it != r.series.cend(); ++it) {
            const bool average = it.key() == "cpu"_L1 || it.key() == "gpu"_L1;
            o.insert(it.key(), rounded(average ? it->average() : it->highest(), it.key() == "memory"_L1 || it.key() == "vram"_L1 ? 1 : 0));
            if (it.key().endsWith("Temp"_L1))
                points.insert(it.key(), line(it->points(), 0));
        }
        if (o.contains("memory"_L1))
            o.insert(u"memoryTotal"_s, rounded(r.memoryTotal, 1));
        if (o.contains("vram"_L1))
            o.insert(u"vramTotal"_s, rounded(r.vramTotal, 1));
        if (fps.size() >= 10) {
            Series s;
            for (const double v : fps)
                s.add(v);
            o.insert(u"fps"_s, rounded(s.average(), 0));
            o.insert(u"low"_s, rounded(low(fps), 0));
            points.insert(u"fps"_s, line(s.points(), 1));
        }
        if (o.isEmpty())
            return;
        o.insert(u"points"_s, points);
        if (!r.setup.isEmpty())
            o.insert(u"setup"_s, QJsonObject::fromVariantMap(r.setup));
        QMetaObject::invokeMethod(this, [this, id, r, o] {
            m_db->saveReport({ r.now.token, id, r.now.started, r.now.seconds, QJsonDocument(o).toJson(QJsonDocument::Compact) }, kept);
            ++m_revision;
            emit changed();
            QVariantMap m = o.toVariantMap();
            m.insert(u"seconds"_s, r.now.seconds);
            emit made(id, m);
        });
    });
}

// ---- What it ran with

static QString firstOf(const QHash<QString, QString> &env, std::initializer_list<QLatin1StringView> names)
{
    for (const QLatin1StringView n : names)
        if (const QString v = env.value(n); !v.isEmpty())
            return v;
    return {};
}

QVariantMap Reports::setupOf(const Running &game, const QString &proc)
{
    QHash<QString, QString> env;
    for (const qint64 pid : game.pids) {
        QFile f(u"%1/%2/environ"_s.arg(proc).arg(pid));
        if (!f.open(QIODevice::ReadOnly))
            continue;
        for (const QByteArray &entry : f.readAll().split('\0'))
            if (const qsizetype is = entry.indexOf('='); is > 0 && is + 1 < entry.size())
                env.insert(QString::fromUtf8(entry.first(is)), QString::fromUtf8(entry.mid(is + 1)));
    }
    if (env.isEmpty())
        return {};
    QString by = game.by;
    QStringList with;
    for (QString dir : env.value(u"STEAM_COMPAT_TOOL_PATHS"_s).split(u':', Qt::SkipEmptyParts) + QStringList{ env.value(u"PROTONPATH"_s) }) {
        while (dir.endsWith(u'/'))
            dir.chop(1);
        const QString name = dir.section(u'/', -1);
        if (!by.isEmpty() || name.isEmpty() || name.startsWith("SteamLinuxRuntime"_L1) || name.startsWith("steamrt"_L1))
            continue;
        // Experimental stays the same folder from one version to the next
        QFile f(dir + "/version"_L1);
        QString version = f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(200)).trimmed().section(u' ', -1) : QString();
        static const QRegularExpression kind(u"^(proton|experimental|hotfix)-"_s, QRegularExpression::CaseInsensitiveOption);
        version.remove(kind);
        by = version.isEmpty() || name.contains(version) ? name : name + " ("_L1 + version + u')';
    }
    if (env.value(u"LD_PRELOAD"_s).contains("libgamemode"_L1))
        with << u"GameMode"_s;
    QList<qint64> above;
    for (const qint64 pid : game.pids)
        above << pid << Processes::ancestors(pid, proc);
    for (const qint64 pid : std::as_const(above)) {
        QFile f(u"%1/%2/cmdline"_s.arg(proc).arg(pid));
        const QStringList line = f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).split(u'\0') : QStringList();
        if (line.isEmpty() || !line.first().section(u'/', -1).startsWith("gamescope"_L1) || line.first().endsWith("reaper"_L1))
            continue;
        const QStringList own = line.mid(0, line.indexOf("--"_L1));
        const auto after = [&own](const QString &option) { const qsizetype i = own.indexOf(option); return i > 0 ? own.value(i + 1) : QString(); };
        QString text = u"Gamescope"_s;
        if (const QString w = after(u"-w"_s), h = after(u"-h"_s); !w.isEmpty() && !h.isEmpty())
            text += u' ' + w + u" × "_s + h;
        if (const QString how = after(u"-F"_s); !how.isEmpty())
            text += u' ' + how.toUpper();
        with << text;
        break;
    }
    static const QRegularExpression capped(u"(?:^|,)fps_limit=(\\d+)"_s);
    QString limit = capped.match(env.value(u"MANGOHUD_CONFIG"_s)).captured(1);
    if (limit.isEmpty())
        limit = firstOf(env, { "DXVK_FRAME_RATE"_L1, "VKD3D_FRAME_RATE"_L1 });
    if (limit.toInt() > 0)
        with << tr("Limit of %1 fps").arg(limit);
    // Switches that people set themselves. Proton sets many others, which go with its version
    static const QRegularExpression switches(u"^(PROTON_(?!LOG|VERB|DLL|CRASH|DUMP|REMOTE|WAIT|VERSION)\\w+|WINE_FULLSCREEN_FSR\\w*|DXVK_(ASYNC|GPLASYNC\\w*|CONFIG|HDR)|VKD3D_CONFIG|RADV_PERFTEST|__GL_THREADED_OPTIMIZATIONS|mesa_glthread|MESA_LOADER_DRIVER_OVERRIDE)$"_s);
    QStringList set;
    for (auto it = env.cbegin(); it != env.cend(); ++it)
        if (switches.match(it.key()).hasMatch() && !it->contains(u'/') && it->size() < 60)
            set << it.key() + u'=' + *it;
    set.sort();
    with << set;
    if (game.screen.isValid())
        with << tr("Screen at %1 × %2").arg(game.screen.width()).arg(game.screen.height());
    return { { u"by"_s, by }, { u"with"_s, with }, { u"measured"_s, env.value(u"MANGOHUD_CONFIG"_s).contains("output_folder="_L1) } };
}

QVariantMap Reports::compare(const QString &id, int revision) const { return compared(of(id, revision)); }

QVariantMap Reports::compared(const QVariantList &reports)
{
    struct Setup { QString by; QStringList with; int sessions = 0; double seconds = 0, fps = 0, low = 0, gpuTemp = 0, warm = 0; };
    QList<Setup> all;
    for (const QVariant &v : reports) {
        const QVariantMap r = v.toMap(), s = r.value(u"setup"_s).toMap();
        if (s.isEmpty() || !r.contains(u"fps"_s))
            continue;
        const QString by = s.value(u"by"_s).toString();
        const QStringList with = s.value(u"with"_s).toStringList();
        auto it = std::find_if(all.begin(), all.end(), [&](const Setup &o) { return o.by == by && o.with == with; });
        if (it == all.end())
            it = all.insert(all.end(), Setup{ by, with });
        // A long session says more than a short one
        const double n = r.value(u"seconds"_s).toDouble();
        ++it->sessions;
        it->seconds += n;
        it->fps += n * r.value(u"fps"_s).toDouble();
        it->low += n * r.value(u"low"_s).toDouble();
        if (r.contains(u"gpuTemp"_s)) {
            it->gpuTemp += n * r.value(u"gpuTemp"_s).toDouble();
            it->warm += n;
        }
    }
    for (Setup &s : all) {
        s.fps /= std::max(1.0, s.seconds);
        s.low /= std::max(1.0, s.seconds);
        s.gpuTemp = s.warm > 0 ? s.gpuTemp / s.warm : 0;
    }
    // The average counts, unless a limit or the screen makes that the same: then the slow moments do
    const auto score = [&all] {
        double least = 1e9, most = 0;
        for (const Setup &s : std::as_const(all)) {
            least = std::min(least, s.fps);
            most = std::max(most, s.fps);
        }
        return least > most * 0.95 ? &Setup::low : &Setup::fps;
    }();
    std::stable_sort(all.begin(), all.end(), [score](const Setup &a, const Setup &b) { return a.*score > b.*score; });
    QString verdict;
    if (all.size() > 1)
        verdict = all.at(0).*score > all.at(1).*score * 1.05 ? u"best"_s : u"same"_s;
    // What they all have isn't a difference
    QStringList common = all.size() > 1 ? all.first().with : QStringList();
    for (const Setup &s : std::as_const(all))
        common.removeIf([&s](const QString &w) { return !s.with.contains(w); });
    QVariantList out;
    for (const Setup &s : std::as_const(all)) {
        QStringList with = s.with;
        with.removeIf([&common](const QString &w) { return common.contains(w); });
        QVariantMap m{ { u"by"_s, s.by }, { u"with"_s, with }, { u"sessions"_s, s.sessions }, { u"seconds"_s, qint64(s.seconds) }, { u"fps"_s, rounded(s.fps, 0) }, { u"low"_s, rounded(s.low, 0) } };
        if (s.warm > 0)
            m.insert(u"gpuTemp"_s, rounded(s.gpuTemp, 0));
        out << m;
    }
    return { { u"verdict"_s, verdict }, { u"common"_s, common }, { u"setups"_s, out } };
}

// ---- Afterwards

QVariantList Reports::of(const QString &id, int) const
{
    QVariantList out;
    for (const Database::Report &r : m_db->reports(id)) {
        QVariantMap m = QJsonDocument::fromJson(r.json).object().toVariantMap();
        m.insert(u"token"_s, r.token);
        m.insert(u"started"_s, r.started);
        m.insert(u"seconds"_s, r.seconds);
        out << m;
    }
    return out;
}

void Reports::remove(const QString &, const QString &token)
{
    m_db->removeReport(token);
    ++m_revision;
    emit changed();
}
