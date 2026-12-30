#include "captures.h"
#include "library.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

const QStringList &pictures()
{
    static const QStringList list{ u"*.png"_s, u"*.jpg"_s, u"*.jpeg"_s, u"*.webp"_s, u"*.avif"_s, u"*.jxl"_s };
    return list;
}

const QStringList &videos()
{
    static const QStringList list{ u"*.mp4"_s, u"*.mkv"_s, u"*.webm"_s, u"*.mov"_s, u"*.flv"_s };
    return list;
}

QString picturesFolder() { return Captures::userFolder(QStandardPaths::PicturesLocation) + "/Screenshots"_L1; }

QString asAddress(const QString &path) { return u"image://art/0/"_s + QString::fromLatin1(QUrl::toPercentEncoding(path)); }

// The time a file was finished is when a recording ended, which still is in the session or just after it.
// Some programs give a copy the time of copying, so a time in the name wins.
qint64 timeOf(const QFileInfo &f)
{
    static const QRegularExpression stamp(u"(20\\d\\d)[-_.]?(\\d\\d)[-_.]?(\\d\\d)[ T_.-]+(?:at )?(\\d\\d)[-_.:h]?(\\d\\d)(?:[-_.:m]?(\\d\\d))?"_s);
    if (const auto m = stamp.match(f.completeBaseName()); m.hasMatch()) {
        const QDateTime t(QDate(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt()), QTime(m.captured(4).toInt(), m.captured(5).toInt(), m.captured(6).toInt()));
        if (t.isValid() && t < QDateTime::currentDateTime().addDays(1))
            return t.toSecsSinceEpoch();
    }
    return f.lastModified().toSecsSinceEpoch();
}

} // namespace

Captures::Captures(const GameModel *games, QObject *parent) : QObject(parent), m_games(games)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(1500);
    connect(&m_soon, &QTimer::timeout, this, &Captures::look);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_soon, qOverload<>(&QTimer::start));
}

QString Captures::userFolder(QStandardPaths::StandardLocation which)
{
    const QString said = QDir::cleanPath(QStandardPaths::writableLocation(which));
    if (!said.isEmpty() && said != QDir::cleanPath(QDir::homePath()))
        return said;
    return QDir::homePath() + (which == QStandardPaths::MoviesLocation ? "/Videos"_L1 : "/Pictures"_L1);
}

QStringList Captures::folders() const
{
    const QVariant saved = QSettings().value(u"captureFolders"_s);
    if (saved.isValid())
        return saved.toStringList();
    // The usual ones, NewShell's and those of most recorders among them
    const QString movies = userFolder(QStandardPaths::MoviesLocation);
    return { picturesFolder(), movies + "/Recordings"_L1, movies };
}

void Captures::addFolder(const QString &folder)
{
    QStringList all = folders();
    const QString plain = QDir::cleanPath(folder);
    if (!plain.startsWith(u'/') || all.contains(plain))
        return;
    QSettings().setValue(u"captureFolders"_s, all << plain);
    emit foldersChanged();
    look();
}

void Captures::removeFolder(const QString &folder)
{
    QStringList all = folders();
    if (!all.removeOne(folder))
        return;
    QSettings().setValue(u"captureFolders"_s, all);
    emit foldersChanged();
    look();
}

void Captures::setSteam(const QString &root, const QString &account)
{
    if (root == m_steam && account == m_account)
        return;
    m_steam = root;
    m_account = account;
    m_soon.start();
}

// ---- Looking

