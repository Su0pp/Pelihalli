#pragma once

#include <QByteArray>
#include <QObject>
#include <QProcessEnvironment>
#include <QThread>

class QNetworkAccessManager;
class RelayServer;

// What keeps downloads at a speed limit. The programs of the stores have none of their own, so their
// connections go through here: a proxy on this computer that passes everything on, only as fast as it's
// allowed. Encrypted connections stay encrypted from end to end; it only sees which server they're for.
// It can be reached from this computer alone, and only with a password made anew each time.
class Relay : public QObject
{
    Q_OBJECT
public:
    static Relay &self();
    ~Relay() override;

    // Whether new connections go through it. It isn't even there until it's needed.
    void setUsed(bool used);
    bool used() const { return m_used && m_port > 0; }
    void setLimit(qint64 bytesPerSecond); // 0 for none; counts at once
    qint64 limit() const { return m_limit; }

    void fit(QProcessEnvironment &env) const; // for a program that's about to start
    void fit(QNetworkAccessManager &net) const; // for the requests from now on

private:
    Relay() = default;
    QThread m_thread;
    RelayServer *m_server = nullptr;
    QByteArray m_password;
    quint16 m_port = 0;
    qint64 m_limit = 0;
    bool m_used = false;
};
