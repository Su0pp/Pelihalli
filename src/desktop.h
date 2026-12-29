#pragma once

#include <QDBusServiceWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>

// Whether something on this desktop shows tray icons. Qt decides that once for good when the first
// icon is made, so TrayIcon.qml is only loaded once this is true, and again after the bar restarts.
class TrayHost : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
public:
    explicit TrayHost(QObject *parent = nullptr);
    bool ready() const { return m_ready; }
    // A name for a menu, where "&" would mark a shortcut, shortened as menus can't be wide
    Q_INVOKABLE static QString menuText(const QString &name);

signals:
    void readyChanged();

private:
    void ask();
    void setReady(bool ready);

    bool m_ready = false;
    int m_tries = 0;
    QDBusServiceWatcher m_watcher;
    QTimer m_again;
};

// Putting the computer to sleep and turning it off, through systemd-logind or elogind.
class Power : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QStringList can READ can NOTIFY canChanged) // of "Suspend", "Reboot" and "PowerOff"
public:
    explicit Power(QObject *parent = nullptr);
    QStringList can() const { return m_can; }
    Q_INVOKABLE void ask(const QString &what);

signals:
    void canChanged();

private:
    QStringList m_can;
};

// One Pelihalli at a time: with its window closed into the tray, starting it again has to bring
// that window back. The first one owns a name on the session bus, and the next ones call it.
class Instance : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.su0pp.Pelihalli")
public:
    using QObject::QObject;
    // False when another one is running, which has then been told to show itself, or to play a game
    // These ask the running one; false when there is none
    static bool screenshot();
    static bool overlay();
    static bool record();
    static bool replay();
    bool begin(const QString &game = {}, bool couch = false);
    static void leave(); // so the next one doesn't take this one for running

public slots:
    Q_SCRIPTABLE void Show(const QString &activation);
    Q_SCRIPTABLE void Couch(const QString &activation);
    Q_SCRIPTABLE void Screenshot();
    Q_SCRIPTABLE void Overlay();
    Q_SCRIPTABLE void Record();
    Q_SCRIPTABLE void Replay();
    Q_SCRIPTABLE void Play(const QString &game, const QString &activation); // by id or name

signals:
    void showAsked();
    void couchAsked();
    void screenshotAsked();
    void overlayAsked();
    void recordAsked();
    void replayAsked();
    void playAsked(const QString &game);
};
