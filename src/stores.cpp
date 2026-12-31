#include "stores.h"
#include "library.h"
#include "relay.h"
#include "host.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThreadPool>
#include <QTimer>
#include <QUrlQuery>

#include <algorithm>
#include <csignal>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace {

// The versions this code was written against; a newer Pelihalli brings newer ones.
struct Tool { const char *name, *repo, *tag, *file, *armFile; };
const Tool &toolFor(const QString &store)
{
    static const Tool legendary{ "legendary", "legendary-gl/legendary", "0.21.1", "legendary_linux_x64", "legendary_linux_arm64" };
    static const Tool gogdl{ "gogdl", "Heroic-Games-Launcher/heroic-gogdl", "v1.4.1", "gogdl_linux_x86_64", "gogdl_linux_arm64" };
    return store == "epic"_L1 ? legendary : gogdl;
}

// The end of a name says more than its middle
QString shortened(const QString &s, qsizetype most) { return s.size() <= most ? s : s.first(most / 3) + u'…' + s.last(most - most / 3 - 1); }

bool isDirect(const QString &store) { return store == "itch"_L1 || store == "humble"_L1; }
const QString nothingYet = u"0"_s; // the version of a folder that was already there

QByteArray compact(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// A custom attribute of an Epic game
QString attribute(const QJsonObject &metadata, const char *name)
{
    return metadata.value("customAttributes"_L1).toObject().value(QLatin1String(name)).toObject().value("value"_L1).toString();
}

// GOG gives texts by language, with "*" for all
QString text(const QJsonValue &v)
{
    if (v.isString())
        return v.toString();
    const QJsonObject o = v.toObject();
    const QString s = o.value("*"_L1).toString();
    return s.isEmpty() ? o.value("en-US"_L1).toString() : s;
}

QString names(const QJsonArray &list)
{
    QStringList out;
    for (const QJsonValue &v : list)
        if (const QString s = text(v.toObject().value("name"_L1)); !s.isEmpty() && !out.contains(s))
            out << s;
    return out.join(u", "_s);
}

// The folder a game goes in, from the store: one name, never a way out of the chosen folder
QString plainFolder(const QString &name)
{
    const QString s = name.trimmed();
    return s == "."_L1 || s == ".."_L1 || s.contains(u'/') || s.contains(u'\0') ? QString() : s;
}

bool hasFiles(const QString &folder) { return !QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty(); }

// How a folder is called inside Proton, where Z: is the whole system
QString windowsPath(const QString &path) { return "Z:"_L1 + QString(path).replace(u'/', u'\\'); }

} // namespace

QString Stores::nameOf(const QString &store)
{
    return store == "epic"_L1 ? u"Epic Games"_s : store == "itch"_L1 ? u"itch.io"_s : store == "humble"_L1 ? u"Humble Bundle"_s : u"GOG"_s;
}

Stores::Stores(const GameModel *games, QObject *parent) : QObject(parent), m_games(games) 
{
    readAccounts();
    m_history = readJson(dataFolder(u"downloads.json"_s)).value("list"_L1).toArray().toVariantList();
}

Stores::~Stores()
{
    // Downloads stop in a way that lets them go on next time
    for (const auto &j : std::as_const(m_jobs)) {
        if (!j->process)
            continue;
        j->process->disconnect(this);
        interrupt(j->process, j->id.section(u':', 0, 0));
    }
    QElapsedTimer clock;
    clock.start();
    for (const QPointer<QProcess> &p : std::as_const(m_running)) {
        if (!p || p->state() == QProcess::NotRunning)
            continue;
        p->disconnect(this);
        if (p->arguments().contains(u"save-sync"_s) || p->arguments().contains(u"sync-saves"_s)) // half a save is worse than a wait
            p->waitForFinished(15000);
        if (p->state() == QProcess::NotRunning)
            continue;
        const bool job = std::any_of(m_jobs.cbegin(), m_jobs.cend(), [&](const auto &j) { return j->process == p; });
        if (!job || !p->waitForFinished(int(std::max<qint64>(500, 9000 - clock.elapsed())))) {
            killAll(p);
            p->waitForFinished(1000);
        }
    }
}

// ---- Places

QString Stores::dataFolder(const QString &name)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/pelihalli/"_L1 + name;
}

// The account's tokens are in here, so only its owner may look inside.
QString Stores::configFolder(const QString &store)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/pelihalli/"_L1 + store;
    if (!QFileInfo(dir).isDir())
        QDir().mkpath(dir);
    QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return dir;
}

QString Stores::defaultFolder()
{
    const QString last = QSettings().value(u"gamesFolder"_s).toString();
    return last.isEmpty() ? QDir::homePath() + "/Games"_L1 : last;
}

double Stores::freeSpace(const QString &folder)
{
    QString at = QDir::cleanPath(folder);
    while (!QFileInfo::exists(at) && at.contains(u'/') && at.size() > 1)
        at = QFileInfo(at).path();
    return double(QStorageInfo(at).bytesAvailable());
}

// PELIHALLI_STORES_API sends everything to a test server instead.
QString Stores::address(const QString &service, const QString &path)
{
    static const QHash<QString, QString> hosts{
        { u"library"_s, u"https://galaxy-library.gog.com"_s }, { u"gamesdb"_s, u"https://gamesdb.gog.com"_s },
        { u"content"_s, u"https://content-system.gog.com"_s }, { u"api"_s, u"https://api.gog.com"_s },
        { u"remote"_s, u"https://remote-config.gog.com"_s }, { u"gameplay"_s, u"https://gameplay.gog.com"_s },
        { u"users"_s, u"https://users.gog.com"_s }, { u"umu"_s, u"https://umu.openwinecomponents.org"_s },
        { u"github"_s, u"https://api.github.com"_s }, { u"releases"_s, u"https://github.com"_s },
    };
    const QString test = qEnvironmentVariable("PELIHALLI_STORES_API");
    return (test.isEmpty() ? hosts.value(service) : test + u'/' + service) + path;
}

void Stores::web(const QUrl &url, const Json &done, const QByteArray &token)
{
    QNetworkRequest r(url);
    r.setTransferTimeout(30000);
    r.setHeader(QNetworkRequest::UserAgentHeader, u"Pelihalli"_s);
    if (!token.isEmpty())
        r.setRawHeader("Authorization", "Bearer " + token);
    QNetworkReply *reply = m_net.get(r);
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        done(status == 200 && reply->error() != QNetworkReply::NoError ? 0 : status, reply->readAll());
    });
}

// ---- Accounts

void Stores::readAccounts()
{
    m_accounts[u"epic"_s].name = readJson(configFolder(u"epic"_s) + "/user.json"_L1).value("displayName"_L1).toString();
    const bool gog = !readJson(configFolder(u"gog"_s) + "/account.json"_L1).isEmpty();
    m_accounts[u"gog"_s].name = gog ? QSettings().value(u"gogName"_s, u"GOG"_s).toString() : QString();
    for (const QString &store : { u"itch"_s, u"humble"_s })
        m_accounts[store].name = m_direct.account(store);
    emit accountsChanged();
}

QVariantMap Stores::accounts() const
{
    QVariantMap out;
    for (auto it = m_accounts.cbegin(); it != m_accounts.cend(); ++it)
        out.insert(it.key(), QVariantMap{ { u"state"_s, it->working ? u"working"_s : it->name.isEmpty() ? u"out"_s : u"in"_s },
                                          { u"name"_s, it->name }, { u"listing"_s, it->listing } });
    return out;
}

void Stores::openSignIn(const QString &store)
{
    if (isDirect(store)) {
        QDesktopServices::openUrl(QUrl(store == "itch"_L1 ? u"https://itch.io/user/settings/api-keys"_s : u"https://www.humblebundle.com/home/library"_s));
        return;
    }
    QDesktopServices::openUrl(QUrl(store == "epic"_L1 ? u"https://legendary.gl/epiclogin"_s
        : u"https://auth.gog.com/auth?client_id=46899977096215655&redirect_uri=https%3A%2F%2Fembed.gog.com%2Fon_login_success%3Forigin%3Dclient&response_type=code&layout=galaxy"_s));
    tool(store, [](const QString &) {});
}

// The page shows a piece of JSON for Epic, and an address with the code in it for GOG.
QString Stores::codeIn(const QString &store, const QString &text, bool strict)
{
    if (store == "itch"_L1) // a key looks like many other things, so it has to be pasted
        return strict ? QString() : Direct::secretIn(store, text);
    if (store == "humble"_L1)
        return Direct::secretIn(store, text);
    static const QRegularExpression epic(u"\"authorizationCode\"\\s*:\\s*\"([0-9A-Za-z_-]{8,})\""_s);
    static const QRegularExpression gog(u"on_login_success\\?[^\\s]*\\bcode=([0-9A-Za-z_-]{8,})"_s);
    static const QRegularExpression bare(u"^[0-9A-Za-z_-]{16,}$"_s);
    if (const auto m = (store == "epic"_L1 ? epic : gog).match(text); m.hasMatch())
        return m.captured(1);
    QString s = text.trimmed();
    if (s.startsWith(u'"') && s.endsWith(u'"') && s.size() > 2)
        s = s.mid(1, s.size() - 2);
    if (!strict && s.startsWith("code="_L1))
        s = s.mid(5).section(u'&', 0, 0);
    return !strict && bare.match(s).hasMatch() ? s : QString();
}

bool Stores::signInFromClipboard(const QString &store)
{
    const QString text = QGuiApplication::clipboard()->text();
    return !codeIn(store, text, true).isEmpty() && signIn(store, text);
}

bool Stores::signIn(const QString &store, const QString &text)
{
    const QString code = codeIn(store, text);
    if (code.isEmpty() || m_accounts.value(store).working)
        return false;
    m_accounts[store].working = true;
    emit accountsChanged();
    if (isDirect(store)) {
        m_direct.signIn(store, code, [this, store, code](const QString &error) {
            m_accounts[store].working = false;
            readAccounts();
            if (!error.isEmpty()) {
                emit failed(error);
                return;
            }
            // What was copied is as good as a password, so it doesn't stay around
            if (QClipboard *c = QGuiApplication::clipboard(); Direct::secretIn(store, c->text()) == code)
                c->clear();
            const QString name = m_accounts.value(store).name;
            emit message(name == nameOf(store) ? tr("Signed in to %1").arg(name) : tr("Signed in to %1 as %2").arg(nameOf(store), name));
            refresh(store);
        });
        return true;
    }
    run(store, { u"auth"_s, u"--code"_s, code }, [this, store](const Result &r) {
        m_accounts[store].working = false;
        // gogdl says so in its answer; Legendary leaves no user behind
        if (store == "gog"_L1 && QJsonDocument::fromJson(r.out).object().contains("error"_L1))
            QFile::remove(configFolder(store) + "/account.json"_L1);
        readAccounts();
        if (!signedIn(store)) {
            emit failed(tr("%1 didn't accept the code. It only works once and for a few minutes, so open the page again and copy a new one.").arg(nameOf(store)));
            return;
        }
        if (store == "epic"_L1) {
            emit message(tr("Signed in to %1 as %2").arg(nameOf(store), m_accounts.value(store).name));
            refresh(store);
            return;
        }
        gogToken([this](const QByteArray &token, const QString &user) {
            web(QUrl(address(u"users"_s, "/users/"_L1 + user)), [this](int, const QByteArray &body) {
                const QString name = QJsonDocument::fromJson(body).object().value("username"_L1).toString();
                if (!name.isEmpty())
                    QSettings().setValue(u"gogName"_s, name);
                readAccounts();
                emit message(name.isEmpty() ? tr("Signed in to GOG") : tr("Signed in to %1 as %2").arg(u"GOG"_s, name));
                refresh(u"gog"_s);
            }, token);
        });
    });
    return true;
}

