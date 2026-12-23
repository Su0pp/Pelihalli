#pragma once

#include <QElapsedTimer>
#include <QEvent>
#include <QObject>
#include <QPointF>
#include <QQmlEngine>
#include <QTimer>

struct SDL_Gamepad;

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
// Positions, not letters: on Nintendo controllers confirm is still the button marked A.
// While another window has the focus, such as a game, nothing is sent.
class Input : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // "mouse", "keyboard" or "gamepad"
    Q_PROPERTY(QString device READ device NOTIFY deviceChanged)
    Q_PROPERTY(QString padName READ padName NOTIFY padChanged)
    // "xbox", "playstation" or "nintendo", for the button hints
    Q_PROPERTY(QString padStyle READ padStyle NOTIFY padChanged)
public:
    explicit Input(QObject *parent = nullptr);
    ~Input() override;

    QString device() const { return m_device; }
    QString padName() const { return m_padName; }
    QString padStyle() const { return m_padStyle; }

    // For tests: acts like a controller button being pressed and let go.
    Q_INVOKABLE void press(int key);

signals:
    void deviceChanged();
    void padChanged();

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

    QString m_device = QStringLiteral("mouse"), m_padName, m_padStyle = QStringLiteral("xbox");
    QList<SDL_Gamepad *> m_pads;
    QTimer m_poll, m_repeat;
    int m_held = 0;                     // the arrow key being repeated
    int m_stickX = 0, m_stickY = 0;     // arrow key each stick axis is holding, or 0
    bool m_triggers[2] = {};
    bool m_sending = false, m_cursorHidden = false, m_sdl = false;
    QPointF m_mouse;
};
