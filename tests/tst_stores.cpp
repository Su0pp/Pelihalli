#include "../src/library.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QDBusConnection>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

using namespace Qt::StringLiterals;

// Epic and GOG, with the stand-ins in tests/stand-ins for the two programs and a small server
// for GOG's lists.
// Answers like the document portal
class Documents : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Documents")
public:
    QString folder;
public slots:
    QByteArray Info(const QString &number) { return number == u"Plm_1"_s ? folder.toUtf8() + '\0' : QByteArray(); }
};

// Answers like the desktop's notifications
class Notices : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    QStringList said;
    QVariantMap hints;
    int stays = 0;
public slots:
    uint Notify(const QString &, uint, const QString &, const QString &title, const QString &text, const QStringList &, const QVariantMap &more, int time)
    {
        said << title + u'|' + text;
        hints = more;
        stays = time;
        return 1;
    }
};

class TestStores : public QObject
{
    Q_OBJECT
    QTemporaryDir m_home;
    QTcpServer m_server;
    QHash<QByteArray, QByteArray> m_pages; // path → body; what's missing is a 404
    QByteArrayList m_asked;
    QHash<QByteArray, QByteArray> m_moved, m_last; // path → where it is instead, and → the last request for it
    int m_cut = 0; // bytes after which the connection of a file breaks, once