void Stores::signOut(const QString &store)
{
    for (const auto &j : std::as_const(m_jobs)) {
        if (j->id.startsWith(store + u':')) {
            emit failed(tr("Something from %1 is still being installed. Stop it first.").arg(nameOf(store)));
            return;
        }
    }
    auto out = [this, store] {
        if (isDirect(store)) {
            m_direct.signOut(store);
        } else if (store == "gog"_L1) {
            QFile::remove(configFolder(store) + "/account.json"_L1);
            QSettings().remove(u"gogName"_s);
        } else {
            QFile::remove(configFolder(store) + "/user.json"_L1); // also when Legendary couldn't
        }
        readAccounts();
        // Installed games stay and still start; the others leave until you sign in again
        emit listed(store, {}, {});
        emit message(tr("Signed out of %1").arg(nameOf(store)));
    };
    if (store == "epic"_L1)
        run(store, { u"auth"_s, u"--delete"_s }, [out](const Result &) { out(); });
    else
        out();
}

// ---- The programs

void Stores::tool(const QString &store, const std::function<void(const QString &)> &done)
{
    const Tool &t = toolFor(store);
    const QString name = QLatin1String(t.name);
    // PELIHALLI_TOOLS is a folder with stand-ins, for testing
    if (const QString test = qEnvironmentVariable("PELIHALLI_TOOLS"); !test.isEmpty()) {
        done(test + u'/' + name);
        return;
    }
    if (const QString own = Host::named(store == "epic"_L1 ? "PELIHALLI_LEGENDARY" : "PELIHALLI_GOGDL"); !own.isEmpty()) {
        done(own);
        return;
    }
    if (QStandardPaths::findExecutable(u"python3"_s).isEmpty()) {
        emit failed(tr("%1 needs Python 3, which wasn't found. Install it and try again.").arg(nameOf(store)));
        done({});
        return;
    }
    const QString folder = dataFolder(u"tools"_s), path = folder + u'/' + name + u'-' + QLatin1String(t.tag);
    if (QFileInfo(path).isExecutable()) {
        done(path);
        return;
    }
    auto &waiting = m_wanted[store];
    waiting << done;
    if (waiting.size() > 1)
        return; // on its way

    const QString file = QLatin1String(QSysInfo::currentCpuArchitecture().startsWith("arm"_L1) ? t.armFile : t.file);
    auto fail = [this, store, name](const QString &why) {
        emit failed(tr("%1, which talks to %2, couldn't be fetched: %3").arg(name, nameOf(store), why));
        toolReady(store, {});
    };
    web(QUrl(address(u"github"_s, u"/repos/%1/releases/tags/%2"_s.arg(QLatin1String(t.repo), QLatin1String(t.tag)))),
        [this, store, file, folder, path, name, fail](int status, const QByteArray &body) {
        QString url, digest;
        for (const QJsonValue &v : QJsonDocument::fromJson(body).object().value("assets"_L1).toArray()) {
            if (v.toObject().value("name"_L1).toString() == file) {
                url = v.toObject().value("browser_download_url"_L1).toString();
                digest = v.toObject().value("digest"_L1).toString();
            }
        }
        if (url.isEmpty()) {
            fail(status ? tr("GitHub answered with an error (%1). Try again later.").arg(status) : tr("GitHub couldn't be reached."));
            return;
        }
        if (!digest.startsWith("sha256:"_L1)) {
            fail(tr("it has no checksum to verify it with."));
            return;
        }
        web(QUrl(url), [this, store, folder, path, name, digest, fail](int code, const QByteArray &program) {
            if (code != 200) {
                fail(tr("the download didn't work. Try again later."));
                return;
            }
            if (QCryptographicHash::hash(program, QCryptographicHash::Sha256).toHex() != digest.mid(7).toLower().toLatin1()) {
                fail(tr("it didn't match its checksum, so it was thrown away."));
                return;
            }
            QDir().mkpath(folder);
            QSaveFile f(path);
            if (!f.open(QIODevice::WriteOnly) || f.write(program) != program.size()
                || !f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner) || !f.commit()) {
                fail(tr("%1 can't be written to.").arg(folder));
                return;
            }
            for (const QString &old : QDir(folder).entryList({ name + "-*"_L1 }, QDir::Files))
                if (folder + u'/' + old != path)
                    QFile::remove(folder + u'/' + old);
            toolReady(store, path);
        });
    });
}

void Stores::toolReady(const QString &store, const QString &path)
{
    const auto waiting = m_wanted.take(store);
    for (const auto &w : waiting)
        w(path);
}

void Stores::run(const QString &store, const QStringList &arguments, const Done &done, const Lines &line, QPointer<QProcess> *process)
{
    tool(store, [this, store, arguments, done, line, process](const QString &path) {
        if (path.isEmpty()) {
            done({});
            return;
        }
        auto *p = new QProcess(this);
        const QString config = configFolder(store);
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(store == "epic"_L1 ? u"LEGENDARY_CONFIG_PATH"_s : u"GOGDL_CONFIG_PATH"_s, config);
        env.insert(u"PYTHONUNBUFFERED"_s, u"1"_s);
        if (process) // a job of the queue
            Relay::self().fit(env);
        env.insert(u"PYTHONIOENCODING"_s, u"utf-8"_s);
        p->setProcessEnvironment(env);
        p->setProgram(path);
        p->setArguments(store == "epic"_L1 ? arguments : QStringList{ u"--auth-config-path"_s, config + "/account.json"_L1 } + arguments);
        p->setStandardInputFile(QProcess::nullDevice()); // a question it can't ask is answered with nothing
        // A group of its own, so its helpers can be stopped with it
        p->setChildProcessModifier([] { ::setpgid(0, 0); });
        m_running.removeIf([](const QPointer<QProcess> &r) { return !r; });
        m_running << p;
        if (process)
            *process = p;

        auto result = std::make_shared<Result>();
        auto rest = std::make_shared<QByteArray>();
        auto take = [p, result, rest, line](bool all) {
            result->out += p->readAllStandardOutput();
            *rest += p->readAllStandardError();
            // Progress may overwrite its line instead of starting a new one
            for (qsizetype i = 0, start = 0; i < rest->size(); ++i) {
                if (rest->at(i) != '\n' && rest->at(i) != '\r')
                    continue;
                const QString one = QString::fromUtf8(rest->sliced(start, i - start));
                if (line)
                    line(one);
                result->err = (result->err + one + u'\n').right(20000);
                start = i + 1;
                if (rest->indexOf('\n', start) < 0 && rest->indexOf('\r', start) < 0) {
                    rest->remove(0, start);
                    break;
                }
            }
            if (all) {
                if (line && !rest->isEmpty())
                    line(QString::fromUtf8(*rest));
                result->err += QString::fromUtf8(*rest);
                rest->clear();
            }
        };
        connect(p, &QProcess::readyReadStandardError, this, [take] { take(false); });
        connect(p, &QProcess::readyReadStandardOutput, this, [p, line, take] {
            if (line) // verifying reports on the other channel
                for (const QByteArray &l : p->peek(4096).split('\r'))
                    line(QString::fromUtf8(l));
            take(false);
        });
        connect(p, &QProcess::errorOccurred, this, [this, p, store, done](QProcess::ProcessError e) {
            if (e != QProcess::FailedToStart)
                return;
            p->deleteLater();
            emit failed(tr("%1 couldn't be started.").arg(QLatin1String(toolFor(store).name)));
            done({});
        });
        connect(p, &QProcess::finished, this, [p, take, result, done](int code, QProcess::ExitStatus status) {
            take(true);
            p->deleteLater();
            result->code = status == QProcess::NormalExit ? code : -1;
            done(*result);
        });
        p->start();
    });
}

// Both save where they were when asked nicely. Legendary's downloading helper has to hear it
// too, as it would from Ctrl+C in a terminal.
void Stores::interrupt(QProcess *process, const QString &store)
{
    const pid_t pid = pid_t(process->processId());
    if (pid > 0)
        store == "epic"_L1 ? ::kill(-pid, SIGINT) : ::kill(pid, SIGTERM);
}

// The program with its helpers. Without a number it isn't running, and 0 would mean ourselves.
void Stores::killAll(QProcess *process)
{
    if (const pid_t pid = process ? pid_t(process->processId()) : 0; pid > 0 && process->state() != QProcess::NotRunning)
        ::kill(-pid, SIGKILL);
}

QString Stores::lastError(const QString &output)
{
    static const QRegularExpression said(u"(?:ERROR|CRITICAL|FATAL):\\s*(.+)$|! Failure:\\s*(.+)$|^[\\w.]*(?:Error|Exception):\\s*(.+)$"_s);
    // Addresses can carry a sign-in code or token
    static const QRegularExpression addresses(u"https?://\\S+|url: \\S+|(?:token|code)=\\S+"_s);
    const QStringList lines = output.split(u'\n', Qt::SkipEmptyParts);
    for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
        const auto m = said.match(it->trimmed());
        if (m.hasMatch())
            return (m.captured(1) + m.captured(2) + m.captured(3)).remove(addresses).simplified().left(220);
    }
    return {};
}

// ---- Listing

void Stores::refresh(const QString &store, bool quiet)
{
    if (!signedIn(store)) {
        if (!quiet)
            emit failed(tr("Sign in to %1 first.").arg(nameOf(store)));
        return;
    }
    if (std::exchange(m_accounts[store].listing, true))
        return;
    emit accountsChanged();
    if (isDirect(store))
        listDirect(store, quiet);
    else
        store == "epic"_L1 ? listEpic(quiet) : listGog(quiet);
}

QList<Game> Stores::parseEpic(const QByteArray &json, bool *ok)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    *ok = doc.isArray();
    QList<Game> out;
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject(), m = o.value("metadata"_L1).toObject();
        const QString app = o.value("app_name"_L1).toString();
        // It's part of folder names and commands
        static const QRegularExpression plain(u"^[A-Za-z0-9][A-Za-z0-9._ -]*$"_s);
        if (!plain.match(app).hasMatch() || m.contains("mainGameItem"_L1))
            continue;
        const QJsonArray categories = m.value("categories"_L1).toArray(), releases = m.value("releaseInfo"_L1).toArray();
        if (std::any_of(categories.begin(), categories.end(), [](const QJsonValue &c) { return c.toObject().value("path"_L1).toString() == "mods"_L1; }))
            continue;
        // Phone games are in the list too
        const bool phone = !releases.isEmpty() && std::all_of(releases.begin(), releases.end(), [](const QJsonValue &r) {
            const QJsonArray p = r.toObject().value("platform"_L1).toArray();
            return !p.isEmpty() && std::all_of(p.begin(), p.end(), [](const QJsonValue &n) { return n.toString() == "Android"_L1 || n.toString() == "iOS"_L1; });
        });
        QString partner = attribute(m, "ThirdPartyManagedApp");
        if (partner.isEmpty())
            partner = attribute(m, "ThirdPartyManagedProvider");
        const QJsonObject asset = o.value("asset_infos"_L1).toObject().value("Windows"_L1).toObject();
        if (phone || (asset.isEmpty() && partner.isEmpty()))
            continue;

        Game g;
        g.id = "epic:"_L1 + app;
        g.source = u"epic"_s;
        g.sourceId = app;
        g.name = o.value("app_title"_L1).toString().trimmed();
        g.newest = asset.value("build_version"_L1).toString();
        auto picture = [&](std::initializer_list<const char *> types) {
            for (const char *t : types)
                for (const QJsonValue &i : m.value("keyImages"_L1).toArray())
                    if (i.toObject().value("type"_L1).toString() == QLatin1String(t))
                        return i.toObject().value("url"_L1).toString();
            return QString();
        };
        QJsonArray dlc;
        for (const QJsonValue &d : o.value("dlcs"_L1).toArray())
            dlc << d.toObject().value("app_title"_L1);
        const QString description = m.value("description"_L1).toString();
        QString folder = attribute(m, "FolderName");
        QJsonObject d{
            { u"cover"_s, picture({ "DieselGameBoxTall", "OfferImageTall", "DieselStoreFrontTall" }) },
            { u"hero"_s, picture({ "DieselGameBox", "OfferImageWide", "DieselStoreFrontWide" }) },
            { u"logo"_s, picture({ "DieselGameBoxLogo" }) },
            // Often it's only the name again
            { u"description"_s, description == g.name ? QString() : description },
            { u"developers"_s, m.value("developer"_L1) }, { u"platforms"_s, QJsonArray{ u"windows"_s } },
            { u"folder"_s, plainFolder(folder.isEmpty() ? app : folder) }, { u"dlcs"_s, dlc },
            { u"saves"_s, attribute(m, "CloudSaveFolder") },
        };
        if (!partner.isEmpty())
            d.insert(u"partner"_s, partner);
        g.details = compact(d);
        if (!g.name.isEmpty())
            out << g;
    }
    return out;
}

