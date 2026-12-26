#include "windowwatch.h"

#include <QRegularExpression>

using namespace Qt::StringLiterals;

WindowWatch::WindowWatch(QObject *parent) : QObject(parent)
{
    m_gone.setSingleShot(true);
    connect(&m_gone, &QTimer::timeout, this, [this] {
        if (m_open.isEmpty())
            emit gone(m_played);
    });
    connect(&m_socket, &QLocalSocket::connected, this, [this] { setWorks(true); });
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] { setWorks(false); });
    connect(&m_socket, &QLocalSocket::readyRead, this, [this] {
        while (m_socket.canReadLine())
            event(QString::fromUtf8(m_socket.readLine()).chopped(1));
    });
}

void WindowWatch::setWorks(bool works)
{
    if (works != m_works) {
        m_works = works;
        emit worksChanged();
    }
}

void WindowWatch::setWatching(bool on)
{
    if (on == m_watching)
        return;
    m_watching = on;
    m_open.clear();
    m_new.clear();
    m_played = false;
    m_clock.start();
    m_gone.stop();
    m_socket.abort();
    const QString instance = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    if (on && !instance.isEmpty())
        m_socket.connectToServer(qEnvironmentVariable("XDG_RUNTIME_DIR") + "/hypr/"_L1 + instance + "/.socket2.sock"_L1, QIODevice::ReadOnly);
    emit watchingChanged();
}

void WindowWatch::add(const QString &address, qint64 since)
{
    m_gone.stop();
    const bool first = m_open.isEmpty();
    m_open.insert(address, since);
    if (first)
        emit appeared();
}

void WindowWatch::event(const QString &line)
{
    if (!m_watching)
        return;
    if (line.startsWith("openwindow>>"_L1)) { // address, workspace, class, title
        static const QRegularExpression setup(u"\\bwine\\b|redistributable|directx|\\.net\\b|\\bsetup\\b|\\binstall"_s, QRegularExpression::CaseInsensitiveOption);
        const QString data = line.mid(12), address = data.section(u',', 0, 0), kind = data.section(u',', 2, 2), title = data.section(u',', 3);
        if (kind == "pelihalli"_L1 || (kind == "steam"_L1 && title == "Steam"_L1))
            return;
        const int n = ++m_count;
        m_new.insert(address, n);
        QTimer::singleShot(kind == "steam"_L1 ? (m_quick ? 400 : dialogDelay) : title.contains(setup) ? setupDelay : openDelay, this, [this, address, n, since = m_clock.elapsed()] {
            if (m_new.value(address) == n) {
                m_new.remove(address);
                add(address, since);
            }
        });
    } else if (line.startsWith("closewindow>>"_L1)) {
        const QString address = line.mid(13);
        m_new.remove(address);
        const auto it = m_open.constFind(address);
        if (it == m_open.constEnd())
            return;
        m_played = m_played || m_clock.elapsed() - *it >= gameAge;
        m_open.erase(it);
        if (m_open.isEmpty())
            m_gone.start(m_played || m_quick ? goneDelay : waitDelay);
    }
}
