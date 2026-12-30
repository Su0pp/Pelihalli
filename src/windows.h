#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// Other programs' windows, where the compositor tells about them: Hyprland and niri. Wayland doesn't
// let a program come to the front by itself, so it's the compositor that's asked.
namespace Windows {

struct Window
{
    QString id; // Hyprland's address, or niri's number
    QString title;
    qint64 pid = 0;
    bool focused = false;
};

bool works();
QList<Window> list();           // waits for the answer, so it belongs on a thread
bool focus(const Window &window);

// Public for the tests
QList<Window> fromHyprland(const QByteArray &clients, const QByteArray &active);
QList<Window> fromNiri(const QByteArray &windows);

} // namespace Windows
