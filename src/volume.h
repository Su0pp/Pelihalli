#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>

#include <functional>

// How loud everything, the running game and the music player are, through pactl (PipeWire or
// PulseAudio). Only asked while it's shown.
class Volume : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool works READ works CONSTANT)
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY changed)
    Q_PROPERTY(int all READ all NOTIFY changed)     // percent; -1 when it isn't known
    Q_PROPERTY(int game READ game NOTIFY changed)   // -1: it doesn't make a sound now
    Q_PROPERTY(int music READ music NOTIFY changed)
public:
    explicit Volume(QObject *parent = nullptr);
    static bool works();
    bool watching() const { return m_timer.isActive(); }
    void setWatching(bool on);
    int all() const { return m_levels[0]; }
    int game() const { return m_levels[1]; }
    int music() const { return m_levels[2]; }
    // "all", "game" or "music"
    Q_INVOKABLE void set(const QString &what, int percent);

    std::function<QList<qint64>()> processes; // all of the game's; set by the library
    std::function<QPair<qint64, QString>()> player; // the music player's process and name

    // Public for the tests
    struct Stream
    {
        int index = -1, level = 0;
        QList<qint64> pids; // the stream's or its client's; one in a box tells the number it has in there
        QString binary;
        QStringList names;
    };
    // Programs that speak PipeWire themselves, as many Linux games do, only say who they are in the clients
    static QList<Stream> parse(const QByteArray &streams, const QByteArray &clients);
    static bool ofGame(const Stream &s, const QList<qint64> &game, const QString &proc = QStringLiteral("/proc"));
    static int percentIn(const QByteArray &text);
    static bool belongs(const Stream &s, qint64 pid, const QString &name); // to a player

signals:
    void changed();

private:
    void look();
    void sort(const QList<Stream> &streams);
    void apply();
    static void run(QObject *owner, const QStringList &arguments, const std::function<void(const QByteArray &)> &done);
    QTimer m_timer, m_settle;
    int m_levels[3] = { -1, -1, -1 };
    QList<int> m_streams[3];
    QHash<int, int> m_wanted; // which one → percent
    bool m_setting = false;
};