void Stores::applyEpicInstalled(QList<Game> &games, const QByteArray &installedJson)
{
    const QJsonObject all = QJsonDocument::fromJson(installedJson).object();
    for (Game &g : games) {
        const QJsonObject i = all.value(g.sourceId).toObject();
        if (i.isEmpty()) {
            if (!g.version.isEmpty()) // it was installed; an unfinished download keeps its folder
                g.path.clear();
            g.version.clear();
            g.installed = false;
            continue;
        }
        g.path = i.value("install_path"_L1).toString();
        g.version = i.value("version"_L1).toString();
        g.size = i.value("install_size"_L1).toInteger();
        g.platform = u"windows"_s;
        g.installed = QFileInfo(g.path).isDir(); // or on a drive that isn't there now
    }
}

void Stores::scan()
{
    const QByteArray epicInstalled = readAll(configFolder(u"epic"_s) + "/installed.json"_L1);
    const QList<Game> all = m_games->games();
    for (const Game &old : all) {
        if (!old.fromStore() || busy(old.id))
            continue;
        QList<Game> one{ old };
        if (old.source == "epic"_L1)
            applyEpicInstalled(one, epicInstalled);
        else
            one.first().installed = !old.version.isEmpty() && QFileInfo(old.path).isDir();
        if (!one.first().installed && one.first().path.isEmpty())
            one.first().size = 0;
        if (one.first() != old)
            emit edited(one.first());
    }
}

void Stores::listDirect(const QString &store, bool quiet)
{
    m_direct.list(store, !quiet, [this, store, quiet](const Direct::List &list) {
        m_accounts[store].listing = false;
        emit accountsChanged();
        if (!signedIn(store)) // signed out meanwhile
            return;
        if (!list.ok) {
            if (list.refused)
                emit failed(tr("%1 didn't accept the saved sign-in any more. Sign in again in Settings.").arg(nameOf(store)));
            else if (!quiet)
                emit failed(tr("%1 couldn't be reached. Try again later.").arg(nameOf(store)));
            return;
        }
        QSet<QString> ids = list.ids;
        if (list.missing || !list.problem.isEmpty()) { // what couldn't be read may well be something that's known
            for (const Game &g : m_games->games())
                if (g.source == store && !g.absent)
                    ids.insert(g.id);
        }
        emit listed(store, ids, list.games);
        scan();
        QStringList installed;
        for (const Game &g : m_games->games())
            if (g.source == store && g.installed && !g.absent)
                installed << g.id;
        for (const QString &id : std::as_const(installed))
            directUpdate(id, false);
        if (!quiet && !list.problem.isEmpty())
            emit failed(tr("Humble Bundle didn't give its list of single purchases (%1), so only what's in bundles is here. Try again later.").arg(list.problem));
        else if (!quiet && list.games.isEmpty() && !list.missing && !list.others.isEmpty())
            emit message(tr("Nothing for Linux or Windows to download at %1. It has: %2").arg(nameOf(store), list.others.size() > 3 ? list.others.first(3).join(u", "_s) + tr(" and %1 more").arg(list.others.size() - 3) : list.others.join(u", "_s)));
        else if (list.missing && !quiet)
            emit failed(tr("%1 of your purchases couldn't be read. Refresh later to add what's in them.").arg(list.missing));
        else if (!quiet)
            emit message(list.games.size() == 1 ? tr("1 game in your %1 library").arg(nameOf(store)) : tr("%1 games in your %2 library").arg(list.games.size()).arg(nameOf(store)));
    });
}

// Whether there's something newer. With `adopt`, what the store has is taken to be what's here.
void Stores::directUpdate(const QString &id, bool adopt)
{
    const Game *g = m_games->find(id);
    if (!g)
        return;
    m_direct.files(*g, g->platform, false, [this, id, adopt](const QList<Direct::File> &files, const QString &) {
        const Game *now = m_games->find(id);
        if (!now || files.isEmpty() || busy(id) || !now->installed)
            return;
        const Direct::File f = Direct::same(files, detailsOf(*now).value("language"_L1).toString());
        edit(id, [&](Game &game) {
            game.newest = f.version;
            if (adopt || game.version == nothingYet)
                game.version = f.version;
        });
    });
}

void Stores::listEpic(bool quiet)
{
    run(u"epic"_s, { u"list"_s, u"--json"_s, u"--third-party"_s }, [this, quiet](const Result &r) {
        m_accounts[u"epic"_s].listing = false;
        emit accountsChanged();
        bool ok = false;
        const QList<Game> games = parseEpic(r.out, &ok);
        if (r.code != 0 || !ok) {
            const bool refused = r.err.contains("Login failed"_L1) && !r.err.contains("onnection"_L1) && !r.err.contains("resolve"_L1);
            if (refused)
                emit failed(tr("Epic Games didn't accept the saved sign-in any more. Sign in again in Settings."));
            else if (!quiet && r.code != -1)
                emit failed(tr("Epic Games couldn't be reached. Try again later."));
            return;
        }
        QSet<QString> ids;
        for (const Game &g : games)
            ids.insert(g.id);
        emit listed(u"epic"_s, ids, games);
        scan();
        if (!quiet)
            emit message(games.size() == 1 ? tr("1 game in your Epic Games library") : tr("%1 games in your Epic Games library").arg(games.size()));
    });
}

// gogdl keeps the token fresh and shows it when asked. It's only held for the moment.
void Stores::gogToken(const std::function<void(const QByteArray &, const QString &)> &done)
{
    run(u"gog"_s, { u"auth"_s }, [done](const Result &r) {
        const QJsonObject o = QJsonDocument::fromJson(r.out).object();
        done(o.value("access_token"_L1).toString().toLatin1(), o.value("user_id"_L1).toString());
    });
}

void Stores::gogPage(const QString &user, const QByteArray &token, const QString &page, const std::shared_ptr<QStringList> &ids, const std::function<void(bool)> &done)
{
    QUrl url(address(u"library"_s, u"/users/%1/releases"_s.arg(user)));
    if (!page.isEmpty())
        url.setQuery("page_token="_L1 + QString::fromLatin1(QUrl::toPercentEncoding(page)));
    web(url, [this, user, token, page, ids, done](int status, const QByteArray &body) {
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        if (status != 200 || !o.value("items"_L1).isArray()) {
            done(false);
            return;
        }
        for (const QJsonValue &v : o.value("items"_L1).toArray()) {
            const QJsonObject e = v.toObject();
            const QString id = e.value("external_id"_L1).toString();
            // Galaxy lists games of other stores here too
            if (e.value("platform_id"_L1).toString() == "gog"_L1 && e.value("owned"_L1).toBool(true) && !ids->contains(id)
                && std::all_of(id.cbegin(), id.cend(), [](QChar c) { return c.isDigit(); }) && !id.isEmpty())
                *ids << id;
        }
        const QString next = o.value("next_page_token"_L1).toString();
        if (next.isEmpty() || next == page)
            done(true);
        else
            gogPage(user, token, next, ids, done);
    }, token);
}

Game Stores::parseGog(const QByteArray &json, const QString &id)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object(), game = o.value("game"_L1).toObject();
    Game g;
    g.source = u"gog"_s;
    g.sourceId = id;
    QJsonObject d;
    QJsonArray platforms;
    if (game.isEmpty()) { // the shop's own page, for games the big list doesn't have
        g.name = o.value("title"_L1).toString().trimmed();
        const QJsonObject on = o.value("content_system_compatibility"_L1).toObject();
        for (const QString &p : { u"windows"_s, u"linux"_s })
            if (on.value(p).toBool())
                platforms << p;
        const QString type = o.value("game_type"_L1).toString(u"game"_s);
        if (type != "game"_L1 && type != "pack"_L1)
            return {};
    } else {
        const QString type = o.value("type"_L1).toString(u"game"_s);
        if ((type != "game"_L1 && type != "mod"_L1) || !game.value("visible_in_library"_L1).toBool(true))
            return {};
        g.name = text(o.value("title"_L1)).trimmed();
        auto picture = [&](std::initializer_list<const char *> kinds) {
            for (const char *k : kinds) {
                QString url = game.value(QLatin1String(k)).toObject().value("url_format"_L1).toString();
                if (url.startsWith("http"_L1))
                    return url.replace("{formatter}"_L1, QString()).replace("{ext}"_L1, u"jpg"_s);
            }
            return QString();
        };
        for (const QJsonValue &v : o.value("supported_operating_systems"_L1).toArray())
            if (const QString s = v.toObject().value("slug"_L1).toString(); s == "windows"_L1 || s == "linux"_L1)
                platforms << s;
        const QDate released = QDateTime::fromString(o.value("first_release_date"_L1).toString(), Qt::ISODate).date();
        d = { { u"cover"_s, picture({ "vertical_cover" }) }, { u"hero"_s, picture({ "background", "horizontal_artwork" }) },
              { u"description"_s, text(o.value("summary"_L1)) }, { u"developers"_s, names(game.value("developers"_L1).toArray()) },
              { u"publishers"_s, names(game.value("publishers"_L1).toArray()) }, { u"genres"_s, names(game.value("genres"_L1).toArray()) },
              { u"released"_s, released.isValid() ? QLocale(QLocale::English).toString(released, u"d MMM, yyyy"_s) : QString() } };
    }
    if (g.name.isEmpty())
        return {};
    if (platforms.isEmpty())
        platforms << u"windows"_s;
    d.insert(u"platforms"_s, platforms);
    g.id = "gog:"_L1 + id;
    g.details = compact(d);
    return g;
}

void Stores::gogDetails(const std::shared_ptr<Lookup> &l)
{
    auto took = [this, l](const QString &id, int status, const Game &g) {
        if (!g.id.isEmpty())
            l->found << g;
        else if (status == 200 || status == 404)
            l->others << id;
        else
            ++l->missing;
        --l->open;
        gogDetails(l);
    };
    while (l->open < 6 && !l->left.isEmpty()) {
        const QString id = l->left.takeFirst();
        ++l->open;
        web(QUrl(address(u"gamesdb"_s, "/platforms/gog/external_releases/"_L1 + id)), [this, id, took](int status, const QByteArray &body) {
            if (status != 404) {
                took(id, status, status == 200 ? parseGog(body, id) : Game());
                return;
            }
            web(QUrl(address(u"api"_s, "/products/"_L1 + id)), [id, took](int code, const QByteArray &product) {
                took(id, code, code == 200 ? parseGog(product, id) : Game());
            });
        });
    }
    if (l->open > 0 || !l->left.isEmpty())
        return;
    if (!l->others.isEmpty()) { // extras and DLC; no need to ask about them every time
        QSettings settings;
        settings.setValue(u"gogExtras"_s, settings.value(u"gogExtras"_s).toStringList() + l->others);
    }
    l->done(l->found, l->missing);
}

