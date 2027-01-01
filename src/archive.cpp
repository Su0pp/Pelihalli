#include "archive.h"

#include "database.h"
#include "secrets.h"
#include "stores.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDirIterator>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QVariant>

using namespace Qt::StringLiterals;

bool Archive::again = false;
qint64 Archive::s_restored = 0;

namespace {

constexpr int layout = 1; // of the file

// In ~/.config/pelihalli
const QStringList plainConfig{ u"pelihalli.conf"_s, u"controllers.txt"_s, u"layouts.json"_s };
const QStringList secretConfig{ u"steam-api-key"_s, u"steamgriddb-key"_s, u"igdb-keys"_s, u"retroachievements"_s, u"mod-io"_s, u"gg-deals-key"_s, u"epic"_s, u"gog"_s, u"itch"_s, u"humble"_s };
// In ~/.local/share/pelihalli, besides library.db and art
const QStringList plainData{ u"notes"_s, u"achievements"_s, u"deals.json"_s, u"humble.json"_s };

QString config(const QString &name) { return Secrets::path(name); }
QString data(const QString &name) { return Stores::dataFolder(name); }
QString waiting() { return data(u"restore"_s); }

// Files and folders, without following links
bool copy(const QString &from, const QString &to)
{
    const QFileInfo f(from);
    if (f.isSymLink())
        return true;
    if (!f.isDir()) {
        QDir().mkpath(QFileInfo(to).path());
        return QFile::copy(from, to);
    }
    bool ok = QDir().mkpath(to);
    for (const QString &name : QDir(from).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot))
        ok = copy(from + u'/' + name, to + u'/' + name) && ok;
    return ok;
}

bool move(const QString &from, const QString &to)
{
    if (QDir().rename(from, to))
        return true;
    // Another drive
    if (!copy(from, to))
        return false;
    return QFileInfo(from).isDir() ? QDir(from).removeRecursively() : QFile::remove(from);
}

// Pictures chosen by hand can't be found again; the others are
QStringList chosenArt(const QString &library)
{
    QStringList out;
    const QString name = u"archive-art"_s, art = data(u"art"_s) + u'/';
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, name);
        db.setDatabaseName(library);
        if (db.open()) {
            QSqlQuery q(db);
            q.exec(u"SELECT chosen_cover, chosen_hero, chosen_logo FROM games"_s);
            while (q.next())
                for (int i = 0; i < 3; ++i)
                    if (const QString p = q.value(i).toString(); p.startsWith(art) && !p.contains("/../"_L1) && QFile::exists(p))
                        out << p.mid(art.size());
        }
    }
    QSqlDatabase::removeDatabase(name);
    return out;
}

bool sound(const QString &library)
{
    const QString name = u"archive-sound"_s;
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, name);
        db.setDatabaseName(library);
        if (db.open()) {
            QSqlQuery q(db);
            ok = q.exec(u"PRAGMA quick_check"_s) && q.next() && q.value(0).toString() == "ok"_L1 && q.exec(u"SELECT count(*) FROM games"_s);
        }
    }
    QSqlDatabase::removeDatabase(name);
    return ok;
}

// Another user name, and pictures that aren't here
void settle(const QString &library, const QString &oldHome)
{
    const QString name = u"archive-settle"_s;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, name);
        db.setDatabaseName(library);
        if (db.open()) {
            QSqlQuery q(db);
            q.exec(u"UPDATE sessions SET open=0"_s);
            if (const QString home = QDir::homePath(); !oldHome.isEmpty() && oldHome != home)
                for (const char *c : { "cover", "hero", "logo", "path", "options", "workdir", "proton", "prefix", "details", "chosen_cover", "chosen_hero", "chosen_logo", "found_cover", "found_hero", "found_logo" }) {
                    q.prepare(u"UPDATE games SET %1=replace(%1, ?, ?) WHERE instr(%1, ?) > 0"_s.arg(QLatin1String(c)));
                    q.addBindValue(QString(oldHome + u'/'));
                    q.addBindValue(QString(home + u'/'));
                    q.addBindValue(QString(oldHome + u'/'));
                    q.exec();
                }
            for (const char *c : { "chosen_cover", "chosen_hero", "chosen_logo", "found_cover", "found_hero", "found_logo" }) {
                QStringList gone;
                q.exec(u"SELECT DISTINCT %1 FROM games WHERE %1 LIKE '/%'"_s.arg(QLatin1String(c)));
                while (q.next())
                    if (const QString p = q.value(0).toString(); !QFile::exists(p))
                        gone << p;
                for (const QString &p : std::as_const(gone)) {
                    q.prepare(u"UPDATE games SET %1='' WHERE %1=?"_s.arg(QLatin1String(c)));
                    q.addBindValue(p);
                    q.exec();
                }
            }
        }
    }
    QSqlDatabase::removeDatabase(name);
}

QJsonObject about(const QString &folder)
{
    QFile f(folder + "/about.json"_L1);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

} // namespace

