#include "../src/library.h"
#include "../src/nav.h"
#include "../src/vdf.h"

#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QSignalSpy>

using namespace Qt::StringLiterals;

class TestCore : public QObject
{
    Q_OBJECT
    QTemporaryDir m_home;
    QString m_steam;

    void write(const QString &path, const QByteArray &data)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
    void manifest(const QString &folder, const QByteArray &id, const QByteArray &name, const QByteArray &flags = "4")
    {
        write(folder + "/steamapps/appmanifest_"_L1 + QString::fromLatin1(id) + ".acf"_L1,
              "\"AppState\"\n{\n\t\"appid\"\t\t\"" + id + "\"\n\t\"name\"\t\t\"" + name + "\"\n\t\"StateFlags\"\t\t\"" + flags
              + "\"\n\t\"installdir\"\t\t\"" + name + "\"\n\t\"SizeOnDisk\"\t\t\"1000\"\n\t\"LastPlayed\"\t\t\"50\"\n}\n");
    }
    static Processes::Running steamRunning(const QString &appId) { Processes::Running r; r.steam[appId] << 1; return r; }
    static const Game *game(Library &l, const QString &id) { return l.games()->find(id); }

private slots:
    void initTestCase()
    {
        const QString home = m_home.path();
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        qputenv("HOME", home.toUtf8());
        qputenv("XDG_DATA_HOME", (home + "/.local/share"_L1).toUtf8());
        qputenv("XDG_CONFIG_HOME", (home + "/.config"_L1).toUtf8());
        qputenv("XDG_STATE_HOME", (home + "/.local/state"_L1).toUtf8());
        m_steam = home + "/.local/share/Steam"_L1;
        const QString other = home + "/drive \"two\""_L1;
        manifest(m_steam, "620", "Portal 2");
        manifest(m_steam, "228980", "Steamworks Common Redistributables");
        manifest(m_steam, "1493710", "Proton Experimental");
        manifest(m_steam, "1628350", "Steam Linux Runtime 3.0 (sniper)");
        manifest(m_steam, "400", "Portal", "1026"); // still downloading
        manifest(other, "367520", "Hollow Knight");
        write(m_steam + "/steamapps/libraryfolders.vdf"_L1,
              "\"libraryfolders\"\n{\n \"0\"\n {\n \"path\" \"" + m_steam.toUtf8() + "\"\n }\n \"1\"\n {\n \"path\" \""
              + other.toUtf8().replace("\"", "\\\"") + "\"\n }\n}\n");
        write(m_steam + "/config/loginusers.vdf"_L1,
              "\"users\"\n{\n \"76561197960265729\"\n {\n \"PersonaName\" \"Old\"\n \"MostRecent\" \"0\"\n \"Timestamp\" \"9\"\n }\n"
              " \"76561197960265730\"\n {\n \"PersonaName\" \"Me\"\n \"MostRecent\" \"1\"\n \"Timestamp\" \"5\"\n }\n}\n");
        write(m_steam + "/userdata/2/config/localconfig.vdf"_L1,
              "\"UserLocalConfigStore\" { \"Software\" { \"Valve\" { \"Steam\" { \"Apps\" { \"620\" { \"LastPlayed\" \"1700000000\" \"Playtime\" \"90\" } } } } } }");
        write(m_steam + "/appcache/librarycache/620/library_600x900.jpg"_L1, "x");
        write(m_steam + "/appcache/librarycache/620/library_hero.jpg"_L1, "x");
        write(m_steam + "/appcache/librarycache/367520/0123abcd/library_capsule.jpg"_L1, "x");
        write(m_steam + "/userdata/2/config/grid/620p.png"_L1, "x");
    }

