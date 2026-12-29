#include "desktop.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

using namespace Qt::StringLiterals;

static const QString trayService = u"org.kde.StatusNotifierWatcher"_s;
static const QString ownName = u"io.github.su0pp.Pelihalli"_s, ownPath = u"/io/github/su0pp/Pelihalli"_s;

TrayHost::TrayHost(QObject *parent)
    : QObject(parent), m_watcher(trayService, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange)
{
    m_again.setSingleShot(true);
    m_again.setInterval(500);
    connect(&m_again, &QTimer::timeout, this, &TrayHost::ask);
    connect(&m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &owner) {
        setReady(false); // a new one doesn't know the icon yet
        m_tries = 0;
        if (owner.isEmpty())
            m_again.stop();
        else
            m_again.start();
    });
    if (QDBusConnection::sessionBus().isConnected())
        ask();
}

void TrayHost::ask()
{
    QDBusMessage get = QDBusMessage::createMethodCall(trayService, u"/StatusNotifierWatcher"_s, u"org.freedesktop.DBus.Properties"_s, u"Get"_s);
    get << trayService << u"IsStatusNotifierHostRegistered"_s;
    get.setAutoStartService(false);
    auto *reply = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(get, 5000), this);
    connect(reply, &QDBusPendingCallWatcher::finished, this, [this, reply] {
        reply->deleteLater();
        const QDBusPendingReply<QDBusVariant> answer = *reply;
        if (answer.isError())
            return; // there's no tray; if one comes, the watcher tells
        if (answer.value().variant().toBool())
            setReady(true);
        else if (++m_tries < 20) // the bar may still be starting
            m_again.start();
    });
}

void TrayHost::setReady(bool ready)
{
    if (m_ready == ready)
        return;
    m_ready = ready;
    emit readyChanged();
}

QString TrayHost::menuText(const QString &name)
{
    QString out = name.simplified();
    if (out.size() > 44)
        out = out.left(43).trimmed() + u'…';
    return out.replace(u'&', "&&"_L1);
}

static QDBusMessage toLogind(const QString &method)
{
    return QDBusMessage::createMethodCall(u"org.freedesktop.login1"_s, u"/org/freedesktop/login1"_s, u"org.freedesktop.login1.Manager"_s, method);
}

Power::Power(QObject *parent) : QObject(parent)
{
    const QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected())
        return;
    for (const QString &what : { u"Suspend"_s, u"Reboot"_s, u"PowerOff"_s }) {
        auto *w = new QDBusPendingCallWatcher(bus.asyncCall(toLogind("Can"_L1 + what)), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, what](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            // "challenge" would need a password
            if (const QDBusPendingReply<QString> r = *w; r.isValid() && r.value() == "yes"_L1) {
                m_can << what;
                emit canChanged();
            }
        });
    }
}

void Power::ask(const QString &what)
{
    if (m_can.contains(what))
        QDBusConnection::systemBus().asyncCall(toLogind(what) << false);
}

void Instance::leave() { QDBusConnection::sessionBus().unregisterService(ownName); }

bool Instance::begin(const QString &game, bool couch)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return true;
    // Before the name, so that whoever sees the name can already call it
    bus.registerObject(ownPath, this, QDBusConnection::ExportScriptableSlots);
    const auto got = bus.interface()->registerService(ownName, QDBusConnectionInterface::DontQueueService, QDBusConnectionInterface::DontAllowReplacement);
    if (!got.isValid() || got.value() == QDBusConnectionInterface::ServiceRegistered)
        return true;
    QDBusMessage show = QDBusMessage::createMethodCall(ownName, ownPath, ownName, !game.isEmpty() ? u"Play"_s : couch ? u"Couch"_s : u"Show"_s);
    if (!game.isEmpty())
        show << game;
    show << qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
    // One that doesn't answer is stuck or just closing: better a second window than none
    return bus.call(show, QDBus::Block, 5000).type() != QDBusMessage::ReplyMessage;
}

static bool askRunning(const QString &method)
{
    QDBusMessage ask = QDBusMessage::createMethodCall(ownName, ownPath, ownName, method);
    ask.setAutoStartService(false);
    return QDBusConnection::sessionBus().call(ask, QDBus::Block, 5000).type() == QDBusMessage::ReplyMessage;
}

bool Instance::screenshot() { return askRunning(u"Screenshot"_s); }
bool Instance::overlay() { return askRunning(u"Overlay"_s); }
bool Instance::record() { return askRunning(u"Record"_s); }
bool Instance::replay() { return askRunning(u"Replay"_s); }

void Instance::Screenshot() { emit screenshotAsked(); }
void Instance::Overlay() { emit overlayAsked(); }
void Instance::Record() { emit recordAsked(); }
void Instance::Replay() { emit replayAsked(); }

void Instance::Show(const QString &activation)
{
    if (!activation.isEmpty())
        qputenv("XDG_ACTIVATION_TOKEN", activation.toUtf8()); // Qt passes it on when the window asks for focus
    emit showAsked();
}

void Instance::Couch(const QString &activation)
{
    if (!activation.isEmpty())
        qputenv("XDG_ACTIVATION_TOKEN", activation.toUtf8());
    emit couchAsked();
}

void Instance::Play(const QString &game, const QString &activation)
{
    if (!activation.isEmpty())
        qputenv("XDG_ACTIVATION_TOKEN", activation.toUtf8());
    emit playAsked(game);
}
