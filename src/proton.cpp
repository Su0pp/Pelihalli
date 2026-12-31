#include "proton.h"
#include "appinfo.h"
#include "vdf.h"
#include "relay.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThreadPool>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

struct Source { const char *key, *title, *about, *web; QStringList urls; };

const QList<Source> &allSources()
{
    static const QList<Source> list{
        { "ge", "GE-Proton", QT_TRANSLATE_NOOP("Proton", "Valve's Proton with extra game fixes and video codecs. A good first try when a game doesn't work."),
          "https://github.com/GloriousEggroll/proton-ge-custom",
          { u"https://api.github.com/repos/GloriousEggroll/proton-ge-custom/releases"_s } },
        { "dw", "dwproton", QT_TRANSLATE_NOOP("Proton", "Dawn Winery's Proton, with fixes aimed at anime and gacha games."),
          "https://dawn.wine/dawn-winery/dwproton",
          { u"https://api.github.com/repos/dawn-winery/dwproton-mirror/releases"_s,
            u"https://dawn.wine/api/v1/repos/dawn-winery/dwproton/releases"_s } },
        { "umu", "UMU-Proton", QT_TRANSLATE_NOOP("Proton", "Valve's stable Proton packaged for use without Steam."),
          "https://github.com/Open-Wine-Components/umu-proton",
          { u"https://api.github.com/repos/Open-Wine-Components/umu-proton/releases"_s } },
    };
    return list;
}

// For version numbers, so the same in every language
QCollator natural()
{
    QCollator c{ QLocale(QLocale::English) };
    c.setNumericMode(true);
    return c;
}

bool foreign(const QString &name)
{
    const bool arm = name.contains("aarch64"_L1) || name.contains("arm64"_L1);
    return arm != QSysInfo::currentCpuArchitecture().startsWith("arm"_L1);
}

// A Proton build has a `proton` script and a manifest.
bool isBuild(const QString &dir)
{
    return QFileInfo(dir + "/proton"_L1).isFile() && QFileInfo(dir + "/toolmanifest.vdf"_L1).isFile();
}

} // namespace

QString Proton::toolsFolder(const QString &steamRoot, const QString &home)
{
    // Without Steam: where umu-launcher looks
    return (steamRoot.isEmpty() ? home + "/.local/share/Steam"_L1 : steamRoot) + "/compatibilitytools.d"_L1;
}

QList<Proton::Build> Proton::findBuilds(const QString &steamRoot, const QString &home)
{
    QList<Build> out;
    QSet<QString> seen;
    auto look = [&](const QString &folder, bool valve) {
        const bool ours = !valve && folder.startsWith(home);
        for (const QFileInfo &f : QDir(folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString path = f.absoluteFilePath(), real = f.canonicalFilePath();
            if (seen.contains(real) || !isBuild(path))
                continue;
            seen.insert(real);
            Build b;
            b.path = path;
            b.removable = ours && QFileInfo(folder).isWritable();
            b.name = f.fileName();
            // The name Steam shows, when the build gives one
            const Vdf tool = Vdf::load(path + "/compatibilitytool.vdf"_L1);
            const Vdf &tools = tool[u"compatibilitytools"][u"compat_tools"];
            if (!tools.children.isEmpty() && !tools.children.first().text(u"display_name").isEmpty())
                b.name = tools.children.first().text(u"display_name");
            const QString n = b.name.toLower();
            b.source = valve ? u"valve"_s : n.startsWith("ge-proton"_L1) ? u"ge"_s
                     : n.startsWith("dwproton"_L1) ? u"dw"_s : n.startsWith("umu-proton"_L1) ? u"umu"_s : u"other"_s;
            out << b;
        }
    };
    if (!steamRoot.isEmpty())
        for (const QString &apps : Steam::libraryFolders(steamRoot))
            look(apps + "/common"_L1, true);
    look(toolsFolder(steamRoot, home), false);
    look(home + "/.local/share/Steam/compatibilitytools.d"_L1, false);
    look(home + "/.local/share/umu/compatibilitytools"_L1, false);
    look(u"/usr/share/steam/compatibilitytools.d"_s, false);
    look(u"/usr/local/share/steam/compatibilitytools.d"_s, false);
    for (const QString &dir : qEnvironmentVariable("STEAM_EXTRA_COMPAT_TOOLS_PATHS").split(u':', Qt::SkipEmptyParts))
        look(dir, false);

    const QCollator c = natural();
    std::stable_sort(out.begin(), out.end(), [&](const Build &a, const Build &b) { return c.compare(a.name, b.name) > 0; });
    return out;
}

QList<Proton::Release> Proton::parseReleases(const QByteArray &json, bool *ok)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    *ok = doc.isArray();
    QList<Release> out;
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject();
        Release r;
        r.tag = o.value("tag_name"_L1).toString();
        r.date = o.value("published_at"_L1).toString().left(10);
        r.preview = o.value("prerelease"_L1).toBool();
        // It becomes part of a path
        static const QRegularExpression plain(u"^[A-Za-z0-9][A-Za-z0-9._+-]*$"_s);
        if (o.value("draft"_L1).toBool() || !plain.match(r.tag).hasMatch())
            continue;
        for (const QJsonValue &a : o.value("assets"_L1).toArray()) {
            const QJsonObject asset = a.toObject();
            const QString name = asset.value("name"_L1).toString();
            const QString url = asset.value("browser_download_url"_L1).toString();
            if (foreign(name))
                continue;
            if (name.endsWith("sha512sum"_L1)) {
                r.sumUrl = url;
            } else if (r.url.isEmpty() && (name.endsWith(".tar.gz"_L1) || name.endsWith(".tar.xz"_L1) || name.endsWith(".tar.zst"_L1))) {
                r.url = url;
                r.archive = name;
                r.size = asset.value("size"_L1).toInteger();
                const QString digest = asset.value("digest"_L1).toString();
                if (digest.startsWith("sha256:"_L1))
                    r.sha256 = digest.mid(7).toLower();
            }
        }
        if (!r.url.isEmpty())
            out << r;
    }
    return out;
}

