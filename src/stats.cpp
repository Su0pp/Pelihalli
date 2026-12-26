#include "stats.h"
#include "achievements.h"
#include "library.h"
#include "online.h"

#include <QDateTime>
#include <QLocale>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

using namespace Qt::StringLiterals;

QList<std::pair<QDate, qint64>> Stats::days(const Database::Played &s)
{
    const QDateTime from = QDateTime::fromSecsSinceEpoch(s.started), to = QDateTime::fromSecsSinceEpoch(std::max(s.seen, s.started));
    if (from.date() == to.date())
        return { { from.date(), s.seconds } };
    // The computer may have slept in between, so the time is spread evenly
    QList<std::pair<QDate, qint64>> out;
    const double all = from.secsTo(to);
    qint64 left = s.seconds;
    for (QDate d = from.date(); d <= to.date() && out.size() < 60; d = d.addDays(1)) {
        const QDateTime a = std::max(from, d.startOfDay()), b = std::min(to, d.addDays(1).startOfDay());
        const qint64 part = d == to.date() ? left : std::min(left, qint64(s.seconds * (a.secsTo(b) / all)));
        left -= part;
        if (part > 0)
            out << std::pair{ d, part };
    }
    return out;
}

QVariantMap Stats::of(const QString &range, int offset, int) const { return at(range, offset, QDate::currentDate()); }