    QString home(const char *rest = "") const { return m_home.path() + QLatin1String(rest); }
    void write(const QString &path, const QByteArray &data)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
    static QByteArray read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    static const Game *game(Library &l, const char *id) { return l.games()->find(QLatin1String(id)); }
    static QString step(Library &l, const char *id) { return l.stores()->jobs()[QLatin1String(id)].toMap()[u"step"_s].toString(); }
    static QString text(const QSignalSpy &spy) { return spy.isEmpty() ? QString() : spy.last().first().toString(); }

#ifndef Q_MOC_RUN
    // An archive of files with these names and contents
    QByteArray packed(const QList<std::pair<QString, QByteArray>> &files, const QByteArray &before = {}, const QString &kind = u"zip"_s)
    {
        const QString at = home("/pack"), out = home("/pack.") + kind;
        QDir(at).removeRecursively();
        QFile::remove(out);
        for (const auto &f : files)
            write(at + u'/' + f.first, f.second);
        if (QProcess::execute(u"bsdtar"_s, { u"-a"_s, u"-c"_s, u"-f"_s, out, u"-C"_s, at, u"."_s }) != 0)
            return {};
        return before + read(out);
    }
    static QByteArray program(char kind = 62) { return QByteArray("\x7f""ELF\2\1\1", 7) + QByteArray(9, '\0') + QByteArray("\2\0", 2) + kind + QByteArray(100, '\0'); }
    static QByteArray md5(const QByteArray &data) { return QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex(); }
    // A page the way Humble makes them
    static QByteArray humblePage(const QByteArray &json)
    {
        const QByteArray flight = "1:\"$Sreact.fragment\"\n2:T7,a\n\xc3\xa4:\"b3:I[1,[],\"x\"]\n4:[\"$\",\"$L3\",null," + QByteArray(json).replace('\n', ' ') + "]\n"; // one line
        const auto script = [](const QByteArray &part) {
            const QByteArray text = QJsonDocument(QJsonArray{ QString::fromUtf8(part) }).toJson(QJsonDocument::Compact);
            return "<script>self.__next_f.push([1," + text.sliced(1, text.size() - 2) + "])</script>";
        };
        const qsizetype half = flight.indexOf("null,") + 9; // cut anywhere
        return "<html><script src=\"/_next/static/chunks/app/main-1a.js\"></script><script src=\"/_next/static/chunks/two%20b.js\"></script>" + script(flight.first(half)) + script(flight.sliced(half)) + "</html>";
    }
#endif

private slots:
    void initTestCase()
    {
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        qputenv("HOME", m_home.path().toUtf8());
        qputenv("XDG_DATA_HOME", home("/.local/share").toUtf8());
        qputenv("XDG_CONFIG_HOME", home("/.config").toUtf8());
        qputenv("XDG_STATE_HOME", home("/.local/state").toUtf8());
        QSettings().setValue(u"online"_s, false); // pictures have a test of their own
        QSettings().setValue(u"gogAchievements"_s, false); // so do these
        {
            QTcpServer free;
            QVERIFY(free.listen(QHostAddress::LocalHost));
            qputenv("PELIHALLI_GALAXY_PORT", QByteArray::number(free.serverPort()));
        }
        qputenv("PELIHALLI_TOOLS", STAND_INS);
        write(home("/bin/umu-run"), "#!/bin/sh\nprintf '%s\\n' \"$GAMEID|$STORE|$WINEPREFIX|$PWD|$*\" >> \"$HOME/umu.log\"\ncase \"$*\" in *lantern.exe*|*Fern.exe*) sleep 8;; esac\n");
        QFile::setPermissions(home("/bin/umu-run"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("PATH", home("/bin:").toUtf8() + qgetenv("PATH"));

        QVERIFY(m_server.listen(QHostAddress::LocalHost));
        qputenv("PELIHALLI_STORES_API", "http://127.0.0.1:" + QByteArray::number(m_server.serverPort()));
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *s = m_server.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [this, s] {
                // Forms may come in two pieces
                const QByteArray got = s->property("got").toByteArray() + s->readAll();
                s->setProperty("got", got);
                const qsizetype end = got.indexOf("\r\n\r\n"), length = got.toLower().indexOf("content-length: ");
                if (end < 0 || (length >= 0 && length < end && got.size() < end + 4 + got.sliced(length + 16, got.indexOf('\r', length) - length - 16).toLongLong()))
                    return;
                const QByteArray path = (got.startsWith("POST") ? "POST " : "") + got.split(' ').value(1);
                m_last[path] = got;
                if (m_moved.contains(path)) {
                    s->write("HTTP/1.1 302 Found\r\nConnection: close\r\nContent-Length: 0\r\nLocation: " + m_moved.value(path) + "\r\n\r\n");
                    s->disconnectFromHost();
                    return;
                }
                if (const qsizetype range = got.indexOf("Range: bytes="); path.startsWith("/files/") && (range > 0 || m_cut)) {
                    const QByteArray all = m_pages.value(path);
                    const qint64 from = range > 0 ? got.sliced(range + 13, got.indexOf('-', range) - range - 13).toLongLong() : 0;
                    s->write(QByteArray(from ? "HTTP/1.1 206 Part" : "HTTP/1.1 200 OK") + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(all.size() - from) + "\r\n\r\n"
                             + all.sliced(from, m_cut ? m_cut : all.size() - from));
                    m_cut = 0;
                    s->disconnectFromHost();
                    return;
                }
                m_asked << path + (got.contains("Bearer gog-token") ? " +token" : got.contains("Bearer token-of-s3cret") ? " +game token" : "");
                const bool found = m_pages.contains(path);
                const QByteArray out = m_pages.value(path);
                s->write(QByteArray(found ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 No") + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(out.size()) + "\r\n\r\n" + out);
                s->disconnectFromHost();
            });
        });
        m_pages["/users/users/77"] = R"({"id":"77","username":"mossy"})";
        m_pages["/library/users/77/releases"] = R"({"items":[{"platform_id":"gog","external_id":"1001","owned":true},{"platform_id":"steam","external_id":"620"},
            {"platform_id":"gog","external_id":"1002","owned":true}],"next_page_token":"a b"})";
        m_pages["/library/users/77/releases?page_token=a%20b"] = R"({"items":[{"platform_id":"gog","external_id":"1004"}]})";
        m_pages["/gamesdb/platforms/gog/external_releases/1001"] = R"({"type":"game","title":{"*":"Lantern Bay"},"summary":{"*":"Light the coast."},
            "first_release_date":"2021-03-14T00:00:00+0000","supported_operating_systems":[{"slug":"windows"},{"slug":"linux"},{"slug":"osx"}],
            "game":{"visible_in_library":true,"developers":[{"name":"Tidewater"}],"publishers":[{"name":"Tidewater"}],"genres":[{"name":{"*":"Adventure"}}],
            "vertical_cover":{"url_format":"https:\/\/images.example/v{formatter}.{ext}"},"background":{"url_format":"https:\/\/images.example/b{formatter}.{ext}"}}})";
        m_pages["/gamesdb/platforms/gog/external_releases/1002"] = R"({"type":"dlc","title":{"*":"The Reef"},"game":{"visible_in_library":true}})";
        m_pages["/api/products/1004"] = R"({"id":1004,"title":"Old Mill","game_type":"game","content_system_compatibility":{"windows":true,"linux":false}})";
        m_pages["/content/products/1001/os/windows/builds?generation=2&_version=2"] = R"({"items":[{"build_id":"9999","branch":"beta"},{"build_id":"5001","branch":null}]})";
        m_pages["/umu/umu_api.php?codename=1001&store=gog"] = R"([{"title":"Lantern Bay","umu_id":"umu-4242"}])";
        m_pages["/umu/umu_api.php?codename=fern&store=egs"] = "[]";
    }

    void codes_data()
    {
        QTest::addColumn<QString>("store");
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("code");
        QTest::addColumn<bool>("strict");
        const QString hex = u"0123456789abcdef0123456789abcdef"_s;
        QTest::newRow("epic page") << u"epic"_s << QString("{\"warning\":\"x\",\"redirectUrl\":\"https://localhost/launcher/authorized?code=" + hex + "\",\n \"authorizationCode\" : \"" + hex + "\",\"sid\":null}") << hex << true;
        QTest::newRow("epic code") << u"epic"_s << QString(" \"" + hex + "\"\n") << hex << false;
        QTest::newRow("something else copied") << u"epic"_s << hex << QString() << true;
        QTest::newRow("epic not signed in") << u"epic"_s << u"{\"authorizationCode\":null}"_s << QString() << false;
        QTest::newRow("gog address") << u"gog"_s << u"https://embed.gog.com/on_login_success?origin=client&code=Ab-c_1234567890xyz&x=1"_s << u"Ab-c_1234567890xyz"_s << true;
        QTest::newRow("gog code") << u"gog"_s << u"code=Ab-c_1234567890xyz&x"_s << u"Ab-c_1234567890xyz"_s << false;
        QTest::newRow("gog other page") << u"gog"_s << u"https://www.gog.com/en/account?code=Ab-c_1234567890xyz"_s << QString() << false;
        QTest::newRow("option") << u"gog"_s << u"--auth-config-path /etc"_s << QString() << false;
    }
    void codes()
    {
        QFETCH(QString, store);
        QFETCH(QString, text);
        QFETCH(bool, strict);
        QTEST(Stores::codeIn(store, text, strict), "code");
    }

    void lines()
    {
        Stores::Progress p = Stores::parseProgress(u"[DLManager] INFO: = Progress: 12.50% (5/40), Running for 00:00:05, ETA: 01:02:03"_s);
        QCOMPARE(p.part, 0.125);
        QCOMPARE(p.left, 3723);
        QCOMPARE(Stores::parseProgress(u"[PROGRESS] INFO: = Progress: 99.90 5/6, Running for: 00:00:05, ETA: 00:00:01"_s).part, 0.999);
        QCOMPARE(Stores::parseProgress(u"[PROGRESS] INFO:  + Download\t- 21.50 MiB/s (raw) / 60.00 MiB/s (decompressed)"_s).speed, 21.5);
        QCOMPARE(Stores::parseProgress(u"Verification progress: 3/12 (25.0%) [100.0 MiB/s]\t"_s).part, 0.25);
        QCOMPARE(Stores::parseProgress(u"[DLManager] INFO:  - Downloaded: 5.00 MiB"_s).part, -1.0);
        QCOMPARE(Stores::parseProgress(u"[PROGRESS] INFO: = Downloaded: 5.25 MiB, Written: 9.00 MiB"_s).done, 5.25);
        QCOMPARE(Stores::parseProgress(u"[PROGRESS] INFO:  + Disk\t- 48.50 MiB/s (write) / 1.00 MiB/s (read)"_s).disk, 48.5);
        QCOMPARE(Stores::parseProgress(u"[cli] INFO: Download size: 1536.00 MiB (Compression savings: 50.0%)"_s).total, 1536.0);
        // Never an address with a token in it
        const QString said = Stores::lastError(u"[cli] INFO: fine\n[cli] ERROR: Failed with url: /oauth/token?token=secret https://x/y?code=abc (timeout)\nbye"_s);
        QVERIFY(said.contains("timeout"_L1) && !said.contains("secret"_L1) && !said.contains("abc"_L1));
        QCOMPARE(Stores::splitArguments(u"-a \"b c\" d=\"e f\" \"\""_s), QStringList({ u"-a"_s, u"b c"_s, u"d=e f"_s, QString() }));
    }

    void deleting()
    {
        QVERIFY(QDir().mkpath(home("/Games/One")) && QDir().mkpath(home("/Documents")));
        QVERIFY(Stores::safeToDelete(home("/Games/One")));
        for (const QString &no : { u"/"_s, u"/usr"_s, u"relative/path"_s, home(), QFileInfo(home()).path(), home("/.local"), home("/.local/share"), home("/Documents"), home("/nothing") })
            QVERIFY2(!Stores::safeToDelete(no), qPrintable(no));
        QFile::link(home("/Documents"), home("/Games/link"));
        QVERIFY(!Stores::safeToDelete(home("/Games/link")));
        QCOMPARE(Stores::findPath(home(), u"games\\ONE"_s), home("/Games/One"));
        QCOMPARE(Stores::findPath(home(), u"Games\\..\\..\\etc"_s), QString());
    }

    void epic()
    {
        const QString config = home("/.config/pelihalli/epic"), folder = home("/Games/FernHollow");
        Library lib;
        QTRY_VERIFY(lib.ready());
        Stores *s = lib.stores();
        QSignalSpy failed(&lib, &Library::failed), message(&lib, &Library::message);
        auto account = [&] { return s->accounts()[u"epic"_s].toMap(); };
        QCOMPARE(account()[u"state"_s].toString(), u"out"_s);
        QVERIFY(!s->signIn(u"epic"_s, u"hello"_s));
        QVERIFY(s->signIn(u"epic"_s, u"refused-0123456789abcdef"_s));
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(account()[u"state"_s].toString(), u"out"_s);
        QVERIFY(s->signIn(u"epic"_s, u"{\"authorizationCode\":\"0123456789abcdef\"}"_s));
        QTRY_VERIFY(game(lib, "epic:Fern"));
        QCOMPARE(account()[u"name"_s].toString(), u"Mossfoot"_s);
        const auto who = QFile::ReadGroup | QFile::ReadOther | QFile::ExeGroup | QFile::ExeOther;
        QVERIFY(!(QFileInfo(config).permissions() & who)); // the tokens are in there

        // Phone games and mods aren't listed, games of other launchers are
        QTRY_VERIFY(!account()[u"listing"_s].toBool());
        QVERIFY(game(lib, "epic:0a1b2c") && game(lib, "epic:Madcap"));
        QCOMPARE(lib.games()->games().size(), 3);
        QCOMPARE(game(lib, "epic:Fern")->name, u"Fern Hollow"_s);
        QVERIFY(!game(lib, "epic:Fern")->installed);
        s->ask(u"epic:Madcap"_s, u"windows"_s);
        QCOMPARE(s->offer()[u"state"_s].toString(), u"failed"_s);
        QVERIFY(s->offer()[u"error"_s].toString().contains("EA App"_L1));

        s->ask(u"epic:Fern"_s, u"windows"_s);
        QTRY_COMPARE(s->offer()[u"state"_s].toString(), u"ready"_s);
        QCOMPARE(s->offer()[u"disk"_s].toDouble(), 3221225472.0);
        QCOMPARE(s->offer()[u"dlc"_s].toList(), QVariantList{ u"Fern Hollow: Winter"_s });

        // Not over somebody's files
        write(folder + "/thesis.odt"_L1, "x");
        failed.clear();
        s->install(u"epic:Fern"_s, home("/Games"), u"windows"_s, {}, true);
        QCOMPARE(failed.count(), 1);
        QVERIFY(QFile::remove(folder + "/thesis.odt"_L1));

        // Stopped halfway, and continued from there
        qputenv("STAND_IN_STEP", "0.1");
        failed.clear();
        s->install(u"epic:Fern"_s, home("/Games"), u"windows"_s, {}, true);
        QTRY_VERIFY(s->jobs()[u"epic:Fern"_s].toMap()[u"progress"_s].toDouble() > 0.1);
        QCOMPARE(step(lib, "epic:Fern"), u"downloading"_s);
        QVERIFY(s->jobs()[u"epic:Fern"_s].toMap()[u"speed"_s].toDouble() > 1e7);
        QCOMPARE(lib.play(u"epic:Fern"_s), QString()); // not now
        QCOMPARE(lib.games()->state(u"epic:Fern"_s), QString());
        s->cancel(u"epic:Fern"_s);
        QCOMPARE(step(lib, "epic:Fern"), u"stopping"_s);
        QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
        QCOMPARE(failed.count(), 0);
        QVERIFY(!game(lib, "epic:Fern")->installed);
        QVERIFY(lib.get(u"epic:Fern"_s)[u"partial"_s].toBool());
        QVERIFY(read(config + "/tmp/Fern.resume"_L1).toInt() > 3);
        // Paused, which isn't stopped: it stays in the queue, and what isn't a download still gets its turn
        s->resume(u"epic:Fern"_s);
        QTRY_COMPARE(step(lib, "epic:Fern"), u"downloading"_s);
        lib.pace()->pause();
        QCOMPARE(step(lib, "epic:Fern"), u"pausing"_s);
        QTRY_COMPARE_WITH_TIMEOUT(step(lib, "epic:Fern"), u"paused"_s, 10000);
        QTest::qWait(300);
        QCOMPARE(step(lib, "epic:Fern"), u"paused"_s);
        QVERIFY(!game(lib, "epic:Fern")->installed);
        QCOMPARE(failed.count(), 0);
        // A limit that's set while it runs starts it anew, through the relay
        lib.pace()->goOn();
        QTRY_COMPARE(step(lib, "epic:Fern"), u"downloading"_s);
        QTRY_VERIFY(s->jobs()[u"epic:Fern"_s].toMap()[u"speed"_s].toDouble() > 0);
        QTest::qWait(200);
        QVERIFY(s->jobs()[u"epic:Fern"_s].toMap()[u"done"_s].toDouble() < s->jobs()[u"epic:Fern"_s].toMap()[u"total"_s].toDouble());
        QCOMPARE(s->jobs()[u"epic:Fern"_s].toMap()[u"total"_s].toDouble(), 1536.0 * 1048576); // nothing counted twice
        const qsizetype before = read(config + "/calls.log"_L1).count("install Fern");
        QSettings().setValue(u"downloadLimit"_s, 5120);
        lib.pace()->look();
        QTRY_COMPARE_WITH_TIMEOUT(read(config + "/calls.log"_L1).count("install Fern"), before + 1, 10000);
        QSettings().remove(u"downloadLimit"_s);
        // Stopped while it's paused
        lib.pace()->pause();
        QTRY_COMPARE_WITH_TIMEOUT(step(lib, "epic:Fern"), u"paused"_s, 10000);
        s->cancel(u"epic:Fern"_s);
        QVERIFY(s->jobs().isEmpty());
        lib.pace()->goOn();
        qputenv("STAND_IN_STEP", "0.01");
        s->resume(u"epic:Fern"_s);
        QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
        QVERIFY(game(lib, "epic:Fern")->installed);
        QCOMPARE(game(lib, "epic:Fern")->path, folder);
        QVERIFY(text(message).contains("ready to play"_L1));
        const QByteArrayList calls = read(config + "/calls.log"_L1).trimmed().split('\n');
        QCOMPARE(calls.last(), "install Fern --platform Windows --base-path " + home("/Games").toUtf8() + " --skip-sdl --with-dlcs");

        // First start: the Epic key and the game's own requirement, once
        QCOMPARE(lib.play(u"epic:Fern"_s), QString());
        QCOMPARE(lib.games()->state(u"epic:Fern"_s), u"starting"_s);
        QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"epic:Fern"_s), u"running"_s, 10000);
        const QByteArray prefix = home("/.local/share/pelihalli/prefixes/epic-Fern").toUtf8(), at = folder.toUtf8();
        QByteArrayList ran;
        QTRY_VERIFY((ran = read(home("/umu.log")).trimmed().split('\n')).size() == 3);
        QCOMPARE(ran[0], "umu-default|egs|" + prefix + "|" + at + "/Binaries|reg add HKEY_CLASSES_ROOT\\com.epicgames.launcher /f");
        QCOMPARE(ran[1], "umu-default|egs|" + prefix + "|" + at + "|" + at + "/prereq.exe /quiet /log file");
        QCOMPARE(ran[2], "umu-default|egs|" + prefix + "|" + at + "/Binaries|" + at + "/Binaries/Fern.exe -nosplash -AUTH_LOGIN=unused -AUTH_PASSWORD=one-time -epicapp=Fern");
        failed.clear();
        s->uninstall(u"epic:Fern"_s); // it's running
        QCOMPARE(failed.count(), 1);

        // Downloads can wait for that, or be let through
        QSettings().setValue(u"downloadPlaying"_s, -1);
        s->install(u"epic:0a1b2c"_s, home("/Games"), u"windows"_s, {}, false);
        QCOMPARE(step(lib, "epic:0a1b2c"), u"paused"_s);
        QCOMPARE(lib.pace()->held(), u"playing"_s);
        QCOMPARE(lib.pace()->game(), u"epic:Fern"_s);
        lib.pace()->goOn();
        QVERIFY(step(lib, "epic:0a1b2c") != u"paused"_s);
        s->cancel(u"epic:0a1b2c"_s);
        QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
        s->uninstall(u"epic:0a1b2c"_s); // what's there of it
        QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
        QSettings().remove(u"downloadPlaying"_s);
        failed.clear();
        s->uninstall(u"epic:Fern"_s);
        QCOMPARE(failed.count(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(game(lib, "epic:Fern")->playtime >= 2, 9000);
        lib.stop(u"epic:Fern"_s);
        QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"epic:Fern"_s), QString(), 9000);
        // The token isn't kept anywhere of ours
        QVERIFY(!read(home("/.local/state/pelihalli/logs/epic-Fern.log")).contains("one-time"));
        QVERIFY(!read(home("/.local/share/pelihalli/library.db")).contains("one-time"));

        // Without internet it still starts, without the set-up this time
        write(config + "/stand-in.json"_L1, R"({"offline":true,"version":"1.0"})");
        QFile::remove(home("/umu.log"));
        lib.play(u"epic:Fern"_s);
        QTRY_VERIFY_WITH_TIMEOUT(read(home("/umu.log")).contains("Fern.exe"), 10000);
        QCOMPARE(read(home("/umu.log")).count('\n'), 1);
        QVERIFY(text(message).contains("offline"_L1));
        lib.stop(u"epic:Fern"_s);
        QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"epic:Fern"_s), QString(), 9000);

        // An update appears, the disk is full, then it works
        write(config + "/stand-in.json"_L1, R"({"version":"1.1","full":true})");
        QVERIFY(!lib.get(u"epic:Fern"_s)[u"update"_s].toBool());
        s->refresh(u"epic"_s);
        QTRY_VERIFY(lib.get(u"epic:Fern"_s)[u"update"_s].toBool());
        failed.clear();
        s->update(u"epic:Fern"_s);
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY2(text(failed).contains("Not enough available disk space"_L1), qPrintable(text(failed)));
        write(config + "/stand-in.json"_L1, R"({"version":"1.1"})");
        s->update(u"epic:Fern"_s);
        QTRY_VERIFY_WITH_TIMEOUT(!lib.get(u"epic:Fern"_s)[u"update"_s].toBool(), 10000);
        QTRY_VERIFY(s->jobs().isEmpty());
        s->repair(u"epic:Fern"_s);
        QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
        QCOMPARE(failed.count(), 1);

        // To another folder, and to another drive where there is one
        failed.clear();
        Storage &storage = *lib.storage();
        const QString name = QFileInfo(folder).fileName();
        storage.move(u"epic:Fern"_s, QFileInfo(folder).path()); // where it is
        QCOMPARE(failed.count(), 1);
        storage.move(u"epic:Fern"_s, folder); // into itself
        QCOMPARE(failed.count(), 2);
        QDir().mkpath(home("/Second/") + name); // something else has that name
        storage.move(u"epic:Fern"_s, home("/Second"));
        QCOMPARE(failed.count(), 3);
        // Containers often have only 64 MB there, and a move wants 256 MB to spare
        QTemporaryDir memory(u"/dev/shm/pelihalli-XXXXXX"_s);
        const bool roomy = memory.isValid() && QStorageInfo(memory.path()).bytesAvailable() > 300000000;
        QDir().mkpath(home("/Third"));
        QString now = folder;
        for (const QString &to : { roomy ? memory.path() : home("/Fourth"), home("/Third") }) {
            QDir().mkpath(to);
            storage.move(u"epic:Fern"_s, to);
            QVERIFY(storage.moves(u"epic:Fern"_s));
            QCOMPARE(lib.play(u"epic:Fern"_s), u"error"_s); // not now
            QTRY_VERIFY(!storage.moves(u"epic:Fern"_s));
            QTRY_VERIFY2(!QFile::exists(now), qPrintable(text(failed)));
            now = to + u'/' + name;
            QCOMPARE(game(lib, "epic:Fern")->path, now);
            QVERIFY(QFile::exists(now + "/Binaries/Fern.exe"_L1));
            QVERIFY(QDir(to).entryList({ u"*moving*"_s }).isEmpty());
            QCOMPARE(QJsonDocument::fromJson(read(config + "/installed.json"_L1)).object().value("Fern"_L1).toObject().value("install_path"_L1).toString(), now);
        }
        QCOMPARE(failed.count(), 5);
        lib.stores()->scan();
        QVERIFY(game(lib, "epic:Fern")->installed);

        s->uninstall(u"epic:Fern"_s);
        QTRY_VERIFY(s->jobs().isEmpty());
        QVERIFY(!game(lib, "epic:Fern")->installed && !QFile::exists(now));
        QVERIFY(game(lib, "epic:Fern")->playtime >= 2);

        // Signed out, the games leave but aren't forgotten
        GameFilter shown;
        shown.setSourceModel(lib.games());
        QCOMPARE(shown.count(), 3);
        lib.setFavorite(u"epic:Fern"_s, true);
        s->signOut(u"epic"_s);
        QTRY_COMPARE(shown.count(), 0);
        QCOMPARE(account()[u"state"_s].toString(), u"out"_s);
        s->signIn(u"epic"_s, u"0123456789abcdef0123"_s);
        QTRY_COMPARE(shown.count(), 3);
        QVERIFY(game(lib, "epic:Fern")->favorite);
        s->signOut(u"epic"_s);
        QTRY_COMPARE(shown.count(), 0);
    }

    void gog()
    {
        const QString config = home("/.config/pelihalli/gog"), folder = home("/Games/Lantern Bay");
        QFile::remove(home("/umu.log"));
        {
            Library lib;
            QTRY_VERIFY(lib.ready());
            Stores *s = lib.stores();
            QSignalSpy failed(&lib, &Library::failed), message(&lib, &Library::message);
            QVERIFY(s->signIn(u"gog"_s, u"https://embed.gog.com/on_login_success?origin=client&code=refused-1234567890"_s));
            QTRY_COMPARE(failed.count(), 1);
            QVERIFY(s->signIn(u"gog"_s, u"https://embed.gog.com/on_login_success?origin=client&code=abcdefgh12345678"_s));
            QTRY_VERIFY(game(lib, "gog:1001") && game(lib, "gog:1004"));
            QCOMPARE(s->accounts()[u"gog"_s].toMap()[u"name"_s].toString(), u"mossy"_s);
            QVERIFY(!game(lib, "gog:1002")); // DLC
            QVERIFY(!game(lib, "gog:620"));
            QVERIFY(m_asked.contains("/library/users/77/releases +token"));
            QVERIFY(m_asked.contains("/gamesdb/platforms/gog/external_releases/1001")); // which has no business with it
            QCOMPARE(game(lib, "gog:1004")->name, u"Old Mill"_s);
            QCOMPARE(lib.get(u"gog:1001"_s)[u"platforms"_s].toList(), QVariantList({ u"windows"_s, u"linux"_s }));

            // The same page again: nothing is asked about twice, extras included
            QTRY_VERIFY(!s->accounts()[u"gog"_s].toMap()[u"listing"_s].toBool());
            m_asked.clear();
            s->refresh(u"gog"_s);
            QTRY_VERIFY(m_asked.contains("/library/users/77/releases?page_token=a%20b +token"));
            QTRY_VERIFY(!s->accounts()[u"gog"_s].toMap()[u"listing"_s].toBool());
            for (const QByteArray &a : std::as_const(m_asked))
                QVERIFY2(!a.startsWith("/gamesdb") && !a.startsWith("/api"), a);

            s->ask(u"gog:1001"_s, u"windows"_s);
            QTRY_COMPARE(s->offer()[u"state"_s].toString(), u"ready"_s);
            QCOMPARE(s->offer()[u"disk"_s].toDouble(), 2100000000.0);
            QCOMPARE(s->offer()[u"languages"_s].toList().size(), 3);
            QCOMPARE(s->offer()[u"languages"_s].toList()[1].toMap()[u"label"_s].toString(), u"Deutsch"_s);
            s->ask(u"gog:1001"_s, u"windows"_s, u"de-DE"_s);
            QTRY_COMPARE(s->offer()[u"disk"_s].toDouble(), 2120000000.0);

            failed.clear();
            s->install(u"gog:1001"_s, home("/Games"), u"windows"_s, u"de-DE"_s, true);
            QTRY_COMPARE(step(lib, "gog:1001"), u"downloading"_s);
            QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
            QVERIFY2(failed.isEmpty(), qPrintable(text(failed)));
            QCOMPARE(game(lib, "gog:1001")->version, u"5001"_s);
            QVERIFY(game(lib, "gog:1001")->installed && game(lib, "gog:1001")->path == folder);
            QVERIFY(read(config + "/calls.log"_L1).contains("redist --ids MSVC2019,ISI --path "));
            QTRY_VERIFY(m_asked.contains("/umu/umu_api.php?codename=1001&store=gog"));
            QTRY_VERIFY(game(lib, "gog:1001")->details.contains("umu-4242"));

            lib.setOptions(u"gog:1001"_s, u"HELLO=1 %command% -fast"_s);
            lib.play(u"gog:1001"_s);
            QByteArrayList ran;
            QTRY_VERIFY_WITH_TIMEOUT((ran = read(home("/umu.log")).trimmed().split('\n')).size() == 4, 10000);
            const QByteArray prefix = home("/.local/share/pelihalli/prefixes/gog-1001").toUtf8(), redist = home("/.local/share/pelihalli/gog/redist").toUtf8();
            const QByteArray z = "Z:" + folder.toUtf8().replace('/', '\\');
            // GOG's set-up for the game and the owned DLC, in the chosen language
            for (int i = 0; i < 2; ++i)
                QCOMPARE(ran[i], "umu-4242|gog|" + prefix + "|" + folder.toUtf8() + "|" + redist + "/__redist/ISI/scriptinterpreter.exe /VERYSILENT /DIR=" + z
                         + " /Language=German /LANG=German /ProductId=" + (i ? "1002" : "1001") + " /galaxyclient /buildId=5001 /versionName=5001 /lang-code=de-DE"
                           " /nodesktopshorctut /nodesktopshortcut /supportDir=Z:" + home("/.local/share/pelihalli/gog/support/1001").toUtf8().replace('/', '\\'));
            QCOMPARE(ran[2], "umu-4242|gog|" + prefix + "|" + folder.toUtf8() + "|" + redist + "/__redist/MSVC2019/VC_redist.x64.exe /install /quiet /norestart");
            // The main task, whatever the case of its folders
            QCOMPARE(ran[3], "umu-4242|gog|" + prefix + "|" + folder.toUtf8() + "/Bin|" + folder.toUtf8() + "/Bin/lantern.exe -game data/main file.dat -fast");
            QTRY_COMPARE(lib.games()->state(u"gog:1001"_s), u"running"_s);
            lib.stop(u"gog:1001"_s);
            QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"gog:1001"_s), QString(), 9000);
        }
        // A newer build; betas don't count
        m_pages["/content/products/1001/os/windows/builds?generation=2&_version=2"] = R"({"items":[{"build_id":"9999","branch":"beta"},{"build_id":"5002","branch":null}]})";
        write(config + "/stand-in.json"_L1, R"({"build":"5002"})");
        {
            Library lib; // looks by itself when it opens
            QTRY_VERIFY(lib.get(u"gog:1001"_s)[u"update"_s].toBool());
            QCOMPARE(lib.get(u"gog:1001"_s)[u"options"_s].toString(), u"HELLO=1 %command% -fast"_s);
            Stores *s = lib.stores();
            QSignalSpy failed(&lib, &Library::failed);
            s->update(u"gog:1001"_s);
            QTRY_VERIFY_WITH_TIMEOUT(game(lib, "gog:1001")->version == "5002"_L1, 10000);
            QTRY_VERIFY(s->jobs().isEmpty());
            QVERIFY(!lib.get(u"gog:1001"_s)[u"update"_s].toBool());
            QVERIFY(read(config + "/calls.log"_L1).contains("update 1001 --path " + folder.toUtf8() + " --platform windows --support "));

            s->uninstall(u"gog:1001"_s);
            QTRY_VERIFY(s->jobs().isEmpty());
            QVERIFY(!game(lib, "gog:1001")->installed && !QFile::exists(folder));
            QVERIFY(!QFile::exists(config + "/heroic_gogdl/manifests/1001"_L1));

            // The Linux version starts by itself
            s->ask(u"gog:1001"_s, u"linux"_s);
            QTRY_COMPARE(s->offer()[u"state"_s].toString(), u"ready"_s);
            QCOMPARE(s->offer()[u"disk"_s].toDouble(), 1500000000.0);
            s->install(u"gog:1001"_s, u"~/Games"_s, u"linux"_s, u"en-US"_s, false);
            QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
            QCOMPARE(game(lib, "gog:1001")->version, u"1.4"_s);
            QVERIFY(!lib.get(u"gog:1001"_s)[u"windows"_s].toBool());
            QFile::remove(home("/umu.log"));
            lib.setOptions(u"gog:1001"_s, {});
            lib.play(u"gog:1001"_s);
            QTRY_COMPARE(lib.games()->state(u"gog:1001"_s), u"running"_s);
            QTest::qWait(2500);
            QCOMPARE(lib.games()->state(u"gog:1001"_s), u"running"_s);
            lib.stop(u"gog:1001"_s);
            QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"gog:1001"_s), QString(), 9000);
            QVERIFY(!QFile::exists(home("/umu.log")));

            // Closed in the middle of a download, and what it left is removed
            s->ask(u"gog:1004"_s, u"windows"_s);
            QTRY_COMPARE(s->offer()[u"state"_s].toString(), u"ready"_s);
            qputenv("STAND_IN_STEP", "0.1");
            s->install(u"gog:1004"_s, home("/Other"), u"windows"_s, u"en-US"_s, false);
            QTRY_VERIFY(s->jobs()[u"gog:1004"_s].toMap()[u"progress"_s].toDouble() > 0.05);
        }
        qputenv("STAND_IN_STEP", "0.01");
        Library lib;
        QTRY_VERIFY(lib.ready());
        QVERIFY(!game(lib, "gog:1004")->installed);
        QVERIFY(lib.get(u"gog:1004"_s)[u"partial"_s].toBool());
        lib.stores()->uninstall(u"gog:1004"_s);
        QTRY_VERIFY(!QFile::exists(home("/Other/Lantern Bay")));
        QTRY_COMPARE(game(lib, "gog:1004")->path, QString());
        lib.stores()->signOut(u"gog"_s);
        QVERIFY(!QFile::exists(config + "/account.json"_L1));
        QVERIFY(game(lib, "gog:1001")->installed); // still here and still starts
        GameFilter shown;
        shown.setSourceModel(lib.games());
        QCOMPARE(shown.count(), 1);
    }

    void saveFolders()
    {
        const QString prefix = home("/pfx"), user = prefix + "/drive_c/users/steamuser"_L1, game = home("/Games/One");
        QVERIFY(QDir().mkpath(user + "/AppData/Local/Mossy"_L1) && QDir().mkpath(user + "/Documents"_L1));
        auto at = [&](const QString &p) { return Saves::resolve(p, prefix, game, u"me"_s); };
        QCOMPARE(at(u"{AppData}\\mossy/{EpicID}"_s), user + "/AppData/Local/Mossy/me"_L1); // the folder that's there, whatever its case
        QCOMPARE(at(u"{AppData}/../LocalLow/Studio/Game"_s), user + "/AppData/LocalLow/Studio/Game"_L1);
        QCOMPARE(at(u"{InstallDir}/Saves/"_s), game + "/Saves"_L1);
        QCOMPARE(at(u"<?DOCUMENTS?>\\My Games\\X"_s), user + "/Documents/My Games/X"_L1);
        // Folders that hold more than one game's saves, or lead elsewhere
        for (const QString &no : { u"{AppData}"_s, u"{UserDir}/My Games"_s, u"{InstallDir}"_s, u"{UserProfile}/x/.."_s, u"{Other}/x"_s, u"{InstallDir}/../../x"_s,
                                   u"%APPDATA%/x"_s, u"relative/x"_s, u"/etc/x"_s, QString() })
            QVERIFY2(at(no).isEmpty(), qPrintable(no));

        using S = Saves::Side;
        const qint64 t = 1700000000;
        QCOMPARE(Saves::decide(0, 0, 0), S::None);
        QCOMPARE(Saves::decide(t, 0, 0), S::Local);
        QCOMPARE(Saves::decide(0, t, t), S::Cloud);
        QCOMPARE(Saves::decide(t, t + 30, 0), S::None);
        QCOMPARE(Saves::decide(t, t + 900, 0), S::Ask);             // never synced here
        QCOMPARE(Saves::decide(t + 900, t, t), S::Local);
        QCOMPARE(Saves::decide(t, t + 900, t), S::Cloud);
        QCOMPARE(Saves::decide(t + 900, t + 5000, t), S::Ask);      // played on both
        QCOMPARE(Saves::decide(t - 900, t, t), S::Ask);             // an old save was put back
    }

    void epicSaves()
    {
        const QString config = home("/.config/pelihalli/epic"), prefix = home("/.local/share/pelihalli/prefixes/epic-Fern");
        const QString saves = prefix + "/drive_c/users/steamuser/AppData/Local/Fern/abc123"_L1, cloud = config + "/cloud/Fern"_L1;
        QDir(prefix).removeRecursively();
        QDir(config).removeRecursively();
        write(home("/bin/umu-run"), "#!/bin/sh\nmkdir -p \"$WINEPREFIX/drive_c/users/steamuser\"\nprintf '%s\\n' \"$*\" >> \"$HOME/umu.log\"\n"
              "case \"$*\" in *Fern.exe*|*lantern.exe*) cp -r \"$HOME/seen\" \"$HOME/seen-old\" 2>/dev/null; cat \"$SAVE\" > \"$HOME/seen\" 2>/dev/null; sleep 60;; esac\n");
        QFile::setPermissions(home("/bin/umu-run"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("SAVE", (saves + "/slot1"_L1).toUtf8());
        auto put = [&](const QString &path, const QByteArray &data, int ago) {
            write(path, data);
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadWrite));
            f.setFileTime(QDateTime::currentDateTime().addSecs(-ago), QFileDevice::FileModificationTime);
        };
        auto inCloud = [&](const QByteArray &data, int ago) {
            write(cloud + "/slot1"_L1, data);
            write(cloud + ".time"_L1, QByteArray::number(QDateTime::currentSecsSinceEpoch() - ago));
        };
        Library lib;
        QTRY_VERIFY(lib.ready());
        Stores *s = lib.stores();
        Saves *v = lib.saves();
        QSignalSpy failed(&lib, &Library::failed);
        auto state = [&] { return v->state(u"epic:Fern"_s); };
        QVERIFY(s->signIn(u"epic"_s, u"0123456789abcdef0123"_s));
        // The game is known from before, so that alone doesn't mean the sign-in is through
        QTRY_VERIFY(!game(lib, "epic:Fern")->absent && s->accounts()[u"epic"_s].toMap()[u"state"_s].toString() == "in"_L1);
        QTRY_VERIFY(state()[u"supported"_s].toBool());
        QVERIFY(!v->state(u"epic:0a1b2c"_s)[u"supported"_s].toBool());
        s->install(u"epic:Fern"_s, home("/Games"), u"windows"_s, {}, false);
        QTRY_VERIFY_WITH_TIMEOUT(game(lib, "epic:Fern")->installed, 10000);
        QCOMPARE(s->history().first().toMap()[u"id"_s].toString(), u"epic:Fern"_s);

        // The cloud's save is there before the game's very first start, and the new one goes up after it
        inCloud("elsewhere", 5000);
        lib.play(u"epic:Fern"_s);
        QTRY_COMPARE_WITH_TIMEOUT(read(home("/seen")), QByteArray("elsewhere"), 15000);
        QCOMPARE(state()[u"state"_s].toString(), u"synced"_s);
        write(saves + "/slot1"_L1, "played here");
        QTest::qWait(2500);
        lib.stop(u"epic:Fern"_s);
        QTRY_COMPARE_WITH_TIMEOUT(read(cloud + "/slot1"_L1), QByteArray("played here"), 15000);
        QTRY_VERIFY(!state()[u"busy"_s].toBool());

        // Played on both: nothing moves until it's decided, and both kinds of answers do what they say
        inCloud("far ahead", -500);
        put(saves + "/slot1"_L1, "also ahead", -300);
        v->sync(u"epic:Fern"_s);
        QTRY_VERIFY(!v->question().isEmpty());
        QVERIFY(v->question()[u"cloud"_s].toDouble() > v->question()[u"local"_s].toDouble());
        QCOMPARE(read(saves + "/slot1"_L1), QByteArray("also ahead"));
        v->answer({});
        QCOMPARE(state()[u"state"_s].toString(), u"ask"_s);
        QCOMPARE(read(cloud + "/slot1"_L1), QByteArray("far ahead"));
        v->sync(u"epic:Fern"_s);
        QTRY_VERIFY(!v->question().isEmpty());
        v->answer(u"cloud"_s);
        QTRY_COMPARE(state()[u"state"_s].toString(), u"synced"_s);
        QCOMPARE(read(saves + "/slot1"_L1), QByteArray("far ahead"));

        // What was replaced can be put back, and then counts as the newest
        QVariantList copies = v->copies(u"epic:Fern"_s);
        const QString copy = copies.first().toMap()[u"name"_s].toString();
        QCOMPARE(read(home("/.local/share/pelihalli/saves/epic-Fern/") + copy + "/saves/slot1"_L1), QByteArray("also ahead"));
        v->restore(u"epic:Fern"_s, copy);
        QCOMPARE(read(saves + "/slot1"_L1), QByteArray("also ahead"));
        QCOMPARE(v->copies(u"epic:Fern"_s).size(), copies.size() + 1);
        v->restore(u"epic:Fern"_s, u"../../.."_s);

        // A download that breaks off leaves the saves as they were
        inCloud("new", -9000);
        write(prefix + "/.pelihalli-saves"_L1, "{\"saves\":" + QByteArray::number(QFileInfo(saves + "/slot1"_L1).lastModified().toSecsSinceEpoch()) + "}");
        write(config + "/stand-in.json"_L1, R"({"broken":true})");
        failed.clear();
        v->sync(u"epic:Fern"_s);
        QTRY_COMPARE(state()[u"state"_s].toString(), u"failed"_s);
        QCOMPARE(read(saves + "/slot1"_L1), QByteArray("also ahead"));
        QCOMPARE(failed.count(), 1);

        // Without internet the game starts all the same; switched off, nothing is asked at all
        write(config + "/stand-in.json"_L1, R"({"offline":true})");
        QFile::remove(home("/seen"));
        lib.play(u"epic:Fern"_s);
        QTRY_COMPARE_WITH_TIMEOUT(read(home("/seen")), QByteArray("also ahead"), 15000);
        lib.stop(u"epic:Fern"_s);
        QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"epic:Fern"_s), QString(), 9000);
        QTest::qWait(3500);
        QTRY_VERIFY(!state()[u"busy"_s].toBool());
        QFile::remove(config + "/stand-in.json"_L1);
        v->setOn(u"epic:Fern"_s, false);
        v->sync(u"epic:Fern"_s);
        QVERIFY(!state()[u"busy"_s].toBool());
        v->setOn(u"epic:Fern"_s, true);

        // Installed again with old saves around: what was known about them no longer counts
        s->uninstall(u"epic:Fern"_s);
        QTRY_VERIFY(!game(lib, "epic:Fern")->installed);
        QVERIFY(QFile::exists(saves + "/slot1"_L1) && QFile::exists(prefix + "/.pelihalli-saves"_L1));
        s->install(u"epic:Fern"_s, home("/Games"), u"windows"_s, {}, false);
        QTRY_VERIFY_WITH_TIMEOUT(game(lib, "epic:Fern")->installed, 10000);
        QVERIFY(!QFile::exists(prefix + "/.pelihalli-saves"_L1));
        s->uninstall(u"epic:Fern"_s);
        QTRY_VERIFY(!game(lib, "epic:Fern")->installed);
    }

    void achievements()
    {
        QSettings().setValue(u"online"_s, true);
        qputenv("PELIHALLI_ONLINE_API", "http://127.0.0.1:" + QByteArray::number(m_server.serverPort()));
        const QString config = home("/.config/pelihalli/gog"), manifest = config + "/heroic_gogdl/manifests/1001"_L1;
        const QByteArray before = read(manifest);
        Library lib;
        QTRY_VERIFY(lib.ready());
        QVERIFY(lib.stores()->signIn(u"epic"_s, u"0123456789abcdef0123"_s));
        QVERIFY(lib.stores()->signIn(u"gog"_s, u"abcdefgh12345678"_s));
        QTRY_VERIFY(game(lib, "epic:Fern") && !game(lib, "epic:Fern")->absent && game(lib, "gog:1001") && !game(lib, "gog:1001")->absent);
        Achievements &a = *lib.achievements();
        QSignalSpy message(&a, &Achievements::message);
        const auto state = [&a](const char *id) { return a.of(QLatin1String(id))[u"state"_s].toString(); };
        a.open(u"epic:Fern"_s);
        QTRY_COMPARE(state("epic:Fern"), u"ready"_s);
        QVariantMap all = a.of(u"epic:Fern"_s);
        QCOMPARE(all[u"done"_s].toInt(), 1);
        QCOMPARE(all[u"total"_s].toInt(), 3);
        QVariantMap first = all[u"items"_s].toList().first().toMap();
        QCOMPARE(first[u"name"_s].toString(), u"Sprout"_s);
        QCOMPARE(first[u"when"_s].toLongLong(), QDateTime(QDate(2026, 2, 3), QTime(4, 5, 6), QTimeZone::UTC).toSecsSinceEpoch());
        QCOMPARE(first[u"rarity"_s].toDouble(), 12.5);
        QVERIFY(all[u"items"_s].toList().last().toMap()[u"hidden"_s].toBool());
        a.open(u"epic:0a1b2c"_s);
        QTRY_COMPARE(state("epic:0a1b2c"), u"none"_s);

        // GOG: the game's own id and password are with its files, or else with GOG's list of them
        const QByteArray list = R"({"total_count":2,"items":[
            {"achievement_id":"1","achievement_key":"lamp","name":"Lamp lit","description":"Light it","image_url_unlocked":"lit.png","image_url_locked":"dark.png","visible":true,"date_unlocked":"2026-01-02T03:04:05+0000","rarity":40.5},
            {"achievement_id":"2","achievement_key":"dark","name":"In the dark","description":"?","image_url_unlocked":"","image_url_locked":"","visible":false,"date_unlocked":null,"rarity":3}]})";
        m_pages["/gameplay/clients/4711/users/77/achievements"] = list;
        write(manifest, R"({"clientId":"4711","clientSecret":"s3cret"})");
        a.open(u"gog:1001"_s);
        QTRY_COMPARE(state("gog:1001"), u"ready"_s);
        QVERIFY(m_asked.contains("/gameplay/clients/4711/users/77/achievements +game token"));
        QCOMPARE(a.of(u"gog:1001"_s)[u"done"_s].toInt(), 1);
        first = a.of(u"gog:1001"_s)[u"items"_s].toList().first().toMap();
        QCOMPARE(first[u"icon"_s].toString(), u"lit.png"_s);
        QCOMPARE(first[u"when"_s].toLongLong(), QDateTime(QDate(2026, 1, 2), QTime(3, 4, 5), QTimeZone::UTC).toSecsSinceEpoch());

        m_asked.clear();
        write(manifest, "{}");
        const QByteArray at = "http://127.0.0.1:" + QByteArray::number(m_server.serverPort());
        m_pages["/content/products/1001/os/windows/builds?generation=2&_version=2"] = "{\"items\":[{\"build_id\":\"1\",\"link\":\"" + at + "/meta\"}]}";
        m_pages["/meta"] = qCompress(QByteArray(R"({"clientId":"4711","clientSecret":"s3cret"})")).sliced(4);
        // One more, earned just now
        QByteArray more = list;
        m_pages["/gameplay/clients/4711/users/77/achievements"] = more.replace("null", '"' + QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toLatin1().replace("Z", "+0000") + '"');
        a.afterPlay(u"gog:1001"_s);
        QTRY_COMPARE_WITH_TIMEOUT(message.count(), 1, 12000);
        QVERIFY(m_asked.contains("/meta"));
        QCOMPARE(text(message), u"New achievement in Lantern Bay: In the dark"_s);
        // A server that's down doesn't take away what's known
        m_pages.remove("/gameplay/clients/4711/users/77/achievements");
        a.refresh(u"gog:1001"_s);
        QTRY_VERIFY(!a.of(u"gog:1001"_s)[u"busy"_s].toBool());

        write(manifest, before);
        lib.stores()->signOut(u"epic"_s);
        lib.stores()->signOut(u"gog"_s);
        qunsetenv("PELIHALLI_ONLINE_API");
        QSettings().setValue(u"online"_s, false);
    }

    void gogSaves()
    {
        const QString config = home("/.config/pelihalli/gog"), prefix = home("/.local/share/pelihalli/prefixes/gog-1001");
        const QString saves = home("/Games/Lantern Bay/Saves"), other = prefix + "/drive_c/users/steamuser/Saved Games/Lantern"_L1, cloud = config + "/cloud/1001/"_L1;
        QDir(prefix).removeRecursively();
        QDir(config).removeRecursively();
        QDir(home("/Games")).removeRecursively();
        m_pages["/remote/components/galaxy_client/clients/4711?component_version=2.0.45"] = R"({"content":{"Windows":{"cloudStorage":{"enabled":true,"locations":[
            {"name":"saves","location":"<?INSTALL?>\\saves"},{"name":"profile","location":"<?SAVED_GAMES?>/Lantern"}]}}}})";
        auto age = [&](const QString &path, int ago) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadWrite));
            f.setFileTime(QDateTime::currentDateTime().addSecs(-ago), QFileDevice::FileModificationTime);
        };
        auto put = [&](const QString &path, const QByteArray &data, int ago) { write(path, data); age(path, ago); };
        Library lib;
        QTRY_VERIFY(lib.ready());
        Stores *s = lib.stores();
        Saves *v = lib.saves();
        QSignalSpy failed(&lib, &Library::failed);
        auto state = [&] { return v->state(u"gog:1001"_s); };
        auto sync = [&] { v->sync(u"gog:1001"_s); };
        QVERIFY(s->signIn(u"gog"_s, u"abcdefgh12345678"_s));
        QTRY_VERIFY(game(lib, "gog:1001") && !game(lib, "gog:1001")->absent);
        if (game(lib, "gog:1001")->version.size()) { // left from another test
            s->uninstall(u"gog:1001"_s);
            QTRY_VERIFY(s->jobs().isEmpty());
        }
        s->ask(u"gog:1001"_s, u"windows"_s);
        QTRY_COMPARE(s->offer()[u"state"_s].toString(), u"ready"_s);
        s->install(u"gog:1001"_s, home("/Games"), u"windows"_s, u"en-US"_s, false);
        QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty() && game(lib, "gog:1001")->installed, 10000);
        QVERIFY(QDir().mkpath(prefix + "/drive_c/users/steamuser"_L1));

        put(saves + "/a.sav"_L1, "one", 1000);
        sync();
        QTRY_COMPARE_WITH_TIMEOUT(state()[u"state"_s].toString(), u"synced"_s, 15000);
        QCOMPARE(read(cloud + "saves/a.sav"_L1), QByteArray("one"));
        put(cloud + "profile/p.dat"_L1, "from afar", 900); // another place of the same game
        sync();
        QTRY_COMPARE_WITH_TIMEOUT(read(other + "/p.dat"_L1), QByteArray("from afar"), 15000);
        QTRY_VERIFY(!state()[u"busy"_s].toBool());

        // Both sides new, but the same: no question
        put(saves + "/a.sav"_L1, "two", -100);
        put(cloud + "saves/a.sav"_L1, "two", -200);
        sync();
        QTRY_VERIFY(!state()[u"busy"_s].toBool());
        QVERIFY(v->question().isEmpty());
        // Really different: GOG's are fetched to compare, and kept when this computer's win
        put(saves + "/a.sav"_L1, "mine", -400);
        put(cloud + "saves/a.sav"_L1, "theirs", -500);
        sync();
        QTRY_VERIFY(!v->question().isEmpty());
        QVERIFY(v->question()[u"cloud"_s].toDouble() > v->question()[u"local"_s].toDouble());
        QCOMPARE(read(cloud + "saves/a.sav"_L1), QByteArray("theirs"));
        v->answer(u"local"_s);
        QTRY_VERIFY(!state()[u"busy"_s].toBool());
        QCOMPARE(state()[u"state"_s].toString(), u"synced"_s);
        QCOMPARE(read(cloud + "saves/a.sav"_L1), QByteArray("mine"));
        QVariantMap kept;
        for (const QVariant &c : v->copies(u"gog:1001"_s)) // the test is quick enough for several in one second
            if (kept.isEmpty() && c.toMap()[u"cloud"_s].toBool())
                kept = c.toMap();
        QVERIFY(kept[u"cloud"_s].toBool());
        QCOMPARE(read(home("/.local/share/pelihalli/saves/gog-1001/") + kept[u"name"_s].toString() + "/saves/a.sav"_L1), QByteArray("theirs"));

        // A new Windows folder: the game's fresh, empty save mustn't replace the one in the cloud
        QDir(prefix).removeRecursively();
        put(other + "/p.dat"_L1, "level 1", 0);
        sync();
        QTRY_VERIFY(!v->question().isEmpty());
        QCOMPARE(read(cloud + "profile/p.dat"_L1), QByteArray("from afar"));
        v->answer(u"cloud"_s);
        QTRY_VERIFY(!state()[u"busy"_s].toBool());
        QCOMPARE(state()[u"state"_s].toString(), u"synced"_s);
        QCOMPARE(read(other + "/p.dat"_L1), QByteArray("from afar"));

        // Broken off halfway
        put(cloud + "profile/p.dat"_L1, "never arrives", -5000);
        write(config + "/stand-in.json"_L1, R"({"broken":true})");
        failed.clear();
        sync();
        QTRY_COMPARE(state()[u"state"_s].toString(), u"failed"_s);
        QCOMPARE(read(other + "/p.dat"_L1), QByteArray("from afar"));
        QCOMPARE(failed.count(), 1);
        QFile::remove(config + "/stand-in.json"_L1);

        // Saves in the game's own folder are copied before it's uninstalled
        put(saves + "/a.sav"_L1, "last words", 0);
        s->uninstall(u"gog:1001"_s);
        QTRY_VERIFY(s->jobs().isEmpty());
        QVERIFY(!QFile::exists(saves));
        QTest::qWait(1); const QString last = v->copies(u"gog:1001"_s).first().toMap()[u"name"_s].toString();
        QCOMPARE(read(home("/.local/share/pelihalli/saves/gog-1001/") + last + "/saves/a.sav"_L1), QByteArray("last words"));
        s->clearHistory();
        QVERIFY(s->history().isEmpty());
    }

    // The programs come from GitHub, and only with the right checksum
    // What Heroic, Lutris and Bottles have installed, in a home of its own
    void imports()
    {
        const QByteArrayList names{ "HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_STATE_HOME" };
        QByteArrayList before;
        for (const QByteArray &n : names)
            before << qgetenv(n);
        const auto restore = qScopeGuard([&] { for (int i = 0; i < names.size(); ++i) qputenv(names[i], before[i]); });
        const QString h = home("/second");
        for (int i = 0; i < names.size(); ++i)
            qputenv(names[i], (h + QStringList{ QString(), u"/.local/share"_s, u"/.config"_s, u"/.local/state"_s }[i]).toUtf8());
        const QByteArray H = h.toUtf8();
        write(home("/bin/umu-run"), "#!/bin/sh\nprintf '%s\\n' \"$WINEPREFIX|$*\" >> \"$HOME/umu.log\"\nsleep 8\n");

        const QString heroic = h + "/.config/heroic"_L1, fern = h + "/Games/Heroic/FernHollow"_L1, bay = h + "/Games/Heroic/Lantern Bay"_L1;
        write(fern + "/Binaries/Fern.exe"_L1, "MZ");
        write(h + "/pfx/Fern/pfx/drive_c/x"_L1, "");
        const QByteArray list = "{\"Fern\":{\"app_name\":\"Fern\",\"title\":\"Fern Hollow\",\"version\":\"1.0\",\"install_path\":\"" + fern.toUtf8()
            + "\",\"platform\":\"Windows\",\"executable\":\"Binaries/Fern.exe\",\"launch_parameters\":\"\",\"save_path\":\"/theirs\",\"prereq_info\":{\"ids\":[\"x\"],\"name\":\"VC\",\"path\":\"prereq.exe\",\"args\":\"\"}},"
              "\"FernDlc\":{\"app_name\":\"FernDlc\",\"title\":\"More\",\"is_dlc\":true,\"install_path\":\"" + fern.toUtf8() + "\"},"
              "\"Gone\":{\"title\":\"Gone\",\"install_path\":\"/nowhere\"}}";
        const QString theirs = heroic + "/legendaryConfig/legendary/installed.json"_L1;
        write(theirs, list);
        write(heroic + "/legendaryConfig/legendary/manifests/Fern_1.0.manifest"_L1, "m");
        write(heroic + "/GamesConfig/Fern.json"_L1, "{\"Fern\":{\"winePrefix\":\"" + H + "/pfx/Fern\",\"enviromentOptions\":[{\"key\":\"A\",\"value\":\"b c\"}],"
              "\"wrapperOptions\":[{\"exe\":\"wrap\",\"args\":\"-x\"}],\"launcherArgs\":\"-fast\"},\"version\":\"v0\"}");
        write(heroic + "/store/timestamp.json"_L1, R"({"Fern":{"firstPlayed":"2025-01-01T10:00:00.000Z","lastPlayed":"2026-02-03T10:00:00.000Z","totalPlayed":90}})");
        write(bay + "/goggame-1001.info"_L1, R"({"gameId":"1001","rootGameId":"1001","buildId":"4000","languages":["de-DE"],"playTasks":[]})");
        write(heroic + "/gog_store/installed.json"_L1, "{\"installed\":[{\"appName\":\"1001\",\"install_path\":\"" + bay.toUtf8()
              + "\",\"platform\":\"windows\",\"language\":\"de-DE\",\"installedDLCs\":[\"1002\"]}]}");
        write(heroic + "/gogdlConfig/heroic_gogdl/manifests/1001"_L1, "gm");
        write(heroic + "/gogdlConfig/heroic_gogdl/gog-support/1001/a/setup.exe"_L1, "s");
        write(heroic + "/sideload_apps/library.json"_L1, "{\"games\":[{\"app_name\":\"side1\",\"title\":\"Tiny Tool\",\"install\":{\"executable\":\"" + H + "/tiny/tiny.exe\",\"platform\":\"Windows\"}}]}");
        write(h + "/tiny/tiny.exe"_L1, "MZ");

        const QString lutris = h + "/.local/share/lutris"_L1, mill = h + "/lutris/mill"_L1;
        QDir().mkpath(lutris);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, u"make"_s);
            db.setDatabaseName(lutris + "/pga.db"_L1);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec(u"CREATE TABLE games (id INTEGER PRIMARY KEY, name TEXT, slug TEXT, runner TEXT, directory TEXT, installed INTEGER, configpath TEXT, playtime REAL, lastplayed INTEGER)"_s));
            const QString row = u"INSERT INTO games (name, runner, directory, installed, configpath, playtime, lastplayed) VALUES (%1)"_s;
            QVERIFY(q.exec(row.arg("'Old Mill','wine','" + mill + "',1,'mill-1',2.5,1700000000"_L1)));
            QVERIFY(q.exec(row.arg("'Native Thing','linux','" + h + "/native',1,'native-1',NULL,NULL"_L1)));
            QVERIFY(q.exec(row.arg(u"'On Steam','steam','',1,'steam-1',1,1"_s)));
            QVERIFY(q.exec(row.arg(u"'No File','wine','/nowhere',1,'nofile-1',1,1"_s)));
            QVERIFY(q.exec(row.arg(u"'Removed','wine','/nowhere',0,'removed-1',1,1"_s)));
        }
        QSqlDatabase::removeDatabase(u"make"_s);
        const QString root = mill + "/drive_c/GOG Games/Old Mill"_L1;
        write(root + "/bin/mill.exe"_L1, "MZ");
        write(root + "/goggame-1004.info"_L1, R"({"gameId":"1004","rootGameId":"1004","buildId":"7","languages":["en-US"],"playTasks":[]})");
        write(mill + "/system.reg"_L1, "WINE REGISTRY Version 2\n\n#arch=win64\n");
        write(h + "/.config/lutris/games/mill-1.yml"_L1, "game:\n  exe: drive_c/gog games/Old Mill/bin/mill.exe\n  prefix: " + mill.toUtf8() + "\nsystem:\n  env:\n    MILL: '1'\nwine: {}\n");
        write(h + "/native/run.sh"_L1, "#!/bin/sh\n");
        write(lutris + "/games/native-1.yml"_L1, "game:\n  args: -a\n  exe: " + H + "/native/run.sh\n");
        write(h + "/.config/lutris/games/nofile-1.yml"_L1, "game:\n  exe: x.exe\n");

        const QString bottle = h + "/.var/app/com.usebottles.bottles/data/bottles/bottles/Games"_L1;
        write(bottle + "/drive_c/Puzzle/p.exe"_L1, "MZ");
        write(bottle + "/system.reg"_L1, "WINE REGISTRY Version 2\n#arch=win32\n"); // of no use to Proton
        write(bottle + "/bottle.yml"_L1, "Arch: win32\nExternal_Programs:\n  0f1e:\n    arguments: ''\n    executable: p.exe\n    name: Puzzle\n    path: " + bottle.toUtf8() + "/drive_c/Puzzle/p.exe\nName: Games\n");

        // Epic's launcher of 2026: a log, where the last line about an installation counts
        const QString epic = h + "/.var/app/com.epicgames.launcher/data/com.epicgames.eglv2"_L1; // Flathub's
        write(h + "/Games/OrbitCargo/Binaries/Fern.exe"_L1, "MZ");
        write(h + "/Games/OrbitCargo/.egstore/x"_L1, "");
        write(epic + "/compat/compatdata/77aa/pfx/drive_c/x"_L1, "");
        const QByteArray at = "\"dir\":\"" + H + "/Games/OrbitCargo\"";
        write(epic + "/installations.jsonl"_L1, "{\"version\":1,\"writtenAt\":\"2026-12-01T00:00:00Z\",\"entries\":4}\n"
              "{\"installationId\":\"away\",\"complete\":true,\"platform\":\"Windows\",\"artifactId\":\"Away\",\"dir\":\"/run/user/1/doc/ab12/Away\"}\n"
              "{\"installationId\":\"native\",\"complete\":true,\"platform\":\"Linux\",\"artifactId\":\"Native\",\"dir\":\"/nowhere/Penguin\"}\n"
              "{\"installationId\":\"77AA\",\"complete\":false,\"platform\":\"Windows\",\"itemId\":\"i1\",\"artifactId\":\"0a1b2c\"," + at + "}\n"
              "{\"installationId\":\"77AA\",\"complete\":true,\"platform\":\"Windows\",\"itemId\":\"i1\",\"artifactId\":\"0a1b2c\"," + at + "}\n"
              "{\"installationId\":\"dlc\",\"parentInstallationId\":\"77AA\",\"complete\":true,\"platform\":\"Windows\",\"artifactId\":\"dlc\"," + at + "}\n"
              "{\"installationId\":\"half\",\"complete\":false,\"platform\":\"Windows\",\"artifactId\":\"half\"," + at + "}\n"
              "{\"installationId\":\"gone\",\"complete\":true,\"platform\":\"Windows\",\"artifactId\":\"Madcap\"," + at + "}\n"
              "{\"installationId\":\"gone\",\"deleted\":true}\n{\"installationId\":\"cut o");
        write(epic + "/cache/prod/catalog-cache.json"_L1, R"({"items":{"i1":{"item":{"title":"Orbit Cargo"}}}})");

        Library lib;
        QTRY_VERIFY(lib.ready());
        Stores *s = lib.stores();
        QSignalSpy failed(&lib, &Library::failed), message(&lib, &Library::message);
        auto found = [&] {
            QHash<QString, QVariantMap> out;
            for (const QVariant &v : lib.findInstalled())
                out.insert(v.toMap()[u"name"_s].toString(), v.toMap());
            return out;
        };
        auto first = found();
        QCOMPARE(QSet<QString>(first.keyBegin(), first.keyEnd()), QSet<QString>({ u"Fern Hollow"_s, u"Lantern Bay"_s, u"Tiny Tool"_s, u"Old Mill"_s, u"Native Thing"_s, u"Puzzle"_s, u"Orbit Cargo"_s, u"Away"_s, u"Penguin"_s }));
        QVERIFY(first[u"Away"_s][u"lost"_s].toBool() && !first[u"Away"_s][u"problem"_s].toString().isEmpty());
        QVERIFY(!first[u"Penguin"_s][u"lost"_s].toBool());
        QVERIFY(first[u"Penguin"_s][u"problem"_s].toString().contains("Linux"_L1));
        QVERIFY(first[u"Fern Hollow"_s][u"problem"_s].toString().contains("Sign in"_L1));
        QVERIFY(first[u"Tiny Tool"_s][u"problem"_s].toString().isEmpty());
        QVERIFY(!first[u"Puzzle"_s][u"keeps"_s].toBool());

        QVERIFY(s->signIn(u"epic"_s, u"0123456789abcdef0123"_s));
        QVERIFY(s->signIn(u"gog"_s, u"https://embed.gog.com/on_login_success?origin=client&code=abcdefgh12345678"_s));
        QTRY_VERIFY(game(lib, "epic:Fern") && game(lib, "gog:1004") && game(lib, "gog:1001"));
        QTRY_VERIFY(!s->accounts()[u"gog"_s].toMap()[u"listing"_s].toBool() && !s->accounts()[u"epic"_s].toMap()[u"listing"_s].toBool());
        first = found();
        QStringList keys;
        first.remove(u"Away"_s);
        first.remove(u"Penguin"_s);
        for (const QVariantMap &f : std::as_const(first)) {
            QVERIFY2(f[u"problem"_s].toString().isEmpty(), qPrintable(f[u"problem"_s].toString()));
            keys << f[u"key"_s].toString();
        }
        failed.clear();
        lib.importFound(keys);
        QVERIFY2(failed.isEmpty(), qPrintable(text(failed)));
        QCOMPARE(text(message), u"6 games were added"_s);
        QTRY_VERIFY(game(lib, "epic:0a1b2c")->installed); // Legendary looked into the folder
        QTRY_VERIFY(s->jobs().isEmpty());
        QCOMPARE(game(lib, "epic:0a1b2c")->path, h + "/Games/OrbitCargo"_L1);
        QCOMPARE(game(lib, "epic:0a1b2c")->prefix, epic + "/compat/compatdata/77aa/pfx"_L1);
        QCOMPARE(found().size(), 2); // the two that can't be added

        const Game *g = game(lib, "epic:Fern");
        QVERIFY(g->installed);
        QCOMPARE(g->path, fern);
        QCOMPARE(g->prefix, h + "/pfx/Fern/pfx"_L1);
        QCOMPARE(g->options, u"A='b c' wrap -x %command% -fast"_s);
        QCOMPARE(g->playtime, 5400);
        QCOMPARE(g->lastPlayed, QDateTime(QDate(2026, 2, 3), QTime(10, 0), QTimeZone::UTC).toSecsSinceEpoch());
        const QString mine = h + "/.config/pelihalli/epic"_L1;
        const QJsonObject installed = QJsonDocument::fromJson(read(mine + "/installed.json"_L1)).object();
        QCOMPARE(installed.keys(), QStringList({ u"0a1b2c"_s, u"Fern"_s, u"FernDlc"_s }));
        QVERIFY(!installed[u"Fern"_s].toObject().contains("save_path"_L1));
        QVERIFY(QFile::exists(mine + "/manifests/Fern_1.0.manifest"_L1));
        QCOMPARE(read(theirs), list); // Heroic's own files are as they were

        g = game(lib, "gog:1001");
        QCOMPARE(g->path, bay);
        QCOMPARE(g->version, u"4000"_s);
        QCOMPARE(g->prefix, QString()); // Heroic had none for it
        QCOMPARE(detailsOf(*g)[u"language"_s].toString(), u"de-DE"_s);
        QVERIFY(QFile::exists(h + "/.config/pelihalli/gog/heroic_gogdl/manifests/1001"_L1));
        QTRY_VERIFY(QFile::exists(h + "/.local/share/pelihalli/gog/support/1001/a/setup.exe"_L1));
        QTRY_VERIFY(game(lib, "gog:1001")->hasUpdate());

        g = game(lib, "gog:1004"); // Lutris had it as any Windows game
        QCOMPARE(g->path, root);
        QCOMPARE(g->prefix, mill);
        QCOMPARE(g->options, u"MILL=1 %command%"_s);
        QCOMPARE(g->playtime, 9000);
        QVERIFY(QFile::exists(mill + "/.pelihalli-setup-gog-1004"_L1));

        int own = 0;
        for (const Game &o : lib.games()->games()) {
            if (o.source != "own"_L1)
                continue;
            ++own;
            if (o.name == "Native Thing"_L1)
                QCOMPARE(o.options, u"-a"_s);
            QCOMPARE(o.prefix, QString());
        }
        QCOMPARE(own, 3);

        // It starts in the Windows folder it had, which isn't set up a second time
        const QString log = h + "/umu.log"_L1;
        lib.setOptions(u"epic:Fern"_s, u"-fast"_s);
        lib.play(u"epic:Fern"_s);
        QTRY_VERIFY_WITH_TIMEOUT(read(log).contains("Fern.exe"), 9000);
        QVERIFY2(read(log).contains((h + "/pfx/Fern/pfx|").toUtf8()), read(log));
        QVERIFY(!read(log).contains("prereq"));
        lib.stop(u"epic:Fern"_s);
        QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"epic:Fern"_s), QString(), 9000);

        // Uninstalling takes the game, and leaves another launcher's Windows folder alone
        s->uninstall(u"epic:Fern"_s);
        QTRY_VERIFY(!game(lib, "epic:Fern")->installed);
        QVERIFY(QFile::exists(h + "/pfx/Fern/pfx/drive_c/x"_L1));

        // A folder chosen by hand. Without Epic's notes in it, its files are checked.
        write(h + "/Else/Fern/Binaries/Fern.exe"_L1, "MZ");
        failed.clear();
        s->importFolder(u"epic:Fern"_s, h + "/tiny"_L1);
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(!game(lib, "epic:Fern")->installed);
        s->importFolder(u"epic:Fern"_s, h + "/Else/Fern"_L1);
        QTRY_VERIFY(game(lib, "epic:Fern")->installed);
        QTRY_VERIFY(read(mine + "/calls.log"_L1).contains("repair Fern"));
        QTRY_VERIFY(s->jobs().isEmpty());
        QCOMPARE(game(lib, "epic:Fern")->path, h + "/Else/Fern"_L1);

        // The numbers of the last download, for the list of finished ones
        QVERIFY(s->history().first().toMap()[u"size"_s].toDouble() > 1e9);
        const int past = int(s->history().size());
        s->forget(u"epic:Fern"_s);
        QVERIFY(s->history().size() < past);
        s->signOut(u"epic"_s);
        s->signOut(u"gog"_s);
    }

    // Epic's launcher in a sandbox only knows a stand-in for the folder that was picked
    void sandboxedFolders()
    {
        const QByteArrayList names{ "HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_STATE_HOME" };
        QByteArrayList before;
        for (const QByteArray &n : names)
            before << qgetenv(n);
        const auto restore = qScopeGuard([&] { for (int i = 0; i < names.size(); ++i) qputenv(names[i], before[i]); });
        const QString h = home("/fourth");
        for (int i = 0; i < names.size(); ++i)
            qputenv(names[i], (h + QStringList{ QString(), u"/.local/share"_s, u"/.config"_s, u"/.local/state"_s }[i]).toUtf8());

        const QString epic = h + "/.var/app/com.epicgames.launcher/data/com.epicgames.eglv2"_L1;
        auto line = [](const QByteArray &id, const QByteArray &dir) {
            return "{\"installationId\":\"" + id + "\",\"complete\":true,\"platform\":\"Windows\",\"artifactId\":\"" + id + "\",\"dir\":\"" + dir + "\"}\n";
        };
        write(epic + "/installations.jsonl"_L1, line("asked", "/run/flatpak/doc/Plm_1/epic games/Asked") + line("searched", "/run/user/1000/doc/gone/epicgames/Searched")
              + line("lost", "/run/user/1000/doc/gone/epicgames/Lost"));
        write(h + "/Disk/epic games/Asked/a.exe"_L1, "MZ");
        write(h + "/Games/epicgames/Searched/.egstore/searched.manifest"_L1, "");
        write(h + "/Games/epicgames/Lost/x"_L1, ""); // nothing says that this is it

        auto paths = [] {
            QHash<QString, QString> out;
            for (const Importer::Found &f : Importer::find())
                out.insert(f.sourceId, f.lost ? QString() : f.path);
            return out;
        };
        QCOMPARE(paths()[u"searched"_s], h + "/Games/epicgames/Searched"_L1);
        QVERIFY(paths()[u"lost"_s].isEmpty());

        Library lib;
        QTRY_VERIFY(lib.ready());
        for (const QVariant &v : lib.findInstalled())
            if (v.toMap()[u"name"_s] == u"Lost"_s)
                lib.placeFound(v.toMap()[u"key"_s].toString(), h + "/Games/epicgames/Lost/"_L1);
        bool placed = false;
        for (const QVariant &v : lib.findInstalled())
            placed |= v.toMap()[u"path"_s] == h + "/Games/epicgames/Lost"_L1 && !v.toMap()[u"lost"_s].toBool();
        QVERIFY(placed);

        QDBusConnection bus = QDBusConnection::sessionBus();
        Documents documents;
        documents.folder = h + "/Disk/epic games"_L1;
        if (!bus.registerObject(u"/org/freedesktop/portal/documents"_s, &documents, QDBusConnection::ExportAllSlots) || !bus.registerService(u"org.freedesktop.portal.Documents"_s))
            QSKIP("needs a session bus of its own, as from dbus-run-session");
        QCOMPARE(paths()[u"asked"_s], h + "/Disk/epic games/Asked"_L1);
        bus.unregisterService(u"org.freedesktop.portal.Documents"_s);
    }

    // The EA app, Ubisoft Connect and Battle.net, with files as those keep them
    void launchers()
    {
        const QByteArrayList names{ "HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_CACHE_HOME" };
        QByteArrayList before;
        for (const QByteArray &n : names)
            before << qgetenv(n);
        const auto restore = qScopeGuard([&] { for (int i = 0; i < names.size(); ++i) qputenv(names[i], before[i]); qunsetenv("PELIHALLI_LAUNCHERS_API"); });
        const QString h = home("/third");
        for (int i = 0; i < names.size(); ++i)
            qputenv(names[i], (h + QStringList{ QString(), u"/.local/share"_s, u"/.config"_s, u"/.local/state"_s, u"/.cache"_s }[i]).toUtf8());
        QDir().mkpath(h);

        QTcpServer web;
        QVERIFY(web.listen(QHostAddress::LocalHost));
        connect(&web, &QTcpServer::newConnection, &web, [&web] {
            QTcpSocket *s = web.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [s] {
                QByteArray asked = s->property("asked").toByteArray() + s->readAll();
                s->setProperty("asked", asked);
                if (asked.contains("POST /graphql")) {
                    const qsizetype head = asked.indexOf("\r\n\r\n"), size = asked.mid(asked.toLower().indexOf("content-length:") + 15, 8).split('\r').first().trimmed().toInt();
                    if (head < 0 || asked.size() < head + 4 + size)
                        return;
                    const bool known = asked.contains("Bearer QVQ0OjEuMDozLjA6Good.pass-1"), second = asked.contains("\"next\":\"p2\"");
                    const QByteArray body = !known ? "{}" : asked.contains("getEntitlements")
                        ? (second ? R"({"data":{"me":{"ownedGameProducts":{"next":null,"items":[{"originOfferId":"OFR.3","product":{"baseItem":{"gameType":"BASE_GAME"}}}]}}}})"
                                  : R"({"data":{"me":{"ownedGameProducts":{"next":"p2","items":[{"originOfferId":"OFR.1","product":{"baseItem":{"gameType":"BASE_GAME"}}},{"originOfferId":"OFR.2","product":{"baseItem":{"gameType":"DLC"}}},{"originOfferId":"OFR.4","product":null}]}}}})")
                        : R"({"data":{"legacyOffers":[{"offerId":"OFR.1","contentId":"1002"},{"offerId":"OFR.3","contentId":"77"},null],"gameProducts":{"items":[{"originOfferId":"OFR.1","baseItem":{"title":"Star Harbour Deluxe","packArt":{"largestImage":{"path":"https://x/s.jpg"}}}},{"originOfferId":"OFR.3","baseItem":{"title":"Tin Soldiers™","packArt":{"largestImage":{"path":"https://x/t.jpg"}},"keyArt":null}}]}}})";
                    s->write((known ? "HTTP/1.1 200 OK" : "HTTP/1.1 401 No") + QByteArray("\r\nConnection: close\r\nContent-Length: ") + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    s->disconnectFromHost();
                    return;
                }
                const QByteArray body = asked.contains("GET /battlenet") ? "<html>Sign in to this network" : "MZ installer";
                s->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->disconnectFromHost();
            });
        });
        qputenv("PELIHALLI_LAUNCHERS_API", "http:/""/127.0.0.1:" + QByteArray::number(web.serverPort()));

        // EA's installer leaves its program in a folder named after the version. Told to start a game, it
        // stays open and the game runs beside it, under its Windows name. That's a shell, as NixOS' sleep goes
        // by the name it's called with, and there's no such program in it.
        write(home("/bin/umu-run"), "#!" + QStandardPaths::findExecutable(u"bash"_s).toUtf8() + R"(
echo "$PROTON_VERB|$PROTONPATH|$WINEPREFIX|$*" >> "$HOME/umu.log"
case "$*" in
*EAappInstaller.exe*) d="$WINEPREFIX/drive_c/Program Files/Electronic Arts/EA Desktop/13.5/EA Desktop"; mkdir -p "$d"; touch "$d/EALauncher.exe"; exit;;
*launch*) (unset PELIHALLI_SESSION; exec -a 'C:\Program Files\EA Games\Star Harbour\bin\Star.exe' "$BASH" -c 'sleep 60; :') & ;;
esac
sleep 60
)");
        Library lib;
        QTRY_VERIFY(lib.ready());
        QSignalSpy failed(&lib, &Library::failed);
        auto state = [&](const QString &l) { return lib.launchers()->list()[l].toMap()[u"state"_s].toString(); };
        QCOMPARE(state(u"ea"_s), u"none"_s);

        lib.launchers()->setUp(u"battlenet"_s); // not an installer
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(state(u"battlenet"_s), u"none"_s);
        QVERIFY(!QFile::exists(h + "/umu.log"_L1));

        lib.launchers()->setUp(u"ea"_s);
        QTRY_COMPARE_WITH_TIMEOUT(state(u"ea"_s), u"ready"_s, 9000);
        const QString ea = h + "/.local/share/pelihalli/prefixes/ea-launcher"_L1;
        QTRY_VERIFY(read(h + "/umu.log"_L1).contains("EALauncher.exe")); // opened to sign in
        QVERIFY2(read(h + "/umu.log"_L1).startsWith("|GE-Proton|" + ea.toUtf8() + "|" + h.toUtf8() + "/.cache/pelihalli/installers/EAappInstaller.exe EAX_LAUNCH_CLIENT=0"), read(h + "/umu.log"_L1));
        QCOMPARE(game(lib, "ea:launcher")->kind, u"tool"_s);
        QTRY_COMPARE(lib.games()->state(u"ea:launcher"_s), u"running"_s);

        // A game installed in its window
        const QString star = ea + "/drive_c/Program Files/EA Games/Star Harbour"_L1;
        write(star + "/__Installer/installerdata.xml"_L1, R"(<?xml version="1.0" encoding="utf-8"?><DiPManifest version="4.0"><gameTitles><gameTitle locale="de_DE">Sternenhafen</gameTitle><gameTitle locale="en_US">Star Harbour™</gameTitle></gameTitles><contentIDs><contentID>1001</contentID><contentID>1002</contentID></contentIDs></DiPManifest>)");
        write(star + "/bin/Star.exe"_L1, "MZ");
        lib.rescan();
        QTRY_VERIFY(game(lib, "ea:1001"));
        const Game *g = game(lib, "ea:1001");
        QCOMPARE(g->name, u"Star Harbour"_s);
        QVERIFY(g->installed);
        QVERIFY(lib.hasSource(u"ea"_s));
        QCOMPARE(lib.play(u"ea:1001"_s), QString());
        QCOMPARE(lib.games()->state(u"ea:1001"_s), u"starting"_s);
        QTRY_VERIFY(read(h + "/umu.log"_L1).contains("runinprefix|GE-Proton|" + ea.toUtf8() + "|"));
        QVERIFY(read(h + "/umu.log"_L1).contains("EALauncher.exe origin2:/""/game/launch?offerIds=1001,1002&autoDownload=1"));
        QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"ea:1001"_s), u"running"_s, 9000);
        QTRY_VERIFY_WITH_TIMEOUT(game(lib, "ea:1001")->playtime > 0, 9000);
        lib.stop(u"ea:1001"_s);
        QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"ea:1001"_s), QString(), 9000);
        QCOMPARE(lib.games()->state(u"ea:launcher"_s), u"running"_s); // that one stays
        lib.stop(u"ea:launcher"_s);
        QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"ea:launcher"_s), QString(), 9000);

        // The games you own at EA
        QVERIFY(!lib.launchers()->takeList(u"ea"_s, u"{\"error\":\"login_required\"}"_s));
        failed.clear();
        QVERIFY(lib.launchers()->takeList(u"ea"_s, u"{\"access_token\":\"QVQ0OjEuMDozLjA6Old.pass-1\",\"expires_in\":\"14399\"}"_s));
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(!lib.launchers()->takeList(u"ea"_s, QString()));
        QVERIFY(lib.launchers()->takeList(u"ea"_s, u"access_token\t\"QVQ0OjEuMDozLjA6Good.pass-1\"\ntoken_type\t\"Bearer\""_s)); // as Firefox shows it
        QTRY_VERIFY(game(lib, "ea:77"));
        g = game(lib, "ea:77");
        QCOMPARE(g->name, u"Tin Soldiers"_s);
        QVERIFY(!g->installed && !g->absent);
        QCOMPARE(detailsOf(*g)[u"cover"_s].toString(), u"https:/""/x/t.jpg"_s);
        QCOMPARE(Launchers::arguments(*g, true), QStringList{ u"origin2:/""/game/launch?offerIds=77&autoDownload=1"_s });
        QVERIFY(!game(lib, "ea:1002")); // that's the installed one, by its second number
        QVERIFY(game(lib, "ea:1001")->installed);
        for (const QString &f : { h + "/.local/share/pelihalli/launchers/ea.json"_L1, h + "/.config/pelihalli/pelihalli.conf"_L1 })
            QVERIFY(!read(f).contains("Good.pass"));

        // Its Proton is the launcher's
        lib.setProton(u"ea:1001"_s, u"UMU-Proton"_s);
        QCOMPARE(game(lib, "ea:launcher")->proton, u"UMU-Proton"_s);
        QCOMPARE(lib.get(u"ea:1001"_s)[u"proton"_s].toString(), u"UMU-Proton"_s);

        // Ubisoft Connect from Bottles
        auto number = [](quint64 v) { QByteArray out; do { out += char((v & 0x7f) | (v > 0x7f ? 0x80 : 0)); v >>= 7; } while (v); return out; };
        auto num = [&](int field, quint64 v) { return number(quint64(field) << 3) + number(v); };
        auto bytes = [&](int field, const QByteArray &b) { return number(quint64(field) << 3 | 2) + number(quint64(b.size())) + b; };
        const QString bottle = h + "/.local/share/bottles/bottles/Ubi"_L1, connectFolder = bottle + "/drive_c/Program Files (x86)/Ubisoft/Ubisoft Game Launcher"_L1;
        write(connectFolder + "/UbisoftConnect.exe"_L1, "MZ");
        write(bottle + "/bottle.yml"_L1, "Arch: win64\nExternal_Programs:\n  a:\n    executable: UbisoftConnect.exe\n    name: Ubi\n    path: " + (connectFolder + "/UbisoftConnect.exe"_L1).toUtf8() + "\n");
        write(connectFolder + "/games/Ember Isles/Ember.exe"_L1, "MZ");
        write(bottle + "/system.reg"_L1, "WINE REGISTRY Version 2\n#arch=win64\n\n[Software\\\\Wow6432Node\\\\Ubisoft\\\\Launcher\\\\Installs\\\\720] 1700000000\n#time=1\n"
              "\"InstallDir\"=\"C:/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/ember isles/\"\n\n[Software\\\\Other] 1\n\"Path\"=\"C:\\\\x\"\n");
        auto config = [&](quint64 id, const QByteArray &yaml) { return bytes(1, num(1, id) + num(2, id) + bytes(3, yaml)); };
        write(connectFolder + "/cache/configuration/configurations"_L1,
              config(720, "version: 2.0\nroot:\n  name: l1\n  start_game:\n    online: x\nlocalizations:\n  default:\n    l1: \"Ember Isles\"\n")
              + config(300, "root:\n  name: 'Salt''s Edge'\n  start_game:\n    online: x\n")
              + config(301, "root:\n  name: Salt Edge Season Pass\n  is_dlc: yes\n  start_game:\n    x: y\n")
              + config(302, "root:\n  name: Not Yours\n  start_game:\n    x: y\n")
              + config(70000, "root:\n  name: On Steam\n  start_game:\n    steam:\n      steam_app_id: 1\n"));
        write(connectFolder + "/cache/ownership/some-id"_L1, QByteArray(0x108, 'x') + bytes(1, num(1, 720)) + bytes(1, num(1, 300) + num(2, 300)) + bytes(1, num(1, 301)) + bytes(1, num(1, 70000)));

        // Battle.net in Steam's folder for a non-Steam game
        const QString steam = h + "/.local/share/Steam"_L1, bnet = steam + "/steamapps/compatdata/3000000000/pfx"_L1;
        write(steam + "/steamapps/libraryfolders.vdf"_L1, "\"libraryfolders\"\n{\n}\n");
        write(steam + "/config/loginusers.vdf"_L1, "\"users\"\n{\n}\n");
        write(bnet + "/drive_c/Program Files (x86)/Battle.net/Battle.net.exe"_L1, "MZ");
        write(steam + "/steamapps/compatdata/400/pfx/drive_c/Program Files (x86)/Battle.net/Battle.net.exe"_L1, "MZ"); // belongs to a Steam game
        write(bnet + "/drive_c/Program Files (x86)/World of Warcraft/_retail_/Wow.exe"_L1, "MZ");
        auto product = [&](const QByteArray &code, const QByteArray &path, bool done) {
            return bytes(1, bytes(1, code + "_uid") + bytes(2, code) + bytes(3, bytes(1, path) + bytes(2, "eu")) + bytes(4, bytes(1, num(1, done) + num(2, done) + bytes(7, "11.0"))));
        };
        write(bnet + "/drive_c/ProgramData/Battle.net/Agent/product.db"_L1, product("agent", "C:/ProgramData/Battle.net/Agent", true)
              + product("wow", "C:/Program Files (x86)/World of Warcraft", true) + product("fenris", "C:/Program Files (x86)/Diablo IV", false));

        QStringList keys;
        for (const QVariant &v : lib.findInstalled()) {
            QVERIFY2(v.toMap()[u"problem"_s].toString().isEmpty(), qPrintable(v.toMap()[u"problem"_s].toString()));
            keys << v.toMap()[u"key"_s].toString();
        }
        QCOMPARE(keys.size(), 2);
        lib.importFound(keys);
        QTRY_VERIFY(game(lib, "ubisoft:720") && game(lib, "battlenet:wow"));
        g = game(lib, "ubisoft:720");
        QCOMPARE(g->name, u"Ember Isles"_s);
        QCOMPARE(g->path, connectFolder + "/games/Ember Isles"_L1);
        QCOMPARE(g->prefix, bottle);
        QCOMPARE(game(lib, "ubisoft:300")->name, u"Salt's Edge"_s); // owned, not installed
        QVERIFY(!game(lib, "ubisoft:300")->installed);
        for (const char *no : { "ubisoft:301", "ubisoft:302", "ubisoft:70000", "battlenet:fenris", "battlenet:agent" })
            QVERIFY2(!game(lib, no), no);
        g = game(lib, "battlenet:wow");
        QCOMPARE(g->name, u"World of Warcraft"_s);
        QCOMPARE(g->path, bnet + "/drive_c/Program Files (x86)/World of Warcraft/_retail_"_L1);
        QCOMPARE(Launchers::arguments(*g, false), QStringList{ u"--exec=launch WoW"_s });
        QCOMPARE(lib.launchers()->list()[u"ubisoft"_s].toMap()[u"own"_s].toBool(), false);
        QCOMPARE(lib.launchers()->list()[u"ea"_s].toMap()[u"own"_s].toBool(), true);

        // The games you own at Battle.net: the number is the code, so ones it doesn't know work as well
        QVERIFY(!lib.launchers()->takeList(u"battlenet"_s, u"<html>Log in"_s));
        QVERIFY(lib.launchers()->takeList(u"battlenet"_s, uR"({"gameAccounts":[{"titleId":5730135,"localizedGameName":"World of Warcraft®"},{"titleId":5730135,"localizedGameName":"World of Warcraft®"},{"titleId":4613486,"localizedGameName":"Diablo IV"},{"titleId":1514882113,"localizedGameName":"Something New™"},{"titleId":3,"localizedGameName":"?"}]})"_s));
        QTRY_VERIFY(game(lib, "battlenet:fenris") && !game(lib, "battlenet:fenris")->absent);
        QVERIFY(game(lib, "battlenet:wow")->installed);
        QCOMPARE(Launchers::arguments(*game(lib, "battlenet:fenris"), true), QStringList{ u"--exec=install Fen"_s });
        QCOMPARE(game(lib, "battlenet:zkda")->name, u"Something New"_s);
        QCOMPARE(Launchers::arguments(*game(lib, "battlenet:zkda"), true), QStringList{ u"--exec=install ZKDA"_s });
        QVERIFY(lib.launchers()->takeList(u"battlenet"_s, u"gameAccounts\t\n0\t\ntitleId\t17459\nlocalizedGameName\t\"Diablo III\"\n1\t\ntitleId\t21298\nlocalizedGameName\t\"StarCraft II\"\n"_s));
        QTRY_VERIFY(game(lib, "battlenet:d3") && game(lib, "battlenet:s2") && game(lib, "battlenet:zkda")->absent);

        // Installing opens the launcher's own window for it
        QCOMPARE(lib.play(u"ubisoft:300"_s), QString());
        QTRY_VERIFY(read(h + "/umu.log"_L1).contains("UbisoftConnect.exe uplay:/""/install/300"));
        QCOMPARE(lib.games()->state(u"ubisoft:300"_s), QString());
        lib.stop(u"ubisoft:launcher"_s);
        QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"ubisoft:launcher"_s), QString(), 9000);

        // Removing one that another program set up leaves everything where it is, ours is deleted
        lib.removeLauncher(u"ubisoft"_s, true);
        QCOMPARE(state(u"ubisoft"_s), u"none"_s);
        QVERIFY(!lib.hasSource(u"ubisoft"_s));
        QTest::qWait(200);
        QVERIFY(QFile::exists(connectFolder + "/UbisoftConnect.exe"_L1));
        lib.removeLauncher(u"ea"_s, true);
        QTRY_VERIFY(!QFile::exists(ea));
        QVERIFY(!QFile::exists(h + "/.local/share/pelihalli/launchers/ea.json"_L1));
        QVERIFY(game(lib, "ea:77")->absent);
        QVERIFY(game(lib, "ea:1001")->playtime > 0); // for when it's back
    }

    // Files of the launchers that are cut off or something else entirely
    void launchersOddFiles()
    {
        QTemporaryDir dir;
        const QString p = dir.path(), bnet = p + "/drive_c/ProgramData/Battle.net/Agent/product.db"_L1,
                      ubi = p + "/drive_c/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/cache/"_L1;
        for (const QByteArray &data : { QByteArray(), QByteArray("\x0a"), QByteArray("\x0a\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff"), QByteArray(5000, '\x0a'), QByteArray(300, '\xff'), QByteArray("\x0a\x05\x12", 3) }) {
            write(bnet, data);
            write(ubi + "configuration/configurations"_L1, data);
            write(ubi + "ownership/x"_L1, data);
            write(p + "/system.reg"_L1, "[" + data + "\n\"InstallDir\"=\"" + data + "\n");
            write(p + "/drive_c/Program Files/EA Games/X/__Installer/installerdata.xml"_L1, data);
            for (const QString &l : Launchers::ids())
                QVERIFY(Launchers::games(l, p).isEmpty());
        }
        QCOMPARE(Launchers::localPath(p, u"D:\\Games"_s), QString()); // no such drive
        QCOMPARE(Launchers::localPath(p, u"nonsense"_s), QString());
        QCOMPARE(Launchers::localPath(p, u"C:\\Nowhere\\"_s), p + "/drive_c/Nowhere"_L1);
    }

    void galaxy();
    void directParts();
    void itch();
    void humble();
    void fetchesPrograms()
    {
        if (QStandardPaths::findExecutable(u"python3"_s).isEmpty())
            QSKIP("needs python3");
        qunsetenv("PELIHALLI_TOOLS");
        QFile f(QLatin1String(STAND_INS) + "/legendary"_L1);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray program = f.readAll(), sum = QCryptographicHash::hash(program, QCryptographicHash::Sha256).toHex();
        const QByteArray at = qgetenv("PELIHALLI_STORES_API"), page = "/github/repos/legendary-gl/legendary/releases/tags/0.21.1";
        auto release = [&](const QByteArray &digest) {
            QByteArray list;
            for (const char *file : { "legendary_linux_x64", "legendary_linux_arm64" })
                list += QByteArray(list.isEmpty() ? "" : ",") + "{\"name\":\"" + file + "\",\"browser_download_url\":\"" + at + "/file\",\"digest\":\"" + digest + "\"}";
            return "{\"assets\":[" + list + "]}";
        };
        m_pages["/file"] = program;
        const QString path = home("/.local/share/pelihalli/tools/legendary-0.21.1");
        Library lib;
        // GOG may still be signed in from another test, and says at any time that its program can't be had
        QStringList failed;
        connect(&lib, &Library::failed, &lib, [&](const QString &text) { if (!text.startsWith("gogdl"_L1)) failed << text; });
        const QString code = u"0123456789abcdef0123"_s;
        lib.stores()->signIn(u"epic"_s, code); // GitHub is away
        QTRY_VERIFY(!failed.isEmpty() && !lib.stores()->accounts()[u"epic"_s].toMap()[u"state"_s].toString().startsWith("work"_L1));
        failed.clear();
        m_pages[page] = release("sha256:" + QByteArray(64, '0'));
        QVERIFY(lib.stores()->signIn(u"epic"_s, code));
        QTRY_VERIFY(!failed.isEmpty() && !lib.stores()->accounts()[u"epic"_s].toMap()[u"state"_s].toString().startsWith("work"_L1));
        QVERIFY(failed.first().contains("checksum"_L1));
        QVERIFY(!QFile::exists(path));
        failed.clear();
        m_pages[page] = release("sha256:" + sum);
        write(home("/.local/share/pelihalli/tools/legendary-0.1"), "old");
        QVERIFY(lib.stores()->signIn(u"epic"_s, code));
        QTRY_COMPARE(lib.stores()->accounts()[u"epic"_s].toMap()[u"state"_s].toString(), u"in"_s);
        QVERIFY2(failed.isEmpty(), qPrintable(failed.join(u' ')));
        QVERIFY(QFileInfo(path).isExecutable());
        QVERIFY(!QFile::exists(home("/.local/share/pelihalli/tools/legendary-0.1")));
    }
};

