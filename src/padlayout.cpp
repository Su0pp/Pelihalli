#include "padlayout.h"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

const QStringList &PadState::names()
{
    static const QStringList all{ u"a"_s, u"b"_s, u"x"_s, u"y"_s, u"back"_s, u"guide"_s, u"start"_s, u"leftstick"_s, u"rightstick"_s, u"leftshoulder"_s, u"rightshoulder"_s,
                                  u"dpup"_s, u"dpdown"_s, u"dpleft"_s, u"dpright"_s, u"misc1"_s, u"touchpad"_s, u"paddle1"_s, u"paddle2"_s, u"paddle3"_s, u"paddle4"_s };
    return all;
}

bool PadState::resting() const
{
    return !buttons && std::all_of(std::begin(axes), std::end(axes), [](float v) { return std::abs(v) < 0.5f; });
}

const QList<PadLayout::Key> &PadLayout::keys()
{
    static const QList<Key> all = [] {
        QList<Key> out{ { u"space"_s, u"Space"_s, KEY_SPACE }, { u"enter"_s, u"Enter"_s, KEY_ENTER }, { u"esc"_s, u"Escape"_s, KEY_ESC }, { u"tab"_s, u"Tab"_s, KEY_TAB },
                        { u"shift"_s, u"Shift"_s, KEY_LEFTSHIFT }, { u"ctrl"_s, u"Ctrl"_s, KEY_LEFTCTRL }, { u"alt"_s, u"Alt"_s, KEY_LEFTALT }, { u"backspace"_s, u"Backspace"_s, KEY_BACKSPACE },
                        { u"up"_s, u"Arrow up"_s, KEY_UP }, { u"down"_s, u"Arrow down"_s, KEY_DOWN }, { u"left"_s, u"Arrow left"_s, KEY_LEFT }, { u"right"_s, u"Arrow right"_s, KEY_RIGHT } };
        static constexpr int letters[] = { KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z };
        for (int i = 0; i < 26; ++i)
            out << Key{ QString(QChar(u'a' + i)), QString(QChar(u'A' + i)), letters[i] };
        for (int i = 1; i <= 10; ++i)
            out << Key{ QString::number(i % 10), QString::number(i % 10), KEY_1 + i - 1 };
        for (int i = 1; i <= 12; ++i)
            out << Key{ u"f%1"_s.arg(i), u"F%1"_s.arg(i), i <= 10 ? KEY_F1 + i - 1 : KEY_F11 + i - 11 };
        out << Key{ u"insert"_s, u"Insert"_s, KEY_INSERT } << Key{ u"delete"_s, u"Delete"_s, KEY_DELETE } << Key{ u"home"_s, u"Home"_s, KEY_HOME } << Key{ u"end"_s, u"End"_s, KEY_END }
            << Key{ u"pageup"_s, u"Page up"_s, KEY_PAGEUP } << Key{ u"pagedown"_s, u"Page down"_s, KEY_PAGEDOWN } << Key{ u"rshift"_s, u"Right Shift"_s, KEY_RIGHTSHIFT }
            << Key{ u"rctrl"_s, u"Right Ctrl"_s, KEY_RIGHTCTRL } << Key{ u"altgr"_s, u"Alt Gr"_s, KEY_RIGHTALT } << Key{ u"grave"_s, u"Key above Tab"_s, KEY_GRAVE }
            << Key{ u"minus"_s, u"Key right of 0"_s, KEY_MINUS } << Key{ u"comma"_s, u"Comma"_s, KEY_COMMA } << Key{ u"dot"_s, u"Full stop"_s, KEY_DOT };
        for (int i = 0; i <= 9; ++i) {
            static constexpr int pad[] = { KEY_KP0, KEY_KP1, KEY_KP2, KEY_KP3, KEY_KP4, KEY_KP5, KEY_KP6, KEY_KP7, KEY_KP8, KEY_KP9 };
            out << Key{ u"kp%1"_s.arg(i), u"Keypad %1"_s.arg(i), pad[i] };
        }
        return out;
    }();
    return all;
}