QList<Captures::Item> Captures::find(const QString &steam, const QString &account, const QStringList &folders, const QHash<QString, QString> &byGame)
{
    QList<Item> out;
    for (auto it = byGame.cbegin(); it != byGame.cend(); ++it)
        for (const QFileInfo &f : QDir(it.value()).entryInfoList(pictures(), QDir::Files))
            if (f.size() > 0)
                out << Item{ f.filePath(), {}, {}, timeOf(f), false, it.key() };
    if (!steam.isEmpty() && !account.isEmpty()) {
        const QDir remote(steam + "/userdata/"_L1 + account + "/760/remote"_L1);
        for (const QString &app : remote.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QDir shots(remote.filePath(app) + "/screenshots"_L1);
            for (const QFileInfo &f : shots.entryInfoList(pictures(), QDir::Files)) {
                const QString small = shots.filePath("thumbnails/"_L1 + f.fileName());
                // 20261228025501_1.jpg
                const QDateTime named = QDateTime::fromString(f.fileName().left(14), u"yyyyMMddHHmmss"_s);
                out << Item{ f.filePath(), QFile::exists(small) ? small : QString(), app, named.isValid() ? named.toSecsSinceEpoch() : f.lastModified().toSecsSinceEpoch(), false, {} };
            }
        }
    }
    QSet<QString> seen;
    for (const QString &folder : folders) {
        // One level down as well: some programs make a folder for every month, or every game
        QStringList dirs{ folder };
        for (const QFileInfo &d : QDir(folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
            dirs << d.filePath();
        for (const QString &dir : std::as_const(dirs))
            for (const QFileInfo &f : QDir(dir).entryInfoList(pictures() + videos(), QDir::Files)) {
                if (seen.contains(f.filePath()) || f.size() == 0)
                    continue;
                seen.insert(f.filePath());
                out << Item{ f.filePath(), {}, {}, timeOf(f), QDir::match(videos(), f.fileName().toLower()), {} };
            }
    }
    return out;
}

void Captures::sort(QList<Item> &items, const QList<Database::Played> &sessions)
{
    QList<Database::Played> by = sessions;
    std::sort(by.begin(), by.end(), [](const auto &a, const auto &b) { return a.started < b.started; });
    for (Item &i : items) {
        if (!i.id.isEmpty())
            continue;
        if (!i.app.isEmpty()) {
            i.id = "steam:"_L1 + i.app;
            continue;
        }
        // The one that was started last, if two were on. A recording is only done a little after the game.
        const qint64 slack = i.video ? 180 : 5;
        for (auto s = std::upper_bound(by.cbegin(), by.cend(), i.when, [](qint64 t, const Database::Played &p) { return t < p.started; }); s != by.cbegin();) {
            --s;
            if (i.when <= s->seen + slack) {
                i.id = s->gameId;
                break;
            }
            if (i.when - s->started > 3 * 86400)
                break;
        }
    }
    items.removeIf([](const Item &i) { return i.id.isEmpty(); });
    std::stable_sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return a.when > b.when; });
}

QString Captures::thumbOf(const QString &video)
{
    const QFileInfo f(video);
    const QByteArray name = QCryptographicHash::hash(video.toUtf8() + QByteArray::number(f.size()) + QByteArray::number(f.lastModified().toSecsSinceEpoch()), QCryptographicHash::Sha1).toHex();
    const QString out = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/pelihalli/clips/"_L1 + QString::fromLatin1(name) + ".jpg"_L1;
    if (QFile::exists(out))
        return out;
    const QString program = QStandardPaths::findExecutable(u"ffmpeg"_s);
    // One that's still being recorded waits
    if (program.isEmpty() || f.lastModified().secsTo(QDateTime::currentDateTime()) < 5)
        return {};
    QDir().mkpath(QFileInfo(out).path());
    for (const QString &at : { u"3"_s, u"0"_s }) { // it may be shorter than that
        QProcess p;
        p.setStandardInputFile(QProcess::nullDevice());
        p.setStandardOutputFile(QProcess::nullDevice());
        p.setStandardErrorFile(QProcess::nullDevice());
        p.start(program, { u"-y"_s, u"-ss"_s, at, u"-i"_s, video, u"-frames:v"_s, u"1"_s, u"-vf"_s, u"scale=960:-2"_s, out });
        if (!p.waitForFinished(20000)) {
            p.kill();
            p.waitForFinished(1000);
        }
        if (QFileInfo(out).size() > 0)
            return out;
    }
    QFile::remove(out);
    return {};
}

