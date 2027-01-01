#include "remapper.h"

#include <QElapsedTimer>
#include <QFile>

#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <linux/uinput.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

constexpr int tick = 4;            // ms between moves of the mouse
constexpr int wheelEvery = 120;    // ms between steps of the wheel while a button is held
constexpr qint64 patience = 3000;  // ms until a button that stays down counts anyway

static constexpr int keyOf(int type, int code) { return type << 16 | code; }

static void write(int fd, const QList<input_event> &events)
{
    if (fd < 0 || events.isEmpty())
        return;
    const qsizetype size = events.size() * qsizetype(sizeof(input_event));
    if (::write(fd, events.constData(), size_t(size)) != size)
        qWarning("The game's controller couldn't be reached: %s", std::strerror(errno));
}

static input_event made(int type, int code, int value)
{
    input_event e{};
    e.type = __u16(type);
    e.code = __u16(code);
    e.value = value;
    return e;
}

Remapper::Remapper(QObject *parent) : QThread(parent), m_bell(::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) { }

Remapper::~Remapper()
{
    end();
    if (m_bell >= 0)
        ::close(m_bell);
}

bool Remapper::available() { return ::access("/dev/uinput", W_OK) == 0; }

// ---- From outside

void Remapper::wake()
{
    const quint64 one = 1;
    if (::write(m_bell, &one, sizeof one) < 0 && errno != EAGAIN)
        qWarning("The controller's thread doesn't hear");
}

bool Remapper::begin(const PadLayout &layout, const QList<Source> &sources)
{
    end();
    m_layout = m_askedLayout = layout;
    m_askedSources = sources;
    m_paused = m_askedPause = m_askedEnd = m_dirty = false;
    m_keys = makeKeys();
    if (m_keys < 0)
        return false;
    attach(sources); // here, so it's there before the game looks
    start(QThread::HighPriority);
    return true;
}

void Remapper::change(const PadLayout &layout)
{
    const QMutexLocker lock(&m_lock);
    m_askedLayout = layout;
    m_dirty = true;
    wake();
}

void Remapper::setSources(const QList<Source> &sources)
{
    const QMutexLocker lock(&m_lock);
    m_askedSources = sources;
    m_dirty = true;
    wake();
}

void Remapper::pause(bool on)
{
    QMutexLocker lock(&m_lock);
    if (!isRunning() || on == m_askedPause)
        return;
    m_askedPause = on;
    m_dirty = true;
    wake();
    while (m_dirty && isRunning())
        if (!m_settled.wait(&m_lock, 300))
            break;
}

void Remapper::end()
{
    {
        const QMutexLocker lock(&m_lock);
        m_askedEnd = true;
        wake();
    }
    wait();
    for (Pad &p : m_pads) {
        detach(p);
        if (p.out >= 0)
            ::close(p.out);
    }
    m_pads.clear();
    if (m_keys >= 0)
        ::close(m_keys);
    m_keys = -1;
    m_down.clear();
}

// ---- Devices

