#pragma once

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QVariantMap>

class Database;
class GameModel;
class Online;
struct Game;

// How long games take, from what players told IGDB. The whole library is asked about, a hundred games
// at a time, so that it can be sorted by it; once known, a game isn't asked about for months.
class Beats : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool any READ any NOTIFY changed) // for at least one game
public:
    Beats(Database *db, GameModel *games, Online *online, QObject *parent = nullptr);
    void load();
    int revision() const { return m_revision; }
    bool any() const;

    // { story, extras, all: seconds, or left out; count: how many players said so }, or {}
    Q_INVOKABLE QVariantMap of(const QString &id, int revision = 0) const;
    Q_INVOKABLE void open(const QString &id); // one that isn't known goes first
    void fillIn();
    void forget(const QString &id) { m_known.remove(id); }

    struct Times
    {
        qint64 story = 0, extras = 0, all = 0; // seconds; 0 when nobody said
        int count = 0;
        qint64 fetched = 0;
        // One number for sorting, or 0
        qint64 typical() const { return extras ? extras : story ? story : all; }
    };
    // "short" (under 5 hours), "medium" (to 20), "long" (to 50) or "huge"; "" when it isn't known
    static QString length(qint64 seconds);
    // Public for the tests: by IGDB's number of the game
    static QHash<qint64, Times> parse(const QByteArray &json);

signals:
    void changed();

private:
    bool wanted(const Game &game) const;
    void next();
    struct Batch
    {
        QStringList ids;
        QHash<QString, qint64> igdb; // game → its number there
    };
    void names(const Batch &batch);
    void times(const Batch &batch);
    void again(int ms) { m_busy = false; m_timer.start(ms); }
    void share(); // with the model, for sorting

    Database *m_db;
    GameModel *m_games;
    Online *m_online;
    QHash<QString, Times> m_known; // by game
    QStringList m_queue;
    QTimer m_later, m_timer;
    bool m_busy = false;
    int m_revision = 0;
};