Proton::Proton(QObject *parent) : QObject(parent) { scan(); }

Proton::~Proton()
{
    for (const auto &j : std::as_const(m_jobs)) {
        j->cancelled = true;
        if (j->reply)
            j->reply->disconnect(this);
        if (j->tar) {
            j->tar->disconnect(this);
            j->tar->kill();
            j->tar->waitForFinished(2000);
        }
    }
}

void Proton::scan()
{
    m_steam = Steam::find(QDir::homePath());
    m_tools = toolsFolder(m_steam.root, QDir::homePath());
    m_builds = findBuilds(m_steam.root, QDir::homePath());
    if (m_valveApps.isEmpty()) {
        m_valveApps = { { u"4628710"_s, u"Proton 11.0"_s }, { u"3658110"_s, u"Proton 10.0"_s }, { u"2805730"_s, u"Proton 9.0"_s },
                        { u"1493710"_s, u"Proton Experimental"_s }, { u"2180100"_s, u"Proton Hotfix"_s } };
        // Steam's own list knows versions newer than this program
        if (m_steam.isValid()) {
            QPointer<Proton> self(this);
            QThreadPool::globalInstance()->start([self, path = m_steam.root + "/appcache/appinfo.vdf"_L1] {
                static const QRegularExpression numbered(u"^Proton (\\d+)\\.0( \\(Beta\\))?$"_s);
                QHash<QString, QString> found;
                const auto apps = AppInfo::load(path);
                for (auto it = apps.cbegin(); it != apps.cend(); ++it) {
                    const auto m = numbered.match(it->name);
                    if (it->type == "tool"_L1 && m.hasMatch() && m.captured(1).toInt() >= 9)
                        found.insert(it.key(), it->name);
                }
                QMetaObject::invokeMethod(qApp, [self, found] {
                    if (!self || found.isEmpty())
                        return;
                    self->m_valveApps.insert(found);
                    emit self->installedChanged();
                }, Qt::QueuedConnection);
            });
        }
    }
    emit installedChanged();
    if (!m_releases.isEmpty())
        emit releasesChanged(); // which of them are installed
}

QVariantList Proton::sources() const
{
    QVariantList out;
    for (const Source &s : allSources())
        out << QVariantMap{ { u"key"_s, QLatin1String(s.key) }, { u"title"_s, QLatin1String(s.title) },
                            { u"about"_s, tr(s.about) }, { u"web"_s, QLatin1String(s.web) } };
    return out;
}

QVariantList Proton::installed() const
{
    QVariantList out;
    for (const Build &b : m_builds)
        out << QVariantMap{ { u"path"_s, b.path }, { u"name"_s, b.name }, { u"source"_s, b.source }, { u"removable"_s, b.removable } };
    return out;
}

