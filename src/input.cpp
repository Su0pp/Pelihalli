#include "input.h"

#include <QCursor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QSettings>
#include <QWindow>

#include <SDL3/SDL.h>

#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cmath>

using namespace Qt::StringLiterals;

namespace {
constexpr int firstRepeat = 380, nextRepeat = 95;    // ms
constexpr int stickOn = 18000, stickOff = 12000;     // of 32767; the gap stops flicker
constexpr int activePoll = 12, alertPoll = 80, lookPoll = 1000; // ms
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

    if (m_sdl)
        for (const QString &m : Calibration::saved())
            SDL_AddGamepadMapping(m.toUtf8().constData());

    Layouts::maker = this;
    connect(&m_remapper, &Remapper::special, this, [this](int button, bool down) {
        if (m_remapper.isOn())
            special(button == PadState::Back ? SDL_GAMEPAD_BUTTON_BACK : button == PadState::Start ? SDL_GAMEPAD_BUTTON_START : SDL_GAMEPAD_BUTTON_MISC1, down, qint64(SDL_GetTicks()));
    });
    connect(&m_poll, &QTimer::timeout, this, &Input::poll);
    connect(&m_repeat, &QTimer::timeout, this, [this] {
        if (!m_held || !target()) {
            m_repeat.stop();
            return;
        }
        m_repeat.setInterval(nextRepeat);
        send(m_held, QEvent::KeyPress, true);
    });
    if (m_sdl)
        m_poll.start(lookPoll);
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, [this] {
        m_held = m_stickX = m_stickY = 0;
        m_repeat.stop();
        yield();
        if (m_sdl)
            m_poll.setInterval(pace());
    });
    qGuiApp->installEventFilter(this);
    if (m_sdl)
        poll();
}

Input::~Input()
{
    Layouts::maker = nullptr;
    m_remapper.end();
    grab(false);
    closeSticks();
    for (SDL_Gamepad *p : std::as_const(m_pads))
        SDL_CloseGamepad(p);
    if (m_sdl)
        SDL_Quit();
}

// The kernel gives a device's events to one program alone when it asks for it. A button that's held then
// would stay pressed for the others, as they never hear of its release, so it waits until
// everything is let go, both ways.
void Input::setAlone(bool on)
{
    if (on == m_alone)
        return;
    m_alone = on;
    m_aloneSince = SDL_GetTicks();
    yield();
    if (m_sdl)
        m_poll.setInterval(pace());
    emit alertChanged();
}

QWindow *Input::target() const { return m_window ? m_window.data() : QGuiApplication::focusWindow(); }

void Input::setWindow(QWindow *window)
{
    if (window == m_window)
        return;
    m_window = window;
    yield();
    if (m_sdl)
        m_poll.setInterval(pace());
    emit alertChanged();
}

bool Input::resting() const
{
    for (SDL_Gamepad *p : m_pads) {
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
            if (SDL_GetGamepadButton(p, SDL_GamepadButton(b)))
                return false;
        for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; ++a)
            if (std::abs(SDL_GetGamepadAxis(p, SDL_GamepadAxis(a))) > stickOn)
                return false;
    }
    return true;
}

// The one made for a game with a layout. SDL calls it by its numbers, so the name comes from the system.
static bool isOurs(const char *path)
{
    QFile f("/sys/class/input/"_L1 + QString::fromUtf8(path).section(u'/', -1) + "/device/name"_L1);
    return f.open(QIODevice::ReadOnly) && f.readAll().trimmed() == Remapper::name;
}

void Input::grab(bool on)
{
    if (!on) {
        for (const auto &[fd, own] : std::as_const(m_devices)) {
            ::ioctl(fd, EVIOCGRAB, 0);
            if (own)
                ::close(fd);
        }
        m_devices.clear();
        m_grabbed = false;
        return;
    }
    // SDL has the devices it reads open already, and only that one may go on reading. The others are
    // Steam's copies of controllers, which its games listen to.
    QHash<QString, int> open;
    for (const QFileInfo &f : QDir(u"/proc/self/fd"_s).entryInfoList(QDir::Files | QDir::System | QDir::NoDotAndDotDot))
        if (const QString to = QFile::symLinkTarget(f.filePath()); to.startsWith("/dev/input/event"_L1))
            open.insert(to, f.fileName().toInt());
    int count = 0;
    if (SDL_JoystickID *ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; ++i) {
            const QString path = QString::fromUtf8(SDL_GetJoystickPathForID(ids[i]));
            if (!path.startsWith("/dev/input/event"_L1) || isOurs(path.toUtf8().constData()))
                continue;
            const bool own = !open.contains(path);
            const int fd = own ? ::open(path.toUtf8().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC) : open.value(path);
            if (fd < 0)
                continue;
            if (::ioctl(fd, EVIOCGRAB, 1) == 0)
                m_devices << std::pair(fd, own);
            else if (own)
                ::close(fd);
        }
        SDL_free(ids);
    }
    m_grabbed = true;
}

