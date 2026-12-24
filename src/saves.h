#pragma once

#include "game.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QQmlEngine>
#include <QVariantMap>

#include <functional>
#include <memory>

class GameModel;
class Stores;

// Cloud saves of Epic Games and GOG games, before a game starts and after it closes.
//
// Legendary and gogdl move the files. What to do is decided with care, as saves can't be made
// again: only when one side changed since the last time does it go to the other by itself. When
// both did, or it isn't known, you're asked. Before anything, the saves on this computer are
// copied to ~/.local/share/pelihalli/saves/<game>/, where the last few copies stay.
class Saves : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    // Goes up when a game's state changes
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    // What to choose between, or empty: { id, name, local, cloud } with the times in seconds, 0 unknown
    Q_PROPERTY(QVariantMap question READ question NOTIFY questionChanged)

public:
    Saves(const GameModel *games, Stores *stores, QObject *parent = nullptr);

    int revision() const { return m_revision; }
    bool busy() const { return !m_runs.isEmpty(); }
    QVariantMap question() const;

    // { supported, on, busy, state: "" | "synced" | "failed" | "ask" | "none", when, error }
    Q_INVOKABLE QVariantMap state(const QString &id, int revision = 0) const;
    Q_INVOKABLE void setOn(const QString &id, bool on);
    Q_INVOKABLE void sync(const QString &id);
    // Answers the question: "local" keeps this computer's saves, "cloud" the store's, "" neither for now
    Q_INVOKABLE void answer(const QString &choice);

    // Copies of this computer's saves, newest first: [{ name, when, cloud }]
    Q_INVOKABLE QVariantList copies(const QString &id, int revision = 0) const;
    // Puts a copy back. What's there now is copied first.
    Q_INVOKABLE void restore(const QString &id, const QString &name);
    Q_INVOKABLE void openFolder(const QString &id);

    // `done` always comes, also when there's nothing to sync or it didn't work.
    void beforePlay(const QString &id, const std::function<void()> &done);
    void afterPlay(const QString &id);

    struct Place { QString name, path; };

    // Public for the tests
    // Where Epic's or GOG's way of writing a save folder leads; empty when it can't be told, or
    // when it's so broad that other things are in it.
    static QString resolve(QString pattern, const QString &prefix, const QString &install, const QString &account = {});
    enum class Side { None, Local, Cloud, Ask };
    // Which side has something new. Times are in seconds, 0 for no saves (or no last time).
    static Side decide(qint64 local, qint64 cloud, qint64 last);
    static QList<Place> parseGogPlaces(const QByteArray &json, const QString &clientId, bool *enabled);

signals:
    void changed();
    void questionChanged();
    void message(const QString &text);
    void failed(const QString &text);

private:
    struct Run
    {
        QString id, choice;       // choice: "", "local" or "cloud"
        QList<Place> places;      // GOG can have several
        qsizetype at = 0;
        QString copy;             // the copy made before this run
        bool moved = false, quiet = true;
        QStringList fetched;      // copies of the cloud's saves
        QStringList undecided;    // names of places to ask about
        qint64 local = 0, cloud = 0;
        QPointer<QProcess> process;
        QList<std::function<void()>> done;
    };
    using RunPtr = std::shared_ptr<Run>;
    struct Stats { qint64 newest = 0, size = 0; int files = 0; QByteArray mark; };

    static QString folderOf(const QString &id);
    static Stats look(const QString &folder);
    static bool copyTree(const QString &from, const QString &to, bool touch = false);
    static bool sameFiles(const QString &a, const QString &b);
    bool supported(const Game &game) const;
    QJsonObject stored(const QString &id) const;
    void store(const QString &id, const QJsonObject &values);
    QJsonObject marker(const QString &id) const;
    void setMarker(const QString &id, const QString &place, qint64 time);

    void begin(const QString &id, const QString &choice, bool quiet, const std::function<void()> &done);
    void findPlaces(const RunPtr &run, const std::function<void(const QString &error)> &done);
    void copyFirst(const RunPtr &run);
    static QString makeCopy(const QString &id, const QList<Place> &places, QString *error);
    void giveUpLater(const QPointer<QProcess> &process);
    void next(const RunPtr &run);
    void epic(const RunPtr &run);
    void epicMove(const RunPtr &run, bool upload);
    void gog(const RunPtr &run);
    void gogCompare(const RunPtr &run);
    void end(const RunPtr &run, const QString &state, const QString &error = {});
    void beforeRemoving(const QString &id);

    const GameModel *m_games;
    Stores *m_stores;
    QHash<QString, RunPtr> m_runs;
    QList<RunPtr> m_questions;
    mutable QHash<QString, QJsonObject> m_stored;
    int m_revision = 0;
};
