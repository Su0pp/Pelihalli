#include "galaxy.h"
#include "chime.h"
#include "library.h"
#include "host.h"

#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTcpSocket>
#include <QUuid>

#include <algorithm>
#include <csignal>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace {

constexpr quint16 galaxyPort = 9977; // the one in GOG's library
constexpr auto windowsHome = "/ProgramData/GOG.com/Galaxy/redists/GalaxyCommunication.exe"_L1;

quint16 port() { return qEnvironmentVariableIsEmpty("PELIHALLI_TOOLS") ? galaxyPort : quint16(qEnvironmentVariableIntValue("PELIHALLI_GALAXY_PORT")); }

// It looks for the account where Heroic has it, and for its settings, below a folder that can be chosen
QString settingsHome() { return Stores::configFolder(u"gog"_s) + "/comet"_L1; }
QString settingsFile() { return settingsHome() + "/comet/config.toml"_L1; }
QString dataHome() { return Stores::dataFolder(u"gog"_s); }
// GOG's own library for the games, which it fetches. A game that asks before it's there gives up.
QString peerNote() { return dataHome() + "/comet/redist/.desktop-galaxy-peer-windows.toml"_L1; }

bool matches(const QByteArray &data, const QString &checksum) { return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()) == checksum; }

bool store(const QString &path, const QByteArray &data, QFile::Permissions permissions)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.setPermissions(permissions) && f.commit();
}

} // namespace

Galaxy::Galaxy(const GameModel *games, Stores *stores, Achievements *achievements, QObject *parent)
    : QObject(parent), m_games(games), m_stores(stores), m_achievements(achievements)
{
    connect(&m_server, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket *s = m_server.nextPendingConnection()) {
            connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            connect(s, &QTcpSocket::readyRead, this, [this, s] {
                const QByteArray all = s->property("all").toByteArray() + s->readAll();
                s->setProperty("all", all);
                const qsizetype head = all.indexOf("\r\n\r\n");
                static const QRegularExpression length(u"\\r\\ncontent-length: *(\\d{1,7})\\r\\n"_s, QRegularExpression::CaseInsensitiveOption);
                const auto m = length.match(QString::fromLatin1(head < 0 ? QByteArray() : all.first(head + 2)));
                if (all.size() > 1000000 || (head >= 0 && (!m.hasMatch() || !all.startsWith("POST " + m_path.toLatin1() + ' ')))) {
                    s->abort();
                    return;
                }
                if (head < 0 || all.size() < head + 4 + m.captured(1).toLongLong())
                    return;
                s->write("HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                s->disconnectFromHost();
                heard(all.sliced(head + 4));
            });
        }
    });
    m_watch.setInterval(qEnvironmentVariableIsEmpty("PELIHALLI_TOOLS") ? 20000 : 500);
    connect(&m_watch, &QTimer::timeout, this, &Galaxy::look);
    // Pelihalli may have been closed and opened while a game goes on
    if (QFile::exists(program()) && (m_pid = runningAs(program()))) {
        listen();
        m_watch.start();
    }
}

QString Galaxy::program()
{
    const QString test = qEnvironmentVariable("PELIHALLI_TOOLS");
    if (!test.isEmpty())
        return test + "/comet"_L1;
    const QString own = Host::named("PELIHALLI_COMET");
    return own.isEmpty() ? Stores::dataFolder(u"tools/comet-"_s) + QLatin1String(version) : own;
}

QString Galaxy::service()
{
    const QString test = qEnvironmentVariable("PELIHALLI_TOOLS");
    return test.isEmpty() ? Stores::dataFolder(u"tools/GalaxyCommunication-"_s) + QLatin1String(version) + ".exe"_L1 : test + "/GalaxyCommunication"_L1;
}

bool Galaxy::wanted(const Game &g) const
{
    return g.source == "gog"_L1 && g.platform == "windows"_L1 && QSettings().value(u"gogAchievements"_s, true).toBool()
           && m_stores->accounts()[u"gog"_s].toMap()[u"state"_s] == u"in"_s;
}

