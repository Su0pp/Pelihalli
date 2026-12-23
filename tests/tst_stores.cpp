#include "../src/library.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

using namespace Qt::StringLiterals;

// Epic and GOG, with the stand-ins in tests/stand-ins for the two programs and a small server
// for GOG's lists.
class TestStores : public QObject
{
    Q_OBJECT
    QTemporaryDir m_home;
    QTcpServer m_server;
    QHash<QByteArray, QByteArray> m_pages; // path → body; what's missing is a 404
    QByteArrayList m_asked;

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

private slots:
    void initTestCase()
    {
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        qputenv("HOME", m_home.path().toUtf8());
        qputenv("XDG_DATA_HOME", home("/.local/share").toUtf8());
        qputenv("XDG_CONFIG_HOME", home("/.config").toUtf8());
        qputenv("XDG_STATE_HOME", home("/.local/state").toUtf8());
        QSettings().setValue(u"online"_s, false); // pictures have a test of their own
        qputenv("PELIHALLI_TOOLS", STAND_INS);
        write(home("/bin/umu-run"), "#!/bin/sh\nprintf '%s\\n' \"$GAMEID|$STORE|$WINEPREFIX|$PWD|$*\" >> \"$HOME/umu.log\"\ncase \"$*\" in *lantern.exe*|*Fern.exe*) sleep 8;; esac\n");
        QFile::setPermissions(home("/bin/umu-run"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("PATH", home("/bin:").toUtf8() + qgetenv("PATH"));

        QVERIFY(m_server.listen(QHostAddress::LocalHost));
        qputenv("PELIHALLI_STORES_API", "http://127.0.0.1:" + QByteArray::number(m_server.serverPort()));
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *s = m_server.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [this, s] {
                const QByteArray got = s->readAll(), path = got.split(' ').value(1);
                m_asked << path + (got.contains("Bearer gog-token") ? " +token" : "");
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

        s->uninstall(u"epic:Fern"_s);
        QTRY_VERIFY(s->jobs().isEmpty());
        QVERIFY(!game(lib, "epic:Fern")->installed && !QFile::exists(folder));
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
        QCOMPARE(QSet<QString>(first.keyBegin(), first.keyEnd()), QSet<QString>({ u"Fern Hollow"_s, u"Lantern Bay"_s, u"Tiny Tool"_s, u"Old Mill"_s, u"Native Thing"_s, u"Puzzle"_s }));
        QVERIFY(first[u"Fern Hollow"_s][u"problem"_s].toString().contains("Sign in"_L1));
        QVERIFY(first[u"Tiny Tool"_s][u"problem"_s].toString().isEmpty());
        QVERIFY(!first[u"Puzzle"_s][u"keeps"_s].toBool());

        QVERIFY(s->signIn(u"epic"_s, u"0123456789abcdef0123"_s));
        QVERIFY(s->signIn(u"gog"_s, u"https://embed.gog.com/on_login_success?origin=client&code=abcdefgh12345678"_s));
        QTRY_VERIFY(game(lib, "epic:Fern") && game(lib, "gog:1004") && game(lib, "gog:1001"));
        QTRY_VERIFY(!s->accounts()[u"gog"_s].toMap()[u"listing"_s].toBool() && !s->accounts()[u"epic"_s].toMap()[u"listing"_s].toBool());
        first = found();
        QStringList keys;
        for (const QVariantMap &f : std::as_const(first)) {
            QVERIFY2(f[u"problem"_s].toString().isEmpty(), qPrintable(f[u"problem"_s].toString()));
            keys << f[u"key"_s].toString();
        }
        failed.clear();
        lib.importFound(keys);
        QVERIFY2(failed.isEmpty(), qPrintable(text(failed)));
        QCOMPARE(text(message), u"6 games were added"_s);
        QCOMPARE(found().size(), 0);

        const Game *g = game(lib, "epic:Fern");
        QVERIFY(g->installed);
        QCOMPARE(g->path, fern);
        QCOMPARE(g->prefix, h + "/pfx/Fern/pfx"_L1);
        QCOMPARE(g->options, u"A='b c' wrap -x %command% -fast"_s);
        QCOMPARE(g->playtime, 5400);
        QCOMPARE(g->lastPlayed, QDateTime(QDate(2026, 2, 3), QTime(10, 0), QTimeZone::UTC).toSecsSinceEpoch());
        const QString mine = h + "/.config/pelihalli/epic"_L1;
        const QJsonObject installed = QJsonDocument::fromJson(read(mine + "/installed.json"_L1)).object();
        QCOMPARE(installed.keys(), QStringList({ u"Fern"_s, u"FernDlc"_s }));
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
        QSignalSpy failed(&lib, &Library::failed);
        const QString code = u"0123456789abcdef0123"_s;
        lib.stores()->signIn(u"epic"_s, code); // GitHub is away
        QTRY_VERIFY(!failed.isEmpty() && !lib.stores()->accounts()[u"epic"_s].toMap()[u"state"_s].toString().startsWith("work"_L1));
        failed.clear();
        m_pages[page] = release("sha256:" + QByteArray(64, '0'));
        QVERIFY(lib.stores()->signIn(u"epic"_s, code));
        QTRY_VERIFY(!failed.isEmpty() && !lib.stores()->accounts()[u"epic"_s].toMap()[u"state"_s].toString().startsWith("work"_L1));
        QVERIFY(failed.first().first().toString().contains("checksum"_L1));
        QVERIFY(!QFile::exists(path));
        failed.clear();
        m_pages[page] = release("sha256:" + sum);
        write(home("/.local/share/pelihalli/tools/legendary-0.1"), "old");
        QVERIFY(lib.stores()->signIn(u"epic"_s, code));
        QTRY_COMPARE(lib.stores()->accounts()[u"epic"_s].toMap()[u"state"_s].toString(), u"in"_s);
        QVERIFY(failed.isEmpty());
        QVERIFY(QFileInfo(path).isExecutable());
        QVERIFY(!QFile::exists(home("/.local/share/pelihalli/tools/legendary-0.1")));
    }
};

QTEST_MAIN(TestStores)
#include "tst_stores.moc"
