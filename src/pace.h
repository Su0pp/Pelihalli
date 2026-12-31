#pragma once

#include <QDateTime>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>

#include <functional>

// When games may be downloaded and how fast: the speed limit, what happens while a game is played, the
// hours they're kept to, and the pause button.
class Pace : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    // Why nothing is downloaded now: "paused" (by the user), "playing", "hours", or ""
    Q_PROPERTY(QString held READ held NOTIFY changed)
    Q_PROPERTY(QString game READ game NOTIFY changed)         // that's being played, its id
    Q_PROPERTY(double limit READ limit NOTIFY changed)        // right now: bytes a second, 0 for none
    Q_PROPERTY(bool slowed READ slowed NOTIFY changed)        // because of the game
    Q_PROPERTY(double begins READ begins NOTIFY changed)      // when the hours come, in seconds since 1970
public:
    explicit Pace(QObject *parent = nullptr);

    QString held() const { return m_now.held; }
    QString game() const { return m_now.game; }
    double limit() const { return double(m_now.limit); }
    bool slowed() const { return m_now.slowed; }
    double begins() const { return double(m_now.begins); }

    Q_INVOKABLE void pause();
    Q_INVOKABLE void goOn(); // also when it's a game or the hours that hold them; until those are over
    Q_INVOKABLE void look(); // is it still the same?
    void watch(bool on); // while there's something to download

    std::function<QString()> playing; // id of the game, or ""

    // What the rules come to. Public for the tests.
    struct Rules
    {
        qint64 limit = 0;   // KiB a second, 0 for none
        qint64 play = 0;    // the same while playing; -1 to pause
        bool hours = false;
        int from = 0, to = 0; // full hours; the end isn't part of it, and it may go past midnight
    };
    struct Now
    {
        QString held, game;
        qint64 limit = 0, begins = 0;
        bool slowed = false;
        bool operator==(const Now &) const = default;
    };
    static bool within(int hour, int from, int to);
    static Now work(const Rules &rules, const QString &game, const QDateTime &time, bool paused, const QString &anyway);

signals:
    void changed();

private:
    Now m_now;
    QTimer m_timer;
    bool m_paused = false;
    QString m_anyway; // the reason that was waved through: "hours", or "playing:<id>"
};