std::pair<int, bool> Input::batteryOf(const QString &event, const QString &sys)
{
    // …/event7/device is the input, and its device the controller, which has the battery
    const QDir dir(sys + u'/' + event + "/device/device/power_supply"_L1);
    const auto read = [&](const QString &file) { QFile f(dir.filePath(file)); return f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readAll()).trimmed() : QString(); };
    for (const QString &b : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const bool charging = read(b + "/status"_L1) == "Charging"_L1;
        bool ok = false;
        if (const int percent = read(b + "/capacity"_L1).toInt(&ok); ok)
            return { qBound(0, percent, 100), charging };
        static const QHash<QString, int> words{ { u"Critical"_s, 5 }, { u"Low"_s, 25 }, { u"Normal"_s, 60 }, { u"High"_s, 80 }, { u"Full"_s, 100 } };
        if (const int percent = words.value(read(b + "/capacity_level"_L1)))
            return { percent, charging };
    }
    return { -1, false };
}

void Input::lookBattery()
{
    std::pair<int, bool> found{ -1, false };
    for (SDL_Gamepad *p : std::as_const(m_pads)) {
        found = batteryOf(QString::fromUtf8(SDL_GetGamepadPath(p)).section(u'/', -1));
        if (found.first < 0) {
            int percent = -1;
            const SDL_PowerState state = SDL_GetGamepadPowerInfo(p, &percent);
            if (percent >= 0 && (state == SDL_POWERSTATE_ON_BATTERY || state == SDL_POWERSTATE_CHARGING || state == SDL_POWERSTATE_CHARGED))
                found = { percent, state == SDL_POWERSTATE_CHARGING };
        }
        if (found.first >= 0)
            break;
    }
    if (found != std::pair(m_battery, m_charging)) {
        std::tie(m_battery, m_charging) = found;
        emit batteryChanged();
    }
}

int Input::pace() const
{
    if (m_alone != m_grabbed)
        return activePoll;
    if (m_pads.isEmpty() && m_setup.isEmpty())
        return lookPoll;
    return target() ? activePoll : m_alert ? alertPoll : lookPoll;
}

void Input::setAlert(bool on)
{
    if (on == m_alert)
        return;
    m_alert = on;
    if (m_sdl)
        m_poll.setInterval(pace());
    emit alertChanged();
}

