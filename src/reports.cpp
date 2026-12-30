#include "reports.h"

#include "performance.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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
    m_pool.start([this, all = m_all, idle = m_idle] {
        Performance::Busy last{ all, idle };
        QVariantMap found = Performance::system(QString(), &last);
        if (all == 0)
            found.remove(u"cpu"_s); // that would be since the computer was started
        found.insert(Performance::nvidia());
        QMetaObject::invokeMethod(this, [this, found, last] {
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