void Captures::look()
{
    if (m_looking) {
        m_again = true;
        return;
    }
    m_looking = true;
    emit changed();
    const QStringList watched = m_watcher.directories();
    for (const QString &f : folders())
        if (!watched.contains(f) && QFileInfo(f).isDir())
            m_watcher.addPath(f);
    QPointer<Captures> me(this);
    QThreadPool::globalInstance()->start([me, steam = m_steam, account = m_account, where = folders(), own = byGame, played = sessions ? sessions() : QList<Database::Played>(), skip = unfinished ? unfinished() : QString()] {
        QList<Item> items = find(steam, account, where, own);
        items.removeIf([&](const Item &i) { return i.path == skip; });
        sort(items, played);
        const auto tell = [me](const QList<Item> &list, bool done) {
            QMetaObject::invokeMethod(qApp, [me, list, done] {
                if (!me)
                    return;
                if (list != me->m_items || done) {
                    me->m_items = list;
                    me->m_looking = !done;
                    ++me->m_revision;
                    emit me->changed();
                }
                if (done && std::exchange(me->m_again, false))
                    me->look();
            }, Qt::QueuedConnection);
        };
        const bool clips = std::any_of(items.cbegin(), items.cend(), [](const Item &i) { return i.video; });
        if (clips)
            tell(items, false); // their pictures can take a while
        for (Item &i : items)
            if (i.video)
                i.thumb = thumbOf(i.path);
        tell(items, true);
    });
}

QVariantList Captures::of(const QString &id, int) const
{
    QVariantList out;
    const QString lead = id.isEmpty() ? QString() : m_games->lead(id);
    QHash<QString, std::pair<QString, QString>> known; // → its entry in the library, and the name
    for (const Item &i : m_items) {
        auto it = known.constFind(i.id);
        if (it == known.cend()) {
            const Game *g = m_games->find(i.id);
            it = known.insert(i.id, g ? std::pair(m_games->lead(i.id), g->name) : std::pair(QString(), QString()));
        }
        if (it->second.isEmpty() || (!id.isEmpty() && it->first != lead && i.id != id))
            continue;
        if (id.isEmpty() && m_games->find(i.id)->hidden)
            continue; // these keep to their own page
        out << QVariantMap{ { u"path"_s, i.path }, { u"full"_s, i.video ? (i.thumb.isEmpty() ? QString() : asAddress(i.thumb)) : QUrl::fromLocalFile(i.path).toString(QUrl::FullyEncoded) },
                            { u"thumb"_s, i.thumb.isEmpty() ? (i.video ? QString() : asAddress(i.path)) : asAddress(i.thumb) },
                            { u"video"_s, i.video }, { u"when"_s, double(i.when) }, { u"id"_s, it->first }, { u"name"_s, it->second } };
    }
    return out;
}

QVariantList Captures::games(int) const
{
    QVariantList out;
    QHash<QString, qsizetype> at;
    for (const QVariant &v : of({})) {
        const QVariantMap m = v.toMap();
        const QString id = m[u"id"_s].toString();
        if (!at.contains(id)) {
            at.insert(id, out.size());
            out << QVariantMap{ { u"id"_s, id }, { u"name"_s, m[u"name"_s] }, { u"count"_s, 0 } };
        }
        QVariantMap g = out[at.value(id)].toMap();
        g[u"count"_s] = g[u"count"_s].toInt() + 1;
        out[at.value(id)] = g;
    }
    return out;
}

// ---- What can be done with one

const Captures::Item *Captures::item(const QString &path) const
{
    const auto it = std::find_if(m_items.cbegin(), m_items.cend(), [&](const Item &i) { return i.path == path; });
    return it == m_items.cend() ? nullptr : &*it;
}

void Captures::openFile(const QString &path)
{
    if (item(path) && !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        emit failed(tr("There's no program that opens %1.").arg(QFileInfo(path).fileName()));
}

void Captures::showInFolder(const QString &path)
{
    if (item(path))
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).path()));
}

void Captures::copy(const QString &path)
{
    const Item *i = item(path);
    if (!i)
        return;
    auto *data = new QMimeData;
    data->setUrls({ QUrl::fromLocalFile(path) });
    if (!i->video)
        data->setImageData(QImage(path));
    QGuiApplication::clipboard()->setMimeData(data);
    emit message(tr("Copied"));
}