void Input::rumble()
{
    for (SDL_Gamepad *p : std::as_const(m_pads))
        SDL_RumbleGamepad(p, 0x3000, 0x7000, 160);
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
    if (object->isWindowType())
        switch (event->type()) {
        case QEvent::KeyPress:
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
        case QEvent::Wheel:
        case QEvent::TouchBegin:
            emit used();
            break;
        default:
            break;
        }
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
    QWindow *w = target();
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
            if (isOurs(SDL_GetJoystickPathForID(ids[i])))
                continue;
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
    QStringList unknown;
    if (SDL_JoystickID *ids = SDL_GetJoysticks(&count)) {
        for (int i = 0; i < count; ++i)
            if (!SDL_IsGamepad(ids[i]) && !isOurs(SDL_GetJoystickPathForID(ids[i])))
                unknown << QString::fromUtf8(SDL_GetJoystickNameForID(ids[i]));
        SDL_free(ids);
    }
    if (m_remapper.isOn())
        m_remapper.setSources(sources());
    m_poll.setInterval(pace());
    if (name != m_padName || style != m_padStyle || unknown != m_unknown) {
        m_unknown = unknown;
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
            if (&down == &m_triggers[1])
                emit rightTriggerChanged();
            press(key);
        } else if (down && value < stickOff) {
            down = false;
            if (&down == &m_triggers[1])
                emit rightTriggerChanged();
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

static bool steamRunning()
{
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (pid.at(0).isDigit())
            if (QFile f("/proc/"_L1 + pid + "/comm"_L1); f.open(QIODevice::ReadOnly) && f.readAll() == "steam\n")
                return true;
    return false;
}

void Input::special(int button, bool down, qint64 now)
{
    if (button == SDL_GAMEPAD_BUTTON_START)
        m_startDown = down;
    if (button == SDL_GAMEPAD_BUTTON_BACK) {
        m_backDown = down ? now : 0;
        m_backAsked = target(); // held on after closing the overlay with it
    }
    if (button == SDL_GAMEPAD_BUTTON_MISC1) {
        if (down && m_holdCapture)
            m_captureDown = now;
        else if (down || std::exchange(m_captureDown, 0))
            emit captureAsked();
    }
}

// ---- A game's layout

// What SDL knows about each controller, in the kernel's own numbers: it counts a device's buttons, axes and hats in the order of
// their codes, buttons from BTN_JOYSTICK on first
QList<Remapper::Source> Input::sources() const
{
    QList<Remapper::Source> out;
    for (SDL_Gamepad *p : m_pads) {
        Remapper::Source s;
        s.path = QString::fromUtf8(SDL_GetGamepadPath(p));
        s.vendor = SDL_GetGamepadVendor(p);
        s.product = SDL_GetGamepadProduct(p);
        if (!s.path.startsWith("/dev/input/event"_L1) || (s.vendor == 0x28de && s.product == 0x11ff))
            continue;
        const int fd = ::open(s.path.toUtf8().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        unsigned char keys[KEY_MAX / 8 + 1] = {}, axes[ABS_MAX / 8 + 1] = {};
        ::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
        ::ioctl(fd, EVIOCGBIT(EV_ABS, sizeof axes), axes);
        const auto has = [](const unsigned char *bits, int code) { return bits[code / 8] >> (code % 8) & 1; };
        QList<int> buttons, sticks, hats;
        for (int c = BTN_JOYSTICK; c < KEY_MAX; ++c)
            if (has(keys, c))
                buttons << c;
        for (int c = 0; c < BTN_JOYSTICK; ++c)
            if (has(keys, c))
                buttons << c;
        for (int c = 0; c < ABS_MAX; ++c) {
            input_absinfo a{};
            if (!has(axes, c) || ::ioctl(fd, EVIOCGABS(c), &a) < 0)
                continue;
            s.ranges.insert(c, { a.minimum, a.maximum });
            if (c < ABS_HAT0X || c > ABS_HAT3Y)
                sticks << c;
            else if (const int hat = (c - ABS_HAT0X) / 2 * 2 + ABS_HAT0X; !hats.contains(hat))
                hats << hat;
        }
        ::close(fd);
        int count = 0;
        SDL_GamepadBinding **all = SDL_GetGamepadBindings(p, &count);
        for (int i = 0; all && i < count; ++i) {
            const SDL_GamepadBinding &b = *all[i];
            Remapper::Bind to;
            if (b.input_type == SDL_GAMEPAD_BINDTYPE_BUTTON && b.input.button < buttons.size()) {
                to.type = EV_KEY;
                to.code = buttons.at(b.input.button);
            } else if (b.input_type == SDL_GAMEPAD_BINDTYPE_AXIS && b.input.axis.axis < sticks.size()) {
                to.type = EV_ABS;
                to.code = sticks.at(b.input.axis.axis);
                to.from = std::max(-1.f, float(b.input.axis.axis_min) / 32767);
                to.to = std::max(-1.f, float(b.input.axis.axis_max) / 32767);
            } else if (b.input_type == SDL_GAMEPAD_BINDTYPE_HAT && b.input.hat.hat < hats.size()) {
                const int mask = b.input.hat.hat_mask;
                to.type = EV_ABS;
                to.code = hats.at(b.input.hat.hat) + (mask & (SDL_HAT_UP | SDL_HAT_DOWN) ? 1 : 0);
                to.to = mask & (SDL_HAT_UP | SDL_HAT_LEFT) ? -1 : 1;
            } else {
                continue;
            }
            if (b.output_type == SDL_GAMEPAD_BINDTYPE_BUTTON) {
                static const QHash<int, int> known{ { SDL_GAMEPAD_BUTTON_SOUTH, PadState::A }, { SDL_GAMEPAD_BUTTON_EAST, PadState::B }, { SDL_GAMEPAD_BUTTON_WEST, PadState::X }, { SDL_GAMEPAD_BUTTON_NORTH, PadState::Y },
                    { SDL_GAMEPAD_BUTTON_BACK, PadState::Back }, { SDL_GAMEPAD_BUTTON_GUIDE, PadState::Guide }, { SDL_GAMEPAD_BUTTON_START, PadState::Start }, { SDL_GAMEPAD_BUTTON_LEFT_STICK, PadState::LeftStick },
                    { SDL_GAMEPAD_BUTTON_RIGHT_STICK, PadState::RightStick }, { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PadState::LeftShoulder }, { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PadState::RightShoulder },
                    { SDL_GAMEPAD_BUTTON_DPAD_UP, PadState::Up }, { SDL_GAMEPAD_BUTTON_DPAD_DOWN, PadState::Down }, { SDL_GAMEPAD_BUTTON_DPAD_LEFT, PadState::Left }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PadState::Right },
                    { SDL_GAMEPAD_BUTTON_MISC1, PadState::Misc }, { SDL_GAMEPAD_BUTTON_TOUCHPAD, PadState::Touchpad }, { SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, PadState::Paddle1 }, { SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, PadState::Paddle2 },
                    { SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, PadState::Paddle3 }, { SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, PadState::Paddle4 } };
                to.button = known.value(b.output.button, -1);
                if (to.button < 0)
                    continue;
            } else if (b.output_type == SDL_GAMEPAD_BINDTYPE_AXIS) {
                to.axis = b.output.axis.axis; // the same order
                to.outFrom = std::max(-1.f, float(b.output.axis.axis_min) / 32767);
                to.outTo = std::max(-1.f, float(b.output.axis.axis_max) / 32767);
                if (to.axis < 0 || to.axis >= PadState::AxisCount)
                    continue;
            } else {
                continue;
            }
            s.binds << to;
        }
        SDL_free(all);
        if (!s.binds.isEmpty())
            out << s;
    }
    return out;
}

static_assert(int(SDL_GAMEPAD_AXIS_LEFTX) == PadState::LeftX && int(SDL_GAMEPAD_AXIS_RIGHTY) == PadState::RightY && int(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) == PadState::RightTrigger);

QStringList Input::beginLayout(const PadLayout &layout)
{
    if (!m_sdl)
        return {};
    const QList<Remapper::Source> all = sources();
    QStringList numbers;
    for (const Remapper::Source &s : all)
        if (const QString n = u"0x%1/0x%2"_s.arg(s.vendor, 4, 16, QLatin1Char('0')).arg(s.product, 4, 16, QLatin1Char('0')); s.vendor && !numbers.contains(n))
            numbers << n;
    // One that's switched on later has to be known already when the game starts
    QSettings settings;
    if (numbers.isEmpty())
        numbers = settings.value(u"lastPads"_s).toStringList();
    else
        settings.setValue(u"lastPads"_s, numbers);
    if (numbers.isEmpty() || !m_remapper.begin(layout, all))
        return {};
    m_yielded = false;
    yield();
    return numbers;
}

void Input::endLayout()
{
    m_remapper.end();
    m_backDown = m_captureDown = 0;
    m_startDown = false;
}

void Input::yield()
{
    if (!m_remapper.isOn())
        return;
    const bool want = m_alone || m_grabbed || target();
    if (want == m_yielded)
        return;
    m_yielded = want;
    m_remapper.pause(want);
    if (want) // SDL didn't hear anything meanwhile, and looks at how the buttons are when it opens them
        openPads();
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
        case SDL_GAMEPAD_BUTTON_BACK: return Qt::Key_F17;
        // Steam takes this one for itself wherever it's pressed; both answering is no use
        case SDL_GAMEPAD_BUTTON_GUIDE: return steamRunning() ? 0 : int(Qt::Key_F17);
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return Qt::Key_Up;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return Qt::Key_Down;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return Qt::Key_Left;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return Qt::Key_Right;
        default: return 0;
        }
    };
    SDL_Event e;
    bool rescan = false, touched = false;
    quint32 pick = 0;
    const bool asking = m_setup == "pick"_L1 || m_setup == "ask"_L1;
    const qint64 now = SDL_GetTicks();
    const int stepBefore = m_calibration.step();
    const QString noteBefore = m_calibration.note();
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_JOYSTICK_ADDED:
        case SDL_EVENT_JOYSTICK_REMOVED:
        case SDL_EVENT_GAMEPAD_ADDED:
        case SDL_EVENT_GAMEPAD_REMOVED:
            rescan = true;
            if (e.type == SDL_EVENT_JOYSTICK_REMOVED && m_stick && e.jdevice.which == m_stick)
                cancelSetup();
            break;
        case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
        case SDL_EVENT_JOYSTICK_BUTTON_UP:
            if (!asking)
                break;
            if (m_setup == "pick"_L1) {
                if (e.jbutton.down)
                    pick = e.jbutton.which;
            } else if (e.jbutton.which == m_stick) {
                m_calibration.button(e.jbutton.button, e.jbutton.down, now);
                touched = true;
            }
            break;
        case SDL_EVENT_JOYSTICK_AXIS_MOTION:
            if (asking && m_setup == "ask"_L1 && e.jaxis.which == m_stick) {
                m_calibration.axis(e.jaxis.axis, e.jaxis.value, now);
                touched = touched || std::abs(e.jaxis.value) > stickOn;
            }
            break;
        case SDL_EVENT_JOYSTICK_HAT_MOTION:
            if (asking && m_setup == "ask"_L1 && e.jhat.which == m_stick) {
                m_calibration.hat(e.jhat.hat, e.jhat.value, now);
                touched = true;
            }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            if (asking)
                break; // these presses are answers, not commands
            m_quiet.restart();
            setPressed(QString::fromLatin1(SDL_GetGamepadStringForButton(SDL_GamepadButton(e.gbutton.button))), e.gbutton.down);
            special(e.gbutton.button, e.gbutton.down, now);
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
            if (asking)
                break;
            if (std::abs(e.gaxis.value) > stickOn)
                m_quiet.restart();
            setPressed(QString::fromLatin1(SDL_GetGamepadStringForAxis(SDL_GamepadAxis(e.gaxis.axis))), std::abs(e.gaxis.value) > stickOff);
            axis(e.gaxis.axis, e.gaxis.value);
            break;
        default:
            break;
        }
    }
    if (m_captureDown && now - m_captureDown >= holdFor) {
        m_captureDown = 0;
        emit replayAsked();
    }
    // Only over a game: Pelihalli's own window has other uses for the button
    if (m_alert && m_backDown && !m_backAsked && !m_overlayButton.isEmpty() && !target()
        && (m_overlayButton == "both"_L1 ? m_startDown : now - m_backDown >= holdFor)) {
        m_backAsked = true;
        emit overlayAsked();
    }
    // A stick that never quite rests doesn't keep them from the game for good
    if (m_alone != m_grabbed && (resting() || (!m_alone && now - m_aloneSince > 3000))) {
        grab(m_alone);
        yield();
        m_poll.setInterval(pace());
    }
    if (rescan) {
        const bool again = m_grabbed;
        if (again)
            grab(false);
        openPads();
        if (again)
            grab(true);
        if (m_setup == "pick"_L1)
            startSetup(); // it may have just been plugged in
    }
    if (m_setup.isEmpty())
        return;
    if (touched)
        m_quiet.restart();
    if (pick) {
        beginCalibration(pick);
        return;
    }
    if (m_setup == "ask"_L1) {
        m_calibration.tick(now);
        if (m_calibration.step() != stepBefore || m_calibration.note() != noteBefore)
            emit setupChanged();
        if (m_calibration.done()) {
            closeSticks();
            const QString line = m_calibration.mapping(m_setupGuid, m_setupName);
            SDL_AddGamepadMapping(line.toUtf8().constData());
            m_pressed.clear();
            setSetup(u"try"_s);
            openPads();
        }
    }
    setupTick();
}