QVariantMap Stats::at(const QString &range, int offset, const QDate &today) const
{
    const QLocale locale;
    const bool all = range == "all"_L1, day = range == "day"_L1, week = range == "week"_L1, year = range == "year"_L1;
    QDate from, to; // the day after the last one
    QString label;
    const auto dayName = [&](const QDate &d) {
        const qint64 ago = d.daysTo(today);
        return ago == 0 ? tr("Today") : ago == 1 ? tr("Yesterday") : locale.toString(d, d.year() == today.year() ? u"ddd d MMM"_s : u"ddd d MMM yyyy"_s);
    };
    if (day) {
        from = today.addDays(offset);
        to = from.addDays(1);
        label = dayName(from);
    } else if (week) {
        from = today.addDays(-((today.dayOfWeek() - locale.firstDayOfWeek() + 7) % 7) + 7 * offset);
        to = from.addDays(7);
        label = offset == 0 ? tr("This week") : offset == -1 ? tr("Last week") : locale.toString(from, u"d MMM"_s) + u" – "_s + locale.toString(to.addDays(-1), u"d MMM yyyy"_s);
    } else if (year) {
        from = QDate(today.year() + offset, 1, 1);
        to = from.addYears(1);
        label = QString::number(from.year());
    } else if (all) {
        from = QDate(1980, 1, 1);
        to = today.addDays(1);
        label = tr("All time");
    } else {
        from = QDate(today.year(), today.month(), 1).addMonths(offset);
        to = from.addMonths(1);
        label = locale.standaloneMonthName(from.month()) + (from.year() == today.year() ? QString() : u' ' + QString::number(from.year()));
        if (!label.isEmpty())
            label[0] = label[0].toUpper();
    }
    const QDate earlier = day ? from.addDays(-1) : week ? from.addDays(-7) : year ? from.addYears(-1) : from.addMonths(-1);
    const auto shown = [this](const QString &id) -> const Game * {
        const Game *g = m_games->find(id);
        return g && g->kind == "game"_L1 && !g->isLauncher() && !g->hidden ? g : nullptr;
    };

    QMap<QDate, qint64> byDay;
    QMap<QDate, QHash<QString, qint64>> dayGames;
    QList<double> hours(24);
    QVariantList sessions;
    const qint64 a = from.startOfDay().toSecsSinceEpoch(), b = to.startOfDay().toSecsSinceEpoch();
    QHash<QString, qint64> byGame, bySource;
    qint64 total = 0, before = 0, longest = 0, longestWhen = 0, first = 0;
    QString longestId;
    for (const Database::Played &s : m_db->played()) {
        const Game *g = shown(s.gameId);
        if (!g)
            continue;
        if (!first || s.started < first)
            first = s.started;
        qint64 inside = 0;
        for (const auto &[date, seconds] : days(s)) {
            if (date >= from && date < to) {
                byDay[date] += seconds;
                dayGames[date][m_games->lead(g->id)] += seconds;
                inside += seconds;
            } else if (!all && date >= earlier && date < from) {
                before += seconds;
            }
        }
        if (!inside)
            continue;
        if (day) {
            // The part of it that was on this day; by the hour it's spread evenly
            const qint64 begin = std::max(a, s.started), end = std::clamp(s.seen, begin + 1, std::max(b, begin + 1));
            for (qint64 t = begin; t < end;) {
                const QTime now = QDateTime::fromSecsSinceEpoch(t).time();
                const qint64 next = std::min(end, t + 3600 - (now.minute() * 60 + now.second()));
                hours[now.hour()] += double(next - t) / double(end - begin) * inside;
                t = next;
            }
            const Game *lead = m_games->find(m_games->lead(g->id));
            sessions << QVariantMap{ { u"id"_s, lead ? lead->id : g->id }, { u"name"_s, lead ? lead->name : g->name }, { u"from"_s, begin }, { u"to"_s, end }, { u"seconds"_s, inside } };
        }
        if (const qint64 one = day ? inside : s.seconds; one > longest) {
            longest = one;
            longestWhen = s.started;
            longestId = m_games->lead(g->id);
        }
        if (!all) {
            total += inside;
            byGame[m_games->lead(g->id)] += inside;
            bySource[g->source] += inside;
        }
    }
    if (all)
        for (const Game &g : m_games->games())
            if (g.playtime > 0 && shown(g.id)) {
                total += g.playtime;
                byGame[m_games->lead(g.id)] += g.playtime;
                bySource[g.source] += g.playtime;
            }

    int streak = 0, run = 0;
    QDate last;
    for (auto it = byDay.cbegin(); it != byDay.cend(); ++it) {
        run = last.isValid() && last.addDays(1) == it.key() ? run + 1 : 1;
        streak = std::max(streak, run);
        last = it.key();
    }

    QVariantList bars;
    if (day) {
        const int now = today == QDate::currentDate() ? QTime::currentTime().hour() : 23;
        for (int h = 0; h < 24; ++h)
            bars << QVariantMap{ { u"label"_s, QString::number(h) }, { u"tip"_s, locale.toString(QTime(h, 0), QLocale::ShortFormat) + u" – "_s + locale.toString(QTime((h + 1) % 24, 0), QLocale::ShortFormat) },
                                 { u"seconds"_s, qint64(std::llround(hours[h])) }, { u"now"_s, from == today && h == now }, { u"future"_s, from > today || (from == today && h > now) } };
    } else if (week || range == "month"_L1) {
        for (QDate d = from; d < to; d = d.addDays(1))
            bars << QVariantMap{ { u"label"_s, week ? locale.standaloneDayName(d.dayOfWeek(), QLocale::ShortFormat) : QString::number(d.day()) }, { u"tip"_s, locale.toString(d, u"ddd d MMM"_s) },
                                 { u"seconds"_s, byDay.value(d) }, { u"now"_s, d == today }, { u"future"_s, d > today }, { u"to"_s, u"day"_s }, { u"offset"_s, today.daysTo(d) } };
    } else {
        const QDate start = all ? QDate(today.year(), today.month(), 1).addMonths(-11) : from;
        for (int m = 0; m < 12; ++m) {
            const QDate a = start.addMonths(m), b = a.addMonths(1);
            qint64 sum = 0;
            for (auto it = byDay.lowerBound(a); it != byDay.cend() && it.key() < b; ++it)
                sum += it.value();
            bars << QVariantMap{ { u"label"_s, locale.standaloneMonthName(a.month(), QLocale::ShortFormat) }, { u"tip"_s, locale.standaloneMonthName(a.month()) + u' ' + QString::number(a.year()) },
                                 { u"seconds"_s, sum }, { u"now"_s, today >= a && today < b }, { u"future"_s, a > today },
                                 { u"to"_s, u"month"_s }, { u"offset"_s, (a.year() - today.year()) * 12 + a.month() - today.month() } };
        }
    }

    const auto sorted = [](const QHash<QString, qint64> &of) {
        QList<std::pair<QString, qint64>> out;
        for (auto it = of.cbegin(); it != of.cend(); ++it)
            out << std::pair{ it.key(), it.value() };
        std::sort(out.begin(), out.end(), [](const auto &a, const auto &b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
        return out;
    };
    QVariantList top, sources;
    for (const auto &[id, seconds] : sorted(byGame).mid(0, 10))
        if (const Game *g = m_games->find(id))
            top << QVariantMap{ { u"id"_s, id }, { u"name"_s, g->name }, { u"seconds"_s, seconds } };
    for (const auto &[source, seconds] : sorted(bySource))
        sources << QVariantMap{ { u"source"_s, source }, { u"seconds"_s, seconds } };
    QVariantList dayList;
    if (week || range == "month"_L1)
        for (auto it = byDay.cend(); it != byDay.cbegin();) {
            --it;
            QVariantList games;
            for (const auto &[id, seconds] : sorted(dayGames.value(it.key())))
                if (const Game *g = m_games->find(id))
                    games << QVariantMap{ { u"id"_s, id }, { u"name"_s, g->name }, { u"seconds"_s, seconds } };
            dayList << QVariantMap{ { u"offset"_s, today.daysTo(it.key()) }, { u"label"_s, dayName(it.key()) }, { u"seconds"_s, it.value() }, { u"games"_s, games } };
        }
    std::sort(sessions.begin(), sessions.end(), [](const QVariant &x, const QVariant &y) { return x.toMap().value(u"from"_s).toLongLong() < y.toMap().value(u"from"_s).toLongLong(); });
    QVariantMap best;
    if (const Game *g = m_games->find(longestId))
        best = { { u"id"_s, longestId }, { u"name"_s, g->name }, { u"seconds"_s, longest }, { u"when"_s, longestWhen } };
    return { { u"label"_s, label }, { u"seconds"_s, total }, { u"before"_s, before }, { u"games"_s, byGame.size() }, { u"days"_s, byDay.size() }, { u"streak"_s, streak },
             { u"longest"_s, best }, { u"bars"_s, bars }, { u"top"_s, top }, { u"sources"_s, sources }, { u"since"_s, first },
             { u"dayList"_s, dayList }, { u"sessions"_s, sessions },
             { u"first"_s, first == 0 || QDateTime::fromSecsSinceEpoch(first).date() >= from } }; // nothing before this one
}

QVariantMap Stats::year(int year, int) const { return lookBack(year, QDate::currentDate()); }

QVariantMap Stats::lookBack(int year, const QDate &today) const
{
    const QLocale locale;
    QVariantMap out = at(u"year"_s, year - today.year(), today);
    const QDate from(year, 1, 1), to = from.addYears(1);
    const qint64 a = from.startOfDay().toSecsSinceEpoch(), b = to.startOfDay().toSecsSinceEpoch();
    const auto shown = [this](const QString &id) -> const Game * {
        const Game *g = m_games->find(id);
        return g && g->kind == "game"_L1 && !g->isLauncher() && !g->hidden ? g : nullptr;
    };
    struct One { qint64 seconds = 0; int achievements = 0; };
    QHash<QString, One> games;
    QSet<int> years;
    QList<qint64> hours(24), weekdays(8);
    const auto note = [&years](qint64 when) {
        if (when > 0)
            years << QDateTime::fromSecsSinceEpoch(when).date().year();
    };

    for (const Database::Played &s : m_db->played()) {
        const Game *g = shown(s.gameId);
        if (!g)
            continue;
        note(s.started);
        for (const auto &[day, seconds] : days(s))
            if (day >= from && day < to) {
                games[m_games->lead(g->id)].seconds += seconds;
                weekdays[day.dayOfWeek()] += seconds;
            }
        // By the hour, spread evenly over the time it was open
        const qint64 end = std::max(s.seen, s.started + 1);
        for (qint64 t = s.started; t < end;) {
            const QDateTime now = QDateTime::fromSecsSinceEpoch(t);
            const qint64 next = std::min(end, t + 3600 - (now.time().minute() * 60 + now.time().second()));
            if (t >= a && t < b)
                hours[now.time().hour()] += qint64(double(next - t) / double(end - s.started) * s.seconds);
            t = next;
        }
    }
    for (const Game &g : m_games->games())
        if (g.lastPlayed > 0 && shown(g.id)) {
            note(g.lastPlayed);
            if (g.lastPlayed >= a && g.lastPlayed < b)
                games[m_games->lead(g.id)]; // when it was played before that isn't known
        }

    QList<int> byMonth(13);
    QVariantMap rarest;
    double best = 101;
    int achievements = 0;
    for (const Achievements::Earned &e : m_achievements->earned(1, std::numeric_limits<qint64>::max())) {
        const Game *g = shown(e.id);
        if (!g)
            continue;
        note(e.item.when);
        if (e.item.when < a || e.item.when >= b)
            continue;
        ++achievements;
        ++byMonth[QDateTime::fromSecsSinceEpoch(e.item.when).date().month()];
        ++games[m_games->lead(e.id)].achievements;
        if (e.item.rarity > 0 && e.item.rarity < best) {
            best = e.item.rarity;
            rarest = { { u"id"_s, m_games->lead(e.id) }, { u"game"_s, g->name }, { u"name"_s, e.item.name }, { u"icon"_s, e.item.icon }, { u"rarity"_s, e.item.rarity }, { u"when"_s, e.item.when } };
        }
    }
    QVariantList complete;
    const QHash<QString, qint64> all = m_achievements->completed(a, b);
    for (auto it = all.cbegin(); it != all.cend(); ++it)
        if (const Game *g = shown(it.key()))
            complete << QVariantMap{ { u"id"_s, m_games->lead(g->id) }, { u"name"_s, g->name }, { u"when"_s, it.value() } };
    std::sort(complete.begin(), complete.end(), [](const QVariant &x, const QVariant &y) { return x.toMap().value(u"when"_s).toLongLong() < y.toMap().value(u"when"_s).toLongLong(); });

    QVariantList months;
    const QVariantList bars = out.value(u"bars"_s).toList();
    QVariantMap busiest;
    const bool timed = out.value(u"seconds"_s).toLongLong() > 0;
    for (int m = 1; m <= 12; ++m) {
        const QVariantMap month{ { u"label"_s, locale.standaloneMonthName(m, QLocale::ShortFormat) }, { u"name"_s, locale.standaloneMonthName(m) }, { u"seconds"_s, bars.value(m - 1).toMap().value(u"seconds"_s) },
                                 { u"achievements"_s, byMonth.at(m) }, { u"future"_s, QDate(year, m, 1) > today } };
        months << month;
        const QString by = timed ? u"seconds"_s : u"achievements"_s;
        if (month.value(by).toLongLong() > busiest.value(by).toLongLong())
            busiest = month;
    }

    QList<std::pair<QString, One>> order;
    QHash<QString, double> tags;
    double weight = 0;
    for (auto it = games.cbegin(); it != games.cend(); ++it) {
        order << std::pair{ it.key(), it.value() };
        // By time where it's known, and otherwise every game counts the same
        const double w = timed ? double(it->seconds) : 1;
        const QStringList of = m_online->tags(it.key()).mid(0, 3);
        for (const QString &t : of)
            tags[t] += w;
        if (!of.isEmpty())
            weight += w;
    }
    std::sort(order.begin(), order.end(), [](const auto &x, const auto &y) {
        return std::tuple(-x.second.seconds, -x.second.achievements, x.first) < std::tuple(-y.second.seconds, -y.second.achievements, y.first);
    });
    QVariantList list;
    for (const auto &[id, one] : std::as_const(order))
        if (const Game *g = m_games->find(id); g && list.size() < 10)
            list << QVariantMap{ { u"id"_s, id }, { u"name"_s, g->name }, { u"seconds"_s, one.seconds }, { u"achievements"_s, one.achievements } };
    QList<std::pair<double, QString>> kinds;
    for (auto it = tags.cbegin(); it != tags.cend(); ++it)
        kinds << std::pair{ -it.value(), it.key() };
    std::sort(kinds.begin(), kinds.end());
    QVariantList kindList;
    for (const auto &[w, name] : std::as_const(kinds).first(std::min<qsizetype>(5, kinds.size())))
        if (weight > 0 && w < 0)
            kindList << QVariantMap{ { u"name"_s, name }, { u"part"_s, -w / weight } };
    QVariantList hourList;
    for (const qint64 h : std::as_const(hours))
        hourList << h;
    const auto day = std::max_element(weekdays.cbegin(), weekdays.cend());
    years << today.year();
    QList<int> known(years.cbegin(), years.cend());
    std::sort(known.begin(), known.end());
    QVariantList yearList;
    for (const int y : std::as_const(known))
        yearList << y;
    const qint64 since = out.value(u"since"_s).toLongLong();

    out.insert(u"year"_s, year);
    out.insert(u"years"_s, yearList);
    out.insert(u"played"_s, games.size());
    out.insert(u"achievements"_s, achievements);
    out.insert(u"rarest"_s, rarest);
    out.insert(u"complete"_s, complete);
    out.insert(u"months"_s, months);
    out.insert(u"busiest"_s, busiest);
    out.insert(u"hours"_s, hourList);
    out.insert(u"weekday"_s, *day > 0 ? locale.standaloneDayName(int(day - weekdays.cbegin())) : QString());
    out.insert(u"tags"_s, kindList);
    out.insert(u"games"_s, list);
    out.insert(u"begin"_s, since > a && since < b ? since : 0);
    return out;
}
