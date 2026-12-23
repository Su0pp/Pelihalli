#pragma once

#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>

// API keys: small files in ~/.config/pelihalli that only you can read.
namespace Secrets {

inline QString path(const QString &name)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/pelihalli/") + name;
}

inline QString read(const QString &name)
{
    QFile f(path(name));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
}

// Empty removes it.
inline bool write(const QString &name, const QString &value)
{
    if (value.isEmpty())
        return !QFile::exists(path(name)) || QFile::remove(path(name));
    QDir().mkpath(QFileInfo(path(name)).path());
    QSaveFile f(path(name));
    return f.open(QIODevice::WriteOnly) && f.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        && f.write(value.toUtf8()) >= 0 && f.commit();
}

} // namespace Secrets
