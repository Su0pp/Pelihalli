#pragma once

#include "database.h"

#include <QDate>
#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

class Achievements;
class GameModel;
class Online;

// What was played when. Weeks, months and years come from the sessions Pelihalli saw; "all" uses
// the games' playtimes, which for Steam's go back further.
class Stats : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
public:
    Stats(const Database *db, const GameModel *games, const Achievements *achievements, const Online *online, QObject *parent = nullptr)
        : QObject(parent), m_db(db), m_games(games), m_achievements(achievements), m_online(online) {}

    // `range` is "day", "week", "month", "year" or "all"; `offset` 0 is the current one, -1 the one before.
    // { label, seconds, before, games, days, streak, longest: { id, name, seconds, when }, since, first,
    //   bars: [{ label, tip, seconds, now, to, offset }], where the bar's own day or month is at(to, offset),
    //   dayList: [{ offset, label, seconds, games: [{ id, name, seconds }] }] of a week or month, the latest first,
    //   sessions: [{ id, name, from, to, seconds }] of a day, top: [{ id, name, seconds }], sources: [{ source, seconds }] }
    Q_INVOKABLE QVariantMap of(const QString &range, int offset, int revision = 0) const;

    // A year to look back on. Hours only go back to when Pelihalli came along, but achievements know
    // their day, and games when they were last played, so there's something for earlier years too.
    // What of("year") has, and { year, years: [with something in them], played: how many games,
    //   achievements, rarest: { id, game, name, icon, rarity }, complete: [{ id, name, when }],
    //   months: [{ label, seconds, achievements }], busiest: { label, seconds, achievements },
    //   hours: [24 × seconds], weekday, tags: [{ name, part }], games: [{ id, name, seconds, achievements }],
    //   begin: when the hours start inside of this year, or 0 }
    Q_INVOKABLE QVariantMap year(int year, int revision = 0) const;

    // Public for the tests
    QVariantMap lookBack(int year, const QDate &today) const;
    QVariantMap at(const QString &range, int offset, const QDate &today) const;
    // The seconds of a session on each day it touched
    static QList<std::pair<QDate, qint64>> days(const Database::Played &session);

private:
    const Database *m_db;
    const GameModel *m_games;
    const Achievements *m_achievements;
    const Online *m_online;
};
