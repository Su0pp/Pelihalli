#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QQmlEngine>
#include <QTimer>

#include <functional>

// Records the screen the game is on with GPU Screen Recorder, the installed one or the Flatpak. A
// replay is a second one of it that keeps the last while in memory and writes that down when asked.
class Recorder : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool works READ works CONSTANT)
    Q_PROPERTY(bool recording READ recording NOTIFY changed)
    Q_PROPERTY(bool saving READ saving NOTIFY changed)
    Q_PROPERTY(int seconds READ seconds NOTIFY changed)
    Q_PROPERTY(QString folder READ folder CONSTANT)
    Q_PROPERTY(bool replayWanted READ replayWanted WRITE setReplayWanted NOTIFY changed)
    Q_PROPERTY(bool replaying READ replaying NOTIFY changed)
    Q_PROPERTY(bool savingReplay READ savingReplay NOTIFY changed)
    Q_PROPERTY(int replayLength READ replayLength NOTIFY changed) // of the one that's on, in seconds
public:
    explicit Recorder(QObject *parent = nullptr);
    ~Recorder() override;

    static QStringList command(); // how it's started, empty when it isn't there
    static bool works() { return !command().isEmpty(); }
    bool recording() const { return m_process && !m_stopping; }
    bool saving() const { return m_process && m_stopping; }
    int seconds() const { return m_seconds; }
    static QString folder();
    QString file() const { return m_process ? m_file : QString(); } // the unfinished one

    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();

    bool replayWanted() const { return m_replayWanted; }
    void setReplayWanted(bool on); // begins once the game has the focus
    bool replaying() const { return m_replay && !m_replayEnding; }
    bool savingReplay() const { return m_replaySaving; }
    int replayLength() const { return m_replayOptions.replay; }
    Q_INVOKABLE void saveReplay();
    Q_INVOKABLE void follow(); // the settings changed

    // Up to 0.26 recordings went to the home folder when the system knew no folder for videos
    static int bringHome(const QString &from, const QString &to);

    // Set by the library
    std::function<QString()> game;    // the name of the one that's on
    std::function<QString()> monitor; // the one it's on
    std::function<void(const std::function<void(const QStringList &game, const QStringList &music)> &)> programs; // that make sounds, by name

    std::function<bool()> onGame; // whether it has the focus

    struct Options
    {
        QString monitor, quality = QStringLiteral("very_high");
        QStringList sounds; // of "game", "music", "others" and "microphone"
        int fps = 60, replay = 0; // seconds
        bool tracks = false;
        bool operator==(const Options &) const = default;
    };
    static QStringList sounds(); // the setting, also from what it was up to 0.26
    // Public for the tests
    static QStringList audio(const Options &o, const QStringList &games, const QStringList &music); // each a track
    static QStringList arguments(const Options &o, const QStringList &games, const QStringList &music, const QString &file);
    static QString reason(const QByteArray &said); // why it ended, out of all it wrote

signals:
    void changed();
    void saved(const QString &path, int seconds);
    void replaySaved(const QString &path, int seconds);
    void failed(const QString &text);

private:
    void begin(const Options &o, const QStringList &games, const QStringList &music);
    void ended();
    static Options options();
    QString nameNow() const;
    QProcess *run(const QStringList &arguments);
    static void signal(const QProcess *process, int which);
    void tryReplay();
    void endReplay();
    void replayEnded();
    void lookForReplay();
    QProcess *m_replay = nullptr;
    QTimer m_replaySoon, m_replayLook;
    Options m_replayOptions;
    QByteArray m_replaySaid;
    QElapsedTimer m_replayAsked;
    qint64 m_replaySize = -1;
    int m_replayTries = 0;
    bool m_replayWanted = false, m_replayEnding = false, m_replaySaving = false, m_replayAsking = false;
    QProcess *m_process = nullptr;
    QTimer m_tick;
    QElapsedTimer m_since;
    QByteArray m_said;
    QString m_file;
    int m_seconds = 0;
    bool m_stopping = false, m_starting = false;
};
