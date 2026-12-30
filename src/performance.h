#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>

// How busy and warm the computer is, and the game's frame rate when MangoHud writes that down. Only
// looked at while it's shown.
class Performance : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY changed)
    // { cpu, cpuTemp, gpu, gpuTemp (percent and °C), memory, memoryTotal, vram, vramTotal (GiB),
    //   fps, average, lowest (over the last minute) }. What isn't known isn't there.
    Q_PROPERTY(QVariantMap now READ now NOTIFY changed)
    Q_PROPERTY(bool canMeasure READ canMeasure CONSTANT)
    Q_PROPERTY(QString forSteam READ forSteam CONSTANT) // launch options that have MangoHud do it
public:
    explicit Performance(QObject *parent = nullptr);
    ~Performance() override;
    bool watching() const { return m_timer.isActive(); }
    void setWatching(bool on);
    QVariantMap now() const { return m_now; }

    static QVariantMap nvidia(); // what its driver tells about the card; nothing while the card is switched off
    static bool asleep(const QString &root = {}); // every NVIDIA card is, as in a laptop that uses its other one
    static bool canMeasure();
    static QString folder();         // for MangoHud's logs
    enum Shown { Nothing, Number, Everything }; // of what MangoHud draws over the game
    static QStringList config(Shown shown); // its settings for writing the log
    static Shown wanted();           // by Pelihalli's settings
    static QString forSteam();
    static void clean();             // the logs of earlier games

    // Public for the tests
    struct Busy { quint64 all = 0, idle = 0; };
    static Busy busy(const QByteArray &stat); // of /proc/stat
    static QVariantMap system(const QString &root, Busy *last);
    static QVariantMap frames(const QByteArray &log); // the end of one
    static QList<double> session(const QString &folder, qint64 from); // every frame rate of the game's log since then
    static QVariantMap latest(const QString &folder, int within); // frames() of the game's log, of those written to in so many seconds

signals:
    void changed();

private:
    void look();
    QTimer m_timer;
    QThreadPool m_pool; // the graphics driver takes its time now and then
    Busy m_last;
    QVariantMap m_now;
};