// ---- Setting up a controller

QString Input::setupKey() const
{
    return m_setup == "ask"_L1 && !m_calibration.done() ? QString::fromLatin1(Calibration::steps().at(m_calibration.step()).key) : QString();
}

QStringList Input::setupDone() const
{
    QStringList out;
    for (const Calibration::Step &s : Calibration::steps())
        if (!m_calibration.assigned(QString::fromLatin1(s.key)).isEmpty())
            out << QString::fromLatin1(s.key);
    return out;
}

QVariantList Input::customPads() const
{
    QVariantList out;
    for (const QString &m : Calibration::saved())
        out << QVariantMap{ { u"guid"_s, m.section(u',', 0, 0) }, { u"name"_s, m.section(u',', 1, 1) } };
    return out;
}

void Input::setSetup(const QString &state)
{
    m_setup = state;
    m_quiet.restart();
    m_hold = 0;
    m_timeLeft = 0;
    // Whatever was held belongs to the state before
    m_repeat.stop();
    m_held = m_stickX = m_stickY = 0;
    if (m_sdl)
        m_poll.setInterval(pace());
    emit setupChanged();
    emit setupHoldChanged();
}

void Input::closeSticks()
{
    for (SDL_Joystick *s : std::as_const(m_sticks))
        SDL_CloseJoystick(s);
    m_sticks.clear();
}

