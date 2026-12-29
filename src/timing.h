#pragma once

#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QGuiApplication>
#include <QMetaEnum>

#include <cstdio>

// For development: with PELIHALLI_TIMES=1 it's printed when the start gets somewhere, and what
// keeps the interface from drawing for longer than a frame.
class TimedApplication : public QGuiApplication
{
public:
    TimedApplication(int &argc, char **argv) : QGuiApplication(argc, argv) { s_on = qEnvironmentVariableIsSet("PELIHALLI_TIMES"); }

    static void begin() { s_clock.start(); }
    static void mark(const char *what)
    {
        if (!s_on)
            return;
        QFile f(QStringLiteral("/proc/self/status"));
        double mib = 0;
        if (f.open(QIODevice::ReadOnly))
            for (const QByteArray &l : f.readAll().split('\n'))
                if (l.startsWith("RssAnon:"))
                    mib = l.mid(8).simplified().split(' ').first().toDouble() / 1024;
        std::fprintf(stderr, "TIME %6lld ms  %5.0f MiB  %s\n", s_clock.elapsed(), mib, what);
    }

    bool notify(QObject *to, QEvent *event) override
    {
        if (!s_on || m_within)
            return QGuiApplication::notify(to, event);
        m_within = true;
        const QByteArray name = to->metaObject()->className();
        const int type = event->type();
        QElapsedTimer t;
        t.start();
        const bool out = QGuiApplication::notify(to, event);
        if (t.elapsed() >= 12)
            std::fprintf(stderr, "BUSY %6lld ms  at %lld  %s %s\n", t.elapsed(), s_clock.elapsed(), name.constData(), QMetaEnum::fromType<QEvent::Type>().valueToKey(type));
        m_within = false;
        return out;
    }

private:
    static inline QElapsedTimer s_clock;
    static inline bool s_on = false;
    bool m_within = false;
};