void Captures::trash(const QString &path)
{
    const Item *i = item(path);
    if (!i)
        return;
    const QString small = i->app.isEmpty() ? QString() : i->thumb;
    if (!QFile::moveToTrash(path)) {
        emit failed(tr("%1 couldn't be put in the trash.").arg(QFileInfo(path).fileName()));
        return;
    }
    if (!small.isEmpty())
        QFile::moveToTrash(small);
    m_items.removeIf([&](const Item &o) { return o.path == path; });
    ++m_revision;
    emit changed();
    emit message(tr("In the trash now"));
}

// ---- Taking one

bool Captures::canTake() { return !QStandardPaths::findExecutable(u"grim"_s).isEmpty() || !QStandardPaths::findExecutable(u"spectacle"_s).isEmpty(); }

QString Captures::fileName(const QString &game)
{
    static const QRegularExpression bad(u"[/\\\\:*?\"<>|\\x00-\\x1f]+"_s);
    QString name = QString(game).replace(bad, u" "_s).simplified().left(80).trimmed();
    while (name.startsWith(u'.'))
        name = name.mid(1).trimmed();
    return name.isEmpty() ? u"Pelihalli"_s : name;
}

// Which monitor has the focus, from the compositor
QString Captures::focusedMonitor()
{
    const auto ask = [](const QString &program, const QStringList &arguments) {
        QProcess p;
        p.start(program, arguments);
        return p.waitForFinished(1000) ? QJsonDocument::fromJson(p.readAllStandardOutput()) : QJsonDocument();
    };
    if (!qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE")) {
        for (const QJsonValue &v : ask(u"hyprctl"_s, { u"-j"_s, u"monitors"_s }).array())
            if (v.toObject().value("focused"_L1).toBool())
                return v.toObject().value("name"_L1).toString();
    } else if (!qEnvironmentVariableIsEmpty("NIRI_SOCKET")) {
        return ask(u"niri"_s, { u"msg"_s, u"-j"_s, u"focused-output"_s }).object().value("name"_L1).toString();
    } else if (!qEnvironmentVariableIsEmpty("SWAYSOCK")) {
        for (const QJsonValue &v : ask(u"swaymsg"_s, { u"-t"_s, u"get_outputs"_s, u"-r"_s }).array())
            if (v.toObject().value("focused"_L1).toBool())
                return v.toObject().value("name"_L1).toString();
    }
    return {};
}

void Captures::take()
{
    if (m_taking)
        return;
    if (!canTake()) {
        emit failed(tr("Taking screenshots needs grim, or Spectacle on KDE."));
        return;
    }
    const Game *g = playing ? m_games->find(playing()) : nullptr;
    QString folder = picturesFolder();
    // Where they'll be found again, if the usual folder isn't looked into any more
    if (const QStringList all = folders(); !all.contains(folder) && !all.isEmpty())
        folder = all.first();
    const QString file = folder + u'/' + fileName(g ? g->name : QString()) + u' ' + QDateTime::currentDateTime().toString(u"yyyy-MM-dd HH-mm-ss"_s) + ".png"_L1;
    QDir().mkpath(folder);
    const QString grim = QStandardPaths::findExecutable(u"grim"_s);
    QStringList arguments;
    if (grim.isEmpty())
        arguments = { u"-b"_s, u"-n"_s, u"-m"_s, u"-o"_s, file };
    else if (const QString monitor = focusedMonitor(); !monitor.isEmpty())
        arguments = { u"-l"_s, u"3"_s, u"-o"_s, monitor, file };
    else
        arguments = { u"-l"_s, u"3"_s, file };
    m_taking = true;
    auto *p = new QProcess(this);
    p->setStandardInputFile(QProcess::nullDevice());
    p->setStandardOutputFile(QProcess::nullDevice());
    p->setStandardErrorFile(QProcess::nullDevice());
    const auto done = [this, p, file] {
        if (!std::exchange(m_taking, false))
            return;
        p->deleteLater();
        if (QFileInfo(file).size() <= 0) {
            QFile::remove(file);
            emit failed(tr("The screenshot didn't work."));
            return;
        }
        emit taken(file);
        m_soon.start();
    };
    connect(p, &QProcess::finished, this, done);
    connect(p, &QProcess::errorOccurred, this, done);
    p->start(grim.isEmpty() ? QStandardPaths::findExecutable(u"spectacle"_s) : grim, arguments);
}