void Stores::listGog(bool quiet)
{
    auto end = [this, quiet](const QString &error) {
        m_accounts[u"gog"_s].listing = false;
        emit accountsChanged();
        if (!error.isEmpty() && !quiet)
            emit failed(error);
    };
    gogToken([this, end, quiet](const QByteArray &token, const QString &user) {
        if (token.isEmpty()) {
            end(tr("GOG couldn't be reached, or it didn't accept the saved sign-in. Try again, or sign in again."));
            return;
        }
        auto ids = std::make_shared<QStringList>();
        gogPage(user, token, {}, ids, [this, end, quiet, ids, token](bool ok) {
            if (!ok) {
                end(tr("GOG didn't share the list of games. Try again later."));
                return;
            }
            const QStringList extras = QSettings().value(u"gogExtras"_s).toStringList();
            QSet<QString> all;
            QStringList unknown;
            for (const QString &id : std::as_const(*ids)) {
                all.insert("gog:"_L1 + id);
                const Game *g = m_games->find("gog:"_L1 + id);
                if ((!g || g->details.isEmpty()) && !extras.contains(id))
                    unknown << id;
            }
            auto lookup = std::make_shared<Lookup>();
            lookup->left = unknown;
            lookup->done = [this, end, quiet, all, token](const QList<Game> &found, int missing) {
                emit listed(u"gog"_s, all, found);
                end({});
                scan();
                gogUpdates(token);
                if (missing)
                    emit failed(tr("%1 of your GOG games couldn't be looked up. Refresh later to add them.").arg(missing));
                else if (!quiet) {
                    const auto count = std::count_if(m_games->games().cbegin(), m_games->games().cend(), [](const Game &g) { return g.source == "gog"_L1 && !g.absent; });
                    emit message(count == 1 ? tr("1 game in your GOG library") : tr("%1 games in your GOG library").arg(count));
                }
            };
            gogDetails(lookup);
        });
    });
}

void Stores::gogUpdates(const QByteArray &token)
{
    const QList<Game> all = m_games->games();
    for (const Game &g : all) {
        if (g.source != "gog"_L1 || !g.installed)
            continue;
        const bool native = g.platform == "linux"_L1;
        const QUrl url(native ? address(u"api"_s, u"/products/%1?expand=downloads"_s.arg(g.sourceId))
                             : address(u"content"_s, u"/products/%1/os/windows/builds?generation=2&_version=2"_s.arg(g.sourceId)));
        web(url, [this, id = g.id, native](int, const QByteArray &body) {
            const QJsonObject o = QJsonDocument::fromJson(body).object();
            QString newest;
            if (native) {
                for (const QJsonValue &v : o.value("downloads"_L1).toObject().value("installers"_L1).toArray())
                    if (newest.isEmpty() && v.toObject().value("os"_L1).toString() == "linux"_L1)
                        newest = v.toObject().value("version"_L1).toString();
            } else {
                for (const QJsonValue &v : o.value("items"_L1).toArray()) // newest first; branches are betas
                    if (newest.isEmpty() && v.toObject().value("branch"_L1).toString().isEmpty())
                        newest = v.toObject().value("build_id"_L1).toString();
            }
            if (!newest.isEmpty())
                edit(id, [&](Game &game) { game.newest = newest; });
        }, native ? QByteArray() : token);
    }
}

void Stores::edit(const QString &id, const std::function<void(Game &)> &change)
{
    if (const Game *g = m_games->find(id)) {
        Game next = *g;
        change(next);
        emit edited(next);
    }
}

// Which of umu's game fixes a game needs, from its public list
void Stores::umuId(const QString &id)
{
    const Game *g = m_games->find(id);
    if (!g || detailsOf(*g).contains("umu"_L1))
        return;
    QUrl url(address(u"umu"_s, u"/umu_api.php"_s));
    url.setQuery(QUrlQuery{ { u"codename"_s, g->sourceId.toLower() }, { u"store"_s, g->source == "epic"_L1 ? u"egs"_s : g->source == "itch"_L1 ? u"itchio"_s : g->source } });
    web(url, [this, id](int status, const QByteArray &body) {
        if (status != 200)
            return;
        const QString found = QJsonDocument::fromJson(body).array().at(0).toObject().value("umu_id"_L1).toString();
        edit(id, [&](Game &game) {
            QJsonObject d = detailsOf(game);
            d.insert(u"umu"_s, found.startsWith("umu-"_L1) ? found : QString());
            game.details = compact(d);
        });
    });
}

// ---- Installing

void Stores::ask(const QString &id, const QString &platform, const QString &language)
{
    const Game *g = m_games->find(id);
    if (!g || !g->fromStore())
        return;
    const int asked = ++m_asked;
    // Choosing another language keeps the list of them on screen
    const QVariant languages = m_offer.value(u"id"_s) == id && m_offer.value(u"platform"_s) == platform ? m_offer.value(u"languages"_s) : QVariantList();
    m_offer = { { u"id"_s, id }, { u"platform"_s, platform }, { u"state"_s, u"loading"_s }, { u"languages"_s, languages }, { u"language"_s, language } };
    emit offerChanged();
    auto answer = [this, asked](const QVariantMap &more) {
        if (asked != m_asked)
            return;
        m_offer.insert(more);
        emit offerChanged();
    };
    const QJsonObject details = detailsOf(*g);
    if (const QString partner = details.value("partner"_L1).toString(); !partner.isEmpty()) {
        answer({ { u"state"_s, u"failed"_s }, { u"error"_s, tr("This game is installed through %1's own app, which Pelihalli doesn't support yet.").arg(partner) } });
        return;
    }
    if (g->direct()) {
        askDirect(*g, platform, language, answer);
        return;
    }
    const auto wrong = [answer, store = g->source](const Result &r) {
        const QString why = lastError(r.err);
        answer({ { u"state"_s, u"failed"_s }, { u"error"_s, why.isEmpty() ? tr("%1 didn't say how big it is. Try again later.").arg(nameOf(store)) : why } });
    };
    if (g->source == "epic"_L1) {
        const QVariantList dlc = details.value("dlcs"_L1).toArray().toVariantList();
        run(u"epic"_s, { u"info"_s, g->sourceId, u"--json"_s, u"--platform"_s, u"Windows"_s }, [answer, wrong, dlc](const Result &r) {
            const QJsonObject m = QJsonDocument::fromJson(r.out).object().value("manifest"_L1).toObject();
            if (r.code != 0 || !m.contains("disk_size"_L1)) {
                wrong(r);
                return;
            }
            answer({ { u"state"_s, u"ready"_s }, { u"download"_s, m.value("download_size"_L1).toDouble() }, { u"disk"_s, m.value("disk_size"_L1).toDouble() }, { u"dlc"_s, dlc } });
        });
        return;
    }
    QStringList arguments{ u"info"_s, g->sourceId, u"--platform"_s, platform };
    if (!language.isEmpty())
        arguments << u"--lang"_s << language;
    run(u"gog"_s, arguments, [answer, wrong, language](const Result &r) {
        const QJsonObject o = QJsonDocument::fromJson(r.out).object();
        const QString folder = plainFolder(o.value("folder_name"_L1).toString());
        if (r.code != 0 || folder.isEmpty()) {
            wrong(r);
            return;
        }
        QVariantList languages;
        QStringList codes;
        for (const QJsonValue &v : o.value("languages"_L1).toArray()) {
            const QString code = v.toString();
            if (code.isEmpty() || code == "*"_L1 || codes.contains(code))
                continue;
            codes << code;
            const QLocale locale(QString(code).replace(u'-', u'_'));
            const QString own = locale.language() == QLocale::C ? code : locale.nativeLanguageName();
            languages << QVariantMap{ { u"label"_s, own.isEmpty() ? code : own.left(1).toUpper() + own.mid(1) }, { u"value"_s, code } };
        }
        const QString chosen = codes.contains(language) || codes.isEmpty() ? language : codes.contains(u"en-US"_s) ? u"en-US"_s : codes.first();
        // Shared files, and the ones for the language
        const QJsonObject size = o.value("size"_L1).toObject();
        double download = o.value("download_size"_L1).toDouble(), disk = o.value("disk_size"_L1).toDouble();
        for (const QString &part : { u"*"_s, chosen }) {
            download += size.value(part).toObject().value("download_size"_L1).toDouble();
            disk += size.value(part).toObject().value("disk_size"_L1).toDouble();
        }
        QVariantList dlc;
        for (const QJsonValue &v : o.value("dlcs"_L1).toArray())
            dlc << v.toObject().value("title"_L1).toString();
        double dlcDownload = 0, dlcDisk = 0;
        for (const QJsonValue &v : o.value("dlcs"_L1).toArray()) {
            for (const QString &part : { u"*"_s, chosen }) {
                const QJsonObject of = v.toObject().value("size"_L1).toObject().value(part).toObject();
                dlcDownload += of.value("download_size"_L1).toDouble();
                dlcDisk += of.value("disk_size"_L1).toDouble();
            }
        }
        const QString version = o.value("buildId"_L1).toVariant().toString();
        answer({ { u"state"_s, u"ready"_s }, { u"download"_s, download }, { u"disk"_s, disk }, { u"dlc"_s, dlc }, { u"languages"_s, languages },
                 { u"dlcDownload"_s, dlcDownload }, { u"dlcDisk"_s, dlcDisk },
                 { u"language"_s, chosen }, { u"folder"_s, folder }, { u"version"_s, version.isEmpty() ? o.value("versionName"_L1).toString() : version } });
    });
}

// Which file, and how big it is. How much it takes unpacked isn't known before.
void Stores::askDirect(const Game &g, const QString &platform, const QString &file, const std::function<void(const QVariantMap &)> &answer)
{
    m_direct.files(g, platform, false, [answer, file, folder = detailsOf(g).value("folder"_L1).toString()](const QList<Direct::File> &files, const QString &error) {
        if (!error.isEmpty()) {
            answer({ { u"state"_s, u"failed"_s }, { u"error"_s, error } });
            return;
        }
        QVariantList choices;
        for (const Direct::File &f : files)
            choices << QVariantMap{ { u"label"_s, f.size > 0 ? shortened(f.label, 46) + u", "_s + QLocale().formattedDataSize(f.size, 1) : shortened(f.label, 56) }, { u"value"_s, f.id } };
        const Direct::File chosen = Direct::same(files, file);
        answer({ { u"state"_s, u"ready"_s }, { u"download"_s, double(chosen.size) }, { u"disk"_s, double(chosen.size) * 2.5 }, { u"languages"_s, choices },
                 { u"language"_s, chosen.id }, { u"folder"_s, plainFolder(folder) }, { u"version"_s, chosen.version } });
    });
}

bool Stores::busy(const QString &id) const
{
    return std::any_of(m_jobs.cbegin(), m_jobs.cend(), [&](const auto &j) { return j->id == id; });
}

static QStringList gogOptions(const Game &g, const QString &support)
{
    const QJsonObject d = detailsOf(g);
    QStringList out{ u"--platform"_s, g.platform, u"--support"_s, support, d.value("dlc"_L1).toBool() ? u"--with-dlcs"_s : u"--skip-dlcs"_s };
    if (const QString lang = d.value("language"_L1).toString(); !lang.isEmpty())
        out << u"--lang"_s << lang;
    return out;
}

