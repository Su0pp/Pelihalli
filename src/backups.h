#pragma once

#include "game.h"
#include "saveplaces.h"

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QVariantMap>

#include <functional>

class GameModel;
class Online;
class Saves;
class Emulators;

// Copies of games' saves on this computer, for games whose store doesn't keep them.
//
// They're made after playing when something changed, and the last few of each game stay. Where a
// game keeps its saves comes from SavePlaces, from what's known about the emulators, or from the
// folders chosen for it. Games of an emulator that keeps all saves together share their backups.
class Backups : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool automatic READ automatic WRITE setAutomatic NOTIFY changed)
    Q_PROPERTY(QString folder READ folder NOTIFY changed)       // where they're kept
    Q_PROPERTY(QVariantMap round READ round NOTIFY changed)     // of all games: { at, count }, or empty
public:
    Backups(const GameModel *games, Online *online, const Saves *saves, const Emulators *emulators, QObject *parent = nullptr);

    int revision() const { return m_revision; }
    bool automatic() const;
    void setAutomatic(bool on);
    QString folder() const;
    QVariantMap round() const;
    // Whether anything is going on that shouldn't be cut off
    bool busy() const { return !m_busy.isEmpty() || !m_soon.isEmpty(); }

    // Whether it's for this game at all: not when its store's cloud keeps the saves
    Q_INVOKABLE bool covers(const QString &id, int revision = 0) const;
    // { on, busy, looked, places: [path], chosen, shared: an emulator's name or "", error, last, size }
    Q_INVOKABLE QVariantMap state(const QString &id, int revision = 0) const;
    // Finds out where the saves are; `places` in state() follows
    Q_INVOKABLE void look(const QString &id);
    Q_INVOKABLE void setOn(const QString &id, bool on);
    Q_INVOKABLE void choosePlace(const QString &id, const QString &folder); // "" goes back to the known ones
    Q_INVOKABLE void backUp(const QString &id);
    Q_INVOKABLE void backUpAll();
    // Newest first: [{ name, when, size }]
    Q_INVOKABLE QVariantList copies(const QString &id, int revision = 0) const;
    // What's there now is backed up first
    Q_INVOKABLE void restore(const QString &id, const QString &name);
    Q_INVOKABLE void openFolder(const QString &id = {});
    Q_INVOKABLE void moveTo(const QString &folder); // "" for the usual place

    void afterPlay(const QString &id);
    // `steam` is Steam's folder; the game's own is asked from the library, which knows Steam's
    QString steam;
    std::function<QString(const Game &)> gameFolder;

    // Public for the tests. These only touch files, so they can run in the background.
    struct Result { QString error; bool made = false; };
    static Result copy(const QString &to, const QStringList &places);
    static QString putBack(const QString &from, const QStringList &placesNow, const QString &gameFolder);
    // Where an emulator keeps the saves of all its games
    static QStringList sharedPlaces(const QString &emulator, bool sandboxed);

signals:
    void changed();
    void message(const QString &text);
    void failed(const QString &text);

private:
    struct Search;
    struct Found { QStringList places; QString error; };
    Search searchFor(const Game &game) const;
    static Found find(const Search &search);
    QString keyOf(const Game &game) const; // the folder its backups are in
    QString pathOf(const Game &game) const { return folder() + u'/' + keyOf(game); }
    static QJsonObject about(const QString &path);
    void remember(const Game &game, const QJsonObject &values);
    void withList(const std::function<void()> &done);
    void run(const QString &id, bool quiet, const std::function<void(const Result &)> &done = {});
    void next();
    void touch() { ++m_revision; emit changed(); }

    const GameModel *m_games;
    Online *m_online;
    const Saves *m_saves;
    const Emulators *m_emulators;
    QHash<QString, Found> m_found; // by game
    QSet<QString> m_busy, m_soon;
    QStringList m_round;
    qsizetype m_roundAt = 0;
    int m_roundMade = 0;
    QList<std::function<void()>> m_waiting; // for the list
    bool m_fetching = false;
    int m_revision = 0;
};