int PadLayout::codeOf(const QString &target)
{
    static const QHash<QString, int> codes = [] {
        QHash<QString, int> out{ { u"mouse:left"_s, BTN_LEFT }, { u"mouse:right"_s, BTN_RIGHT }, { u"mouse:middle"_s, BTN_MIDDLE }, { u"mouse:back"_s, BTN_SIDE }, { u"mouse:forward"_s, BTN_EXTRA } };
        for (const Key &k : keys())
            out.insert("key:"_L1 + k.id, k.code);
        return out;
    }();
    return codes.value(target);
}

static bool isTarget(const QString &to)
{
    return PadState::names().contains(to) || to == "lefttrigger"_L1 || to == "righttrigger"_L1 || to == "none"_L1 || to == "wheel:up"_L1 || to == "wheel:down"_L1 || PadLayout::codeOf(to);
}

PadLayout PadLayout::parse(const QVariantMap &map)
{
    PadLayout l;
    l.on = map.value(u"on"_s).toBool();
    const QVariantMap buttons = map.value(u"buttons"_s).toMap();
    for (auto it = buttons.cbegin(); it != buttons.cend(); ++it)
        if (const QString to = it->toString(); to != it.key() && isTarget(to) && isTarget(it.key()))
            l.buttons.insert(it.key(), to);
    const auto stick = [&map](const QString &name) {
        static const QStringList kinds{ u"left"_s, u"right"_s, u"dpad"_s, u"wasd"_s, u"arrows"_s, u"mouse"_s, u"none"_s };
        const QVariantMap s = map.value(name).toMap();
        const QString to = s.value(u"to"_s).toString();
        return Stick{ kinds.contains(to) && to != name ? to : QString(), std::clamp(s.value(u"dead"_s).toInt(), 0, 60) };
    };
    l.left = stick(u"left"_s);
    l.right = stick(u"right"_s);
    l.speed = std::clamp(map.value(u"speed"_s, 50).toInt(), 1, 100);
    return l;
}

QVariantMap PadLayout::toMap() const
{
    QVariantMap b;
    for (auto it = buttons.cbegin(); it != buttons.cend(); ++it)
        b.insert(it.key(), *it);
    const auto stick = [](const Stick &s) { return QVariantMap{ { u"to"_s, s.to }, { u"dead"_s, s.dead } }; };
    return { { u"on"_s, on }, { u"buttons"_s, b }, { u"left"_s, stick(left) }, { u"right"_s, stick(right) }, { u"speed"_s, speed } };
}

bool PadLayout::isPlain() const { return buttons.isEmpty() && left.to.isEmpty() && right.to.isEmpty() && !left.dead && !right.dead; }