int Remapper::openSource(const QString &path)
{
    const QByteArray name = QFile::encodeName(path);
    // Writing is for vibrations, which not everybody may
    const int fd = ::open(name.constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    return fd >= 0 ? fd : ::open(name.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
}

bool Remapper::take(int fd, bool on) { return ::ioctl(fd, EVIOCGRAB, on ? 1 : 0) == 0; }

static int finish(int fd, const char *name, int vendor, int product, int version, int effects)
{
    uinput_setup s{};
    s.id.bustype = BUS_USB;
    s.id.vendor = __u16(vendor);
    s.id.product = __u16(product);
    s.id.version = __u16(version);
    s.ff_effects_max = __u32(effects);
    std::strncpy(s.name, name, UINPUT_MAX_NAME_SIZE - 1);
    if (::ioctl(fd, UI_DEV_SETUP, &s) == 0 && ::ioctl(fd, UI_DEV_CREATE) == 0)
        return fd;
    qWarning("The game's %s couldn't be made: %s", name, std::strerror(errno));
    ::close(fd);
    return -1;
}

static constexpr std::pair<int, int> padKeys[] = { { PadState::A, BTN_SOUTH }, { PadState::B, BTN_EAST }, { PadState::X, BTN_X }, { PadState::Y, BTN_Y }, { PadState::LeftShoulder, BTN_TL }, { PadState::RightShoulder, BTN_TR },
                                                   { PadState::Back, BTN_SELECT }, { PadState::Start, BTN_START }, { PadState::Guide, BTN_MODE }, { PadState::LeftStick, BTN_THUMBL }, { PadState::RightStick, BTN_THUMBR } };

// The same buttons and ranges as the kernel's own driver for it has, as games go by those
int Remapper::makePad(int vendor, int product)
{
    const int fd = ::open("/dev/uinput", O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return -1;
    bool ok = ::ioctl(fd, UI_SET_EVBIT, EV_KEY) == 0 && ::ioctl(fd, UI_SET_EVBIT, EV_ABS) == 0;
    for (const auto &[button, code] : padKeys)
        ok = ok && ::ioctl(fd, UI_SET_KEYBIT, code) == 0;
    const auto axis = [&](int code, int least, int most, int fuzz, int flat) {
        uinput_abs_setup a{};
        a.code = __u16(code);
        a.absinfo.minimum = least;
        a.absinfo.maximum = most;
        a.absinfo.fuzz = fuzz;
        a.absinfo.flat = flat;
        ok = ok && ::ioctl(fd, UI_SET_ABSBIT, code) == 0 && ::ioctl(fd, UI_ABS_SETUP, &a) == 0;
    };
    for (const int code : { ABS_X, ABS_Y, ABS_RX, ABS_RY })
        axis(code, -32768, 32767, 16, 128);
    axis(ABS_Z, 0, 255, 0, 0);
    axis(ABS_RZ, 0, 255, 0, 0);
    axis(ABS_HAT0X, -1, 1, 0, 0);
    axis(ABS_HAT0Y, -1, 1, 0, 0);
    int effects = 0;
    if (::ioctl(fd, UI_SET_EVBIT, EV_FF) == 0 && ::ioctl(fd, UI_SET_FFBIT, FF_RUMBLE) == 0)
        effects = 16;
    if (!ok) {
        ::close(fd);
        return -1;
    }
    // Games are told to ignore the real one by its numbers, so the other one needs to have different ones
    const bool same = vendor == 0x045e && product == 0x028e;
    return finish(fd, name, 0x045e, same ? 0x02d1 : 0x028e, same ? 0x0101 : 0x0110, effects);
}

int Remapper::makeKeys()
{
    const int fd = ::open("/dev/uinput", O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return -1;
    ::ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ::ioctl(fd, UI_SET_EVBIT, EV_REL);
    for (const int code : { REL_X, REL_Y, REL_WHEEL })
        ::ioctl(fd, UI_SET_RELBIT, code);
    for (const int code : { BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA })
        ::ioctl(fd, UI_SET_KEYBIT, code);
    for (const PadLayout::Key &k : PadLayout::keys())
        ::ioctl(fd, UI_SET_KEYBIT, k.code);
    return finish(fd, "Keyboard and mouse (Pelihalli)", 0x1209, 0x7065, 1, 0);
}

// ---- In the thread

void Remapper::detach(Pad &p)
{
    if (p.in < 0)
        return;
    if (p.taken)
        take(p.in, false);
    ::close(p.in);
    p.in = -1;
    p.taken = false;
    p.values.clear();
    p.state = {};
    for (auto &[id, e] : p.effects)
        e.second = -1;
    give(p, {});
}

void Remapper::attach(const QList<Source> &sources)
{
    for (Pad &p : m_pads)
        if (p.in >= 0 && std::none_of(sources.cbegin(), sources.cend(), [&p](const Source &s) { return s.path == p.source.path; }))
            detach(p);
    for (const Source &s : sources) {
        if (std::any_of(m_pads.cbegin(), m_pads.cend(), [&s](const Pad &p) { return p.in >= 0 && p.source.path == s.path; }))
            continue;
        const int in = openSource(s.path);
        if (in < 0)
            continue;
        // One that's back takes its old place
        auto it = std::find_if(m_pads.begin(), m_pads.end(), [&s](const Pad &p) { return p.in < 0 && p.source.vendor == s.vendor && p.source.product == s.product; });
        if (it == m_pads.end())
            it = std::find_if(m_pads.begin(), m_pads.end(), [](const Pad &p) { return p.in < 0; });
        if (it == m_pads.end()) {
            Pad p;
            p.out = makePad(s.vendor, s.product);
            m_pads.push_back(p);
            it = m_pads.end() - 1;
        }
        it->in = in;
        it->source = s;
        it->wait = true; // the press that started the game isn't for it
        it->since = 0;
        if (!m_paused)
            it->taken = take(in, true);
    }
}

bool Remapper::settle()
{
    const QMutexLocker lock(&m_lock);
    if (m_askedEnd)
        return false;
    if (!m_dirty)
        return true;
    m_layout = m_askedLayout;
    attach(m_askedSources);
    if (m_askedPause != m_paused) {
        m_paused = m_askedPause;
        for (Pad &p : m_pads) {
            if (p.in < 0)
                continue;
            if (m_paused) {
                give(p, {});
                if (p.taken)
                    take(p.in, false);
                p.taken = false;
            } else {
                p.taken = take(p.in, true);
                p.wait = true; // what closed the overlay isn't for the game
                p.since = 0;
            }
        }
    }
    if (!m_paused)
        for (Pad &p : m_pads)
            if (p.in >= 0 && !p.wait)
                give(p, m_layout.apply(p.state));
    m_dirty = false;
    m_settled.wakeAll();
    return true;
}

PadState Remapper::stateOf(const Pad &p) const
{
    PadState s;
    for (const Bind &b : p.source.binds) {
        const int raw = p.values.value(keyOf(b.type, b.code), 0);
        float v = float(raw);
        if (b.type == EV_ABS) {
            const auto [least, most] = p.source.ranges.value(b.code, { -1, 1 });
            if (!p.values.contains(keyOf(b.type, b.code)) || most == least)
                continue; // hasn't moved yet
            v = 2 * float(raw - least) / float(most - least) - 1;
        } else {
            v = raw ? 1 : 0;
        }
        // How far between both ends; outside of them it's somebody else's half
        if (b.from < b.to ? (v < b.from || v > b.to) : (v > b.from || v < b.to))
            continue;
        const float far = (v - b.from) / (b.to - b.from);
        if (b.button >= 0) {
            if (far > 0.5f)
                s.set(b.button);
        } else if (b.axis >= 0) {
            const float out = b.outFrom + far * (b.outTo - b.outFrom);
            if (std::abs(out) >= std::abs(s.axes[b.axis]))
                s.axes[b.axis] = out;
        }
    }
    return s;
}

void Remapper::read(Pad &p)
{
    input_event events[64];
    for (;;) {
        const ssize_t n = ::read(p.in, events, sizeof events);
        if (n <= 0) {
            if (n == 0 || (errno != EAGAIN && errno != EINTR))
                detach(p); // unplugged; it comes back through setSources()
            return;
        }
        for (size_t i = 0; i < size_t(n) / sizeof(input_event); ++i) {
            const input_event &e = events[i];
            if (e.type == EV_KEY || e.type == EV_ABS) {
                if (e.value != 2)
                    p.values.insert(keyOf(e.type, e.code), e.value);
                else if (e.type == EV_ABS)
                    p.values.insert(keyOf(e.type, e.code), 2);
                continue;
            }
            if (e.type != EV_SYN)
                continue;
            if (e.code == SYN_DROPPED) { // too much at once: how it is now
                unsigned char keys[KEY_MAX / 8 + 1] = {};
                if (::ioctl(p.in, EVIOCGKEY(sizeof keys), keys) >= 0)
                    for (const Bind &b : std::as_const(p.source.binds))
                        if (b.type == EV_KEY)
                            p.values.insert(keyOf(EV_KEY, b.code), keys[b.code / 8] >> (b.code % 8) & 1);
                for (auto it = p.source.ranges.cbegin(); it != p.source.ranges.cend(); ++it) {
                    input_absinfo a{};
                    if (::ioctl(p.in, EVIOCGABS(it.key()), &a) >= 0)
                        p.values.insert(keyOf(EV_ABS, it.key()), a.value);
                }
            }
            const PadState now = stateOf(p);
            if (now == p.state)
                continue;
            if (!m_paused)
                for (const int b : { PadState::Back, PadState::Start, PadState::Misc })
                    if (now.has(b) != p.state.has(b))
                        emit special(b, now.has(b));
            p.state = now;
            if (p.wait && now.resting())
                p.wait = false;
            if (!m_paused && !p.wait)
                give(p, m_layout.apply(now));
        }
    }
}

void Remapper::give(Pad &p, const PadLayout::Out &out)
{
    QList<input_event> events;
    const PadState &now = out.pad, &was = p.last.pad;
    for (const auto &[button, code] : padKeys)
        if (now.has(button) != was.has(button))
            events << made(EV_KEY, code, now.has(button));
    const auto hat = [](const PadState &s, int less, int more) { return int(s.has(more)) - int(s.has(less)); };
    if (const int x = hat(now, PadState::Left, PadState::Right); x != hat(was, PadState::Left, PadState::Right))
        events << made(EV_ABS, ABS_HAT0X, x);
    if (const int y = hat(now, PadState::Up, PadState::Down); y != hat(was, PadState::Up, PadState::Down))
        events << made(EV_ABS, ABS_HAT0Y, y);
    static constexpr std::pair<int, int> sticks[] = { { PadState::LeftX, ABS_X }, { PadState::LeftY, ABS_Y }, { PadState::RightX, ABS_RX }, { PadState::RightY, ABS_RY } };
    for (const auto &[axis, code] : sticks)
        if (now.axes[axis] != was.axes[axis])
            events << made(EV_ABS, code, int(std::lround(std::clamp(now.axes[axis], -1.f, 1.f) * 32767)));
    static constexpr std::pair<int, int> triggers[] = { { PadState::LeftTrigger, ABS_Z }, { PadState::RightTrigger, ABS_RZ } };
    for (const auto &[axis, code] : triggers)
        if (now.axes[axis] != was.axes[axis])
            events << made(EV_ABS, code, int(std::lround(std::clamp(now.axes[axis], 0.f, 1.f) * 255)));
    if (!events.isEmpty())
        write(p.out, events << made(EV_SYN, SYN_REPORT, 0));
    if (out.wheel != p.last.wheel)
        p.wheelAt = 0;
    const bool keys = out.keys != p.last.keys;
    p.last = out;
    if (keys)
        giveKeys();
}

// A key that two buttons stand for is only let go with both
void Remapper::giveKeys()
{
    QSet<int> now;
    for (const Pad &p : m_pads)
        now.unite(p.last.keys);
    QList<input_event> events;
    for (const int k : std::as_const(m_down))
        if (!now.contains(k))
            events << made(EV_KEY, k, 0);
    for (const int k : std::as_const(now))
        if (!m_down.contains(k))
            events << made(EV_KEY, k, 1);
    m_down = now;
    if (!events.isEmpty())
        write(m_keys, events << made(EV_SYN, SYN_REPORT, 0));
}

void Remapper::move(Pad &p, qint64 now, double seconds)
{
    QList<input_event> events;
    const float far = std::hypot(p.last.mouseX, p.last.mouseY);
    if (far > 0) {
        // Small pushes are for aiming, so the speed grows faster than the way
        const double pace = (200 + 34.0 * m_layout.speed) * std::pow(std::min(1.f, far), 1.8) / far * seconds; // pixels a second for a whole push: 234–3600
        p.restX += float(p.last.mouseX * pace);
        p.restY += float(p.last.mouseY * pace);
        const int x = int(p.restX), y = int(p.restY);
        p.restX -= float(x);
        p.restY -= float(y);
        if (x)
            events << made(EV_REL, REL_X, x);
        if (y)
            events << made(EV_REL, REL_Y, y);
    }
    if (p.last.wheel && (!p.wheelAt || now - p.wheelAt >= wheelEvery)) {
        p.wheelAt = now;
        events << made(EV_REL, REL_WHEEL, p.last.wheel > 0 ? 1 : -1);
    }
    if (!events.isEmpty())
        write(m_keys, events << made(EV_SYN, SYN_REPORT, 0));
}

// The game's vibrations go to the real controller. Each has to be given to it first, and then gets a number there.
void Remapper::feel(Pad &p)
{
    const auto hand = [&p](std::pair<QByteArray, int> &effect) {
        ff_effect e;
        std::memcpy(&e, effect.first.constData(), sizeof e);
        e.id = __s16(effect.second);
        if (p.in >= 0 && ::ioctl(p.in, EVIOCSFF, &e) >= 0)
            effect.second = e.id;
    };
    input_event events[16];
    for (;;) {
        const ssize_t n = ::read(p.out, events, sizeof events);
        if (n <= 0)
            return;
        for (size_t i = 0; i < size_t(n) / sizeof(input_event); ++i) {
            const input_event &e = events[i];
            if (e.type == EV_UINPUT && e.code == UI_FF_UPLOAD) {
                uinput_ff_upload up{};
                up.request_id = __u32(e.value);
                if (::ioctl(p.out, UI_BEGIN_FF_UPLOAD, &up) < 0)
                    continue;
                auto &effect = p.effects.try_emplace(up.effect.id, QByteArray(), -1).first->second;
                effect.first = QByteArray(reinterpret_cast<const char *>(&up.effect), sizeof up.effect);
                hand(effect);
                up.retval = 0;
                ::ioctl(p.out, UI_END_FF_UPLOAD, &up);
            } else if (e.type == EV_UINPUT && e.code == UI_FF_ERASE) {
                uinput_ff_erase gone{};
                gone.request_id = __u32(e.value);
                if (::ioctl(p.out, UI_BEGIN_FF_ERASE, &gone) < 0)
                    continue;
                if (const auto it = p.effects.find(int(gone.effect_id)); it != p.effects.end()) {
                    if (p.in >= 0 && it->second.second >= 0)
                        ::ioctl(p.in, EVIOCRMFF, it->second.second);
                    p.effects.erase(it);
                }
                gone.retval = 0;
                ::ioctl(p.out, UI_END_FF_ERASE, &gone);
            } else if (e.type == EV_FF && p.in >= 0) {
                if (const auto it = p.effects.find(e.code); it != p.effects.end()) {
                    if (it->second.second < 0) // the controller was away
                        hand(it->second);
                    if (it->second.second >= 0) {
                        const input_event play = made(EV_FF, it->second.second, e.value);
                        if (::write(p.in, &play, sizeof play) < 0)
                            it->second.second = -1;
                    }
                } else if (e.code == FF_GAIN) {
                    const input_event gain = made(EV_FF, FF_GAIN, e.value);
                    [[maybe_unused]] const ssize_t written = ::write(p.in, &gain, sizeof gain);
                }
            }
        }
    }
}

void Remapper::run()
{
    QElapsedTimer clock;
    clock.start();
    qint64 before = 0;
    while (settle()) {
        std::vector<pollfd> wait{ { m_bell, POLLIN, 0 } };
        std::vector<std::pair<size_t, bool>> whose;
        bool moving = false, holding = false;
        for (size_t i = 0; i < m_pads.size(); ++i) {
            const Pad &p = m_pads[i];
            if (p.in >= 0) {
                wait.push_back({ p.in, POLLIN, 0 });
                whose.emplace_back(i, true);
            }
            if (p.out >= 0) {
                wait.push_back({ p.out, POLLIN, 0 });
                whose.emplace_back(i, false);
            }
            moving = moving || p.last.mouseX || p.last.mouseY || p.last.wheel;
            holding = holding || (p.wait && !m_paused);
        }
        ::poll(wait.data(), nfds_t(wait.size()), moving ? tick : holding ? 100 : -1);
        if (wait[0].revents) {
            quint64 rung;
            [[maybe_unused]] const ssize_t n = ::read(m_bell, &rung, sizeof rung);
        }
        for (size_t i = 1; i < wait.size(); ++i)
            if (wait[i].revents) {
                Pad &p = m_pads[whose[i - 1].first];
                whose[i - 1].second ? read(p) : feel(p);
            }
        const qint64 now = clock.elapsed();
        for (Pad &p : m_pads) {
            if (p.wait && !m_paused) {
                if (!p.since)
                    p.since = now + 1;
                if (p.state.resting() || now - p.since > patience) {
                    p.wait = false;
                    give(p, m_layout.apply(p.state));
                }
            }
            // From standing still it starts now, not when the last move was
            move(p, now + 1, moving ? double(std::min<qint64>(now - before, 20)) / 1000 : 0);
        }
        before = now;
    }
}
