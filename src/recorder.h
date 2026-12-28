#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QQmlEngine>
#include <QTimer>

#include <functional>

// Records the screen the game is on with GPU Screen Recorder, the installed one or the Flatpak.
class Recorder : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool works READ works CONSTANT)
    Q_PROPERTY(bool recording READ recording NOTIFY changed)
    Q_PROPERTY(bool saving READ saving NOTIFY changed)
    Q_PROPERTY(int seconds READ seconds NOTIFY changed)
    Q_PROPERTY(QString folder READ folder CONSTANT)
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

    // Set by the library
    std::function<QString()> game;    // the name of the one that's on
    std::function<QString()> monitor; // the one it's on
    std::function<void(const std::function<void(const QStringList &game, const QStringList &music)> &)> programs; // that make sounds, by name

    struct Options
    {
        QString monitor, quality = QStringLiteral("very_high"), sound = QStringLiteral("all");
        int fps = 60;
        bool microphone = false;
    };
    // Public for the tests
    static QStringList arguments(const Options &o, const QStringList &games, const QStringList &music, const QString &file);
    static QString reason(const QByteArray &said); // why it ended, out of all it wrote

signals:
    void changed();
    void saved(const QString &path, int seconds);
    void failed(const QString &text);

private:
    void begin(const Options &o, const QStringList &games, const QStringList &music);
    void ended();
    void signal(int which);
    QProcess *m_process = nullptr;
    QTimer m_tick;
    QElapsedTimer m_since;
    QByteArray m_said;
    QString m_file;
    int m_seconds = 0;
    bool m_stopping = false, m_starting = false;
};