void Stores::install(const QString &id, const QString &folder, const QString &platform, const QString &language, bool dlc)
{
    const Game *g = m_games->find(id);
    if (!g || !g->fromStore() || g->installed || busy(id))
        return;
    const QString base = QDir::cleanPath(folder.startsWith("~/"_L1) ? QDir::homePath() + folder.mid(1) : folder.trimmed());
    if (!base.startsWith(u'/') || !QDir().mkpath(base) || !QFileInfo(base).isWritable()) {
        emit failed(tr("%1 can't be written to. Choose another folder.").arg(folder));
        return;
    }
    const bool epic = g->source == "epic"_L1;
    const QString name = epic ? detailsOf(*g).value("folder"_L1).toString() : m_offer.value(u"id"_s) == id ? m_offer.value(u"folder"_s).toString() : QString();
    if (name.isEmpty()) {
        emit failed(tr("%1 can't be installed: the store didn't say where it belongs.").arg(g->name));
        return;
    }
    const QString target = base + u'/' + name;
    // Uninstalling removes this folder, so nothing of yours may be in it
    const bool taken = std::any_of(m_games->games().cbegin(), m_games->games().cend(), [&](const Game &o) { return o.id != id && o.path == target; });
    if (taken || (hasFiles(target) && target != g->path)) {
        emit failed(tr("%1 already has files in it. Choose another folder, or move them away.").arg(target));
        return;
    }
    if (g->path != target && !g->path.isEmpty() && hasFiles(g->path)) {
        emit failed(tr("There's an unfinished download in %1. Continue it, or remove it first.").arg(g->path));
        return;
    }
    QSettings().setValue(u"gamesFolder"_s, base);
    const double size = m_offer.value(u"id"_s) == id ? m_offer.value(u"disk"_s).toDouble() : 0;
    const QString version = epic ? QString() : m_offer.value(u"version"_s).toString();
    edit(id, [&](Game &game) {
        game.path = target;
        game.platform = platform;
        game.size = qint64(size);
        if (!version.isEmpty())
            game.newest = version;
        QJsonObject d = detailsOf(game);
        d.insert(u"language"_s, language);
        d.insert(u"dlc"_s, dlc);
        game.details = compact(d);
    });
    resume(id);
}

void Stores::resume(const QString &id)
{
    const Game *g = m_games->find(id);
    if (!g || g->path.isEmpty() || g->installed || busy(id))
        return;
    const QString base = QFileInfo(g->path).path();
    if (g->direct())
        add(id, u"install"_s, {});
    else if (g->source == "epic"_L1)
        add(id, u"install"_s, { u"-y"_s, u"install"_s, g->sourceId, u"--platform"_s, u"Windows"_s, u"--base-path"_s, base, u"--skip-sdl"_s,
                                detailsOf(*g).value("dlc"_L1).toBool() ? u"--with-dlcs"_s : u"--skip-dlcs"_s });
    else // adds the game's folder to the path by itself
        add(id, u"install"_s, QStringList{ u"download"_s, g->sourceId, u"--path"_s, base } + gogOptions(*g, dataFolder("gog/support/"_L1 + g->sourceId)));
}

void Stores::update(const QString &id)
{
    const Game *g = m_games->find(id);
    if (!g || !g->installed)
        return;
    if (g->direct())
        add(id, u"update"_s, {});
    else if (g->source == "epic"_L1)
        add(id, u"update"_s, { u"-y"_s, u"install"_s, g->sourceId, u"--update-only"_s, u"--skip-sdl"_s,
                               detailsOf(*g).value("dlc"_L1).toBool() ? u"--with-dlcs"_s : u"--skip-dlcs"_s });
    else
        add(id, u"update"_s, QStringList{ u"update"_s, g->sourceId, u"--path"_s, g->path } + gogOptions(*g, dataFolder("gog/support/"_L1 + g->sourceId)));
}

void Stores::repair(const QString &id)
{
    const Game *g = m_games->find(id);
    if (!g || !g->installed)
        return;
    if (g->source == "gog"_L1 && g->platform != "linux"_L1 && !QFile::exists(configFolder(u"gog"_s) + "/heroic_gogdl/manifests/"_L1 + g->sourceId)) {
        emit failed(tr("%1 was installed with another program, which left no list of its files to check them against. An update brings one.").arg(g->name));
        return;
    }
    if (g->direct())
        add(id, u"repair"_s, {});
    else if (g->source == "epic"_L1)
        add(id, u"repair"_s, { u"-y"_s, u"repair"_s, g->sourceId, u"--skip-sdl"_s, u"--skip-dlcs"_s });
    else
        add(id, u"repair"_s, QStringList{ u"repair"_s, g->sourceId, u"--path"_s, g->path } + gogOptions(*g, dataFolder("gog/support/"_L1 + g->sourceId)));
}

void Stores::uninstall(const QString &id)
{
    const Game *g = m_games->find(id);
    if (g && !g->prefix.isEmpty() && (g->prefix + u'/').startsWith(g->path + u'/')) {
        emit failed(tr("The Windows folder with the saves of %1 is inside the game's own folder, so it isn't deleted. Uninstall it from where it was installed.").arg(g->name));
        return;
    }
    if (g && g->fromStore() && !g->path.isEmpty())
        add(id, u"uninstall"_s, g->source == "epic"_L1 && g->installed ? QStringList{ u"-y"_s, u"uninstall"_s, g->sourceId } : QStringList());
}

void Stores::add(const QString &id, const QString &action, const QStringList &arguments)
{
    if (busy(id))
        return;
    if (held && held(id)) {
        emit failed(tr("%1 is being moved. Try again after that.").arg(m_games->find(id)->name));
        return;
    }
    if (!m_games->state(id).isEmpty()) {
        emit failed(tr("%1 is running. Close it first.").arg(m_games->find(id)->name));
        return;
    }
    auto job = std::make_shared<Job>();
    job->id = id;
    job->action = action;
    job->arguments = arguments;
    // Legendary says how much it is; for GOG it's what the install window showed
    if (action == "install"_L1 && id.startsWith("gog:"_L1) && m_offer.value(u"id"_s) == id && !QFile::exists(m_games->find(id)->path + "/.gogdl-resume"_L1))
        job->total = (m_offer.value(u"download"_s).toDouble()
            + (detailsOf(*m_games->find(id)).value("dlc"_L1).toBool() ? m_offer.value(u"dlcDownload"_s).toDouble() : 0)) / 1048576;
    m_jobs << job;
    emit jobsChanged();
    if (m_jobs.first()->resting())
        next();
}

QVariantMap Stores::jobs() const
{
    QVariantMap out;
    for (const auto &j : m_jobs)
        out.insert(j->id, QVariantMap{ { u"action"_s, j->action }, { u"step"_s, j->step }, { u"progress"_s, j->progress },
                                       { u"speed"_s, j->speed * 1048576 }, { u"peak"_s, j->peak * 1048576 }, { u"disk"_s, j->disk * 1048576 },
                                       { u"done"_s, (j->before + j->done) * 1048576 }, { u"total"_s, j->total > 0 ? (j->before + j->total) * 1048576 : 0.0 },
                                       { u"left"_s, j->left } });
    return out;
}

QStringList Stores::queue() const
{
    QStringList out;
    for (const auto &j : m_jobs)
        out << j->id;
    return out;
}

void Stores::next(const QString &id)
{
    for (qsizetype i = 2; i < m_jobs.size(); ++i) {
        if (m_jobs[i]->id == id) {
            m_jobs.move(i, 1);
            emit jobsChanged();
            return;
        }
    }
}

void Stores::updateAll()
{
    const QList<Game> all = m_games->games();
    for (const Game &g : all)
        if (g.fromStore() && g.hasUpdate() && m_games->state(g.id).isEmpty())
            update(g.id);
}

void Stores::remember(const Job &job, const QString &name, const QString &error)
{
    m_history.removeIf([&](const QVariant &v) { return v.toMap()[u"id"_s] == job.id; });
    m_history.prepend(QVariantMap{ { u"id"_s, job.id }, { u"name"_s, name }, { u"action"_s, job.action },
                                   { u"when"_s, double(QDateTime::currentSecsSinceEpoch()) }, { u"error"_s, error },
                                   { u"size"_s, (job.before + job.done) * 1048576 } });
    while (m_history.size() > 20)
        m_history.removeLast();
    saveHistory();
}

void Stores::saveHistory()
{
    QSaveFile f(dataFolder(u"downloads.json"_s));
    if (f.open(QIODevice::WriteOnly) && f.write(compact({ { u"list"_s, QJsonArray::fromVariantList(m_history) } })) > 0)
        f.commit();
    emit historyChanged();
}

void Stores::forget(const QString &id)
{
    m_history.removeIf([&](const QVariant &v) { return v.toMap()[u"id"_s] == id; });
    saveHistory();
}

void Stores::clearHistory()
{
    m_history.clear();
    QFile::remove(dataFolder(u"downloads.json"_s));
    emit historyChanged();
}

Stores::Progress Stores::parseProgress(const QString &line)
{
    // Legendary: "= Progress: 12.34% (12/99), Running for 00:00:10, ETA: 00:01:20"
    // gogdl:     "= Progress: 12.34 123456/999999, Running for: 00:00:10, ETA: 00:01:20"
    static const QRegularExpression progress(u"= Progress: ([\\d.]+)"_s), verify(u"Verification progress: .*\\(([\\d.]+)%\\)"_s),
        speed(u"\\+ Download\\s*- ([\\d.]+) MiB/s"_s), left(u"ETA: (\\d+):(\\d\\d):(\\d\\d)"_s);
    static const QRegularExpression disk(u"\\+ Disk\\s*- ([\\d.]+) MiB/s"_s), done(u"Downloaded: ([\\d.]+) MiB"_s), total(u"Download size: ([\\d.]+) MiB"_s);
    Progress p;
    if (const auto m = disk.match(line); m.hasMatch())
        p.disk = m.captured(1).toDouble();
    if (const auto m = done.match(line); m.hasMatch())
        p.done = m.captured(1).toDouble();
    if (const auto m = total.match(line); m.hasMatch())
        p.total = m.captured(1).toDouble();
    if (const auto m = progress.match(line); m.hasMatch())
        p.part = std::clamp(m.captured(1).toDouble() / 100, 0.0, 1.0);
    else if (const auto v = verify.match(line); v.hasMatch())
        p.part = std::clamp(v.captured(1).toDouble() / 100, 0.0, 1.0);
    if (const auto m = speed.match(line); m.hasMatch())
        p.speed = m.captured(1).toDouble();
    if (const auto m = left.match(line); m.hasMatch())
        p.left = m.captured(1).toInt() * 3600 + m.captured(2).toInt() * 60 + m.captured(3).toInt();
    return p;
}

