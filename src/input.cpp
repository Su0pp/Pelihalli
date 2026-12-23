#include "input.h"

#include <QCursor>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWindow>

#include <SDL3/SDL.h>

#include <cmath>

using namespace Qt::StringLiterals;

namespace {
constexpr int firstRepeat = 380, nextRepeat = 95;    // ms
constexpr int stickOn = 18000, stickOff = 12000;     // of 32767; the gap stops flicker
constexpr int activePoll = 12, lookPoll = 1000;      // ms
bool isArrow(int key) { return key >= Qt::Key_Left && key <= Qt::Key_Down; }
}

Input::Input(QObject *parent) : QObject(parent)
{
    // Pelihalli has no SDL window, so SDL would otherwise think it's always in the background.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    // Only listen through the kernel. SDL's own drivers put some controllers into another
    // mode, which a running game could notice.
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    m_sdl = SDL_Init(SDL_INIT_GAMEPAD);
    if (!m_sdl)
        qWarning("Controllers are unavailable: %s", SDL_GetError());

    connect(&m_poll, &QTimer::timeout, this, &Input::poll);
    connect(&m_repeat, &QTimer::timeout, this, [this] {
        if (!m_held || !QGuiApplication::focusWindow()) {
            m_repeat.stop();
            return;
        }
        m_repeat.setInterval(nextRepeat);
        send(m_held, QEvent::KeyPress, true);
    });
    if (m_sdl)
        m_poll.start(lookPoll);
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow *w) {
        m_held = m_stickX = m_stickY = 0;
        m_repeat.stop();
        if (m_sdl)
            m_poll.setInterval(w && !m_pads.isEmpty() ? activePoll : lookPoll);
    });
    qGuiApp->installEventFilter(this);
    if (m_sdl)
        poll();
}

Input::~Input()
{
    for (SDL_Gamepad *p : std::as_const(m_pads))
        SDL_CloseGamepad(p);
    if (m_sdl)
        SDL_Quit();
}

void Input::setDevice(const QString &device)
{
    if (device == m_device)
        return;
    m_device = device;
    const bool hide = device == "gamepad"_L1;
    if (hide != m_cursorHidden) {
        m_cursorHidden = hide;
        if (hide)
            QGuiApplication::setOverrideCursor(Qt::BlankCursor);
        else
            QGuiApplication::restoreOverrideCursor();
    }
    emit deviceChanged();
}

bool Input::eventFilter(QObject *object, QEvent *event)
{
    if (!m_sending && object->isWindowType()) {
        switch (event->type()) {
        case QEvent::KeyPress:
            // A shortcut such as Ctrl+F shouldn't hide the pointer or show focus rings by itself
            if (static_cast<QKeyEvent *>(event)->modifiers() == Qt::NoModifier)
                setDevice(u"keyboard"_s);
            break;
        case QEvent::MouseMove: {
            // Windows opening under a still pointer also send moves
            const QPointF at = static_cast<QMouseEvent *>(event)->globalPosition();
            if (!m_mouse.isNull() && (at - m_mouse).manhattanLength() > 4)
                setDevice(u"mouse"_s);
            m_mouse = at;
            break;
        }
        case QEvent::MouseButtonPress:
        case QEvent::Wheel:
            setDevice(u"mouse"_s);
            break;
        default:
            break;
        }
    }
    return QObject::eventFilter(object, event);
}

void Input::send(int key, QEvent::Type type, bool repeat)
{
    QWindow *w = QGuiApplication::focusWindow();
    if (!w)
        return;
    if (type == QEvent::KeyPress)
        setDevice(u"gamepad"_s);
    QKeyEvent e(type, key, Qt::NoModifier, QString(), repeat);
    m_sending = true;
    QCoreApplication::sendEvent(w, &e);
    m_sending = false;
}

void Input::press(int key)
{
    send(key, QEvent::KeyPress);
    send(key, QEvent::KeyRelease);
}

void Input::hold(int key)
{
    m_held = key;
    send(key, QEvent::KeyPress);
    m_repeat.start(firstRepeat);
}

