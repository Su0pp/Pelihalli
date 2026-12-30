#pragma once

#include "extras.h"
#include "steam.h"

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

#include <functional>

class GameModel;

// Sets launch options in Steam, for the games where that's wanted.
//
// Steam has them in userdata/<account>/config/localconfig.vdf, which it reads when it starts and writes over
// when it closes. So they're only put there while it's closed: what's waiting goes in once it is.
//
// For a game there's what the user wrote, which came from Steam or from Pelihalli's own field, and what the
// switches add to it. A line that isn't the one that was last put there or read was changed in Steam, and
// counts as the user's from then on.
class SteamLines : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool works READ works NOTIFY changed)       // Steam from Flathub can't use what's installed here
    Q_PROPERTY(bool open READ isOpen NOTIFY changed)       // as of the last look
    Q_PROPERTY(bool all READ all WRITE setAll NOTIFY changed) // for every installed game that a switch is on for
    Q_PROPERTY(int waiting READ waiting NOTIFY changed)    // games whose line goes in once Steam is closed
    Q_PROPERTY(bool restarting READ restarting NOTIFY changed)
public:
    explicit SteamLines(const GameModel *games, QObject *parent = nullptr);

    void setSteam(const Steam::Install &install, const QString &account);
    std::function<Extras::Wrap(const Game &)> switches;
    std::function<QString()> playing; // the name of a game of Steam's that's on, or ""

    int revision() const { return m_revision; }
    bool works() const;
    bool isOpen() const { return m_open; }
    bool all() const { return m_all; }
    void setAll(bool on);
    int waiting() const { return m_waiting; }
    bool restarting() const { return m_restarting; }

    // { line: what it would be, own: the user's part, now: what Steam has, set: whether it's kept there,
    //   waiting: whether that's still to be done }
    Q_INVOKABLE QVariantMap state(const QString &id, int revision = 0) const;
    Q_INVOKABLE void setOwn(const QString &id, const QString &text);
    Q_INVOKABLE void set(const QString &id, bool on); // off leaves only the user's own part
    Q_INVOKABLE void restartSteam();
    Q_INVOKABLE void look();
    // The switches or settings may have changed
    Q_INVOKABLE void follow();
    // Puts in what's waiting if Steam is closed. Before a game is started, as that opens it.
    void apply();

    // Every game's line, by app id
    static QHash<QString, QString> read(const QByteArray &file);
    // The file with these lines in it, or an empty one when that couldn't be done without touching anything else
    static QByteArray written(const QByteArray &file, const QHash<QString, QString> &lines);
    static QString copies(); // where the file is kept as it was

signals:
    void changed();
    void message(const QString &text);
    void failed(const QString &text);

private:
    struct Entry
    {
        QString own;       // the user's part
        QString seen;      // the whole line in Steam that `own` goes with
        bool set = false;  // asked for
        bool ours = false; // there's something of the switches in the line in Steam
    };
    QString file() const;
    Entry entry(const Game &game, const Extras::Wrap &w) const;
    bool wanted(const Entry &e, const Game &game, const Extras::Wrap &w) const;
    // What still has to be put in, and what to remember with it
    QHash<QString, std::pair<QString, Entry>> pending() const;
    void readFile();
    void load();
    void save() const;
    void tick();
    void count();

    const GameModel *m_games;
    Steam::Install m_steam;
    QString m_account;
    QHash<QString, Entry> m_entries;  // by app id
    QHash<QString, QString> m_now;    // what Steam has
    qint64 m_readAt = -1, m_size = -1;
    bool m_all = false, m_open = false, m_restarting = false;
    int m_waiting = 0, m_closed = 0, m_revision = 0;
    qint64 m_deadline = 0;
    bool m_told = false;
    QTimer m_timer, m_later;
};