QVariantList Proton::valve() const
{
    QList<std::pair<QString, QString>> apps;
    for (auto it = m_valveApps.cbegin(); it != m_valveApps.cend(); ++it)
        apps << std::pair(it.value(), it.key());
    const QCollator c = natural();
    std::sort(apps.begin(), apps.end(), [&](const auto &a, const auto &b) {
        const bool x = a.first.at(7).isDigit(), y = b.first.at(7).isDigit(); // numbered ones first
        return x != y ? x : c.compare(a.first, b.first) > 0;
    });
    const QStringList folders = m_steam.isValid() ? Steam::libraryFolders(m_steam.root) : QStringList();
    QVariantList out;
    for (const auto &[name, id] : std::as_const(apps)) {
        bool here = false;
        for (const QString &f : folders) {
            const QString dir = Steam::installDir(f, id);
            here = here || (!dir.isEmpty() && isBuild(dir));
        }
        out << QVariantMap{ { u"appId"_s, id }, { u"name"_s, name }, { u"installed"_s, here } };
    }
    return out;
}

// Archives unpack to a folder named after the tag, sometimes with the architecture added
bool Proton::has(const QString &tag) const
{
    return std::any_of(m_builds.cbegin(), m_builds.cend(), [&](const Build &b) {
        const QString folder = QFileInfo(b.path).fileName();
        return folder == tag || folder == tag + "-x86_64"_L1 || folder == tag + "-aarch64"_L1 || folder == tag + "-arm64"_L1;
    });
}

QVariantMap Proton::releases() const
{
    QVariantMap out;
    for (const Source &s : allSources()) {
        const Listing l = m_releases.value(QLatin1String(s.key));
        QVariantList list;
        for (const Release &r : l.list)
            list << QVariantMap{ { u"tag"_s, r.tag }, { u"date"_s, r.date }, { u"size"_s, r.size },
                                 { u"installed"_s, has(r.tag) }, { u"preview"_s, r.preview } };
        out.insert(QLatin1String(s.key), QVariantMap{ { u"state"_s, l.state }, { u"list"_s, list } });
    }
    return out;
}

QVariantMap Proton::jobs() const
{
    QVariantMap out;
    for (const auto &j : m_jobs)
        out.insert(j->release.tag, QVariantMap{ { u"progress"_s, j->progress }, { u"step"_s, j->step } });
    return out;
}

void Proton::fetch(const QString &source, bool force)
{
    const QString state = m_releases.value(source).state;
    if (state == "loading"_L1 || (state == "ready"_L1 && !force))
        return;
    for (const Source &s : allSources()) {
        if (source != QLatin1String(s.key))
            continue;
        m_releases[source].state = u"loading"_s;
        emit releasesChanged();
        // PELIHALLI_PROTON_API points this at a test server.
        const QString test = qEnvironmentVariable("PELIHALLI_PROTON_API");
        ask(source, test.isEmpty() ? s.urls : QStringList{ test + u'/' + source });
    }
}

// Tries the addresses in order until one gives a list.
void Proton::ask(const QString &source, const QStringList &urls)
{
    QNetworkRequest request(QUrl(urls.first() + "?per_page=30&limit=30"_L1)); // GitHub's and Forgejo's names for it
    request.setTransferTimeout(20000);
    request.setRawHeader("Accept", "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, u"Pelihalli"_s); // GitHub refuses requests without one
    QNetworkReply *reply = m_net.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, source, urls] {
        reply->deleteLater();
        bool ok = false;
        const QList<Release> list = parseReleases(reply->readAll(), &ok);
        if (ok && reply->error() == QNetworkReply::NoError && !list.isEmpty()) {
            m_releases[source] = { u"ready"_s, list };
        } else if (urls.size() > 1) {
            ask(source, urls.mid(1));
            return;
        } else {
            m_releases[source].state = u"failed"_s;
        }
        emit releasesChanged();
    });
}

void Proton::install(const QString &source, const QString &tag)
{
    if (has(tag) || std::any_of(m_jobs.cbegin(), m_jobs.cend(), [&](const auto &j) { return j->release.tag == tag; }))
        return;
    for (const Release &r : m_releases.value(source).list) {
        if (r.tag != tag)
            continue;
        if (r.sumUrl.isEmpty() && r.sha256.isEmpty()) {
            emit failed(tr("%1 has no checksum to verify it with, so it wasn't downloaded.").arg(tag));
            return;
        }
        auto job = std::make_shared<Job>();
        job->release = r;
        m_jobs << job;
        emit jobsChanged();
        if (m_jobs.size() == 1)
            next();
        return;
    }
}

