#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

#include <functional>

// Pelihalli itself in one file: settings, the library with its playtime, collections, notes, the
// wishlist and pictures that were chosen. Sign-ins and keys only when they're asked for. It's an
// ordinary .tar.gz, made and opened with tar.
//
// Putting one back happens at the next start, before anything is read: what's there now goes to
// ~/.local/share/pelihalli/before-restore.
class Archive : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString folder READ folder NOTIFY changed) // where the last one went
    Q_PROPERTY(qint64 last READ last NOTIFY changed)      // when, 0 for never
    Q_PROPERTY(qint64 restored READ restored CONSTANT)   // when the one was made that was put back at this start
public:
    using QObject::QObject;
    bool busy() const { return m_busy; }
    static QString folder();
    static qint64 last();
    static qint64 restored() { return s_restored; }

    Q_INVOKABLE void make(const QString &folder, bool keys);
    // Unpacks it beside the library; ends in checked() or failed()
    Q_INVOKABLE void check(const QString &file);
    Q_INVOKABLE void restore(); // the one that was checked, by starting again
    Q_INVOKABLE static void drop(); // the one that was checked isn't wanted

    // Writes everything that waits, and a copy of the library to `path`
    std::function<bool(const QString &path)> collect;

    // At the start. True when something was put back.
    static bool apply();
    static bool again; // start once more after quitting

signals:
    void changed();
    void message(const QString &text);
    void failed(const QString &text);
    // { made (seconds), version, games, notes, keys, computer }
    void checked(const QVariantMap &about);

private:
    void run(const QStringList &arguments, const std::function<void(bool)> &done);
    void setBusy(bool on) { m_busy = on; emit changed(); }
    bool m_busy = false;
    static qint64 s_restored;
};
