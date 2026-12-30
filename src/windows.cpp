#include "windows.h"

#include "hotkey.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

using namespace Qt::StringLiterals;

static QByteArray ask(const QString &program, const QStringList &arguments, bool *ok = nullptr)
{
    QProcess p;
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(program, arguments, QIODevice::ReadOnly);
    const bool done = p.waitForFinished(2000);
    if (ok)
        *ok = done && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    return done ? p.readAllStandardOutput() : QByteArray();
}

bool Windows::works() { return Hotkey::works() || Hotkey::niri(); }

QList<Windows::Window> Windows::fromHyprland(const QByteArray &clients, const QByteArray &active)
{
    const QString front = QJsonDocument::fromJson(active).object().value("address"_L1).toString();
    QList<Window> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(clients).array()) {
        const QJsonObject o = v.toObject();
        if (!o.value("mapped"_L1).toBool(true))
            continue;
        const QString id = o.value("address"_L1).toString();
        out << Window{ id, o.value("title"_L1).toString(), o.value("pid"_L1).toInteger(), !id.isEmpty() && id == front };
    }
    return out;
}

QList<Windows::Window> Windows::fromNiri(const QByteArray &windows)
{
    QList<Window> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(windows).array()) {
        const QJsonObject o = v.toObject();
        out << Window{ QString::number(o.value("id"_L1).toInteger()), o.value("title"_L1).toString(), o.value("pid"_L1).toInteger(), o.value("is_focused"_L1).toBool() };
    }
    return out;
}

QList<Windows::Window> Windows::list()
{
    if (Hotkey::works())
        return fromHyprland(ask(u"hyprctl"_s, { u"-j"_s, u"clients"_s }), ask(u"hyprctl"_s, { u"-j"_s, u"activewindow"_s }));
    return Hotkey::niri() ? fromNiri(ask(u"niri"_s, { u"msg"_s, u"--json"_s, u"windows"_s })) : QList<Window>();
}

bool Windows::focus(const Window &w)
{
    if (Hotkey::works()) {
        const QString which = "address:"_L1 + w.id;
        // With a config in Lua, and as it was before
        return ask(u"hyprctl"_s, { u"dispatch"_s, u"hl.dsp.focus({ window = \"%1\" })"_s.arg(which) }).trimmed() == "ok"
            || ask(u"hyprctl"_s, { u"dispatch"_s, u"focuswindow"_s, which }).trimmed() == "ok";
    }
    bool ok = false;
    if (Hotkey::niri())
        ask(u"niri"_s, { u"msg"_s, u"action"_s, u"focus-window"_s, u"--id"_s, w.id }, &ok);
    return ok;
}
