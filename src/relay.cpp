#include "relay.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QPointer>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

using namespace Qt::StringLiterals;

namespace {
constexpr int tick = 40;                    // ms between two portions
constexpr qint64 most = 1024 * 1024;        // kept for a side that's slower
constexpr qint64 mostLimited = 128 * 1024;  // so that a limit isn't overrun at first
constexpr qsizetype longestHead = 64 * 1024;
}

// One connection: a program on one side, a server on the other
class Tunnel : public QObject
{
    Q_OBJECT
public:
    Tunnel(QTcpSocket *client, const QByteArray &password, const bool *limited, QObject *parent) : QObject(parent), m_client(client), m_password(password), m_limited(limited)
    {
        client->setParent(this);
        connect(client, &QTcpSocket::readyRead, this, &Tunnel::fromClient);
        connect(client, &QTcpSocket::bytesWritten, this, [this] {
            if (!*m_limited)
                give(most);
        });
        connect(client, &QTcpSocket::disconnected, this, &QObject::deleteLater);
    }

    // Passes on up to so many bytes of the answer; how many it were
    qint64 give(qint64 bytes)
    {
        if (!m_open || !m_server)
            return 0;
        const qint64 room = most - m_client->bytesToWrite();
        const QByteArray some = room > 0 && bytes > 0 ? m_server->read(std::min(bytes, room)) : QByteArray();
        if (!some.isEmpty())
            m_client->write(some);
        if (m_server->state() == QAbstractSocket::UnconnectedState && m_server->bytesAvailable() == 0)
            m_client->disconnectFromHost(); // once all of it is written
        return some.size();
    }
    bool waiting() const { return m_open && m_server && m_server->bytesAvailable() > 0 && m_client->bytesToWrite() < most; }
    void fitBuffer()
    {
        if (m_server)
            m_server->setReadBufferSize(*m_limited ? mostLimited : most);
        if (m_open && *m_limited && m_server) // the system's own is much larger
            m_server->setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, int(mostLimited));
    }

private:
    void refuse(const QByteArray &why)
    {
        m_client->write("HTTP/1.1 " + why + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        m_client->disconnectFromHost();
    }
    void fromClient()
    {
        if (m_server) {
            toServer();
            return;
        }
        m_head += m_client->readAll();
        const qsizetype end = m_head.indexOf("\r\n\r\n");
        if (end < 0) {
            if (m_head.size() > longestHead)
                refuse("431 Too Large");
            return;
        }
        QList<QByteArray> lines = m_head.first(end).split('\n');
        const QByteArray rest = m_head.sliced(end + 4);
        const QList<QByteArray> first = lines.takeFirst().trimmed().split(' ');
        const QByteArray wanted = "Basic " + ("pelihalli:" + m_password).toBase64();
        bool known = false;
        QByteArray others;
        for (const QByteArray &l : std::as_const(lines)) {
            const QByteArray line = l.trimmed(), name = line.first(std::max<qsizetype>(0, line.indexOf(':'))).toLower();
            if (name == "proxy-authorization")
                known = line.sliced(name.size() + 1).trimmed() == wanted;
            else if (!name.startsWith("proxy-") && name != "connection" && name != "keep-alive")
                others += line + "\r\n";
        }
        if (first.size() != 3) {
            refuse("400 Bad Request");
            return;
        }
        if (!known) { // it may ask again, with the password
            m_head = rest;
            m_client->write("HTTP/1.1 407 Proxy Authentication Required\r\nProxy-Authenticate: Basic realm=\"Pelihalli\"\r\nContent-Length: 0\r\n\r\n");
            return;
        }
        QUrl to;
        const bool tunnel = first[0] == "CONNECT";
        if (tunnel) {
            to = QUrl(u"https://"_s + QString::fromLatin1(first[1]));
            m_before = rest;
        } else {
            to = QUrl::fromEncoded(first[1]);
            QByteArray path = to.path(QUrl::FullyEncoded).toLatin1();
            if (path.isEmpty())
                path = "/";
            if (to.hasQuery())
                path += '?' + to.query(QUrl::FullyEncoded).toLatin1();
            // One question for each connection, since the next could be for another server
            m_before = first[0] + ' ' + path + ' ' + first[2] + "\r\n" + others + "Connection: close\r\n\r\n" + rest;
        }
        if (to.host().isEmpty() || (!tunnel && to.scheme() != "http"_L1)) {
            refuse("400 Bad Request");
            return;
        }
        m_head.clear();
        m_server = new QTcpSocket(this);
        fitBuffer();
        // The user may need a proxy as well
        for (const QNetworkProxy &p : QNetworkProxyFactory::systemProxyForQuery(QNetworkProxyQuery(to))) {
            if (p.type() == QNetworkProxy::HttpCachingProxy)
                m_server->setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, p.hostName(), p.port(), p.user(), p.password()));
            else
                m_server->setProxy(p.type() == QNetworkProxy::DefaultProxy ? QNetworkProxy(QNetworkProxy::NoProxy) : p);
            break;
        }
        connect(m_server, &QTcpSocket::connected, this, [this, tunnel] {
            m_open = true;
            fitBuffer();
            if (tunnel)
                m_client->write("HTTP/1.1 200 Connection established\r\n\r\n");
            m_server->write(std::exchange(m_before, {}));
            toServer();
        });
        connect(m_server, &QTcpSocket::readyRead, this, [this] {
            if (!*m_limited)
                give(most);
        });
        connect(m_server, &QTcpSocket::bytesWritten, this, &Tunnel::toServer);
        connect(m_server, &QTcpSocket::errorOccurred, this, [this] {
            if (!m_open)
                refuse("502 Bad Gateway");
        });
        connect(m_server, &QTcpSocket::disconnected, this, [this] {
            if (!*m_limited)
                give(most);
        });
        m_server->connectToHost(to.host(), quint16(to.port(tunnel ? 443 : 80)));
    }
    void toServer()
    {
        if (m_open && m_client->bytesAvailable() > 0 && m_server->bytesToWrite() < most)
            m_server->write(m_client->read(most));
    }

    QTcpSocket *m_client, *m_server = nullptr;
    QByteArray m_password, m_head, m_before;
    const bool *m_limited;
    bool m_open = false;
};