#ifndef Q_MOC_RUN // which stumbles over some of the pages in here
void TestStores::directParts()
{
    // Only what can be a key or a session gets sent anywhere
    QCOMPARE(Direct::secretIn(u"itch"_s, u"  \"AbCdEf0123456789abcdefXYZ\" "_s), u"AbCdEf0123456789abcdefXYZ"_s);
    QVERIFY(Direct::secretIn(u"itch"_s, u"my password is long enough"_s).isEmpty());
    QCOMPARE(Direct::secretIn(u"humble"_s, u"curl 'https://www.humblebundle.com/home/library' -H 'Cookie: csrf=1; ory_session_sad9=MTc2Nzg5fERYOEVBUW|x==; other=2'"_s), u"ory_session_sad9=MTc2Nzg5fERYOEVBUW|x=="_s);
    QVERIFY(Direct::secretIn(u"humble"_s, u"MTc2Nzg5fERYOEVBUWMTc2Nzg5fERYOEVBUW"_s).isEmpty());
    QVERIFY(Stores::codeIn(u"itch"_s, u"AbCdEf0123456789abcdefXYZ"_s, true).isEmpty()); // never picked up by itself

    const QByteArray uploads = R"({"uploads":[
        {"id":1,"filename":"game-win-32.zip","size":10,"traits":["p_windows"],"type":"default","md5_hash":"AA"},
        {"id":2,"filename":"game-win-64.zip","size":12,"traits":["p_windows"],"type":"default","updated_at":"2026-01-02"},
        {"id":3,"filename":"game-linux.zip","traits":["p_linux"],"type":"default","build_id":77},
        {"id":4,"filename":"ost.zip","traits":["p_windows"],"type":"soundtrack"},
        {"id":5,"filename":"demo-win64.zip","traits":["p_windows","demo"],"type":"default"},
        {"id":6,"filename":"game-win64.zip","traits":["p_windows"],"type":"default","storage":"external"}]})";
    const QList<Direct::File> w = Direct::parseUploads(uploads, u"windows"_s), l = Direct::parseUploads(uploads, u"linux"_s);
    QCOMPARE(w.size(), 3);
    QCOMPARE(w[0].id, u"2"_s);
    QCOMPARE(w[2].id, u"5"_s);
    QCOMPARE(w[1].version, u"aa"_s);
    QCOMPARE(l.size(), 1);
    QCOMPARE(l[0].version, u"b77"_s);
    QCOMPARE(Direct::same(w, u"5"_s).id, u"5"_s);
    QCOMPARE(Direct::same(w, u"gone"_s).id, u"2"_s);
    // Nothing said about the system: the name tells
    const QByteArray untold = R"({"uploads":[{"id":1,"filename":"Thing_Mac.zip","traits":[]},{"id":2,"filename":"Thing_Windows.zip","traits":[]},{"id":3,"filename":"Thing.x86_64","traits":[]}]})";
    QCOMPARE(Direct::parseUploads(untold, u"windows"_s).value(0).id, u"2"_s);
    QCOMPARE(Direct::parseUploads(untold, u"windows"_s).size(), 1);
    QCOMPARE(Direct::parseUploads(untold, u"linux"_s).value(0).id, u"3"_s);

    QCOMPARE(Direct::bundleOf(humblePage(R"({"userLibraryItem":{"title":"$undefined","n":"\"ö]"}})")).value(u"n"_s).toString(), u"\"ö]"_s);
    QVERIFY(Direct::bundleOf("<html>self.__next_f.push([1,\"abc").isEmpty());
    QVERIFY(Direct::rowsOf("1:Tffffffffffffffff,x\n2:T-5,x\n3:T9,").isEmpty());

    // What to start
    const QString at = home("/what");
    write(at + "/Moss Garden.x86_64"_L1, program());
    write(at + "/Moss Garden.x86"_L1, program(3));
    write(at + "/UnityPlayer.so"_L1, program());
    write(at + "/Moss Garden_Data/tool"_L1, program());
    write(at + "/arm"_L1, program(char(183)));
    write(at + "/readme.txt"_L1, "hello");
    write(at + "/windows/UnityCrashHandler64.exe"_L1, "MZ");
    write(at + "/windows/moss.exe"_L1, "MZ");
    write(at + "/windows/setup.exe"_L1, "MZ");
    QCOMPARE(Direct::programs(at, false, u"Moss Garden"_s), QStringList({ at + "/Moss Garden.x86_64"_L1, at + "/Moss Garden.x86"_L1 }));
    QCOMPARE(Direct::programs(at, true, u"Moss Garden"_s), QStringList(at + "/windows/moss.exe"_L1));
    write(at + "/.itch.toml"_L1, "[[actions]]\nname = \"play\"\npath = \"Moss Garden.x86\"\n");
    QCOMPARE(Direct::programs(at, false, u"Moss Garden"_s).first(), at + "/Moss Garden.x86"_L1);
    write(at + "/a.exe"_L1, "MZ .... Inno Setup Setup Data");
    QCOMPARE(Direct::installerCommand(at + "/a.exe"_L1, u"/x y"_s).last(), u"/DIR=Z:\\x y"_s);
    QCOMPARE(Direct::installerIn(at), at + "/a.exe"_L1);
    write(home("/parts/dotNetFx40_setup.exe"), "MZ");
    QVERIFY(Direct::installerIn(home("/parts")).isEmpty());
    write(at + "/b.exe"_L1, "MZ .... NullsoftInst");
    QCOMPARE(Direct::installerCommand(at + "/b.exe"_L1, u"/x y"_s), QStringList({ at + "/b.exe"_L1, u"/S"_s, u"/D=Z:\\x y"_s }));

    // A link in an archive can't lead what comes after it somewhere else
    QVERIFY(QDir().mkpath(home("/outside")));
    QDir().mkpath(home("/linked/.pelihalli-new/save"));
    QFile::link(home("/outside"), home("/linked/save"));
    write(home("/linked/.pelihalli-new/save/x"), "x");
    write(home("/linked/.pelihalli-new/y"), "y");
    QVERIFY(Direct::put(home("/linked/.pelihalli-new"), home("/linked")));
    QVERIFY(QFile::exists(home("/linked/save/x")) && !QFile::exists(home("/outside/x")));
}

