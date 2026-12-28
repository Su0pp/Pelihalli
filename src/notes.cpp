#include "notes.h"
#include "captures.h"
#include "library.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

using namespace Qt::StringLiterals;

QString Notes::folder() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/pelihalli/notes"_L1; }

Notes::Notes(const GameModel *games, QObject *parent) : QObject(parent), m_games(games)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(800);
    connect(&m_soon, &QTimer::timeout, this, &Notes::flush);
    QFile f(folder() + "/.names.json"_L1);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject all = QJsonDocument::fromJson(f.readAll()).object();
        for (auto it = all.begin(); it != all.end(); ++it)
            if (const QString name = it->toString(); !name.isEmpty() && !name.contains(u'/'))
                m_names.insert(it.key(), name);
    }
}

QString Notes::file(const QString &id) const
{
    QStringList ids{ id };
    if (copies)
        ids += copies(id);
    for (const QString &i : std::as_const(ids))
        if (const auto it = m_names.constFind(i); it != m_names.cend())
            return folder() + u'/' + *it;
    const Game *g = m_games->find(id);
    return g ? folder() + u'/' + Captures::fileName(g->name) + ".md"_L1 : QString();
}

QString Notes::of(const QString &id, int) const
{
    const QString path = file(id);
    if (path.isEmpty())
        return {};
    if (const auto it = m_waiting.constFind(path); it != m_waiting.cend())
        return *it;
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(1 << 20)) : QString();
}

void Notes::set(const QString &id, const QString &text)
{
    const QString path = file(id);
    if (path.isEmpty() || of(id) == text)
        return;
    if (!m_names.contains(id))
        m_names.insert(id, QFileInfo(path).fileName());
    m_waiting.insert(path, text);
    m_soon.start();
    ++m_revision;
    emit changed();
}

void Notes::flush()
{
    m_soon.stop();
    if (m_waiting.isEmpty())
        return;
    QDir().mkpath(folder());
    const auto write = [](const QString &path, const QByteArray &data) {
        QSaveFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
    };
    const auto all = std::exchange(m_waiting, {});
    for (auto it = all.cbegin(); it != all.cend(); ++it) {
        if (it->trimmed().isEmpty()) {
            QFile::remove(it.key()); // nothing is left in it
        } else if (!write(it.key(), it->toUtf8())) {
            m_waiting.insert(it.key(), *it); // tried again with the next change, and at the end
            emit failed(tr("The note couldn't be saved in %1.").arg(folder()));
        }
    }
    QJsonObject names;
    for (auto it = m_names.cbegin(); it != m_names.cend(); ++it)
        names.insert(it.key(), *it);
    write(folder() + "/.names.json"_L1, QJsonDocument(names).toJson());
}

void Notes::openFile(const QString &id)
{
    flush();
    const QString path = file(id);
    if (QFile::exists(path) && !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        emit failed(tr("There's no program that opens %1.").arg(QFileInfo(path).fileName()));
}
