#pragma once

#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// What a controller's buttons and sticks do in a game: another button, a key, or the mouse.
// Only the thinking; Remapper has the devices.

// A controller at one moment, by position as SDL names them
struct PadState
{
    enum Button { A, B, X, Y, Back, Guide, Start, LeftStick, RightStick, LeftShoulder, RightShoulder, Up, Down, Left, Right, Misc, Touchpad, Paddle1, Paddle2, Paddle3, Paddle4, ButtonCount };
    enum Axis { LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger, AxisCount };
    quint32 buttons = 0;
    float axes[AxisCount] = {}; // -1–1, triggers 0–1

    bool has(int b) const { return buttons & (1u << b); }
    void set(int b, bool on = true) { on ? buttons |= 1u << b : buttons &= ~(1u << b); }
    bool resting() const;
    bool operator==(const PadState &) const = default;
    static const QStringList &names(); // of the buttons: "a", "leftshoulder", "dpup"…
};

class PadLayout
{
public:
    struct Stick { QString to; int dead = 0; }; // "" as it is; or "left", "right", "dpad", "wasd", "arrows", "mouse", "none". `dead` is percent
    bool on = false;
    // By name, also "lefttrigger" and "righttrigger": "" as it is, another name, "key:w", "mouse:left", "wheel:up" or "none"
    QHash<QString, QString> buttons;
    Stick left, right;
    int speed = 50; // of the mouse, 1–100

    static PadLayout parse(const QVariantMap &map);
    QVariantMap toMap() const;
    bool isPlain() const; // changes nothing

    struct Out
    {
        PadState pad;
        QSet<int> keys;            // the kernel's codes, mouse buttons too
        float mouseX = 0, mouseY = 0; // -1–1
        int wheel = 0;             // 1 up, -1 down
        bool operator==(const Out &) const = default;
    };
    Out apply(const PadState &state) const;

    // Keys that can be chosen: { "w", "W", code }
    struct Key { QString id, name; int code; };
    static const QList<Key> &keys();
    static int codeOf(const QString &target); // of "key:w" and "mouse:left"; 0 for the rest
    static PadLayout preset(const QString &name); // "swapped", "mouse", "arrows"
    static constexpr float pressed = 0.35f; // how far a trigger or stick goes to count as a button
};
