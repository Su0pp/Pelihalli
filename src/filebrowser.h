#pragma once

#include <QDir>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

// Folder listings for the built-in file picker, which can be used with a controller.
// (With a mouse the system's own file dialog opens instead.)
class FileBrowser : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;

    Q_INVOKABLE static QString home() { return QDir::homePath(); }
    Q_INVOKABLE static QString parentOf(const QString &path) { QDir d(path); return d.cdUp() ? d.absolutePath() : path; }
    Q_INVOKABLE static QString folderOf(const QString &path)
    {
        const QFileInfo f(path);
        return path.isEmpty() || !f.dir().exists() ? home() : f.absolutePath();
    }
    // Where "/" and other drives are
    Q_INVOKABLE static QVariantList places();
    // [{ name, path, dir }], folders first. `kinds` limits files by extension; empty = all.
    Q_INVOKABLE static QVariantList list(const QString &path, const QStringList &kinds);
};