void Input::startSetup()
{
    if (!m_sdl)
        return;
    closeSticks();
    m_stick = 0;
    m_calibration = {};
    int count = 0;
    if (SDL_JoystickID *ids = SDL_GetJoysticks(&count)) {
        for (int i = 0; i < count; ++i)
            if (SDL_Joystick *s = SDL_OpenJoystick(ids[i]))
                m_sticks << s;
        SDL_free(ids);
    }
    setSetup(u"pick"_s);
}

void Input::beginCalibration(quint32 joystick)
{
    SDL_Joystick *stick = SDL_GetJoystickFromID(joystick);
    if (!stick)
        return;
    m_stick = joystick;
    char guid[33];
    SDL_GUIDToString(SDL_GetJoystickGUID(stick), guid, sizeof guid);
    m_setupGuid = QString::fromLatin1(guid);
    m_setupName = QString::fromUtf8(SDL_GetJoystickName(stick));
    if (m_setupName.isEmpty())
        m_setupName = tr("Controller");
    QList<int> rest;
    for (int i = 0; i < SDL_GetNumJoystickAxes(stick); ++i)
        rest << SDL_GetJoystickAxis(stick, i);
    m_calibration.begin(rest);
    setSetup(u"ask"_s);
}

void Input::setupBack()
{
    if (m_setup != "ask"_L1)
        return;
    m_calibration.back();
    m_quiet.restart();
    emit setupChanged();
}

