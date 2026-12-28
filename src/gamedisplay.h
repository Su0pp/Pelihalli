#pragma once

#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QSize>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

// The screen while a game runs: another resolution or refresh rate, variable refresh rate and HDR,
// and everything as it was afterwards. For Hyprland, through hyprctl, and niri.
//
// It's the screen that has the focus when the game starts. Only what it offers by itself is used.
// The choices are among a game's switches (see Extras):
//   screen: "1920x1080"                 "" leaves it
//   hz: int                             0 leaves it
//   vrr: "on" | "full" | "off"          "full": only in full screen (Hyprland)
//   hdr: "auto" | "on"                  "auto": Hyprland turns it on by itself for a game that uses it
//
// What was changed is written down first, so it's also put back when Pelihalli was closed meanwhile.
class GameDisplay : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool works READ works CONSTANT)
    Q_PROPERTY(bool hdr READ hdr CONSTANT) // the compositor can do HDR and "full"
    Q_PROPERTY(QString name READ name NOTIFY looked)
    Q_PROPERTY(QStringList sizes READ sizes NOTIFY looked) // the biggest first
public:
    explicit GameDisplay(QObject *parent = nullptr);

    bool works() const { return m_kind != None; }
    bool hdr() const { return m_kind == Hyprland; }
    QString name() const { return m_seen.name; }
    QStringList sizes() const;
    // The refresh rates at a size, or with "" at the current one; the highest first
    Q_INVOKABLE QVariantList rates(const QString &size) const;
    Q_INVOKABLE void look(); // which screen has the focus and what it can do

    // For a game that's about to start. Does nothing while another game has it.
    void begin(const QString &game, const QString &gameName, const QVariantMap &extras);
    // The games that are on or on their way. When the one it was changed for isn't, it's put back.
    void follow(const QSet<QString> &playing);
    QString changedFor() const { return m_state.value(QStringLiteral("game")).toString(); }
    QSize size() const; // of a screen that was changed; else invalid

    // Public for the tests
    struct Mode { int width = 0, height = 0; double hz = 0; QString text; };
    struct Screen
    {
        QString name;
        QList<Mode> modes;
        int width = 0, height = 0, x = 0, y = 0, transform = 0, bits = 8;
        double hz = 0, scale = 1, brightness = 1, saturation = 1;
        bool vrr = false;
        QString colors;
    };
    static Screen fromHyprland(const QByteArray &json); // the one that has the focus, or the only one
    static Screen fromNiri(const QByteArray &json, const QString &name);
    // The mode for these wishes, nothing when the screen has none
    static Mode choose(const Screen &s, const QString &size, int hz);
    static QString lua(const Screen &s, const QString &mode, int vrr, bool hdr); // vrr -1: as it is
    static QString rule(const Screen &s, const QString &mode, int vrr, bool hdr); // the same for Hyprland before 0.55

signals:
    void looked();
    void failed(const QString &text);

private:
    enum Kind { None, Hyprland, Niri };
    Screen ask(const QString &name = {}) const;
    static QString run(const QString &program, const QStringList &arguments, bool *ok = nullptr);
    bool change(const Screen &s, const QString &mode, int vrr, bool hdr, bool *old = nullptr);
    void restore();
    static QString session();
    static QString file();
    void write();

    Kind m_kind = None;
    Screen m_seen;
    QJsonObject m_state; // empty when nothing is changed
};
