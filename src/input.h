#pragma once

#include "calibration.h"
#include "layouts.h"
#include "remapper.h"

#include <QElapsedTimer>
#include <QEvent>
#include <QObject>
#include <QPointer>
#include <QPointF>
#include <QQmlEngine>
#include <QWindow>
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
class Input : public QObject, public PadMaker
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // "mouse", "keyboard" or "gamepad"
    Q_PROPERTY(QString device READ device NOTIFY deviceChanged)
    // While a game is on, its controller is still listened to for the capture button
    Q_PROPERTY(bool alert MEMBER m_alert WRITE setAlert NOTIFY alertChanged)
    // What opens the overlay while a game has the focus: "hold" (View for a moment), "both" (View and
    // Menu together) or ""
    Q_PROPERTY(QString overlayButton MEMBER m_overlayButton NOTIFY alertChanged)
    // Gets the keys whatever has the focus: a window over a game only has it when there's a keyboard
    Q_PROPERTY(QWindow *window READ window WRITE setWindow NOTIFY alertChanged)
    // Holding the capture button is something else than pressing it, which then counts once it's let go
    Q_PROPERTY(bool holdCapture MEMBER m_holdCapture NOTIFY alertChanged)
    // Keeps the controllers from everybody else, such as the game behind the overlay
    Q_PROPERTY(bool alone MEMBER m_alone WRITE setAlone NOTIFY alertChanged)
    // RT, R2 or ZR is held: capitals on the on-screen keyboard
    Q_PROPERTY(bool rightTrigger READ rightTrigger NOTIFY rightTriggerChanged)
    // Percent, -1 when it isn't known or there's no controller; see lookBattery()
    Q_PROPERTY(int padBattery READ padBattery NOTIFY batteryChanged)
    Q_PROPERTY(bool padCharging READ padCharging NOTIFY batteryChanged)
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
    bool rightTrigger() const { return m_triggers[1]; }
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
    void setAlone(bool on);
    QWindow *window() const { return m_window; }
    void setWindow(QWindow *window);
    int padBattery() const { return m_battery; }
    bool padCharging() const { return m_charging; }
    Q_INVOKABLE void lookBattery();
    // What the kernel says about the device's battery. Public for the tests.
    static std::pair<int, bool> batteryOf(const QString &event, const QString &sys = QStringLiteral("/sys/class/input"));
    static constexpr int holdFor = 650; // ms
    Q_INVOKABLE void rumble(); // a short one, as an answer

    QStringList beginLayout(const PadLayout &layout) override;
    void changeLayout(const PadLayout &layout) override { m_remapper.change(layout); }
    void endLayout() override;

    // For tests: acts like a controller button being pressed and let go.
    Q_INVOKABLE void press(int key);

signals:
    void deviceChanged();
    void alertChanged();
    void overlayAsked();
    void rightTriggerChanged();
    void batteryChanged();
    void replayAsked();  // the capture button was held
    void captureAsked(); // the capture or share button
    void used();         // anything was pressed or moved
    void padChanged();
    void setupChanged();
    void setupHoldChanged();
    void pressedChanged();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void grab(bool on);
    void special(int sdlButton, bool down, qint64 now); // the ones that do something while a game has the focus
    QList<Remapper::Source> sources() const;
    void yield(); // a layout's controller is only a game's while nothing here wants it
    Remapper m_remapper;
    bool m_yielded = false;
    QWindow *target() const;
    QPointer<QWindow> m_window;
    bool resting() const; // nothing is pressed
    QString m_overlayButton;
    bool m_alone = false, m_grabbed = false, m_backAsked = false, m_startDown = false, m_charging = false;
    bool m_holdCapture = false;
    qint64 m_captureDown = 0, m_backDown = 0, m_aloneSince = 0;
    int m_battery = -1;
    QList<std::pair<int, bool>> m_devices; // the devices that are kept → whether they're our own to close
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