    void vdf()
    {
        const Vdf v = Vdf::parse("// note\n\"A\" { \"k\" \"a \\\"b\\\" \\\\ c\" bare word \"x\" \"1\" [$WIN32] } \"B\" \"2\"");
        QCOMPARE(v[u"a"].text(u"K"), u"a \"b\" \\ c"_s);
        QCOMPARE(v[u"A"].text(u"bare"), u"word"_s);
        QCOMPARE(v[u"A"].number(u"x"), 1);
        QCOMPARE(v[u"B"].value, u"2"_s);
        QVERIFY(v[u"nope"][u"deeper"].isNull());
    }
    void vdfBroken()
    {
        QCOMPARE(Vdf::parse("\"A\" { \"k\" \"v\"")[u"A"].text(u"k"), u"v"_s);
        QVERIFY(Vdf::parse("}}}{{{").children.isEmpty());
        Vdf::parse(QByteArray("\"a\"{").repeated(5000)); // must not run out of stack
        Vdf::parse("\"unterminated");
    }

    void steamScan()
    {
        const Steam::Install install = Steam::find(m_home.path());
        QVERIFY(install.isValid() && !install.flatpak);
        const Steam::User user = Steam::currentUser(install.root);
        QCOMPARE(user.name, u"Me"_s);
        QCOMPARE(user.accountId, u"2"_s);
        const QList<Game> games = Steam::installedGames(install.root, user);
        QStringList names;
        for (const Game &g : games)
            names << g.name;
        names.sort();
        QCOMPARE(names, QStringList({ u"Hollow Knight"_s, u"Portal 2"_s }));
        for (const Game &g : games) {
            if (g.sourceId == "620"_L1) {
                QCOMPARE(g.playtime, 5400);
                QCOMPARE(g.lastPlayed, 1700000000);
                QVERIFY(g.cover.endsWith("grid/620p.png"_L1)); // your own picture wins
                QVERIFY(g.hero.endsWith("620/library_hero.jpg"_L1));
            } else {
                QVERIFY(g.cover.endsWith("0123abcd/library_capsule.jpg"_L1));
            }
        }
    }
    void ownedJson()
    {
        bool ok = false;
        const QList<Game> g = Steam::parseOwned(R"({"response":{"game_count":2,"games":[
            {"appid":620,"name":"Portal 2","playtime_forever":120,"rtime_last_played":7},
            {"appid":2348590,"name":"Proton 8.0","playtime_forever":0}]}})", &ok);
        QVERIFY(ok);
        QCOMPARE(g.size(), 1);
        QCOMPARE(g.first().playtime, 7200);
        Steam::parseOwned(R"({"response":{}})", &ok); // private profile
        QVERIFY(!ok);
        Steam::parseOwned("<html>", &ok);
        QVERIFY(!ok);
    }
    void steamCommand()
    {
        QCOMPARE(Steam::command({ u"/x"_s, false }, u"rungameid"_s, u"620"_s), QStringList({ u"steam"_s, u"steam://rungameid/620"_s }));
        QCOMPARE(Steam::command({ u"/x"_s, true }, u"install"_s, u"620"_s).first(), u"flatpak"_s);
    }

    void shellCommand_data()
    {
        QTest::addColumn<QString>("options");
        QTest::addColumn<QString>("output");
        QTest::newRow("none") << u""_s << u"it's here|"_s;
        QTest::newRow("arguments") << u"-w \"two words\""_s << u"it's here|-w|two words|"_s;
        QTest::newRow("wrapped") << u"V=1 env %command% -x"_s << u"it's here|-x|"_s;
    }
    void shellCommand()
    {
        QFETCH(QString, options);
        QProcess p;
        p.start(u"/bin/sh"_s, { u"-c"_s, Processes::shellCommand(options, { u"/usr/bin/printf"_s, u"%s|"_s, u"it's here"_s }) });
        QVERIFY(p.waitForFinished());
        QTEST(QString::fromUtf8(p.readAllStandardOutput()), "output");
    }

    void names_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("name");
        QTest::newRow("arch") << u"/g/Celeste.bin.x86_64"_s << u"Celeste.bin"_s;
        QTest::newRow("folder") << u"/g/Hollow Knight/start.sh"_s << u"Hollow Knight"_s;
        QTest::newRow("underscore") << u"/g/super_meat-linux64.AppImage"_s << u"Super Meat"_s;
        QTest::newRow("exe") << u"/g/Doom/Launcher.exe"_s << u"Doom"_s;
    }
    void names()
    {
        QFETCH(QString, path);
        QTEST(Library::nameFromPath(path), "name");
    }

    // Steam's number and what's measured here must never be added together.
    void playtimeMerges()
    {
        Library lib;
        QTRY_VERIFY(lib.ready());
        const QString id = u"steam:620"_s;
        QCOMPARE(game(lib, id)->playtime, 5400);
        lib.track(steamRunning(u"620"_s), 1000, 5);
        QCOMPARE(lib.games()->state(id), u"running"_s);
        lib.track(steamRunning(u"620"_s), 1600, 600);
        QCOMPARE(game(lib, id)->playtime, 6000);
        lib.track({}, 1602, 2);
        QCOMPARE(lib.games()->state(id), QString());
        QCOMPARE(game(lib, id)->playtime, 6000);
        lib.setFavorite(id, true);

        Game fresh = *game(lib, id);
        fresh.favorite = false;
        fresh.playtime = 5400; // Steam hasn't caught up
        lib.mergeScan({ fresh });
        QCOMPARE(game(lib, id)->playtime, 6000);
        QVERIFY(game(lib, id)->favorite);
        QVERIFY(!game(lib, u"steam:367520"_s)->installed); // gone from the scan: uninstalled, not forgotten
        fresh.playtime = 6060; // and now it has
        lib.mergeScan({ fresh });
        QCOMPARE(game(lib, id)->playtime, 6060);
    }
    // Time asleep: the wall clock jumps, the monotonic one doesn't.
    void playtimeSkipsSleep()
    {
        Library lib;
        QTRY_VERIFY(lib.ready());
        const qint64 before = game(lib, u"steam:367520"_s)->playtime;
        lib.track(steamRunning(u"367520"_s), 1000, 5);
        lib.track(steamRunning(u"367520"_s), 30000, 10);
        QCOMPARE(game(lib, u"steam:367520"_s)->playtime, before + 10);
        lib.track({}, 30002, 2);
    }
    void unknownSteamGame()
    {
        Library lib;
        QTRY_VERIFY(lib.ready());
        lib.track(steamRunning(u"999999"_s), 1000, 5);
        QVERIFY(!game(lib, u"steam:999999"_s));
    }

    void ownGame()
    {
        const QString script = m_home.path() + "/My Game's/start.sh"_L1;
        // Hands over to another process and exits, like many launchers do
        write(script, "#!/bin/sh\necho \"$@\" > args\nsleep 60 &\nexit 0\n");
        QString id;
        {
            Library lib;
            QTRY_VERIFY(lib.ready());
            QSignalSpy failed(&lib, &Library::failed);
            QVERIFY(lib.saveOwn({}, { { u"path"_s, u"/nope"_s } }).isEmpty());
            QCOMPARE(failed.count(), 1);
            id = lib.saveOwn({}, { { u"path"_s, script }, { u"options"_s, u"-a 'b c'"_s } });
            QCOMPARE(game(lib, id)->name, u"My Game's"_s);
            QCOMPARE(lib.play(id), u"notExecutable"_s);
            QVERIFY(lib.makeExecutable(id));
            QCOMPARE(lib.play(id), QString());
            QCOMPARE(lib.play(id), QString()); // a second press does nothing
            QTRY_VERIFY(QFile::exists(m_home.path() + "/My Game's/args"_L1));
            QTRY_VERIFY_WITH_TIMEOUT(game(lib, id)->playtime >= 2, 9000);
            QCOMPARE(lib.games()->state(id), u"running"_s);
        }
        QFile args(m_home.path() + "/My Game's/args"_L1);
        QVERIFY(args.open(QIODevice::ReadOnly));
        QCOMPARE(args.readAll(), QByteArray("-a b c\n"));
        {
            // Pelihalli closed and opened again: the game is still followed
            Library lib;
            QTRY_COMPARE(lib.games()->state(id), u"running"_s);
            const qint64 before = game(lib, id)->playtime;
            QVERIFY(before >= 2);
            lib.stop(id);
            QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(id), QString(), 9000);
            QVERIFY(game(lib, id)->playtime >= before);
            lib.removeOwn(id);
            QVERIFY(!game(lib, id));
        }
        Library lib;
        QVERIFY(!game(lib, id));
    }

    void webApi()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QByteArray status = "200 OK", body, request;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *s = server.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [&, s] {
                request = s->readAll();
                s->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->disconnectFromHost();
            });
        });
        qputenv("PELIHALLI_STEAM_API", "http://127.0.0.1:" + QByteArray::number(server.serverPort()));
        Library lib;
        QTRY_VERIFY(lib.ready());
        QSignalSpy failed(&lib, &Library::failed);
        lib.setSteamKey(u"short"_s);
        QCOMPARE(failed.count(), 1);
        QVERIFY(!lib.hasSteamKey());

        body = R"({"response":{"game_count":2,"games":[{"appid":620,"name":"Portal 2","playtime_forever":500},{"appid":70,"name":"Half-Life","playtime_forever":3}]}})";
        const QString key(32, u'A');
        lib.setSteamKey(key);
        QTRY_VERIFY(game(lib, u"steam:70"_s));
        QVERIFY(request.contains("steamid=76561197960265730"));
        QVERIFY(!game(lib, u"steam:70"_s)->installed);
        QVERIFY(game(lib, u"steam:620"_s)->cover.endsWith("620p.png"_L1)); // keeps what the scan found
        QCOMPARE(game(lib, u"steam:620"_s)->playtime, 30000);
        const QFileInfo file(m_home.path() + "/.config/pelihalli/steam-api-key"_L1);
        QVERIFY2(file.exists(), "key file");
        QVERIFY(!(file.permissions() & (QFile::ReadGroup | QFile::ReadOther)));

        status = "403 Forbidden";
        failed.clear();
        lib.fetchOwned();
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(!failed.first().first().toString().contains(key));
        lib.setSteamKey({});
        QVERIFY(!file.exists() || !QFile::exists(file.filePath()));
    }

    void filter()
    {
        GameModel model;
        auto add = [&](const char *id, const char *name, qint64 played, bool hidden = false) {
            Game g;
            g.id = QLatin1String(id); g.source = u"steam"_s; g.name = QLatin1String(name);
            g.lastPlayed = played; g.hidden = hidden;
            model.put(g);
        };
        add("a", "Portal 10", 5); add("b", "portal 2", 5); add("c", "Alba", 9); add("d", "Secret", 99, true);
        GameFilter f;
        f.setSourceModel(&model);
        auto ids = [&] { QString s; for (int i = 0; i < f.count(); ++i) s += f.idAt(i); return s; };
        QCOMPARE(ids(), u"cba"_s);
        f.setOrder(u"name"_s);
        QCOMPARE(ids(), u"cba"_s);
        f.setSearch(u"10 PORT"_s);
        QCOMPARE(ids(), u"a"_s);
        f.setSearch({});
        f.setShowHidden(true);
        QCOMPARE(f.count(), 4);
        f.setView(u"favorites"_s);
        QCOMPARE(f.count(), 0);
        Game g = *model.find(u"b"_s);
        g.favorite = true;
        model.put(g);
        QCOMPARE(ids(), u"b"_s);
    }

    void nearest()
    {
        // . 0 1
        // 2 3 4
        const QList<QRectF> r{ { 100, 0, 80, 40 }, { 200, 0, 80, 40 }, { 0, 60, 80, 40 }, { 100, 60, 80, 40 }, { 200, 60, 80, 40 } };
        QCOMPARE(Nav::nearest(r[3], r, Qt::Key_Up), 0);
        QCOMPARE(Nav::nearest(r[3], r, Qt::Key_Left), 2);
        QCOMPARE(Nav::nearest(r[3], r, Qt::Key_Right), 4);
        QCOMPARE(Nav::nearest(r[0], r, Qt::Key_Down), 3);
        QCOMPARE(Nav::nearest(r[1], r, Qt::Key_Right), -1);
        QCOMPARE(Nav::nearest(r[2], r, Qt::Key_Up), 0);
    }
};

QTEST_MAIN(TestCore)
#include "tst_core.moc"
