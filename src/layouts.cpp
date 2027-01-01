#include "layouts.h"

#include "game.h"
#include "remapper.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

PadMaker *Layouts::maker = nullptr;

QString Layouts::file() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/pelihalli/layouts.json"_L1; }

Layouts::Layouts(QObject *parent) : QObject(parent)
{
    QFile f(file());
    const QJsonObject all = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    for (auto it = all.begin(); it != all.end(); ++it)
        m_all.insert(it.key(), PadLayout::parse(it->toObject().toVariantMap()));
}

bool Layouts::allowed() const { return Remapper::available(); }

// The same rule as Steam's own package has. Its number has to be below 73, where the rights are given out.
QString Layouts::command()
{
    return u"echo 'KERNEL==\"uinput\", SUBSYSTEM==\"misc\", TAG+=\"uaccess\", OPTIONS+=\"static_node=uinput\"' | sudo tee /etc/udev/rules.d/70-pelihalli.rules && sudo modprobe uinput && sudo udevadm control --reload && sudo udevadm trigger /dev/uinput"_s;
}

QVariantMap Layouts::of(const QString &id, int) const { return m_all.value(id).toMap(); }

void Layouts::set(const QString &id, const QVariantMap &layout)
{
    const PadLayout l = PadLayout::parse(layout);
    if (!l.on && l.isPlain())
        m_all.remove(id);
    else
        m_all.insert(id, l);
    save();
    if (id == m_active && maker)
        maker->changeLayout(l.on ? l : PadLayout()); // the game only knows this controller now
    ++m_revision;
    emit changed();
}

void Layouts::save() const
{
    QJsonObject all;
    for (auto it = m_all.cbegin(); it != m_all.cend(); ++it)
        all.insert(it.key(), QJsonObject::fromVariantMap(it->toMap()));
    QDir().mkpath(QFileInfo(file()).path());
    QSaveFile f(file());
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(all).toJson()) < 0 || !f.commit())
        qWarning("The controller layouts couldn't be saved: %s", qPrintable(f.errorString()));
}

QVariantMap Layouts::preset(const QString &name) { return PadLayout::preset(name).toMap(); }

QVariantList Layouts::keys()
{
    QVariantList out;
    for (const PadLayout::Key &k : PadLayout::keys())
        out << QVariantMap{ { u"value"_s, "key:"_L1 + k.id }, { u"label"_s, k.name } };
    return out;
}

bool Layouts::covers(const Game &g) { return g.kind == "game"_L1 && g.source != "steam"_L1 && !g.emulated() && !g.isLauncher() && !g.fromLauncher(); }

void Layouts::begin(const Game &g, QProcessEnvironment &env)
{
    const PadLayout l = m_all.value(g.id);
    if (!l.on || !maker || !covers(g))
        return;
    if (!allowed()) {
        emit failed(tr("The controller layout of %1 isn't used, as the system doesn't let Pelihalli make a controller. Controller layout… in its menu says how to allow it.").arg(g.name));
        return;
    }
    const QStringList ignored = maker->beginLayout(l);
    if (ignored.isEmpty())
        return;
    m_active = g.id;
    // SDL goes by this, and so does Proton for all of its ways to find controllers
    const QString name = u"SDL_GAMECONTROLLER_IGNORE_DEVICES"_s, before = env.value(name);
    env.insert(name, before.isEmpty() ? ignored.join(u',') : before + u',' + ignored.join(u','));
}

void Layouts::follow(const QList<Game> &running)
{
    if (!maker)
        return;
    const auto on = [&running](const QString &id) { return std::any_of(running.cbegin(), running.cend(), [&id](const Game &g) { return g.id == id; }); };
    if (!m_active.isEmpty() && !on(m_active)) {
        m_active.clear();
        maker->endLayout();
    }
    // One that was on already when Pelihalli started
    if (m_active.isEmpty())
        for (const Game &g : running)
            if (m_all.value(g.id).on && covers(g) && allowed() && !maker->beginLayout(m_all.value(g.id)).isEmpty()) {
                m_active = g.id;
                break;
            }
}
