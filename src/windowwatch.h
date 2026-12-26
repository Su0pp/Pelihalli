#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QLocalSocket>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>

// Tells when a game's window opens and when it's gone, so couch mode can stay in front until there's
// something to see. Hyprland says so on its event socket; elsewhere `works` stays false.
class WindowWatch : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)
    Q_PROPERTY(bool quick MEMBER m_quick) // for a question of Steam's that was asked for
    Q_PROPERTY(bool works READ works NOTIFY worksChanged)
public:
    explicit WindowWatch(QObject *parent = nullptr);
    bool watching() const { return m_watching; }
    void setWatching(bool on); // windows that are open already don't count
    bool works() const { return m_works; }

    // Public for the tests: one line from the socket
    void event(const QString &line);
    // A window counts once it has stayed for a moment. A first start can open and close several while
    // Proton and the game set themselves up.
    int openDelay = 1000;
    int dialogDelay = 4000; // Steam's own, which may want an answer
    int setupDelay = 10000; // Wine's and installers', by their titles
    // After the last one closed: soon when it was open for long enough to be the game, and else
    // only when nothing follows
    int goneDelay = 1500, waitDelay = 12000, gameAge = 20000;

signals:
    void watchingChanged();
    void worksChanged();
    void appeared();
    void gone(bool played); // false: probably only something on the way to the game

private:
    void add(const QString &address, qint64 since);
    void setWorks(bool works);

    QLocalSocket m_socket;
    QTimer m_gone;
    QHash<QString, qint64> m_open; // → since when
    QHash<QString, int> m_new;     // the ones that just opened → which time that was
    QElapsedTimer m_clock;
    bool m_played = false;
    int m_count = 0;
    bool m_watching = false, m_works = false, m_quick = false;
};