QList<Stores::Step> Galaxy::steps() const
{
    const QString at = u"C:"_s + QString(windowsHome).replace(u'/', u'\\');
    Stores::Step path{ { u"reg"_s, u"add"_s, u"HKLM\\SOFTWARE\\WOW6432Node\\GOG.com\\GalaxyClient\\paths"_s, u"/v"_s, u"client"_s, u"/t"_s, u"REG_SZ"_s,
                         u"/d"_s, u"C:\\Program Files\\GOG Galaxy"_s, u"/f"_s }, QDir::homePath() };
    path.once = u"galaxy"_s;
    // By then there's a Windows folder to put it in
    Stores::Step wake{ { u"sc"_s, u"create"_s, u"GalaxyCommunication"_s, "binpath="_L1 + at }, QDir::homePath() };
    wake.once = u"galaxy"_s;
    wake.file = service();
    wake.to = windowsHome;
    return { path, wake };
}

// ---- Fetching it

bool Galaxy::unzipTo(const QString &zip, const QString &name, const QString &to)
{
    QProcess p;
    p.setStandardOutputFile(to);
    if (const QString tar = QStandardPaths::findExecutable(u"bsdtar"_s); !tar.isEmpty())
        p.start(tar, { u"-xOf"_s, zip, name });
    else
        p.start(u"unzip"_s, { u"-p"_s, zip, name });
    return p.waitForFinished(15000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

void Galaxy::fetchFile(const QString &name, const QString &checksum, const QString &to, const Ready &done)
{
    if (QFile::exists(to)) {
        done(true);
        return;
    }
    m_stores->web(QUrl(Stores::address(u"releases"_s, u"/imLinguin/comet/releases/download/%1/%2"_s.arg(QLatin1String(version), name))),
                  [this, name, checksum, to, done](int status, const QByteArray &data) {
        QString why;
        if (status != 200)
            why = tr("the download didn't work. Try again later.");
        else if (!matches(data, checksum))
            why = tr("it didn't match its checksum, so it was thrown away.");
        else if (!store(to, data, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
            why = tr("%1 can't be written to.").arg(QFileInfo(to).path());
        if (!why.isEmpty())
            emit failed(tr("Comet, which unlocks achievements in GOG games, couldn't be fetched: %1").arg(why));
        done(why.isEmpty());
    });
}

void Galaxy::fetch(const Ready &done)
{
    if (QFile::exists(program()) && QFile::exists(service())) {
        done(true);
        return;
    }
    const bool arm = QSysInfo::currentCpuArchitecture().startsWith("arm"_L1);
    emit message(tr("Fetching Comet, which unlocks achievements in GOG games"));
    fetchFile(arm ? u"comet-aarch64-unknown-linux-gnu"_s : u"comet-x86_64-unknown-linux-gnu"_s,
              arm ? u"33c52a7f4747e4e3340b1de955683679e33d01ba1a4fd2f9d79d7eb4dc229fc8"_s : u"868dd0b510f2c1c63a524b8e0466dd92bb2aecdb697217a690bf9effd04d3a5a"_s,
              program(), [this, done](bool worked) {
        if (!worked) {
            done(false);
            return;
        }
        const QString zip = Stores::dataFolder(u"tools/comet-service.zip"_s);
        QFile::remove(zip);
        fetchFile(u"dummy-service.zip"_s, u"e89e837fb33d11e4757fe4ff46255ea35d95e1ed32750ef804a28bee8ef7de53"_s, zip, [this, zip, done](bool there) {
            const QString half = service() + ".part"_L1;
            QFile f(half);
            const bool fine = there && unzipTo(zip, u"GalaxyCommunication.exe"_s, half) && f.open(QIODevice::ReadOnly)
                              && matches(f.readAll(), u"9c834cfbc106bbab314c78ce3ca8b66807fa3e2f59efee62c2a5b0728ea8d1e3"_s) && QFile::rename(half, service());
            QFile::remove(half);
            QFile::remove(zip);
            if (there && !fine)
                emit failed(tr("Comet's helper for Windows couldn't be unpacked, so achievements won't unlock this time."));
            // Versions from before
            const QDir tools(Stores::dataFolder(u"tools"_s));
            for (const QString &old : tools.entryList({ u"comet-v*"_s, u"GalaxyCommunication-*"_s }, QDir::Files))
                if (tools.filePath(old) != program() && tools.filePath(old) != service())
                    QFile::remove(tools.filePath(old));
            done(fine);
        });
    });
}

// ---- Running it

qint64 Galaxy::runningAs(const QString &program)
{
    for (const QString &pid : QDir(u"/proc"_s).entryList(QDir::Dirs)) {
        if (!pid.front().isDigit())
            continue;
        QFile f("/proc/"_L1 + pid + "/cmdline"_L1);
        if (f.open(QIODevice::ReadOnly) && QFileInfo(f).ownerId() == ::getuid())
            if (const QByteArrayList words = f.readAll().split('\0'); words.first(std::min<qsizetype>(2, words.size())).contains(QFile::encodeName(program)))
                return pid.toLongLong();
    }
    return 0;
}

// The address stays the same as long as it's free, for one that still runs from before
bool Galaxy::listen()
{
    if (m_server.isListening())
        return true;
    quint16 before = 0;
    if (QFile f(settingsFile()); f.open(QIODevice::ReadOnly)) {
        static const QRegularExpression address(u"url = \"http://127\\.0\\.0\\.1:(\\d+)(/[0-9a-f-]{36})\""_s);
        if (const auto m = address.match(QString::fromUtf8(f.readAll())); m.hasMatch()) {
            before = quint16(m.captured(1).toUInt());
            m_path = m.captured(2);
        }
    }
    if (m_path.isEmpty())
        m_path = u'/' + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!m_server.listen(QHostAddress::LocalHost, before) && !m_server.listen(QHostAddress::LocalHost))
        return false;
    if (m_server.serverPort() == before)
        return true;
    const QString text = u"# Written by Pelihalli\n[[custom_event]]\nenabled = true\nurl = \"http://127.0.0.1:%1%2\"\n"_s.arg(m_server.serverPort()).arg(m_path);
    return store(settingsFile(), text.toUtf8(), QFile::ReadOwner | QFile::WriteOwner);
}

void Galaxy::begin(const QString &id, const Ready &done)
{
    const Game *g = m_games->find(id);
    if (!g || !wanted(*g)) {
        done(false);
        return;
    }
    fetch([this, done](bool there) {
        if (!there || !listen()) {
            done(false);
            return;
        }
        if (m_pid = runningAs(program()); m_pid) {
            m_idle = 0;
            m_watch.start();
            await(done, 20);
            return;
        }
        // Its pass for the account only lasts an hour, and gogdl knows how to get a new one
        m_stores->run(u"gog"_s, { u"auth"_s }, [this, done](const Stores::Result &) { launch(done); });
    });
}

void Galaxy::launch(const Ready &done)
{
    auto *probe = new QTcpSocket(this);
    probe->connectToHost(QHostAddress::LocalHost, port());
    const bool taken = probe->waitForConnected(300);
    probe->abort();
    probe->deleteLater();
    if (taken) {
        emit failed(tr("Another program already stands in for GOG Galaxy, such as Heroic with a game running. Achievements go to that one."));
        done(false);
        return;
    }
    const QString account = settingsHome() + "/heroic/gog_store/auth.json"_L1, own = Stores::configFolder(u"gog"_s) + "/account.json"_L1;
    if (QFile::symLinkTarget(account) != own) {
        QDir().mkpath(QFileInfo(account).path());
        QFile::remove(account);
        QFile::link(own, account);
    }
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(u"PELIHALLI_SESSION"_s); // it isn't the game
    for (const QString &name : { u"XDG_CONFIG_HOME"_s, u"XDG_CONFIG_PATH"_s })
        env.insert(name, settingsHome());
    env.insert(u"XDG_DATA_HOME"_s, dataHome());
    env.insert(u"XDG_CACHE_HOME"_s, QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/pelihalli"_L1);
    for (const QString &name : { u"NO_PROXY"_s, u"no_proxy"_s }) // it reports to this computer
        env.insert(name, env.value(name).isEmpty() ? u"127.0.0.1"_s : env.value(name) + ",127.0.0.1"_L1);
    env.insert(u"COMET_IDLE_WAIT"_s, u"60"_s); // some games close and open again
    QProcess p;
    p.setProgram(program());
    p.setArguments({ u"--from-heroic"_s, u"--username"_s, m_stores->accounts()[u"gog"_s].toMap()[u"name"_s].toString(), u"--quit"_s });
    p.setProcessEnvironment(env);
    p.setWorkingDirectory(QDir::homePath());
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    const QString logs = qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + "/.local/state"_L1) + "/pelihalli/logs"_L1;
    QDir().mkpath(logs);
    p.setStandardErrorFile(logs + "/galaxy.log"_L1);
    if (!p.startDetached(&m_pid)) {
        m_pid = 0;
        emit failed(tr("Comet couldn't be started, so achievements won't unlock this time."));
        done(false);
        return;
    }
    m_idle = 0;
    m_watch.start();
    const bool first = !QFile::exists(peerNote());
    if (first)
        emit message(tr("Getting GOG's library for achievements. This is only needed once."));
    await(done, first ? 240 : 20); // quarters of a second
}

void Galaxy::await(const Ready &done, int left)
{
    auto *probe = new QTcpSocket(this);
    probe->connectToHost(QHostAddress::LocalHost, port());
    const auto again = [this, probe, done, left] {
        const bool open = probe->property("open").toBool();
        probe->deleteLater();
        if (open && QFile::exists(peerNote())) {
            done(true);
        } else if (left <= 0 || !m_pid || ::kill(pid_t(m_pid), 0) != 0) {
            emit this->failed(tr("Comet isn't ready, so achievements may not unlock this time. What it says is in galaxy.log, next to the games' logs."));
            done(open);
        } else {
            await(done, left - 1);
        }
    };
    connect(probe, &QTcpSocket::connected, probe, [probe] { probe->setProperty("open", true); probe->abort(); });
    QTimer::singleShot(250, this, again);
}

// It isn't stopped with the game: it still sends what came last. It goes once no game needed it for two looks.
void Galaxy::look()
{
    if (!m_pid || runningAs(program()) != m_pid) {
        m_pid = 0;
        m_watch.stop();
        return;
    }
    const bool used = std::any_of(m_games->games().cbegin(), m_games->games().cend(), [&](const Game &g) { return g.source == "gog"_L1 && !m_games->state(g.id).isEmpty(); });
    m_idle = used ? 0 : m_idle + 1;
    if (m_idle >= 2)
        ::kill(pid_t(m_pid), m_idle < 4 ? SIGINT : SIGKILL);
}

// ---- What it says

QString Galaxy::gameOf(const QString &client) const
{
    QStringList running;
    for (const Game &g : m_games->games()) {
        if (g.source != "gog"_L1 || m_games->state(g.id).isEmpty())
            continue;
        QFile f(Stores::configFolder(u"gog"_s) + "/heroic_gogdl/manifests/"_L1 + g.sourceId);
        if (f.open(QIODevice::ReadOnly) && QJsonDocument::fromJson(f.readAll()).object().value("clientId"_L1).toString() == client)
            return g.id;
        running << g.id;
    }
    return running.size() == 1 ? running.first() : QString();
}

void Galaxy::heard(const QByteArray &body)
{
    const QJsonObject o = QJsonDocument::fromJson(body).object(), a = o.value("data"_L1).toObject();
    if (o.value("name"_L1).toString() != "achievement_unlocked"_L1)
        return;
    const QString id = gameOf(o.value("client_id"_L1).toString());
    const Game *g = m_games->find(id);
    if (!g)
        return;
    Achievements::Item i;
    i.key = a.value("achievement_key"_L1).toString();
    i.name = a.value("name"_L1).toString(i.key);
    i.text = a.value("description"_L1).toString();
    i.icon = a.value("image_url_unlocked"_L1).toString();
    i.grey = a.value("image_url_locked"_L1).toString();
    i.hidden = !a.value("visible"_L1).toBool(true);
    i.rarity = a.value("rarity"_L1).toDouble(-1);
    if (i.key.isEmpty() || !m_achievements->unlocked(id, u"GOG"_s, i))
        return;
    if (QSettings().value(u"achievementPopups"_s, true).toBool())
        show(*g, i);
}

void Galaxy::show(const Game &game, const Achievements::Item &item)
{
    QVariantMap what{ { u"name"_s, item.name }, { u"text"_s, item.text }, { u"game"_s, game.name }, { u"rare"_s, item.rarity > 0 && item.rarity < rareBelow } };
    if (item.rarity > 0 && item.rarity < 100)
        what.insert(u"players"_s, tr("%1% of players have it").arg(QLocale().toString(item.rarity, 'f', item.rarity < 10 ? 1 : 0)));
    if (!item.icon.startsWith("https://"_L1) && qEnvironmentVariableIsEmpty("PELIHALLI_TOOLS")) {
        tell(what);
        return;
    }
    const QString picture = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/pelihalli/achievements/"_L1
                            + QString::fromLatin1(QCryptographicHash::hash(item.icon.toUtf8(), QCryptographicHash::Sha1).toHex());
    if (QFile::exists(picture)) {
        what.insert(u"picture"_s, picture);
        tell(what);
        return;
    }
    m_stores->web(QUrl(item.icon), [this, what, picture](int status, const QByteArray &data) mutable {
        if (status == 200 && data.size() < 5000000 && store(picture, data, QFile::ReadOwner | QFile::WriteOwner))
            what.insert(u"picture"_s, picture);
        tell(what);
    });
}

void Galaxy::sample(bool rare)
{
    tell({ { u"name"_s, rare ? tr("Night owl") : tr("First light") }, { u"text"_s, rare ? tr("This is how one shows up that few players have.") : tr("This is how an achievement shows up.") },
           { u"game"_s, u"Pelihalli"_s }, { u"rare"_s, rare }, { u"players"_s, rare ? tr("%1% of players have it").arg(QLocale().toString(2.4, 'f', 1)) : QString() } });
}

// As a notification it's marked as important, as many desktops hold everything else back while a
// game is on. It goes by itself.
void Galaxy::tell(const QVariantMap &what)
{
    if (m_cards) {
        emit unlocked(what);
        return;
    }
    QStringList lines{ what.value(u"text"_s).toString(), what.value(u"players"_s).toString(), what.value(u"game"_s).toString() };
    lines.removeAll(QString());
    const QString title = what.value(u"name"_s).toString(), text = lines.join(u'\n'), picture = what.value(u"picture"_s).toString();
    Chime::play(what.value(u"rare"_s).toBool());
    QDBusMessage m = QDBusMessage::createMethodCall(u"org.freedesktop.Notifications"_s, u"/org/freedesktop/Notifications"_s, u"org.freedesktop.Notifications"_s, u"Notify"_s);
    QVariantMap hints{ { u"urgency"_s, QVariant::fromValue(uchar(2)) }, { u"transient"_s, true }, { u"desktop-entry"_s, u"pelihalli"_s }, { u"category"_s, u"game.achievement"_s } };
    if (!picture.isEmpty())
        hints.insert(u"image-path"_s, picture);
    m << u"Pelihalli"_s << uint(0) << u"pelihalli"_s << title << text.toHtmlEscaped() << QStringList() << hints << 8000;
    QDBusConnection::sessionBus().asyncCall(m);
}
