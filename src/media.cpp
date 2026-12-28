#include "media.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QUrl>

using namespace Qt::StringLiterals;

static const QString prefix = u"org.mpris.MediaPlayer2."_s, path = u"/org/mpris/MediaPlayer2"_s, playerPart = u"org.mpris.MediaPlayer2.Player"_s, properties = u"org.freedesktop.DBus.Properties"_s;

Media::Media(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &Media::look);
    m_soon.setSingleShot(true);
    m_soon.setInterval(200);
    connect(&m_soon, &QTimer::timeout, this, &Media::look);
}

void Media::setWatching(bool on)
{
    if (on == m_timer.isActive())
        return;
    if (on) {
        m_chosen = false;
        m_timer.start();
        look();
    } else {
        m_timer.stop();
    }
    emit changed();
}

QStringList Media::wanted(const QStringList &names)
{
    QStringList out;
    for (const QString &n : names)
        if (n.startsWith(prefix) && !n.startsWith(prefix + "playerctld"_L1))
            out << n;
    // KDE's add-on tells about the browser as well, and knows more
    if (out.contains(prefix + "plasma-browser-integration"_L1))
        out.removeIf([](const QString &n) {
            const QString name = n.mid(prefix.size());
            for (const char *b : { "firefox", "chromium", "chrome", "brave", "vivaldi", "zen", "edge", "librewolf", "opera" })
                if (name.startsWith(QLatin1String(b)))
                    return true;
            return false;
        });
    out.sort();
    return out;
}

void Media::look()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s, u"/org/freedesktop/DBus"_s, u"org.freedesktop.DBus"_s, u"ListNames"_s), 2000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QStringList> names = *w;
        if (names.isError())
            return;
        m_services = wanted(names.value());
        const auto gone = [this](const auto &it) { return !m_services.contains(it.key()); };
        m_known.removeIf(gone);
        m_names.removeIf(gone);
        m_tracks.removeIf(gone);
        m_pids.removeIf(gone);
        for (const QString &s : std::as_const(m_services))
            ask(s);
        choose();
    });
}

void Media::ask(const QString &service)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!m_names.contains(service)) {
        m_names.insert(service, {});
        QDBusMessage name = QDBusMessage::createMethodCall(service, path, properties, u"Get"_s);
        name << u"org.mpris.MediaPlayer2"_s << u"Identity"_s;
        auto *w = new QDBusPendingCallWatcher(bus.asyncCall(name, 2000), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, service](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            if (const QDBusPendingReply<QDBusVariant> r = *w; r.isValid())
                m_names[service] = r.value().variant().toString();
        });
        QDBusMessage pid = QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s, u"/org/freedesktop/DBus"_s, u"org.freedesktop.DBus"_s, u"GetConnectionUnixProcessID"_s);
        pid << service;
        auto *p = new QDBusPendingCallWatcher(bus.asyncCall(pid, 2000), this);
        connect(p, &QDBusPendingCallWatcher::finished, this, [this, service](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            if (const QDBusPendingReply<uint> r = *w; r.isValid())
                m_pids[service] = r.value();
        });
    }
    QDBusMessage all = QDBusMessage::createMethodCall(service, path, properties, u"GetAll"_s);
    all << playerPart;
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(all, 2000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, service](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QVariantMap> r = *w;
        QVariantMap m = r.isValid() ? parse(r.value()) : QVariantMap();
        if (m.isEmpty()) {
            m_known.remove(service);
        } else {
            m_tracks[service] = m.take(u"track"_s).toString();
            m[u"service"_s] = service;
            m[u"player"_s] = m_names.value(service);
            m_known[service] = m;
        }
        choose();
    });
}

