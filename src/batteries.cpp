#include "batteries.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>

#include <memory>

using namespace Qt::StringLiterals;

static const QString upower = u"org.freedesktop.UPower"_s;

Batteries::Batteries(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(15000);
    connect(&m_timer, &QTimer::timeout, this, &Batteries::look);
}

void Batteries::setWatching(bool on)
{
    if (on == m_timer.isActive())
        return;
    if (on) {
        m_timer.start();
        look();
    } else {
        m_timer.stop();
    }
    emit changed();
}

QVariantMap Batteries::parse(const QVariantMap &d)
{
    const uint type = d.value(u"Type"_s).toUInt();
    if (type == 1 || type == 3 || type == 4 || !d.value(u"IsPresent"_s, true).toBool()) // a cable, a backup supply, a screen
        return {};
    double percent = d.value(u"Percentage"_s).toDouble();
    // Some only tell roughly: 3 low, 4 critical, 6 normal, 7 high, 8 full
    static const QHash<uint, int> levels{ { 3, 25 }, { 4, 5 }, { 6, 60 }, { 7, 80 }, { 8, 100 } };
    if (const int level = levels.value(d.value(u"BatteryLevel"_s).toUInt()); level && percent <= 0)
        percent = level;
    const uint state = d.value(u"State"_s).toUInt();
    if (percent <= 0 && state == 0) // it's off
        return {};
    static const QHash<uint, QString> kinds{ { 5, u"mouse"_s }, { 6, u"keyboard"_s }, { 8, u"phone"_s }, { 12, u"gamepad"_s }, { 14, u"mouse"_s }, { 17, u"headset"_s }, { 19, u"headset"_s } };
    const QString kind = type == 2 && d.value(u"PowerSupply"_s).toBool() ? u"laptop"_s : kinds.value(type, u"other"_s);
    return { { u"kind"_s, kind }, { u"model"_s, d.value(u"Model"_s).toString().trimmed() }, { u"percent"_s, qBound(0, qRound(percent), 100) }, { u"charging"_s, state == 1 || state == 5 } };
}

QVariantList Batteries::fromKernel(const QString &folder)
{
    QVariantList out;
    const QDir dir(folder);
    for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto read = [&](const QString &file) { QFile f(dir.filePath(name + u'/' + file)); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString(); };
        bool ok = false;
        const int percent = read(u"capacity"_s).toInt(&ok);
        if (!ok || read(u"type"_s) != "Battery"_L1)
            continue;
        out << QVariantMap{ { u"kind"_s, read(u"scope"_s) == "Device"_L1 ? u"other"_s : u"laptop"_s }, { u"model"_s, read(u"model_name"_s) }, { u"percent"_s, qBound(0, percent, 100) }, { u"charging"_s, read(u"status"_s) == "Charging"_L1 } };
    }
    return out;
}

void Batteries::show(QVariantList found)
{
    m_asking = false;
    static const QStringList order{ u"laptop"_s, u"gamepad"_s, u"headset"_s, u"mouse"_s, u"keyboard"_s, u"phone"_s, u"other"_s };
    std::stable_sort(found.begin(), found.end(), [](const QVariant &a, const QVariant &b) { return order.indexOf(a.toMap().value(u"kind"_s).toString()) < order.indexOf(b.toMap().value(u"kind"_s).toString()); });
    if (found == m_all)
        return;
    m_all = found;
    emit changed();
}

void Batteries::look()
{
    if (std::exchange(m_asking, true))
        return;
    QDBusConnection bus = QDBusConnection::systemBus();
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(QDBusMessage::createMethodCall(upower, u"/org/freedesktop/UPower"_s, upower, u"EnumerateDevices"_s), 3000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QList<QDBusObjectPath>> devices = *w;
        if (devices.isError() || devices.value().isEmpty()) {
            show(fromKernel());
            return;
        }
        struct Found { int left; QMap<QString, QVariant> all; };
        const auto found = std::make_shared<Found>();
        const QList<QDBusObjectPath> paths = devices.value();
        found->left = int(paths.size());
        for (const QDBusObjectPath &path : paths) {
            QDBusMessage ask = QDBusMessage::createMethodCall(upower, path.path(), u"org.freedesktop.DBus.Properties"_s, u"GetAll"_s);
            ask << upower + ".Device"_L1;
            auto *d = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(ask, 3000), this);
            connect(d, &QDBusPendingCallWatcher::finished, this, [this, found, p = path.path()](QDBusPendingCallWatcher *d) {
                d->deleteLater();
                if (const QDBusPendingReply<QVariantMap> r = *d; r.isValid())
                    if (const QVariantMap m = parse(r.value()); !m.isEmpty())
                        found->all.insert(p, m);
                if (--found->left == 0)
                    show(found->all.values());
            });
        }
    });
}
