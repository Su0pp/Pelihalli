#pragma once

#include <QDBusMessage>
#include <QObject>
#include <QQmlEngine>
#include <QStringList>

// The desktop's own dialog for files, asked for through xdg-desktop-portal. Qt only uses it where a
// platform theme says so, which on Hyprland or niri is usually nowhere; it draws its own then.
class Portal : public QObject
{
    Q_OBJECT
    QML_ELEMENT
public:
    using QObject::QObject;
    // Extensions without a dot; none is any file. Ends in chosen(), canceled() or missing().
    Q_INVOKABLE void ask(const QString &title, bool folder, const QString &start, const QString &kind, const QStringList &extensions);

signals:
    void chosen(const QString &path);
    void canceled();
    void missing(); // there's no portal, or none that has a file dialog

private slots:
    void answered(uint response, const QVariantMap &results);

private:
    void listen(const QString &path);
    void drop();
    QString m_request; // the one that's open
    int m_count = 0;
};