PadLayout::Out PadLayout::apply(const PadState &in) const
{
    Out out;
    const auto give = [&out](const QString &to, float value) {
        const bool down = value > pressed;
        if (to == "lefttrigger"_L1 || to == "righttrigger"_L1) {
            float &a = out.pad.axes[to == "lefttrigger"_L1 ? PadState::LeftTrigger : PadState::RightTrigger];
            a = std::max(a, value);
        } else if (!down || to == "none"_L1) {
            return;
        } else if (to == "wheel:up"_L1 || to == "wheel:down"_L1) {
            out.wheel += to == "wheel:up"_L1 ? 1 : -1;
        } else if (const int code = codeOf(to)) {
            out.keys.insert(code);
        } else if (const qsizetype b = PadState::names().indexOf(to); b >= 0) {
            out.pad.set(int(b));
        }
    };
    const QStringList &names = PadState::names();
    for (int b = 0; b < PadState::ButtonCount; ++b)
        if (in.has(b))
            give(buttons.value(names.at(b), names.at(b)), 1);
    give(buttons.value(u"lefttrigger"_s, u"lefttrigger"_s), in.axes[PadState::LeftTrigger]);
    give(buttons.value(u"righttrigger"_s, u"righttrigger"_s), in.axes[PadState::RightTrigger]);

    const auto move = [&](const Stick &s, const QString &own, float x, float y) {
        // Around the middle nothing counts, and the rest of the way gets the whole range
        const float far = std::min(1.f, std::hypot(x, y)), dead = float(s.dead) / 100;
        if (far <= dead || far == 0) {
            x = y = 0;
        } else if (dead > 0) {
            const float k = (far - dead) / (1 - dead) / std::hypot(x, y);
            x *= k;
            y *= k;
        }
        const QString to = s.to.isEmpty() ? own : s.to;
        if (to == "left"_L1 || to == "right"_L1) {
            const int at = to == "left"_L1 ? PadState::LeftX : PadState::RightX;
            // Both may lead to the same one: the one that's pushed further counts
            if (std::hypot(x, y) >= std::hypot(out.pad.axes[at], out.pad.axes[at + 1])) {
                out.pad.axes[at] = x;
                out.pad.axes[at + 1] = y;
            }
        } else if (to == "mouse"_L1) {
            out.mouseX = std::clamp(out.mouseX + x, -1.f, 1.f);
            out.mouseY = std::clamp(out.mouseY + y, -1.f, 1.f);
        } else if (to != "none"_L1) {
            static const QHash<QString, QStringList> ways{ { u"dpad"_s, { u"dpup"_s, u"dpdown"_s, u"dpleft"_s, u"dpright"_s } },
                                                           { u"wasd"_s, { u"key:w"_s, u"key:s"_s, u"key:a"_s, u"key:d"_s } },
                                                           { u"arrows"_s, { u"key:up"_s, u"key:down"_s, u"key:left"_s, u"key:right"_s } } };
            const QStringList w = ways.value(to);
            if (w.isEmpty())
                return;
            give(w.at(0), -y);
            give(w.at(1), y);
            give(w.at(2), -x);
            give(w.at(3), x);
        }
    };
    move(left, u"left"_s, in.axes[PadState::LeftX], in.axes[PadState::LeftY]);
    move(right, u"right"_s, in.axes[PadState::RightX], in.axes[PadState::RightY]);
    return out;
}

PadLayout PadLayout::preset(const QString &name)
{
    PadLayout l;
    l.on = true;
    if (name == "swapped"_L1) {
        l.buttons = { { u"a"_s, u"b"_s }, { u"b"_s, u"a"_s }, { u"x"_s, u"y"_s }, { u"y"_s, u"x"_s } };
    } else if (name == "mouse"_L1) { // as most games with WASD have it
        l.left = { u"wasd"_s, 10 };
        l.right = { u"mouse"_s, 10 };
        l.buttons = { { u"righttrigger"_s, u"mouse:left"_s }, { u"lefttrigger"_s, u"mouse:right"_s }, { u"a"_s, u"key:space"_s }, { u"b"_s, u"key:ctrl"_s }, { u"x"_s, u"key:r"_s }, { u"y"_s, u"key:e"_s },
                      { u"leftshoulder"_s, u"wheel:down"_s }, { u"rightshoulder"_s, u"wheel:up"_s }, { u"leftstick"_s, u"key:shift"_s }, { u"rightstick"_s, u"key:f"_s }, { u"start"_s, u"key:esc"_s }, { u"back"_s, u"key:tab"_s },
                      { u"dpup"_s, u"key:1"_s }, { u"dpright"_s, u"key:2"_s }, { u"dpdown"_s, u"key:3"_s }, { u"dpleft"_s, u"key:4"_s } };
    } else if (name == "arrows"_L1) { // for older and smaller ones
        l.left = { u"arrows"_s, 10 };
        l.buttons = { { u"dpup"_s, u"key:up"_s }, { u"dpdown"_s, u"key:down"_s }, { u"dpleft"_s, u"key:left"_s }, { u"dpright"_s, u"key:right"_s }, { u"a"_s, u"key:z"_s }, { u"b"_s, u"key:x"_s }, { u"x"_s, u"key:c"_s },
                      { u"y"_s, u"key:v"_s }, { u"leftshoulder"_s, u"key:shift"_s }, { u"rightshoulder"_s, u"key:space"_s }, { u"start"_s, u"key:enter"_s }, { u"back"_s, u"key:esc"_s } };
    }
    return l;
}