QString Archive::folder()
{
    const QString kept = QSettings().value(u"archiveFolder"_s).toString(), documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QFileInfo(kept).isDir() ? kept : QFileInfo(documents).isDir() ? documents : QDir::homePath();
}
qint64 Archive::last() { return QSettings().value(u"archiveLast"_s).toLongLong(); }

void Archive::run(const QStringList &arguments, const std::function<void(bool)> &done)
{
    auto *p = new QProcess(this);
    p->setStandardInputFile(QProcess::nullDevice());
    p->setStandardOutputFile(QProcess::nullDevice());
    p->setStandardErrorFile(QProcess::nullDevice());
    connect(p, &QProcess::finished, this, [p, done](int code, QProcess::ExitStatus how) {
        p->deleteLater();
        done(how == QProcess::NormalExit && code == 0);
    });
    connect(p, &QProcess::errorOccurred, this, [p, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        p->deleteLater();
        done(false);
    });
    p->start(u"tar"_s, arguments);
}

void Archive::make(const QString &folder, bool keys)
{
    if (m_busy || !collect)
        return;
    const auto dir = std::make_shared<QTemporaryDir>(data(u"backup-XXXXXX"_s)); // only the user can look into it
    if (!dir->isValid() || !QFileInfo(folder).isWritable()) {
        emit failed(tr("Nothing can be written to %1.").arg(folder));
        return;
    }
    // Said before the settings are copied, so they have it as well
    const qint64 before = last(), now = QDateTime::currentSecsSinceEpoch();
    QSettings().setValue(u"archiveFolder"_s, folder);
    const QString at = dir->path();
    QDir().mkpath(at + "/config"_L1);
    QDir().mkpath(at + "/data"_L1);
    const QString library = at + "/data/library.db"_L1;
    bool ok = collect(library);
    QStringList names = plainConfig;
    if (keys)
        names += secretConfig;
    for (const QString &n : std::as_const(names))
        if (QFileInfo::exists(config(n)))
            ok = copy(config(n), at + "/config/"_L1 + n) && ok;
    for (const QString &n : plainData)
        if (QFileInfo::exists(data(n)))
            ok = copy(data(n), at + "/data/"_L1 + n) && ok;
    for (const QString &n : chosenArt(library))
        if (const QString to = at + "/data/art/"_L1 + n; !QFile::exists(to))
            ok = copy(data(u"art/"_s + n), to) && ok;

    int games = 0;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, u"archive-count"_s);
        db.setDatabaseName(library);
        if (db.open()) {
            QSqlQuery q(db);
            if (q.exec(u"SELECT count(*) FROM games WHERE kind='game'"_s) && q.next())
                games = q.value(0).toInt();
        }
    }
    QSqlDatabase::removeDatabase(u"archive-count"_s);
    QFile f(at + "/about.json"_L1);
    ok = ok && f.open(QIODevice::WriteOnly)
        && f.write(QJsonDocument(QJsonObject{ { u"pelihalli"_s, QCoreApplication::applicationVersion() }, { u"layout"_s, layout }, { u"library"_s, Database::newest }, { u"made"_s, now }, { u"home"_s, QDir::homePath() },
                                              { u"computer"_s, QSysInfo::machineHostName() }, { u"keys"_s, keys }, { u"games"_s, games },
                                              { u"notes"_s, QDir(at + "/data/notes"_L1).entryList({ u"*.md"_s }, QDir::Files).size() } }).toJson()) > 0;
    f.close();
    if (!ok) {
        emit failed(tr("The backup couldn't be put together. Is the drive full?"));
        return;
    }
    const QString start = folder + "/pelihalli-"_L1 + QDate::currentDate().toString(Qt::ISODate);
    QString to = start + ".tar.gz"_L1;
    for (int i = 2; QFile::exists(to); ++i)
        to = start + u'-' + QString::number(i) + ".tar.gz"_L1;
    QFile part(to + ".part"_L1);
    if (!part.open(QIODevice::WriteOnly) || !part.setPermissions(QFile::ReadOwner | QFile::WriteOwner)) {
        emit failed(tr("Nothing can be written to %1.").arg(folder));
        return;
    }
    part.close();
    setBusy(true);
    run({ u"-czf"_s, to + ".part"_L1, u"-C"_s, at, u"about.json"_s, u"config"_s, u"data"_s }, [this, dir, to, before, now](bool made) {
        made = made && QFile::rename(to + ".part"_L1, to);
        if (made) {
            QSettings().setValue(u"archiveLast"_s, now);
            emit message(tr("Saved as %1").arg(QFileInfo(to).fileName()));
        } else {
            QFile::remove(to + ".part"_L1);
            QSettings().setValue(u"archiveLast"_s, before);
            emit failed(tr("The backup couldn't be written. Is the drive full?"));
        }
        setBusy(false);
    });
}

void Archive::drop() { QDir(waiting()).removeRecursively(); }