void TestStores::itch()
{
    const QByteArray at = qgetenv("PELIHALLI_STORES_API");
    m_pages["/itch/profile"] = R"({"user":{"id":5,"username":"mossy","display_name":"Mossy"}})";
    m_pages["/itch/profile/owned-keys?page=1"] = R"({"owned_keys":[{"id":900,"game_id":11,"game":{"id":11,"title":"Moss Garden","classification":"game","traits":["p_linux","p_windows","can_be_bought"],"min_price":500,"short_text":"Grow it."}},
        {"id":901,"game":{"id":12,"title":"Tile Pack","classification":"assets","traits":[]}},{"id":902,"game":{"id":13,"title":"Browser Thing","classification":"game","type":"html","traits":[]}}]})";
    m_pages["/itch/profile/owned-keys?page=2"] = R"({"owned_keys":{}})";
    m_pages["/itch/profile/collections"] = R"({"collections":[{"id":7,"title":"Free"}]})";
    m_pages["/itch/collections/7/collection-games?page=1"] = R"({"collection_games":[{"game":{"id":21,"title":"Free Frog","classification":"game","min_price":0,"traits":["p_windows"]}},
        {"game":{"id":22,"title":"Wanted","classification":"game","min_price":300,"traits":["p_windows"]}}]})";
    m_pages["/itch/collections/7/collection-games?page=2"] = R"({"collection_games":[]})";
    const QByteArray big(300000, 'g');
    QByteArray noise(400000, '\0');
    for (qsizetype i = 0; i < noise.size(); ++i)
        noise[i] = char((i * 7919 + i / 251 * 31) ^ (i >> 7)); // doesn't get small
    const QByteArray one = packed({ { u"moss-1.0/Moss Garden.x86_64"_s, "#!/bin/sh\nprintf '%s' \"$PWD\" > \"$HOME/moss.log\"\n" }, { u"moss-1.0/data/old.pak"_s, big }, { u"moss-1.0/data/both.pak"_s, noise } });
    const QByteArray two = packed({ { u"moss-1.1/Moss Garden.x86_64"_s, "#!/bin/sh\n" }, { u"moss-1.1/data/both.pak"_s, "new" } });
    QVERIFY(!one.isEmpty() && !two.isEmpty());
    const auto uploads = [](const QByteArray &hash, qsizetype size) {
        return R"({"uploads":[{"id":501,"filename":"moss-linux.zip","type":"default","traits":["p_linux"],"md5_hash":")" + hash + R"(","size":)" + QByteArray::number(size) + "}]}";
    };
    m_pages["/itch/games/11/uploads?download_key_id=900"] = uploads(md5(one), one.size());
    m_moved["/itch/uploads/501/download?download_key_id=900"] = at + "/files/moss?sig=1";
    m_pages["/files/moss?sig=1"] = one;

    Library lib;
    QTRY_VERIFY(lib.ready());
    Stores *s = lib.stores();
    QSignalSpy failed(&lib, &Library::failed);
    QVERIFY(!s->signIn(u"itch"_s, u"not a key"_s));
    const QString key = u"KeyOfMossy0123456789abcdef"_s;
    QVERIFY(s->signIn(u"itch"_s, key));
    QTRY_VERIFY(game(lib, "itch:11") && game(lib, "itch:21"));
    QVERIFY(!game(lib, "itch:12") && !game(lib, "itch:13") && !game(lib, "itch:22"));
    QCOMPARE(s->accounts()[u"itch"_s].toMap()[u"name"_s].toString(), u"Mossy"_s);
    QVERIFY(m_last["/itch/profile"].contains("Bearer " + key.toLatin1()));
    const QString session = home("/.config/pelihalli/itch/session.json");
    QVERIFY(!(QFile::permissions(session) & (QFile::ReadGroup | QFile::ReadOther)));

    s->ask(u"itch:11"_s, u"linux"_s);
    QTRY_COMPARE(s->offer()[u"state"_s].toString(), u"ready"_s);
    QCOMPARE(s->offer()[u"download"_s].toDouble(), double(one.size()));
    QCOMPARE(s->offer()[u"folder"_s].toString(), u"Moss Garden"_s);
    m_cut = 100000; // the connection breaks once
    s->install(u"itch:11"_s, home("/Games"), u"linux"_s, s->offer()[u"language"_s].toString(), false);
    QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 15000);
    QVERIFY2(failed.isEmpty(), qPrintable(text(failed)));
    QVERIFY(m_last["/files/moss?sig=1"].contains("Range: bytes=")); // it went on from there
    QVERIFY(!m_last["/files/moss?sig=1"].contains(key.toLatin1())); // and the key stayed with the store
    const QString folder = home("/Games/Moss Garden");
    QVERIFY(game(lib, "itch:11")->installed);
    QCOMPARE(game(lib, "itch:11")->path, folder);
    QCOMPARE(read(folder + "/data/both.pak"_L1), noise);
    QCOMPARE(QDir(folder).entryList({ u".pelihalli-*"_s }, QDir::AllEntries | QDir::Hidden), QStringList(u".pelihalli-files.json"_s));
    QCOMPARE(s->programs(u"itch:11"_s).size(), 1);
    lib.play(u"itch:11"_s);
    QTRY_COMPARE_WITH_TIMEOUT(QString::fromUtf8(read(home("/moss.log"))), folder, 10000);
    QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"itch:11"_s), QString(), 10000);
    failed.clear(); // it closed right away, which it says

    // An update takes out what's gone and leaves what the game wrote
    write(folder + "/data/save.dat"_L1, "mine");
    m_pages["/itch/games/11/uploads?download_key_id=900"] = uploads(md5(two), two.size());
    m_pages["/files/moss?sig=1"] = two;
    s->refresh(u"itch"_s, true);
    QTRY_VERIFY(lib.get(u"itch:11"_s)[u"update"_s].toBool());
    s->update(u"itch:11"_s);
    QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
    QVERIFY2(failed.isEmpty(), qPrintable(text(failed)));
    QVERIFY(!lib.get(u"itch:11"_s)[u"update"_s].toBool());
    QVERIFY(!QFile::exists(folder + "/data/old.pak"_L1));
    QCOMPARE(read(folder + "/data/both.pak"_L1), "new");
    QCOMPARE(read(folder + "/data/save.dat"_L1), "mine");

    // Damaged: nothing is put in place
    m_pages["/itch/games/11/uploads?download_key_id=900"] = uploads(QByteArray(32, 'a'), one.size());
    m_pages["/files/moss?sig=1"] = one;
    s->repair(u"itch:11"_s);
    QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
    QCOMPARE(failed.count(), 1);
    QCOMPARE(read(folder + "/data/both.pak"_L1), "new");

    s->uninstall(u"itch:11"_s);
    QTRY_VERIFY(s->jobs().isEmpty());
    QVERIFY(!game(lib, "itch:11")->installed && !QFile::exists(folder));

    // Stopped before anything came: as if it was never begun
    s->ask(u"itch:11"_s, u"linux"_s);
    QTRY_COMPARE(s->offer()[u"state"_s].toString(), u"ready"_s);
    s->install(u"itch:11"_s, home("/Games"), u"linux"_s, {}, false);
    QCOMPARE(step(lib, "itch:11"), u"preparing"_s);
    s->cancel(u"itch:11"_s);
    QVERIFY(s->jobs().isEmpty() && game(lib, "itch:11")->path.isEmpty() && !QFile::exists(folder));

    // Paused before it begins, and from then on
    lib.pace()->pause();
    s->install(u"itch:11"_s, home("/Games"), u"linux"_s, {}, false);
    QCOMPARE(step(lib, "itch:11"), u"paused"_s);
    m_pages["/itch/games/11/uploads?download_key_id=900"] = uploads(md5(one), one.size());
    QSettings().setValue(u"downloadLimit"_s, 5120); // through the relay
    lib.pace()->goOn();
    QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
    QSettings().remove(u"downloadLimit"_s);
    lib.pace()->look();
    QVERIFY(game(lib, "itch:11")->installed);
    s->uninstall(u"itch:11"_s);
    QTRY_VERIFY(s->jobs().isEmpty());

    // A folder that's there already
    write(home("/Games/frog/FreeFrog.exe"), "MZ");
    s->importFolder(u"itch:21"_s, home("/Games/frog"));
    QVERIFY(game(lib, "itch:21")->installed);
    QCOMPARE(s->programs(u"itch:21"_s).value(0).toMap()[u"value"_s].toString(), u"FreeFrog.exe"_s);

    // A key that was taken back
    m_pages.remove("/itch/profile/owned-keys?page=1");
    failed.clear();
    s->refresh(u"itch"_s);
    QTRY_COMPARE(failed.count(), 1);
    QVERIFY(!game(lib, "itch:11")->absent);
    s->signOut(u"itch"_s);
    QVERIFY(!QFile::exists(session));
    QVERIFY(game(lib, "itch:11")->absent && game(lib, "itch:21")->installed);
}

