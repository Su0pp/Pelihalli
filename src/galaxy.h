#pragma once

#include "achievements.h"
#include "stores.h"

#include <QObject>
#include <QTcpServer>
#include <QTimer>
#include <QVariantMap>

#include <functional>

class GameModel;

// Achievements that unlock while a GOG game is played. The games talk to GOG Galaxy for that, on a
// fixed port of this computer; without Galaxy nobody answers. Comet (github.com/imLinguin/comet,
// GPL-3.0) does, and passes them on to GOG. It's fetched the first time, like the programs in
// stores.h, and checked against the checksum in here.
//
// It runs beside the game and not inside it, and goes on when Pelihalli closes. It finds the
// account where gogdl keeps it, and it's told in its settings to report every achievement here,
// to an address only the two know.
class Galaxy : public QObject
{
    Q_OBJECT
public:
    Galaxy(const GameModel *games, Stores *stores, Achievements *achievements, QObject *parent = nullptr);

    bool wanted(const Game &game) const;
    // Gets it going for a game that's about to start. `done` always comes, also when it didn't
    // work: the game runs without it, only its achievements don't unlock.
    void begin(const QString &id, const std::function<void(bool works)> &done);
    // What has to be in a game's Windows folder once, so its library looks for Galaxy at all
    QList<Stores::Step> steps() const;
    void sample(bool rare); // what one looks like
    // Whether unlocked() is listened to. Otherwise they're notifications.
    void setCards(bool on) { m_cards = on; }
    static constexpr double rareBelow = 10; // percent of players

    // Public for the tests
    static qint64 runningAs(const QString &program); // its process, 0 when there's none
    static bool unzipTo(const QString &zip, const QString &name, const QString &to);
    static constexpr auto version = "v0.4.1";

signals:
    void message(const QString &text);
    void failed(const QString &text);
    // { name, text, game, players, picture, rare }; the picture is a file, or ""
    void unlocked(const QVariantMap &what);

private:
    using Ready = std::function<void(bool)>;
    void fetch(const Ready &done);
    void fetchFile(const QString &name, const QString &checksum, const QString &to, const Ready &done);
    bool listen();
    void launch(const Ready &done);
    void await(const Ready &done, int left);
    void heard(const QByteArray &body);
    void show(const Game &game, const Achievements::Item &item);
    void tell(const QVariantMap &what);
    void look(); // whether it's still needed
    QString gameOf(const QString &client) const;
    static QString program();
    static QString service();

    const GameModel *m_games;
    Stores *m_stores;
    Achievements *m_achievements;
    QTcpServer m_server;
    QString m_path; // what it has to ask for
    QTimer m_watch;
    qint64 m_pid = 0;
    int m_idle = 0;
    bool m_cards = false;
};