void Archive::check(const QString &file)
{
    if (m_busy)
        return;
    drop();
    QDir().mkpath(waiting());
    QFile::setPermissions(waiting(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    setBusy(true);
    run({ u"-xzf"_s, file, u"-C"_s, waiting(), u"--no-same-owner"_s, u"--no-same-permissions"_s }, [this](bool ok) {
        setBusy(false);
        const QJsonObject a = about(waiting());
        QString why;
        if (!ok || a.value("layout"_L1).toInt() < 1 || !QFile::exists(waiting() + "/data/library.db"_L1))
            why = tr("That isn't a backup of Pelihalli, or it's damaged.");
        else if (a.value("layout"_L1).toInt() > layout || a.value("library"_L1).toInt() > Database::newest)
            why = tr("That backup is from a newer Pelihalli (%1). Update this one first.").arg(a.value("pelihalli"_L1).toString());
        for (QDirIterator it(waiting(), QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories); why.isEmpty() && it.hasNext();) {
            it.next();
            if (it.fileInfo().isSymLink() || !(it.fileInfo().isFile() || it.fileInfo().isDir())) // none of ours has any
                why = tr("That isn't a backup of Pelihalli, or it's damaged.");
        }
        if (why.isEmpty() && !sound(waiting() + "/data/library.db"_L1))
            why = tr("The library in that backup is damaged.");
        if (!why.isEmpty()) {
            drop();
            emit failed(why);
            return;
        }
        emit checked({ { u"made"_s, a.value("made"_L1).toInteger() }, { u"version"_s, a.value("pelihalli"_L1).toString() }, { u"games"_s, a.value("games"_L1).toInt() },
                       { u"notes"_s, a.value("notes"_L1).toInt() }, { u"keys"_s, a.value("keys"_L1).toBool() }, { u"computer"_s, a.value("computer"_L1).toString() } });
    });
}

void Archive::restore()
{
    QFile go(waiting() + "/go"_L1);
    if (about(waiting()).isEmpty() || !go.open(QIODevice::WriteOnly)) {
        emit failed(tr("The backup couldn't be put back."));
        return;
    }
    go.close();
    again = true;
    QCoreApplication::exit(0);
}

bool Archive::apply()
{
    const QString from = waiting(), old = data(u"before-restore"_s);
    if (!QFile::exists(from))
        return false;
    if (!QFile::exists(from + "/go"_L1)) { // looked at, and then not wanted
        drop();
        return false;
    }
    const QJsonObject a = about(from);
    const QString oldHome = a.value("home"_L1).toString(), home = QDir::homePath();
    if (!oldHome.isEmpty() && oldHome != home) {
        QFile f(from + "/config/pelihalli.conf"_L1);
        if (f.open(QIODevice::ReadWrite)) {
            const QByteArray text = f.readAll().replace(oldHome.toUtf8() + '/', home.toUtf8() + '/');
            f.resize(0);
            f.seek(0);
            f.write(text);
        }
    }
    // When this was cut off the last time, what's in there already is from before it
    if (QFile begun(from + "/begun"_L1); !begun.exists()) {
        if (!begun.open(QIODevice::WriteOnly))
            return false; // nothing can be written, so nothing is touched
        QDir(old).removeRecursively();
    }
    QDir().mkpath(old + "/config"_L1);
    QDir().mkpath(old + "/data"_L1);
    QFile::setPermissions(old, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    // Only names that are known, so nothing else in the file can get anywhere
    const auto place = [&](const QString &kind, const QString &name, const QString &to) {
        const QString fresh = from + u'/' + kind + u'/' + name;
        if (!QFileInfo::exists(fresh))
            return;
        const QString away = old + u'/' + kind + u'/' + name;
        if (QFileInfo::exists(to) && !QFileInfo::exists(away) && !move(to, away))
            return;
        if (QFileInfo::exists(to)) // half of it, from the last time
            QFileInfo(to).isDir() ? QDir(to).removeRecursively() : QFile::remove(to);
        QDir().mkpath(QFileInfo(to).path());
        move(fresh, to);
    };
    for (const QString &n : plainConfig + secretConfig)
        place(u"config"_s, n, config(n));
    for (const QString &n : plainData)
        place(u"data"_s, n, data(n));
    for (const char *n : { "library.db-wal", "library.db-shm" }) // these belong to the old one
        QDir().rename(data(QLatin1String(n)), old + "/data/"_L1 + QLatin1String(n));
    place(u"data"_s, u"library.db"_s, data(u"library.db"_s));
    // Pictures come on top of the ones that are there
    const QString art = from + "/data/art/"_L1;
    for (QDirIterator it(art, QDir::Files, QDirIterator::Subdirectories); it.hasNext();) {
        const QString p = it.next(), to = data(u"art/"_s + p.mid(art.size()));
        if (!QFile::exists(to))
            copy(p, to);
    }
    settle(data(u"library.db"_s), oldHome);
    // Keys are for the user alone, whatever the file said
    for (const QString &n : secretConfig) {
        if (const QFileInfo f(config(n)); f.isFile())
            QFile::setPermissions(f.filePath(), QFile::ReadOwner | QFile::WriteOwner);
        else if (f.isDir())
            QFile::setPermissions(f.filePath(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
    drop();
    s_restored = a.value("made"_L1).toInteger();
    return true;
}