class RelayServer : public QObject
{
    Q_OBJECT
public:
    explicit RelayServer(const QByteArray &password) : m_password(password) {}

public:
    quint16 begin()
    {
        m_server = new QTcpServer(this);
        connect(m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = m_server->nextPendingConnection()) {
                auto *t = new Tunnel(s, m_password, &m_limited, this);
                m_tunnels << t;
                connect(t, &QObject::destroyed, this, [this, t] { m_tunnels.removeOne(t); });
            }
        });
        m_timer = new QTimer(this);
        m_timer->setTimerType(Qt::PreciseTimer);
        m_timer->setInterval(tick);
        connect(m_timer, &QTimer::timeout, this, &RelayServer::share);
        return m_server->listen(QHostAddress::LocalHost) ? m_server->serverPort() : quint16(0);
    }
    void setLimit(qint64 limit)
    {
        m_limit = limit;
        m_limited = limit > 0;
        m_left = 0;
        m_clock.start();
        m_limited ? m_timer->start() : m_timer->stop();
        for (Tunnel *t : std::as_const(m_tunnels)) {
            t->fitBuffer();
            if (!m_limited)
                t->give(most);
        }
    }

private:
    // The same for everyone who has something, so that no connection waits long enough to be given up
    void share()
    {
        const double due = double(m_limit) * double(m_clock.nsecsElapsed()) / 1e9;
        m_clock.start();
        m_left = std::min(m_left + due, double(m_limit) / 4 + 1);
        while (m_left >= 1) {
            QList<Tunnel *> ready;
            for (Tunnel *t : std::as_const(m_tunnels))
                if (t->waiting())
                    ready << t;
            if (ready.isEmpty())
                break;
            const qint64 each = std::max<qint64>(1, qint64(m_left) / ready.size());
            qint64 given = 0;
            for (qsizetype i = 0; i < ready.size() && m_left >= 1; ++i) {
                const qint64 n = ready.at((i + m_turn) % ready.size())->give(std::min(each, qint64(m_left)));
                m_left -= double(n);
                given += n;
            }
            ++m_turn;
            if (!given)
                break;
        }
        for (Tunnel *t : std::as_const(m_tunnels))
            t->give(0); // closes those that are through
    }

    QByteArray m_password;
    QTcpServer *m_server = nullptr;
    QTimer *m_timer = nullptr;
    QList<Tunnel *> m_tunnels;
    QElapsedTimer m_clock;
    qint64 m_limit = 0;
    double m_left = 0;
    qsizetype m_turn = 0;
    bool m_limited = false;
};

Relay &Relay::self()
{
    static QPointer<Relay> one;
    if (!one) {
        one = new Relay;
        one->setParent(qApp);
    }
    return *one;
}

Relay::~Relay()
{
    m_thread.quit();
    m_thread.wait();
}

void Relay::setUsed(bool used)
{
    m_used = used;
    if (!used || m_server)
        return;
    for (int i = 0; i < 4; ++i)
        m_password += QByteArray::number(QRandomGenerator::system()->generate64(), 16);
    m_server = new RelayServer(m_password);
    m_server->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_server, &QObject::deleteLater);
    m_thread.setObjectName(u"relay"_s);
    m_thread.start();
    QMetaObject::invokeMethod(m_server, [s = m_server] { return s->begin(); }, Qt::BlockingQueuedConnection, &m_port);
    QMetaObject::invokeMethod(m_server, [s = m_server, l = m_limit] { s->setLimit(l); });
}

void Relay::setLimit(qint64 limit)
{
    if (limit == m_limit)
        return;
    m_limit = limit;
    if (m_server)
        QMetaObject::invokeMethod(m_server, [s = m_server, limit] { s->setLimit(limit); });
}

void Relay::fit(QProcessEnvironment &env) const
{
    if (!used())
        return;
    const QString address = u"http://pelihalli:%1@127.0.0.1:%2"_s.arg(QString::fromLatin1(m_password)).arg(m_port);
    for (const QString &name : { u"http_proxy"_s, u"https_proxy"_s, u"HTTP_PROXY"_s, u"HTTPS_PROXY"_s })
        env.insert(name, address);
    // What's meant to go around the user's own proxy still does, only from here
    for (const QString &name : { u"no_proxy"_s, u"NO_PROXY"_s, u"all_proxy"_s, u"ALL_PROXY"_s })
        env.remove(name);
}

void Relay::fit(QNetworkAccessManager &net) const
{
    net.setProxy(used() ? QNetworkProxy(QNetworkProxy::HttpProxy, u"127.0.0.1"_s, m_port, u"pelihalli"_s, QString::fromLatin1(m_password)) : QNetworkProxy(QNetworkProxy::DefaultProxy));
}

#include "relay.moc"