void TestStores::humble()
{
    const QByteArray at = qgetenv("PELIHALLI_STORES_API"), number(40, 'b');
    const auto item = [](const QByteArray &hash, qsizetype size, const QByteArray &setupHash, qsizetype setupSize) {
        return R"({"userLibraryItem":{"title":"Indie Pile","entitlements":{"downloads":[
          {"type":"download_drm_free","id":"empty","title":"No Content"},
          {"type":"download_drm_free","id":"lantern","title":"Lantern Bay","downloads":[
            {"key":"lantern_mac","downloadStruct":[{"name":"Download","fileSize":5,"url":{"web":"Lantern.dmg"}}]},
            {"key":"lantern_linux","downloadStruct":[{"name":".deb","md5":"dd","fileSize":9,"url":{"web":"lantern_amd64.deb"}},{"name":".sh","md5":")" + hash + R"(","fileSize":)" + QByteArray::number(size) + R"(,"url":{"web":"lantern-linux.sh"}}]}]},
          {"type":"download_drm_free","id":"moth","title":"Moth Garden","signedUrls":"$undefined","downloads":[
            {"key":"moth_windows","downloadStruct":[{"name":"Download","md5":")" + setupHash + R"(","fileSize":)" + QByteArray::number(setupSize) + R"(,"url":{"web":"setup_moth.exe"}}]}]},
          {"type":"download_drm_free","id":"book","title":"A Book","downloads":[{"key":"ebook","downloadStruct":[{"name":"PDF","fileSize":1,"url":{"web":"book.pdf"}}]}]}],
          "keys":[{"title":"On Steam"}]}}})";
    };
    // A MojoSetup installer: a script with an archive behind it, and the files by architecture
    const QByteArray sh = packed({ { u"data/noarch/lantern"_s, "#!/bin/sh\nprintf '%s' \"$PWD\" > \"$HOME/lantern.log\"\n" }, { u"data/x86_64/lib.bin"_s, "64" }, { u"data/x86/lib.bin"_s, "32" }, { u"scripts/config.lua"_s, "" }, { u"guis/a"_s, "" } },
                                 "#!/bin/sh\ntouch \"$HOME/was-run\"\nexit 0\n");
    const QByteArray setup = "MZ and the Inno Setup of it";
    m_pages["/humble/home/library"] = R"(1:"$Sreact.fragment"
