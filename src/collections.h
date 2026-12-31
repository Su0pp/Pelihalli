#pragma once

#include "database.h"

#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

class GameModel;
class Online;
struct Game;

// The user's own groups of games. One either holds the games put in it, or has a rule and
// fills itself:
//   { tags: ["RPG", …]        any of them
//     source: "gog"           has a copy from there
//     played: "never" | "little" | "yes"     never, under two hours, at all
//     installed: true | false
//     length: "short" | "medium" | "long" | "huge"     how long it takes, by Beats::length
//     status: "next" | "playing" | "finished" | "dropped"   where the user is with it }
//
// Besides them there are four fixed ones for the backlog, with the ids "status:next" and so on.
class Collections : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    // [{ id, name, auto, rule }]
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
public:
    Collections(Database *db, const GameModel *games, const Online *online, QObject *parent = nullptr);
    void load();

    QVariantList list() const;
    // The games in it, for GameFilter::within. `revision` makes a binding follow the library.
    Q_INVOKABLE QStringList games(const QString &id, int revision = 0) const;
    // { count, covers: the pictures of the first few, name of each }, as the page shows it
    Q_INVOKABLE QVariantMap summary(const QString &id, int revision = 0) const;
    Q_INVOKABLE int countFor(const QVariantMap &rule) const;
    // One that fits, by chance, but not `last`. Finished and dropped ones only when the rule asks.
    Q_INVOKABLE QString surprise(const QVariantMap &rule, const QString &last = {}) const;
    Q_INVOKABLE bool has(const QString &id, const QString &game) const;

    // An empty rule makes one to fill by hand. Returns its id, or "" without a name.
    Q_INVOKABLE QString create(const QString &name, const QVariantMap &rule = {});
    Q_INVOKABLE void edit(const QString &id, const QString &name, const QVariantMap &rule);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void put(const QString &id, const QStringList &games, bool in);
    // Among the others, a place earlier or later
    Q_INVOKABLE void move(const QString &id, int by);

    // The tags in the library, most common first: [{ name, count }]
    Q_INVOKABLE QVariantList tags() const;

    // Steam's collections that hold games from this library: [{ key, name, games }]. Its dynamic
    // ones only count the games put in by hand. `root` is Steam's folder, `account` the one there.
    Q_INVOKABLE QVariantList inSteam(const QString &root, const QString &account) const;
    // Copies them here; one that was copied before gets what's new in it. How many there were.
    Q_INVOKABLE int takeFromSteam(const QString &root, const QString &account);

signals:
    void changed();
    void message(const QString &text);
    void failed(const QString &text);

private:
    bool matches(const Game &lead, const QStringList &copies, const QVariantMap &rule) const;
    QStringList leads(const Database::Collection &c) const;
    void save(qsizetype i);
    qsizetype at(const QString &id) const;
    Database::Collection find(const QString &id) const;

    Database *m_db;
    const GameModel *m_games;
    const Online *m_online;
    QList<Database::Collection> m_list;
};
