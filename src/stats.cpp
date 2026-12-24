#include "stats.h"
#include "library.h"

#include <QDateTime>
#include <QLocale>
#include <QSet>

#include <algorithm>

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
    const bool all = range == "all"_L1, week = range == "week"_L1, year = range == "year"_L1;
    QDate from, to; // the day after the last one
    QString label;
    if (week) {
        from = today.addDays(-((today.dayOfWeek() - locale.firstDayOfWeek() + 7) % 7) + 7 * offset);
        to = from.addDays(7);
        label = offset == 0 ? tr("This week") : offset == -1 ? tr("Last week") : locale.toString(from, u"d MMM"_s) + " – "_L1 + locale.toString(to.addDays(-1), u"d MMM yyyy"_s);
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
    const QDate earlier = week ? from.addDays(-7) : year ? from.addYears(-1) : from.addMonths(-1);
    const auto shown = [this](const QString &id) -> const Game * {
        const Game *g = m_games->find(id);
        return g && g->kind == "game"_L1 && !g->isLauncher() && !g->hidden ? g : nullptr;
    };

    QMap<QDate, qint64> byDay;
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
        for (const auto &[day, seconds] : days(s)) {
            if (day >= from && day < to) {
                byDay[day] += seconds;
                inside += seconds;
            } else if (!all && day >= earlier && day < from) {
                before += seconds;
            }
        }
        if (!inside)
            continue;
        if (s.seconds > longest) {
            longest = s.seconds;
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
    if (week || range == "month"_L1) {
        for (QDate d = from; d < to; d = d.addDays(1))
            bars << QVariantMap{ { u"label"_s, week ? locale.standaloneDayName(d.dayOfWeek(), QLocale::ShortFormat) : QString::number(d.day()) }, { u"tip"_s, locale.toString(d, u"ddd d MMM"_s) },
                                 { u"seconds"_s, byDay.value(d) }, { u"now"_s, d == today }, { u"future"_s, d > today } };
    } else {
        const QDate start = all ? QDate(today.year(), today.month(), 1).addMonths(-11) : from;
        for (int m = 0; m < 12; ++m) {
            const QDate a = start.addMonths(m), b = a.addMonths(1);
            qint64 sum = 0;
            for (auto it = byDay.lowerBound(a); it != byDay.cend() && it.key() < b; ++it)
                sum += it.value();
            bars << QVariantMap{ { u"label"_s, locale.standaloneMonthName(a.month(), QLocale::ShortFormat) }, { u"tip"_s, locale.standaloneMonthName(a.month()) + u' ' + QString::number(a.year()) },
                                 { u"seconds"_s, sum }, { u"now"_s, today >= a && today < b }, { u"future"_s, a > today } };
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
    QVariantMap best;
    if (const Game *g = m_games->find(longestId))
        best = { { u"id"_s, longestId }, { u"name"_s, g->name }, { u"seconds"_s, longest }, { u"when"_s, longestWhen } };
    return { { u"label"_s, label }, { u"seconds"_s, total }, { u"before"_s, before }, { u"games"_s, byGame.size() }, { u"days"_s, byDay.size() }, { u"streak"_s, streak },
             { u"longest"_s, best }, { u"bars"_s, bars }, { u"top"_s, top }, { u"sources"_s, sources }, { u"since"_s, first },
             { u"first"_s, first == 0 || QDateTime::fromSecsSinceEpoch(first).date() >= from } }; // nothing before this one
}
