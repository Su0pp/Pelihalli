#include "pace.h"

#include "relay.h"

#include <QSettings>

using namespace Qt::StringLiterals;

Pace::Pace(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(2000);
    connect(&m_timer, &QTimer::timeout, this, &Pace::look);
}

bool Pace::within(int hour, int from, int to)
{
    return from == to || (from < to ? hour >= from && hour < to : hour >= from || hour < to);
}

Pace::Now Pace::work(const Rules &r, const QString &game, const QDateTime &time, bool paused, const QString &anyway)
{
    Now now;
    now.game = game;
    now.limit = r.limit * 1024;
    if (!game.isEmpty() && r.play > 0 && (!r.limit || r.play < r.limit)) {
        now.limit = r.play * 1024;
        now.slowed = true;
    }
    if (r.hours && !within(time.time().hour(), r.from, r.to)) {
        QDateTime at(time.date(), QTime(r.from, 0));
        if (at <= time)
            at = QDateTime(time.date().addDays(1), QTime(r.from, 0));
        now.begins = at.toSecsSinceEpoch();
    }
    if (paused)
        now.held = u"paused"_s;
    else if (!game.isEmpty() && r.play < 0 && anyway != "playing:"_L1 + game)
        now.held = u"playing"_s;
    else if (now.begins && anyway != "hours"_L1)
        now.held = u"hours"_s;
    return now;
}

void Pace::watch(bool on)
{
    if (on == m_timer.isActive())
        return;
    if (!on) {
        m_timer.stop();
        return;
    }
    m_timer.start();
    look();
}

void Pace::pause()
{
    m_paused = true;
    m_anyway.clear();
    look();
}

void Pace::goOn()
{
    m_paused = false;
    look();
    if (m_now.held == "playing"_L1)
        m_anyway = "playing:"_L1 + m_now.game;
    else if (m_now.held == "hours"_L1)
        m_anyway = u"hours"_s;
    look();
}

void Pace::look()
{
    const QSettings s; // as settings.h has them
    const auto number = [&s](const char *key, int otherwise, int least, int most) { return std::clamp(s.value(QLatin1String(key), otherwise).toInt(), least, most); };
    constexpr int fastest = 10 * 1024 * 1024;
    const Rules rules{ number("downloadLimit", 0, 0, fastest), number("downloadPlaying", 0, -1, fastest), s.value(u"downloadHours"_s, false).toBool(), number("downloadFrom", 1, 0, 23), number("downloadTo", 7, 0, 23) };
    const QString game = playing ? playing() : QString();
    const QDateTime time = QDateTime::currentDateTime();
    // Waving it through ends with what it was for
    if ((m_anyway == "hours"_L1 && !work(rules, game, time, false, {}).begins) || (m_anyway.startsWith("playing:"_L1) && m_anyway != "playing:"_L1 + game))
        m_anyway.clear();
    Relay::self().setUsed(rules.limit > 0 || rules.play > 0);
    const Now now = work(rules, game, time, m_paused, m_anyway);
    Relay::self().setLimit(now.limit);
    const bool other = !(now == m_now);
    m_now = now;
    if (other)
        emit changed();
}