2:["$","div",null,{"bundleItems":[{"id":"aa-11","title":"Indie Pile","type":"bundle"},{"id":"../etc","title":"No"}]}]
)";
    m_pages["/humble/home/library"] += "3:I[9,[\"5\",\"static/chunks/one.js\"],\"\"]\n";
    m_pages["/humble/home/library/aa-11"] = humblePage(item(md5(sh), sh.size(), md5(setup), setup.size()));
    m_pages["/humble/_next/static/chunks/app/main-1a.js"] = "nothing here";
    // A single purchase isn't among the bundles, only in the whole list
    m_pages["/humble/home/library/cc-33"] = humblePage(R"({"userLibraryItem":"$1f","x":{"userLibraryItem":{"title":"Solo","entitlements":{"downloads":[{"type":"download_drm_free","id":"solo","title":"Solo Comet","downloads":[
        {"key":"a1","platform":"windows","downloadStruct":[{"name":"Download","fileSize":7,"url":{"web":"solo.zip"}}]}]},{"type":"download_drm_free","id":"tune","title":"Tunes","downloads":[{"key":"b","platform":"audio","downloadStruct":[{"fileSize":7,"url":{"web":"t.zip"}}]}]}]}}}})");
    m_pages["POST /humble/home/library"] = R"(0:{"a":"$@1"}
