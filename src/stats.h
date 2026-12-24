#pragma once

#include "database.h"

#include <QDate>
#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

class GameModel;

// What was played when. Weeks, months and years come from the sessions Pelihalli saw; "all" uses
// the games' playtimes, which for Steam's go back further.
class Stats : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
public:
    Stats(const Database *db, const GameModel *games, QObject *parent = nullptr) : QObject(parent), m_db(db), m_games(games) {}

    // `range` is "week", "month", "year" or "all"; `offset` 0 is the current one, -1 the one before.
    // { label, seconds, before, games, days, streak, longest: { id, name, seconds, when }, since, first,
    //   bars: [{ label, tip, seconds, now }], top: [{ id, name, seconds }], sources: [{ source, seconds }] }
    Q_INVOKABLE QVariantMap of(const QString &range, int offset, int revision = 0) const;

    // Public for the tests
    QVariantMap at(const QString &range, int offset, const QDate &today) const;
    // The seconds of a session on each day it touched
    static QList<std::pair<QDate, qint64>> days(const Database::Played &session);

private:
    const Database *m_db;
    const GameModel *m_games;
};