void Stores::next()
{
    if (m_jobs.isEmpty())
        return;
    if (waits && waits() && m_jobs.first()->downloads()) {
        const auto other = std::find_if(m_jobs.cbegin(), m_jobs.cend(), [](const auto &j) { return !j->downloads(); });
        if (other == m_jobs.cend()) {
            if (m_jobs.first()->step != "paused"_L1) {
                m_jobs.first()->step = u"paused"_s;
                emit jobsChanged();
            }
            return;
        }
        m_jobs.first()->step = m_jobs.first()->progress > 0 ? u"paused"_s : u"waiting"_s;
        m_jobs.move(other - m_jobs.cbegin(), 0);
    }
    const auto job = m_jobs.first();
    const Game *g = m_games->find(job->id);
    if (!g) {
        finish(job, {});
        return;
    }
    job->step = u"preparing"_s;
    emit jobsChanged();
    if (job->action == "uninstall"_L1 && beforeRemoving)
        beforeRemoving(job->id);
    if (g->direct() && job->action != "uninstall"_L1) {
        installDirect(job, *g);
        return;
    }
    if (job->arguments.isEmpty()) { // deleting it is all there is to do
        removeFolder(g->path);
        finish(job, {});
        return;
    }
    const QString store = g->source;
    tool(store, [this, job, store](const QString &path) {
    if (job->cancelled || path.isEmpty()) { // fetching it said what went wrong
        job->cancelled = true;
        finish(job, {});
        return;
    }
    if (job->downloads() && waits && waits()) {
        next();
        return;
    }
    job->relayed = Relay::self().used();
    run(store, job->arguments, [this, job](const Result &r) {
        const Game *game = m_games->find(job->id);
        if (job->cancelled || !game) {
            finish(job, {});
            return;
        }
        if (job->pausing) {
            suspended(job);
            return;
        }
        // Problems don't always show in the exit code, so finish() looks at the result as well
        if (r.code != 0) {
            const QString why = lastError(r.err + u'\n' + QString::fromUtf8(r.out.right(4000))); // Legendary gives reasons there
            finish(job, why.isEmpty() ? tr("It stopped with an error. Try again.") : why);
            return;
        }
        if (job->action == "import"_L1 && !readJson(configFolder(u"epic"_s) + "/installed.json"_L1).contains(game->sourceId)) {
            const QString why = lastError(r.err);
            finish(job, why.isEmpty() ? tr("The game wasn't found in that folder.") : why);
            return;
        }
        if (game->source == "gog"_L1 && game->platform == "windows"_L1 && (job->action == "install"_L1 || job->action == "update"_L1))
            gogExtras(job);
        else
            finish(job, {});
    }, [this, job](const QString &line) {
        const Progress p = parseProgress(line);
        if (job->cancelled || job->pausing)
            return;
        if (p.disk >= 0)
            job->disk = p.disk;
        const bool game = job->step != "finishing"_L1; // what's fetched after it has numbers of its own
        if (game && p.done >= 0) {
            job->done = p.done;
            if (const double had = std::exchange(job->carried, 0); had > 0 && p.done >= had) { // it goes on counting
                job->before -= had;
                if (!job->told)
                    job->total += had;
            }
        }
        if (game && p.total >= 0) { // DLC comes as a download of its own
            job->before += job->done;
            job->done = 0;
            job->total = p.total;
            job->told = true;
        }
        if (p.part < 0 && p.speed < 0)
            return;
        const double before = job->progress;
        const QString step = line.contains("Verification"_L1) ? u"checking"_s : u"downloading"_s;
        if (p.part >= 0)
            job->progress = p.part;
        if (p.speed >= 0)
        {
            job->speed = p.speed;
            job->peak = std::max(job->peak, p.speed);
        }
        if (p.left >= 0)
            job->left = p.left;
        if (step != job->step || p.speed >= 0 || int(before * 200) != int(job->progress * 200)) {
            job->step = step;
            emit jobsChanged();
        }
    }, &job->process);
    });
}

void Stores::installDirect(const std::shared_ptr<Job> &job, const Game &game)
{
    QDir().mkpath(game.path);
    job->relayed = Relay::self().used();
    m_direct.install(game, [this, job](const Direct::Progress &p) {
        constexpr double unit = 1048576;
        job->step = p.step;
        job->done = double(p.done) / unit;
        job->total = double(p.total) / unit;
        job->speed = p.speed / unit;
        job->peak = std::max(job->peak, job->speed);
        job->progress = p.total > 0 ? std::clamp(double(p.done) / double(p.total), 0.0, 1.0) : 0;
        job->left = p.speed > 0 && p.total > p.done ? int(double(p.total - p.done) / p.speed) : -1;
        emit jobsChanged();
    }, [this, job](const Direct::File &file, const QString &error) {
        job->file = file;
        finish(job, error);
    });
}

// What GOG's own launcher also fetches: its set-up program, and things like Visual C++
void Stores::gogExtras(const std::shared_ptr<Job> &job)
{
    const QString app = job->id.mid(4);
    const QJsonObject manifest = readJson(configFolder(u"gog"_s) + "/heroic_gogdl/manifests/"_L1 + app);
    QStringList ids;
    for (const QJsonValue &v : manifest.value("dependencies"_L1).toArray())
        ids << v.toString();
    for (const QJsonValue &v : manifest.value("product"_L1).toObject().value("depots"_L1).toArray())
        ids << v.toObject().value("redist"_L1).toString();
    if (manifest.value("scriptInterpreter"_L1).toBool())
        ids << u"ISI"_s;
    ids.removeAll(QString());
    ids.removeDuplicates();
    if (ids.isEmpty()) {
        finish(job, {});
        return;
    }
    // It removes what isn't asked for, so what other games needed is asked for again
    const QString folder = dataFolder(u"gog/redist"_s);
    for (const QJsonValue &v : readJson(folder + "/.gogdl-redist-manifest"_L1).value("HGLInstalled"_L1).toArray())
        if (!ids.contains(v.toString()))
            ids << v.toString();
    QDir().mkpath(folder);
    job->step = u"finishing"_s;
    emit jobsChanged();
    run(u"gog"_s, { u"redist"_s, u"--ids"_s, ids.join(u','), u"--path"_s, folder }, [this, job](const Result &r) {
        if (r.code != 0 && !job->cancelled)
            emit failed(tr("The game is installed, but some Windows components it may need couldn't be fetched. If it doesn't start, check its files from its menu."));
        job->cancelled = false; // the game itself is complete
        finish(job, {});
    }, {}, &job->process);
}

void Stores::finish(const std::shared_ptr<Job> &job, const QString &error)
{
    if (!m_jobs.removeOne(job))
        return;
    const QString id = job->id;
    QString why = error;
    if (const Game *g = m_games->find(id); g && !job->cancelled && why.isEmpty()) {
        const QString name = g->name, app = g->sourceId, path = g->path;
        const bool gog = g->source == "gog"_L1, direct = g->direct();
        if (job->action == "uninstall"_L1) {
            const bool whole = g->installed; // or only a download that was never finished
            edit(id, [&](Game &game) {
                game.path.clear();
                game.version.clear();
                game.installed = false;
                game.size = 0;
            });
            if (gog) {
                QFile::remove(configFolder(u"gog"_s) + "/heroic_gogdl/manifests/"_L1 + app);
                QDir(dataFolder("gog/support/"_L1 + app)).removeRecursively();
            } else if (!direct) {
                QFile::remove(configFolder(u"epic"_s) + "/tmp/"_L1 + app + ".resume"_L1);
            }
            scan();
            // Legendary only deletes what it put there, and can fail without saying so
            if (m_games->find(id)->installed)
                why = tr("%1 couldn't be uninstalled completely. Look in %2.").arg(name, path);
            else
                emit message((whole ? tr("%1 is uninstalled") : tr("The download of %1 is deleted")).arg(name));
        } else {
            if (gog) {
                const QString version = gogBuild(path, app);
                edit(id, [&](Game &game) {
                    if (job->action != "repair"_L1 && QFileInfo(path).isDir() && hasFiles(path)) {
                        game.version = version.isEmpty() ? game.newest.isEmpty() ? u"1"_s : game.newest : version;
                        game.newest = game.version;
                    }
                });
            }
            if (direct) {
                qint64 size = 0;
                QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
                while (it.hasNext())
                    size += it.nextFileInfo().size();
                edit(id, [&](Game &game) {
                    game.version = game.newest = job->file.version.isEmpty() ? u"1"_s : job->file.version;
                    game.size = size;
                    QJsonObject d = detailsOf(game);
                    d.insert(u"language"_s, job->file.id);
                    game.details = compact(d);
                });
            }
            scan();
            const Game *now = m_games->find(id);
            if (!now->installed)
                why = tr("The files didn't arrive. Try again.");
            else if (job->action == "update"_L1 && now->hasUpdate())
                why = tr("The newest version didn't arrive. Try again later.");
            else
                emit message(job->action == "import"_L1 ? tr("%1 is in your library").arg(name)
                             : job->action == "update"_L1 ? tr("%1 is up to date").arg(name)
                             : job->action == "repair"_L1 ? tr("The files of %1 are fine now").arg(name) : tr("%1 is ready to play").arg(name));
            if ((job->action == "install"_L1 || job->action == "import"_L1) && now->installed) {
                umuId(id);
                // Saves are compared from scratch: what's here now isn't what was last synced
                QFile::remove(Library::markerOf(*now, u"saves"_s));
            }
        }
        if (!why.isEmpty())
            why = name + ": "_L1 + why;
    } else if (g && !why.isEmpty()) {
        why = g->name + ": "_L1 + why;
        scan();
    } else if (g && job->cancelled) {
        scan();
        // Stopped before anything arrived: nothing to continue
        if (const Game *now = m_games->find(id); now && !now->installed && !hasFiles(now->path)) {
            QDir().rmdir(now->path);
            edit(id, [](Game &game) { game.path.clear(); game.size = 0; });
        } else if (job->action == "install"_L1)
            emit message(tr("Stopped. What was downloaded stays, so it goes on from there next time."));
    }
    if (const Game *g = m_games->find(id); g && !job->cancelled && job->action != "uninstall"_L1)
        remember(*job, g->name, why.startsWith(g->name + ": "_L1) ? why.mid(g->name.size() + 2) : why);
    emit jobsChanged();
    if (!why.isEmpty())
        emit failed(why);
    next();
    // Without Epic's own notes in the folder, what's there may be another version or incomplete
    if (job->action == "import"_L1 && why.isEmpty() && !job->cancelled
        && readJson(configFolder(u"epic"_s) + "/installed.json"_L1).value(id.mid(5)).toObject().value("needs_verification"_L1).toBool())
        repair(id);
}

void Stores::look()
{
    if (m_jobs.isEmpty())
        return;
    const auto job = m_jobs.first();
    if (job->resting()) {
        next();
        return;
    }
    if (!job->downloads() || job->cancelled || job->pausing)
        return;
    // A connection that's open already can't be led somewhere else, so for a new limit it begins again
    if ((waits && waits()) || (Relay::self().used() && !job->relayed))
        suspend(job);
}

// Stops it the way it can go on from. What's nearly done, or only a moment, isn't stopped.
void Stores::suspend(const std::shared_ptr<Job> &job)
{
    if (isDirect(job->id.section(u':', 0, 0))) {
        if (job->step != "downloading"_L1 && job->step != "preparing"_L1)
            return;
        m_direct.stop();
        suspended(job);
        return;
    }
    if (job->step == "finishing"_L1 || !job->process || job->process->state() == QProcess::NotRunning)
        return; // while its program is being fetched, next() looks again after it
    job->pausing = true;
    job->step = u"pausing"_s;
    emit jobsChanged();
    QPointer<QProcess> p = job->process;
    interrupt(p, job->id.section(u':', 0, 0));
    QTimer::singleShot(25000, this, [p] { killAll(p); });
}

void Stores::suspended(const std::shared_ptr<Job> &job)
{
    if (!isDirect(job->id.section(u':', 0, 0))) { // the next run counts from nothing
        job->before += job->done;
        job->total = std::max(0.0, job->total - job->done);
        job->carried = job->done;
        job->told = false;
        job->done = 0;
    }
    job->pausing = false;
    job->speed = job->disk = 0;
    job->left = -1;
    job->step = u"paused"_s;
    emit jobsChanged();
    next();
}

void Stores::cancel(const QString &id)
{
    for (const auto &j : std::as_const(m_jobs)) {
        if (j->id != id || j->cancelled || (j->action == "uninstall"_L1 && j->step != "waiting"_L1))
            continue;
        const auto job = j;
        if (isDirect(id.section(u':', 0, 0)) && !job->resting()) {
            if (m_direct.placing()) // only a moment, and half a game is worse
                return;
            job->cancelled = true;
            m_direct.stop();
            finish(job, {});
            return;
        }
        job->cancelled = true;
        if (!job->process || job->process->state() == QProcess::NotRunning) {
            const bool first = m_jobs.first() == job;
            if (first && !job->resting()) // its program is still being fetched
                return;
            finish(job, {});
            return;
        }
        job->step = u"stopping"_s;
        emit jobsChanged();
        QPointer<QProcess> p = job->process;
        interrupt(p, id.section(u':', 0, 0));
        QTimer::singleShot(25000, this, [p] {
            killAll(p);
        });
        return;
    }
}

// ---- Taking over what's already installed

QString Stores::gogBuild(const QString &folder, const QString &app)
{
    for (const char *file : { "goggame-%1.info", "goggame-%1.id" })
        if (const QString build = readJson(findPath(folder, QString::fromLatin1(file).arg(app))).value("buildId"_L1).toString(); !build.isEmpty())
            return build;
    return {};
}

