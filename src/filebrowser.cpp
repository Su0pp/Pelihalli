#include "filebrowser.h"

#include <QStandardPaths>
#include <QStorageInfo>

using namespace Qt::StringLiterals;

QVariantList FileBrowser::places()
{
    QVariantList out;
    auto add = [&](const QString &name, const QString &path) { out << QVariantMap{ { u"name"_s, name }, { u"path"_s, path } }; };
    add(tr("Home"), home());
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (QDir(downloads).exists() && downloads != home())
        add(tr("Downloads"), downloads);
    if (QDir(home() + "/Games"_L1).exists())
        add(tr("Games"), home() + "/Games"_L1);
    for (const QStorageInfo &s : QStorageInfo::mountedVolumes()) {
        const QString at = s.rootPath();
        if (at.startsWith("/mnt/"_L1) || at.startsWith("/media/"_L1) || at.startsWith("/run/media/"_L1))
            add(QDir(at).dirName(), at);
    }
    add(tr("Computer"), u"/"_s);
    return out;
}

QVariantList FileBrowser::list(const QString &path, const QStringList &kinds)
{
    QVariantList out;
    const QFileInfoList files = QDir(path).entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Readable,
                                                         QDir::DirsFirst | QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
    for (const QFileInfo &f : files)
        if (f.isDir() || kinds.isEmpty() || kinds.contains(f.suffix().toLower()))
            out << QVariantMap{ { u"name"_s, f.fileName() }, { u"path"_s, f.absoluteFilePath() }, { u"dir"_s, f.isDir() } };
    return out;
}
