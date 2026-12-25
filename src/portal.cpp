#include "portal.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QUrl>

using namespace Qt::StringLiterals;

// a(sa(us)): a name, and patterns (0) for it
struct PortalPattern { uint type = 0; QString text; };
struct PortalFilter { QString name; QList<PortalPattern> patterns; };
Q_DECLARE_METATYPE(PortalPattern)
Q_DECLARE_METATYPE(PortalFilter)

QDBusArgument &operator<<(QDBusArgument &a, const PortalPattern &p) { a.beginStructure(); a << p.type << p.text; a.endStructure(); return a; }
const QDBusArgument &operator>>(const QDBusArgument &a, PortalPattern &p) { a.beginStructure(); a >> p.type >> p.text; a.endStructure(); return a; }
QDBusArgument &operator<<(QDBusArgument &a, const PortalFilter &f) { a.beginStructure(); a << f.name << f.patterns; a.endStructure(); return a; }
const QDBusArgument &operator>>(const QDBusArgument &a, PortalFilter &f) { a.beginStructure(); a >> f.name >> f.patterns; a.endStructure(); return a; }

static const QString portalName = u"org.freedesktop.portal.Desktop"_s, requestInterface = u"org.freedesktop.portal.Request"_s;

void Portal::listen(const QString &path)
{
    m_request = path;
    QDBusConnection::sessionBus().connect(portalName, path, requestInterface, u"Response"_s, this, SLOT(answered(uint,QVariantMap)));
}

void Portal::drop()
{
    if (!m_request.isEmpty())
        QDBusConnection::sessionBus().disconnect(portalName, m_request, requestInterface, u"Response"_s, this, SLOT(answered(uint,QVariantMap)));
    m_request.clear();
}

void Portal::ask(const QString &title, bool folder, const QString &start, const QString &kind, const QStringList &extensions)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        emit missing();
        return;
    }
    [[maybe_unused]] static const bool registered = [] {
        qDBusRegisterMetaType<PortalPattern>();
        qDBusRegisterMetaType<QList<PortalPattern>>();
        qDBusRegisterMetaType<PortalFilter>();
        qDBusRegisterMetaType<QList<PortalFilter>>();
        return true;
    }();
    if (!m_request.isEmpty()) { // only the last one counts
        bus.asyncCall(QDBusMessage::createMethodCall(portalName, m_request, requestInterface, u"Close"_s));
        drop();
    }
    const QString token = u"pelihalli%1"_s.arg(++m_count);
    QString sender = bus.baseService().mid(1);
    sender.replace(u'.', u'_');
    // Listened to before asking, as the answer could be there first
    listen(u"/org/freedesktop/portal/desktop/request/%1/%2"_s.arg(sender, token));

    QVariantMap options{ { u"handle_token"_s, token }, { u"directory"_s, folder }, { u"modal"_s, true } };
    if (!start.isEmpty())
        options.insert(u"current_folder"_s, QFile::encodeName(start) + '\0');
    if (!extensions.isEmpty()) {
        PortalFilter f{ kind, {} };
        for (const QString &e : extensions)
            f.patterns << PortalPattern{ 0, "*."_L1 + e } << PortalPattern{ 0, "*."_L1 + e.toUpper() };
        options.insert(u"filters"_s, QVariant::fromValue(QList<PortalFilter>{ f }));
    }
    QDBusMessage m = QDBusMessage::createMethodCall(portalName, u"/org/freedesktop/portal/desktop"_s, u"org.freedesktop.portal.FileChooser"_s, u"OpenFile"_s);
    m << QString() << title << options;
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, asked = m_request](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> r = *w;
        if (m_request != asked)
            return;
        if (r.isError()) {
            drop();
            emit missing();
        } else if (r.value().path() != m_request) { // old portals choose the path themselves
            drop();
            listen(r.value().path());
        }
    });
}

void Portal::answered(uint response, const QVariantMap &results)
{
    drop();
    const QStringList uris = results.value(u"uris"_s).toStringList();
    const QString path = response == 0 && !uris.isEmpty() ? QUrl(uris.first()).toLocalFile() : QString();
    // 1 is the user's no; 2 is anything else, such as a portal whose dialog couldn't start
    if (!path.isEmpty())
        emit chosen(path);
    else if (response == 2)
        emit missing();
    else
        emit canceled();
}
