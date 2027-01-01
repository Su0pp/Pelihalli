#pragma once

#include "database.h"

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSize>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>

// How each session of a game went: the frame rate, how busy and warm the computer was, and how much
// memory was used. The computer is looked at every few seconds while a game runs; the frame rate is
// read afterwards from what MangoHud wrote, when it did.
class Reports : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY changed)
public:
    explicit Reports(Database *db, QObject *parent = nullptr);
    ~Reports() override;

    int revision() const { return m_revision; }
    bool on() const { return m_on; }
    void setOn(bool on);

    // A game's sessions, newest first: [{ token, started, seconds, fps, low, cpu, cpuTemp, gpu, gpuTemp,
    // memory, memoryTotal, vram, vramTotal, points: { fps, cpuTemp, gpuTemp } }]. What isn't known isn't there.
    // cpu and gpu are percent on average, the temperatures and memory (GiB) the highest there were.
    // setup: { by, with: [], measured } is what it ran with: Proton or an emulator, and the rest, in words.
    Q_INVOKABLE QVariantList of(const QString &id, int revision = 0) const;
    Q_INVOKABLE void remove(const QString &id, const QString &token);

    // The same sessions by what they ran with, best first: { verdict: "best" | "same" | "", common: [],
    // setups: [{ by, with: [], sessions, seconds, fps, low, gpuTemp }] }. Only those with a frame rate.
    Q_INVOKABLE QVariantMap compare(const QString &id, int revision = 0) const;
    static QVariantMap compared(const QVariantList &reports);

    // `by` is the emulator, when there's one; `screen` what it was set to
    struct Running { QString token; qint64 started = 0, seconds = 0; QList<qint64> pids = {}; QString by = {}; QSize screen = {}; };
    // What a game runs with, from its own processes: that's right for Steam's games as well, whatever set it
    static QVariantMap setupOf(const Running &game, const QString &proc = QStringLiteral("/proc"));
    void follow(const QHash<QString, Running> &games); // those that are on, by id

    // Numbers as they come in, kept as at most `most` averages over equal times. Public for the tests.
    class Series
    {
    public:
        void add(double v);
        double average() const { return m_count ? m_sum / double(m_count) : 0; }
        double highest() const { return m_highest; }
        bool isEmpty() const { return m_count == 0; }
        QList<double> points() const;
        static constexpr qsizetype most = 240;
    private:
        QList<double> m_points;
        double m_sum = 0, m_highest = 0, m_part = 0;
        qsizetype m_count = 0, m_parts = 0, m_each = 1; // how many go in one point
    };
    static double low(QList<double> fps); // the average of the slowest hundredth

signals:
    void changed();
    void made(const QString &id, const QVariantMap &report);

private:
    struct Record { Running now; QHash<QString, Series> series; double memoryTotal = 0, vramTotal = 0; QVariantMap setup = {}; };
    void look();
    void finish(const QString &id, const Record &record);

    Database *m_db;
    bool m_on;
    QHash<QString, Record> m_records;
    QTimer m_timer;
    QThreadPool m_pool;
    quint64 m_all = 0, m_idle = 0; // of the processor, as of the last look
    int m_revision = 0;
};
