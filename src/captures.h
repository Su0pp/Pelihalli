#pragma once

#include "database.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QStandardPaths>
#include <QQmlEngine>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include <functional>

class GameModel;

// The user's own screenshots and recordings, by game. Steam keeps its screenshots in a folder for each
// game. Everything else is in ordinary folders, where the time tells: what was made while a game was
// played belongs to that game. Pictures from other times aren't shown.
//
// It also takes screenshots, for a controller's button or a key that's set to `pelihalli --screenshot`.
class Captures : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool looking READ looking NOTIFY changed)
    Q_PROPERTY(QStringList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(bool canTake READ canTake CONSTANT) // there's a program for it
public:
    explicit Captures(const GameModel *games, QObject *parent = nullptr);

    int revision() const { return m_revision; }
    bool looking() const { return m_looking; }
    QStringList folders() const;
    static bool canTake();

    void setSteam(const QString &root, const QString &account);
    QHash<QString, QString> byGame; // games with a folder of their own for them: id → folder
    std::function<QList<Database::Played>()> sessions; // set by the library
    std::function<QString()> playing;                  // the game that's on, or ""

    // [{ path, full, thumb, video, when, id, name }], newest first; of one game, or all with ""
    Q_INVOKABLE QVariantList of(const QString &id, int revision = 0) const;
    // The games there are any of: [{ id, name, count }], the ones with the newest first
    Q_INVOKABLE QVariantList games(int revision = 0) const;
    Q_INVOKABLE void look();
    Q_INVOKABLE void addFolder(const QString &folder);
    Q_INVOKABLE void removeFolder(const QString &folder);
    Q_INVOKABLE void openFile(const QString &path);
    Q_INVOKABLE void showInFolder(const QString &path);
    Q_INVOKABLE void copy(const QString &path);
    Q_INVOKABLE void trash(const QString &path);
    Q_INVOKABLE void take(); // of the monitor the game is on

    // Public for the tests
    struct Item
    {
        QString path, thumb, app; // app: Steam's number, when that's known
        qint64 when = 0;
        bool video = false;
        QString id;
        bool operator==(const Item &) const = default;
    };
    static QList<Item> find(const QString &steam, const QString &account, const QStringList &folders, const QHash<QString, QString> &byGame = {});
    static void sort(QList<Item> &items, const QList<Database::Played> &sessions);
    // A folder of the user's, such as Videos. The system says it's the home folder when it isn't set up.
    static QString userFolder(QStandardPaths::StandardLocation which);
    static QString focusedMonitor(); // by the compositor, "" when it doesn't tell
    std::function<QString()> unfinished; // a recording that's still being made
    static QString fileName(const QString &game); // allowed on every drive

signals:
    void changed();
    void foldersChanged();
    void message(const QString &text);
    void failed(const QString &text);
    void taken(const QString &path);

private:
    const Item *item(const QString &path) const;
    static QString thumbOf(const QString &video); // made once, with FFmpeg

    const GameModel *m_games;
    QString m_steam, m_account;
    QList<Item> m_items;
    QFileSystemWatcher m_watcher;
    QTimer m_soon;
    bool m_looking = false, m_again = false, m_taking = false;
    int m_revision = 0;
};
