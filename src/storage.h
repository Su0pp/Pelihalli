#pragma once

#include "game.h"

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QStringList>
#include <QVariantMap>

#include <atomic>
#include <functional>
#include <memory>

class GameModel;
class Stores;
class QThread;

// What games and everything around them take up, what removed ones left behind, and moving
// Epic's and GOG's to another folder.
//
// Everything is measured in the background when asked. Leftovers only ever go to the trash.
class Storage : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool looking READ looking NOTIFY changed)
    // { drives: [{ key, name, path, total, free, games, windows, tools, mods, backups, other }],
    //   games: [{ id, name, drive, path, size, files, windows, mods, backups, movable }], the biggest first,
    //   leftovers: [{ path, kind, title, size, saves }] }; sizes in bytes. Empty before the first look.
    Q_PROPERTY(QVariantMap found READ found NOTIFY changed)
    // game → { progress, done, total, to }
    Q_PROPERTY(QVariantMap moving READ moving NOTIFY movingChanged)
public:
    Storage(const GameModel *games, Stores *stores, QObject *parent = nullptr);
    ~Storage() override;

    bool looking() const { return m_looking; }
    QVariantMap found() const { return m_found; }
    QVariantMap moving() const;
    bool busy() const { return !m_moves.isEmpty() || m_trashing; }
    bool moves(const QString &id) const { return m_moves.contains(id); }

    Q_INVOKABLE void look();
    Q_INVOKABLE void trash(const QStringList &paths); // of leftovers
    Q_INVOKABLE bool movable(const QString &id) const;
    // Into a folder of its own in there
    Q_INVOKABLE void move(const QString &id, const QString &folder);
    Q_INVOKABLE void stopMove(const QString &id);

    QString steam;                                       // Steam's folder
    std::function<QString(const Game &)> prefixOf;       // called in the background: may only use the game
    std::function<QString()> backupsFolder;

    // Public for the tests. These only look at the disk, so they can run in the background.
    struct Input { QList<Game> games; QString steam, backups; std::function<QString(const Game &)> prefixOf; };
    struct Thing
    {
        QString kind;        // "files", "windows", "mods", "backups", "tools" or "other"
        QString path, game;  // `game` is empty for what isn't of one
        QStringList files;   // only these, instead of everything in `path`
        QString left;        // what's left behind: "windows", "shaders", "game", "mods" or "installer"; "" when it's in use
        QString title;
        bool saves = false;  // there may be saves in it
    };
    static QList<Thing> collect(const Input &in);
    // Bytes on disk. Folders in `apart` are measured on their own; a file with two names counts once.
    static qint64 measure(const QString &path, const QSet<QString> &apart = {}, QSet<QByteArray> *seen = nullptr);
    struct Copy { std::atomic<qint64> done = 0, total = 0; std::atomic<bool> stop = false; };
    // Copies a folder with links, permissions and times. "" or what went wrong.
    static QString copyFolder(const QString &from, const QString &to, Copy &state);

signals:
    void changed();
    void movingChanged();
    void message(const QString &text);
    void failed(const QString &text);

private:
    struct Move { QString from, to, name; std::shared_ptr<Copy> copy; };
    Input input() const;
    void settle(const QString &id, const QString &error);
    static QVariantMap describe(const Input &in);

    const GameModel *m_games;
    Stores *m_stores;
    bool m_looking = false, m_again = false, m_trashing = false;
    QVariantMap m_found;
    QHash<QString, Move> m_moves;
    QHash<QString, QThread *> m_threads;
};
