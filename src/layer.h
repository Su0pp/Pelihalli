#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QQuickWindow>

// Windows that sit on top of everything, a game in full screen included, on Wayland desktops with the
// layer-shell protocol: Hyprland, niri, Sway, KDE and others, but not GNOME.
class Layer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool works READ works CONSTANT)
public:
    using QObject::QObject;
    static bool works();
    // Makes `window` one that only shows something: it's on the left edge of the screen that's in use, at
    // the "top", "middle" or "bottom", and neither the keyboard nor the mouse notice it. To be called
    // before it's shown for the first time, and again when the place changes.
    Q_INVOKABLE static bool put(QQuickWindow *window, const QString &place, int margin);
    // Makes it one over the whole screen, which gets the keyboard while it's shown
    Q_INVOKABLE static bool cover(QQuickWindow *window);
};