bool Stores::adoptEpic(const QString &id, const QString &config, QString *error)
{
    const Game *g = m_games->find(id);
    if (!g || g->installed)
        return false;
    // Legendary holds on to the file while it installs something
    if (std::any_of(m_jobs.cbegin(), m_jobs.cend(), [](const auto &j) { return j->id.startsWith("epic:"_L1); })) {
        *error = tr("Something from Epic Games is being installed. Try again after that.");
        return false;
    }
    const QString app = g->sourceId, mine = configFolder(u"epic"_s);
    const QJsonObject theirs = readJson(config + "/installed.json"_L1), entry = theirs.value(app).toObject();
    const QString folder = entry.value("install_path"_L1).toString();
    if (!QFileInfo(folder).isDir()) {
        *error = tr("Its folder isn't there: %1").arg(folder);
        return false;
    }
    QJsonObject all = readJson(mine + "/installed.json"_L1);
    if (all.isEmpty() && QFileInfo(mine + "/installed.json"_L1).size() > 4) {
        *error = tr("The list of installed games couldn't be read.");
        return false;
    }
    QStringList apps{ app };
    for (auto it = theirs.begin(); it != theirs.end(); ++it) // its DLC
        if (it.value().toObject().value("is_dlc"_L1).toBool() && it.value().toObject().value("install_path"_L1).toString() == folder)
            apps << it.key();
    QDir().mkpath(mine + "/manifests"_L1);
    for (const QString &a : std::as_const(apps)) {
        QJsonObject e = theirs.value(a).toObject();
        e.remove("save_path"_L1); // worked out again for the Windows folder it gets here
        all.insert(a, e);
        const QDir manifests(config + "/manifests"_L1);
        for (const QString &m : manifests.entryList(QDir::Files))
            if (m.startsWith(a + u'_') && m.endsWith(".manifest"_L1) && !QFile::exists(mine + "/manifests/"_L1 + m))
                QFile::copy(manifests.filePath(m), mine + "/manifests/"_L1 + m);
    }
    QSaveFile f(mine + "/installed.json"_L1);
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(all).toJson()) <= 0 || !f.commit()) {
        *error = tr("%1 can't be written to.").arg(mine);
        return false;
    }
    edit(id, [&](Game &game) {
        QJsonObject d = detailsOf(game);
        d.insert(u"dlc"_s, apps.size() > 1);
        game.details = compact(d);
    });
    scan();
    umuId(id);
    return true;
}

bool Stores::adoptGog(const QString &id, const QString &folder, const QString &config, const QString &language, bool dlc, QString *error)
{
    const Game *g = m_games->find(id);
    if (!g || g->installed || busy(id))
        return false;
    const QString app = g->sourceId;
    const bool windows = QFileInfo(findPath(folder, u"goggame-%1.info"_s.arg(app))).isFile();
    // Linux versions don't say which game they are by number everywhere, but they're all built alike
    if (!windows && !(QFileInfo(folder + "/gameinfo"_L1).isFile() && QFileInfo(folder + "/start.sh"_L1).isFile())) {
        *error = tr("%1 isn't in %2.").arg(g->name, folder);
        return false;
    }
    if (std::any_of(m_games->games().cbegin(), m_games->games().cend(), [&](const Game &o) { return o.id != id && o.path == folder; })) {
        *error = tr("That folder belongs to another game in your library.");
        return false;
    }
    QString version = gogBuild(folder, app);
    if (!windows)
        version = QString::fromUtf8(readAll(folder + "/gameinfo"_L1)).section(u'\n', 1, 1).trimmed();
    if (version.isEmpty()) // unknown, so any update counts as newer
        version = u"0"_s;
    if (!config.isEmpty()) {
        const QString manifests = configFolder(u"gog"_s) + "/heroic_gogdl/manifests"_L1, support = dataFolder("gog/support/"_L1 + app);
        QDir().mkpath(manifests);
        QFile::copy(config + "/manifests/"_L1 + app, manifests + u'/' + app);
        QThreadPool::globalInstance()->start([from = config + "/gog-support/"_L1 + app, support] {
            QDirIterator it(from, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString file = it.next(), to = support + file.mid(from.size());
                QDir().mkpath(QFileInfo(to).path());
                QFile::copy(file, to);
            }
        });
    }
    edit(id, [&](Game &game) {
        game.path = folder;
        game.platform = windows ? u"windows"_s : u"linux"_s;
        game.version = version;
        game.newest = version; // until GOG says otherwise
        game.installed = true;
        QJsonObject d = detailsOf(game);
        d.insert(u"language"_s, language.isEmpty() ? u"en-US"_s : language);
        d.insert(u"dlc"_s, dlc);
        game.details = compact(d);
    });
    umuId(id);
    if (signedIn(u"gog"_s))
        gogToken([this](const QByteArray &token, const QString &) { gogUpdates(token); });
    return true;
}

QString Stores::relocate(const QString &id, const QString &from, const QString &to, bool *later)
{
    const Game *g = m_games->find(id);
    if (!g)
        return tr("It isn't in the library any more.");
    if (id.startsWith("epic:"_L1)) {
        // Legendary holds on to the file while it installs something
        *later = std::any_of(m_jobs.cbegin(), m_jobs.cend(), [](const auto &j) { return j->id.startsWith("epic:"_L1); });
        if (*later)
            return {};
        const QString path = configFolder(u"epic"_s) + "/installed.json"_L1;
        QJsonObject all = readJson(path);
        if (!all.contains(g->sourceId))
            return tr("The list of installed games couldn't be read.");
        for (const QString &app : all.keys()) { // with its DLC
            QJsonObject e = all.value(app).toObject();
            if (QDir::cleanPath(e.value("install_path"_L1).toString()) == from || app == g->sourceId) {
                e.insert(u"install_path"_s, to);
                all.insert(app, e);
            }
        }
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(all).toJson()) <= 0 || !f.commit())
            return tr("%1 can't be written to.").arg(path);
    }
    edit(id, [&to](Game &game) { game.path = to; });
    return {};
}

void Stores::importFolder(const QString &id, const QString &chosen)
{
    const Game *g = m_games->find(id);
    const QString folder = QDir::cleanPath(chosen);
    if (!g || g->installed || busy(id) || !QFileInfo(folder).isDir())
        return;
    if (g->source == "epic"_L1) {
        add(id, u"import"_s, { u"-y"_s, u"import"_s, g->sourceId, folder, u"--platform"_s, u"Windows"_s });
        return;
    }
    if (g->direct()) {
        const QStringList native = Direct::programs(folder, false, g->name);
        const bool windows = native.isEmpty() || !detailsOf(*g).value("platforms"_L1).toArray().contains(u"linux"_s);
        const bool taken = std::any_of(m_games->games().cbegin(), m_games->games().cend(), [&](const Game &o) { return o.id != id && o.path == folder; });
        if (taken || !safeToDelete(folder) || (windows && Direct::programs(folder, true, g->name).isEmpty() && Direct::installerIn(folder).isEmpty())) {
            emit failed(taken || !safeToDelete(folder) ? tr("%1 has to be a folder with only this game in it.").arg(folder) : tr("There's nothing to start in %1.").arg(folder));
            return;
        }
        edit(id, [&](Game &game) {
            game.path = folder;
            game.platform = windows ? u"windows"_s : u"linux"_s;
            game.version = game.newest = nothingYet;
        });
        scan();
        umuId(id);
        directUpdate(id, true);
        emit message(tr("%1 is in your library").arg(m_games->find(id)->name));
        return;
    }
    QString error;
    const QString name = g->name;
    const int dlc = QDir(folder).entryList({ u"goggame-*.info"_s }, QDir::Files).size();
    if (adoptGog(id, folder, {}, readJson(findPath(folder, u"goggame-%1.info"_s.arg(g->sourceId))).value("languages"_L1).toArray().at(0).toString(), dlc > 1, &error))
        emit message(tr("%1 is in your library").arg(name));
    else if (!error.isEmpty())
        emit failed(error);
}

bool Stores::safeToDelete(const QString &path)
{
    const QFileInfo f(path);
    const QString p = QDir::cleanPath(path), home = QDir::homePath();
    if (!path.startsWith(u'/') || p.count(u'/') < 2 || f.isSymLink() || !f.isDir() || (home + u'/').startsWith(p + u'/'))
        return false;
    // A whole drive, or one of the usual folders
    if (QStorageInfo(p).rootPath() == p)
        return false;
    for (const auto place : { QStandardPaths::DesktopLocation, QStandardPaths::DocumentsLocation, QStandardPaths::DownloadLocation,
                              QStandardPaths::MusicLocation, QStandardPaths::MoviesLocation, QStandardPaths::PicturesLocation,
                              QStandardPaths::GenericDataLocation, QStandardPaths::GenericConfigLocation, QStandardPaths::GenericCacheLocation })
        if ((QStandardPaths::writableLocation(place) + u'/').startsWith(p + u'/'))
            return false;
    return true;
}

void Stores::removeFolder(const QString &path)
{
    const bool shared = std::any_of(m_games->games().cbegin(), m_games->games().cend(), [&](const Game &g) { return g.path.startsWith(path + u'/'); });
    if (!hasFiles(path)) {
        QDir().rmdir(path);
        return;
    }
    if (shared || !safeToDelete(path)) {
        emit failed(tr("%1 wasn't deleted, because it doesn't look like a folder of its own.").arg(path));
        return;
    }
    // Out of the way first, so nobody sees half a game
    const QString away = QFileInfo(path).path() + "/.pelihalli-removed-"_L1 + QString::number(QDateTime::currentMSecsSinceEpoch());
    if (!QDir().rename(path, away)) {
        emit failed(tr("%1 couldn't be removed.").arg(path));
        return;
    }
    QThreadPool::globalInstance()->start([away] { QDir(away).removeRecursively(); });
}

// ---- Starting

QStringList Stores::splitArguments(const QString &line)
{
    QStringList out;
    QString word;
    bool quoted = false, any = false;
    for (const QChar c : line) {
        if (c == u'"') {
            quoted = !quoted;
            any = true;
        } else if (c.isSpace() && !quoted) {
            if (any || !word.isEmpty())
                out << word;
            word.clear();
            any = false;
        } else {
            word += c;
        }
    }
    if (any || !word.isEmpty())
        out << word;
    return out;
}

QString Stores::findPath(const QString &base, QString relative)
{
    QString at = base;
    const QStringList parts = relative.replace(u'\\', u'/').split(u'/', Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        if (part == "."_L1)
            continue;
        if (part == ".."_L1)
            return {};
        QString next = part;
        if (!QFileInfo::exists(at + u'/' + part)) {
            for (const QString &e : QDir(at).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot))
                if (e.compare(part, Qt::CaseInsensitive) == 0)
                    next = e;
        }
        at += u'/' + next;
    }
    return at;
}

Stores::Launch Stores::epicLaunch(const QByteArray &json, QString *error)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    const QString folder = o.value("game_directory"_L1).toString(), exe = findPath(folder, o.value("game_executable"_L1).toString());
    Launch l;
    if (folder.isEmpty() || !QFileInfo(exe).isFile()) {
        *error = tr("The game's program wasn't found. Check its files from its menu.");
        return l;
    }
    l.command << exe;
    for (const char *list : { "game_parameters", "user_parameters", "egl_parameters" })
        for (const QJsonValue &v : o.value(QLatin1String(list)).toArray())
            l.command << v.toString();
    l.workdir = QFileInfo(exe).path();
    const QJsonObject env = o.value("environment"_L1).toObject();
    for (auto it = env.begin(); it != env.end(); ++it)
        l.env.insert(it.key(), it.value().toString());
    l.env.insert(u"STORE"_s, u"egs"_s);
    return l;
}

