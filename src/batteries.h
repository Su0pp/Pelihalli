#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

// The batteries of the computer and what's connected to it, from UPower. Without that, those the
// kernel knows. Only looked at while they're shown.
class Batteries : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY changed)
    // Each { kind, model, percent, charging }, where kind is laptop, mouse, keyboard, headset, phone,
    // gamepad or other
    Q_PROPERTY(QVariantList all READ all NOTIFY changed)
public:
    explicit Batteries(QObject *parent = nullptr);
    bool watching() const { return m_timer.isActive(); }
    void setWatching(bool on);
    QVariantList all() const { return m_all; }

    // Public for the tests
    static QVariantMap parse(const QVariantMap &device); // empty for what has none
    static QVariantList fromKernel(const QString &folder = QStringLiteral("/sys/class/power_supply"));

signals:
    void changed();

private:
    void look();
    void show(QVariantList found);
    QTimer m_timer;
    QVariantList m_all;
    bool m_asking = false;
};