void Proton::next()
{
    if (!m_jobs.isEmpty())
        download(m_jobs.first());
}

void Proton::setProgress(const std::shared_ptr<Job> &job, double value)
{
    if (int(value * 200) == int(job->progress * 200))
        return;
    job->progress = value;
    emit jobsChanged();
}

void Proton::download(const std::shared_ptr<Job> &job)
{
    if (!QDir().mkpath(m_tools)) {
        end(job, tr("%1 couldn't be created.").arg(m_tools));
        return;
    }
    // Unpacked it's about three times the size, and the archive is there meanwhile
    const qint64 need = job->release.size * 4;
    const qint64 space = QStorageInfo(m_tools).bytesAvailable();
    if (space >= 0 && space < need) {
        end(job, tr("There isn't enough free space: about %1 is needed.").arg(QLocale().formattedDataSize(need)));
        return;
    }
    job->dir = std::make_unique<QTemporaryDir>(m_tools + "/.pelihalli-XXXXXX"_L1);
    job->file = std::make_unique<QFile>(job->dir->filePath(u"archive"_s));
    if (!job->dir->isValid() || !job->file->open(QIODevice::WriteOnly)) {
        end(job, tr("%1 can't be written to.").arg(m_tools));
        return;
    }
    job->step = u"downloading"_s;
    emit jobsChanged();

    QNetworkRequest request{ QUrl(job->release.url) };
    request.setTransferTimeout(30000); // of silence, not in all
    Relay::self().fit(m_net);
    request.setHeader(QNetworkRequest::UserAgentHeader, u"Pelihalli"_s);
    job->reply = m_net.get(request);
    QNetworkReply *reply = job->reply;
    auto take = [job, reply] {
        const QByteArray data = reply->isOpen() ? reply->readAll() : QByteArray(); // closed when cancelled
        job->sha512.addData(data);
        job->sha256.addData(data);
        return job->file->write(data) == data.size();
    };
    connect(reply, &QNetworkReply::readyRead, this, [this, job, reply, take] {
        if (!take())
            reply->abort(); // the disk filled up
        const qint64 total = std::max<qint64>(job->release.size, 1);
        setProgress(job, std::min(1.0, double(job->file->pos()) / total));
    });
    connect(reply, &QNetworkReply::finished, this, [this, job, reply, take] {
        reply->deleteLater();
        const bool wrote = take() && job->file->flush();
        job->file->close();
        if (job->cancelled)
            end(job, {});
        else if (!wrote)
            end(job, tr("The download couldn't be saved. Is the disk full?"));
        else if (reply->error() != QNetworkReply::NoError)
            end(job, tr("%1 couldn't be downloaded: %2").arg(job->release.tag, reply->errorString()));
        else
            check(job);
    });
}

void Proton::check(const std::shared_ptr<Job> &job)
{
    job->step = u"checking"_s;
    emit jobsChanged();
    const QString wrong = tr("%1 didn't match its checksum, so it was thrown away. Try again.").arg(job->release.tag);
    if (!job->release.sha256.isEmpty() && job->sha256.result().toHex() != job->release.sha256.toLatin1()) {
        end(job, wrong);
        return;
    }
    if (job->release.sumUrl.isEmpty()) {
        unpack(job);
        return;
    }
    QNetworkRequest request{ QUrl(job->release.sumUrl) };
    request.setTransferTimeout(20000);
    request.setHeader(QNetworkRequest::UserAgentHeader, u"Pelihalli"_s);
    job->reply = m_net.get(request);
    QNetworkReply *reply = job->reply;
    connect(reply, &QNetworkReply::finished, this, [this, job, reply, wrong] {
        reply->deleteLater();
        if (job->cancelled) {
            end(job, {});
        } else if (reply->error() != QNetworkReply::NoError) {
            end(job, tr("The checksum of %1 couldn't be downloaded.").arg(job->release.tag));
        } else if (!reply->readAll().toLower().contains(job->sha512.result().toHex())) {
            end(job, wrong);
        } else {
            unpack(job);
        }
    });
}

