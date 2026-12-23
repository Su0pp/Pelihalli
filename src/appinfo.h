#pragma once

#include <QHash>
#include <QSet>
#include <QString>

// Steam's appcache/appinfo.vdf: what each app is. It's a binary file with an entry per app
// Steam knows about; only the name and type are read here.
namespace AppInfo {

struct App
{
    QString name;
    QString type; // lower case: "game", "music", "tool", "application", "demo", …
};

// Every app in the file, by id. Empty when the file is missing or in an unknown format.
QHash<QString, App> load(const QString &path);

} // namespace AppInfo
