#pragma once

#include <QDBusMessage>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

// What's playing in the music player or browser, through MPRIS. Only asked while it's shown.
class Media : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY changed)
    // { service, player, title, artist, art, playing, length, position, seekable, next, previous }
    // in seconds; empty when there's none. A length of 0: the player doesn't say where it is.
    Q_PROPERTY(QVariantMap now READ now NOTIFY changed)
    Q_PROPERTY(int players READ players NOTIFY changed)
public:
    explicit Media(QObject *parent = nullptr);
    bool watching() const { return m_timer.isActive(); }
    void setWatching(bool on);
    QVariantMap now() const { return m_known.value(m_current); }
    int players() const { return int(m_known.size()); }
    qint64 pid() const { return m_pids.value(m_current); } // of the player, 0 when it isn't known

    Q_INVOKABLE void toggle() { command(QStringLiteral("PlayPause")); }
    Q_INVOKABLE void next() { command(QStringLiteral("Next")); }
    Q_INVOKABLE void previous() { command(QStringLiteral("Previous")); }
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void another(); // the next player, when there are several

    // Public for the tests
    static QVariantMap parse(const QVariantMap &properties);
    // Without go-betweens and what's there twice
    static QStringList wanted(const QStringList &names);

signals:
    void changed();

private:
    void look();
    void ask(const QString &service);
    void choose();
    void command(const QString &method, const QVariantList &arguments = {});
    QTimer m_timer, m_soon;
    QHash<QString, QVariantMap> m_known;
    QHash<QString, QString> m_names, m_tracks;
    QHash<QString, qint64> m_pids;
    QStringList m_services;
    QString m_current;
    bool m_chosen = false; // by hand
};