void Proton::unpack(const std::shared_ptr<Job> &job)
{
    job->step = u"unpacking"_s;
    emit jobsChanged();
    const QString out = job->dir->filePath(u"out"_s);
    QDir().mkpath(out);
    job->tar = new QProcess(this);
    job->tar->setProgram(u"tar"_s);
    job->tar->setArguments({ u"-xf"_s, job->file->fileName(), u"--no-same-owner"_s, u"-C"_s, out });
    job->tar->setStandardOutputFile(QProcess::nullDevice());
    connect(job->tar, &QProcess::errorOccurred, this, [this, job](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            end(job, tr("The “tar” command wasn't found."));
    });
    connect(job->tar, &QProcess::finished, this, [this, job, out](int code, QProcess::ExitStatus status) {
        if (job->cancelled) {
            end(job, {});
            return;
        }
        if (code != 0 || status != QProcess::NormalExit) {
            end(job, tr("%1 couldn't be unpacked: %2").arg(job->release.tag, QString::fromUtf8(job->tar->readAllStandardError()).trimmed().right(200)));
            return;
        }
        const QStringList top = QDir(out).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        if (top.size() != 1 || !isBuild(out + u'/' + top.first())) {
            end(job, tr("%1 doesn't look like a Proton build.").arg(job->release.tag));
            return;
        }
        const QString target = m_tools + u'/' + top.first();
        if (QFileInfo::exists(target) || !QDir().rename(out + u'/' + top.first(), target)) {
            end(job, tr("%1 is in the way.").arg(target));
            return;
        }
        end(job, {});
    });
    job->tar->start();
}

void Proton::end(const std::shared_ptr<Job> &job, const QString &error)
{
    if (!m_jobs.removeOne(job))
        return;
    if (job->tar)
        job->tar->deleteLater();
    // Removing thousands of unpacked files takes a moment
    std::shared_ptr<QTemporaryDir> dir(std::move(job->dir));
    job->file.reset();
    if (dir)
        QThreadPool::globalInstance()->start([dir] { dir->remove(); });
    emit jobsChanged();
    if (!error.isEmpty())
        emit failed(error);
    else if (!job->cancelled)
        emit message(tr("%1 is installed. Restart Steam to use it there too.").arg(job->release.tag));
    scan();
    next();
}

void Proton::cancel(const QString &tag)
{
    for (const auto &j : std::as_const(m_jobs)) {
        if (j->release.tag != tag)
            continue;
        const std::shared_ptr<Job> job = j;
        job->cancelled = true;
        if (job->reply && job->reply->isRunning())
            job->reply->abort();
        else if (job->tar && job->tar->state() != QProcess::NotRunning)
            job->tar->kill();
        else
            end(job, {});
        return;
    }
}

void Proton::remove(const QString &path)
{
    const auto it = std::find_if(m_builds.cbegin(), m_builds.cend(), [&](const Build &b) { return b.path == path; });
    if (it == m_builds.cend() || !it->removable)
        return;
    const QString name = it->name;
    if (QFileInfo(path).isSymLink()) { // set up by hand: only the link goes
        QFile::remove(path);
        scan();
        return;
    }
    // Out of the way first, so nobody sees half a build
    const QString away = QFileInfo(path).path() + "/.pelihalli-removed-"_L1 + QString::number(QDateTime::currentMSecsSinceEpoch());
    if (!QDir().rename(path, away)) {
        emit failed(tr("%1 couldn't be removed.").arg(name));
        return;
    }
    QThreadPool::globalInstance()->start([away] { QDir(away).removeRecursively(); });
    emit message(tr("%1 is removed").arg(name));
    scan();
}

void Proton::installValve(const QString &appId)
{
    const QStringList cmd = Steam::command(m_steam, u"install"_s, appId);
    if (!m_steam.isValid() || QStandardPaths::findExecutable(cmd.first()).isEmpty()) {
        emit failed(tr("Valve's Proton comes through Steam, which wasn't found."));
        return;
    }
    QProcess p;
    p.setProgram(cmd.first());
    p.setArguments(cmd.mid(1));
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    if (p.startDetached())
        emit message(tr("Steam is opening the install window for %1").arg(m_valveApps.value(appId)));
}

void Proton::openFolder()
{
    QDir().mkpath(m_tools);
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_tools));
}

QString Proton::nameOf(const QString &choice)
{
    if (choice.isEmpty())
        return tr("Newest UMU-Proton");
    if (choice == "GE-Proton"_L1)
        return tr("Newest GE-Proton");
    const QString folder = QFileInfo(choice).fileName();
    return QFileInfo::exists(choice) ? folder : tr("%1 (missing)").arg(folder);
}