void Input::release(int key)
{
    if (m_held == key) {
        m_held = 0;
        m_repeat.stop();
    }
    send(key, QEvent::KeyRelease);
}

void Input::openPads()
{
    for (SDL_Gamepad *p : std::as_const(m_pads))
        SDL_CloseGamepad(p);
    m_pads.clear();
    QString name, style = u"xbox"_s;
    int count = 0;
    if (SDL_JoystickID *ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; ++i) {
            // Steam's virtual copy of a controller would press every button twice
            if (count > 1 && SDL_GetGamepadVendorForID(ids[i]) == 0x28de && SDL_GetGamepadProductForID(ids[i]) == 0x11ff)
                continue;
            SDL_Gamepad *pad = SDL_OpenGamepad(ids[i]);
            if (!pad)
                continue;
            m_pads << pad;
            if (!name.isEmpty())
                continue;
            name = QString::fromUtf8(SDL_GetGamepadName(pad));
            switch (SDL_GetGamepadButtonLabel(pad, SDL_GAMEPAD_BUTTON_SOUTH)) {
            case SDL_GAMEPAD_BUTTON_LABEL_CROSS: style = u"playstation"_s; break;
            case SDL_GAMEPAD_BUTTON_LABEL_B: style = u"nintendo"_s; break;
            default: break;
            }
        }
        SDL_free(ids);
    }
    m_poll.setInterval(QGuiApplication::focusWindow() && !m_pads.isEmpty() ? activePoll : lookPoll);
    if (name != m_padName || style != m_padStyle) {
        m_padName = name;
        m_padStyle = style;
        emit padChanged();
    }
}

void Input::axis(int axis, int value)
{
    auto stick = [&](int &holding, int minus, int plus) {
        const int want = value > stickOn ? plus : value < -stickOn ? minus : std::abs(value) < stickOff ? 0 : holding;
        if (want == holding)
            return;
        if (holding)
            release(holding);
        holding = want;
        if (want)
            hold(want);
    };
    auto trigger = [&](bool &down, int key) {
        if (!down && value > stickOn) {
            down = true;
            press(key);
        } else if (down && value < stickOff) {
            down = false;
        }
    };
    switch (axis) {
    case SDL_GAMEPAD_AXIS_LEFTX: stick(m_stickX, Qt::Key_Left, Qt::Key_Right); break;
    case SDL_GAMEPAD_AXIS_LEFTY: stick(m_stickY, Qt::Key_Up, Qt::Key_Down); break;
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: trigger(m_triggers[0], Qt::Key_PageUp); break;
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: trigger(m_triggers[1], Qt::Key_PageDown); break;
    default: break;
    }
}

void Input::poll()
{
    auto keyFor = [this](int button) -> int {
        const bool swapped = m_padStyle == "nintendo"_L1;
        switch (button) {
        case SDL_GAMEPAD_BUTTON_SOUTH: return swapped ? Qt::Key_Escape : Qt::Key_Return;
        case SDL_GAMEPAD_BUTTON_EAST: return swapped ? Qt::Key_Return : Qt::Key_Escape;
        case SDL_GAMEPAD_BUTTON_WEST: return swapped ? Qt::Key_F14 : Qt::Key_F13;
        case SDL_GAMEPAD_BUTTON_NORTH: return swapped ? Qt::Key_F13 : Qt::Key_F14;
        case SDL_GAMEPAD_BUTTON_START: return Qt::Key_Menu;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return Qt::Key_F15;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return Qt::Key_F16;
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return Qt::Key_Up;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return Qt::Key_Down;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return Qt::Key_Left;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return Qt::Key_Right;
        default: return 0;
        }
    };
    SDL_Event e;
    bool rescan = false;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_GAMEPAD_ADDED:
        case SDL_EVENT_GAMEPAD_REMOVED:
            rescan = true;
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            if (const int key = keyFor(e.gbutton.button)) {
                if (!e.gbutton.down)
                    release(key);
                else if (isArrow(key))
                    hold(key);
                else
                    send(key, QEvent::KeyPress);
            }
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            axis(e.gaxis.axis, e.gaxis.value);
            break;
        default:
            break;
        }
    }
    if (rescan)
        openPads();
}
