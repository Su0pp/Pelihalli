#pragma once

#include "calibration.h"

#include <QElapsedTimer>
#include <QEvent>
#include <QObject>
#include <QPointF>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

struct SDL_Gamepad;
struct SDL_Joystick;

// Controllers, and which device was used last.
//
// A controller is turned into key presses for the focused window, so everything that works
// with the keyboard works with a controller:
//   d-pad and left stick  arrow keys, repeating while held
//   A                     Return
//   B                     Escape
//   X                     F13 (favourite; backspace on the on-screen keyboard)
//   Y                     F14 (search; space on the on-screen keyboard)
//   Menu / Start          Menu key
//   LB, RB                F15, F16 (previous and next page)
//   LT, RT                Page Up, Page Down
//   View / Select         F17 (couch mode)
//   Guide (the logo)      the same, while Steam isn't running
// Positions, not letters: on Nintendo controllers confirm is still the button marked A.
// While another window has the focus, such as a game, nothing is sent.
class Input : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // "mouse", "keyboard" or "gamepad"
    Q_PROPERTY(QString device READ device NOTIFY deviceChanged)
    // While a game is on, its controller is still listened to for the capture button
    Q_PROPERTY(bool alert MEMBER m_alert WRITE setAlert NOTIFY alertChanged)
    Q_PROPERTY(QString padName READ padName NOTIFY padChanged)
    // "xbox", "playstation" or "nintendo", for the button hints
    Q_PROPERTY(QString padStyle READ padStyle NOTIFY padChanged)
    // Setting up a controller by hand. "" when not, "pick" (waiting for a press on the one to
    // set up), "ask" (going through the buttons) or "try" (all done: try it, then keep it or not)
    Q_PROPERTY(QString setup READ setup NOTIFY setupChanged)
    // What's asked for: an SDL name such as "a" or "leftshoulder"
    Q_PROPERTY(QString setupKey READ setupKey NOTIFY setupChanged)
    Q_PROPERTY(int setupStep READ setupStep NOTIFY setupChanged)
    Q_PROPERTY(int setupSteps READ setupSteps CONSTANT)
    Q_PROPERTY(QStringList setupDone READ setupDone NOTIFY setupChanged)
    Q_PROPERTY(QString setupName READ setupName NOTIFY setupChanged)
    Q_PROPERTY(QString setupNote READ setupNote NOTIFY setupChanged) // see Calibration::note()
    Q_PROPERTY(double setupHold READ setupHold NOTIFY setupHoldChanged) // 0–1 towards skipping
    Q_PROPERTY(int setupTimeLeft READ setupTimeLeft NOTIFY setupHoldChanged) // seconds, when nearly out
    // Buttons and stick directions held now, by SDL name, while trying
    Q_PROPERTY(QStringList pressed READ pressed NOTIFY pressedChanged)
    // Connected joysticks SDL has no layout for; they need setting up to work at all
    Q_PROPERTY(QStringList unknownPads READ unknownPads NOTIFY padChanged)
    // Controllers set up by hand: [{ guid, name }]
    Q_PROPERTY(QVariantList customPads READ customPads NOTIFY padChanged)
public:
    explicit Input(QObject *parent = nullptr);
    ~Input() override;

    QString device() const { return m_device; }
    QString padName() const { return m_padName; }
    QString padStyle() const { return m_padStyle; }

    QString setup() const { return m_setup; }
    QString setupKey() const;
    int setupStep() const { return m_calibration.step(); }
    int setupSteps() const { return int(Calibration::steps().size()); }
    QStringList setupDone() const;
    QString setupName() const { return m_setupName; }
    QString setupNote() const { return m_calibration.note(); }
    double setupHold() const { return m_hold; }
    int setupTimeLeft() const { return m_timeLeft; }
    QStringList pressed() const { return m_pressed; }
    QStringList unknownPads() const { return m_unknown; }
    QVariantList customPads() const;

    Q_INVOKABLE void startSetup();
    Q_INVOKABLE void setupBack();  // the previous button again
    Q_INVOKABLE void setupAgain(); // from the first button
    Q_INVOKABLE void keepSetup();
    Q_INVOKABLE void cancelSetup();
    Q_INVOKABLE void forgetPad(const QString &guid);

    void setAlert(bool on);
    Q_INVOKABLE void rumble(); // a short one, as an answer

    // For tests: acts like a controller button being pressed and let go.
    Q_INVOKABLE void press(int key);

signals:
    void deviceChanged();
    void alertChanged();
    void captureAsked(); // the capture or share button
    void used();         // anything was pressed or moved
    void padChanged();
    void setupChanged();
    void setupHoldChanged();
    void pressedChanged();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void poll();
    void setDevice(const QString &device);
    void openPads();
    void send(int key, QEvent::Type type, bool repeat = false);
    void hold(int key);   // arrows: press and keep repeating
    void release(int key);
    void axis(int axis, int value);

    void setSetup(const QString &state);
    void beginCalibration(quint32 joystick);
    void closeSticks();
    void applyMappings();
    void setupTick();
    void setPressed(const QString &name, bool on);

    Calibration m_calibration;
    QList<SDL_Joystick *> m_sticks;     // opened raw while setting up
    quint32 m_stick = 0;                // the one being set up
    QString m_setup, m_setupGuid, m_setupName;
    QStringList m_pressed, m_unknown;
    double m_hold = 0;
    int m_timeLeft = 0;
    QElapsedTimer m_quiet;              // since anything was pressed while setting up

    QString m_device = QStringLiteral("mouse"), m_padName, m_padStyle = QStringLiteral("xbox");
    QList<SDL_Gamepad *> m_pads;
    int pace() const;
    bool m_alert = false;
    QTimer m_poll, m_repeat;
    int m_held = 0;                     // the arrow key being repeated
    int m_stickX = 0, m_stickY = 0;     // arrow key each stick axis is holding, or 0
    bool m_triggers[2] = {};
    bool m_sending = false, m_cursorHidden = false, m_sdl = false;
    QPointF m_mouse;
};