1:{"success":true,"results":[{"id":"solo","title":"Solo Comet","type":"download_drm_free","productEntitlementId":"cc-33"},{"id":"lantern","title":"Lantern Bay","type":"download_drm_free","productEntitlementId":"aa-11"},
)"; // on one line, below
    m_pages["POST /humble/home/library"].replace("\"aa-11\"},\n", R"("aa-11"},{"id":"k","title":"Far Mill","type":"steam","productEntitlementId":"dd-44"}],"pagination":{"totalDocs":3}})" "\n");
    m_pages["/humble/_next/static/chunks/one.js"] = "(0,r.createServerReference)(\"" + QByteArray(42, 'c') + "\",r.callServer,void 0,r.findSourceMapURL,\"filterUserLibrary\")";
    m_pages["/humble/_next/static/chunks/two%20b.js"] = "let x=(0,a.createServerReference)(\"" + number + "\",a.callServer,void 0,a.findSourceMapURL,\"getSignedUrlsForEntitlements\")";
    m_pages["/humble/home/library/content/lantern"] = "<html></html>";
    m_pages["/humble/home/library/content/moth"] = humblePage(R"({"signedUrls":{"subproductMachineName":"moth","signedUrls":{"moth":{"moth_windows":{"setup_moth.exe":")" + at + R"(/files/moth?t=1"}}}}})");
    m_pages["POST /humble/home/library/aa-11"] = R"(0:{"a":"$@1"}
1:{"signedUrls":{"subproductMachineName":"lantern","signedUrls":{"lantern":{"lantern_linux":{"lantern-linux.sh":")" + at + R"(/files/lantern?t=1"}}}}}
)";
    m_pages["/files/lantern?t=1"] = sh;
    m_pages["/files/moth?t=1"] = setup;
    QFile::remove(home("/umu.log"));
    write(home("/bin/umu-run"), "#!/bin/sh\nprintf '%s\\n' \"$GAMEID|$STORE|$WINEPREFIX|$PWD|$*\" >> \"$HOME/umu.log\"\n"
          "case \"$*\" in *setup_moth.exe*) printf MZ > \"$HOME/Games/Moth Garden/MothGarden.exe\"; printf MZ > \"$HOME/Games/Moth Garden/unins000.exe\";; esac\n");
    QFile::setPermissions(home("/bin/umu-run"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

    Library lib;
    QTRY_VERIFY(lib.ready());
    Stores *s = lib.stores();
    QSignalSpy failed(&lib, &Library::failed);
    QVERIFY(s->signIn(u"humble"_s, u"curl 'https://www.humblebundle.com/home/library' -b 'a=1; ory_session_x1=MTc2Nzg5fERYOEVBUWcret; b=2'"_s));
    QTRY_VERIFY(game(lib, "humble:lantern") && game(lib, "humble:moth"));
    QVERIFY(game(lib, "humble:solo") && !game(lib, "humble:tune"));
    const QByteArray form = m_last["POST /humble/home/library"];
    QVERIFY(form.toLower().contains("next-action: " + QByteArray(42, 'c')) && form.indexOf("\"_1_limit\"") > 0 && form.indexOf("\"_1_limit\"") < form.indexOf("name=\"0\""));
    QVERIFY(!game(lib, "humble:book") && !game(lib, "humble:empty"));
    QVERIFY(m_last["/humble/home/library"].contains("Cookie: ory_session_x1=MTc2Nzg5fERYOEVBUWcret\r\n"));
    QCOMPARE(lib.get(u"humble:lantern"_s)[u"platforms"_s].toList(), QVariantList({ u"linux"_s }));

    // The address comes from the site's own action
    s->ask(u"humble:lantern"_s, u"linux"_s);
    QTRY_COMPARE(s->offer()[u"state"_s].toString(), u"ready"_s);
    QCOMPARE(s->offer()[u"languages"_s].toList().size(), 2);
    QCOMPARE(s->offer()[u"language"_s].toString(), u".sh"_s);
    s->install(u"humble:lantern"_s, home("/Games"), u"linux"_s, u".sh"_s, false);
    QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
    QVERIFY2(failed.isEmpty(), qPrintable(text(failed)));
    const QByteArray asked = m_last["POST /humble/home/library/aa-11"];
    QVERIFY(asked.toLower().contains("next-action: " + number) && asked.endsWith("[[\"lantern\"]]"));
    QVERIFY(asked.contains("%5B%5B%22%22%2C%7B%22children%22%3A%5B%22%28default%29%22%2C%7B%22children%22%3A%5B%22%28account%29%22"));
    QVERIFY(!m_last["/files/lantern?t=1"].contains("ory_session"));
    const QString folder = home("/Games/Lantern Bay");
    QVERIFY(game(lib, "humble:lantern")->installed);
    QCOMPARE(read(folder + "/lib.bin"_L1), "64");
    QVERIFY(!QFile::exists(home("/was-run")) && !QFile::exists(folder + "/scripts"_L1));
    lib.play(u"humble:lantern"_s);
    QTRY_COMPARE_WITH_TIMEOUT(QString::fromUtf8(read(home("/lantern.log"))), folder, 10000);
    QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"humble:lantern"_s), QString(), 10000);
    failed.clear();

    // A Windows installer runs once, and what it put there is what starts
    s->ask(u"humble:moth"_s, u"windows"_s);
    QTRY_COMPARE(s->offer()[u"state"_s].toString(), u"ready"_s);
    s->install(u"humble:moth"_s, home("/Games"), u"windows"_s, s->offer()[u"language"_s].toString(), false);
    QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
    QVERIFY2(failed.isEmpty(), qPrintable(text(failed)));
    const QByteArray moth = home("/Games/Moth Garden").toUtf8();
    lib.play(u"humble:moth"_s);
    QByteArrayList ran;
    QTRY_VERIFY_WITH_TIMEOUT((ran = read(home("/umu.log")).trimmed().split('\n')).size() == 2, 10000);
    QVERIFY2(ran[0].contains("|humble|") && ran[0].contains("/setup_moth.exe /VERYSILENT ") && ran[0].endsWith("/DIR=Z:" + QByteArray(moth).replace('/', '\\')), ran[0]);
    QVERIFY2(ran[1].endsWith("|" + moth + "|" + moth + "/MothGarden.exe"), ran[1]);
    QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"humble:moth"_s), QString(), 10000);
    lib.play(u"humble:moth"_s);
    QTRY_COMPARE_WITH_TIMEOUT(read(home("/umu.log")).count('\n'), 3, 10000);
    QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"humble:moth"_s), QString(), 10000);

    failed.clear();

    // Known bundles aren't read again by themselves
    m_last.remove("/humble/home/library/aa-11");
    for (const char *id : { "humble:lantern", "humble:moth" }) {
        s->uninstall(QLatin1String(id));
        QTRY_VERIFY(s->jobs().isEmpty());
    }
    QTRY_VERIFY(!s->accounts()[u"humble"_s].toMap()[u"listing"_s].toBool());
    m_last.clear();
    s->refresh(u"humble"_s, true);
    QTRY_VERIFY(m_last.contains("/humble/home/library") && !s->accounts()[u"humble"_s].toMap()[u"listing"_s].toBool());
    QVERIFY(!m_last.contains("/humble/home/library/aa-11"));

    // Without the whole list there are still the bundles, and nothing that's known goes
    m_pages["POST /humble/home/library"] = "0:{\"success\":false,\"error\":\"odd\"}\n";
    s->refresh(u"humble"_s);
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 10000);
    QVERIFY(text(failed).contains(u"single purchases"_s) && !game(lib, "humble:solo")->absent);
    failed.clear();
    // Only keys: it says so
    QSignalSpy message(&lib, &Library::message);
    m_pages["POST /humble/home/library"] = "0:{\"results\":[{\"title\":\"Far Mill\",\"type\":\"steam\",\"productEntitlementId\":\"dd-44\"}],\"pagination\":{\"totalDocs\":1}}\n";
    QTRY_VERIFY(!s->accounts()[u"humble"_s].toMap()[u"listing"_s].toBool());
    s->refresh(u"humble"_s);
    QTRY_VERIFY_WITH_TIMEOUT(!message.isEmpty(), 10000);
    QVERIFY2(text(message).contains(u"Far Mill (key for steam)"_s), qPrintable(text(message)));
    QTRY_VERIFY(!s->accounts()[u"humble"_s].toMap()[u"listing"_s].toBool());

    // The browser's session ended: a guest's page
    m_pages["/humble/home/library"] = "1:{\"guest\":true}\n";
    s->refresh(u"humble"_s, true);
    QTRY_COMPARE(failed.count(), 1);
    QVERIFY(text(failed).contains(u"Sign in again"_s));
    s->signOut(u"humble"_s);
    QVERIFY(!QFile::exists(home("/.config/pelihalli/humble/session.json")) && !QFile::exists(home("/.local/share/pelihalli/humble.json")));
}