QVariantMap Media::parse(const QVariantMap &p)
{
    const QVariant raw = p.value(u"Metadata"_s);
    const QVariantMap meta = raw.canConvert<QDBusArgument>() ? qdbus_cast<QVariantMap>(raw.value<QDBusArgument>()) : raw.toMap();
    const QString status = p.value(u"PlaybackStatus"_s).toString();
    QString title = meta.value(u"xesam:title"_s).toString();
    if (status == "Stopped"_L1 || status.isEmpty() || (title.isEmpty() && meta.value(u"xesam:url"_s).toString().isEmpty()))
        return {};
    if (title.isEmpty())
        title = QUrl(meta.value(u"xesam:url"_s).toString()).fileName();
    const QVariant artist = meta.value(u"xesam:artist"_s);
    const QString by = (artist.canConvert<QDBusArgument>() ? qdbus_cast<QStringList>(artist.value<QDBusArgument>()) : artist.toStringList()).join(u", "_s);
    // Only pictures from this computer or the web are loaded
    const QUrl art(meta.value(u"mpris:artUrl"_s).toString());
    const double length = meta.value(u"mpris:length"_s).toDouble() / 1e6, position = p.value(u"Position"_s).toDouble() / 1e6;
    const bool playing = status == "Playing"_L1;
    const QVariant track = meta.value(u"mpris:trackid"_s);
    return { { u"title"_s, title }, { u"artist"_s, by }, { u"art"_s, art.isLocalFile() || art.scheme() == "https"_L1 || art.scheme() == "http"_L1 ? art.toString() : QString() }, { u"playing"_s, playing },
             { u"length"_s, length > 0 && position >= 0 && position <= length + 2 ? length : 0.0 }, { u"position"_s, qBound(0.0, position, qMax(0.0, length)) },
             { u"seekable"_s, p.value(u"CanSeek"_s).toBool() && length > 0 }, { u"next"_s, p.value(u"CanGoNext"_s, true).toBool() }, { u"previous"_s, p.value(u"CanGoPrevious"_s, true).toBool() },
             { u"track"_s, track.canConvert<QDBusObjectPath>() ? track.value<QDBusObjectPath>().path() : track.toString() } };
}

void Media::choose()
{
    const auto plays = [this](const QString &s) { return m_known.value(s).value(u"playing"_s).toBool(); };
    if (!(m_known.contains(m_current) && (m_chosen || plays(m_current)))) {
        QString best = m_known.contains(m_current) ? m_current : QString();
        for (const QString &s : std::as_const(m_services))
            if (m_known.contains(s) && (best.isEmpty() || (plays(s) && !plays(best))))
                best = s;
        m_current = best;
        m_chosen = false;
    }
    emit changed();
}

void Media::another()
{
    QStringList there = m_services;
    there.removeIf([this](const QString &s) { return !m_known.contains(s); });
    if (there.size() < 2)
        return;
    m_current = there.at((there.indexOf(m_current) + 1) % there.size());
    m_chosen = true;
    emit changed();
}

void Media::command(const QString &method, const QVariantList &arguments)
{
    if (m_current.isEmpty())
        return;
    QDBusMessage m = QDBusMessage::createMethodCall(m_current, path, playerPart, method);
    m.setArguments(arguments);
    QDBusConnection::sessionBus().asyncCall(m, 2000);
    m_soon.start();
}

void Media::seek(double seconds)
{
    QVariantMap &m = m_known[m_current];
    if (m_current.isEmpty() || !m.value(u"seekable"_s).toBool())
        return;
    const double to = qBound(0.0, seconds, m.value(u"length"_s).toDouble()), from = m.value(u"position"_s).toDouble();
    const QString track = m_tracks.value(m_current);
    m[u"position"_s] = to; // shown at once
    emit changed();
    if (track.startsWith(u'/') && track != "/org/mpris/MediaPlayer2/TrackList/NoTrack"_L1)
        command(u"SetPosition"_s, { QVariant::fromValue(QDBusObjectPath(track)), qint64(to * 1e6) });
    else
        command(u"Seek"_s, { qint64((to - from) * 1e6) });
}