Stores::Launch Stores::gogLaunch(const Game &game, const QByteArray &manifest, const QByteArray &redist, const QString &redistDir, const QString &supportDir, QString *error)
{
    Launch l;
    l.env.insert(u"STORE"_s, u"gog"_s);
    if (game.platform == "linux"_L1) {
        const QString start = game.path + "/start.sh"_L1;
        if (!QFileInfo(start).isFile())
            *error = tr("The game's start.sh wasn't found. Check its files from its menu.");
        l.command << start;
        l.workdir = game.path;
        return l;
    }
    QJsonObject task;
    const QJsonArray tasks = readJson(findPath(game.path, u"goggame-%1.info"_s.arg(game.sourceId))).value("playTasks"_L1).toArray();
    for (const QJsonValue &v : tasks) {
        const QJsonObject t = v.toObject();
        if (t.value("type"_L1).toString(u"FileTask"_s) == "FileTask"_L1 && (task.isEmpty() || (t.value("isPrimary"_L1).toBool() && !task.value("isPrimary"_L1).toBool())))
            task = t;
    }
    const QString exe = findPath(game.path, task.value("path"_L1).toString());
    if (task.isEmpty() || !QFileInfo(exe).isFile()) {
        *error = tr("The game's program wasn't found. Check its files from its menu.");
        return l;
    }
    l.command << exe << splitArguments(task.value("arguments"_L1).toString().replace(u'\\', u'/'));
    const QString workdir = findPath(game.path, task.value("workingDir"_L1).toString());
    l.workdir = QFileInfo(workdir).isDir() ? workdir : game.path;

    // What GOG's installer would have done: registry entries, folders and shared components
    const QJsonObject m = QJsonDocument::fromJson(manifest).object();
    const QString code = detailsOf(game).value("language"_L1).toString(u"en-US"_s);
    const QLocale locale(QString(code).replace(u'-', u'_'));
    const QString language = locale.language() == QLocale::C ? u"English"_s : QLocale::languageToString(locale.language());
    auto options = [&](const QString &lang, const QString &product, const QString &build) {
        return QStringList{ u"/VERYSILENT"_s, "/DIR="_L1 + windowsPath(game.path), "/Language="_L1 + lang, "/LANG="_L1 + lang,
                            "/ProductId="_L1 + product, u"/galaxyclient"_s, "/buildId="_L1 + build, "/versionName="_L1 + game.version,
                            "/lang-code="_L1 + (code.isEmpty() ? u"en-US"_s : code), u"/nodesktopshorctut"_s, u"/nodesktopshortcut"_s }; // the typo is GOG's
    };
    auto step = [&](const QString &program, const QStringList &arguments) {
        if (!program.isEmpty() && QFileInfo(program).isFile())
            l.setup << Step{ QStringList{ program } + arguments, game.path };
    };
    QStringList needed;
    if (m.value("version"_L1).toInt() == 1) {
        const QJsonObject product = m.value("product"_L1).toObject();
        for (const QJsonValue &v : product.value("depots"_L1).toArray())
            needed << v.toObject().value("redist"_L1).toString();
        for (const QJsonValue &v : product.value("support_commands"_L1).toArray()) {
            const QJsonObject c = v.toObject();
            const QVariantList for_ = c.value("languages"_L1).toArray().toVariantList();
            if (for_.contains(u"Neutral"_s) || for_.contains(language) || for_.contains(code))
                step(findPath(supportDir, c.value("gameID"_L1).toString() + u'/' + c.value("executable"_L1).toString()),
                     options(language.toLower(), c.value("gameID"_L1).toString(), product.value("timestamp"_L1).toVariant().toString()));
        }
    } else {
        for (const QJsonValue &v : m.value("dependencies"_L1).toArray())
            needed << v.toString();
        QStringList products{ game.sourceId };
        for (const QJsonValue &v : m.value("HGLdlcs"_L1).toArray())
            products << v.toObject().value("id"_L1).toVariant().toString();
        const bool interpreter = m.value("scriptInterpreter"_L1).toBool();
        for (const QJsonValue &v : m.value("products"_L1).toArray()) {
            const QString product = v.toObject().value("productId"_L1).toString(), program = v.toObject().value("temp_executable"_L1).toString();
            if (!products.contains(product))
                continue;
            if (interpreter)
                step(redistDir + "/__redist/ISI/scriptinterpreter.exe"_L1,
                     options(language, product, game.version) << "/supportDir="_L1 + windowsPath(supportDir));
            else if (!program.isEmpty())
                step(findPath(supportDir, product + u'/' + program), options(language.toLower(), product, game.version));
        }
    }
    for (const QJsonValue &v : QJsonDocument::fromJson(redist).object().value("depots"_L1).toArray()) {
        const QString name = v.toObject().value("dependencyId"_L1).toString();
        const QJsonObject e = v.toObject().value("executable"_L1).toObject();
        const QString path = e.value("path"_L1).toString();
        if (!needed.contains(name) || path.isEmpty() || name == "ISI"_L1)
            continue;
        const QString program = findPath(redistDir, path);
        const QStringList arguments = splitArguments(e.value("arguments"_L1).toString());
        if (name == "PHYSXLEGACY"_L1 && QFileInfo(program).isFile())
            l.setup << Step{ QStringList{ u"msiexec"_s, u"/i"_s, windowsPath(program) } + arguments + QStringList{ u"/qb"_s }, redistDir };
        else
            step(program, arguments);
    }
    l.setupKey = "gog-"_L1 + game.version;
    return l;
}

// ---- What to start in a game that's only files

// Where an installer may have put it, when it chose the place itself
static QString drive(const Game &g) { return Library::prefixOf(g) + "/drive_c"_L1; }

QVariantList Stores::programs(const QString &id) const
{
    const Game *g = m_games->find(id);
    if (!g || !g->direct() || !g->installed)
        return {};
    const bool windows = g->platform == "windows"_L1;
    QStringList found = Direct::programs(g->path, windows, g->name);
    const QString c = drive(*g);
    if (windows)
        for (const QString &part : { u"/Program Files"_s, u"/Program Files (x86)"_s, u"/Games"_s, u"/GOG Games"_s })
            found << Direct::programs(c + part, true, g->name);
    QVariantList out;
    for (const QString &p : std::as_const(found))
        out << QVariantMap{ { u"label"_s, shortened(p.startsWith(g->path + u'/') ? p.mid(g->path.size() + 1) : "C:"_L1 + p.mid(c.size()), 40) },
                            { u"value"_s, p.startsWith(g->path + u'/') ? p.mid(g->path.size() + 1) : p } };
    return out;
}

QString Stores::program(const QString &id) const
{
    const Game *g = m_games->find(id);
    if (!g || !g->direct())
        return {};
    // Kept with its beginning cut off, so it still counts after a move
    const QString chosen = detailsOf(*g).value("program"_L1).toString();
    return chosen.isEmpty() || !QFileInfo(chosen.startsWith(u'/') ? chosen : g->path + u'/' + chosen).isFile() ? QString() : chosen;
}

void Stores::setProgram(const QString &id, const QString &value)
{
    edit(id, [&](Game &game) {
        QJsonObject d = detailsOf(game);
        d.insert(u"program"_s, value);
        game.details = compact(d);
    });
}

Stores::Launch Stores::directLaunch(const Game &g, QString *error) const
{
    Launch l;
    const bool windows = g.platform == "windows"_L1;
    if (windows)
        l.env.insert(u"STORE"_s, g.source == "itch"_L1 ? u"itchio"_s : g.source);
    QString chosen = program(g.id);
    const QString installer = windows ? Direct::installerIn(g.path) : QString(), marker = Library::markerOf(g, u"setup"_s), key = "installer-"_L1 + g.version;
    // An installer runs once, and again after an update. One next to a game that's there already
    // is for something else.
    const QByteArray before = readAll(marker);
    if (!installer.isEmpty() && before != key.toUtf8() && (before.startsWith("installer-") || Direct::programs(g.path, true, g.name).isEmpty())) {
        l.setup << Step{ Direct::installerCommand(installer, g.path), QFileInfo(installer).path() };
        l.setupKey = key;
        l.again = true;
        return l;
    }
    if (chosen.isEmpty())
        chosen = programs(g.id).value(0).toMap()[u"value"_s].toString();
    if (chosen.isEmpty()) {
        QFile::remove(marker); // so it opens again next time
        *error = installer.isEmpty() ? tr("There's nothing in %1 that Pelihalli could start.").arg(g.path)
                                     : tr("The installer didn't leave a game behind. Start it once more to run the installer again.");
        return l;
    }
    const QString file = chosen.startsWith(u'/') ? chosen : g.path + u'/' + chosen;
    l.workdir = QFileInfo(file).path();
    l.command = file.endsWith(".jar"_L1, Qt::CaseInsensitive) ? QStringList{ u"java"_s, u"-jar"_s, file } : QStringList{ file };
    l.setupKey = installer.isEmpty() ? QString() : key;
    return l;
}

void Stores::prepare(const QString &id, const std::function<void(const Launch &, const QString &)> &done)
{
    const Game *g = m_games->find(id);
    if (!g)
        return;
    const QString umu = detailsOf(*g).value("umu"_L1).toString();
    if (g->direct()) {
        QString error;
        Launch l = directLaunch(*g, &error);
        if (!umu.isEmpty())
            l.env.insert(u"GAMEID"_s, umu);
        done(l, error);
        return;
    }
    if (g->source == "gog"_L1) {
        QString error;
        const QString redist = dataFolder(u"gog/redist"_s);
        Launch l = gogLaunch(*g, readAll(configFolder(u"gog"_s) + "/heroic_gogdl/manifests/"_L1 + g->sourceId), readAll(redist + "/.gogdl-redist-manifest"_L1),
                             redist, dataFolder("gog/support/"_L1 + g->sourceId), &error);
        if (!umu.isEmpty())
            l.env.insert(u"GAMEID"_s, umu);
        done(l, error);
        return;
    }
    const QString app = g->sourceId, name = g->name;
    auto ready = [app, umu, done](const QByteArray &json) {
        QString error;
        Launch l = epicLaunch(json, &error);
        if (!umu.isEmpty())
            l.env.insert(u"GAMEID"_s, umu);
        // Some games refuse to start unless the Epic launcher seems to be there
        l.setup << Step{ { u"reg"_s, u"add"_s, u"HKEY_CLASSES_ROOT\\com.epicgames.launcher"_s, u"/f"_s }, l.workdir };
        const QJsonObject game = readJson(configFolder(u"epic"_s) + "/installed.json"_L1).value(app).toObject(), need = game.value("prereq_info"_L1).toObject();
        const QString program = need.value("path"_L1).toString().isEmpty() ? QString() : findPath(game.value("install_path"_L1).toString(), need.value("path"_L1).toString());
        if (QFileInfo(program).isFile())
            l.setup << Step{ QStringList{ program } + splitArguments(need.value("args"_L1).toString()), QFileInfo(program).path() };
        l.setupKey = u"epic"_s;
        done(l, error);
    };
    // Its answer holds a one-time token for this start, so it's never written down
    run(u"epic"_s, { u"launch"_s, app, u"--json"_s, u"--skip-version-check"_s }, [this, app, name, ready, done](const Result &r) {
        if (r.code == 0 && !QJsonDocument::fromJson(r.out).isEmpty()) {
            ready(r.out);
            return;
        }
        const QString why = lastError(r.err);
        run(u"epic"_s, { u"launch"_s, app, u"--json"_s, u"--offline"_s }, [this, name, ready, done, why](const Result &offline) {
            if (offline.code != 0 || QJsonDocument::fromJson(offline.out).isEmpty()) {
                done({}, why.isEmpty() ? tr("Epic Games couldn't be reached.") : why);
                return;
            }
            emit message(tr("Epic Games couldn't be reached, so %1 starts offline. Not every game allows it.").arg(name));
            ready(offline.out);
        });
    });
}