void TestStores::galaxy()
{
    QSettings().setValue(u"gogAchievements"_s, true);
    const auto off = qScopeGuard([] { QSettings().setValue(u"gogAchievements"_s, false); });
    Notices notices;
    QVERIFY(QDBusConnection::sessionBus().registerObject(u"/org/freedesktop/Notifications"_s, &notices, QDBusConnection::ExportAllSlots));
    QVERIFY(QDBusConnection::sessionBus().registerService(u"org.freedesktop.Notifications"_s));
    const QString config = home("/.config/pelihalli/gog/comet"), folder = home("/Games/Lantern Bay"), prefix = home("/.local/share/pelihalli/prefixes/gog-1001");
    QDir(prefix).removeRecursively();
    write(home("/bin/umu-run"), "#!/bin/sh\nmkdir -p \"$WINEPREFIX/drive_c\"\nprintf '%s\\n' \"$PELIHALLI_SESSION|$*\" >> \"$HOME/umu.log\"\ncase \"$*\" in *lantern.exe*) sleep 3;; esac\n");
    QFile::setPermissions(home("/bin/umu-run"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    m_pages["/icons/lamp.png"] = "png";
    Library lib;
    QTRY_VERIFY(lib.ready());
    Stores *s = lib.stores();
    QSignalSpy failed(&lib, &Library::failed);
    if (s->accounts()[u"gog"_s].toMap()[u"state"_s] != u"in"_s)
        QVERIFY(s->signIn(u"gog"_s, u"https://embed.gog.com/on_login_success?origin=client&code=abcdefgh12345678"_s));
    QTRY_VERIFY(game(lib, "gog:1001") && !s->accounts()[u"gog"_s].toMap()[u"listing"_s].toBool());
    if (game(lib, "gog:1001")->installed) {
        s->uninstall(u"gog:1001"_s);
        QTRY_VERIFY(s->jobs().isEmpty());
    }
    s->ask(u"gog:1001"_s, u"windows"_s);
    QTRY_COMPARE(s->offer()[u"state"_s].toString(), u"ready"_s);
    s->install(u"gog:1001"_s, home("/Games"), u"windows"_s, u"en-US"_s, false);
    QTRY_VERIFY_WITH_TIMEOUT(s->jobs().isEmpty(), 10000);
    failed.clear();
    QFile::remove(home("/umu.log"));

    lib.saves()->setOn(u"gog:1001"_s, false);
    const QString comet = QString::fromUtf8(STAND_INS) + "/comet"_L1;
    QCOMPARE(Galaxy::runningAs(comet), 0);
    lib.play(u"gog:1001"_s);
    QByteArray ran;
    QTRY_VERIFY_WITH_TIMEOUT((ran = read(home("/umu.log"))).contains("lantern.exe"), 15000);
    QVERIFY2(failed.isEmpty(), qPrintable(text(failed)));
    // Its own set-up, then what makes the game look for Galaxy, then the game
    const qsizetype own = ran.indexOf("VC_redist"), path = ran.indexOf("GalaxyClient\\paths"), wake = ran.indexOf("sc create GalaxyCommunication binpath=C:\\ProgramData\\GOG.com\\Galaxy\\redists\\GalaxyCommunication.exe");
    QVERIFY2(own > 0 && own < path && path < wake && wake < ran.indexOf("lantern.exe"), ran);
    QCOMPARE(read(prefix + "/drive_c/ProgramData/GOG.com/Galaxy/redists/GalaxyCommunication.exe"_L1), read(QString::fromUtf8(STAND_INS) + "/GalaxyCommunication"_L1));
    const QJsonObject log = QJsonDocument::fromJson(read(config + "/comet.log"_L1).split('\n').first()).object();
    QCOMPARE(log[u"args"_s].toArray().toVariantList(), QVariantList({ u"--from-heroic"_s, u"--username"_s, s->accounts()[u"gog"_s].toMap()[u"name"_s], u"--quit"_s }));
    QVERIFY(!log[u"session"_s].toBool() && log[u"account"_s].toObject().contains(u"46899977096215655"_s));
    QVERIFY(!(QFile::permissions(config + "/comet/config.toml"_L1) & (QFile::ReadGroup | QFile::ReadOther)));
    QVERIFY(Galaxy::runningAs(comet) > 0);

    const QByteArray news = R"({"name":"achievement_unlocked","client_id":"4711","data":{"achievement_id":"9","achievement_key":"LAMP","name":"First Light","description":"Light <one> lamp","image_url_unlocked":")"
        + qgetenv("PELIHALLI_STORES_API") + R"(/icons/lamp.png","image_url_locked":"","visible":true,"rarity":4.26,"date_unlocked":null}})";
    write(config + "/unlock.json"_L1, news);
    QTRY_COMPARE(notices.said.size(), 1);
    QCOMPARE(notices.said.first(), u"First Light|Light &lt;one&gt; lamp\n4.3% of players have it\nLantern Bay"_s);
    QCOMPARE(notices.hints[u"urgency"_s].toInt(), 2);
    QVERIFY(notices.stays > 0);
    QCOMPARE(read(notices.hints[u"image-path"_s].toString()), "png");
    QCOMPARE(lib.achievements()->of(u"gog:1001"_s)[u"done"_s].toInt(), 1);
    // The same again isn't news, and neither is what another program sends
    write(config + "/unlock.json"_L1, news);
    QTRY_VERIFY(!QFile::exists(config + "/unlock.json"_L1));
    QTest::qWait(300);
    QCOMPARE(notices.said.size(), 1);

    // Handed to the interface for a card, once that says it shows them. The user's own sound goes with either.
    write(home("/bin/pw-play"), "#!/bin/sh\nprintf '%s ' \"$@\" > \"$HOME/played\"\n");
    QFile::setPermissions(home("/bin/pw-play"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    write(home("/ding.wav"), "x");
    QSettings().setValue(u"achievementSoundFile"_s, home("/ding.wav"));
    QSettings().setValue(u"achievementVolume"_s, 40);
    QSignalSpy cards(&lib, &Library::achieved);
    lib.showsCards(true);
    write(config + "/unlock.json"_L1, QByteArray(news).replace("LAMP", "MOON").replace("First Light", "Moonrise").replace("4.26", "34.6"));
    QTRY_COMPARE(cards.count(), 1);
    QVariantMap card = cards[0][0].toMap();
    QCOMPARE(card[u"name"_s].toString(), u"Moonrise"_s);
    QCOMPARE(card[u"text"_s].toString(), u"Light <one> lamp"_s);
    QCOMPARE(card[u"players"_s].toString(), u"35% of players have it"_s);
    QCOMPARE(card[u"game"_s].toString(), u"Lantern Bay"_s);
    QVERIFY(!card[u"rare"_s].toBool() && QFile::exists(card[u"picture"_s].toString()));
    lib.sampleAchievement(true);
    QVERIFY(cards.count() == 2 && cards[1][0].toMap()[u"rare"_s].toBool());
    QCOMPARE(notices.said.size(), 1);
    QVERIFY(!QFile::exists(home("/played"))); // the card plays it when it's in view
    lib.showsCards(false);
    lib.sampleAchievement(false);
    QTRY_COMPARE(notices.said.size(), 2);
    QTRY_COMPARE(read(home("/played")), "--volume=0.40 " + home("/ding.wav").toUtf8() + ' ');
    QFile::remove(home("/played"));
    QSettings().setValue(u"achievementSound"_s, false);
    Library::chime(true);
    QTest::qWait(300);
    QVERIFY(!QFile::exists(home("/played")));
    for (const char *key : { "achievementSoundFile", "achievementVolume", "achievementSound" })
        QSettings().remove(QLatin1String(key));

    // It goes when no game needs it, and next time only the game itself starts
    QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"gog:1001"_s), QString(), 15000);
    QTRY_COMPARE_WITH_TIMEOUT(Galaxy::runningAs(comet), 0, 10000);
    QFile::remove(home("/umu.log"));
    lib.play(u"gog:1001"_s);
    QTRY_VERIFY_WITH_TIMEOUT(read(home("/umu.log")).contains("lantern.exe"), 15000);
    QCOMPARE(read(home("/umu.log")).count('\n'), 1);
    QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"gog:1001"_s), QString(), 15000);
    QTRY_COMPARE_WITH_TIMEOUT(Galaxy::runningAs(comet), 0, 10000);

    // Somebody else has the port: the game starts all the same
    QTcpServer other;
    QVERIFY(other.listen(QHostAddress::LocalHost, qEnvironmentVariableIntValue("PELIHALLI_GALAXY_PORT")));
    failed.clear();
    QFile::remove(home("/umu.log"));
    lib.play(u"gog:1001"_s);
    QTRY_VERIFY_WITH_TIMEOUT(read(home("/umu.log")).contains("lantern.exe"), 15000);
    QVERIFY(text(failed).contains(u"Heroic"_s));
    QCOMPARE(Galaxy::runningAs(comet), 0);
    QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(u"gog:1001"_s), QString(), 15000);
    QDBusConnection::sessionBus().unregisterService(u"org.freedesktop.Notifications"_s);
    s->uninstall(u"gog:1001"_s);
    QTRY_VERIFY(s->jobs().isEmpty());
    QVERIFY(!QFile::exists(folder));
}
#endif

QTEST_MAIN(TestStores)
#include "tst_stores.moc"
