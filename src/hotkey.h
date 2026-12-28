#pragma once

#include <QLocalSocket>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>

#include <functional>

// The key that opens the overlay. On Hyprland it's set while a game's window has the focus and taken
// away again after it, so it means what it always does everywhere else. Other desktops don't take
// keys while they run: there it goes in their settings, as `pelihalli --overlay`.
class Hotkey : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool works READ works CONSTANT)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed) // a game is on
    Q_PROPERTY(bool held MEMBER m_held WRITE setHeld NOTIFY changed)   // the overlay is open, so it stays
    Q_PROPERTY(QString keys READ keys WRITE setKeys NOTIFY changed)    // "CTRL + SHIFT + Tab", or "" for none
    Q_PROPERTY(bool taken READ taken NOTIFY changed)                   // Hyprland uses it for something already
    Q_PROPERTY(QString command READ command CONSTANT)
public:
    explicit Hotkey(QObject *parent = nullptr);
    ~Hotkey() override;
    static bool works();
    bool active() const { return m_active; }
    void setActive(bool on);
    bool held() const { return m_held; }
    void setHeld(bool on);
    QString keys() const { return m_keys; }
    void setKeys(const QString &keys);
    void refresh() { if (m_active) m_soon.start(); } // what belongs to the game changed
    bool taken() const { return m_taken; }
    bool bound() const { return m_bound; }
    // Whether a game's window has the focus. True on desktops that don't tell.
    Q_INVOKABLE bool onGame() const;
    static QString command();
    // Takes away one that was left behind when Pelihalli ended unexpectedly
    static void clean();

    std::function<bool(qint64 pid)> isGame; // set by the library

    // Public for the tests
    // Whether the game went out of sight: Hyprland's windows and monitors, or niri's windows and workspaces
    bool outOfSight(const QByteArray &windows, const QByteArray &places) const;
    static int mask(const QString &keys); // of the keys to hold, as Hyprland counts them
    static bool isTaken(const QByteArray &binds, const QString &keys);

signals:
    void left(); // from the game to something else, with the overlay open
    void changed();

private:
    void look(); // what has the focus
    void update();
    static bool niri();
    qint64 focused() const; // the process of the window that has the focus
    static bool bind(const QString &keys, bool on);
    static QString file();
    QLocalSocket m_socket;
    QTimer m_soon, m_watch;
    QString m_keys;
    bool m_active = false, m_held = false, m_taken = false, m_checked = false, m_bound = false, m_game = false;
};
