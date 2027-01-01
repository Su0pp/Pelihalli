#pragma once

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QVariantMap>

// Save states, rewinding and fast-forward in RetroArch, from the overlay.
//
// RetroArch takes commands a line at a time from its standard input when it's told to, which goes through a
// Flatpak's sandbox as well and opens nothing to the network, unlike its network commands. So a game is
// started with a pipe there, and a small file of settings next to RetroArch's own. What's in that file ends up
// in RetroArch's settings when it closes, so those lines are put back as they were afterwards.
//
// Whether a state was saved is seen from its file, as the answers to commands differ between versions.
class States : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY changed)
    Q_PROPERTY(bool rewinds READ rewinds WRITE setRewinds NOTIFY changed) // keeps the last moments of older consoles' games
    Q_PROPERTY(int revision READ revision NOTIFY changed)
public:
    // What's known of a RetroArch: its folder of settings, where it keeps states, and a line of its settings
    struct Retro { QString config, states; bool beside = false; QString coreName; };

    explicit States(QObject *parent = nullptr);
    ~States() override;

    bool on() const { return m_on; }
    void setOn(bool on);
    bool rewinds() const { return m_rewinds; }
    void setRewinds(bool on);
    int revision() const { return m_revision; }

    // Before a game starts: what to add to RetroArch's command. Empty when it can't be done.
    QStringList prepare(const QString &id, const QString &token, const QString &console, const QString &file, const Retro &retro);
    QString input(const QString &id) const; // the pipe for its standard input, or ""
    // A game that was on already when Pelihalli started
    void resume(const QString &id, const QString &token);
    void follow(const QSet<QString> &running);

    // { works, rewinds, states: [{ slot, saved, picture }] }, newest first
    Q_INVOKABLE QVariantMap of(const QString &id, int revision = 0) const;
    // These wait a moment, as RetroArch only listens to most of them while its window has the focus
    Q_INVOKABLE void save(const QString &id);
    Q_INVOKABLE void load(const QString &id, int slot);
    Q_INVOKABLE void rewind(const QString &id, int seconds);
    Q_INVOKABLE void fastForward(const QString &id);
    Q_INVOKABLE bool remove(const QString &id, int slot); // to the trash

    static bool isLight(const QString &console); // can be kept for rewinding without being noticed
    // A settings file's text with these lines as they were: null takes one out. Only those that still are as
    // `ours` are touched.
    static QString restored(const QString &text, const QHash<QString, QString> &ours, const QHash<QString, QString> &before);

signals:
    void changed();
    void failed(const QString &text);

private:
    struct Game { QString token, file; Retro retro; bool rewinds = false; int step = 1, pipe = -1; };
    bool open(Game &g);
    bool say(const QString &id, const QByteArray &line);
    void after(const QString &id, int ms, const std::function<void()> &then); // if it's still the same session
    QHash<QString, qint64> written(const Game &g) const; // files of states, by when they were written
    void putBack(const QString &config);
    void bump() { ++m_revision; emit changed(); }

    QHash<QString, Game> m_games;
    bool m_on, m_rewinds;
    int m_revision = 0;
};