void Input::setupAgain()
{
    applyMappings();
    startSetup();
}

// The saved layouts and nothing else
void Input::applyMappings()
{
    SDL_ReloadGamepadMappings();
    for (const QString &m : Calibration::saved())
        SDL_AddGamepadMapping(m.toUtf8().constData());
    openPads();
}

void Input::keepSetup()
{
    if (m_setup != "try"_L1)
        return;
    if (!Calibration::save(m_setupGuid, m_calibration.mapping(m_setupGuid, m_setupName)))
        qWarning("The controller's layout couldn't be saved");
    m_stick = 0;
    setSetup({});
    emit padChanged();
}

void Input::cancelSetup()
{
    if (m_setup.isEmpty())
        return;
    closeSticks();
    m_stick = 0;
    applyMappings();
    setSetup({});
}

void Input::forgetPad(const QString &guid)
{
    Calibration::save(guid, {});
    applyMappings();
    emit padChanged();
}

void Input::setPressed(const QString &name, bool on)
{
    if (m_setup.isEmpty() || on == m_pressed.contains(name))
        return;
    on ? m_pressed.append(name) : void(m_pressed.removeOne(name));
    emit pressedChanged();
}

// Gives up by itself when nothing is pressed for a while: with a layout that went wrong the
// controller may not be able to press Cancel.
void Input::setupTick()
{
    constexpr int patience = 40, warning = 15; // seconds
    const double hold = m_setup == "ask"_L1 ? m_calibration.holding(SDL_GetTicks()) : 0;
    const int left = patience - int(m_quiet.elapsed() / 1000);
    const int shown = left <= warning ? std::max(0, left) : 0;
    if (std::abs(hold - m_hold) > 0.01 || shown != m_timeLeft) {
        m_hold = hold;
        m_timeLeft = shown;
        emit setupHoldChanged();
    }
    if (left <= 0)
        cancelSetup();
}
