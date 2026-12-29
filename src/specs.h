#pragma once

#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QThreadPool>
#include <QVariantMap>

#include <functional>

// What a game needs, as Steam's store has it, and what this computer has of that.
class Specs : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    // { os, processor, memory (GiB), graphics, vram (GiB), free (bytes) }; empty until look() is done
    Q_PROPERTY(QVariantMap computer READ computer NOTIFY changed)
public:
    using QObject::QObject;
    ~Specs() override { m_pool.waitForDone(); }
    QVariantMap computer() const { return m_computer; }
    Q_INVOKABLE void look();
    // For one system of parse()'s: [{ label, minimum, recommended, own, state }]. `state` tells how
    // much there is of what can be counted: "enough", "minimum" (less than recommended), "short" or "".
    Q_INVOKABLE static QVariantList table(const QVariantMap &needs, const QVariantMap &computer, bool installed);

    std::function<QStringList()> folders; // where games can go

    // { windows: { minimum: [[key or label, text]], recommended }, linux: … } from the store's HTML
    static QJsonObject parse(const QJsonObject &app);
    static QVariantMap hardware(const QString &root); // without `free`; `root` is for the tests

signals:
    void changed();

private:
    QVariantMap m_computer;
    QThreadPool m_pool; // the drivers take their time
};
