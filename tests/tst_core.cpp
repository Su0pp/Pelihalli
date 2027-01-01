#include "../src/remapper.h"
#include "../src/layouts.h"
#include "../src/secrets.h"
#include "../src/desktop.h"
#include "../src/portal.h"
#include "../src/windowwatch.h"
#include "../src/hotkey.h"
#include "../src/media.h"
#include "../src/batteries.h"
#include "../src/notes.h"
#include "../src/performance.h"
#include "../src/extras.h"
#include "../src/recorder.h"
#include "../src/processes.h"
#include "../src/volume.h"
#include "../src/library.h"
#include "../src/modfiles.h"
#include "../src/yaml.h"
#include "../src/storage.h"
#include "../src/nav.h"
#include "../src/steamlines.h"
#include "../src/trouble.h"
#include "../src/windows.h"
#include <linux/input.h>
#include <sys/socket.h>
#include <unistd.h>
#include <QQuickWindow>
#include "../src/appinfo.h"
#include "../src/calibration.h"
#include "../src/proton.h"
#include "../src/host.h"
#include "../src/pace.h"
#include "../src/relay.h"
#include "../src/vdf.h"

#include <QtEndian>
#include <QSqlQuery>
#include <QStandardPaths>

#include <QBuffer>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QImage>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QLocalServer>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QSignalSpy>

#include <unistd.h>

using namespace Qt::StringLiterals;

// Writes Steam's binary app list the way version 28 or 29 does.
struct TestApp { QByteArray id, name, type; };
static QByteArray appInfo(int version, const QList<TestApp> &apps)
{
    QByteArray out;
    QList<QByteArray> table;
    auto num = [](auto v) { QByteArray b(sizeof v, 0); qToLittleEndian(v, b.data()); return b; };
    auto key = [&](const QByteArray &k) {
        if (version < 29)
            return k + '\0';
        if (!table.contains(k))
            table << k;
        return num(quint32(table.indexOf(k)));
    };
    QByteArray body;
    for (const auto &[id, name, type] : apps) {
        QByteArray e(4 + 4 + 8 + 20 + 4 + 20, '\1');
        e += '\0' + key("appinfo");
        e += '\2' + key("appid") + num(id.toUInt());
        e += '\0' + key("extended") + '\1' + key("name") + QByteArray("wrong") + '\0' + '\x8';
        e += '\0' + key("common") + '\7' + key("big") + num(quint64(5)) + '\1' + key("name") + name + '\0' + '\1' + key("type") + type + '\0' + '\x8';
        e += "\x8\x8";
        body += num(id.toUInt()) + num(quint32(e.size())) + e;
    }
    body += num(quint32(0));
    out += num(quint32(0x07564400 + 0x27 + version - 27)) + num(quint32(1));
    if (version >= 29)
        out += num(qint64(16 + body.size()));
    out += body;
    if (version >= 29) {
        out += num(quint32(table.size()));
        for (const QByteArray &k : table)
            out += k + '\0';
    }
    return out;
}

// What xdg-desktop-portal does, with an answer ready
// What shows notifications
class Notices : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    QStringList titles, texts;
public slots:
    uint Notify(const QString &, uint, const QString &, const QString &title, const QString &text, const QStringList &, const QVariantMap &, int)
    {
        titles << title;
        texts << text;
        return uint(titles.size());
    }
signals:
    void ActionInvoked(uint id, const QString &action);
};

class FakePortal : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.FileChooser")
public:
    uint response = 0;
    QStringList uris;
    QVariantMap options;
    QString filters;
public slots:
    QDBusObjectPath OpenFile(const QString &, const QString &, const QVariantMap &o)
    {
        options = o;
        filters = o.contains(u"filters"_s) ? o.value(u"filters"_s).value<QDBusArgument>().currentSignature() : QString();
        const QString who = message().service();
        const QString path = u"/org/freedesktop/portal/desktop/request/%1/%2"_s.arg(who.mid(1).replace(u'.', u'_'), o.value(u"handle_token"_s).toString());
        QDBusMessage m = QDBusMessage::createTargetedSignal(who, path, u"org.freedesktop.portal.Request"_s, u"Response"_s);
        m << response << QVariantMap{ { u"uris"_s, uris } };
        connection().send(m);
        return QDBusObjectPath(path);
    }
};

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
    void otherSystems();
    void downloadRules();
    void speedLimit();
    void timesToBeat();
    void newsPosts();
    void newsMarkup();
    void initTestCase()
    {
        const QString home = m_home.path();
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        qputenv("HOME", home.toUtf8());
        qputenv("PELIHALLI_ONLINE_API", "http://127.0.0.1:1"); // nothing goes out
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

    void louhosInstances()
    {
        QTemporaryDir dir;
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", (dir.path() + "/bin:"_L1).toUtf8() + path);
        write(dir.path() + "/bin/louhos"_L1, "#!/bin/sh\n");
        QFile::setPermissions(dir.path() + "/bin/louhos"_L1, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        const QString home = dir.path() + "/home"_L1, all = home + "/.local/share/louhos/instances"_L1;
        QVERIFY(Minecraft::launchers(home).isEmpty());
        write(all + "/my-world/instance.json"_L1, R"({"name":"My world","version":"26.3","loader":"neoforge","playSeconds":7200,"lastPlayed":"2026-12-22T00:00:00Z"})");
        write(all + "/plain/instance.json"_L1, R"({"version":"b1.7.3","loader":""})");
        write(all + "/half/instance.json"_L1, R"({"name":"Half"})");
        write(all + "/half/.unfinished"_L1, "");
        write(all + "/broken/instance.json"_L1, "{");
        const QList<Minecraft::Launcher> found = Minecraft::launchers(home);
        qputenv("PATH", path);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().name, u"Louhos"_s);
        const QList<Game> games = Minecraft::instances(found.first());
        QCOMPARE(games.size(), 2);
        QCOMPARE(games[0].id, u"minecraft:louhos/my-world"_s);
        QCOMPARE(games[0].name, u"My world"_s);
        QCOMPARE(games[0].version, u"26.3 NeoForge"_s);
        QCOMPARE(games[0].playtime, 7200);
        QCOMPARE(games[0].lastPlayed, 1797897600);
        QCOMPARE(games[1].name, u"plain"_s);
        QCOMPARE(games[1].version, u"b1.7.3"_s);
        QCOMPARE(games[1].lastPlayed, 0);
        QCOMPARE(Minecraft::startCommand(found.first(), u"my-world"_s), QStringList({ u"louhos"_s, u"--launch"_s, u"my-world"_s }));
    }
    void minecraftInstances()
    {
        QTemporaryDir dir;
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", (dir.path() + "/bin:"_L1).toUtf8() + path);
        write(dir.path() + "/bin/prismlauncher"_L1, "#!/bin/sh\n");
        QFile::setPermissions(dir.path() + "/bin/prismlauncher"_L1, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        const QString home = dir.path() + "/home"_L1, data = home + "/.local/share/PrismLauncher"_L1;
        QVERIFY(Minecraft::launchers(home).isEmpty());
        write(data + "/prismlauncher.cfg"_L1, "[General]\nInstanceDir=worlds, and more\n");
        const QString all = data + "/worlds, and more"_L1;
        write(all + "/One/instance.cfg"_L1, "[General]\nname=Mossy, with bricks\ntotalTimePlayed=7200\nlastLaunchTime=1797900000000\n");
        write(all + "/One/mmc-pack.json"_L1, R"({"components":[{"uid":"org.lwjgl3","version":"3"},{"uid":"net.minecraft","version":"26.3"},{"uid":"net.fabricmc.fabric-loader","version":"0.18"}]})");
        write(all + "/Old One/instance.cfg"_L1, "name=Plain\n"); // from before it had sections
        write(all + "/.tmp/x"_L1, "");
        write(all + "/notone/x"_L1, "");
        const QList<Minecraft::Launcher> found = Minecraft::launchers(home);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().instances, all);
        QList<Game> games = Minecraft::instances(found.first());
        std::sort(games.begin(), games.end(), [](const Game &a, const Game &b) { return a.id < b.id; });
        QCOMPARE(games.size(), 2);
        QCOMPARE(games[0].id, u"minecraft:prism/Old One"_s);
        QCOMPARE(games[0].name, u"Plain"_s);
        QCOMPARE(games[0].version, QString());
        QCOMPARE(games[1].name, u"Mossy, with bricks"_s);
        QCOMPARE(games[1].version, u"26.3 Fabric"_s);
        QCOMPARE(games[1].playtime, 7200);
        QCOMPARE(games[1].lastPlayed, 1797900000);
        QVERIFY(games[1].startsElsewhere() && !games[1].fromLauncher() && !games[1].emulated());
        QCOMPARE(Minecraft::startCommand(found.first(), u"Old One"_s), QStringList({ u"prismlauncher"_s, u"--launch"_s, u"Old One"_s }));
        QCOMPARE(Minecraft::gameFolder(games[1].path), games[1].path + "/minecraft"_L1);
        write(games[1].path + "/.minecraft/crash-reports/crash.txt"_L1, "Description: Ticking entity\n");
        QCOMPARE(Minecraft::gameFolder(games[1].path), games[1].path + "/.minecraft"_L1);
        QVERIFY(!Minecraft::crashReport(games[1].path, QDateTime::currentSecsSinceEpoch() - 60).isEmpty());
        QVERIFY(Minecraft::crashReport(games[1].path, QDateTime::currentSecsSinceEpoch() + 60).isEmpty());
        qputenv("PATH", path);

        // Java in an instance is that game, wherever the launcher keeps it
        const QString proc = dir.path() + "/proc"_L1;
        write(proc + "/21/cmdline"_L1, QByteArray("/usr/lib/jvm/bin/java\0-Xmx4G\0net.Main", 38));
        write(proc + "/21/environ"_L1, "A=1");
        QFile::link(games[1].path + "/.minecraft"_L1, proc + "/21/cwd"_L1);
        write(proc + "/22/cmdline"_L1, QByteArray("java\0-jar\0x", 11));
        write(proc + "/22/environ"_L1, "A=1");
        QFile::link(dir.path(), proc + "/22/cwd"_L1);
        const Processes::Running running = Processes::scan(proc);
        QCOMPARE(running.in(games[1].path), QList<qint64>{ 21 });
        QVERIFY(running.in(games[0].path).isEmpty());
    }
    void otherWindows()
    {
        const QList<Windows::Window> h = Windows::fromHyprland(R"([{"address":"0xa1","mapped":true,"title":"Prism Launcher","pid":7},{"address":"0xb2","mapped":true,"title":"Console window for One","pid":7},{"address":"0xc3","mapped":false,"title":"x","pid":8}])", R"({"address":"0xb2"})");
        QCOMPARE(h.size(), 2);
        QCOMPARE(h[1].id, u"0xb2"_s);
        QCOMPARE(h[1].pid, 7);
        QVERIFY(h[1].focused && !h[0].focused);
        const QList<Windows::Window> n = Windows::fromNiri(R"([{"id":12,"title":null,"pid":9,"is_focused":true}])");
        QCOMPARE(n.size(), 1);
        QCOMPARE(n[0].id, u"12"_s);
        QVERIFY(n[0].focused && n[0].pid == 9);
        QVERIFY(Windows::fromHyprland("Couldn't connect", {}).isEmpty() && Windows::fromNiri({}).isEmpty());

        // Prism Launcher, from a package and as a Flatpak
        QTemporaryDir proc;
        for (const auto &[pid, exe] : { std::pair("31", "/usr/bin/prismlauncher"), std::pair("32", "/app/bin/prismlauncher") }) {
            write(proc.path() + u'/' + QLatin1String(pid) + "/comm"_L1, "prismlauncher\n");
            QFile::link(QLatin1String(exe), proc.path() + u'/' + QLatin1String(pid) + "/exe"_L1);
        }
        write(proc.path() + "/33/comm"_L1, "bash\n");
        write(proc.path() + "/34/comm"_L1, "louhos\n");
        Minecraft::Launcher l{ u"louhos"_s, u"Louhos"_s, {}, { u"louhos"_s }, false };
        QCOMPARE(Minecraft::running(l, proc.path()), QList<qint64>{ 34 });
        QVERIFY(l.takesShow());
        l = { u"prism"_s, u"Prism Launcher"_s, {}, { u"prismlauncher"_s }, false };
        QVERIFY(!l.takesShow());
        QCOMPARE(Minecraft::running(l, proc.path()), QList<qint64>{ 31 });
        l.flatpak = true;
        QCOMPARE(Minecraft::running(l, proc.path()), QList<qint64>{ 32 });
    }
    void reportsNumbers()
    {
        Reports::Series s;
        QVERIFY(s.isEmpty() && s.points().isEmpty());
        for (int i = 0; i < 10000; ++i)
            s.add(i % 100);
        QCOMPARE(s.average(), 49.5);
        QCOMPARE(s.highest(), 99);
        const QList<double> points = s.points();
        QVERIFY(points.size() >= Reports::Series::most / 2 && points.size() <= Reports::Series::most);
        QVERIFY(std::all_of(points.cbegin(), points.cend(), [](double v) { return v > 10 && v < 99; }));
        QCOMPARE(Reports::low({}), 0);
        QCOMPARE(Reports::low({ 60, 20, 61 }), 20);
        QList<double> fps(198, 60);
        fps << 10 << 20;
        QCOMPARE(Reports::low(fps), 15);
        // Below zero as well
        Reports::Series cold;
        cold.add(-5);
        QCOMPARE(cold.highest(), -5);
    }
    void reportsSaved()
    {
        QTemporaryDir dir;
        Database db;
        QVERIFY(db.open(dir.filePath(u"library.db"_s)));
        for (int i = 0; i < 5; ++i)
            QVERIFY(db.saveReport({ QString::number(i), u"a"_s, 100 + i, 60, R"({"fps":60})" }, 3));
        QVERIFY(db.saveReport({ u"b"_s, u"b"_s, 1, 60, "{}" }, 3));
        Reports reports(&db);
        const QVariantList all = reports.of(u"a"_s);
        QCOMPARE(all.size(), 3);
        QCOMPARE(all.first().toMap().value(u"token"_s).toString(), u"4"_s);
        QCOMPARE(all.first().toMap().value(u"fps"_s).toInt(), 60);
        reports.remove(u"a"_s, u"4"_s);
        QCOMPARE(reports.of(u"a"_s).size(), 2);
        QCOMPARE(reports.of(u"b"_s).size(), 1);

        // A session that's long enough, with what MangoHud wrote
        QDir().mkpath(Performance::folder());
        QByteArray log = "os,cpu\nfps,frametime,c,d,e,f,g,h,i,j,k,l\n";
        for (int i = 0; i < 100; ++i)
            log += (i ? "60" : "12") + QByteArray(",16.6,1,1,1,1,1,1,1,1,1,1\n");
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        const QString file = Performance::folder() + "/report-test_"_L1 + QDateTime::currentDateTime().toString(u"yyyy-MM-dd_HH-mm-ss"_s) + ".csv"_L1;
        write(file, log);
        QSignalSpy made(&reports, &Reports::made);
        reports.follow({ { u"c"_s, { u"t"_s, now - 5, 1 } } });
        reports.follow({ { u"c"_s, { u"t"_s, now - 5, 90 } } });
        reports.follow({});
        QTRY_COMPARE(made.size(), 1);
        const QVariantMap r = reports.of(u"c"_s).first().toMap();
        QCOMPARE(r.value(u"seconds"_s).toInt(), 90);
        QCOMPARE(r.value(u"low"_s).toInt(), 12);
        QCOMPARE(r.value(u"fps"_s).toInt(), 60);
        QCOMPARE(r.value(u"points"_s).toMap().value(u"fps"_s).toList().size(), 100);
        // Too short
        reports.follow({ { u"c"_s, { u"u"_s, now, 20 } } });
        reports.follow({});
        QTest::qWait(100);
        QCOMPARE(made.size(), 1);
        QFile::remove(file);
    }
    void nvidiaAsleep()
    {
        QTemporaryDir dir;
        const QString at = dir.path() + "/sys/bus/pci/devices/0000:01:00."_L1;
        QVERIFY(!Performance::asleep(dir.path()));
        write(at + "1/vendor"_L1, "0x10de\n"); // its sound
        write(at + "1/class"_L1, "0x040300\n");
        write(at + "1/power/runtime_status"_L1, "active\n");
        QVERIFY(!Performance::asleep(dir.path()));
        write(at + "0/vendor"_L1, "0x10de\n");
        write(at + "0/class"_L1, "0x030200\n");
        write(at + "0/power/runtime_status"_L1, "suspended\n");
        QVERIFY(Performance::asleep(dir.path()));
        write(at + "0/power/runtime_status"_L1, "active\n");
        QVERIFY(!Performance::asleep(dir.path()));
    }

    // Steam's own file: only the asked lines may change
    void steamLines()
    {
        const QByteArray file = "\"UserLocalConfigStore\"\n{\n\t\"Broadcast\"\n\t{\n\t\t\"Permissions\"\t\t\"1\"\n\t}\n\t\"Software\"\n\t{\n\t\t\"Valve\"\n\t\t{\n\t\t\t\"Steam\"\n\t\t\t{\n"
            "\t\t\t\t\"apps\"\n\t\t\t\t{\n\t\t\t\t\t\"620\"\n\t\t\t\t\t{\n\t\t\t\t\t\t\"LaunchOptions\"\t\t\"A=\\\"b c\\\" %command%\"\n\t\t\t\t\t\t\"Playtime\"\t\t\"90\"\n\t\t\t\t\t}\n"
            "\t\t\t\t\t\"70\"\n\t\t\t\t\t{\n\t\t\t\t\t\t\"cloud\"\n\t\t\t\t\t\t{\n\t\t\t\t\t\t\t\"LaunchOptions\"\t\t\"not this\"\n\t\t\t\t\t\t}\n\t\t\t\t\t}\n\t\t\t\t}\n\t\t\t}\n\t\t}\n\t}\n}\n";
        QCOMPARE(SteamLines::read(file).value(u"620"_s), u"A=\"b c\" %command%"_s);
        const QString line = u"X=\"1;2\" mangohud %command% -p C:\\x"_s;
        const QByteArray one = SteamLines::written(file, { { u"620"_s, line } });
        QCOMPARE(SteamLines::read(one).value(u"620"_s), line);
        QCOMPARE(one, QByteArray(file).replace("A=\\\"b c\\\" %command%", "X=\\\"1;2\\\" mangohud %command% -p C:\\\\x"));
        // One without the line, and one that isn't there at all
        const QByteArray two = SteamLines::written(file, { { u"70"_s, u"a"_s }, { u"400"_s, u"b"_s } });
        QCOMPARE(SteamLines::read(two), (QHash<QString, QString>{ { u"620"_s, u"A=\"b c\" %command%"_s }, { u"70"_s, u"a"_s }, { u"400"_s, u"b"_s } }));
        QVERIFY(two.contains("\t\t\t\t\t\"400\"\n\t\t\t\t\t{\n\t\t\t\t\t\t\"LaunchOptions\"\t\t\"b\"\n\t\t\t\t\t}\n\t\t\t\t}\n"));
        QVERIFY(two.contains("not this"));
        // Cut off, something else, nothing
        QVERIFY(SteamLines::written(file.chopped(12), { { u"400"_s, u"b"_s } }).isEmpty());
        QVERIFY(SteamLines::written("\"Other\" { }", { { u"620"_s, u"b"_s } }).isEmpty());
        QVERIFY(SteamLines::written({}, { { u"620"_s, u"b"_s } }).isEmpty());
        // On one line, as in the test's own
        QCOMPARE(SteamLines::read(SteamLines::written("\"UserLocalConfigStore\" { \"Software\" { \"Valve\" { \"Steam\" { \"Apps\" { \"620\" { \"Playtime\" \"9\" } } } } } }", { { u"620"_s, u"b"_s } })).value(u"620"_s), u"b"_s);
    }
    void combinesOptions()
    {
        const Extras::Wrap hud{ { u"mangohud"_s, u"gamemoderun"_s }, { { u"MANGOHUD_CONFIG"_s, u"read_cfg,no_display"_s } } };
        QCOMPARE(Extras::combine(hud, {}), u"MANGOHUD_CONFIG=read_cfg,no_display mangohud gamemoderun %command%"_s);
        QCOMPARE(Extras::combine(hud, u"-novid"_s), u"MANGOHUD_CONFIG=read_cfg,no_display mangohud gamemoderun %command% -novid"_s);
        QCOMPARE(Extras::combine(hud, u"FOO=\"a b\" other -- %command% -x"_s), u"MANGOHUD_CONFIG=read_cfg,no_display FOO=\"a b\" other -- mangohud gamemoderun %command% -x"_s);
        QCOMPARE(Extras::combine({}, u" FOO=1  %command% "_s), u"FOO=1  %command%"_s);
        // What had been copied by hand isn't there twice
        QCOMPARE(Extras::without(u"MANGOHUD_CONFIG=\"read_cfg,old\" FOO=1 mangohud %command% -x"_s, hud), u"FOO=1 %command% -x"_s);
        QCOMPARE(Extras::without(Extras::combine(hud, {}), hud), QString());
        QCOMPARE(Extras::without(u"mangohud %command%"_s, {}), u"mangohud %command%"_s);
        const Extras::Wrap scope{ { u"gamescope"_s, u"-f"_s, u"--"_s }, {} };
        QCOMPARE(Extras::without(u"A=1 gamescope -W 100 -- %command%"_s, scope), u"A=1 %command%"_s);
    }
    // From the switch to Steam's file and back out again
    void setsSteamLines()
    {
        QTemporaryDir dir;
        const QString root = dir.path() + "/Steam"_L1, path = root + "/userdata/7/config/localconfig.vdf"_L1;
        const QByteArray file = "\"UserLocalConfigStore\" { \"Software\" { \"Valve\" { \"Steam\" { \"apps\" { \"620\" { \"LaunchOptions\" \"-novid\" } \"70\" { \"Playtime\" \"1\" } } } } } }";
        write(path, file);
        GameModel games;
        for (const QString &app : { u"620"_s, u"70"_s }) {
            Game g;
            g.id = "steam:"_L1 + app;
            g.source = u"steam"_s;
            g.sourceId = app;
            g.installed = true;
            games.put(g);
        }
        Extras::Wrap w{ { u"mangohud"_s }, {} };
        SteamLines lines(&games);
        lines.switches = [&](const Game &) { return w; };
        lines.setSteam({ root, false }, u"7"_s);
        const auto now = [&](const QString &app) { QFile f(path); return f.open(QIODevice::ReadOnly) ? SteamLines::read(f.readAll()).value(app) : QString(); };
        QVERIFY(lines.works());
        QCOMPARE(lines.state(u"steam:620"_s).value(u"own"_s).toString(), QString()); // not read before it's looked at
        lines.look();
        QCOMPARE(lines.state(u"steam:620"_s).value(u"own"_s).toString(), u"-novid"_s);
        lines.set(u"steam:620"_s, true);
        QCOMPARE(now(u"620"_s), u"mangohud %command% -novid"_s);
        QCOMPARE(now(u"70"_s), QString());
        const QStringList copies = QDir(SteamLines::copies()).entryList({ u"localconfig-7-*"_s });
        QCOMPARE(copies.size(), 1);
        QCOMPARE(QFile::permissions(SteamLines::copies() + u'/' + copies.first()) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
        QFile copy(SteamLines::copies() + u'/' + copies.first());
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), file);
        // Another switch
        w.before = { u"gamemoderun"_s };
        lines.apply();
        QCOMPARE(now(u"620"_s), u"gamemoderun %command% -novid"_s);
        // Changed in Steam: that's the user's now
        QTest::qWait(20);
        write(path, QByteArray(file).replace("-novid", "gamemoderun %command% -high"));
        lines.apply();
        QCOMPARE(now(u"620"_s), u"gamemoderun %command% -high"_s);
        QCOMPARE(lines.state(u"steam:620"_s).value(u"own"_s).toString(), u"%command% -high"_s);
        // All of them, and back
        lines.setAll(true);
        QCOMPARE(now(u"70"_s), u"gamemoderun %command%"_s);
        lines.setAll(false);
        QCOMPARE(now(u"70"_s), QString());
        QCOMPARE(now(u"620"_s), u"gamemoderun %command% -high"_s);
        lines.set(u"steam:620"_s, false);
        QCOMPARE(now(u"620"_s), u"%command% -high"_s);
        // Known after a restart as well
        lines.set(u"steam:620"_s, true);
        SteamLines again(&games);
        again.switches = lines.switches;
        again.setSteam({ root, false }, u"7"_s);
        again.look();
        QCOMPARE(again.state(u"steam:620"_s).value(u"set"_s).toBool(), true);
        QCOMPARE(again.state(u"steam:620"_s).value(u"own"_s).toString(), u"%command% -high"_s);
        QVERIFY(!again.state(u"steam:620"_s).value(u"waiting"_s).toBool());
        // Steam from Flathub, and one that isn't there
        again.setSteam({ root, true }, u"7"_s);
    }
    void steamOpen()
    {
        QTemporaryDir proc;
        write(proc.path() + "/12/comm"_L1, "steamwebhelper\n");
        write(proc.path() + "/self/comm"_L1, "steam\n");
        QVERIFY(!Steam::isOpen(proc.path()));
        write(proc.path() + "/13/comm"_L1, "steam\n");
        QVERIFY(Steam::isOpen(proc.path()));
    }
    void trouble()
    {
        const auto first = [](const char *log, Trouble::Facts f = {}) { const QVariantList l = Trouble::look(log, f); return l.isEmpty() ? QString() : l.first().toMap().value(u"action"_s).toString() + u'|' + l.first().toMap().value(u"value"_s).toString(); };
        QCOMPARE(first("all is well\nbye"), QString());
        QCOMPARE(first("0024:err:module:import_dll Library MSVCP140.dll (which is needed by L\"Z:\\\\game.exe\") not found\n0024:err:module:import_dll Library d3dx9_43.dll (which is needed by L\"Z:\\\\game.exe\") not found"), u"components|vcrun2022 d3dx9"_s);
        QCOMPARE(first("0024:err:module:import_dll Library engine.dll (which is needed by L\"Z:\\\\game.exe\") not found"), u"check|"_s);
        QCOMPARE(first("/bin/sh: line 1: mangohud: command not found"), u"options|"_s);
        QCOMPARE(first("/bin/sh: 1: gamemoderun: not found"), u"options|"_s);
        QCOMPARE(first("/bin/sh: 1: /home/me/game: Permission denied"), u"allow|"_s);
        QCOMPARE(first("[S_API FAIL] SteamAPI_Init() failed; no appID found."), u"steam|"_s);
        Trouble::Facts f;
        f.steam = true;
        QCOMPARE(first("[S_API FAIL] SteamAPI_Init() failed; no appID found.", f), QString());
        QVERIFY(Trouble::look("./game: error while loading shared libraries: libfoo.so.1: cannot open shared object file", {}).first().toMap().value(u"text"_s).toString().contains("libfoo.so.1"_L1));
        QVERIFY(!Trouble::look("err:   DXVK: No adapters found. Please check your device filter settings", {}).isEmpty());
        f = {};
        f.windows = true;
        QCOMPARE(first("wine: Unhandled page fault on read access to 0000000000000000", f), u"proton|"_s);
        f.space = 5;
        QCOMPARE(first("", f), u"storage|"_s);
        f = {};
        f.minecraft = true;
        QVERIFY(!Trouble::look("[main/ERROR]: Incompatible mods found!", f).isEmpty());
        QVERIFY(Trouble::look("Description: Ticking entity\n", f).first().toMap().value(u"text"_s).toString().contains("Ticking entity"_L1));
        QVERIFY(Trouble::look("Setting user: x\nStopping!", f).isEmpty());
        QCOMPARE(Trouble::excerpt("\x1b[31mone\x1b[0m\n\ntwo\n0024:fixme:ntdll:x\ntwo\nthree"), QStringList({ u"one"_s, u"two"_s, u"three"_s }));
        QCOMPARE(Trouble::excerpt(QByteArray("a\nb\n").repeated(100), 4).size(), 4);
        QCOMPARE(Trouble::missing(u"A=1 B=\"c d\" surely-not-there -f -- %command%"_s), QStringList{ u"surely-not-there"_s });
        QCOMPARE(Trouble::missing(u"A=1 sh %command%"_s), QStringList());
        QCOMPARE(Trouble::missing(u"-novid"_s), QStringList());
        QTemporaryDir dir;
        write(dir.path() + "/l"_L1, QByteArray(4000, 'a') + QByteArray(4000, 'b'));
        const QByteArray some = Trouble::read(dir.path() + "/l"_L1, 400);
        QVERIFY(some.size() == 401 && some.startsWith('a') && some.endsWith('b'));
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
        QCOMPARE(names, QStringList({ u"Hollow Knight"_s, u"Portal 2"_s, u"Proton Experimental"_s,
                                      u"Steam Linux Runtime 3.0 (sniper)"_s, u"Steamworks Common Redistributables"_s }));
        for (const Game &g : games) {
            if (g.kind == "tool"_L1)
                continue;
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
    // A Steam game that's gone before anyone could see it run
    void steamCrash()
    {
        const QString logs = m_home.path() + "/.local/share/Steam/logs"_L1, bin = m_home.path() + "/crash-bin"_L1;
        QVERIFY(QDir().mkpath(logs) && QDir().mkpath(bin));
        auto write = [](const QString &path, const QByteArray &text) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(text);
            f.close();
            f.setPermissions(f.permissions() | QFile::ExeOwner);
        };
        const QString games = logs + "/gameprocess_log.txt"_L1, console = logs + "/console_log.txt"_L1;
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", bin.toUtf8() + ':' + path);
        Library lib;
        QSignalSpy failed(&lib, &Library::stumbled);
        QTRY_VERIFY(!lib.get(u"steam:620"_s).isEmpty());
        // What's in there from an earlier start doesn't count; another game's lines don't either
        write(games, "[t] AppID 620 adding PID 1 as a tracked process\n[t] Remove 620 from running list\n");
        write(bin + "/steam"_L1, "#!/bin/sh\nsleep 1\necho '[t] Remove 6200 from running list' >> " + games.toUtf8()
              + "\nsleep 1\necho '[t] AppID 620 adding PID 9 as a tracked process' >> " + games.toUtf8() + "\necho '[t] Remove 620 from running list' >> " + games.toUtf8() + "\n");
        QElapsedTimer t;
        t.start();
        QCOMPARE(lib.play(u"steam:620"_s), QString());
        QCOMPARE(lib.get(u"steam:620"_s).value(u"state"_s).toString(), u"starting"_s);
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 8000);
        QVERIFY2(t.elapsed() >= 1900 && t.elapsed() < 5000, qPrintable(QString::number(t.elapsed())));
        QVERIFY(failed.first().last().toString().contains(u"closed right after"_s));
        QCOMPARE(lib.get(u"steam:620"_s).value(u"state"_s).toString(), QString());
        // Steam gives up itself
        write(bin + "/steam"_L1, "#!/bin/sh\necho '[t] GameAction [AppID 620, ActionID 2] : LaunchApp failed with AppError_53' >> " + console.toUtf8() + "\n");
        lib.play(u"steam:620"_s);
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 2, 5000);
        QVERIFY(failed.last().last().toString().contains(u"couldn't start"_s));
        // Not waiting any longer
        write(bin + "/steam"_L1, "#!/bin/sh\n");
        lib.play(u"steam:620"_s);
        lib.stop(u"steam:620"_s);
        QCOMPARE(lib.get(u"steam:620"_s).value(u"state"_s).toString(), QString());

        // Steam's helper, as when uninstalling, isn't the game; the game is
        for (const bool helper : { true, false }) {
            QProcess p;
            p.start(u"sh"_s, QStringList{ u"-c"_s, u"sleep 20; :"_s, u"reaper"_s, u"SteamLaunch"_s, u"AppId=620"_s } + (helper ? QStringList{ u"Install=1"_s, u"--"_s, u"/s/legacycompat/iscriptevaluator.exe"_s } : QStringList{ u"--"_s, u"/games/portal2"_s }));
            QVERIFY(p.waitForStarted());
            if (helper) {
                lib.rescan();
                QTest::qWait(6000); // longer than it looks again
                QCOMPARE(lib.get(u"steam:620"_s).value(u"state"_s).toString(), QString());
            } else {
                QTRY_COMPARE_WITH_TIMEOUT(lib.get(u"steam:620"_s).value(u"state"_s).toString(), u"running"_s, 12000);
            }
            p.kill();
            p.waitForFinished();
        }
        QTRY_COMPARE_WITH_TIMEOUT(lib.get(u"steam:620"_s).value(u"state"_s).toString(), QString(), 12000);

        // While Steam is at work it goes on being waited for
        const auto busy = Steam::progress({ "[t] GameAction [AppID 620, ActionID 1] : LaunchApp changed task to ProcessingShaderCache with \"\"" }, u"620"_s);
        QVERIFY(busy.active && !busy.done && !busy.ended && !busy.failed);
        QVERIFY(Steam::progress({ "[t] GameAction [AppID 620, ActionID 1] : LaunchApp changed task to Completed with \"\"" }, u"620"_s).done);
        QDir(logs).removeRecursively();
        qputenv("PATH", path);
    }

    // Steam's own helper runs like a game, before a first start and when uninstalling
    void installScripts()
    {
        QTemporaryDir proc;
        const auto put = [&](const char *pid, QByteArray args) { write(proc.path() + u'/' + QLatin1String(pid) + "/cmdline"_L1, args.replace('|', '\0')); };
        put("10", "/s/ubuntu12_32/reaper|SteamLaunch|AppId=620|Install=1|--|/s/proton|run|/s/legacycompat/iscriptevaluator.exe|legacycompat\\evaluatorscript_620.vdf|");
        put("11", "/s/ubuntu12_32/reaper|SteamLaunch|AppId=400|--|/s/proton|waitforexitandrun|/s/legacycompat/iscriptevaluator.exe|--uninstall|");
        put("12", "/s/ubuntu12_32/reaper|SteamLaunch|AppId=70|--|/s/proton|waitforexitandrun|/games/hl.exe|-install=x|");
        const Processes::Running r = Processes::scan(proc.path());
        QCOMPARE(r.steam.keys(), QStringList{ u"70"_s });
        QCOMPARE(r.settingUp, (QSet<QString>{ u"620"_s, u"400"_s }));
        QVERIFY(Steam::progress({ "[t] GameAction [AppID 620, ActionID 1] : LaunchApp changed task to ProcessingInstallScript with \"\"" }, u"620"_s).script);
    }

    void ownedJson()
    {
        bool ok = false;
        const QList<Game> g = Steam::parseOwned(R"({"response":{"game_count":2,"games":[
            {"appid":620,"name":"Portal 2","playtime_forever":120,"rtime_last_played":7},
            {"appid":2348590,"name":"Proton 8.0","playtime_forever":0}]}})", &ok);
        QVERIFY(ok);
        QCOMPARE(g.size(), 2);
        QCOMPARE(g.first().playtime, 7200);
        Steam::parseOwned(R"({"response":{}})", &ok); // private profile
        QVERIFY(!ok);
        Steam::parseOwned("<html>", &ok);
        QVERIFY(!ok);
    }
    void appInfoFile_data()
    {
        QTest::addColumn<int>("version");
        QTest::newRow("28") << 28;
        QTest::newRow("29") << 29;
    }
    void appInfoFile()
    {
        QFETCH(int, version);
        const QString path = m_home.path() + "/appinfo.vdf"_L1;
        const QByteArray data = appInfo(version, { { "620", "Portal 2", "Game" }, { "7", "Tunes", "Music" } });
        write(path, data);
        const auto apps = AppInfo::load(path);
        QCOMPARE(apps.size(), 2);
        QCOMPARE(apps[u"620"_s].name, u"Portal 2"_s);
        QCOMPARE(apps[u"7"_s].type, u"music"_s);
        // Cut short anywhere, it gives what it can and nothing worse
        for (qsizetype n = 0; n < data.size(); n += 3) {
            write(path, data.left(n));
            AppInfo::load(path);
        }
    }
    void kinds()
    {
        QList<Game> games;
        for (const char *line : { "1|Aria", "2|Aria Soundtrack", "3|Ghost OST", "4|Lost Coast", "5|Blender", "6|Proton 9.0", "7|Named Soundtrack The Game",
                                "8|The Dota 2 Remixes EP", "9|Mafia: Definitive Edition - Official Score", "10|Circles EP: Frostpunk Edition", "11|Sam EP 2", "12|In the music folder", "13|Final Score" }) {
            Game g;
            g.sourceId = QString::fromLatin1(line).section(u'|', 0, 0);
            g.name = QString::fromLatin1(line).section(u'|', 1);
            games << g;
        }
        games[3].kind = u"tool"_s;
        games[3].kindOwn = true; // moved by hand
        games[11].kind = u"soundtrack"_s;
        games[11].installed = true;
        write(m_steam + "/appcache/appinfo.vdf"_L1, appInfo(29, { { "1", "Aria", "Music" }, { "4", "Lost Coast", "Game" },
                                                                 { "5", "Blender", "Application" }, { "7", "Named", "game" }, { "10", "Circles", "DLC" }, { "12", "x", "DLC" } }));
        Steam::applyKind(games, m_steam);
        QStringList kinds;
        for (const Game &g : games)
            kinds << g.kind;
        QCOMPARE(kinds, QStringList({ u"soundtrack"_s, u"soundtrack"_s, u"soundtrack"_s, u"tool"_s, u"tool"_s, u"tool"_s, u"game"_s,
                                       u"soundtrack"_s, u"soundtrack"_s, u"soundtrack"_s, u"game"_s, u"soundtrack"_s, u"game"_s }));
    }

    // A library made by the first version opens with everything in it.
    void upgradesLibrary()
    {
        const QString path = m_home.path() + "/old.db"_L1;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, u"old"_s);
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec(u"CREATE TABLE games (id TEXT PRIMARY KEY, source TEXT NOT NULL, source_id TEXT, name TEXT NOT NULL,"
                           "installed INTEGER, size INTEGER, cover TEXT, hero TEXT, logo TEXT, path TEXT, options TEXT, workdir TEXT,"
                           "playtime INTEGER, last_played INTEGER, added INTEGER, favorite INTEGER, hidden INTEGER)"_s));
            QVERIFY(q.exec(u"INSERT INTO games VALUES ('own:1','own','','Old',1,0,'','','','/x','-w','',4200,7,8,1,0)"_s));
            QVERIFY(q.exec(u"PRAGMA user_version=1"_s));
            db.close();
        }
        QSqlDatabase::removeDatabase(u"old"_s);
        for (int i = 0; i < 2; ++i) { // and a second time
            Database db;
            QVERIFY2(db.open(path), qPrintable(db.error()));
            QList<Game> games = db.games();
            QCOMPARE(games.size(), 1);
            QCOMPARE(games.first().playtime, 4200);
            QVERIFY(games.first().favorite);
            QCOMPARE(games.first().kind, u"game"_s);
            games.first().proton = u"GE-Proton"_s;
            QVERIFY(db.save(games.first()));
            QCOMPARE(db.games().first(), games.first());
        }
    }

    void yaml()
    {
        const QVariantMap y = Yaml::parse(uR"(# a comment
game:
  args: -windowed 'two words' --name="a: b" and so on until the line gets too long
    and goes on here
  exe: drive_c/Games/It's here/game.exe
  prefix: '/home/me/it''s: a #folder'
  launch_configs:
  - exe: other.exe
    name: Other
  - plain
script: null
system:
  env:
    DXVK_HUD: fps
    "WINE\x44LL": "a\tb\u00e4 \
      c"
  flags: {}
last: 'wrapped
  text'
)"_s);
        const QVariantMap game = y[u"game"_s].toMap();
        QCOMPARE(game[u"args"_s].toString(), u"-windowed 'two words' --name=\"a: b\" and so on until the line gets too long and goes on here"_s);
        QCOMPARE(game[u"exe"_s].toString(), u"drive_c/Games/It's here/game.exe"_s);
        QCOMPARE(game[u"prefix"_s].toString(), u"/home/me/it's: a #folder"_s);
        QCOMPARE(game[u"launch_configs"_s].toList().value(0).toMap()[u"name"_s].toString(), u"Other"_s);
        QCOMPARE(game[u"launch_configs"_s].toList().value(1).toString(), u"plain"_s);
        QCOMPARE(y[u"system"_s].toMap()[u"env"_s].toMap()[u"DXVK_HUD"_s].toString(), u"fps"_s);
        QCOMPARE(y[u"system"_s].toMap()[u"env"_s].toMap()[u"WINEDLL"_s].toString(), u"a\tb\u00e4 c"_s);
        QCOMPARE(y[u"last"_s].toString(), u"wrapped text"_s);
        for (const QString &odd : { u"a:\n\tb"_s, u"'"_s, u"- - -\n -"_s, u"a: \"\\"_s, u": :\n  :"_s, u"a:\n  - b:\n c"_s })
            Yaml::parse(odd); // comes back at all
    }

    // ---- Calibration

    void calibration()
    {
        Calibration c;
        // Sticks rest in the middle, one trigger at the bottom and one in the middle
        c.begin({ 0, 0, -32768, 0, 0, 0 });
        qint64 t = 0;
        auto tap = [&](int b) { c.button(b, true, t); t += 50; c.button(b, false, t); t += 50; };
        auto push = [&](int a, int v, int rest) { c.axis(a, v / 2, t); c.axis(a, v, t); t += 50; c.axis(a, rest, t); t += 50; };
        tap(3); // a
        tap(3); // the same again isn't taken
        QCOMPARE(c.note(), u"used:a"_s);
        QCOMPARE(c.step(), 1);
        tap(1); tap(0); tap(2);
        for (int v : { 1, 4, 8, 2 }) { c.hat(0, v, t); c.hat(0, 0, t); }
        tap(4); tap(5);
        // A trigger that is a button too: how far it's pressed counts
        c.button(6, true, t); push(2, 32767, -32768); c.button(6, false, t);
        push(5, 32767, 0);
        tap(8); tap(9);
        QCOMPARE(c.step(), 14); // guide
        c.button(10, true, t);
        c.tick(t + 500);
        QCOMPARE(c.holding(t + 500), 0.5);
        c.tick(t + 1000); // held: skipped
        QCOMPARE(c.step(), 15);
        c.button(10, false, t + 1100);
        QCOMPARE(c.step(), 15); // letting go is not an answer
        t += 2000;
        tap(11); tap(12);
        tap(7);
        QCOMPARE(c.note(), u"stick"_s);
        push(0, 32767, 0);
        push(0, -32767, 0);
        QCOMPARE(c.note(), u"used:leftx"_s);
        push(1, -32767, 0); // upside down
        push(3, 32767, 0);
        QVERIFY(!c.done());
        push(4, 32767, 0);
        QVERIFY(c.done());
        QCOMPARE(c.mapping(u"G"_s, u"My, Pad"_s), u"G,My  Pad,a:b3,b:b1,x:b0,y:b2,dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,"
                 "leftshoulder:b4,rightshoulder:b5,lefttrigger:a2,righttrigger:+a5,back:b8,start:b9,leftstick:b11,rightstick:b12,"
                 "leftx:a0,lefty:a1~,rightx:a3,righty:a4,platform:Linux,"_s);
    }
    // A worn trigger that doesn't come back to where it started
    void calibrationRecovers()
    {
        Calibration c;
        c.begin({ -32768 });
        for (int b : { 0, 1 }) { c.button(b, true, 0); c.button(b, false, 0); }
        c.axis(0, 32767, 100);
        c.axis(0, 0, 200); // stays halfway
        c.tick(1200);
        QCOMPARE(c.step(), 3); // taken for holding
        c.tick(5000);
        c.button(2, true, 5100);
        c.button(2, false, 5200);
        QCOMPARE(c.step(), 4);
    }
    void calibrationNeedsConfirm()
    {
        Calibration c;
        c.begin({});
        c.button(0, true, 0);
        c.tick(1500);
        c.button(0, false, 1600);
        QCOMPARE(c.step(), 0);
        QCOMPARE(c.note(), u"needed"_s);
    }

    // ---- Info and pictures

    void plainNames()
    {
        QCOMPARE(Online::plainName(u"Portal™ 2"_s), Online::plainName(u"PORTAL 2"_s));
        QCOMPARE(Online::plainName(u"Batman™"_s), Online::plainName(u"Batman"_s));
        QCOMPARE(Online::plainName(u"NieR:Automata"_s), Online::plainName(u"nier automata"_s));
        QVERIFY(Online::plainName(u"Portal 2"_s) != Online::plainName(u"Portal"_s));
        QCOMPARE(Online::plainName(u"原神"_s), u"原神"_s);
    }

    void online()
    {
        QByteArray png;
        {
            QImage img(60, 90, QImage::Format_RGB32);
            img.fill(Qt::red);
            QBuffer b(&png);
            b.open(QIODevice::WriteOnly);
            img.save(&b, "PNG");
        }
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QByteArrayList asked;
        QByteArray at = "http://127.0.0.1:" + QByteArray::number(server.serverPort());
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *s = server.nextPendingConnection();
            auto got = std::make_shared<QByteArray>();
            connect(s, &QTcpSocket::readyRead, s, [&, s, got] {
                *got += s->readAll();
                const qsizetype head = got->indexOf("\r\n\r\n");
                if (head < 0)
                    return;
                static const QRegularExpression length(u"content-length: (\\d+)"_s, QRegularExpression::CaseInsensitiveOption);
                if (got->size() - head - 4 < length.match(QString::fromLatin1(got->left(head))).captured(1).toLongLong())
                    return;
                const QByteArray path = got->split(' ').value(1), body = got->mid(head + 4);
                asked << path + (body.isEmpty() ? "" : " | " + body);
                QByteArray out;
                int status = 200;
                if (path.startsWith("/store/api/appdetails") && path.contains("appids=70&"))
                    out = R"({"70":{"success":true,"data":{"name":"Half-Life","short_description":"Crowbars &amp; crabs","developers":["Valve"],
                          "publishers":["Valve"],"genres":[{"id":"1","description":"Action"}],"release_date":{"coming_soon":false,"date":"8 Nov, 1998"},
                          "metacritic":{"score":96},"screenshots":[{"id":0,"path_thumbnail":"t.jpg","path_full":"f.jpg"}]}}})";
                else if (path.startsWith("/store/api/appdetails"))
                    out = R"({"367520":{"success":false}})";
                else if (path.startsWith("/store/tagdata"))
                    out = R"([{"tagid":19,"name":"Action"},{"tagid":122,"name":"RPG"}])";
                else if (path.startsWith("/store/api/storesearch"))
                    out = path.contains("Half") ? R"({"total":2,"items":[{"type":"app","name":"Half-Life 2","id":220},{"type":"app","name":"Half-Life®","id":70}]})" : R"({"total":0,"items":[]})";
                else if (path.startsWith("/steam/IStoreBrowseService") && path.contains("include_assets%22%3Afalse"))
                    out = R"({"response":{"store_items":[{"appid":620,"success":1,"tagids":[19]},{"appid":367520,"success":1,"type":11},{"appid":70,"success":1,"tags":[{"tagid":122,"weight":9},{"tagid":5,"weight":8},{"tagid":19,"weight":7}]}]}})";
                else if (path.startsWith("/steam/IStoreBrowseService"))
                    out = R"({"response":{"store_items":[{"appid":70,"assets":{"asset_url_format":"steam/apps/70/${FILENAME}?t=1",
                          "library_capsule":"abc/library_capsule.jpg","library_hero":"library_hero.jpg"}}]}})";
                else if (path.startsWith("/twitch"))
                    out = body.contains("client_secret=good") ? R"({"access_token":"tok","expires_in":5000})" : R"({"status":403})";
                else if (path == "/igdb/games")
                    out = got->contains("Bearer tok") && body.contains("fields name,summary") ? R"([{"id":9,"name":"Old Thing","summary":"Gone.","first_release_date":0,
                          "involved_companies":[{"company":{"name":"A"},"developer":true},{"company":{"name":"B"},"publisher":true}],"total_rating":71.6}])" : R"([{"id":9,"name":"Old Thing"}])";
                else if (path.startsWith("/grid/search"))
                    { status = got->contains("Bearer key") ? 200 : 401; out = R"({"success":true,"data":[{"id":5,"name":"Half-Life: Legacy Edition","release_date":1096934400,"types":["steam"]},{"id":6,"name":"Half-Life"}]})"; }
                else if (path.startsWith("/grid/grids/steam/70"))
                    out = R"({"success":true,"page":0,"total":60,"limit":50,"data":[{"url":")" + at + R"(/pic/one","thumb":"x","author":{"name":"Ann"}}]})";
                else if (path.startsWith("/grid/grids/game/5?"))
                    out = R"({"success":true,"page":0,"total":1,"limit":50,"data":[{"url":"y","thumb":"x","author":{"name":"Bo"}}]})";
                else if (path.startsWith("/cdn/") && !path.contains("logo"))
                    out = png;
                else if (path.startsWith("/pic/"))
                    out = png + "2";
                else
                    status = 404;
                s->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nConnection: close\r\nContent-Length: " + QByteArray::number(out.size()) + "\r\n\r\n" + out);
                s->disconnectFromHost();
            });
        });
        qputenv("PELIHALLI_ONLINE_API", at);
        write(m_home.path() + "/hl/hl.sh"_L1, "x");
        const QString folder = m_home.path() + "/.local/share/pelihalli/art"_L1;
        QString id;
        {
            Library lib;
            QTRY_VERIFY(lib.ready());
            Online *o = lib.online();
            QSignalSpy failed(&lib, &Library::failed), message(&lib, &Library::message);

            // An own game is recognised by its name, and gets Steam's info and pictures
            id = lib.saveOwn({}, { { u"path"_s, m_home.path() + "/hl/hl.sh"_L1 }, { u"name"_s, u"Half Life"_s } });
            QTRY_COMPARE_WITH_TIMEOUT(o->info(id)[u"state"_s].toString(), u"ready"_s, 15000);
            QCOMPARE(o->info(id)[u"description"_s].toString(), u"Crowbars & crabs"_s);
            QCOMPARE(o->info(id)[u"match"_s].toString(), u"steam:70"_s);
            QCOMPARE(o->info(id)[u"score"_s].toInt(), 96);
            QTRY_VERIFY(game(lib, id)->foundCover.startsWith(folder));
            QTRY_VERIFY(!game(lib, id)->foundHero.isEmpty());
            QVERIFY(QFile::exists(game(lib, id)->foundCover));

            // What Steam's list on the disk doesn't know, its store does; a scan keeps it
            QTRY_COMPARE(game(lib, u"steam:367520"_s)->kind, u"soundtrack"_s);
            QCOMPARE(game(lib, u"steam:620"_s)->kind, u"game"_s);
            lib.rescan();
            QTRY_VERIFY(!lib.scanning());
            QCOMPARE(game(lib, u"steam:367520"_s)->kind, u"soundtrack"_s);

            QTRY_COMPARE(o->tags(id), (QStringList{ u"RPG"_s, u"Action"_s }));
            QCOMPARE(o->tags(u"steam:620"_s), QStringList{ u"Action"_s });

            // Keys are tried before they're kept
            o->setGridKey(u"wrong"_s);
            QTRY_COMPARE(failed.count(), 1);
            QVERIFY(!o->hasGridKey());
            o->setGridKey(u"key"_s);
            QTRY_VERIFY(o->hasGridKey());

            // Choosing another picture, and going back
            o->searchPictures(id, u"cover"_s);
            QTRY_COMPARE(o->pictures()[u"state"_s].toString(), u"ready"_s);
            const QVariantList list = o->pictures()[u"list"_s].toList();
            QCOMPARE(list.size(), 2);
            QCOMPARE(list[0].toMap()[u"about"_s].toString(), u"Steam"_s);
            QCOMPARE(list[1].toMap()[u"about"_s].toString(), u"Ann"_s);
            QVERIFY(o->pictures()[u"more"_s].toBool());
            const QString before = game(lib, id)->art(u"cover");
            o->usePicture(id, u"cover"_s, list[1].toMap()[u"url"_s].toString());
            QTRY_VERIFY(game(lib, id)->art(u"cover") != before);
            o->useFile(id, u"cover"_s, m_home.path() + "/hl/hl.sh"_L1); // not a picture
            QCOMPARE(failed.count(), 2);
            QVERIFY(!game(lib, id)->chosenCover.isEmpty());
            o->resetPicture(id, u"cover"_s);
            QCOMPARE(game(lib, id)->art(u"cover"), before);

            // SteamGridDB can have several games for one, and the right one is up to you
            o->searchGridGames(u"half life"_s);
            QTRY_COMPARE(o->gridGames()[u"state"_s].toString(), u"ready"_s);
            const QVariantMap legacy = o->gridGames()[u"list"_s].toList().value(0).toMap();
            QCOMPARE(legacy[u"about"_s].toString(), u"2004  ·  on Steam"_s);
            o->setGridGame(id, legacy[u"id"_s].toString(), legacy[u"name"_s].toString());
            QCOMPARE(lib.get(id)[u"gridName"_s].toString(), u"Half-Life: Legacy Edition"_s);
            o->searchPictures(id, u"cover"_s);
            QTRY_COMPARE(o->pictures()[u"state"_s].toString(), u"ready"_s);
            QCOMPARE(o->pictures()[u"list"_s].toList().size(), 1); // only that game's
            QCOMPARE(o->pictures()[u"list"_s].toList()[0].toMap()[u"about"_s].toString(), u"Bo"_s);
            o->setGridGame(id, u"5/../x"_s, u"x"_s); // not a number
            QCOMPARE(lib.get(id)[u"gridId"_s].toString(), u"5"_s);
            o->setGridGame(id, {}, {});
            o->searchPictures(id, u"cover"_s);
            QTRY_COMPARE(o->pictures()[u"state"_s].toString(), u"ready"_s);
            QCOMPARE(o->pictures()[u"list"_s].toList().size(), 2);

            // A game from Epic brings its cover and a description; Steam doesn't know this one
            Game shop;
            shop.id = u"epic:Zed"_s; shop.source = u"epic"_s; shop.sourceId = u"Zed"_s; shop.name = u"Zed"_s;
            shop.details = QByteArray(R"({"description":"All letters.","developers":"Z","cover":"PIC"})").replace("PIC", at + "/pic/zed");
            lib.mergeStore(u"epic"_s, { shop.id }, { shop });
            QTRY_VERIFY(!game(lib, shop.id)->foundCover.isEmpty()); // without being opened
            QCOMPARE(o->info(shop.id)[u"state"_s].toString(), QString());
            o->open(shop.id);
            QTRY_COMPARE_WITH_TIMEOUT(o->info(shop.id)[u"state"_s].toString(), u"ready"_s, 15000);
            QCOMPARE(o->info(shop.id)[u"source"_s].toString(), u"Epic Games"_s);
            QCOMPARE(o->info(shop.id)[u"description"_s].toString(), u"All letters."_s);

            Game thin = shop;
            thin.id = u"epic:Old"_s; thin.sourceId = u"Old"_s; thin.name = u"Old Thing™"_s;
            lib.mergeStore(u"epic"_s, { shop.id, thin.id }, { shop, thin });
            o->open(thin.id);
            QTRY_COMPARE_WITH_TIMEOUT(o->info(thin.id)[u"source"_s].toString(), u"Epic Games"_s, 15000);

            // A game Steam no longer sells comes from IGDB
            o->setIgdbKeys(u"id"_s, u"bad"_s);
            QTRY_COMPARE(failed.count(), 3);
            QVERIFY(!o->hasIgdbKeys());
            o->setIgdbKeys(u"id"_s, u"good"_s);
            QTRY_VERIFY(o->hasIgdbKeys() && QFile::exists(m_home.path() + "/.config/pelihalli/igdb-keys"_L1));
            o->open(u"steam:367520"_s);
            QTRY_COMPARE_WITH_TIMEOUT(o->info(u"steam:367520"_s)[u"state"_s].toString(), u"ready"_s, 15000);
            QCOMPARE(o->info(u"steam:367520"_s)[u"developers"_s].toString(), u"A"_s);
            QCOMPARE(o->info(u"steam:367520"_s)[u"score"_s].toInt(), 72);

            // With IGDB there, the source that knows more is shown: IGDB for one, still Epic for the other
            o->open(thin.id);
            QTRY_COMPARE_WITH_TIMEOUT(o->info(thin.id)[u"source"_s].toString(), u"IGDB"_s, 15000);
            QCOMPARE(o->info(thin.id)[u"match"_s].toString(), u"igdb:9"_s);
            o->open(shop.id);
            QTRY_COMPARE_WITH_TIMEOUT(o->info(shop.id)[u"state"_s].toString(), u"ready"_s, 15000);
            QCOMPARE(o->info(shop.id)[u"source"_s].toString(), u"Epic Games"_s);
            QVERIFY(Online::richness({ { u"description"_s, QString(400, u'x') } }) > Online::richness({ { u"description"_s, u"x"_s }, { u"genres"_s, u"x"_s } }));

            o->setMatch(id, u"none"_s);
            QCOMPARE(o->info(id)[u"state"_s].toString(), u"none"_s);
            QVERIFY(game(lib, id)->art(u"cover").isEmpty());
            o->setMatch(id, u"igdb:9"_s);
            QTRY_COMPARE(o->info(id)[u"name"_s].toString(), u"Old Thing"_s);
        }
        asked.clear();
        {
            Library lib; // remembered, so nothing is asked again
            QTRY_VERIFY(lib.ready());
            QCOMPARE(lib.online()->info(id)[u"name"_s].toString(), u"Old Thing"_s);
            lib.online()->open(id);
            lib.online()->open(u"steam:367520"_s);
            QTest::qWait(300);
            for (const QByteArray &a : asked)
                if (!a.contains("tagdata") && !a.contains("term=Zed") && !a.contains("term=Old")) // tags still come in
                    QVERIFY2(!a.startsWith("/store") && !a.startsWith("/igdb"), a);
            // Turned off, even a new game stays unknown
            QSettings().setValue(u"online"_s, false);
            asked.clear();
            const QString other = lib.saveOwn({}, { { u"path"_s, m_home.path() + "/hl/hl.sh"_L1 }, { u"name"_s, u"Half-Life"_s } });
            QTest::qWait(200);
            QVERIFY(asked.isEmpty());
            QSettings().setValue(u"online"_s, true);
            lib.removeOwn(other);
            lib.removeOwn(id);
            QVERIFY(!QDir(folder + u'/' + QString(id).replace(u':', u'-')).exists());
            lib.online()->setGridKey({});
            lib.online()->setIgdbKeys({}, {});
        }
        qputenv("PELIHALLI_ONLINE_API", "http://127.0.0.1:1");
    }

    // ---- Proton

    // The slashes are escaped because moc takes // in a raw string for a comment.
    void protonReleases()
    {
        bool ok = false;
        const auto list = Proton::parseReleases(R"([
            {"tag_name":"GE-Proton11-2","published_at":"2026-12-01T10:00:00Z","assets":[
              {"name":"GE-Proton11-2-aarch64.tar.gz","browser_download_url":"http:\/\/x/arm","size":1},
              {"name":"GE-Proton11-2-aarch64.sha512sum","browser_download_url":"http:\/\/x/armsum"},
              {"name":"GE-Proton11-2.sha512sum","browser_download_url":"http:\/\/x/sum"},
              {"name":"GE-Proton11-2.tar.gz","browser_download_url":"http:\/\/x/a","size":5,"digest":"sha256:AB"}]},
            {"tag_name":"dwproton-11.0-17","prerelease":true,"assets":[
              {"name":"dwproton-11.0-17-x86_64.tar.xz","browser_download_url":"http:\/\/x/d"},
              {"name":"dwproton-11.0-17-x86_64.sha512sum","browser_download_url":"http:\/\/x/ds"}]},
            {"tag_name":"../evil","assets":[{"name":"a.tar.gz","browser_download_url":"http:\/\/x/e"}]},
            {"tag_name":"source-only","assets":[]}])", &ok);
        QVERIFY(ok);
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[0].url, u"http://x/a"_s);
        QCOMPARE(list[0].sumUrl, u"http://x/sum"_s);
        QCOMPARE(list[0].sha256, u"ab"_s);
        QCOMPARE(list[0].date, u"2026-12-01"_s);
        QVERIFY(list[1].preview);
        Proton::parseReleases(R"({"message":"rate limit"})", &ok);
        QVERIFY(!ok);
    }

    void protonInstall()
    {
        // A small build, packed for real
        const QString work = m_home.path() + "/pack"_L1;
        write(work + "/dwproton-1.0-1-x86_64/proton"_L1, "#!/bin/sh\n");
        write(work + "/dwproton-1.0-1-x86_64/toolmanifest.vdf"_L1, "\"manifest\" { }");
        write(work + "/dwproton-1.0-1-x86_64/compatibilitytool.vdf"_L1,
              "\"compatibilitytools\" { \"compat_tools\" { \"dw\" { \"display_name\" \"dwproton-1.0-1\" } } }");
        QCOMPARE(QProcess::execute(u"tar"_s, { u"-C"_s, work, u"-cJf"_s, work + "/a.tar.xz"_L1, u"dwproton-1.0-1-x86_64"_s }), 0);
        QFile f(work + "/a.tar.xz"_L1);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray archive = f.readAll();
        const QByteArray sum = QCryptographicHash::hash(archive, QCryptographicHash::Sha512).toHex();

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const QByteArray at = "http://127.0.0.1:" + QByteArray::number(server.serverPort());
        QByteArray list = "[";
        for (const char *tag : { "dwproton-1.0-1", "bad", "slow" })
            list += QByteArray(list.size() > 1 ? "," : "") + "{\"tag_name\":\"" + tag + "\",\"assets\":[{\"name\":\"x.tar.xz\",\"size\":"
                  + QByteArray::number(archive.size()) + ",\"browser_download_url\":\"" + at + "/file/" + tag + "\"},"
                    "{\"name\":\"x.sha512sum\",\"browser_download_url\":\"" + at + "/sum/" + tag + "\"}]}";
        list += "]";
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *s = server.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [&, s] {
                const QByteArray path = s->readAll().split(' ').value(1);
                const QByteArray body = path.startsWith("/dw") ? list
                                      : path.startsWith("/file/") ? archive
                                      : path == "/sum/bad" ? QByteArray(128, '0') : sum + "  x.tar.xz\n";
                s->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n");
                if (path == "/file/slow") {
                    s->write(body.left(100));
                    return; // and never the rest
                }
                s->write(body);
                s->disconnectFromHost();
            });
        });
        qputenv("PELIHALLI_PROTON_API", at);

        Proton proton;
        QSignalSpy failed(&proton, &Proton::failed), message(&proton, &Proton::message);
        const QString tools = m_steam + "/compatibilitytools.d"_L1;
        proton.fetch(u"dw"_s);
        QTRY_COMPARE(proton.releases()[u"dw"_s].toMap()[u"state"_s].toString(), u"ready"_s);

        proton.install(u"dw"_s, u"slow"_s);
        proton.install(u"dw"_s, u"dwproton-1.0-1"_s); // waits its turn
        QCOMPARE(proton.jobs().size(), 2);
        QTRY_COMPARE(proton.jobs()[u"slow"_s].toMap()[u"step"_s].toString(), u"downloading"_s);
        QCOMPARE(proton.jobs()[u"dwproton-1.0-1"_s].toMap()[u"step"_s].toString(), u"waiting"_s);
        QTest::qWait(100);
        proton.cancel(u"slow"_s);
        QTRY_COMPARE(message.count(), 1);
        QCOMPARE(failed.count(), 0); // cancelling isn't a failure
        QVERIFY(QFile::exists(tools + "/dwproton-1.0-1-x86_64/proton"_L1));
        QCOMPARE(proton.installed().size(), 1);
        const QVariantMap build = proton.installed().first().toMap();
        QCOMPARE(build[u"name"_s].toString(), u"dwproton-1.0-1"_s);
        QCOMPARE(build[u"source"_s].toString(), u"dw"_s);
        QVERIFY(proton.releases()[u"dw"_s].toMap()[u"list"_s].toList().first().toMap()[u"installed"_s].toBool());

        proton.install(u"dw"_s, u"bad"_s);
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(failed.first().first().toString().contains("checksum"_L1));
        // Nothing half-done is left behind
        QTRY_COMPARE(QDir(tools).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{ u"dwproton-1.0-1-x86_64"_s });

        // A Windows game with this build, through a stand-in umu-run
        write(m_home.path() + "/bin/umu-run"_L1, "#!/bin/sh\necho \"$PROTONPATH|$WINEPREFIX|$*\" > \"$HOME/umu.log\"\n");
        QFile::setPermissions(m_home.path() + "/bin/umu-run"_L1, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("PATH", (m_home.path() + "/bin:"_L1).toUtf8() + qgetenv("PATH"));
        write(m_home.path() + "/g/game.exe"_L1, "MZ");
        auto umuLog = [&] { QFile l(m_home.path() + "/umu.log"_L1); return l.open(QIODevice::ReadOnly) ? QString::fromUtf8(l.readAll()).trimmed() : QString(); };
        {
            Library lib;
            const QString path = build[u"path"_s].toString();
            const QString id = lib.saveOwn({}, { { u"path"_s, m_home.path() + "/g/game.exe"_L1 }, { u"proton"_s, path } });
            QCOMPARE(lib.usesOf(path), 1);
            const QString prefix = m_home.path() + "/.local/share/pelihalli/prefixes/"_L1 + id.mid(4);
            lib.runInPrefix(id, u"winetricks corefonts"_s);
            QTRY_COMPARE(umuLog(), path + u'|' + prefix + "|winetricks corefonts"_L1);
            QCOMPARE(lib.play(id), QString());
            QTRY_COMPARE(umuLog(), path + u'|' + prefix + u'|' + m_home.path() + "/g/game.exe"_L1);
            QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(id), QString(), 12000);

            proton.remove(path);
            QCOMPARE(proton.installed().size(), 0);
            QSignalSpy libFailed(&lib, &Library::failed);
            QCOMPARE(lib.play(id), u"error"_s); // says so instead of quietly using another
            QCOMPARE(libFailed.count(), 1);
            lib.dropProton(path);
            QCOMPARE(lib.play(id), QString());
            QTRY_VERIFY(umuLog().startsWith(u'|')); // umu-launcher's own choice
            QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(id), QString(), 12000);
            lib.removeOwn(id);
        }
    }

    // One that closes right away: what it left, and once more without what's around it or in detail
    void helpsStarting()
    {
        QTemporaryDir dir;
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", (dir.path() + "/bin:"_L1).toUtf8() + path);
        write(dir.path() + "/run.sh"_L1, "#!/bin/sh\necho \"args:$*:\"\necho \"$HOME/x\"\necho './run: error while loading shared libraries: libfoo.so.1: no'\n");
        write(dir.path() + "/game.exe"_L1, "MZ");
        write(dir.path() + "/bin/umu-run"_L1, "#!/bin/sh\n[ -n \"$PROTON_LOG\" ] && echo 'err:module:import_dll Library MSVCP140.dll (which is needed by L\"g\") not found' > \"$PROTON_LOG_DIR/steam-default.log\"\necho hello\n");
        for (const QString &f : { dir.path() + "/run.sh"_L1, dir.path() + "/bin/umu-run"_L1 })
            QFile::setPermissions(f, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        Library lib;
        QSignalSpy stumbled(&lib, &Library::stumbled), failed(&lib, &Library::failed);
        QString id = lib.saveOwn({}, { { u"path"_s, dir.path() + "/run.sh"_L1 }, { u"name"_s, u"Paper Boats"_s }, { u"options"_s, u"%command% -x"_s } });
        QCOMPARE(lib.play(id), QString());
        QTRY_COMPARE_WITH_TIMEOUT(stumbled.size(), 1, 15000);
        QCOMPARE(stumbled.first().first().toString(), id);
        QVariantMap t = lib.trouble(id);
        QVERIFY(t.value(u"log"_s).toStringList().contains(u"args:-x:"_s));
        QVERIFY(t.value(u"found"_s).toList().first().toMap().value(u"text"_s).toString().contains("libfoo"_L1));
        QCOMPARE(t.value(u"switches"_s).toBool(), true);
        QVERIFY(lib.troubleText(id).contains("~/x"_L1) && !lib.troubleText(id).contains(QDir::homePath()));
        QCOMPARE(lib.playOnce(id, true, false), QString());
        QTRY_COMPARE_WITH_TIMEOUT(stumbled.size(), 2, 15000);
        QVERIFY(lib.trouble(id).value(u"log"_s).toStringList().contains(u"args::"_s));
        // Only that once, and without the help from now on
        lib.setHelps(id, false);
        QCOMPARE(lib.play(id), QString());
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 15000);
        QCOMPARE(stumbled.size(), 2);
        QVERIFY(lib.trouble(id).value(u"log"_s).toStringList().contains(u"args:-x:"_s));
        lib.removeOwn(id);

        id = lib.saveOwn({}, { { u"path"_s, dir.path() + "/game.exe"_L1 }, { u"name"_s, u"Boats"_s } });
        QCOMPARE(lib.playOnce(id, false, true), QString());
        QTRY_COMPARE_WITH_TIMEOUT(stumbled.size(), 3, 15000);
        t = lib.trouble(id);
        QCOMPARE(t.value(u"detailed"_s).toBool(), true);
        QCOMPARE(t.value(u"found"_s).toList().first().toMap().value(u"value"_s).toString(), u"vcrun2022"_s);
        QCOMPARE(lib.play(id), QString()); // the detailed log is gone with the next start
        QTRY_COMPARE_WITH_TIMEOUT(stumbled.size(), 4, 15000);
        QCOMPARE(lib.trouble(id).value(u"detailed"_s).toBool(), false);
        lib.removeOwn(id);
        qputenv("PATH", path);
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
        p.start(u"/bin/sh"_s, { u"-c"_s, Processes::shellCommand(options, { QStandardPaths::findExecutable(u"printf"_s), u"%s|"_s, u"it's here"_s }) });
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

    void emulators()
    {
        QTemporaryDir dir;
        const QString roms = dir.path() + "/Games"_L1;
        // Names
        QCOMPARE(Emulators::cleanName(u"Legend of Zelda, The - The Minish Cap (USA) (En,Fr) [!].gba"_s), u"The Legend of Zelda - The Minish Cap"_s);
        QCOMPARE(Emulators::cleanName(u"/x/Super Mario Bros. 3 (Europe) (Rev 1).nes"_s), u"Super Mario Bros. 3"_s);
        QCOMPARE(Emulators::cleanName(u"advance_wars.gba"_s), u"advance wars"_s);
        QCOMPARE(Emulators::cleanName(u"(untitled).gb"_s), u"(untitled)"_s);

        // One console's folder: the others that share an emulator, versions, discs, add-ons
        write(roms + "/gba/Minish Cap, The (USA).gba"_L1, "x");
        write(roms + "/gba/Tetris DX (World).gbc"_L1, "x");
        write(roms + "/gba/Golden Sun (USA).gba"_L1, "x");
        write(roms + "/gba/Golden Sun (Spain).gba"_L1, "x");
        write(roms + "/gba/Golden Sun (USA).sav"_L1, "x");
        write(roms + "/PlayStation/Riven (Disc 1)/Riven (Disc 1).cue"_L1, "x");
        write(roms + "/PlayStation/Riven (Disc 2)/Riven (Disc 2).cue"_L1, "x");
        write(roms + "/PlayStation/Chrono (Disc 1).chd"_L1, "x");
        write(roms + "/PlayStation/Chrono (Disc 2).chd"_L1, "x");
        write(roms + "/PlayStation/Chrono.m3u"_L1, "Chrono (Disc 1).chd\nChrono (Disc 2).chd\n");
        write(roms + "/switch/Lantern [0100ABCD12340000][v0].nsp"_L1, "x");
        write(roms + "/switch/Lantern [0100ABCD12340800][v65536].nsp"_L1, "x");
        write(roms + "/switch/Lantern Extra [0100ABCD12341001][v0].nsp"_L1, "x");
        write(roms + "/switch/Harbour (Update).nsp"_L1, "x");
        write(roms + "/switch/Harbour.nsp"_L1, "x");
        write(roms + "/notes/readme.txt"_L1, "x");
        const auto names = [&](const QString &folder, const QString &console) {
            QStringList out;
            for (const Game &g : Emulators::gamesIn({ roms + folder, console }))
                out << g.platform + u':' + g.name;
            out.sort();
            return out;
        };
        QCOMPARE(names(u"/gba"_s, u"gba"_s), (QStringList{ u"gba:Golden Sun"_s, u"gba:Golden Sun"_s, u"gba:The Minish Cap"_s, u"gbc:Tetris DX"_s }));
        QCOMPARE(names(u"/PlayStation"_s, u"psx"_s), (QStringList{ u"psx:Chrono"_s, u"psx:Riven"_s, u"psx:Riven"_s }));
        QCOMPARE(names(u"/switch"_s, u"switch"_s), (QStringList{ u"switch:Harbour"_s, u"switch:Lantern"_s }));

        // GameCube and Wii are told apart by the disc
        QByteArray gc(0x9000, 0), wii(0x9000, 0), psp(0x9000, 0);
        gc.replace(0x1c, 4, QByteArray::fromHex("c2339f3d"));
        wii.replace(0x18, 4, QByteArray::fromHex("5d1c9ea3"));
        psp.replace(0x8000, 16, QByteArray("\1CD001\1\0PSP GAME", 16));
        write(roms + "/dolphin/Pikmin.iso"_L1, gc);
        write(roms + "/dolphin/Okami.iso"_L1, wii);
        write(dir.path() + "/Daxter.iso"_L1, psp);
        QCOMPARE(names(u"/dolphin"_s, u"gc"_s), (QStringList{ u"gc:Pikmin"_s, u"wii:Okami"_s }));
        QCOMPARE(Emulators::consoleOf(dir.path() + "/Daxter.iso"_L1), u"psp"_s);
        QCOMPARE(Emulators::consoleOf(u"/x/Metroid.nds"_s), u"nds"_s);
        QCOMPARE(Emulators::consoleOf(u"/x/setup.bin"_s), QString());
        QCOMPARE(Emulators::consoleOf(u"/x/start.sh"_s), QString());

        // A PlayStation 3 game is a folder, and its name is inside
        QByteArray sfo("\0PSF\1\1\0\0", 8);
        const auto le = [](quint32 v, int n) { QByteArray b; for (int i = 0; i < n; ++i) b += char(v >> (8 * i)); return b; };
        sfo += le(36, 4) + le(42, 4) + le(1, 4) + le(0, 2) + le(0x0204, 2) + le(11, 4) + le(12, 4) + le(0, 4) + QByteArray("TITLE\0Ico and Co\0", 18);
        QCOMPARE(Emulators::readSfo(sfo).value(u"TITLE"_s), u"Ico and Co"_s);
        QVERIFY(Emulators::readSfo(sfo.left(30)).isEmpty());
        write(roms + "/ps3/BLES00001/PS3_GAME/PARAM.SFO"_L1, sfo);
        write(roms + "/ps3/BLES00001/PS3_GAME/USRDIR/EBOOT.BIN"_L1, "x");
        QCOMPARE(names(u"/ps3"_s, u"ps3"_s), QStringList{ u"ps3:Ico and Co"_s });

        // Folders are recognised by their names, or by what's in them
        QStringList seen;
        for (const QVariant &v : Emulators::look(roms))
            seen << v.toMap()[u"console"_s].toString() + v.toMap()[u"count"_s].toString();
        QCOMPARE(seen, (QStringList{ u"psx3"_s, u"gc2"_s, u"gba4"_s, u"ps31"_s, u"switch2"_s }));
        write(dir.path() + "/misc/a.nds"_L1, "x");
        QCOMPARE(Emulators::look(dir.path() + "/misc"_L1).first().toMap()[u"console"_s].toString(), u"nds"_s);
        QCOMPARE(Emulators::look(roms + "/notes"_L1).first().toMap()[u"console"_s].toString(), QString());

        // One folder for everything, with names that don't say much
        const QString mix = dir.path() + "/All"_L1;
        write(mix + "/Metroid.nds"_L1, "x");
        write(mix + "/Lantern.nsp"_L1, "x");
        write(mix + "/Kart [Update 3.0 + DLC].xci"_L1, "x");
        write(mix + "/Daxter.iso"_L1, psp);
        write(mix + "/Pikmin.iso"_L1, gc);
        write(mix + "/README.md"_L1, "# Notes");
        write(mix + "/setup.exe"_L1, "x");
        write(mix + "/doom.wad"_L1, "IWAD");
        write(mix + "/Wario.zip"_L1, QByteArray("PK\3\4", 4) + QByteArray(22, 0) + QByteArray("\7\0\0\0", 4) + "War.gba");
        write(mix + "/My GBC Games/Shantae.gbc"_L1, "x");
        write(mix + "/ROMs - PlayStation 2/Ico.chd"_L1, "x");
        write(mix + "/Discs/Mystery.chd"_L1, "x");
        QCOMPARE(names(u"/../All"_s, u"several"_s), (QStringList{ u"gba:Wario"_s, u"gbc:Shantae"_s, u"gc:Pikmin"_s, u"nds:Metroid"_s, u"ps2:Ico"_s, u"psp:Daxter"_s, u"switch:Kart"_s, u"switch:Lantern"_s }));
        QStringList rows;
        for (const QVariant &v : Emulators::look(mix)) {
            const QVariantMap m = v.toMap();
            rows << m[u"path"_s].toString().mid(mix.size()) + u'|' + m[u"console"_s].toString() + u'|' + m[u"count"_s].toString() + u'|' + m[u"unknown"_s].toString();
        }
        QCOMPARE(rows, (QStringList{ u"/My GBC Games|gbc|1|0"_s, u"/ROMs - PlayStation 2|ps2|1|0"_s, u"|several|6|0"_s, u"/Discs||0|1"_s }));
        // A folder that has a console of its own isn't guessed at
        for (const Game &g : Emulators::gamesIn({ mix, u"several"_s }, { mix + "/ROMs - PlayStation 2"_L1 }))
            QVERIFY(g.platform != "ps2"_L1);

        // What the emulators remember, sandboxed or not
        {
            const QString var = QDir::homePath() + "/.var/app/"_L1;
            const QString shared = dir.path() + "/Shared"_L1;
            write(shared + "/Pikmin.iso"_L1, gc);
            write(shared + "/Daxter.iso"_L1, psp);
            write(shared + "/Riven.nds"_L1, "x");
            write(var + "org.DolphinEmu.dolphin-emu/config/dolphin-emu/Dolphin.ini"_L1, "[General]\nISOPaths = 1\nISOPath0 = " + shared.toUtf8() + "\n");
            write(var + "org.ppsspp.PPSSPP/config/ppsspp/PSP/SYSTEM/ppsspp.ini"_L1, "[General]\nCurrentDirectory = " + QDir::homePath().toUtf8() + "\n[Recent]\nMaxRecent = 60\nFileName0 = " + shared.toUtf8() + "/Daxter.iso\n");
            write(var + "net.kuribo64.melonDS/config/melonDS/melonDS.toml"_L1, "LastROMFolder = \"" + (roms + "/x"_L1).toUtf8() + "\"\nRecentROM = [\"" + dir.path().toUtf8() + "/misc2/a.nds\", \"" + dir.path().toUtf8() + "/misc2/b.7z|b.nds\"]\n");
            write(dir.path() + "/misc2/a.nds"_L1, "x");
            write(var + "dev.eden_emu.eden/config/eden/qt-config.ini"_L1, "[UI]\nPaths\\gamedirs\\1\\path=SDMC\nPaths\\gamedirs\\4\\path\\default=false\nPaths\\gamedirs\\4\\path=" + roms.toUtf8() + "/switch\n");
            write(var + "io.mgba.mGBA/config/mgba/config.ini"_L1, "[ports.qt]\nlastDirectory=/not/there\n");
            {
                QSettings mru(var + "io.mgba.mGBA/config/mgba/qt.ini"_L1, QSettings::IniFormat);
                mru.setValue(u"mru/0"_s, roms + "/gba/Golden Sun (USA).gba"_L1);
            }
            write(var + "org.libretro.RetroArch/config/retroarch/playlists/Sony - PlayStation.lpl"_L1, "{\"items\":[{\"path\":\"" + roms.toUtf8() + "/PlayStation/Chrono (Disc 1).chd\"}]}");
            Emulators e;
            QStringList offered;
            for (const QVariant &v : e.suggestions())
                offered << v.toMap()[u"path"_s].toString().mid(dir.path().size()) + u'|' + v.toMap()[u"console"_s].toString() + v.toMap()[u"count"_s].toString();
            offered.sort();
            QCOMPARE(offered, (QStringList{ u"/Games/PlayStation|psx3"_s, u"/Games/dolphin|gc2"_s, u"/Games/gba|gba4"_s, u"/Games/ps3|ps31"_s, u"/Games/switch|switch2"_s, u"/Shared|several3"_s, u"/misc2|nds1"_s }));
            QVERIFY(e.report().contains("/misc2"_L1));
            // As it is on some computers: nothing in Dolphin's own list, its folder next to another's
            write(var + "org.DolphinEmu.dolphin-emu/config/dolphin-emu/Dolphin.ini"_L1, "[General]\nRecursiveISOPaths = False\n");
            write(dir.path() + "/side/PCSX2/Ico.iso"_L1, "x");
            write(dir.path() + "/side/Dolphin/Pikmin.rvz"_L1, "x");
            write(dir.path() + "/side/Holiday photos/a.iso"_L1, "x");
            write(var + "net.pcsx2.PCSX2/config/PCSX2/inis/PCSX2.ini"_L1, "[GameList]\nRecursivePaths = " + dir.path().toUtf8() + "/side/PCSX2\n");
            const auto has = [&e, &dir](const QString &path) {
                for (const QVariant &v : e.suggestions())
                    if (v.toMap()[u"path"_s].toString() == dir.path() + path)
                        return v.toMap()[u"count"_s].toInt();
                return 0;
            };
            QCOMPARE(has(u"/side/Dolphin"_s), 1);
            QCOMPARE(has(u"/side/Holiday photos"_s), 0);
            // Games opened by hand, and the list Dolphin keeps of what it has seen
            write(dir.path() + "/by hand/Okami.iso"_L1, wii);
            write(dir.path() + "/seen/Tin.wbfs"_L1, "x");
            {
                QSettings qt(var + "org.DolphinEmu.dolphin-emu/config/dolphin-emu/Qt.ini"_L1, QSettings::IniFormat);
                qt.setValue(u"mainwindow/lastdir"_s, dir.path() + "/by hand"_L1);
            }
            const QByteArray at = dir.path().toUtf8() + "/seen/Tin.wbfs";
            write(var + "org.DolphinEmu.dolphin-emu/cache/dolphin-emu/gamelist.cache"_L1, QByteArray("\x1b\0\0\0\1", 5) + char(at.size()) + QByteArray(3, 0) + at + QByteArray("\x08\0\0\0Tin.wbfs\xff\xfe", 14));
            QCOMPARE(has(u"/by hand"_s), 1);
            QCOMPARE(has(u"/seen"_s), 1);
            QDir(dir.path() + "/side"_L1).removeRecursively();
            QDir(dir.path() + "/by hand"_L1).removeRecursively();
            QDir(dir.path() + "/seen"_L1).removeRecursively();
            write(var + "org.DolphinEmu.dolphin-emu/config/dolphin-emu/Dolphin.ini"_L1, "[General]\nISOPaths = 1\nISOPath0 = " + shared.toUtf8() + "\n");

            // Added for one console, it's still offered for the others
            e.add({ QVariantMap{ { u"path"_s, shared }, { u"console"_s, u"gc"_s } } });
            QCOMPARE(e.suggestions().size(), 7);
            e.add({ QVariantMap{ { u"path"_s, shared }, { u"console"_s, u"several"_s } } });
            QCOMPARE(e.suggestions().size(), 6);
            QCOMPARE(e.folders().size(), 1);
            QTRY_VERIFY(!e.scanning());
            QSettings().clear();
            QDir(QDir::homePath() + "/.var"_L1).removeRecursively();
        }

        // Covers
        const auto boxes = Online::boxes({ u"Minish Cap, The (Japan)"_s, u"Minish Cap, The (USA)"_s, u"Minish Cap, The (USA) (Beta)"_s, u"Lilo _ Stitch 2 (Europe)"_s });
        QCOMPARE(Online::boxName(boxes, u"/x/Minish Cap, The (Japan).gba"_s), u"Minish Cap, The (Japan)"_s);
        QCOMPARE(Online::boxName(boxes, u"/x/The Minish Cap.gba"_s), u"Minish Cap, The (USA)"_s);
        QCOMPARE(Online::boxName(boxes, u"/x/Lilo & Stitch 2.gba"_s), u"Lilo _ Stitch 2 (Europe)"_s);
        QCOMPARE(Online::boxName(boxes, u"/x/Pong.gba"_s), QString());
        QCOMPARE(Online::portrait(QImage(512, 512, QImage::Format_RGB32)).size(), QSize(600, 900));
        QCOMPARE(Online::portrait(QImage(400, 600, QImage::Format_RGB32)).size(), QSize(400, 600));

        // Starting
        const QByteArray path = qgetenv("PATH");
        const QString bin = dir.path() + "/bin"_L1, flatpaks = dir.path() + "/flatpak"_L1, told = dir.path() + "/told"_L1;
        const auto program = [&](const QString &file, const QByteArray &text) {
            write(file, "#!/bin/sh\n" + text);
            QFile(file).setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        };
        QDir().mkpath(bin);
        qputenv("PATH", bin.toUtf8() + ':' + path);
        qputenv("FLATPAK_USER_DIR", flatpaks.toUtf8());
        qputenv("FLATPAK_SYSTEM_DIR", (dir.path() + "/none"_L1).toUtf8());
        const auto back = qScopeGuard([&] {
            qputenv("PATH", path);
            qunsetenv("FLATPAK_USER_DIR");
            qunsetenv("FLATPAK_SYSTEM_DIR");
            QSettings().clear();
        });
        Emulators e;
        const QString gba = roms + "/gba/Minish Cap, The (USA).gba"_L1;
        QVERIFY(e.start(u"gba"_s, gba, {}).error.contains("mGBA"_L1));
        QVERIFY(e.start(u"snes"_s, gba, {}).error.contains("RetroArch, which"_L1));
        write(flatpaks + "/exports/bin/io.mgba.mGBA"_L1, "x");
        write(flatpaks + "/exports/bin/net.rpcs3.RPCS3"_L1, "x");
        write(flatpaks + "/exports/bin/org.libretro.RetroArch"_L1, "x");
        QCOMPARE(e.choice(u"gba"_s), u"mgba"_s);
        QCOMPARE(e.start(u"gba"_s, gba, {}).command, (QStringList{ u"flatpak"_s, u"run"_s, "--filesystem="_L1 + roms + "/gba"_L1, u"io.mgba.mGBA"_s, u"-f"_s, gba }));
        const QString eboot = roms + "/ps3/BLES00001/PS3_GAME/USRDIR/EBOOT.BIN"_L1;
        QCOMPARE(e.start(u"ps3"_s, eboot, {}).command.value(2), "--filesystem="_L1 + roms + "/ps3/BLES00001:ro"_L1);
        QVERIFY(e.start(u"snes"_s, gba, {}).error.contains("no core"_L1));
        const QString core = QDir::homePath() + "/.var/app/org.libretro.RetroArch/config/retroarch/cores/snes9x_libretro.so"_L1;
        write(core, "x");
        QCOMPARE(e.start(u"snes"_s, gba, {}).command.mid(3), (QStringList{ u"org.libretro.RetroArch"_s, u"-f"_s, u"-L"_s, core, gba }));
        // A core that isn't known here says itself what it's for
        const QString cores = QFileInfo(core).path();
        write(cores + "/newcore_libretro.so"_L1, "x");
        QCOMPARE(e.choices(u"lynx"_s).size(), 0);
        write(flatpaks + "/app/org.libretro.RetroArch/current/active/files/share/libretro/info/newcore_libretro.info"_L1, "corename = \"NewCore\"\ndatabase = \"Atari - Lynx|Atari - 7800\"\n");
        QCOMPARE(e.choices(u"lynx"_s).value(0).toMap()[u"name"_s].toString(), u"RetroArch, NewCore"_s);
        QCOMPARE(e.choice(u"a7800"_s), u"retroarch:newcore"_s);
        QCOMPARE(e.choices(u"a2600"_s).size(), 0);
        QVERIFY(!e.open(u"pcsx2"_s).isEmpty());
        // The regular program goes first, until the Flatpak is chosen; so can any file be
        program(bin + "/mgba-qt"_L1, "exit 0\n");
        QCOMPARE(e.start(u"gba"_s, gba, {}).command, (QStringList{ bin + "/mgba-qt"_L1, u"-f"_s, gba }));
        e.setWay(u"mgba"_s, bin + "/mgba-qt"_L1);
        QVERIFY(!e.start(u"gba"_s, gba, {}).flatpak);
        e.setWay(u"mgba"_s, u"flatpak"_s);
        QVERIFY(e.start(u"gba"_s, gba, {}).flatpak);

        // In the library, from the folder to the end of a game
        program(bin + "/flatpak"_L1, "echo \"$@\" > '" + told.toUtf8() + "'\nsleep 30\necho ended >> '" + told.toUtf8() + "'\n");
        const QString id = Emulators::gamesIn({ roms + "/gba"_L1, u"gba"_s }).last().id;
        {
            Library lib;
            lib.emulators()->add({ QVariantMap{ { u"path"_s, roms + "/gba"_L1 }, { u"console"_s, u"gba"_s } } });
            QTRY_VERIFY(!lib.get(id).isEmpty());
            QCOMPARE(lib.get(id)[u"source"_s].toString(), u"rom"_s);
            QCOMPARE(lib.consoles().size(), 2);
            GameFilter f;
            f.setSourceModel(lib.games());
            f.setSource(u"rom"_s);
            QCOMPARE(f.count(), 3); // two regions of one game are one
            f.setSource(u"rom:gbc"_s);
            QCOMPARE(f.count(), 1);
            lib.setFavorite(id, true);

            QCOMPARE(lib.play(id), QString());
            QTRY_VERIFY(QFileInfo::exists(told));
            QTest::qWait(500); // it writes that before it has started anything
            lib.stop(id); // the emulator, and not the shell around it
            QTRY_VERIFY(QFile(told).size() && [&] { QFile t(told); return t.open(QIODevice::ReadOnly) && t.readAll().contains("ended"); }());
            QTRY_COMPARE_WITH_TIMEOUT(lib.get(id)[u"state"_s].toString(), QString(), 10000);

            // Another place, and it's still the same game
            QVERIFY(QDir().rename(roms + "/gba"_L1, roms + "/handheld"_L1));
            lib.emulators()->remove(roms + "/gba"_L1);
            QTRY_VERIFY(!lib.get(id)[u"installed"_s].toBool());
            QVERIFY(!lib.hasSource(u"rom"_s));
            lib.emulators()->add({ QVariantMap{ { u"path"_s, roms + "/handheld"_L1 }, { u"console"_s, u"gba"_s } } });
            QTRY_VERIFY(lib.get(id)[u"installed"_s].toBool());
            QVERIFY(lib.get(id)[u"favorite"_s].toBool());

            // A single file, added like any other game
            const QString own = lib.saveOwn({}, { { u"path"_s, dir.path() + "/misc/a.nds"_L1 }, { u"console"_s, u"nds"_s } });
            QVERIFY(lib.get(own)[u"emulated"_s].toBool());
            QCOMPARE(lib.play(own), u"error"_s); // no melonDS here
            lib.removeOwn(own);
            lib.emulators()->remove(roms + "/handheld"_L1);
            QTRY_VERIFY(!lib.get(id)[u"installed"_s].toBool());
        }
    }

    void moreEmulators()
    {
        QTemporaryDir dir;
        const QString roms = dir.path() + "/Games"_L1, var = QDir::homePath() + "/.var/app/"_L1, flatpaks = dir.path() + "/flatpak"_L1;
        const auto le = [](quint32 v, int n) { QByteArray b; for (int i = 0; i < n; ++i) b += char(v >> (8 * i)); return b; };
        const auto sfo = [&](const QList<std::pair<QByteArray, QByteArray>> &all) {
            QByteArray index, keys, values;
            for (const auto &[k, v] : all) {
                index += le(quint32(keys.size()), 2) + le(0x0204, 2) + le(quint32(v.size() + 1), 4) + le(quint32(v.size() + 1), 4) + le(quint32(values.size()), 4);
                keys += k + '\0';
                values += v + '\0';
            }
            return QByteArray("\0PSF\1\1\0\0", 8) + le(quint32(20 + index.size()), 4) + le(quint32(20 + index.size() + keys.size()), 4) + le(quint32(all.size()), 4) + index + keys + values;
        };
        // PlayStation 4: folders, with an update next to the game
        for (const auto &[at, about] : { std::pair("CUSA00001", sfo({ { "CATEGORY", "gd" }, { "TITLE", "Moth Season" }, { "TITLE_ID", "CUSA00001" } })),
                                         std::pair("CUSA00001-UPDATE", sfo({ { "CATEGORY", "gp" }, { "TITLE", "Moth Season" }, { "TITLE_ID", "CUSA00001" } })) }) {
            write(roms + "/PS4/"_L1 + QLatin1String(at) + "/eboot.bin"_L1, "x");
            write(roms + "/PS4/"_L1 + QLatin1String(at) + "/sce_sys/param.sfo"_L1, about);
        }
        // The Vita's, as installed in Vita3K
        const QString vita = dir.path() + "/v/ux0/app"_L1;
        write(vita + "/PCSB00001/eboot.bin"_L1, "x");
        write(vita + "/PCSB00001/sce_sys/param.sfo"_L1, sfo({ { "CATEGORY", "gd" }, { "TITLE", "Tide" }, { "TITLE_ID", "PCSB00001" } }));
        // Wii U: unpacked with an update, and as one file
        const auto meta = [](const QByteArray &id) { return "<menu><title_id type=\"hexBinary\">" + id + "</title_id><longname_en type=\"string\">Ink &amp; Paper\nThe Game</longname_en></menu>"; };
        write(roms + "/WiiU/Ink/code/ink.rpx"_L1, "x");
        write(roms + "/WiiU/Ink/meta/meta.xml"_L1, meta("0005000010101010"));
        write(roms + "/WiiU/Ink (Update)/code/ink.rpx"_L1, "x");
        write(roms + "/WiiU/Ink (Update)/meta/meta.xml"_L1, meta("0005000E10101010"));
        write(roms + "/WiiU/Kart (USA).wua"_L1, "x");
        // Xbox discs and the 360's, which only differ in their first program
        const auto xbox = [&](const QByteArray &program) {
            QByteArray d(0x11000, 0);
            d.replace(0x10000, 28, "MICROSOFT*XBOX*MEDIA" + le(33, 4) + le(2048, 4));
            d.replace(33 * 2048, program.size(), program);
            return d;
        };
        write(roms + "/Loose/Ferry.xiso.iso"_L1, xbox("Default.xbe"));
        write(roms + "/Loose/Other.iso"_L1, xbox("default.xex"));
        write(roms + "/Xbox 360/Third.iso"_L1, "x");
        // ScummVM's own list, one of them gone
        const QString scumm = QDir::homePath() + "/.config/scummvm"_L1;
        write(dir.path() + "/adventures/island/data.000"_L1, "x");
        write(scumm + "/scummvm.ini"_L1, "[scummvm]\nlastselectedgame=island\n\n[island]\ndescription=Salt Island (CD/DOS/English)\npath=" + dir.path().toUtf8() + "/adventures/island\nengineid=scumm\ngameid=island\n\n[gone]\ndescription=Gone\npath=/not/there\ngameid=gone\n");

        const auto found = [&](const QString &folder, const QString &console) {
            QStringList out;
            for (const Game &g : Emulators::gamesIn({ folder, console }))
                out << g.platform + u':' + g.name + u'|' + g.path.section(u'/', -2);
            out.sort();
            return out;
        };
        QCOMPARE(found(roms, u"several"_s), (QStringList{ u"ps4:Moth Season|CUSA00001/eboot.bin"_s, u"wiiu:Ink & Paper The Game|code/ink.rpx"_s, u"wiiu:Kart|WiiU/Kart (USA).wua"_s, u"xbox360:Other|Loose/Other.iso"_s, u"xbox360:Third|Xbox 360/Third.iso"_s, u"xbox:Ferry|Loose/Ferry.xiso.iso"_s }));
        QCOMPARE(found(roms + "/WiiU"_L1, u"wiiu"_s).size(), 2);
        QCOMPARE(found(vita, u"vita"_s), QStringList{ u"vita:Tide|PCSB00001/eboot.bin"_s });
        QCOMPARE(found(scumm, u"scummvm"_s), QStringList{ u"scummvm:Salt Island|island/island.scummvm"_s });
        QStringList rows;
        for (const QVariant &v : Emulators::look(roms))
            rows << v.toMap()[u"path"_s].toString().mid(roms.size()) + u'|' + v.toMap()[u"console"_s].toString() + v.toMap()[u"count"_s].toString();
        QVERIFY2(rows.contains(u"/PS4|ps41"_s) && rows.contains(u"/WiiU|wiiu2"_s), qPrintable(rows.join(u' ')));

        // Versions of one game
        const auto rom = [](const QString &path) { Game g; g.source = u"rom"_s; g.platform = u"psx"_s; g.path = path; g.name = Emulators::cleanName(path); return g; };
        const Game d1 = rom(u"/x/Riven (Europe) (En,Fr) (Disc 1) (Rev 1).chd"_s), d2 = rom(u"/x/Riven (Europe) (En,Fr) (Disc 2).chd"_s), us = rom(u"/x/Riven (USA) (Disc 1).chd"_s), beta = rom(u"/x/Riven (Europe) (Beta).chd"_s);
        QCOMPARE(Emulators::setOf(d1), Emulators::setOf(us));
        QCOMPARE(Emulators::tags(d1), (QStringList{ u"Europe"_s, u"Disc 1"_s, u"Rev 1"_s }));
        QCOMPARE(Emulators::labels({ &d1, &d2 }), (QStringList{ u"Disc 1, Rev 1"_s, u"Disc 2"_s }));
        const Game cue = rom(u"/x/Riven (USA) (Disc 1).cue"_s);
        QCOMPARE(Emulators::labels({ &us, &cue }), (QStringList{ u"USA, Disc 1 (chd)"_s, u"USA, Disc 1 (cue)"_s }));
        QVERIFY(Emulators::before(d1, d2) && Emulators::before(us, beta) && !Emulators::before(beta, us));

        // Starting them
        const auto back = qScopeGuard([&] {
            qunsetenv("FLATPAK_USER_DIR");
            qunsetenv("FLATPAK_SYSTEM_DIR");
            QDir(QDir::homePath() + "/.var"_L1).removeRecursively();
            QDir(scumm).removeRecursively();
            QSettings().clear();
        });
        qputenv("FLATPAK_USER_DIR", flatpaks.toUtf8());
        qputenv("FLATPAK_SYSTEM_DIR", (dir.path() + "/none"_L1).toUtf8());
        for (const char *app : { "app.xemu.xemu", "info.cemu.Cemu", "org.duckstation.DuckStation", "org.scummvm.ScummVM", "net.shadps4.shadPS4" })
            write(flatpaks + "/exports/bin/"_L1 + QLatin1String(app), "x");
        Emulators e;
        const QString ink = roms + "/WiiU/Ink/code/ink.rpx"_L1, moth = roms + "/PS4/CUSA00001/eboot.bin"_L1;
        QCOMPARE(e.start(u"wiiu"_s, ink, {}).command.mid(2), (QStringList{ "--filesystem="_L1 + roms + "/WiiU/Ink:ro"_L1, u"info.cemu.Cemu"_s, u"-f"_s, u"-g"_s, ink }));
        QCOMPARE(e.start(u"ps4"_s, moth, {}).command.mid(3), (QStringList{ u"net.shadps4.shadPS4"_s, u"-d"_s, u"-g"_s, moth, u"--"_s, u"-f"_s, u"true"_s }));
        const Game island = Emulators::gamesIn({ scumm, u"scummvm"_s }).first();
        QCOMPARE(Emulators::tags(island), QStringList{ u"CD/DOS/English"_s });
        QVERIFY(Emulators::there(island) && !Emulators::there(rom(u"/x/y.chd"_s)));
        QCOMPARE(e.start(u"scummvm"_s, island.path, {}).command.mid(3), (QStringList{ u"org.scummvm.ScummVM"_s, u"-f"_s, u"-p"_s, dir.path() + "/adventures/island"_L1, u"island"_s }));
        QVERIFY(e.start(u"vita"_s, vita + "/PCSB00001/eboot.bin"_L1, {}).error.contains("Vita3K"_L1)); // it has no Flatpak
        const QString program = dir.path() + "/Vita3K.AppImage"_L1;
        write(program, "x");
        e.setWay(u"vita3k"_s, program);
        QCOMPARE(e.start(u"vita"_s, vita + "/PCSB00001/eboot.bin"_L1, {}).command, (QStringList{ program, u"-F"_s, u"-r"_s, u"PCSB00001"_s }));

        // System files: nothing is said about an emulator that was never opened
        QCOMPARE(e.needs(u"psx"_s, {}), QString());
        const QString duck = var + "org.duckstation.DuckStation/config/duckstation"_L1;
        write(duck + "/settings.ini"_L1, "[BIOS]\nSearchDirectory = bios\n[GameList]\nRecursivePaths = " + roms.toUtf8() + "/Loose\n");
        QVERIFY(e.needs(u"psx"_s, {}).contains("~/.var/app/org.duckstation.DuckStation/config/duckstation/bios"_L1));
        write(duck + "/bios/scph5502.bin"_L1, QByteArray(524288, 'x'));
        QCOMPARE(e.needs(u"psx"_s, {}), QString());
        const QString xemu = var + "app.xemu.xemu/data/xemu/xemu/xemu.toml"_L1;
        write(dir.path() + "/it's here.bin"_L1, "x");
        write(xemu, "[general]\ngames_dir = '" + roms.toUtf8() + "/Loose'\n[sys.files]\nbootrom_path = \"" + dir.path().toUtf8() + "/it's here.bin\"\nhdd_path = '/gone'\n");
        QVERIFY(e.needs(u"xbox"_s, {}).contains("BIOS"_L1) && e.needs(u"xbox"_s, {}).contains("hard disk"_L1) && !e.needs(u"xbox"_s, {}).contains("MCPX"_L1));

        // What they remember is offered
        write(var + "info.cemu.Cemu/config/Cemu/settings.xml"_L1, "<content><GamePaths><Entry>" + roms.toUtf8() + "/WiiU</Entry></GamePaths></content>");
        write(var + "net.shadps4.shadPS4/data/shadPS4/config.json"_L1, "{\"General\":{\"install_dirs\":[{\"enabled\":true,\"path\":\"" + roms.toUtf8() + "/PS4\"}]}}");
        QStringList offered;
        for (const QVariant &v : e.suggestions())
            offered << v.toMap()[u"console"_s].toString() + v.toMap()[u"count"_s].toString();
        offered.sort();
        QVERIFY2(offered.contains(u"ps41"_s) && offered.contains(u"scummvm1"_s) && offered.contains(u"wiiu2"_s) && offered.contains(u"several2"_s), qPrintable(offered.join(u' ')));
        QVERIFY(e.report().contains("hard disk"_L1));

        // Those who had only RetroArch for a console go on with it
        write(flatpaks + "/exports/bin/org.libretro.RetroArch"_L1, "x");
        write(var + "org.libretro.RetroArch/config/retroarch/cores/swanstation_libretro.so"_L1, "x");
        QCOMPARE(e.choice(u"psx"_s), u"duckstation"_s);
        QSettings().remove(u"emulatorDefaults"_s);
        QSettings().setValue(u"emulatorFolders"_s, QByteArray("[{\"path\":\"/x\",\"console\":\"psx\"}]"));
        QCOMPARE(Emulators().choice(u"psx"_s), u"retroarch:swanstation"_s);
        QVERIFY(e.needs(u"psx"_s, u"retroarch:swanstation"_s).contains("scph5501.bin"_L1));
        QSettings().remove(u"emulatorFolders"_s);

        // Discs and regions are one entry, that goes on with the one played last
        const QString discs = roms + "/PlayStation"_L1;
        for (const char *f : { "Riven (Europe) (Disc 1).chd", "Riven (Europe) (Disc 2).chd", "Solo (USA).chd" })
            write(discs + u'/' + QLatin1String(f), "x");
        Library lib;
        lib.emulators()->add({ QVariantMap{ { u"path"_s, discs }, { u"console"_s, u"psx"_s } } });
        GameFilter f;
        f.setSourceModel(lib.games());
        f.setSource(u"rom:psx"_s);
        QTRY_COMPARE(f.count(), 2);
        const QString first = Emulators::gamesIn({ discs, u"psx"_s }).first().id, second = Emulators::gamesIn({ discs, u"psx"_s }).at(1).id;
        QCOMPARE(lib.leadOf(second), first);
        QVariantMap one = lib.get(first);
        QCOMPARE(one[u"name"_s].toString(), u"Riven"_s);
        QVERIFY(one[u"versions"_s].toBool());
        QCOMPARE(one[u"copies"_s].toList().at(1).toMap()[u"label"_s].toString(), u"Disc 2"_s);
        lib.prefer(first, second);
        QCOMPARE(lib.leadOf(first), second);
        lib.separate(first);
        QCOMPARE(f.count(), 3);
        QCOMPARE(lib.get(second)[u"name"_s].toString(), u"Riven (Europe, Disc 2)"_s);
        lib.emulators()->remove(discs);
        QTRY_VERIFY(!lib.get(first)[u"installed"_s].toBool());
    }

    void recentGames()
    {
        Library lib;
        const QVariantList all = lib.recent(100);
        qint64 before = std::numeric_limits<qint64>::max();
        QVERIFY(!all.isEmpty());
        for (const QVariant &v : all) {
            const QVariantMap g = lib.get(v.toMap()[u"id"_s].toString());
            QVERIFY(g[u"installed"_s].toBool() && !g[u"hidden"_s].toBool() && g[u"kind"_s] == u"game"_s);
            QVERIFY(g[u"lastPlayed"_s].toLongLong() > 0 && g[u"lastPlayed"_s].toLongLong() <= before);
            before = g[u"lastPlayed"_s].toLongLong();
        }
        QCOMPARE(lib.recent(1), all.mid(0, 1));
        const QString first = all.first().toMap()[u"id"_s].toString();
        lib.setHidden(first, true);
        QCOMPARE(lib.recent(100).size(), all.size() - 1);
        lib.setHidden(first, false);
        QCOMPARE(TrayHost::menuText(u"Ratchet & Clank"_s), u"Ratchet && Clank"_s);
        QCOMPARE(TrayHost::menuText(QString(80, u'x')).size(), 44);
    }

    void savePlaces()
    {
        const QByteArray index = SavePlaces::index(
            "---\n\"Lantern: Tide\":\n  files:\n    \"<base>/config.ini\":\n      tags:\n        - config\n    \"<winAppData>/Lantern/*.sav\":\n      tags:\n        - save\n      when:\n        - os: windows\n"
            "    \"<xdgData>/lantern\":\n      tags:\n        - config\n        - save\n      when:\n        - os: linux\n    \"<home>/Library/lantern\":\n      tags:\n        - save\n      when:\n        - os: mac\n"
            "    \"<winLocalAppData>/Packages/x\":\n      tags:\n        - save\n      when:\n        - os: windows\n          store: microsoft\n    \"<winDocuments>\":\n      tags:\n        - save\n"
            "  gog:\n    id: 77\n  id:\n    steamExtra:\n      - 1235\n  installDir:\n    \"Lantern Tide\": {}\n  steam:\n    id: 1234\n"
            "Lantern Tide Classic:\n  alias: \"Lantern: Tide\"\nMoth:\n  files:\n    \"<base>/saves/**/*.dat\":\n      tags:\n        - save\n  steam:\n    id: 12345\nNothing:\n  steam:\n    id: 9\n");
        QCOMPARE(index.count('\n'), 3);
        QCOMPARE(SavePlaces::find(index, u"1234"_s, {}, {}).name, u"Lantern: Tide"_s);
        QCOMPARE(SavePlaces::find(index, u"1235"_s, {}, {}).name, u"Lantern: Tide"_s);
        QCOMPARE(SavePlaces::find(index, {}, u"77"_s, {}).name, u"Lantern: Tide"_s);
        QCOMPARE(SavePlaces::find(index, {}, {}, u"lantern tide\u2122"_s).name, u"Lantern: Tide"_s);
        QCOMPARE(SavePlaces::find(index, {}, {}, u"Lantern Tide Classic"_s).name, u"Lantern: Tide"_s);
        QVERIFY(SavePlaces::find(index, {}, {}, u"Tide"_s).patterns.isEmpty());
        QVERIFY(SavePlaces::find(index, u"9"_s, {}, {}).patterns.isEmpty());

        QTemporaryDir dir;
        const QString prefix = dir.path() + "/pfx"_L1, user = prefix + "/drive_c/users/steamuser"_L1;
        SavePlaces::Where w{ u"steam"_s, u"1234"_s, dir.path() + "/common/Lantern Tide"_L1, prefix, {}, false };
        write(user + "/AppData/Roaming/lantern/One.SAV"_L1, "1");
        write(user + "/AppData/Roaming/lantern/log.txt"_L1, "x");
        write(user + "/AppData/Local/Packages/x/a"_L1, "x");
        write(user + "/Documents/other game/a"_L1, "x");
        write(w.game + "/saves/a/b/1.dat"_L1, "x");
        const auto lantern = SavePlaces::find(index, u"1234"_s, {}, {});
        QCOMPARE(SavePlaces::expand(lantern, w), QStringList{ user + "/AppData/Roaming/lantern/One.SAV"_L1 });
        QCOMPARE(SavePlaces::expand(SavePlaces::find(index, {}, {}, u"Moth"_s), w), QStringList{ w.game + "/saves/a/b/1.dat"_L1 });
        // Linux's own
        const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        write(data + "/lantern/s"_L1, "x");
        w.native = true;
        w.prefix.clear();
        QCOMPARE(SavePlaces::expand(lantern, w), QStringList{ data + "/lantern"_L1 });
        QDir(data + "/lantern"_L1).removeRecursively();

        QVERIFY(!SavePlaces::narrow(QDir::homePath(), w));
        QVERIFY(!SavePlaces::narrow(data, w));
        QVERIFY(!SavePlaces::narrow(u"/"_s, w));
        QVERIFY(!SavePlaces::narrow(w.game, w));
        QVERIFY(SavePlaces::narrow(w.game + "/saves"_L1, w));
    }

    void backups()
    {
        QTemporaryDir dir;
        const QString base = dir.path() + "/kept"_L1, saves = dir.path() + "/game/saves"_L1, file = dir.path() + "/other/slot.sav"_L1;
        const auto text = [](const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("gone"); };
        const auto have = [&] { return QDir(base).entryList({ u"20*"_s }, QDir::Dirs, QDir::Name); };
        QVERIFY(!Backups::copy(base, { saves }).error.isEmpty());
        QVERIFY(have().isEmpty());
        write(saves + "/1.sav"_L1, "first");
        write(saves + "/deep/2.sav"_L1, "second");
        write(file, "slot");
        const QStringList places{ saves, file };
        QVERIFY(Backups::copy(base, places).made);
        QVERIFY(!Backups::copy(base, places).made); // nothing changed
        QCOMPARE(have().size(), 1);
        const QString first = base + u'/' + have().first();

        QTest::qWait(20);
        write(saves + "/1.sav"_L1, "ruined");
        write(saves + "/3.sav"_L1, "new");
        QFile::remove(saves + "/deep/2.sav"_L1);
        write(file, "worse");
        QCOMPARE(Backups::putBack(first, places, {}), QString());
        QCOMPARE(text(saves + "/1.sav"_L1), QByteArray("first"));
        QCOMPARE(text(saves + "/deep/2.sav"_L1), QByteArray("second"));
        QCOMPARE(text(saves + "/3.sav"_L1), QByteArray("gone"));
        QCOMPARE(text(file), QByteArray("slot"));
        // The ruined ones can be had back too
        QCOMPARE(have().size(), 2);
        QCOMPARE(Backups::putBack(base + u'/' + have().last(), places, {}), QString());
        QCOMPARE(text(saves + "/1.sav"_L1), QByteArray("ruined"));
        QCOMPARE(text(saves + "/3.sav"_L1), QByteArray("new"));
        // In the game's own folder nothing is taken away
        QCOMPARE(Backups::putBack(first, places, dir.path() + "/game"_L1), QString());
        QCOMPARE(text(saves + "/3.sav"_L1), QByteArray("new"));
        QCOMPARE(text(saves + "/1.sav"_L1), QByteArray("first"));
        // A broken backup changes nothing
        write(base + "/2001-01-01 00-00-00/about.json"_L1, "{");
        QVERIFY(!Backups::putBack(base + "/2001-01-01 00-00-00"_L1, places, {}).isEmpty());
        QCOMPARE(text(saves + "/1.sav"_L1), QByteArray("first"));
        // Going back to the oldest, which makes way for the one made first
        for (int i = 0; i < 12; ++i) {
            write(saves + "/1.sav"_L1, QByteArray(i + 10, 'x'));
            QVERIFY(Backups::copy(base, places).made);
        }
        QCOMPARE(have().size(), 8);
        const QByteArray oldest = text(base + u'/' + have().first() + "/1/1.sav"_L1);
        write(saves + "/1.sav"_L1, "now");
        QCOMPARE(Backups::putBack(base + u'/' + have().first(), places, {}), QString());
        QCOMPARE(text(saves + "/1.sav"_L1), oldest);
        QVERIFY(!QFileInfo::exists(base + "/held"_L1));
    }

    void backupAfterPlay()
    {
        // From the library: an own game with its folder chosen by hand
        QTemporaryDir dir;
        write(dir.path() + "/Boats/run.sh"_L1, "#!/bin/sh\n");
        write(dir.path() + "/Boats saves/a.sav"_L1, "1");
        write(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/pelihalli/save-places.tsv"_L1, "x\t\t\t\t[]\n");
        Library lib;
        const QString id = lib.saveOwn({}, { { u"path"_s, dir.path() + "/Boats/run.sh"_L1 }, { u"name"_s, u"Paper Boats"_s } });
        Backups &b = *lib.backups();
        QVERIFY(b.covers(id));
        b.look(id);
        QTRY_VERIFY(b.state(id)[u"looked"_s].toBool());
        QVERIFY(!b.state(id)[u"error"_s].toString().isEmpty());
        QSignalSpy failed(&b, &Backups::failed);
        b.choosePlace(id, QDir::homePath());
        QCOMPARE(failed.size(), 1);
        b.choosePlace(id, dir.path() + "/Boats saves"_L1);
        QTRY_COMPARE(b.state(id)[u"places"_s].toStringList(), QStringList{ dir.path() + "/Boats saves"_L1 });
        b.backUp(id);
        QTRY_COMPARE(b.copies(id).size(), 1);
        QTRY_VERIFY(!b.state(id)[u"busy"_s].toBool());
        write(dir.path() + "/Boats saves/a.sav"_L1, "22");
        b.setOn(id, false);
        b.afterPlay(id);
        QVERIFY(!b.busy());
        b.setOn(id, true);
        b.afterPlay(id);
        QVERIFY(b.busy());
        QTRY_COMPARE_WITH_TIMEOUT(b.copies(id).size(), 2, 9000);
        QTRY_VERIFY(!b.busy());
        // Kept somewhere else from now on
        b.moveTo(dir.path() + "/drive"_L1);
        QTRY_COMPARE(b.folder(), dir.path() + "/drive/Pelihalli backups"_L1);
        QCOMPARE(b.copies(id).size(), 2);
        b.restore(id, b.copies(id).last().toMap()[u"name"_s].toString());
        QTRY_VERIFY(!b.busy());
        QFile f(dir.path() + "/Boats saves/a.sav"_L1);
        QVERIFY(f.open(QIODevice::ReadOnly) && f.readAll() == "1");
        b.moveTo({});
        QTRY_VERIFY(!b.busy());
        lib.removeOwn(id);
        QSettings().clear();
    }

    void stats()
    {
        Database db;
        QVERIFY(db.open(u":memory:"_s));
        GameModel model;
        const auto add = [&](const QString &id, const QString &source, qint64 playtime, bool hidden = false) {
            Game g;
            g.id = id;
            g.source = source;
            g.sourceId = g.name = id;
            g.playtime = playtime;
            g.hidden = hidden;
            model.put(g);
        };
        add(u"a"_s, u"steam"_s, 90000);
        add(u"b"_s, u"own"_s, 5000);
        add(u"c"_s, u"own"_s, 700, true);
        int n = 0;
        const auto session = [&](const QString &id, const QDateTime &from, qint64 seconds, qint64 asleep = 0) {
            const QString token = QString::number(++n);
            QVERIFY(db.startSession({ token, id, from.toSecsSinceEpoch(), from.toSecsSinceEpoch(), 0 }));
            QVERIFY(db.endSession(token, from.toSecsSinceEpoch() + seconds + asleep, seconds));
        };
        const QDate wednesday(2026, 3, 11);
        const int first = QLocale().firstDayOfWeek();
        const QDate start = wednesday.addDays(-((wednesday.dayOfWeek() - first + 7) % 7));
        session(u"a"_s, start.startOfDay().addSecs(3600 * 10), 3600);
        session(u"b"_s, start.addDays(1).startOfDay().addSecs(-1800), 3600); // over midnight
        session(u"a"_s, start.addDays(-2).startOfDay().addSecs(3600 * 9), 1200, 40000);
        session(u"c"_s, start.startOfDay().addSecs(3600), 999);
        Online online(&db, &model);
        Stores stores(&model);
        Achievements achievements(&model, &online, &stores);
        const Stats stats(&db, &model, &achievements, &online);
        QVariantMap w = stats.at(u"week"_s, 0, wednesday);
        QCOMPARE(w[u"seconds"_s].toInt(), 7200);
        QCOMPARE(w[u"before"_s].toInt(), 1200);
        QCOMPARE(w[u"games"_s].toInt(), 2);
        QCOMPARE(w[u"days"_s].toInt(), 2);
        QCOMPARE(w[u"streak"_s].toInt(), 2);
        QCOMPARE(w[u"bars"_s].toList().size(), 7);
        QCOMPARE(w[u"bars"_s].toList().at(0).toMap()[u"seconds"_s].toInt(), 5400);
        QCOMPARE(w[u"bars"_s].toList().at(1).toMap()[u"seconds"_s].toInt(), 1800);
        QVERIFY(!w[u"first"_s].toBool());
        w = stats.at(u"week"_s, -1, wednesday);
        QCOMPARE(w[u"seconds"_s].toInt(), 1200);
        QVERIFY(w[u"first"_s].toBool());
        QCOMPARE(stats.at(u"month"_s, 0, wednesday)[u"bars"_s].toList().size(), 31);
        QCOMPARE(stats.at(u"year"_s, 0, wednesday)[u"bars"_s].toList().at(2).toMap()[u"seconds"_s].toInt(), 8400);
        // A day of its own, also reached from the week's list and the bars
        w = stats.at(u"week"_s, 0, wednesday);
        const QVariantList dayList = w[u"dayList"_s].toList();
        QCOMPARE(dayList.size(), 2);
        QCOMPARE(dayList.last().toMap()[u"seconds"_s].toInt(), 5400); // the latest first
        QCOMPARE(dayList.last().toMap()[u"games"_s].toList().size(), 2);
        const int back = int(wednesday.daysTo(start));
        QCOMPARE(dayList.last().toMap()[u"offset"_s].toInt(), back);
        QCOMPARE(w[u"bars"_s].toList().first().toMap()[u"offset"_s].toInt(), back);
        const QVariantMap d = stats.at(u"day"_s, back, wednesday);
        QCOMPARE(d[u"seconds"_s].toInt(), 5400);
        QCOMPARE(d[u"bars"_s].toList().size(), 24);
        QCOMPARE(d[u"bars"_s].toList().at(10).toMap()[u"seconds"_s].toInt(), 3600);
        QCOMPARE(d[u"bars"_s].toList().at(23).toMap()[u"seconds"_s].toInt(), 1800);
        const QVariantList sessions = d[u"sessions"_s].toList();
        QCOMPARE(sessions.size(), 2);
        QCOMPARE(sessions.first().toMap()[u"id"_s].toString(), u"a"_s);
        QCOMPARE(sessions.last().toMap()[u"to"_s].toLongLong(), start.addDays(1).startOfDay().toSecsSinceEpoch()); // goes on the next day
        QCOMPARE(stats.at(u"day"_s, back + 1, wednesday)[u"before"_s].toInt(), 5400);
        QVERIFY(stats.at(u"day"_s, 1000, wednesday)[u"sessions"_s].toList().isEmpty());
        QCOMPARE(stats.at(u"year"_s, 0, wednesday)[u"bars"_s].toList().at(1).toMap()[u"offset"_s].toInt(), -1);
        const QVariantMap all = stats.at(u"all"_s, 0, wednesday);
        QCOMPARE(all[u"seconds"_s].toInt(), 95000);
        QCOMPARE(all[u"top"_s].toList().first().toMap()[u"id"_s].toString(), u"a"_s);
        QCOMPARE(all[u"longest"_s].toMap()[u"seconds"_s].toInt(), 3600);
    }

    void shortcuts()
    {
        Game g;
        g.id = u"own:a b\"$x"_s;
        g.name = u"100% \\ Boats\nExec=evil"_s;
        const QByteArray e = Shortcuts::entry(g, u"/opt/my apps/pelihalli"_s, {}, false);
        QVERIFY(e.contains("\nName=100% \\\\ Boats Exec=evil\n"));
        QVERIFY(e.contains("\nExec=\"/opt/my apps/pelihalli\" --play \"own:a b\\\\\"\\\\$x\"\n"));
        QCOMPARE(e.count("\nExec="), 1);

        QTemporaryDir dir;
        write(dir.path() + "/run.sh"_L1, "#!/bin/sh\n");
        Library lib;
        const QString id = lib.saveOwn({}, { { u"path"_s, dir.path() + "/run.sh"_L1 }, { u"name"_s, u"Paper Boats"_s } });
        QCOMPARE(lib.findGame(u"paper boats"_s), id);
        QCOMPARE(lib.findGame(id), id);
        QCOMPARE(lib.findGame(u"paper"_s), QString());
        Shortcuts &s = *lib.shortcuts();
        const auto entries = [] { return QDir(Shortcuts::menuFolder()).entryList({ u"pelihalli-own-*.desktop"_s }, QDir::Files); };
        QVERIFY(!entries().contains(u"pelihalli-"_s + QString(id).replace(u':', u'-') + ".desktop"_L1));
        s.setAll(true);
        QVERIFY(entries().contains(u"pelihalli-"_s + QString(id).replace(u':', u'-') + ".desktop"_L1));
        QVERIFY(!s.state(id)[u"menu"_s].toBool()); // not one of its own
        s.set(id, u"menu"_s, true);
        QVERIFY(s.state(id)[u"menu"_s].toBool());
        s.setAll(false);
        QCOMPARE(entries().size(), 1);
        s.set(id, u"desktop"_s, true);
        QVERIFY(s.state(id)[u"desktop"_s].toBool());
        // They go with the game
        lib.removeOwn(id);
        s.sync();
        QCOMPARE(entries().size(), 0);
        QVERIFY(QDir(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)).entryList({ u"pelihalli-*"_s }).isEmpty());
        QSettings().clear();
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

    // One that was just beginning when the rest was told to close is easily missed
    void stopMissed()
    {
        const QString at = m_home.path() + "/Missed"_L1, script = at + "/start.sh"_L1;
        // Not seen as the game's until after the others were told. What only begins then is saving, and is left alone.
        write(script, R"(#!/bin/sh
(T=$PELIHALLI_SESSION; exec env -u PELIHALLI_SESSION T=$T sh -c 'touch hidden; until [ -e told ]; do sleep 0.02; done; exec env PELIHALLI_SESSION=$T sleep 60') &
trap 'touch told; sleep 1.5; touch saved; exit' TERM
while :; do sleep 0.05; done
)");
        Library lib;
        QTRY_VERIFY(lib.ready());
        const QString id = lib.saveOwn({}, { { u"path"_s, script } });
        QVERIFY(lib.makeExecutable(id));
        QCOMPARE(lib.play(id), QString());
        QTRY_VERIFY(QFile::exists(at + "/hidden"_L1));
        QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(id), u"running"_s, 9000);
        QTest::qWait(300);
        lib.stop(id);
        QTRY_COMPARE_WITH_TIMEOUT(lib.games()->state(id), QString(), 9000);
        QVERIFY(QFile::exists(at + "/saved"_L1));
        lib.removeOwn(id);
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

    void steamAchievements()
    {
        const auto section = [](const QByteArray &name, const QByteArray &content) { return '\0' + name + '\0' + content + '\x8'; };
        const auto text = [](const QByteArray &name, const QByteArray &v) { return '\1' + name + '\0' + v + '\0'; };
        const auto number = [](const QByteArray &name, quint32 v) { QByteArray b(4, 0); qToLittleEndian(v, b.data()); return '\2' + name + '\0' + b; };
        const auto bit = [&](int n, const QByteArray &key, const QByteArray &name, bool hidden) {
            return section(QByteArray::number(n), text("name", key) + section("display", section("name", text("german", "x") + text("english", name)) + text("desc", "Do it")
                                                  + text("hidden", hidden ? "1" : "0") + text("icon", key + ".jpg") + text("icon_gray", key + "_g.jpg")) + number("bit", quint32(n)));
        };
        const QByteArray schema = section("620", text("gamename", "Portal 2") + section("stats", section("1", number("type", 1) + text("name", "jumps"))
                                          + section("2", text("type", "4") + section("bits", bit(0, "A", "First", false) + bit(31, "B", "Last", true))))) + '\x8';
        const QByteArray stats = section("cache", number("crc", 7) + section("1", number("data", 3)) + section("2", number("data", 0x80000000u) + section("AchievementTimes", number("31", 1700000000)))) + '\x8';
        const QString folder = m_steam + "/appcache/stats/"_L1;
        write(folder + "UserGameStatsSchema_620.bin"_L1, schema);
        write(folder + "UserGameStats_2_620.bin"_L1, stats); // the account is 76561197960265730

        // Broken files give what can be read, and never more
        for (qsizetype n = 0; n < schema.size(); ++n)
            Achievements::steamFiles(Vdf::parseBinary(schema.first(n)), Vdf::parseBinary(stats.first(std::min(n, stats.size()))), u"620"_s);

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QHash<QByteArray, std::pair<QByteArray, QByteArray>> pages; // path → status, body
        QByteArrayList asked;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *s = server.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [&, s] {
                const QByteArray path = s->readAll().split(' ').value(1);
                asked << path;
                const auto [status, body] = pages.value(path.split('?').first(), { "404 No", "" });
                s->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->disconnectFromHost();
            });
        });
        const QByteArray at = "http://127.0.0.1:" + QByteArray::number(server.serverPort());
        QSettings().setValue(u"online"_s, false);
        qputenv("PELIHALLI_ONLINE_API", at);
        qputenv("PELIHALLI_STEAM_API", at);
        Library lib;
        QTRY_VERIFY(lib.ready());
        Achievements &a = *lib.achievements();
        const QString id = u"steam:620"_s;
        // Without the internet. Asked for, as an earlier test may just have looked.
        a.refresh(id);
        QVariantMap all = a.of(id);
        QCOMPARE(all[u"state"_s].toString(), u"ready"_s);
        QCOMPARE(all[u"total"_s].toInt(), 2);
        QVariantMap last = all[u"items"_s].toList().first().toMap(); // done ones first
        QCOMPARE(last[u"name"_s].toString(), u"Last"_s);
        QCOMPARE(last[u"when"_s].toLongLong(), 1700000000);
        QVERIFY(!last[u"hidden"_s].toBool() && last[u"done"_s].toBool()); // not a secret any more
        QVERIFY(last[u"icon"_s].toString().endsWith("/620/B.jpg"_L1));
        QVERIFY(all[u"items"_s].toList().last().toMap()[u"icon"_s].toString().endsWith("/620/A_g.jpg"_L1));
        QVERIFY(asked.isEmpty());
        a.newest(5);
        QTRY_COMPARE(a.newest(5).size(), 1);
        QCOMPARE(a.totals()[u"done"_s].toInt(), 1);

        // With a key: what Steam says wins, with how many have each
        QSettings().setValue(u"online"_s, true);
        pages["/steam/ISteamUserStats/GetPlayerAchievements/v1/"] = { "200 OK", R"({"playerstats":{"success":true,"achievements":[{"apiname":"A","achieved":1,"unlocktime":1750000000,"name":"First"},{"apiname":"B","achieved":1,"unlocktime":1700000000}]}})" };
        pages["/steam/ISteamUserStats/GetGlobalAchievementPercentagesForApp/v2/"] = { "200 OK", R"({"achievementpercentages":{"achievements":[{"name":"A","percent":"50.5"},{"name":"B","percent":3}]}})" };
        const QString key(32, u'B');
        lib.setSteamKey(key);
        a.refresh(id);
        QTRY_COMPARE(a.of(id)[u"done"_s].toInt(), 2);
        QCOMPARE(a.of(id)[u"items"_s].toList().first().toMap()[u"rarity"_s].toDouble(), 50.5);
        // One more than the files know: names come from Steam as well
        pages["/steam/ISteamUserStats/GetPlayerAchievements/v1/"].second = R"({"playerstats":{"success":true,"achievements":[{"apiname":"A","achieved":0},{"apiname":"C","achieved":1,"unlocktime":5}]}})";
        pages["/steam/ISteamUserStats/GetSchemaForGame/v2/"] = { "200 OK", R"({"game":{"availableGameStats":{"achievements":[{"name":"A","displayName":"First","hidden":0,"icon":"i","icongray":"g"},{"name":"C","displayName":"New","hidden":1}]}}})" };
        a.refresh(id);
        QTRY_COMPARE(a.of(id)[u"items"_s].toList().first().toMap()[u"name"_s].toString(), u"New"_s);
        // A closed profile: back to the files
        pages["/steam/ISteamUserStats/GetPlayerAchievements/v1/"] = { "403 Forbidden", R"({"playerstats":{"error":"Profile is not public","success":false}})" };
        a.refresh(id);
        QTRY_COMPARE(a.of(id)[u"items"_s].toList().first().toMap()[u"name"_s].toString(), u"Last"_s);
        // None there, and said why
        a.refresh(u"steam:70"_s);
        if (game(lib, u"steam:70"_s))
            QTRY_VERIFY(a.of(u"steam:70"_s)[u"note"_s].toString().contains("public"_L1));
        QVERIFY(!QJsonDocument::fromVariant(a.of(id)).toJson().contains(key.toLatin1()));
        lib.setSteamKey({});
        qunsetenv("PELIHALLI_ONLINE_API");
        qunsetenv("PELIHALLI_STEAM_API");
        QSettings().clear();
    }

    void portal()
    {
        Portal p;
        QSignalSpy chosen(&p, &Portal::chosen), canceled(&p, &Portal::canceled), missing(&p, &Portal::missing);
        const QString name = u"org.freedesktop.portal.Desktop"_s;
        QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"portal"_s);
        // With the desktop's own portal there, this would open a real file dialog
        if (bus.isConnected() && bus.interface()->isServiceRegistered(name))
            QSKIP("needs a session bus of its own, as from dbus-run-session");
        if (!bus.isConnected() || !bus.interface()->activatableServiceNames().value().contains(name)) {
            p.ask(u"A file"_s, false, u"/tmp"_s, {}, {});
            QTRY_COMPARE(missing.count(), 1); // nobody there
        }
        if (!bus.isConnected())
            QSKIP("needs a session bus, as from dbus-run-session");
        missing.clear();
        FakePortal fake;
        QVERIFY(bus.registerObject(u"/org/freedesktop/portal/desktop"_s, &fake, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService(name));
        fake.uris = { u"file:///tmp/a%20b%23%C3%A4.png"_s };
        p.ask(u"A picture"_s, false, u"/tmp"_s, u"Pictures"_s, { u"png"_s, u"jpg"_s });
        QTRY_COMPARE(chosen.count(), 1);
        QCOMPARE(chosen.first().first().toString(), u"/tmp/a b#\u00e4.png"_s);
        QCOMPARE(fake.filters, u"a(sa(us))"_s);
        QCOMPARE(fake.options.value(u"current_folder"_s).toByteArray(), QByteArray("/tmp\0", 5));
        QCOMPARE(fake.options.value(u"directory"_s).toBool(), false);
        fake.response = 1;
        p.ask(u"A folder"_s, true, {}, {}, {});
        QTRY_COMPARE(canceled.count(), 1);
        QVERIFY(fake.options.value(u"directory"_s).toBool() && !fake.options.contains(u"filters"_s));
        fake.response = 2;
        p.ask(u"A folder"_s, true, {}, {}, {});
        QTRY_COMPARE(missing.count(), 1);
        QCOMPARE(chosen.count(), 1);
        bus.unregisterService(name);
        QDBusConnection::disconnectFromBus(u"portal"_s);
    }

    void windowWatch()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath(u"hypr/abc"_s);
        QLocalServer server;
        QVERIFY(server.listen(dir.path() + "/hypr/abc/.socket2.sock"_L1));
        const QByteArray runtime = qgetenv("XDG_RUNTIME_DIR");
        qputenv("XDG_RUNTIME_DIR", dir.path().toUtf8());
        qputenv("HYPRLAND_INSTANCE_SIGNATURE", "abc");
        WindowWatch w;
        w.dialogDelay = 150;
        w.goneDelay = w.waitDelay = 100;
        w.openDelay = 20;
        w.setupDelay = 200;
        w.gameAge = 150;
        QSignalSpy appeared(&w, &WindowWatch::appeared), gone(&w, &WindowWatch::gone);
        w.setWatching(true);
        QTRY_VERIFY(w.works() && server.hasPendingConnections());
        QLocalSocket *s = server.nextPendingConnection();
        const auto say = [&s](const char *text) { s->write(text); s->flush(); };
        // Pelihalli, Steam's main window, and one of Steam's that's gone again soon
        say("workspace>>2\nopenwindow>>1,1,pelihalli,Pelihalli\nopenwindow>>2,1,steam,Steam\nopenwindow>>3,1,steam,Launching, please wait\nclosewin");
        QTest::qWait(60);
        say("dow>>3\n");
        QTest::qWait(250);
        QCOMPARE(appeared.count(), 0);
        // A launcher that makes way for the game, then the game closing
        say("openwindow>>4,1,launcher.exe,Hello, you\n");
        QTRY_COMPARE(appeared.count(), 1);
        say("closewindow>>4\nopenwindow>>5,1,steam_app_620,Portal 2\n");
        QTest::qWait(200);
        QCOMPARE(gone.count(), 0);
        say("closewindow>>5\n");
        QTRY_COMPARE(gone.count(), 1);
        QVERIFY(gone.first().first().toBool()); // open long enough to be the game
        // A question of Steam's that was asked for counts at once, and is over once it's closed
        w.setWatching(false);
        w.dialogDelay = w.waitDelay = 60000;
        appeared.clear();
        gone.clear();
        w.setProperty("quick", true);
        w.setWatching(true);
        QTRY_VERIFY(w.works() && server.hasPendingConnections());
        s = server.nextPendingConnection();
        say("openwindow>>7,1,steam,Install\n");
        QTRY_COMPARE(appeared.count(), 1);
        say("closewindow>>7\n");
        QTRY_COMPARE(gone.count(), 1);
        w.setProperty("quick", false);
        w.dialogDelay = 150;
        // A first start: windows that come and go, and Wine's own, aren't the game
        w.setWatching(false);
        w.setWatching(true);
        QTRY_VERIFY(w.works() && server.hasPendingConnections());
        s = server.nextPendingConnection();
        w.waitDelay = 400;
        appeared.clear();
        gone.clear();
        say("openwindow>>a,1,steam_app_0,\nclosewindow>>a\nopenwindow>>b,1,steam_app_0,Wine configuration\n");
        QTest::qWait(120);
        say("closewindow>>b\n");
        QTest::qWait(120);
        QCOMPARE(appeared.count(), 0);
        // One that stays a little, then another: no coming back in between
        say("openwindow>>c,1,steam_app_0,Preparing\n");
        QTRY_COMPARE(appeared.count(), 1);
        say("closewindow>>c\n");
        QTest::qWait(200);
        say("openwindow>>d,1,steam_app_0,CrossCode\n");
        QTest::qWait(450);
        QCOMPARE(gone.count(), 0);
        say("closewindow>>d\n");
        QTRY_COMPARE(gone.count(), 1);
        // One of Steam's that stays wants an answer
        const int before = int(appeared.count());
        say("openwindow>>6,1,steam,Cloud conflict\n");
        QTRY_COMPARE(appeared.count(), before + 1);
        w.setWatching(false);
        QTRY_VERIFY(!w.works());
        qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
        qputenv("XDG_RUNTIME_DIR", runtime);
    }

    void trophies()
    {
        QTemporaryDir dir;
        const QString set = m_home.path() + "/.var/app/net.rpcs3.RPCS3/config/rpcs3/dev_hdd0/home/00000001/trophy/NPWR00001_00"_L1;
        write(set + "/TROPCONF.SFM"_L1, "<!--Sce-Np-Trophy-Signature: 00--><trophyconf version=\"1.1\"><title-name>Brass Harbour\xe2\x84\xa2</title-name>"
              "<trophy id=\"000\" hidden=\"no\" ttype=\"P\" pid=\"-1\"><name>All of it</name><detail>Get the rest</detail></trophy>"
              "<trophy id=\"001\" hidden=\"yes\" ttype=\"B\" pid=\"000\"><name>Ahoy &amp; on</name><detail>Set sail</detail></trophy></trophyconf>");
        write(set + "/TROP001.PNG"_L1, "x");
        const auto n32 = [](quint32 v) { QByteArray b(4, 0); qToBigEndian(v, b.data()); return b; };
        const auto n64 = [](quint64 v) { QByteArray b(8, 0); qToBigEndian(v, b.data()); return b; };
        const quint64 tick = (62135596800ull + 1700000000ull) * 1000000;
        QByteArray usr = n32(0x818F54AD) + n32(0) + n32(2) + n32(0) + QByteArray(32, 0);
        usr += n32(4) + n32(0x50) + n32(1) + n32(0) + n64(112) + n64(0);
        usr += n32(6) + n32(0x60) + n32(1) + n32(2) + n64(112) + n64(0);
        for (quint32 i = 0; i < 2; ++i)
            usr += n32(6) + n32(0x60) + n32(i) + n32(0) + n32(i) + n32(i) + n32(0) + n32(0) + n64(i ? tick : 0) + n64(i ? tick : 0) + QByteArray(64, 0);
        write(set + "/TROPUSR.DAT"_L1, usr);

        Game g;
        g.source = u"rom"_s;
        g.platform = u"ps3"_s;
        g.name = u"brass harbour"_s;
        g.path = dir.path() + "/Brass Harbour.iso"_L1;
        QCOMPARE(Achievements::trophyFolder(g), set); // by its name
        g.name = u"Something else"_s;
        QVERIFY(Achievements::trophyFolder(g).isEmpty());
        g.path = dir.path() + "/BLES00001/PS3_GAME/USRDIR/EBOOT.BIN"_L1;
        write(g.path, "x");
        QDir().mkpath(dir.path() + "/BLES00001/PS3_GAME/TROPDIR/NPWR00001_00"_L1);
        QCOMPARE(Achievements::trophyFolder(g), set); // by what's in the game

        const Achievements::List list = Achievements::trophies(set);
        QCOMPARE(list.items.size(), 2);
        QCOMPARE(list.done(), 1);
        QCOMPARE(list.items.at(1).name, u"Ahoy & on"_s);
        QCOMPARE(list.items.at(1).when, 1700000000);
        QCOMPARE(list.items.at(1).worth, u"Bronze"_s);
        QVERIFY(list.items.at(1).icon.endsWith("TROP001.PNG"_L1));
        QCOMPARE(Achievements::trophies({}).state, u"none"_s);
        for (qsizetype n = 0; n < usr.size(); n += 7) { // cut off anywhere
            write(set + "/TROPUSR.DAT"_L1, usr.first(n));
            QCOMPARE(Achievements::trophies(set).items.size(), 2);
        }
    }

    void xenia();
    void retroSettings();
    void retroStates();
    void setups();
    void setupsCompared();
    void padLayout();
    void remapper();
    void layouts();
    void arcade();
    void appImages();

    void retroAchievements()
    {
        QTemporaryDir dir;
        const auto md5 = [](const QByteArray &d) { return QString::fromLatin1(QCryptographicHash::hash(d, QCryptographicHash::Md5).toHex()); };
        const QByteArray body(16384, 'n');
        write(dir.path() + "/a.nes"_L1, "NES\x1a" + QByteArray(12, 0) + body);
        QCOMPARE(Achievements::romHash(dir.path() + "/a.nes"_L1, u"nes"_s), md5(body));
        write(dir.path() + "/a.sfc"_L1, QByteArray(512, 'h') + body);
        QCOMPARE(Achievements::romHash(dir.path() + "/a.sfc"_L1, u"snes"_s), md5(body));
        write(dir.path() + "/a.z64"_L1, QByteArray::fromHex("8037124001020304"));
        write(dir.path() + "/a.v64"_L1, QByteArray::fromHex("3780401202010403"));
        write(dir.path() + "/a.n64"_L1, QByteArray::fromHex("4012378004030201"));
        for (const auto &f : { "/a.z64"_L1, "/a.v64"_L1, "/a.n64"_L1 })
            QCOMPARE(Achievements::romHash(dir.path() + f, u"n64"_s), md5(QByteArray::fromHex("8037124001020304")));
        QVERIFY(Achievements::romHash(dir.path() + "/a.nes"_L1, u"ps2"_s).isEmpty());
        for (const Emulators::Console &c : Emulators::consoles())
            QVERIFY2(Achievements::retroConsole(c.id) || QStringList({ u"switch"_s, u"3ds"_s, u"ps3"_s, u"ps4"_s, u"vita"_s, u"wiiu"_s, u"xbox"_s, u"scummvm"_s, u"xbox360"_s, u"a5200"_s, u"naomi"_s, u"dos"_s, u"amiga"_s, u"cd32"_s, u"c64"_s }).contains(c.id), qPrintable(c.id));

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QByteArrayList asked;
        const QByteArray rom(1000, 'r');
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *s = server.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [&, s] {
                const QByteArray path = s->readAll().split(' ').value(1);
                asked << path;
                QByteArray status = "200 OK", out = "[]";
                if (!path.contains("y=goodkey"))
                    status = "401 Unauthorized", out = R"({"message":"Unauthenticated."})";
                else if (path.contains("GetUserProfile"))
                    out = R"({"User":"Mossy","TotalPoints":3})";
                else if (path.contains("GetGameList"))
                    out = R"([{"Title":"Other","ID":1,"Hashes":["00"]},{"Title":"~Hack~ Tiny Boats","ID":2,"Hashes":[]},{"Title":"Kleine Boote | Tiny Boats","ID":3,"Hashes":[]},{"Title":"By its file","ID":4,"Hashes":[")" + md5(rom).toLatin1() + R"("]}])";
                else if (path.contains("GetGameInfoAndUserProgress"))
                    out = R"({"ID":3,"NumDistinctPlayers":200,"Achievements":{"9":{"ID":9,"Title":"Anchor","Description":"Drop it","Points":5,"BadgeName":"0009","NumAwarded":50,"DateEarned":"2026-01-02 03:04:05"},"8":{"ID":8,"Title":"Sail","Description":"Set it","Points":10,"BadgeName":"0008","NumAwarded":10}}})";
                s->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(out.size()) + "\r\n\r\n" + out);
                s->disconnectFromHost();
            });
        });
        qputenv("PELIHALLI_ONLINE_API", "http://127.0.0.1:" + QByteArray::number(server.serverPort()));
        QSettings().setValue(u"online"_s, true);
        write(dir.path() + "/Boats.gba"_L1, "x");
        write(dir.path() + "/Hashed.gba"_L1, rom);
        Library lib;
        QTRY_VERIFY(lib.ready());
        const QString byName = lib.saveOwn({}, { { u"path"_s, dir.path() + "/Boats.gba"_L1 }, { u"name"_s, u"Tiny Boats"_s }, { u"console"_s, u"gba"_s } });
        const QString byFile = lib.saveOwn({}, { { u"path"_s, dir.path() + "/Hashed.gba"_L1 }, { u"name"_s, u"Whatever"_s }, { u"console"_s, u"gba"_s } });
        QVERIFY(game(lib, byName)->emulated());
        Achievements &a = *lib.achievements();
        a.open(byName);
        QVERIFY(a.of(byName)[u"note"_s].toString().contains("key"_L1));
        QSignalSpy failed(&a, &Achievements::failed);
        a.setRetro(u"mossy"_s, u"badkey"_s);
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(!failed.first().first().toString().contains("badkey"_L1));
        QVERIFY(a.retroUser().isEmpty());
        a.setRetro(u"mossy"_s, u"goodkey"_s);
        QTRY_COMPARE(a.retroUser(), u"Mossy"_s); // as it's written there
        const QFileInfo file(m_home.path() + "/.config/pelihalli/retroachievements"_L1);
        QVERIFY(file.exists() && !(file.permissions() & (QFile::ReadGroup | QFile::ReadOther)));
        a.open(byName);
        QTRY_COMPARE(a.of(byName)[u"total"_s].toInt(), 2);
        QVERIFY(asked.last().contains("g=3"));
        const QVariantMap first = a.of(byName)[u"items"_s].toList().first().toMap();
        QCOMPARE(first[u"name"_s].toString(), u"Anchor"_s);
        QCOMPARE(first[u"rarity"_s].toDouble(), 25.0);
        QCOMPARE(first[u"worth"_s].toString(), u"5 points"_s);
        a.open(byFile);
        QTRY_COMPARE(a.of(byFile)[u"total"_s].toInt(), 2);
        QVERIFY(asked.last().contains("g=4"));
        QCOMPARE(std::count_if(asked.begin(), asked.end(), [](const QByteArray &p) { return p.contains("GetGameList"); }), 1);
        a.setRetro({}, {});
        QVERIFY(!QFile::exists(file.filePath()));
        lib.removeOwn(byName);
        lib.removeOwn(byFile);
        qunsetenv("PELIHALLI_ONLINE_API");
        QSettings().clear();
    }

    static QByteArray content(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(not there)");
    }

    void modPackages()
    {
        const QByteArray json = R"([{"route":"BepInEx/plugins","defaultFileExtensions":[".dll"],"trackingMethod":"subdir","subRoutes":[],"isDefaultLocation":true},
            {"route":"BepInEx/patchers","defaultFileExtensions":[],"trackingMethod":"subdir","subRoutes":[]},
            {"route":"BepInEx/monomod","defaultFileExtensions":[".mm.dll"],"trackingMethod":"subdir","subRoutes":[]},
            {"route":"BepInEx/config","defaultFileExtensions":[],"trackingMethod":"none","subRoutes":[]}])";
        const QList<ModFiles::Rule> rules = ModFiles::rules(QJsonDocument::fromJson(json).array());
        QCOMPARE(rules.size(), 4);
        QTemporaryDir dir;
        const QString p = dir.path() + "/mod"_L1;
        for (const char *f : { "manifest.json", "Boat.dll", "Hook.mm.dll", "plugins/Deep/pic.png", "BepInEx/config/boat.cfg", "extra/Other.dll", "Patchers/pre.dll" })
            write(p + u'/' + QLatin1String(f), f);
        QFile::link(u"/etc/passwd"_s, p + "/plugins/link.dll"_L1);
        QHash<QString, QString> to;
        for (const ModFiles::File &f : ModFiles::package(p, u"bepinex"_s, rules, {}, u"Me-Boat"_s))
            to.insert(f.from, f.to);
        QCOMPARE(to, (QHash<QString, QString>{ { u"manifest.json"_s, u"BepInEx/plugins/Me-Boat/manifest.json"_s }, { u"Boat.dll"_s, u"BepInEx/plugins/Me-Boat/Boat.dll"_s },
                     { u"Hook.mm.dll"_s, u"BepInEx/monomod/Me-Boat/Hook.mm.dll"_s }, { u"plugins/Deep/pic.png"_s, u"BepInEx/plugins/Me-Boat/Deep/pic.png"_s },
                     { u"BepInEx/config/boat.cfg"_s, u"BepInEx/config/boat.cfg"_s }, { u"extra/Other.dll"_s, u"BepInEx/plugins/Me-Boat/Other.dll"_s },
                     { u"Patchers/pre.dll"_s, u"BepInEx/patchers/Me-Boat/pre.dll"_s } }));

        const QString l = dir.path() + "/loader"_L1;
        write(l + "/manifest.json"_L1, "x");
        write(l + "/BepInExPack/winhttp.dll"_L1, "x");
        write(l + "/BepInExPack/BepInEx/core/a.dll"_L1, "x");
        QCOMPARE(ModFiles::loaderPackage(l, u"bepinex"_s, u"BepInExPack"_s),
                 (QList<ModFiles::File>{ { u"BepInExPack/BepInEx/core/a.dll"_s, u"BepInEx/core/a.dll"_s }, { u"BepInExPack/winhttp.dll"_s, u"winhttp.dll"_s } }));

        // Names with "\" in them, as some Windows programs write
        write(dir.path() + "/odd/plugins\\x.dll"_L1, "x");
        write(dir.path() + "/odd/..\\..\\out.dll"_L1, "x");
        ModFiles::straighten(dir.path() + "/odd"_L1);
        QVERIFY(QFile::exists(dir.path() + "/odd/plugins/x.dll"_L1));
        QVERIFY(!QFile::exists(QFileInfo(dir.path()).path() + "/out.dll"_L1));

        // Files without instructions
        const QString g = dir.path() + "/game"_L1;
        write(g + "/Data/a.txt"_L1, "x");
        write(g + "/Ship/Content/Paks/main.pak"_L1, "x");
        write(dir.path() + "/a/My Mod v1/readme.txt"_L1, "x");
        write(dir.path() + "/a/My Mod v1/data/b.bin"_L1, "x");
        QCOMPARE(ModFiles::places(dir.path() + "/a"_L1, g, u"M"_s, {}).first(), (ModFiles::Place{ u"My Mod v1"_s, {}, true }));
        write(dir.path() + "/b/Skin/skin.pak"_L1, "x");
        QCOMPARE(ModFiles::places(dir.path() + "/b"_L1, g, u"M"_s, {}).first(), (ModFiles::Place{ u"Skin"_s, u"Ship/Content/Paks/~mods"_s, true }));
        write(dir.path() + "/c/thing.bin"_L1, "x");
        const auto unsure = ModFiles::places(dir.path() + "/c"_L1, g, u"M"_s, u"Data/x"_s);
        QCOMPARE(unsure.size(), 2);
        QVERIFY(!unsure.first().sure && unsure.first().to == "Data/x"_L1 && unsure.last().to.isEmpty());

        const QByteArray reg = "WINE REGISTRY Version 2\n\n[Software\\\\Wine\\\\DllOverrides] 1700000000\n#time=1\n\"version\"=\"builtin\"\n\n[Software\\\\Wine\\\\Drives] 1\n\"a\"=\"b\"\n";
        const QByteArray told = ModFiles::withOverrides(reg, { u"version"_s, u"winhttp"_s });
        QCOMPARE(told, QByteArray(reg).replace("\"version\"=\"builtin\"\n", "\"version\"=\"native,builtin\"\n\"winhttp\"=\"native,builtin\"\n"));
        QCOMPARE(ModFiles::withOverrides(told, { u"winhttp"_s }), told);
        const QByteArray fresh = ModFiles::withOverrides("WINE REGISTRY Version 2\n\n[A] 1\n\"a\"=\"b\"\n", { u"winhttp"_s });
        QVERIFY(fresh.startsWith("WINE REGISTRY Version 2\n\n[A] 1\n\"a\"=\"b\"\n\n[Software\\\\Wine\\\\DllOverrides]") && fresh.endsWith("\n\"winhttp\"=\"native,builtin\"\n"));
        QCOMPARE(ModFiles::withOverrides(fresh, { u"winhttp"_s }), fresh);
    }

    // Where other mod loaders want their files, and what the game has to be told
    void modLoaders()
    {
        QTemporaryDir dir;
        int n = 0;
        const auto files = [&](const QStringList &names) {
            const QString at = dir.path() + u'/' + QString::number(++n);
            for (const QString &f : names)
                write(at + u'/' + f, "x");
            return at;
        };
        const auto to = [](const QList<ModFiles::File> &list) {
            QStringList out;
            for (const ModFiles::File &f : list)
                out << f.to;
            out.sort();
            return out;
        };
        const QStringList all{ u"manifest.json"_s, u"dwmapi.dll"_s, u"UE4SS/ue4ss.dll"_s, u"UE4SS/UE4SS-settings.ini"_s, u"UE4SS/Mods/Keybinds/main.lua"_s };
        QCOMPARE(to(ModFiles::loaderPackage(files(all), u"shimloader"_s, {}, u"Pal"_s)),
                 (QStringList{ u"Pal/Binaries/Win64/UE4SS-settings.ini"_s, u"Pal/Binaries/Win64/dwmapi.dll"_s, u"Pal/Binaries/Win64/ue4ss.dll"_s, u"shimloader/mod/Keybinds/main.lua"_s }));
        QCOMPARE(to(ModFiles::loaderPackage(files({ u"version.dll"_s, u"lovely/dump.toml"_s, u"README.md"_s, u"other.exe"_s }), u"lovely"_s, {})), (QStringList{ u"mods/lovely/dump.toml"_s, u"version.dll"_s }));
        QCOMPARE(to(ModFiles::package(files({ u"lovely.toml"_s, u"src/a.lua"_s }), u"lovely"_s, {}, {}, u"Me-Card"_s)), (QStringList{ u"mods/Me-Card/lovely.toml"_s, u"mods/Me-Card/src/a.lua"_s }));
        QCOMPARE(to(ModFiles::package(files({ u"manifest.json"_s, u"GDWeave/mods/Fish/manifest.json"_s, u"GDWeave/mods/Fish/fish.dll"_s }), u"gdweave"_s, {}, {}, u"Me-Fish"_s)),
                 (QStringList{ u"GDWeave/mods/Me-Fish/fish.dll"_s, u"GDWeave/mods/Me-Fish/manifest.json"_s }));
        QCOMPARE(to(ModFiles::package(files({ u"plugins/main.lua"_s, u"config/a.cfg"_s, u"readme.md"_s }), u"return-of-modding"_s, ModFiles::ownRules(u"return-of-modding"_s), {}, u"Me-Rom"_s)),
                 (QStringList{ u"ReturnOfModding/config/Me-Rom/a.cfg"_s, u"ReturnOfModding/plugins/Me-Rom/main.lua"_s, u"ReturnOfModding/plugins/Me-Rom/readme.md"_s }));
        QCOMPARE(to(ModFiles::package(files({ u"Me-Deck-1.0.0.zip"_s }), u"godotml"_s, {}, {}, u"Me-Deck"_s)), QStringList{ u"mods/Me-Deck.ts.zip"_s });
        QCOMPARE(ModFiles::overrides({ u"Pal/Binaries/Win64/dwmapi.dll"_s, u"shimloader/mod/x/version.dll"_s, u"d3d12.dll"_s }), (QStringList{ u"d3d12"_s, u"dwmapi"_s }));
        QVERIFY(ModFiles::startArguments(u"bepinex"_s).isEmpty() && ModFiles::startArguments(u"lovely"_s).contains(u"@/mods"_s));

        // Of others' settings, only settings
        const QString s = files({ u"BepInEx/config/a.cfg"_s, u"BepInEx/config/a.dll"_s, u"BepInEx/config/run.bat"_s, u"top.cfg"_s, u"Data/game.ini"_s });
        QFile::link(u"/etc"_s, s + "/BepInEx/config/etc"_L1);
        ModFiles::onlySettings(s);
        QVERIFY(QFile::exists(s + "/BepInEx/config/a.cfg"_L1));
        for (const char *gone : { "BepInEx/config/a.dll", "BepInEx/config/run.bat", "top.cfg", "Data/game.ini", "BepInEx/config/etc" })
            QVERIFY2(!QFileInfo::exists(s + u'/' + QLatin1String(gone)), gone);
    }

    void modProfiles()
    {
        if (QStandardPaths::findExecutable(u"bsdtar"_s).isEmpty())
            QSKIP("needs bsdtar");
        const auto q = [](const char *json) { return QByteArray(json).replace('\'', '"'); };
        QTemporaryDir dir;
        const auto zip = [&](const QHash<QString, QByteArray> &files) {
            QTemporaryDir box;
            for (auto it = files.begin(); it != files.end(); ++it)
                write(box.path() + "/in/"_L1 + it.key(), it.value());
            QProcess::execute(u"bsdtar"_s, { u"-acf"_s, box.path() + "/x.zip"_L1, u"-C"_s, box.path() + "/in"_L1, u"."_s });
            return content(box.path() + "/x.zip"_L1);
        };
        const QByteArray loader = zip({ { u"manifest.json"_s, "{}" }, { u"Pack/winhttp.dll"_s, "proxy" }, { u"Pack/BepInEx/core/core.dll"_s, "core" } });
        const auto boat = [&](const QByteArray &version) { return zip({ { u"manifest.json"_s, q("{'name':'Big_Boat','version_number':'") + version + q("','dependencies':['Bep-InEx-5.4.21']}") }, { u"Boat.dll"_s, "boat " + version } }); };
        const QByteArray boat1 = boat("1.0.0"), boat2 = boat("2.0.0");
        QByteArray base, shared;
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        base = "http://127.0.0.1:" + QByteArray::number(server.serverPort());
        const QByteArray code = "01234567-89ab-cdef-0123-456789abcdef";
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *s = server.nextPendingConnection();
            auto all = std::make_shared<QByteArray>();
            connect(s, &QTcpSocket::readyRead, s, [&, s, all] {
                *all += s->readAll();
                const qsizetype end = all->indexOf("\r\n\r\n");
                if (end < 0)
                    return;
                const qsizetype at = all->toLower().indexOf("content-length: ");
                if (at > 0 && at < end && all->size() < end + 4 + all->mid(at + 16, all->indexOf('\r', at) - at - 16).toInt())
                    return;
                const QByteArray path = all->split(' ').value(1);
                const auto one = [&](const QByteArray &name, const QByteArray &version, const QByteArray &needs) {
                    return q("{'version_number':'") + version + q("','download_url':'") + base + "/dl/" + name + "-" + version + q("','icon':'','dependencies':[") + needs + "]}";
                };
                QByteArray status = "200 OK", out = "{}";
                if (path.contains("schema/dev"))
                    out = q("{'games':{'tiny-ships':{'meta':{'displayName':'Tiny Ships'},'thunderstore':{},'distributions':[],'r2modman':[{'gameInstanceType':'game','packageLoader':'bepinex','steamFolderName':'Tiny Ships/Deck','distributions':[],'installRules':["
                          "{'route':'BepInEx/plugins','defaultFileExtensions':['.dll'],'trackingMethod':'subdir','subRoutes':[],'isDefaultLocation':true},{'route':'BepInEx/config','defaultFileExtensions':[],'trackingMethod':'none','subRoutes':[]}]}]}},"
                          "'modloaderPackages':[{'packageId':'Bep-InEx','rootFolder':'Pack','loader':'bepinex'}]}");
                else if (path.endsWith("legacyprofile/create/")) {
                    shared = all->mid(end + 4);
                    out = q("{'key':'") + code + "'}";
                    out.replace('\'', '"');
                } else if (path.endsWith("legacyprofile/get/" + code + "/"))
                    out = shared;
                else if (path.contains("package/Me/Big_Boat/1.0.0"))
                    out = one("Me-Big_Boat", "1.0.0", q("'Bep-InEx-5.4.21'"));
                else if (path.endsWith("package/Me/Big_Boat/"))
                    out = "{\"latest\":" + one("Me-Big_Boat", "2.0.0", q("'Bep-InEx-5.4.21'")) + "}";
                else if (path.endsWith("package/Bep/InEx/"))
                    out = "{\"latest\":" + one("Bep-InEx", "5.4.21", "") + "}";
                else if (path.contains("package/Bep/InEx/5.4.21"))
                    out = one("Bep-InEx", "5.4.21", "");
                else if (path.contains("/dl/Me-"))
                    out = path.endsWith("1.0.0") ? boat1 : boat2;
                else if (path.contains("/dl/Bep-"))
                    out = loader;
                else
                    status = "404 Not Found";
                s->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(out.size()) + "\r\n\r\n" + out);
                s->disconnectFromHost();
            });
        });
        qputenv("PELIHALLI_ONLINE_API", base);
        QSettings().setValue(u"online"_s, true);
        QFile::remove(m_home.path() + "/.local/share/pelihalli/mods/thunderstore.json"_L1);
        const QString g = dir.path() + "/Tiny Ships"_L1, d = g + "/Deck/"_L1;
        write(g + "/ships.exe"_L1, "MZ");
        write(d + "deck.bin"_L1, "x");
        Library lib;
        QTRY_VERIFY(lib.ready());
        const QString id = lib.saveOwn({}, { { u"path"_s, g + "/ships.exe"_L1 }, { u"name"_s, u"Tiny Ships"_s } });
        Mods &m = *lib.mods();
        QSignalSpy failed(&m, &Mods::failed);
        m.open(id);
        QTRY_COMPARE(m.site(id, u"thunderstore"_s)[u"state"_s].toString(), u"ready"_s);
        const auto ready = [&] { return !m.working(id); };
        const auto names = [&] {
            QStringList out;
            for (const QVariant &v : m.state(id)[u"profiles"_s].toList())
                out << (v.toMap()[u"active"_s].toBool() ? u"*"_s : QString()) + v.toMap()[u"name"_s].toString();
            return out;
        };

        // A file with Thunderstore's name, which is an old version. What it needs comes along.
        write(dir.path() + "/Me-Big_Boat-1.0.0.zip"_L1, boat1);
        m.installFile(id, dir.path() + "/Me-Big_Boat-1.0.0.zip"_L1);
        QTRY_VERIFY(ready());
        QVERIFY2(failed.isEmpty(), qPrintable(failed.value(0).value(0).toString()));
        QVERIFY(QFile::exists(dir.path() + "/Me-Big_Boat-1.0.0.zip"_L1));
        QCOMPARE(content(d + "BepInEx/plugins/Me-Big_Boat/Boat.dll"_L1), QByteArray("boat 1.0.0")); // in the game's inner folder
        QCOMPARE(content(d + "winhttp.dll"_L1), QByteArray("proxy"));
        QCOMPARE(m.state(id)[u"count"_s].toInt(), 2);
        write(d + "BepInEx/config/made.cfg"_L1, "speed=1"); // by the mod, while playing

        // Another profile has none of that
        m.addProfile(id, u"Two"_s, false);
        QTRY_VERIFY(ready());
        QCOMPARE(names(), (QStringList{ u"Default"_s, u"*Two"_s }));
        QCOMPARE(QDir(d).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList{ u"deck.bin"_s });
        QCOMPARE(m.state(id)[u"count"_s].toInt(), 0);
        m.switchProfile(id, {});
        QTRY_VERIFY(ready());
        QVERIFY2(failed.isEmpty(), qPrintable(failed.value(0).value(0).toString()));
        QCOMPARE(names(), (QStringList{ u"*Default"_s, u"Two"_s }));
        QCOMPARE(content(d + "BepInEx/plugins/Me-Big_Boat/Boat.dll"_L1), QByteArray("boat 1.0.0"));
        QCOMPARE(content(d + "BepInEx/config/made.cfg"_L1), QByteArray("speed=1"));

        // A copy goes its own way
        m.addProfile(id, u"two"_s, true);
        QTRY_VERIFY(ready());
        QVERIFY(names().contains(u"*two 2"_s));
        QCOMPARE(content(d + "BepInEx/config/made.cfg"_L1), QByteArray("speed=1"));
        write(d + "BepInEx/config/made.cfg"_L1, "speed=5");
        QCOMPARE(m.updates().size(), 0);
        QVERIFY(QMetaObject::invokeMethod(&m, "checkAll"));
        QTRY_COMPARE(m.updates().size(), 1);
        QCOMPARE(m.updates().first().toMap()[u"names"_s].toStringList(), QStringList{ u"Big Boat"_s });
        m.updateAll();
        QTRY_VERIFY(ready() && m.updates().isEmpty());
        QCOMPARE(content(d + "BepInEx/plugins/Me-Big_Boat/Boat.dll"_L1), QByteArray("boat 2.0.0"));
        QCOMPARE(content(d + "BepInEx/config/made.cfg"_L1), QByteArray("speed=5"));
        m.switchProfile(id, {});
        QTRY_VERIFY(ready());
        QCOMPARE(content(d + "BepInEx/plugins/Me-Big_Boat/Boat.dll"_L1), QByteArray("boat 1.0.0"));
        QCOMPARE(content(d + "BepInEx/config/made.cfg"_L1), QByteArray("speed=1"));

        // As a code, and back from it
        m.setOn(id, u"ts:Me-Big_Boat"_s, false);
        QTRY_VERIFY(ready());
        m.share(id, true);
        QTRY_COMPARE(m.state(id)[u"code"_s].toString().toLatin1(), code);
        QVERIFY(shared.startsWith("#r2modman\n"));
        write(dir.path() + "/out.zip"_L1, QByteArray::fromBase64(shared.mid(10)));
        QDir().mkpath(dir.path() + "/out"_L1);
        QProcess::execute(u"bsdtar"_s, { u"-xf"_s, dir.path() + "/out.zip"_L1, u"-C"_s, dir.path() + "/out"_L1 });
        QCOMPARE(content(dir.path() + "/out/config/made.cfg"_L1), QByteArray("speed=1"));
        const QByteArray list = content(dir.path() + "/out/export.r2x"_L1);
        QVERIFY2(list.startsWith("profileName: \"Default\"\nmods:\n  - name: Bep-InEx\n    version:\n      major: 5\n      minor: 4\n      patch: 21\n    enabled: true\n"), list);
        m.importCode(id, u" 01234567-89AB-cdef-0123-456789abcdef "_s.toLower());
        QTRY_VERIFY(ready());
        QCOMPARE(names(), (QStringList{ u"Default"_s, u"*Default 2"_s, u"Two"_s, u"two 2"_s }));
        QCOMPARE(m.state(id)[u"count"_s].toInt(), 1); // the boat is still off
        QCOMPARE(m.state(id)[u"mods"_s].toList().size(), 2);
        QCOMPARE(content(d + "BepInEx/config/made.cfg"_L1), QByteArray("speed=1"));
        QVERIFY(!QFile::exists(d + "BepInEx/plugins/Me-Big_Boat/Boat.dll"_L1));
        m.setOn(id, u"ts:Me-Big_Boat"_s, true);
        QTRY_VERIFY(ready());
        QCOMPARE(content(d + "BepInEx/plugins/Me-Big_Boat/Boat.dll"_L1), QByteArray("boat 1.0.0"));
        QVERIFY2(failed.isEmpty(), qPrintable(failed.value(0).value(0).toString()));

        // A file as r2modman writes it, with things in it that aren't settings and a mod that's gone
        write(dir.path() + "/theirs.r2z"_L1, zip({ { u"export.r2x"_s, "profileName: Night crew\nmods:\n  - name: Me-Big_Boat\n    version:\n      major: 1\n      minor: 0\n      patch: 0\n    enabled: true\n  - name: Me-Gone\n    version:\n      major: 1\n      minor: 0\n      patch: 0\n    enabled: true\n  - name: ../../x\n    version:\n      major: 1\n      minor: 0\n      patch: 0\n    enabled: true\ncommunity: tiny-ships\n" },
                                                    { u"config/theirs.cfg"_s, "a=1" }, { u"config/bad.dll"_s, "bad" }, { u"start.bat"_s, "bad" }, { u"mods.yml"_s, "x" } }));
        m.importFile(id, dir.path() + "/theirs.r2z"_L1);
        QTRY_VERIFY(ready());
        QVERIFY(names().contains(u"*Night crew"_s));
        QCOMPARE(failed.count(), 1);
        QVERIFY(failed.first().first().toString().contains("Gone"_L1));
        QCOMPARE(QDir(d + "BepInEx/config"_L1).entryList(QDir::Files), QStringList{ u"theirs.cfg"_s });
        QVERIFY(!QFile::exists(g + "/start.bat"_L1) && !QFile::exists(d + "start.bat"_L1));

        // Gone, and the next one takes over
        m.renameProfile(id, u"default"_s);
        QVERIFY(names().contains(u"*default 3"_s));
        const qsizetype before = names().size();
        m.removeProfile(id);
        QTRY_VERIFY(ready());
        QCOMPARE(names().size(), before - 1);
        QVERIFY(!QFile::exists(d + "BepInEx/config/theirs.cfg"_L1));
        failed.clear();
        write(dir.path() + "/empty.r2z"_L1, "not a zip");
        m.importFile(id, dir.path() + "/empty.r2z"_L1);
        QTRY_VERIFY(ready());
        m.importCode(id, u"hello"_s);
        m.importCode(id, u"01234567-0000-cdef-0123-456789abcdef"_s);
        QTRY_VERIFY(ready());
        QCOMPARE(failed.count(), 3);
        QCOMPARE(names().size(), before - 1);

        // One plain file, with BepInEx there
        m.switchProfile(id, {});
        QTRY_VERIFY(ready());
        write(dir.path() + "/thing.dll"_L1, "thing");
        m.installFile(id, dir.path() + "/thing.dll"_L1);
        QTRY_VERIFY(!m.state(id)[u"question"_s].isNull() || ready());
        if (!ready())
            m.cancel(id);
        {
            Library again; // everything as after a restart
            QTRY_VERIFY(again.ready());
            QCOMPARE(again.mods()->state(id)[u"profiles"_s].toList().size(), before - 1);
        }
        m.setAllOn(id, false);
        QTRY_VERIFY(ready());
        qunsetenv("PELIHALLI_ONLINE_API");
        QFile::remove(m_home.path() + "/.local/share/pelihalli/mods/thunderstore.json"_L1);
        lib.removeOwn(id);
        QSettings().clear();
    }

    void modPlacing()
    {
        QTemporaryDir dir;
        const QString g = dir.path() + "/game"_L1, keep = dir.path() + "/keep"_L1, a = dir.path() + "/a"_L1, b = dir.path() + "/b"_L1;
        write(g + "/Data/pic.png"_L1, "original");
        write(a + "/data/PIC.png"_L1, "from a");
        write(a + "/data/new/a.cfg"_L1, "first");
        write(b + "/pic.png"_L1, "from b");
        const ModFiles::Layer la{ u"x:a"_s, a, ModFiles::asIs(a, {}, {}) }, lb{ u"x:b"_s, b, ModFiles::asIs(b, {}, u"DATA"_s) };
        QCOMPARE(ModFiles::apply(g, keep, { la }, true), QString());
        QCOMPARE(content(g + "/Data/pic.png"_L1), QByteArray("from a")); // the game's own spelling
        QCOMPARE(QDir(g).entryList(QDir::Dirs | QDir::NoDotAndDotDot), QStringList{ u"Data"_s });
        QCOMPARE(ModFiles::apply(g, keep, { la, lb }, true), QString());
        QCOMPARE(content(g + "/Data/pic.png"_L1), QByteArray("from b"));
        // Settings that were changed stay changed, also through being turned off and an update
        write(g + "/Data/new/a.cfg"_L1, "changed by hand");
        QCOMPARE(ModFiles::apply(g, keep, { la }, true), QString());
        QCOMPARE(content(g + "/Data/pic.png"_L1), QByteArray("from a"));
        QCOMPARE(content(g + "/Data/new/a.cfg"_L1), QByteArray("changed by hand"));
        QCOMPARE(ModFiles::apply(g, keep, {}, true), QString());
        QCOMPARE(content(g + "/Data/pic.png"_L1), QByteArray("original"));
        QVERIFY(!QFileInfo::exists(g + "/Data/new"_L1)); // nothing's left
        QVERIFY(ModFiles::placed(keep).isEmpty());
        QCOMPARE(ModFiles::apply(g, keep, { la }, true), QString());
        QCOMPARE(content(g + "/Data/new/a.cfg"_L1), QByteArray("changed by hand"));
        // The game's own update came over it: that's the new original
        write(g + "/Data/pic.png"_L1, "original, second edition");
        QCOMPARE(ModFiles::apply(g, keep, { la }, true), QString());
        QCOMPARE(content(g + "/Data/pic.png"_L1), QByteArray("from a"));
        QCOMPARE(ModFiles::apply(g, keep, {}, true), QString());
        QCOMPARE(content(g + "/Data/pic.png"_L1), QByteArray("original, second edition"));
        // Never outside of the game, also not through a link
        write(dir.path() + "/outside/keep.txt"_L1, "mine");
        QFile::link(dir.path() + "/outside"_L1, g + "/link"_L1);
        const ModFiles::Layer up{ u"x:c"_s, b, { { u"pic.png"_s, u"../outside/keep.txt"_s } } }, through{ u"x:d"_s, b, { { u"pic.png"_s, u"link/keep.txt"_s } } };
        QVERIFY(!ModFiles::apply(g, keep, { up }, true).isEmpty());
        QVERIFY(!ModFiles::apply(g, keep, { through }, true).isEmpty());
        QCOMPARE(content(dir.path() + "/outside/keep.txt"_L1), QByteArray("mine"));
        QCOMPARE(ModFiles::apply(g, keep, {}, true), QString());
        QCOMPARE(content(dir.path() + "/outside/keep.txt"_L1), QByteArray("mine"));
        QVERIFY(!ModFiles::apply(QDir::homePath(), keep, {}, true).isEmpty());
    }

    void mods()
    {
        if (QStandardPaths::findExecutable(u"bsdtar"_s).isEmpty())
            QSKIP("needs bsdtar");
        QTemporaryDir dir;
        const auto md5 = [](const QByteArray &d) { return QString::fromLatin1(QCryptographicHash::hash(d, QCryptographicHash::Md5).toHex()); };
        const auto q = [](const char *json) { return QByteArray(json).replace('\'', '"'); };
        // Packs what's given into a zip
        const auto zip = [&](const QHash<QString, QByteArray> &files) {
            QTemporaryDir box;
            for (auto it = files.begin(); it != files.end(); ++it)
                write(box.path() + "/in/"_L1 + it.key(), it.value());
            QProcess::execute(u"bsdtar"_s, { u"-acf"_s, box.path() + "/x.zip"_L1, u"-C"_s, box.path() + "/in"_L1, u"."_s });
            return content(box.path() + "/x.zip"_L1);
        };
        const QByteArray loader = zip({ { u"manifest.json"_s, "{}" }, { u"BepInExPack/winhttp.dll"_s, "proxy" }, { u"BepInExPack/BepInEx/core/core.dll"_s, "core" } });
        const QByteArray boat = zip({ { u"Boat.dll"_s, "boat" }, { u"config/boat.cfg"_s, "speed=1" } }), boat2 = zip({ { u"Boat.dll"_s, "boat 2" }, { u"config/boat.cfg"_s, "speed=1" } });
        const QByteArray skin = zip({ { u"art/skin.bin"_s, "skin" } });
        QByteArray boatVersion = "1.0.0";
        QByteArrayList asked;
        QByteArray base;
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        base = "http://127.0.0.1:" + QByteArray::number(server.serverPort());
        const auto package = [&](const QByteArray &full, const QByteArray &version, const QByteArray &needs) {
            return q("{'latest':{'version_number':'") + version + q("','download_url':'") + base + "/dl/" + full + "-" + version + q("','icon':'','dependencies':[") + needs + "]}}";
        };
        const auto file = [&](const QByteArray &id, const QByteArray &md5sum) {
            return q("{'_idRow':") + id + q(",'_sFile':'skin.zip','_nFilesize':100,'_tsDateAdded':1700000000,'_sDownloadUrl':'") + base + q("/dl/skin','_sMd5Checksum':'") + md5sum + q("','_sAvState':'done','_sAvResult':'clean'}");
        };
        bool broken = false;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *s = server.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [&, s] {
                const QByteArray path = s->readAll().split(' ').value(1);
                asked << path;
                QByteArray status = "200 OK", out = "{}";
                if (path.contains("schema/dev"))
                    out = q("{'games':{'tiny-boats':{'meta':{'displayName':'Tiny Boats'},'thunderstore':{},'distributions':[],'r2modman':[{'gameInstanceType':'game','packageLoader':'bepinex','distributions':[],'installRules':["
                          "{'route':'BepInEx/plugins','defaultFileExtensions':['.dll'],'trackingMethod':'subdir','subRoutes':[],'isDefaultLocation':true},{'route':'BepInEx/config','defaultFileExtensions':[],'trackingMethod':'none','subRoutes':[]}]}]}},"
                          "'modloaderPackages':[{'packageId':'Bep-InEx','rootFolder':'BepInExPack','loader':'bepinex'}]}");
                else if (path.contains("cyberstorm/listing/tiny-boats"))
                    out = q("{'count':1,'next':null,'results':[{'namespace':'Me','name':'Big_Boat','description':'Bigger','icon_url':'','download_count':12,'rating_count':3,'size':1,'last_updated':'2026-01-02T03:04:05Z'}]}");
                else if (path.contains("package/Me/Big_Boat"))
                    out = package("Me-Big_Boat", boatVersion, q("'Bep-InEx-5.4.21','ebkr-r2modman-3.0.0'"));
                else if (path.contains("package/Bep/InEx"))
                    out = package("Bep-InEx", "5.4.21", "");
                else if (path.contains("/dl/Me-"))
                    out = boatVersion == "1.0.0" ? boat : boat2;
                else if (path.contains("/dl/Bep-"))
                    out = loader;
                else if (path.contains("/dl/skin"))
                    out = skin;
                else if (path.contains("_sModelName=Game"))
                    out = q("{'_aRecords':[{'_idRow':7,'_sModelName':'Game','_sName':'Tiny Boats'},{'_idRow':8,'_sModelName':'Game','_sName':'Tiny Boats 2'}]}");
                else if (path.contains("/Mod/Index"))
                    out = q("{'_aMetadata':{'_bIsComplete':true},'_aRecords':[{'_idRow':70,'_sModelName':'Mod','_sName':'Red skin','_bHasFiles':true},{'_idRow':71,'_sName':'Hidden','_sInitialVisibility':'hide'}]}");
                else if (path.contains("/Mod/70/ProfilePage"))
                    out = q("{'_sName':'Red skin','_aSubmitter':{'_sName':'Ann'}}");
                else if (path.contains("/Mod/70/DownloadPage"))
                    out = q("{'_aFiles':[") + file("700", md5(broken ? "x" : skin).toLatin1()) + "," + file("701", md5(skin).toLatin1()) + "]}";
                else if (path.startsWith("/v1/")) {
                    if (!path.contains("api_key=goodkey"))
                        status = "401 Unauthorized";
                    else
                        out = path.contains("/mods") ? q("{'data':[{'id':5,'name':'Sails'}],'result_total':1}") : q("{'data':[{'id':3,'name':'Tiny Boats'}]}");
                } else
                    status = "404 Not Found";
                s->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(out.size()) + "\r\n\r\n" + out);
                s->disconnectFromHost();
            });
        });
        qputenv("PELIHALLI_ONLINE_API", base);
        QSettings().setValue(u"online"_s, true);
        const QString g = dir.path() + "/Tiny Boats"_L1;
        write(g + "/boats.exe"_L1, "MZ");
        Library lib;
        QTRY_VERIFY(lib.ready());
        const QString id = lib.saveOwn({}, { { u"path"_s, g + "/boats.exe"_L1 }, { u"name"_s, u"Tiny Boats"_s } });
        Mods &m = *lib.mods();
        QVERIFY(m.covers(id) && !m.covers(u"steam:nope"_s));
        QSignalSpy failed(&m, &Mods::failed);
        m.open(id);
        QTRY_COMPARE(m.site(id, u"thunderstore"_s)[u"state"_s].toString(), u"ready"_s);
        m.browse(id, u"thunderstore"_s, {}, u"popular"_s);
        QTRY_COMPARE(m.results(id, u"thunderstore"_s)[u"items"_s].toList().size(), 1);
        QCOMPARE(m.results(id, u"thunderstore"_s)[u"items"_s].toList().first().toMap()[u"name"_s].toString(), u"Big Boat"_s);

        // With what it needs
        m.install(id, u"ts:Me-Big_Boat"_s);
        QVERIFY(m.working(id));
        QTRY_VERIFY(!m.working(id));
        QVERIFY2(failed.isEmpty(), qPrintable(failed.value(0).value(0).toString()));
        QCOMPARE(content(g + "/winhttp.dll"_L1), QByteArray("proxy"));
        QCOMPARE(content(g + "/BepInEx/plugins/Me-Big_Boat/Boat.dll"_L1), QByteArray("boat"));
        QCOMPARE(m.overrides(id), QStringList{ u"winhttp"_s });
        QCOMPARE(m.state(id)[u"count"_s].toInt(), 2);
        QVERIFY(m.state(id)[u"note"_s].toString().isEmpty());
        QVERIFY(!QFileInfo::exists(m_home.path() + "/.local/share/pelihalli/mods/"_L1 + QString(id).replace(u':', u'-') + "/download"_L1));

        // Off and on again, and all of it
        m.setOn(id, u"ts:Me-Big_Boat"_s, false);
        QTRY_VERIFY(!m.working(id));
        QVERIFY(!QFileInfo::exists(g + "/BepInEx/plugins"_L1) && QFile::exists(g + "/winhttp.dll"_L1));
        m.setAllOn(id, false);
        QTRY_VERIFY(!m.working(id));
        QCOMPARE(QDir(g).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList{ u"boats.exe"_s });
        QVERIFY(m.overrides(id).isEmpty());
        m.setAllOn(id, true);
        QTRY_VERIFY(!m.working(id));
        m.setOn(id, u"ts:Me-Big_Boat"_s, true);
        QTRY_VERIFY(!m.working(id));

        // An update keeps settings
        write(g + "/BepInEx/config/boat.cfg"_L1, "speed=9");
        boatVersion = "1.1.0";
        {
            Library again; // as after a restart
            QTRY_VERIFY(again.ready());
            Mods &n = *again.mods();
            n.open(id);
            QTRY_COMPARE(n.state(id)[u"updates"_s].toInt(), 1);
            n.update(id);
            QTRY_VERIFY(!n.working(id));
            QCOMPARE(n.state(id)[u"updates"_s].toInt(), 0);
            QCOMPARE(content(g + "/BepInEx/plugins/Me-Big_Boat/Boat.dll"_L1), QByteArray("boat 2"));
            QCOMPARE(content(g + "/BepInEx/config/boat.cfg"_L1), QByteArray("speed=9"));
            // Takes the loader along, which was only there for it
            n.remove(id, u"ts:Me-Big_Boat"_s);
            QTRY_VERIFY(!n.working(id));
            QCOMPARE(QDir(g).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList{ u"boats.exe"_s });
        }

        // GameBanana: which file, and where to
        Library third;
        QTRY_VERIFY(third.ready());
        Mods &b = *third.mods();
        QSignalSpy wrong(&b, &Mods::failed);
        b.findSite(id, u"gamebanana"_s);
        QTRY_COMPARE(b.site(id, u"gamebanana"_s)[u"id"_s].toString(), u"7"_s);
        b.browse(id, u"gamebanana"_s, {}, u"popular"_s);
        QTRY_COMPARE(b.results(id, u"gamebanana"_s)[u"items"_s].toList().size(), 1);
        const auto question = [&] { return b.state(id)[u"question"_s].toMap(); };
        broken = true;
        b.install(id, u"gb:70"_s);
        QTRY_COMPARE(question()[u"options"_s].toList().size(), 2);
        b.answer(id, 0);
        QTRY_COMPARE(wrong.count(), 1); // not what was announced
        QVERIFY(b.state(id)[u"mods"_s].toList().isEmpty());
        b.install(id, u"gb:70"_s);
        QTRY_COMPARE(question()[u"kind"_s].toString(), u"file"_s);
        b.cancel(id);
        QVERIFY(!b.working(id));
        b.install(id, u"gb:70"_s);
        QTRY_COMPARE(question()[u"kind"_s].toString(), u"file"_s);
        b.answer(id, 1);
        QTRY_COMPARE(question()[u"kind"_s].toString(), u"place"_s);
        b.answerFolder(id, dir.path());
        QCOMPARE(wrong.count(), 2); // outside of the game
        QDir().mkpath(g + "/Stuff"_L1);
        b.answerFolder(id, g + "/Stuff"_L1);
        QTRY_VERIFY(!b.working(id));
        QCOMPARE(content(g + "/Stuff/art/skin.bin"_L1), QByteArray("skin"));
        b.remove(id, u"gb:70"_s);
        QTRY_VERIFY(!b.working(id));
        QVERIFY(!QFile::exists(g + "/Stuff/art/skin.bin"_L1));

        // mod.io's key
        wrong.clear();
        b.setModio(QString::fromLatin1(base + "/v1"), u"badkey"_s);
        QTRY_COMPARE(wrong.count(), 1);
        QVERIFY(!wrong.first().first().toString().contains("badkey"_L1) && !b.hasModio());
        b.setModio(QString::fromLatin1(base + "/v1/"), u"goodkey"_s);
        QTRY_VERIFY(b.hasModio());
        const QFileInfo secret(m_home.path() + "/.config/pelihalli/mod-io"_L1);
        QVERIFY(secret.exists() && !(secret.permissions() & (QFile::ReadGroup | QFile::ReadOther)));
        b.findSite(id, u"modio"_s);
        QTRY_COMPARE(b.site(id, u"modio"_s)[u"id"_s].toString(), u"3"_s);
        b.browse(id, u"modio"_s, u"sail & co"_s, u"popular"_s);
        QTRY_COMPARE(b.results(id, u"modio"_s)[u"items"_s].toList().size(), 1);
        QVERIFY(asked.last().contains("_q=sail%20%26%20co"));
        b.setModio({}, {});
        QVERIFY(!QFile::exists(secret.filePath()));
        qunsetenv("PELIHALLI_ONLINE_API");
        QVERIFY(!Mods::modioAddress(u"https://evil.example/v1"_s).isValid());
        QCOMPARE(Mods::modioAddress(u"u-12.modapi.io/v1/"_s).toString(), u"https://u-12.modapi.io/v1"_s);
        lib.removeOwn(id);
        QSettings().clear();
    }

    // A Steam game's own Windows folder is told about the mod loader, and Workshop items are listed
    void modsOfSteam()
    {
        const QString apps = m_steam + "/steamapps"_L1, id = u"steam:620"_s, reg = apps + "/compatdata/620/pfx/user.reg"_L1;
        write(apps + "/workshop/appworkshop_620.acf"_L1, "\"AppWorkshop\"\n{\n\"WorkshopItemsInstalled\"\n{\n\"123\"\n{\n\"size\" \"5\"\n\"timeupdated\" \"9\"\n}\n}\n}\n");
        write(apps + "/common/Portal 2/portal2.exe"_L1, "MZ");
        const QString kept = m_home.path() + "/.local/share/pelihalli/mods/steam-620"_L1;
        write(kept + "/mods.json"_L1, R"({"mods":[{"key":"gb:1","site":"gamebanana","name":"Proxy","strip":"","to":"","on":true}]})");
        write(kept + "/files/gb-1/winhttp.dll"_L1, "proxy");
        Library lib;
        QTRY_VERIFY(lib.ready());
        Mods &m = *lib.mods();
        m.open(id);
        const QVariantList items = m.state(id)[u"workshop"_s].toList();
        QCOMPARE(items.size(), 1);
        QCOMPARE(items.first().toMap()[u"id"_s].toString(), u"123"_s);
        m.repair(id);
        QTRY_VERIFY(!m.working(id));
        QVERIFY(QFile::exists(apps + "/common/Portal 2/winhttp.dll"_L1));
        QCOMPARE(m.steamOptions(id), u"WINEDLLOVERRIDES=\"winhttp=n,b\" %command%"_s); // never started: there's no Windows folder yet
        write(reg, "WINE REGISTRY Version 2\n");
        m.open(id);
        QVERIFY(content(reg).contains("\"winhttp\"=\"native,builtin\""));
        QCOMPARE(content(reg + ".before-mods"_L1), QByteArray("WINE REGISTRY Version 2\n"));
        QVERIFY(m.steamOptions(id).isEmpty());
        m.remove(id, u"gb:1"_s);
        QTRY_VERIFY(!m.working(id));
        QVERIFY(!QFile::exists(apps + "/common/Portal 2/winhttp.dll"_L1));

        // A mod loader that wants to be told where the mods are
        QVERIFY(m.arguments(id).isEmpty());
        write(kept + "/mods.json"_L1, R"({"mods":[],"start":["--mod-dir","@/mods"]})");
        {
            Library again;
            QTRY_VERIFY(again.ready());
            const QStringList told = again.mods()->arguments(id);
            QCOMPARE(told, (QStringList{ u"--mod-dir"_s, "Z:"_L1 + apps + "/common/Portal 2/mods"_L1 }));
            QCOMPARE(Steam::launch({ {}, false }, u"620"_s, told), (QStringList{ u"steam"_s, u"-applaunch"_s, u"620"_s }) + told);
            QCOMPARE(again.mods()->steamOptions(id), "%command% --mod-dir \""_L1 + told.last() + u'"');
        }
        QDir(kept).removeRecursively();
        QFile::remove(apps + "/common/Portal 2/portal2.exe"_L1);
    }

    void lookingBack()
    {
        const auto when = [](int y, int m, int d, int h = 12) { return QDateTime(QDate(y, m, d), QTime(h, 0)).toSecsSinceEpoch(); };
        Database db;
        QVERIFY(db.open(u":memory:"_s));
        GameModel model;
        for (const char *id : { "own:a", "own:b", "own:c", "own:hidden" }) {
            Game g;
            g.id = g.name = g.sourceId = QString::fromLatin1(id);
            g.source = u"own"_s;
            g.hidden = g.id == "own:hidden"_L1;
            if (g.id == "own:c"_L1)
                g.lastPlayed = when(2025, 5, 5);
            model.put(g);
        }
        const auto session = [&](const QString &token, const QString &id, qint64 from, qint64 seconds) {
            QVERIFY(db.startSession({ token, id, from, from, 0 }));
            QVERIFY(db.endSession(token, from + seconds, seconds));
        };
        session(u"1"_s, u"own:a"_s, when(2026, 3, 11, 20), 7200); // a Wednesday
        session(u"2"_s, u"own:b"_s, when(2026, 6, 1, 9), 3600);
        session(u"3"_s, u"own:hidden"_s, when(2026, 7, 1), 99999);
        session(u"4"_s, u"own:a"_s, QDate(2027, 1, 1).startOfDay().toSecsSinceEpoch() - 1800, 3600); // over New Year
        Online online(&db, &model);
        Stores stores(&model);
        Achievements achievements(&model, &online, &stores);
        const Stats stats(&db, &model, &achievements, &online);
        const QDate today(2027, 1, 2);
        const QVariantMap y = stats.lookBack(2026, today);
        QCOMPARE(y[u"seconds"_s].toInt(), 7200 + 3600 + 1800);
        QCOMPARE(y[u"played"_s].toInt(), 2);
        QCOMPARE(y[u"games"_s].toList().first().toMap()[u"id"_s].toString(), u"own:a"_s);
        QCOMPARE(y[u"games"_s].toList().first().toMap()[u"seconds"_s].toInt(), 9000);
        QCOMPARE(y[u"months"_s].toList().size(), 12);
        QCOMPARE(y[u"busiest"_s].toMap()[u"seconds"_s].toInt(), 7200);
        QCOMPARE(y[u"hours"_s].toList().at(20).toInt(), 3600);
        QCOMPARE(y[u"hours"_s].toList().at(21).toInt(), 3600);
        QCOMPARE(y[u"hours"_s].toList().at(23).toInt(), 1800);
        QCOMPARE(y[u"years"_s].toList(), (QVariantList{ 2025, 2026, 2027 }));
        QVERIFY(y[u"begin"_s].toLongLong() > 0);
        // Before Pelihalli: only that something was played
        const QVariantMap before = stats.lookBack(2025, today);
        QCOMPARE(before[u"seconds"_s].toInt(), 0);
        QCOMPARE(before[u"played"_s].toInt(), 1);
        QCOMPARE(stats.lookBack(2024, today)[u"played"_s].toInt(), 0);
    }

    void storage()
    {
        QTemporaryDir dir;
        const QString root = dir.path() + "/Steam"_L1, apps = root + "/steamapps"_L1, mine = Stores::dataFolder(u"prefixes"_s);
        // What the games of other tests left behind would be found as well
        QDir(mine).removeRecursively();
        QDir(Stores::dataFolder(u"mods"_s)).removeRecursively();
        const auto app = [&](const QByteArray &id, const QByteArray &folder, const QByteArray &flags) {
            write(apps + "/appmanifest_"_L1 + QString::fromLatin1(id) + ".acf"_L1, "\"AppState\"\n{\n\"appid\" \"" + id + "\"\n\"name\" \"" + folder + "\"\n\"StateFlags\" \"" + flags + "\"\n\"installdir\" \"" + folder + "\"\n}\n");
            write(apps + "/common/"_L1 + QString::fromLatin1(folder) + "/data"_L1, QByteArray(50000, 'x'));
        };
        app("10", "Ten", "4");
        app("20", "Twenty", "1026"); // being downloaded, so it's nobody's leftover
        write(apps + "/common/Old/save.dat"_L1, "x");
        write(apps + "/common/Steam Controller Configs/1/x.vdf"_L1, "x"); // Steam's own
        for (const char *id : { "10", "20", "30", "3000000000", "0" })
            write(apps + "/compatdata/"_L1 + QLatin1String(id) + "/pfx/x"_L1, "x");
        write(apps + "/shadercache/30/x"_L1, "x");
        write(apps + "/shadercache/10/x"_L1, "x");
        // A game added to Steam by hand
        const auto num = [](quint32 v) { QByteArray b(4, 0); qToLittleEndian(v, b.data()); return b; };
        write(root + "/userdata/1/config/shortcuts.vdf"_L1, QByteArray("\0shortcuts\0\0" "0\0\2appid\0", 21) + num(3000000000u) + QByteArray("\1AppName\0Mine\0\x8\x8\x8", 17));

        Game ten, own, gone, rom;
        ten.id = u"steam:10"_s, ten.source = u"steam"_s, ten.sourceId = u"10"_s, ten.name = u"Ten"_s, ten.installed = true;
        own.id = u"own:here"_s, own.source = u"own"_s, own.name = u"Here"_s, own.installed = true, own.path = dir.path() + "/Here/game.exe"_L1;
        gone.id = u"epic:Gone"_s, gone.source = u"epic"_s, gone.name = u"Gone"_s;
        rom.id = u"rom:1"_s, rom.source = u"rom"_s, rom.platform = u"ps1"_s, rom.name = u"Disc"_s, rom.installed = true, rom.path = dir.path() + "/roms/Disc.cue"_L1;
        write(own.path, QByteArray(9000, 'x'));
        write(rom.path, "cue");
        write(dir.path() + "/roms/Disc (Track 1).bin"_L1, QByteArray(9000, 'x'));
        write(dir.path() + "/roms/Other.bin"_L1, QByteArray(900000, 'x'));
        for (const char *p : { "here", "epic-Gone", "unknown" })
            write(mine + u'/' + QLatin1String(p) + "/drive_c/x"_L1, "x");
        Storage::Input in{ { ten, own, gone, rom }, root, {}, [mine](const Game &g) { return mine + u'/' + (g.id.startsWith("own:"_L1) ? g.id.mid(4) : QString(g.id).replace(u':', u'-')); } };
        QStringList left, saves;
        QHash<QString, QStringList> used;
        for (const Storage::Thing &t : Storage::collect(in)) {
            if (!t.left.isEmpty())
                left << t.path;
            if (!t.left.isEmpty() && t.saves)
                saves << t.path;
            if (t.left.isEmpty() && !t.game.isEmpty())
                used[t.game] << t.kind;
        }
        left.sort();
        saves.sort();
        QStringList expected{ apps + "/common/Old"_L1, apps + "/compatdata/30"_L1, apps + "/shadercache/30"_L1, mine + "/epic-Gone"_L1, mine + "/unknown"_L1 };
        expected.sort();
        QVERIFY2(left == expected, qPrintable(left.join(u'\n')));
        expected.removeOne(apps + "/shadercache/30"_L1);
        QCOMPARE(saves, expected);
        QCOMPARE(used.value(u"steam:10"_s), (QStringList{ u"files"_s, u"windows"_s }));
        QCOMPARE(used.value(u"own:here"_s), (QStringList{ u"windows"_s, u"files"_s }));
        for (const Storage::Thing &t : Storage::collect(in))
            if (t.game == "rom:1"_L1)
                QCOMPARE(t.files.size(), 2);
        // A manifest that can't be read: then no folder can be said to be nobody's
        write(apps + "/appmanifest_40.acf"_L1, "");
        for (const Storage::Thing &t : Storage::collect(in))
            QVERIFY(t.path != apps + "/common/Old"_L1 || t.left.isEmpty());

        // Sizes: links aren't followed, one file with two names counts once
        const QString m = dir.path() + "/m"_L1;
        write(m + "/a"_L1, QByteArray(1 << 20, 'a'));
        const qint64 one = Storage::measure(m);
        QVERIFY(one >= 1 << 20 && one < 3 << 19);
        QVERIFY(::link(QFile::encodeName(m + "/a"_L1).constData(), QFile::encodeName(m + "/b"_L1).constData()) == 0);
        QFile::link(root, m + "/away"_L1);
        QSet<QByteArray> seen;
        QVERIFY(Storage::measure(m, {}, &seen) < 3 << 19);
        write(m + "/sub/c"_L1, QByteArray(1 << 20, 'a'));
        seen.clear();
        QVERIFY(Storage::measure(m, { m + "/sub"_L1 }, &seen) < 3 << 19);
        QDir(mine).removeRecursively();

        // Copying keeps what matters
        const QString from = dir.path() + "/from"_L1, to = dir.path() + "/to"_L1;
        write(from + "/deep/er/file"_L1, "data");
        write(from + "/run.sh"_L1, "#!/bin/sh\n");
        write(from + "/.hidden"_L1, "h");
        QDir().mkpath(from + "/empty"_L1);
        QFile::setPermissions(from + "/run.sh"_L1, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QVERIFY(::symlink("run.sh", QFile::encodeName(from + "/relative"_L1).constData()) == 0);
        QVERIFY(::symlink(QFile::encodeName(from + "/deep"_L1).constData(), QFile::encodeName(from + "/absolute"_L1).constData()) == 0);
        QVERIFY(::symlink("/nowhere", QFile::encodeName(from + "/broken"_L1).constData()) == 0);
        {
            QFile f(from + "/run.sh"_L1);
            QVERIFY(f.open(QIODevice::ReadWrite) && f.setFileTime(QDateTime::fromSecsSinceEpoch(1600000000), QFileDevice::FileModificationTime));
        }
        Storage::Copy state;
        QCOMPARE(Storage::copyFolder(from, to, state), QString());
        QCOMPARE(state.done.load(), state.total.load());
        QCOMPARE(content(to + "/deep/er/file"_L1), QByteArray("data"));
        QVERIFY(QFileInfo(to + "/empty"_L1).isDir() && QFile::exists(to + "/.hidden"_L1));
        QVERIFY(QFileInfo(to + "/run.sh"_L1).isExecutable());
        QCOMPARE(QFileInfo(to + "/run.sh"_L1).lastModified().toSecsSinceEpoch(), 1600000000);
        QCOMPARE(QFile::symLinkTarget(to + "/absolute"_L1), to + "/deep"_L1);
        char target[64] = {};
        QVERIFY(::readlink(QFile::encodeName(to + "/relative"_L1).constData(), target, 63) > 0);
        QCOMPARE(QByteArray(target), QByteArray("run.sh"));
        QVERIFY(QFileInfo(to + "/broken"_L1).isSymLink());
        Storage::Copy stopped;
        stopped.stop = true;
        QCOMPARE(Storage::copyFolder(from, dir.path() + "/again"_L1, stopped), u"stopped"_s);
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

    void copies()
    {
        GameModel model;
        auto add = [&](const char *id, const char *name, qint64 played, bool installed = false) {
            Game g;
            g.id = QLatin1String(id); g.source = g.id.section(u':', 0, 0); g.sourceId = g.id.section(u':', 1);
            g.name = QLatin1String(name); g.playtime = played; g.lastPlayed = played; g.installed = installed;
            model.put(g);
        };
        auto change = [&](const char *id, auto edit) { Game g = *model.find(QLatin1String(id)); edit(g); model.put(g); };
        GameFilter f;
        f.setOrder(u"name"_s);
        f.setSourceModel(&model);
        auto ids = [&] { QStringList s; for (int i = 0; i < f.count(); ++i) s += f.idAt(i); return s.join(u' '); };
        add("steam:1", "Control", 50);
        add("gog:9", "CONTROL", 20);
        add("steam:2", "Prey", 5);
        add("steam:3", "Prey", 5);
        add("epic:p", "Prey", 5);
        // One entry with the time of both. Two Preys on Steam: which one is Epic's is anyone's guess
        QCOMPARE(ids(), u"steam:1 steam:2 steam:3 epic:p"_s);
        QCOMPARE(model.lead(u"gog:9"_s), u"steam:1"_s);
        QCOMPARE(f.index(f.rowOf(u"steam:1"_s), 0).data(GameModel::PlaytimeRole).toInt(), 70);
        QCOMPARE(f.index(f.rowOf(u"steam:1"_s), 0).data(GameModel::CopiesRole).toInt(), 2);
        // The installed one takes over, unless one was chosen
        change("gog:9", [](Game &g) { g.installed = true; g.path = u"/x"_s; });
        QCOMPARE(model.lead(u"steam:1"_s), u"gog:9"_s);
        QCOMPARE(f.rowOf(u"steam:1"_s), -1);
        change("steam:1", [](Game &g) { g.preferred = true; });
        QCOMPARE(model.lead(u"gog:9"_s), u"steam:1"_s);
        f.setView(u"installed"_s);
        QCOMPARE(ids(), u"steam:1"_s);
        // Installed from GOG, not from Steam
        f.setSource(u"steam"_s);
        QCOMPARE(ids(), QString());
        f.setSource(u"gog"_s);
        QCOMPARE(ids(), u"steam:1"_s);
        // A favourite is listed once, with the store it's played from
        change("steam:1", [](Game &g) { g.favorite = true; });
        change("gog:9", [](Game &g) { g.favorite = true; });
        f.setView(u"favorites"_s);
        QCOMPARE(ids(), QString()); // GOG
        f.setSource(u"steam"_s);
        QCOMPARE(ids(), u"steam:1"_s);
        f.setSource({});
        QCOMPARE(ids(), u"steam:1"_s);
        f.setView(u"all"_s);
        f.setSource(u"gog"_s);
        QCOMPARE(ids(), u"steam:1"_s);
        f.setSource({});
        // A running copy shows on the one that's visible
        model.setState(u"gog:9"_s, u"running"_s);
        QCOMPARE(f.index(f.rowOf(u"steam:1"_s), 0).data(GameModel::StateRole).toString(), u"running"_s);
        model.setState(u"gog:9"_s, {});
        // A picture chosen for one counts for all
        change("gog:9", [](Game &g) { g.chosenCover = u"/mine.png"_s; });
        QCOMPARE(f.index(f.rowOf(u"steam:1"_s), 0).data(GameModel::CoverRole).toString(), u"/mine.png"_s);
        // Hiding only one leaves the other
        change("steam:1", [](Game &g) { g.hidden = true; });
        QCOMPARE(model.lead(u"steam:1"_s), u"gog:9"_s);
        QVERIFY(f.rowOf(u"gog:9"_s) >= 0);
        change("steam:1", [](Game &g) { g.hidden = false; });
        // Apart, and joined by hand under different names
        change("gog:9", [](Game &g) { g.merge = u"-"_s; });
        QCOMPARE(f.count(), 5);
        QCOMPARE(model.copies(u"steam:1"_s), QStringList{ u"steam:1"_s });
        change("steam:3", [](Game &g) { g.merge = u"k"_s; });
        change("epic:p", [](Game &g) { g.merge = u"k"_s; });
        QCOMPARE(model.copies(u"epic:p"_s), (QStringList{ u"steam:3"_s, u"epic:p"_s }));
        QCOMPARE(f.count(), 4);
        // No longer owned there: nothing left to take together
        change("epic:p", [](Game &g) { g.absent = true; });
        QCOMPARE(model.copies(u"steam:3"_s).size(), 1);
        change("gog:9", [](Game &g) { g.merge.clear(); });
        QCOMPARE(model.copies(u"gog:9"_s).size(), 2);
        model.setMerging(false);
        QCOMPARE(model.copies(u"gog:9"_s).size(), 1);
        model.setMerging(true);
        model.remove(u"gog:9"_s);
        QCOMPARE(model.copies(u"steam:1"_s), QStringList{ u"steam:1"_s });
        QVERIFY(f.rowOf(u"steam:1"_s) >= 0);
    }

    void collections()
    {
        QTemporaryDir dir;
        const QString file = dir.path() + "/c.db"_L1;
        QString byHand, byRule;
        GameModel model;
        auto add = [&](const char *id, const char *name, qint64 played, bool installed) {
            Game g;
            g.id = QLatin1String(id); g.source = g.id.section(u':', 0, 0); g.name = QLatin1String(name); g.playtime = played; g.installed = installed;
            model.put(g);
        };
        add("steam:220", "Half-Life 2", 9000, true);
        add("gog:5", "Half-Life 2", 0, false);
        add("steam:620", "Portal 2", 0, false);
        add("epic:a", "Alan Wake", 600, false);
        {
            Database db;
            QVERIFY(db.open(file));
            QVERIFY(db.saveTags({ { u"steam:220"_s, { u"FPS"_s, u"Classic"_s } }, { u"steam:620"_s, { u"Puzzle"_s, u"FPS"_s } }, { u"epic:a"_s, {} } }));
            Online online(&db, &model);
            online.load();
            Collections c(&db, &model, &online);
            c.load();
            QCOMPARE(c.create(u"  "_s), QString());
            byHand = c.create(u" Best "_s);
            byRule = c.create(u"Shooters"_s, { { u"tags"_s, QStringList{ u"FPS"_s } } });
            c.put(byHand, { u"gog:5"_s, u"epic:a"_s, u"steam:99"_s }, true);
            // Kept for the game, whichever copy is shown
            QCOMPARE(c.games(byHand), (QStringList{ u"steam:220"_s, u"epic:a"_s }));
            QVERIFY(c.has(byHand, u"steam:220"_s));
            c.put(byHand, { u"steam:220"_s }, false);
            QVERIFY(!c.has(byHand, u"gog:5"_s));
            QCOMPARE(c.games(byRule), (QStringList{ u"steam:220"_s, u"steam:620"_s }));
            QCOMPARE(c.countFor({}), 3);
            QCOMPARE(c.countFor({ { u"source"_s, u"gog"_s } }), 1);
            QCOMPARE(c.countFor({ { u"source"_s, u"gog"_s }, { u"installed"_s, true } }), 0); // Steam's copy is
            QCOMPARE(c.countFor({ { u"source"_s, u"steam"_s }, { u"installed"_s, true } }), 1);
            QCOMPARE(c.countFor({ { u"source"_s, u"gog"_s }, { u"installed"_s, false } }), 1);
            QCOMPARE(c.countFor({ { u"played"_s, u"never"_s } }), 1);
            QCOMPARE(c.countFor({ { u"played"_s, u"little"_s } }), 1);
            QCOMPARE(c.countFor({ { u"played"_s, u"yes"_s }, { u"installed"_s, false } }), 1);
            QCOMPARE(c.countFor({ { u"tags"_s, QStringList{ u"FPS"_s } }, { u"played"_s, u"never"_s } }), 1);
            QCOMPARE(c.tags().first().toMap().value(u"name"_s).toString(), u"FPS"_s);
            QCOMPARE(c.tags().first().toMap().value(u"count"_s).toInt(), 2);
            QCOMPARE(c.summary(byRule).value(u"count"_s).toInt(), 2);
            c.move(byRule, -1);
            c.move(byRule, -1);

            const QString cloud = dir.path() + "/userdata/7/config/cloudstorage"_L1;
            QVERIFY(QDir().mkpath(cloud));
            QFile f(cloud + "/cloud-storage-namespace-1.json"_L1);
            QVERIFY(f.open(QIODevice::WriteOnly));
            auto entry = [](const char *key, const QJsonObject &value, bool gone = false) {
                return QJsonArray{ "user-collections."_L1 + QLatin1String(key), QJsonObject{ { u"is_deleted"_s, gone }, { u"value"_s, QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact)) } } };
            };
            const QJsonArray some{ 620, 12345 };
            f.write(QJsonDocument(QJsonArray{ QJsonArray{ u"showcases"_s, QJsonObject{ { u"value"_s, u"[1]"_s } } }, 5,
                entry("uc-1", { { u"name"_s, u"From Steam"_s }, { u"added"_s, some } }), entry("favorite", { { u"name"_s, u"Favorites"_s }, { u"added"_s, some } }),
                entry("uc-2", { { u"name"_s, u"Gone"_s }, { u"added"_s, some } }, true), entry("uc-3", {}) }).toJson());
            f.close();
            QCOMPARE(c.inSteam(dir.path(), u"7"_s).size(), 1);
            QCOMPARE(c.takeFromSteam(dir.path(), u"7"_s), 1);
            QCOMPARE(c.takeFromSteam(dir.path(), u"7"_s), 1); // nothing twice
            QCOMPARE(c.list().size(), 3);
            QCOMPARE(c.games(u"steam-uc-1"_s), QStringList{ u"steam:620"_s });
            c.remove(u"steam-uc-1"_s);
        }
        Database db;
        QVERIFY(db.open(file));
        Online online(&db, &model);
        online.load();
        Collections c(&db, &model, &online);
        c.load();
        QCOMPARE(c.list().size(), 2);
        QCOMPARE(c.list().first().toMap().value(u"id"_s).toString(), byRule);
        QCOMPARE(c.list().last().toMap().value(u"name"_s).toString(), u"Best"_s);
        QCOMPARE(c.games(byHand), QStringList{ u"epic:a"_s });
    }

    void extras()
    {
        const QSize screen(2560, 1440);
        const QVariantMap all{ { u"mangohud"_s, true }, { u"mangoapp"_s, true }, { u"gamemode"_s, true }, { u"gamescope"_s, true } };
        auto text = [&](const QVariantMap &x, const QVariantMap &tools, bool windows) {
            const Extras::Wrap w = Extras::wrap(x, tools, screen, windows);
            QStringList out;
            for (const auto &[k, v] : w.env)
                out << k + u'=' + v;
            return (out + w.before).join(u' ');
        };
        QCOMPARE(text({}, all, true), QString());
        QCOMPARE(text({ { u"hud"_s, true } }, all, true), u"MANGOHUD=1"_s);
        QCOMPARE(text({ { u"hud"_s, true }, { u"gamemode"_s, true } }, all, false), u"mangohud gamemoderun"_s);
        QCOMPARE(text({ { u"fps"_s, 60 } }, all, true), u"MANGOHUD_CONFIG=read_cfg,no_display,fps_limit=60 MANGOHUD=1"_s);
        QCOMPARE(text({ { u"hud"_s, true }, { u"fps"_s, 60 } }, all, false), u"MANGOHUD_CONFIG=read_cfg,fps_limit=60 mangohud"_s);
        // Gamescope does it all itself, and its size is always given
        QCOMPARE(text({ { u"gamescope"_s, true }, { u"hud"_s, true }, { u"fps"_s, 72 }, { u"size"_s, u"1920x1080"_s }, { u"upscale"_s, u"fsr"_s }, { u"gamemode"_s, true } }, all, true),
                 u"gamescope -f -W 2560 -H 1440 -w 1920 -h 1080 -F fsr --framerate-limit 72 --mangoapp -- gamemoderun"_s);
        QCOMPARE(text({ { u"gamescope"_s, true }, { u"size"_s, u"axb"_s } }, all, true), u"gamescope -f -W 2560 -H 1440 -w 2560 -h 1440 --"_s);
        // NVIDIA gets an X11 window for it, unless another was chosen
        QVariantMap nvidia = all;
        nvidia.insert(u"nvidia"_s, true);
        QCOMPARE(text({ { u"gamescope"_s, true } }, nvidia, true), u"DISABLE_GAMESCOPE_WSI=1 SDL_VIDEODRIVER=x11 gamescope --backend sdl -f -W 2560 -H 1440 -w 2560 -h 1440 --"_s);
        QVERIFY(text({ { u"gamescope"_s, true }, { u"window"_s, u"wayland"_s } }, nvidia, true).startsWith(u"DISABLE_GAMESCOPE_WSI=1 gamescope --backend wayland -f"_s));
        QVERIFY(text({ { u"gamescope"_s, true }, { u"window"_s, u"sdl"_s } }, nvidia, true).startsWith(u"DISABLE_GAMESCOPE_WSI=1 gamescope --backend sdl -f"_s));
        QCOMPARE(Extras::forSteam({ { u"gamescope"_s, true } }, nvidia, {}), u"DISABLE_GAMESCOPE_WSI=1 SDL_VIDEODRIVER=x11 gamescope --backend sdl -f -- %command%"_s);
        // Without the programs only what works without them is left
        QCOMPARE(text({ { u"gamescope"_s, true }, { u"hud"_s, true }, { u"gamemode"_s, true } }, {}, true), QString());
        QVERIFY(text({ { u"fps"_s, 60 } }, {}, true).contains(u"VKD3D_FRAME_RATE=60"_s));
        QCOMPARE(text({ { u"fps"_s, 60 } }, {}, false), QString());
        QCOMPARE(Extras::forSteam({ { u"fps"_s, 60 }, { u"gamemode"_s, true } }, all, screen), u"MANGOHUD_CONFIG=read_cfg,no_display,fps_limit=60 mangohud gamemoderun %command%"_s);
        QCOMPARE(Extras::forSteam({}, all, screen), QString());
        // "Off" for one game wins over "on" for all
        QCOMPARE(text(Extras::together({ { u"hud"_s, true } }, Extras::parse(Extras::write({ { u"hud"_s, false } }))), all, true), QString());
    }

    void antiCheatList()
    {
        const auto list = Compat::parseList(R"([{"name":"Star Duel\u2122","status":"Denied","anticheats":["BattlEye","Other"],"slug":"star-duel","storeIds":{"steam":"77"}},
            {"name":"No Shield","status":"Running","anticheats":[],"storeIds":{}},{"name":"Odd","status":"Whatever","anticheats":["X"]},7])");
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[u"steam:77"_s].value("status"_L1).toString(), u"denied"_s);
        QCOMPARE(list[u"starduel"_s].value("names"_L1).toString(), u"BattlEye, Other"_s);
        QVERIFY(Compat::parseList("broken").isEmpty());
    }

    void backlog()
    {
        GameModel model;
        auto add = [&](const char *id, const char *name, const char *status, qint64 played = 0) {
            Game g;
            g.id = QLatin1String(id); g.source = g.id.section(u':', 0, 0); g.name = QLatin1String(name); g.status = QLatin1String(status); g.playtime = played;
            model.put(g);
        };
        add("steam:1", "A", "finished"); add("steam:2", "B", "next"); add("steam:3", "C", ""); add("gog:3", "C", "next", 9);
        QCOMPARE(model.status(u"steam:3"_s), u"next"_s); // whichever copy it was set on
        Database db;
        QVERIFY(db.open(u":memory:"_s));
        Online online(&db, &model);
        Collections c(&db, &model, &online);
        QCOMPARE(c.games(u"status:next"_s), (QStringList{ u"steam:2"_s, u"gog:3"_s }));
        QCOMPARE(c.summary(u"status:finished"_s).value(u"count"_s).toInt(), 1);
        QVERIFY(c.games(u"status:dropped"_s).isEmpty());
        for (int i = 0; i < 30; ++i) {
            QVERIFY(c.surprise({}) != u"steam:1"_s); // finished
            QCOMPARE(c.surprise({}, u"steam:2"_s), u"gog:3"_s);
            QCOMPARE(c.surprise({ { u"status"_s, u"finished"_s } }, u"steam:1"_s), u"steam:1"_s); // the only one
        }
        QCOMPARE(c.surprise({ { u"source"_s, u"epic"_s } }), QString());
    }

    // Everything is worked out again whenever a game changes, so it has to be quick
    void manyGames()
    {
        GameModel model;
        GameFilter f;
        f.setSourceModel(&model);
        Database db;
        QVERIFY(db.open(u":memory:"_s));
        QHash<QString, QStringList> tags;
        QElapsedTimer t;
        t.start();
        for (int i = 0; i < 2000; ++i) {
            Game g;
            g.source = i % 4 ? u"steam"_s : u"epic"_s; g.id = g.source + u':' + QString::number(i);
            g.name = u"Some Game™ %1"_s.arg(i % 4 ? i : i + 1); g.playtime = i; g.lastPlayed = i;
            tags.insert(g.id, { u"RPG"_s, u"Tag %1"_s.arg(i % 50) });
            model.put(g);
        }
        QCOMPARE(f.count(), 1500);
        const qint64 filled = t.restart();
        QVERIFY(db.saveTags(tags));
        Online online(&db, &model);
        online.load();
        Collections c(&db, &model, &online);
        const QString id = c.create(u"x"_s, { { u"tags"_s, QStringList{ u"RPG"_s } } });
        t.restart();
        QCOMPARE(c.summary(id).value(u"count"_s).toInt(), 1500);
        const qint64 summed = t.restart();
        QCOMPARE(c.tags().size(), 51);
        const qint64 counted = t.elapsed();
        qInfo() << "filled" << filled << "ms, collection" << summed << "ms, tags" << counted << "ms";
        QVERIFY(filled < 3000 && summed < 300 && counted < 300);
    }

    void gameMode()
    {
        QTemporaryDir dir;
        auto process = [&](int pid, int parent) {
            QDir().mkpath(dir.path() + u'/' + QString::number(pid));
            QFile f(dir.path() + u'/' + QString::number(pid) + "/stat"_L1);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray::number(pid) + " (a) b (c) S " + QByteArray::number(parent) + " 1 1 0");
        };
        process(50, 1); process(20, 50); process(30, 20); process(70, 1);
        QCOMPARE(GameMode::outermost({ 20, 30, 50 }, dir.path()), 50);
        QCOMPARE(GameMode::outermost({ 20, 30, 50, 70 }, dir.path()), 50);
        QCOMPARE(GameMode::outermost({}, dir.path()), 0);

        // A stand-in for NewShell that writes down what it's told
        const QString log = dir.path() + "/log"_L1;
        QFile shell(dir.path() + "/NewShell"_L1);
        QVERIFY(shell.open(QIODevice::WriteOnly));
        shell.write("#!/bin/sh\necho $* >> " + log.toUtf8() + "\n");
        shell.close();
        shell.setPermissions(shell.permissions() | QFile::ExeOwner);
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", dir.path().toUtf8() + ':' + path);
        auto told = [&] { QFile f(log); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); };
        const qint64 me = QCoreApplication::applicationPid();
        const QByteArray line = "game-mode hold " + QByteArray::number(me) + "\n";
        GameMode mode;
        QVERIFY(mode.enabled());
        mode.follow({ { u"a"_s, { me } } });
        QTRY_COMPARE(told(), line);
        mode.follow({ { u"a"_s, { me } } }); // the same game: once is enough
        mode.follow({});
        QTest::qWait(150);
        QCOMPARE(told(), line);
        mode.follow({ { u"a"_s, { me } } });
        QTRY_COMPARE(told(), line + line);
        qputenv("PATH", path);
    }

    // What had the focus is deleted: a controller would have nothing left to press
    void findsLostFocus()
    {
        QQuickWindow w;
        w.resize(400, 400);
        auto add = [&](double y) {
            auto *i = new QQuickItem(w.contentItem());
            i->setPosition({ 10, y });
            i->setSize({ 100, 40 });
            i->setProperty("navigable", true);
            return i;
        };
        QQuickItem *top = add(10), *middle = add(100), *bottom = add(200);
        w.show();
        w.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        Nav nav;
        int lost = 0;
        nav.watch(&w);
        connect(&nav, &Nav::lost, this, [&] { ++lost; nav.closest(w.contentItem()); });
        middle->forceActiveFocus();
        QCOMPARE(w.activeFocusItem(), middle);
        delete middle;
        QTRY_COMPARE(lost, 1);
        QCOMPARE(w.activeFocusItem(), top); // 90 away, the other one is 100
        // A press that comes before that finds something as well, and isn't taken for a choice
        bottom->forceActiveFocus();
        delete bottom;
        QTest::keyClick(&w, Qt::Key_Return);
        QCOMPARE(lost, 2);
        QCOMPARE(w.activeFocusItem(), top);
        // Hidden instead of deleted
        QQuickItem *low = add(300);
        low->forceActiveFocus();
        low->setVisible(false);
        QTRY_COMPARE(lost, 3);
        QCOMPARE(w.activeFocusItem(), top);
        lost = 2;
        // Nothing to do while something has it
        QTest::qWait(200);
        QCOMPARE(lost, 2);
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
        // Under a wide field, the next row even when the one after it is closer to the middle
        const QList<QRectF> wide{ { 0, 0, 760, 50 }, { 0, 66, 160, 40 }, { 160, 66, 90, 40 }, { 530, 122, 80, 40 }, { 620, 122, 130, 40 } };
        QCOMPARE(Nav::nearest(wide[0], wide, Qt::Key_Down), 2);
    }

    void deals();
    void dealsPace();
    void gameDisplay(); // all below
    void overlayMedia();
    void overlayVolume();
    void overlayKey();
    void processTree();
    void gameNotes();
    void recorder();
    void performance();
    void batteries();
    void filterOrder();
    void specs();
    void places();
    void archive();
    void keepsVolume();

    void captures()
    {
        QTemporaryDir dir;
        const auto put = [&](const QString &path, const QDateTime &when) {
            QDir().mkpath(QFileInfo(dir.filePath(path)).path());
            QFile f(dir.filePath(path));
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write("x") == 1 && f.flush() && f.setFileTime(when, QFileDevice::FileModificationTime));
        };
        const QDateTime noon(QDate(2026, 12, 20), QTime(12, 0));
        const auto at = [&](int minutes) { return noon.addSecs(minutes * 60); };
        put(u"steam/userdata/7/760/remote/620/screenshots/20261220120500_1.jpg"_s, at(999));
        put(u"steam/userdata/7/760/remote/620/screenshots/thumbnails/20261220120500_1.jpg"_s, at(999));
        put(u"steam/userdata/8/760/remote/620/screenshots/20261220120600_1.jpg"_s, at(6)); // another account's
        put(u"shots/plain.png"_s, at(10));
        put(u"shots/desk.png"_s, at(200));                       // nothing was on
        put(u"shots/Screenshot_2026-12-20_12-20-05.png"_s, at(5000)); // copied later
        put(u"shots/december/deep.png"_s, at(70));
        put(u"shots/december/deeper/no.png"_s, at(70));
        put(u"shots/notes.txt"_s, at(10));
        put(u"clips/late.mp4"_s, at(62));                        // done two minutes after the game closed
        const QString shots = dir.filePath(u"shots"_s), clips = dir.filePath(u"clips"_s);
        QList<Captures::Item> items = Captures::find(dir.filePath(u"steam"_s), u"7"_s, { shots, clips, shots, dir.filePath(u"none"_s) });
        QCOMPARE(items.size(), 6);
        const qint64 start = noon.toSecsSinceEpoch();
        Captures::sort(items, { { u"gog:1"_s, start, start + 3600, 3600 }, { u"own:2"_s, start + 1080, start + 1500, 420 }, { u"rom:3"_s, start + 4000, start + 4300, 300 } });
        QStringList got;
        for (const auto &i : std::as_const(items))
            got << QFileInfo(i.path).fileName() + u' ' + i.id;
        QCOMPARE(got, QStringList({ u"deep.png rom:3"_s, u"late.mp4 gog:1"_s, u"Screenshot_2026-12-20_12-20-05.png own:2"_s, u"plain.png gog:1"_s, u"20261220120500_1.jpg steam:620"_s }));
        QVERIFY(items[1].video && !items[0].video);
        QVERIFY(items[4].thumb.contains("thumbnails"_L1));
        QCOMPARE(Captures::fileName(u"../A: B/C?"_s), u" A B C"_s.trimmed());
        QCOMPARE(Captures::fileName(u"..."_s), u"Pelihalli"_s);

        // Taking one, with a program that stands in for grim
        const QByteArray path = qgetenv("PATH"), home = qgetenv("HOME");
        const auto back = qScopeGuard([&] { qputenv("PATH", path); qputenv("HOME", home); QSettings().remove(u"captureFolders"_s); });
        put(u"bin/grim"_s, noon);
        {
            QFile f(dir.filePath(u"bin/grim"_s));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("#!/bin/sh\nfor last; do :; done\nprintf png > \"$last\"\n");
            f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        }
        qputenv("PATH", dir.filePath(u"bin"_s).toUtf8() + ':' + path);
        QSettings().setValue(u"captureFolders"_s, QStringList(shots));
        GameModel games;
        Game g;
        g.id = u"own:2"_s;
        g.source = u"own"_s;
        g.name = u"Tide: Two"_s;
        games.put(g);
        Captures c(&games);
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        c.playing = [] { return u"own:2"_s; };
        c.sessions = [now] { return QList<Database::Played>{ { u"own:2"_s, now - 60, now + 600, 60 } }; };
        QSignalSpy taken(&c, &Captures::taken);
        c.take();
        QTRY_COMPARE(taken.count(), 1);
        const QString file = taken.first().first().toString();
        QVERIFY2(file.startsWith(shots + "/Tide Two 20"_L1), qPrintable(file));
        QTRY_COMPARE_WITH_TIMEOUT(c.of(u"own:2"_s).size(), 1, 5000);
        QCOMPARE(c.of({}).first().toMap()[u"name"_s].toString(), u"Tide: Two"_s);
        QCOMPARE(c.games().first().toMap()[u"count"_s].toInt(), 1);
        c.trash(dir.filePath(u"bin/grim"_s)); // only what's in the list
        QVERIFY(QFile::exists(dir.filePath(u"bin/grim"_s)));
    }
};

#ifndef Q_MOC_RUN // it stumbles over the JSON
// ---- Deals

void TestCore::deals()
{
    QByteArray offers = R"({"updatedAt":"x","offers":[
      {"id":"a","title":"Tide Letters","store":"epic","category":"keep","offerType":"free-to-keep","originalPrice":"$19.99","end":"2099-01-02T16:00:00.000Z","claimUrl":"https://store.epicgames.com/p/tide","detailUrl":"https://www.freesteamgames.now/tide","image":"https://cdn1.epicgames.com/t.jpg"},
      {"id":"b","title":"Holiday Hats","store":"steam","category":"keep","offerType":"dlc","end":"2099-01-12","claimUrl":"https://store.steampowered.com/app/5","baseGame":{"title":"Hat Shop","url":"x"}},
      {"id":"c","title":"Weekend","store":"steam","category":"trial","claimUrl":"https://store.steampowered.com/app/6"},
      {"id":"d","title":"Bad","store":"gog","category":"keep","claimUrl":"javascript:x"},
      {"id":"e","title":"Long Gone","store":"gog","category":"keep","offerType":"free-to-keep","end":"2020-01-12","claimUrl":"https://www.gog.com/x"}],"trials":[]})";
    const QByteArray giveaways = R"([
      {"id":1,"title":"Tide Letters (Epic Games) Giveaway","worth":"$19.99","open_giveaway_url":"https://www.gamerpower.com/open/tide","type":"Game","platforms":"PC, Epic Games Store","end_date":"2099-01-02 23:59:00","status":"Active","gamerpower_url":"https://www.gamerpower.com/tide"},
      {"id":2,"title":"Fathom (IndieGala) Giveaway","worth":"N/A","open_giveaway_url":"https://www.gamerpower.com/open/f","type":"Game","platforms":"PC, DRM-Free","end_date":"N/A","status":"Active"},
      {"id":3,"title":"Orbit Steam Key Giveaway","worth":"$3.99","open_giveaway_url":"https://www.gamerpower.com/open/o","type":"Game","platforms":"PC, Steam","end_date":"N/A","status":"Active"},
      {"id":4,"title":"Little Lamp (Itch.io) Giveaway","open_giveaway_url":"https://www.gamerpower.com/open/l","type":"Game","platforms":"PC, Itch.io","end_date":"N/A","status":"Active"},
      {"id":5,"title":"Skins (Steam) Giveaway","open_giveaway_url":"https://www.gamerpower.com/open/s","type":"DLC","platforms":"PC, Steam","status":"Active"},
      {"id":6,"title":"Elsewhere (Steam) Giveaway","open_giveaway_url":"https://evil.example/open","type":"Game","platforms":"PC, Steam","status":"Active"}])";
    const auto a = Deals::parseOffers(offers), b = Deals::parseGiveaways(giveaways);
    QCOMPARE(a.size(), 3);
    QVERIFY(a[0].exact && !a[1].exact && a[1].dlc && a[1].base == u"Hat Shop"_s);
    QCOMPARE(a[0].end, QDateTime(QDate(2099, 1, 2), QTime(16, 0), QTimeZone::utc()).toSecsSinceEpoch());
    QCOMPARE(b.size(), 4);
    QCOMPARE(b[1].storeName, u"IndieGala"_s);
    QVERIFY(b[1].store.isEmpty() && !b[1].code && b[1].worth.isEmpty() && b[1].title == u"Fathom"_s);
    QVERIFY(b[2].code && b[2].store == u"steam"_s && b[2].title == u"Orbit"_s);
    QCOMPARE(b[3].store, u"itch"_s);
    const auto both = Deals::joined(a, b);
    QCOMPARE(both.size(), 6);
    QCOMPARE(both[0].url, u"https://store.epicgames.com/p/tide"_s);

    QCOMPARE(Deals::linksIn(u"<a href=\"https://gg.deals/game/tide-letters/\">x</a> gg.deals/fi/game/orbit/ https://store.steampowered.com/app/620/Portal_2/ https://gg.deals/game/tide-letters/#a https://gg.deals/deals/"_s),
             (QStringList{ u"gg:tide-letters"_s, u"gg:orbit"_s, u"steam:620"_s }));

    // Everything together, with a server that stands in for all of them
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QList<QByteArray> asked;
    QByteArray price = "20.00", lowest = "10.00";
    bool wishlist = true, freeWorks = true, busy = false;
    QByteArray more;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        QTcpSocket *s = server.nextPendingConnection();
        auto got = std::make_shared<QByteArray>();
        connect(s, &QTcpSocket::readyRead, s, [&, s, got] {
            *got += s->readAll();
            if (!got->contains("\r\n\r\n"))
                return;
            const QByteArray path = got->split(' ').value(1);
            asked << path;
            int status = 200;
            QByteArray out = "{}";
            const bool gg = path.startsWith("/ggdeals/"), key = path.contains("key=good");
            if (path.startsWith("/freegames/api/offers")) { out = QByteArray(offers).replace("\"trials\"", more + "\"trials\""); status = freeWorks ? 200 : 500; }
            else if (path.startsWith("/gamerpower/api/giveaways")) out = giveaways;
            else if (path.contains("GetWishlist")) out = wishlist ? R"({"response":{"items":[{"appid":11,"priority":1,"date_added":1700000000},{"appid":12,"priority":0,"date_added":1700000009}]}})" : R"({"response":{}})";
            else if (path.contains("GetItems")) out = R"({"response":{"store_items":[{"appid":11,"name":"Eleven","assets":{"asset_url_format":"steam/apps/11/${FILENAME}?t=1","header":"h.jpg"}},{"appid":12,"name":"Tide Letters"}]}})";
            else if (gg && busy) { busy = false; status = 429; }
            else if (gg && !key) { status = 400; out = R"({"success":false})"; }
            else if (path.contains("by-steam-app-id") && path.contains("ids=620")) out = R"({"success":true,"data":{"620":null}})";
            else if (path.contains("by-steam-app-id"))
                out = R"({"success":true,"data":{"11":{"title":"Eleven","url":"https://gg.deals/game/eleven/","prices":{"currentRetail":")" + price + R"(","currentKeyshops":"4.00","historicalRetail":")" + lowest + R"(","historicalKeyshops":"3.00","currency":"EUR"}},"12":null}})";
            else if (path.contains("by-slug")) out = R"({"success":true,"data":{"eleven":{"title":"Eleven","url":"https://gg.deals/game/eleven/","prices":{"currentRetail":"20.00","currency":"EUR"}}}})";
            else if (path.contains("bundles/active") && !path.contains("cursor=c2"))
                out = R"({"success":true,"data":{"previous":null,"next":"https://api.gg.deals/v1/bundles/active/?cursor=c2&offset=1","totalCount":2,"bundles":[
                    {"title":"Plain","url":null,"dateFrom":"2026-01-01 00:00:00","dateTo":"2099-01-01 00:00:00","tiers":[{"price":"5.00","currency":"EUR","gamesCount":3,"games":[{"title":"Portal 2","url":"https://gg.deals/game/portal-2/"},{"title":"New","url":"https://gg.deals/game/new/"}]}]}]}})";
            else if (path.contains("bundles/active"))
                out = R"({"success":true,"data":{"previous":"x","next":null,"bundles":[
                    {"title":"Wanted","url":"https://gg.deals/news/w/","dateTo":null,"tiers":[{"price":"9.00","currency":"EUR","gamesCount":null,"games":[{"title":"Eleven","url":"https://gg.deals/game/eleven/"}]},{"price":"4.00","currency":"EUR","games":[{"title":"Eleven","url":"https://gg.deals/game/eleven/"}]}]},
                    {"title":"Over","dateTo":"2020-01-01 00:00:00","tiers":[{"price":"1.00","games":[{"title":"X"}]}]}]}})";
            else status = 404;
            s->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nConnection: close\r\nContent-Length: " + QByteArray::number(out.size()) + "\r\n\r\n" + out);
            s->disconnectFromHost();
        });
    });
    const QString file = m_home.path() + "/.local/share/pelihalli/deals.json"_L1;
    QFile::remove(file);
    qputenv("PELIHALLI_ONLINE_API", "http://127.0.0.1:" + QByteArray::number(server.serverPort()));
    const auto back = qScopeGuard([&] {
        qputenv("PELIHALLI_ONLINE_API", "http://127.0.0.1:1");
        Deals::minute = 60000;
        QSettings s;
        for (const char *k : { "dealsRegion", "keyshops", "freeDlc" })
            s.remove(QLatin1String(k));
        QFile::remove(file);
    });
    QSettings().setValue(u"dealsRegion"_s, u"fi"_s);

    Notices notices;
    QDBusConnection bus = QDBusConnection::sessionBus();
    const bool listening = bus.registerService(u"org.freedesktop.Notifications"_s) && bus.registerObject(u"/org/freedesktop/Notifications"_s, &notices, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);

    Database db;
    QVERIFY(db.open(u":memory:"_s));
    GameModel games;
    const auto have = [&](const QString &id, const QString &source, const QString &name) { Game g; g.id = id; g.source = source; g.name = name; games.put(g); };
    have(u"steam:620"_s, u"steam"_s, u"Portal™ 2"_s);
    have(u"gog:1"_s, u"gog"_s, u"Tide Letters"_s);
    Online online(&db, &games);
    {
        Deals d(&games, &online);
        QSignalSpy failed(&d, &Deals::failed), said(&d, &Deals::message);
        d.load();
        d.look();
        QTRY_VERIFY(!d.looking());
        QVariantList free = d.free();
        QCOMPARE(free.size(), 4); // no add-ons, nothing that's over
        QCOMPARE(free[0].toMap()[u"title"_s].toString(), u"Tide Letters"_s);
        QCOMPARE(free[0].toMap()[u"elsewhere"_s].toString(), u"gog"_s); // had, but not there
        QVERIFY(!free[0].toMap()[u"owned"_s].toBool());
        QSettings().setValue(u"freeDlc"_s, true);
        QCOMPARE(d.free().size(), 5);
        QSettings().setValue(u"freeDlc"_s, false);
        d.hide(u"itch:littlelamp"_s);
        QCOMPARE(d.free().size(), 3);
        for (const QByteArray &p : std::as_const(asked))
            QVERIFY2(!p.startsWith("/ggdeals"), p); // no key yet

        // Steam's wishlist, with a name and a picture for each
        d.setSteam(u"76561190000000000"_s);
        d.importSteam();
        QTRY_COMPARE(said.count(), 1);
        QTRY_VERIFY(!d.looking());
        QCOMPARE(d.count(), 2);
        QVariantMap w = d.wishes(u"added"_s)[1].toMap();
        QCOMPARE(w[u"name"_s].toString(), u"Tide Letters"_s); // there already, so it's last
        QCOMPARE(w[u"owned"_s].toString(), u"gog"_s);
        w = d.wishes(u"added"_s)[0].toMap();
        QVERIFY(w[u"image"_s].toString().endsWith("/cdn/steam/apps/11/h.jpg?t=1"_L1));
        QCOMPARE(w[u"state"_s].toString(), QString());

        d.setKey(u"bad"_s);
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(!d.hasKey());
        d.setKey(u" good "_s);
        QTRY_VERIFY(d.hasKey());
        QVERIFY(!(QFile::permissions(Secrets::path(u"gg-deals-key"_s)) & (QFile::ReadGroup | QFile::ReadOther)));
        QTRY_VERIFY(!d.looking() && d.priced());
        w = d.wishes(u"deal"_s)[0].toMap();
        QCOMPARE(w[u"value"_s].toDouble(), 20.0);
        QVERIFY(!w[u"hit"_s].toBool() && !w[u"shop"_s].toBool() && w[u"low"_s].toString().contains(u'€'));
        for (const QByteArray &p : std::as_const(asked))
            QVERIFY2(!p.contains("active/") || p.contains("region=fi"), p);

        // The one with something from the wishlist is first. A game in two tiers counts once.
        const QVariantList bundles = d.bundles();
        QCOMPARE(bundles.size(), 2);
        QCOMPARE(bundles[0].toMap()[u"title"_s].toString(), u"Wanted"_s);
        QCOMPARE(bundles[0].toMap()[u"games"_s].toInt(), 1);
        QCOMPARE(bundles[0].toMap()[u"wished"_s].toInt(), 1);
        QVERIFY(bundles[0].toMap()[u"from"_s].toString().contains(u'4'));
        QCOMPARE(bundles[1].toMap()[u"owned"_s].toInt(), 1);
        QCOMPARE(bundles[1].toMap()[u"tiers"_s].toList()[0].toMap()[u"choose"_s].toInt(), 3);

        // By GG.deals' name it's the same game, so there's still one. A price set for it moves along.
        Deals::minute = 200;
        busy = true; // and one refusal in between
        QVERIFY(d.add(u"gg:eleven"_s, {}));
        QVERIFY(!d.add(u"gg:eleven"_s, {}) && !d.add(u"gg:../x"_s, {}) && !d.add(u"steam:x"_s, {}));
        d.setTarget(u"gg:eleven"_s, 15);
        QTRY_COMPARE(d.count(), 2);
        QTRY_VERIFY(!d.looking());
        QVERIFY(!busy);
        QCOMPARE(d.wishes(u"deal"_s)[0].toMap()[u"target"_s].toDouble(), 15.0);

        // Key shops only when they're wanted
        QSettings().setValue(u"keyshops"_s, true);
        d.regionChanged();
        w = d.wishes(u"deal"_s)[0].toMap();
        QVERIFY(w[u"shop"_s].toBool() && w[u"hit"_s].toBool() && w[u"value"_s].toDouble() == 4);
        QSettings().setValue(u"keyshops"_s, false);
        d.regionChanged();
        QTRY_VERIFY(!d.looking());
        d.remove(u"steam:12"_s);
        QCOMPARE(d.count(), 1);
        QTRY_VERIFY(QFile::exists(file));
        QTest::qWait(1200);
        QCOMPARE(failed.count(), 1);
        QCOMPARE(notices.titles.size(), 0); // so far everything was there from the start
    }

    // A day later: a new free game, and a price that's low enough
    QFile f(file);
    QVERIFY(f.open(QIODevice::ReadOnly));
    QJsonObject kept = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    QVERIFY(!QJsonDocument(kept).toJson().contains("good")); // the key is only in its own file
    kept[u"freed"_s] = kept[u"bundled"_s] = kept[u"priced"_s] = kept[u"wished"_s] = 1;
    QJsonArray wishes = kept[u"wishes"_s].toArray();
    QJsonObject one = wishes[0].toObject();
    one[u"asked"_s] = 1;
    wishes[0] = one;
    kept[u"wishes"_s] = wishes;
    QVERIFY(f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(kept).toJson()) > 0);
    f.close();
    price = "14.00";
    freeWorks = true;
    more = R"("x":0,)";
    const QByteArray fresh = R"({"id":"n","title":"Brand <New>","store":"gog","category":"keep","offerType":"free-to-keep","end":"2099-01-12","claimUrl":"https://www.gog.com/new"},)";
    offers.replace("\"offers\":[", "\"offers\":[" + fresh);
    {
        Deals d(&games, &online);
        QSignalSpy clicked(&d, &Deals::asked);
        d.load();
        d.setSteam(u"76561190000000000"_s);
        QCOMPARE(d.count(), 1);
        QCOMPARE(d.free().size(), 3); // from the last time
        d.look();
        QTRY_VERIFY(!d.looking());
        QTRY_COMPARE(d.wishes(u"deal"_s)[0].toMap()[u"value"_s].toDouble(), 14.0);
        QTRY_VERIFY(!d.looking());
        QCOMPARE(d.count(), 1); // what was taken off stays off
        QCOMPARE(d.free().size(), 4);
        if (listening) {
            QTRY_COMPARE(notices.titles.size(), 2);
            QVERIFY(notices.texts.join(u' ').contains("Brand &lt;New&gt; (GOG)"_L1));
            QVERIFY(notices.texts.join(u' ').contains("Eleven for"_L1));
            emit notices.ActionInvoked(uint(notices.titles.indexOf(u"A game is free to keep"_s)) + 1, u"default"_s);
            QTRY_COMPARE(clicked.count(), 1);
            QCOMPARE(clicked[0][0].toString(), u"free"_s);
        } else {
            qWarning("Notifications weren't tested: another program shows them on this bus");
        }

        // Steam not telling anything takes nothing away
        wishlist = false;
        QSignalSpy failed(&d, &Deals::failed);
        d.importSteam();
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(d.count(), 1);
        d.clear();
        QCOMPARE(d.count(), 0);
        d.setKey({});
        QVERIFY(!d.hasKey() && !QFile::exists(Secrets::path(u"gg-deals-key"_s)));
    }
    bus.unregisterObject(u"/org/freedesktop/Notifications"_s);
    bus.unregisterService(u"org.freedesktop.Notifications"_s);
}

// GG.deals takes 100 games a minute: the rest has to wait
void TestCore::dealsPace()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QList<std::pair<qint64, int>> asked;
    QElapsedTimer clock;
    clock.start();
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        QTcpSocket *s = server.nextPendingConnection();
        connect(s, &QTcpSocket::readyRead, s, [&, s] {
            const QByteArray path = s->readAll().split(' ').value(1);
            if (path.contains("by-slug"))
                asked << std::pair(clock.elapsed(), int(QByteArray(path).replace("%2C", ",").count(',')) + 1);
            const QByteArray out = R"({"success":true,"data":{}})";
            s->write("HTTP/1.1 200 X\r\nConnection: close\r\nContent-Length: " + QByteArray::number(out.size()) + "\r\n\r\n" + out);
            s->disconnectFromHost();
        });
    });
    const QString file = m_home.path() + "/.local/share/pelihalli/deals.json"_L1;
    QFile::remove(file);
    qputenv("PELIHALLI_ONLINE_API", "http://127.0.0.1:" + QByteArray::number(server.serverPort()));
    QVERIFY(Secrets::write(u"gg-deals-key"_s, u"good"_s));
    const auto back = qScopeGuard([&] { qputenv("PELIHALLI_ONLINE_API", "http://127.0.0.1:1"); Deals::minute = 60000; Secrets::write(u"gg-deals-key"_s, {}); QFile::remove(file); });
    Deals::minute = 500;
    Database db;
    QVERIFY(db.open(u":memory:"_s));
    GameModel games;
    Online online(&db, &games);
    Deals d(&games, &online);
    d.load();
    for (int i = 0; i < 230; ++i)
        QVERIFY(d.add(u"gg:game-%1"_s.arg(i), {}));
    QTRY_COMPARE(asked.size(), 3);
    QTRY_VERIFY(!d.looking());
    QCOMPARE(asked[0].second + asked[1].second + asked[2].second, 230);
    QVERIFY2(asked[1].first - asked[0].first >= 450 && asked[2].first - asked[1].first >= 450, "too close together");
    QCOMPARE(d.wishes(u"name"_s)[0].toMap()[u"state"_s].toString(), u"unknown"_s);
}
// ---- The screen while a game runs

void TestCore::gameDisplay()
{
    const QByteArray monitors = R"([
      {"id":1,"name":"HDMI-A-1","width":1920,"height":1080,"refreshRate":60.0,"x":2560,"y":0,"scale":1.0,"transform":0,"focused":false,"vrr":false,"currentFormat":"XRGB8888","availableModes":["1920x1080@60.00Hz"]},
      {"id":0,"name":"DP-3","width":2560,"height":1440,"refreshRate":164.998,"x":0,"y":0,"scale":1.25,"transform":0,"focused":true,"vrr":false,"currentFormat":"XRGB2101010","colorManagementPreset":"wide","sdrBrightness":1.2,"sdrSaturation":1.0,
       "availableModes":["2560x1440@59.95Hz","2560x1440@165.00Hz","2560x1440@143.91Hz","1920x1080@60.00Hz","1920x1080@59.94Hz","1920x1080@119.98Hz","bad"]}])";
    const GameDisplay::Screen s = GameDisplay::fromHyprland(monitors);
    QCOMPARE(s.name, u"DP-3"_s);
    QCOMPARE(s.modes.size(), 6);
    QCOMPARE(s.bits, 10);
    QCOMPARE(GameDisplay::choose(s, {}, 144).text, u"2560x1440@143.91"_s);
    QCOMPARE(GameDisplay::choose(s, u"1920x1080"_s, 0).text, u"1920x1080@119.98"_s);
    QCOMPARE(GameDisplay::choose(s, u"1920x1080"_s, 60).text, u"1920x1080@60.00"_s);
    QCOMPARE(GameDisplay::choose(s, u"1920x1080"_s, 240).text, u"1920x1080@119.98"_s);
    QCOMPARE(GameDisplay::choose(s, u"800x600"_s, 60).width, 0);
    QCOMPARE(GameDisplay::lua(s, u"1920x1080@60.00"_s, 2, false),
             u"hl.monitor({ output = \"DP-3\", mode = \"1920x1080@60.00\", position = \"0x0\", scale = 1.25, transform = 0, bitdepth = 10, cm = \"wide\", sdrbrightness = 1.2, vrr = 2 })"_s);
    QVERIFY(GameDisplay::lua(s, u"1920x1080@60.00"_s, -1, true).contains("bitdepth = 10, cm = \"hdr\""_L1));
    QCOMPARE(GameDisplay::rule(s, u"1920x1080@60.00"_s, 1, false), u"DP-3,1920x1080@60.00,0x0,1.25,transform,0,bitdepth,10,cm,wide,vrr,1"_s);
    const QByteArray outputs = R"({"DP-1":{"name":"DP-1","modes":[{"width":2560,"height":1440,"refresh_rate":59951,"is_preferred":true},{"width":2560,"height":1440,"refresh_rate":143912,"is_preferred":false},{"width":1920,"height":1080,"refresh_rate":60000,"is_preferred":false}],"current_mode":1,"vrr_supported":true,"vrr_enabled":true,"logical":{"x":0,"y":0,"scale":1.0}}})";
    const GameDisplay::Screen n = GameDisplay::fromNiri(outputs, u"DP-1"_s);
    QVERIFY(n.vrr && n.hz > 143 && n.width == 2560);
    QCOMPARE(GameDisplay::choose(n, {}, 60).text, u"2560x1440@59.951"_s);
    QVERIFY(GameDisplay::fromNiri(outputs, u"DP-9"_s).name.isEmpty());

    // With programs that stand in for the compositors'
    QTemporaryDir dir;
    const auto put = [&](const QString &name, const QByteArray &data) {
        QFile f(dir.filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(data) == data.size());
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    };
    const auto read = [&](const QString &name) { QFile f(dir.filePath(name)); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString(); };
    // Only one screen, in lines that sed can change
    const QByteArray one = R"([{"name":"DP-3","focused":true,"x":0,"y":0,"scale":1.0,"vrr":false,
"width":2560,"height":1440,"refreshRate":165.0,
"availableModes":["2560x1440@165.00Hz","2560x1440@60.00Hz","1920x1080@120.00Hz"]}])";
    put(u"hyprctl"_s, "#!/bin/sh\ncd \"" + dir.path().toUtf8() + "\"\necho \"$*\" >> log\n" R"sh(
mode() { w=${1%%x*}; r=${1#*x}; h=${r%%@*}; hz=${r#*@}; sed "s/^\"width\".*/\"width\":$w,\"height\":$h,\"refreshRate\":$hz,/" monitors > m2; mv m2 monitors; echo ok; }
case "$1" in
-j) cat monitors;;
eval) if [ -e old ]; then echo "unknown request"; else mode "$(echo "$2" | sed 's/.*mode = "\([^"]*\)".*/\1/')"; fi;;
keyword) if [ -e old ]; then mode "$(echo "$3" | cut -d, -f2)"; else echo "keyword can't work with non-legacy parsers. Use eval."; fi;;
reload) mode 2560x1440@165.0;;
esac
)sh");
    put(u"monitors"_s, one);
    const QByteArray path = qgetenv("PATH");
    const QString file = m_home.path() + "/.local/state/pelihalli/display.json"_L1;
    const auto back = qScopeGuard([&] { qputenv("PATH", path); qunsetenv("HYPRLAND_INSTANCE_SIGNATURE"); qunsetenv("NIRI_SOCKET"); QFile::remove(file); });
    qunsetenv("NIRI_SOCKET");
    qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    QVERIFY(!GameDisplay().works());
    qputenv("PATH", dir.path().toUtf8() + ':' + path);
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", "one");
    const auto log = [&] { const QString l = read(u"log"_s); QFile::remove(dir.filePath(u"log"_s)); return l; };
    {
        GameDisplay d;
        QSignalSpy failed(&d, &GameDisplay::failed);
        QVERIFY(d.works() && d.hdr());
        d.look();
        QCOMPARE(d.sizes(), (QStringList{ u"2560x1440"_s, u"1920x1080"_s }));
        QCOMPARE(d.rates({}), (QVariantList{ 165, 60 }));
        log();
        d.begin(u"own:1"_s, u"One"_s, { { u"fps"_s, 60 } }); // nothing about the screen
        QCOMPARE(log(), QString());
        d.begin(u"own:1"_s, u"One"_s, { { u"hz"_s, 165 } }); // it's so already
        QVERIFY(d.changedFor().isEmpty());
        d.begin(u"own:1"_s, u"One"_s, { { u"screen"_s, u"640x480"_s } });
        QCOMPARE(failed.count(), 1);
        QVERIFY(d.changedFor().isEmpty() && !QFile::exists(file));

        d.begin(u"own:1"_s, u"One"_s, { { u"screen"_s, u"1920x1080"_s } });
        QCOMPARE(d.changedFor(), u"own:1"_s);
        QCOMPARE(d.size(), QSize(1920, 1080));
        QVERIFY(QFile::exists(file) && read(u"monitors"_s).contains("\"width\":1920"_L1));
        d.begin(u"own:2"_s, u"Two"_s, { { u"hz"_s, 60 } }); // the first one has it
        QCOMPARE(d.changedFor(), u"own:1"_s);
        log();
        d.follow({ u"own:1"_s, u"own:2"_s });
        QCOMPARE(log(), QString());
    }
    {
        GameDisplay d; // Pelihalli was closed while the game went on
        QCOMPARE(d.changedFor(), u"own:1"_s);
        d.follow({ u"own:2"_s });
        QVERIFY(d.changedFor().isEmpty() && !QFile::exists(file));
        QVERIFY(read(u"monitors"_s).contains("\"width\":2560,\"height\":1440,\"refreshRate\":165"_L1));
        QVERIFY(!log().contains("reload"_L1)); // it knew all there was to put back

        // Variable refresh rate: its rule isn't known, so the settings are read again
        d.begin(u"own:1"_s, u"One"_s, { { u"vrr"_s, u"full"_s }, { u"hdr"_s, u"on"_s } });
        QVERIFY(log().contains("cm = \"hdr\", vrr = 2"_L1));
        d.follow({});
        QVERIFY(log().contains("reload"_L1));

        // Changed by hand while playing: that stays
        d.begin(u"own:1"_s, u"One"_s, { { u"screen"_s, u"1920x1080"_s } });
        put(u"monitors"_s, QByteArray(one).replace("165.0,", "60.0,"));
        d.follow({});
        QVERIFY(read(u"monitors"_s).contains("\"refreshRate\":60.0"_L1));

        // Hyprland before 0.55
        put(u"monitors"_s, one);
        put(u"old"_s, "x");
        d.begin(u"own:1"_s, u"One"_s, { { u"hz"_s, 60 } });
        QVERIFY(log().contains("keyword monitor DP-3,2560x1440@60.00,0x0,1,transform,0"_L1));
        QCOMPARE(d.changedFor(), u"own:1"_s);
        d.follow({});
        QVERIFY(read(u"monitors"_s).contains("\"refreshRate\":165"_L1));
        QFile::remove(dir.filePath(u"old"_s));
        d.begin(u"own:1"_s, u"One"_s, { { u"hz"_s, 60 } });
    }
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", "two"); // logged in again
    QVERIFY(GameDisplay().changedFor().isEmpty() && !QFile::exists(file));

    // From a game's start to its end, in the library
    put(u"monitors"_s, one);
    put(u"game.sh"_s, "#!/bin/sh\nsleep 3\n");
    {
        Library lib;
        QTRY_VERIFY(lib.ready());
        const QString id = lib.saveOwn({}, { { u"path"_s, dir.filePath(u"game.sh"_s) }, { u"name"_s, u"Little"_s } });
        lib.setExtra(id, u"screen"_s, u"1920x1080"_s);
        QCOMPARE(lib.play(id), QString());
        QVERIFY(read(u"monitors"_s).contains("\"width\":1920"_L1));
        QTRY_VERIFY_WITH_TIMEOUT(read(u"monitors"_s).contains("\"width\":2560"_L1), 20000);
        QVERIFY(lib.get(id)[u"state"_s].toString().isEmpty());
        lib.removeOwn(id);
    }

    qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    qputenv("NIRI_SOCKET", "/x");
    put(u"outputs"_s, outputs);
    put(u"niri"_s, "#!/bin/sh\ncd \"" + dir.path().toUtf8() + "\"\necho \"$*\" >> log\ncase \"$*\" in *focused-output) echo '{\"name\":\"DP-1\"}';; *-j*outputs) cat outputs;; *' mode 2560x1440@59.951') sed -i 's/\"current_mode\":1/\"current_mode\":0/' outputs;; *' mode 2560x1440@143.912') sed -i 's/\"current_mode\":0/\"current_mode\":1/' outputs;; esac\n");
    log();
    GameDisplay d;
    QVERIFY(d.works() && !d.hdr());
    d.begin(u"own:1"_s, u"One"_s, { { u"hz"_s, 60 }, { u"vrr"_s, u"off"_s }, { u"hdr"_s, u"on"_s } });
    QString said = log();
    QVERIFY(said.contains("msg output DP-1 mode 2560x1440@59.951"_L1) && said.contains("msg output DP-1 vrr off"_L1));
    d.follow({});
    said = log();
    QVERIFY(said.contains("msg output DP-1 mode 2560x1440@143.912"_L1) && said.contains("msg output DP-1 vrr on"_L1));

    // The game hears of HDR as well
    const Extras::Wrap w = Extras::wrap({ { u"hdr"_s, u"auto"_s } }, {}, {}, true);
    QVERIFY(w.env.contains(std::pair(u"PROTON_ENABLE_HDR"_s, u"1"_s)));
    QVERIFY(Extras::forSteam({ { u"hdr"_s, u"auto"_s } }, {}, {}).endsWith("PROTON_ENABLE_HDR=1 %command%"_L1));
}

void TestCore::overlayMedia()
{
    const QString p = u"org.mpris.MediaPlayer2."_s;
    QCOMPARE(Media::wanted({ u"org.a"_s, p + "playerctld"_L1, p + "vlc"_L1, p + "firefox.instance_1"_L1 }), (QStringList{ p + "firefox.instance_1"_L1, p + "vlc"_L1 }));
    QCOMPARE(Media::wanted({ p + "firefox.instance_1"_L1, p + "plasma-browser-integration"_L1, p + "kaiku"_L1 }), (QStringList{ p + "kaiku"_L1, p + "plasma-browser-integration"_L1 }));

    QVariantMap meta{ { u"xesam:title"_s, u"Song"_s }, { u"xesam:artist"_s, QStringList{ u"A"_s, u"B"_s } }, { u"mpris:length"_s, qlonglong(200000000) }, { u"mpris:artUrl"_s, u"file:///a.png"_s }, { u"mpris:trackid"_s, QVariant::fromValue(QDBusObjectPath(u"/t/1"_s)) } };
    QVariantMap all{ { u"PlaybackStatus"_s, u"Playing"_s }, { u"Position"_s, qlonglong(50000000) }, { u"CanSeek"_s, true }, { u"Metadata"_s, meta } };
    QVariantMap m = Media::parse(all);
    QCOMPARE(m[u"title"_s].toString(), u"Song"_s);
    QCOMPARE(m[u"artist"_s].toString(), u"A, B"_s);
    QCOMPARE(m[u"length"_s].toDouble(), 200.0);
    QCOMPARE(m[u"position"_s].toDouble(), 50.0);
    QCOMPARE(m[u"track"_s].toString(), u"/t/1"_s);
    QVERIFY(m[u"playing"_s].toBool() && m[u"seekable"_s].toBool());
    // A stream has no end, and nothing to seek in
    meta.remove(u"mpris:length"_s);
    meta[u"mpris:artUrl"_s] = u"data:image/png;base64,AAAA"_s;
    all[u"Metadata"_s] = meta;
    m = Media::parse(all);
    QVERIFY(m[u"length"_s].toDouble() == 0 && !m[u"seekable"_s].toBool() && m[u"art"_s].toString().isEmpty());
    // Nothing is on
    all[u"PlaybackStatus"_s] = u"Stopped"_s;
    QVERIFY(Media::parse(all).isEmpty());
    QVERIFY(Media::parse({}).isEmpty());
}

void TestCore::overlayVolume()
{
    QCOMPARE(Volume::percentIn("Volume: front-left: 26214 /  40% / -23.88 dB"), 40);
    QCOMPARE(Volume::percentIn("nothing"), -1);
    const QList<Volume::Stream> all = Volume::parse(R"json([{"index":41,"volume":{"front-left":{"value_percent":"30%"},"front-right":{"value_percent":"45%"}},"properties":{"application.name":"Firefox","application.process.id":"999999998"}},
        {"index":42,"volume":{"mono":{"value_percent":"100%"}},"properties":{"application.name":"Game"}}, {"volume":{}},
        {"index":43,"client":"50","volume":{"mono":{"value_percent":"70%"}},"properties":{"application.name":"Native"}}])json",
        R"json([{"index":50,"properties":{"application.process.id":"4","pipewire.sec.pid":"60","application.process.binary":"a-very-long-game"}}])json");
    QCOMPARE(all.size(), 3);
    QCOMPARE(all[0].index, 41);
    QCOMPARE(all[0].level, 45);
    QCOMPARE(all[0].pids, QList<qint64>{ 999999998 });
    QCOMPARE(all[2].pids, (QList<qint64>{ 4, 60 }));
    QVERIFY(Volume::ofGame(all[2], { 7, 60 }) && !Volume::ofGame(all[2], { 7 }) && !Volume::ofGame(all[1], { 7 }));
    // In a box, by the number and the name it has in there
    QTemporaryDir dir;
    const auto put = [&](int pid, const QByteArray &name, const QByteArray &numbers) {
        QDir(dir.path()).mkpath(QString::number(pid));
        QFile f(dir.filePath(QString::number(pid) + "/status"_L1));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("Name:\t" + name + "\nNSpid:\t" + numbers + "\n");
    };
    put(70, "a-very-long-gam", "70\t4");
    put(71, "other", "71\t4");
    put(72, "a-very-long-gam", "72");
    QVERIFY(Volume::ofGame(all[2], { 70 }, dir.path()));
    QVERIFY(!Volume::ofGame(all[2], { 71, 72 }, dir.path()));
    QVERIFY(Volume::belongs(all[0], 0, u"Mozilla Firefox"_s));
    QVERIFY(Volume::belongs(all[0], 999999998, u"other"_s));
    QVERIFY(!Volume::belongs(all[1], 0, u"Mozilla Firefox"_s));
    QVERIFY(!Volume::belongs(all[1], 0, QString()));
    QVERIFY(Volume::parse("no", "no").isEmpty());
}

void TestCore::overlayKey()
{
    QCOMPARE(Hotkey::mask(u"CTRL + SHIFT + Tab"_s), 5);
    QCOMPARE(Hotkey::mask(u"F10"_s), 0);
    QCOMPARE(Hotkey::mask(u"SUPER + O"_s), 64);

    QTemporaryDir dir;
    const QString at = dir.path();
    const QByteArray path = qgetenv("PATH"), run = qgetenv("XDG_RUNTIME_DIR"), state = qgetenv("XDG_STATE_HOME");
    QDir(at).mkpath(u"hypr/sig"_s);
    const auto put = [&](const QString &name, const QByteArray &data) {
        QFile f(at + u'/' + name);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    };
    const auto log = [&] {
        QFile f(at + "/log"_L1);
        const QString said = f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        f.close();
        f.remove();
        return said;
    };
    put(u"binds"_s, "[{\"modmask\":64,\"key\":\"Tab\",\"submap\":\"\"}]");
    put(u"window"_s, "{\"pid\":77}");
    put(u"hyprctl"_s, "#!/bin/sh\ncd \"" + at.toUtf8() + "\"\ncase \"$*\" in *binds) cat binds;; *activewindow) cat window;; *clients) cat clients;; *monitors) cat monitors;; eval*) echo \"$2\" >> log; echo ok;; esac\n");
    qputenv("PATH", at.toUtf8() + ":" + path);
    qputenv("XDG_RUNTIME_DIR", at.toUtf8());
    qputenv("XDG_STATE_HOME", at.toUtf8());
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", "sig");
    QLocalServer server;
    QVERIFY(server.listen(at + "/hypr/sig/.socket2.sock"_L1));
    {
        Hotkey k;
        k.isGame = [](qint64 pid) { return pid == 77; };
        k.setKeys(u"CTRL + SHIFT + Tab"_s);
        QTest::qWait(200);
        QVERIFY(log().isEmpty()); // not while there's no game
        k.setActive(true);
        QTRY_VERIFY(k.bound());
        QString said = log();
        QVERIFY(said.startsWith("hl.bind(\"CTRL + SHIFT + Tab\", hl.dsp.exec_cmd(\"'"_L1) && said.contains("' --overlay\"))"_L1));
        QVERIFY(QFile::exists(at + "/pelihalli/hotkey"_L1));
        QVERIFY(server.hasPendingConnections() || server.waitForNewConnection(1000));
        QLocalSocket *s = server.nextPendingConnection();
        // Reloading the config drops it
        s->write("configreloaded>>\n");
        s->flush();
        QString again;
        QTRY_VERIFY((again += log()).startsWith("hl.bind("_L1));
        QVERIFY(k.bound());
        // With the overlay open: another workspace, while Hyprland still calls the game the active window
        QSignalSpy left(&k, &Hotkey::left);
        put(u"clients"_s, R"([{"pid":5,"workspace":{"name":"1"}},{"pid":77,"workspace":{"name":"2"}}])");
        put(u"monitors"_s, R"([{"activeWorkspace":{"name":"2"},"specialWorkspace":{"name":""}}])");
        QVERIFY(k.onGame());
        k.setHeld(true);
        s->write("workspace>>2\n");
        s->flush();
        QTest::qWait(300);
        QCOMPARE(left.count(), 0);
        put(u"monitors"_s, R"([{"activeWorkspace":{"name":"1"},"specialWorkspace":{"name":""}}])");
        s->write("workspace>>1\n");
        s->flush();
        QTRY_COMPARE(left.count(), 1);
        k.setHeld(false);
        const QByteArray windows = R"([{"pid":77,"workspace":{"name":"2"}}])";
        QVERIFY(!k.outOfSight(windows, R"([{"activeWorkspace":{"name":"1"}},{"activeWorkspace":{"name":"2"}}])")); // on the other screen
        QVERIFY(k.outOfSight(windows, R"([{"activeWorkspace":{"name":"2"},"specialWorkspace":{"name":"special:x"}}])"));
        QVERIFY(!k.outOfSight(windows, "") && !k.outOfSight("[]", R"([{"activeWorkspace":{"name":"2"}}])"));
        QVERIFY(!k.outOfSight(R"([{"pid":77,"workspace_id":3}])", R"([{"id":3,"is_active":true},{"id":4,"is_active":false}])"));
        QVERIFY(k.outOfSight(R"([{"pid":77,"workspace_id":3}])", R"([{"id":3,"is_active":false},{"id":4,"is_active":true}])"));
        // Another window
        put(u"window"_s, "{\"pid\":5}");
        QVERIFY(!k.onGame());
        s->write("activewindow>>a,b\nactivewindowv2>>1\n");
        s->flush();
        QTRY_VERIFY(!k.bound());
        QCOMPARE(log(), u"hl.unbind(\"CTRL + SHIFT + Tab\")\n"_s);
        QVERIFY(!QFile::exists(at + "/pelihalli/hotkey"_L1));
        // One that's in use is left alone, both ways
        put(u"window"_s, "{\"pid\":77}");
        k.setKeys(u"SUPER + Tab"_s);
        s->write("activewindow>>a,b\n");
        s->flush();
        QTRY_VERIFY(k.taken());
        k.setActive(false);
        QVERIFY(log().isEmpty() && !k.bound());
        // The end takes it away
        k.setKeys(u"F10"_s);
        k.setActive(true);
        QTRY_VERIFY(k.bound());
        log();
    }
    QCOMPARE(log(), u"hl.unbind(\"F10\")\n"_s);
    // Left behind by one that crashed, in this session and an earlier one
    put(u"pelihalli/hotkey"_s, "F10\nsig");
    Hotkey::clean();
    QCOMPARE(log(), u"hl.unbind(\"F10\")\n"_s);
    put(u"pelihalli/hotkey"_s, "F10\nold");
    Hotkey::clean();
    QVERIFY(log().isEmpty() && !QFile::exists(at + "/pelihalli/hotkey"_L1));
    qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    qputenv("PATH", path);
    run.isNull() ? qunsetenv("XDG_RUNTIME_DIR") : qputenv("XDG_RUNTIME_DIR", run);
    state.isNull() ? qunsetenv("XDG_STATE_HOME") : qputenv("XDG_STATE_HOME", state);
}

void TestCore::processTree()
{
    QTemporaryDir dir;
    const auto put = [&](int pid, const QByteArray &name, int parent) {
        QDir(dir.path()).mkpath(QString::number(pid));
        QFile f(dir.filePath(QString::number(pid) + "/stat"_L1));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray::number(pid) + " (" + name + ") S " + QByteArray::number(parent) + " 1 1\n");
    };
    put(10, "a", 1);
    put(20, "b) S 99 (", 10);
    put(30, "c", 20);
    put(40, "d", 1);
    QCOMPARE(Processes::ancestors(30, dir.path()), (QList<qint64>{ 20, 10 }));
    QCOMPARE(Processes::descendants({ 10 }, dir.path()), (QList<qint64>{ 20, 30 }));
    QVERIFY(Processes::descendants({ 1 }, dir.path()).isEmpty());
}

void TestCore::gameNotes()
{
    QTemporaryDir dir;
    const QByteArray was = qgetenv("XDG_DATA_HOME");
    qputenv("XDG_DATA_HOME", dir.path().toUtf8());
    GameModel games;
    const auto put = [&](const QString &name) {
        Game a, b, c;
        a.id = u"gog:1"_s;
        a.name = name;
        b.id = u"epic:1"_s;
        b.name = u"Tide: Deluxe"_s;
        c.id = u"own:2"_s;
        c.name = u"Other"_s;
        for (const Game &g : { a, b, c })
            games.put(g);
    };
    put(u"Tide: Lantern/Deep"_s);
    const auto read = [&](const QString &name) {
        QFile f(Notes::folder() + u'/' + name);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : u"-"_s;
    };
    {
        Notes n(&games);
        n.copies = [](const QString &id) { return id == "own:2"_L1 ? QStringList{ id } : QStringList{ u"gog:1"_s, u"epic:1"_s }; };
        QCOMPARE(n.of(u"gog:1"_s), QString());
        n.set(u"gog:1"_s, u"code 451 ä"_s);
        QCOMPARE(n.of(u"gog:1"_s), u"code 451 ä"_s); // before it's written
        QCOMPARE(n.of(u"epic:1"_s), u"code 451 ä"_s); // the same game from elsewhere
        QCOMPARE(n.of(u"own:2"_s), QString());
        QCOMPARE(read(u"Tide Lantern Deep.md"_s), u"-"_s);
        QTRY_COMPARE(read(u"Tide Lantern Deep.md"_s), u"code 451 ä"_s);
        n.set(u"own:2"_s, u"x"_s);
    } // the end writes the rest
    QCOMPARE(read(u"Other.md"_s), u"x"_s);
    put(u"New Name"_s);
    Notes n(&games);
    QCOMPARE(n.of(u"gog:1"_s), u"code 451 ä"_s);
    n.set(u"gog:1"_s, u" \n"_s);
    n.flush();
    QCOMPARE(read(u"Tide Lantern Deep.md"_s), u"-"_s);
    n.set(u"nothing:9"_s, u"x"_s); // a game that isn't there
    was.isNull() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", was);
}

void TestCore::recorder()
{
    Recorder::Options o;
    o.monitor = u"DP-1"_s;
    const QString game = u"game"_s, music = u"music"_s, others = u"others"_s, mic = u"microphone"_s;
    const QStringList tide{ u"Tide"_s, u"Tide"_s, u"a|b"_s }, kaiku{ u"Kaiku"_s };
    const auto sound = [&](const QStringList &which, const QStringList &games, const QStringList &tunes) {
        o.sounds = which;
        return Recorder::audio(o, games, tunes).join(u" + "_s);
    };
    QCOMPARE(sound({ game, music, others }, tide, kaiku), u"default_output"_s);
    QCOMPARE(sound({ game, music, others, mic }, {}, {}), u"default_output|default_input"_s);
    QCOMPARE(sound({ game, mic }, tide, kaiku), u"app:Tide|default_input"_s);
    QCOMPARE(sound({ game }, {}, kaiku), u"default_output"_s);
    QCOMPARE(sound({ game, music }, tide, kaiku), u"app:Tide|app:Kaiku"_s);
    QCOMPARE(sound({ game, others }, tide, kaiku), u"app-inverse:Kaiku"_s);
    QCOMPARE(sound({ others }, tide, kaiku), u"app-inverse:Tide|app-inverse:Kaiku"_s);
    QCOMPARE(sound({}, tide, kaiku), QString());
    QCOMPARE(sound({ mic }, tide, kaiku), u"default_input"_s);
    o.tracks = true;
    QCOMPARE(sound({ mic }, tide, kaiku), u"default_input"_s);
    QCOMPARE(sound({ game, music, others, mic }, tide, kaiku), u"default_output|default_input + app:Tide + app:Kaiku + app-inverse:Tide|app-inverse:Kaiku + default_input"_s);
    QCOMPARE(sound({ game, mic }, {}, {}), u"default_output|default_input + default_input"_s);
    o.tracks = false;
    const QStringList a = Recorder::arguments(o, {}, {}, u"/x.mp4"_s);
    QCOMPARE(a.mid(0, 6), (QStringList{ u"-w"_s, u"DP-1"_s, u"-f"_s, u"60"_s, u"-q"_s, u"very_high"_s }));
    QCOMPARE(a.last(), u"/x.mp4"_s);
    QVERIFY(!a.contains(u"-r"_s));
    o.replay = 45;
    const QStringList kept = Recorder::arguments(o, {}, {}, u"/dir"_s);
    QCOMPARE(kept.mid(kept.indexOf(u"-c"_s)), (QStringList{ u"-c"_s, u"mp4"_s, u"-r"_s, u"45"_s, u"-o"_s, u"/dir"_s }));
    QCOMPARE(Recorder::reason("gsr info: hello\ngsr error: no: such monitor\nError: later\nbye\n"), u"no: such monitor"_s);
    QCOMPARE(Recorder::reason("one\ntwo\n\n"), u"two"_s);

    // A stand-in, once by itself and once the way Flatpak has it: inside another process
    QTemporaryDir dir;
    const QByteArray path = qgetenv("PATH"), home = qgetenv("HOME"), config = qgetenv("XDG_CONFIG_HOME"), flatpaks = qgetenv("FLATPAK_USER_DIR");
    const auto script = [&](const QString &name, const QByteArray &text) {
        QDir().mkpath(QFileInfo(dir.filePath(name)).path());
        QFile f(dir.filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("#!/bin/sh\n" + text);
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    };
    const QByteArray record = "for f; do :; done\ntrap 'echo end >> \"$f\"; exit 0' INT\necho start > \"$f\"\nwhile :; do sleep 0.1; done\n";
    qputenv("HOME", dir.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
    qputenv("FLATPAK_USER_DIR", dir.filePath(u"fp"_s).toUtf8());
    qputenv("PATH", dir.filePath(u"bin"_s).toUtf8() + ":" + path);
    for (const bool boxed : { false, true }) {
        script(boxed ? u"in/gpu-screen-recorder"_s : u"bin/gpu-screen-recorder"_s, record);
        if (boxed) {
            QVERIFY(QFile::remove(dir.filePath(u"bin/gpu-screen-recorder"_s)));
            if (!QStandardPaths::findExecutable(u"gpu-screen-recorder"_s).isEmpty())
                break; // there's a real one on this computer
            QDir().mkpath(dir.filePath(u"fp/app/com.dec05eba.gpu_screen_recorder"_s));
            script(u"bin/flatpak"_s, "shift 3\n\"" + dir.filePath(u"in/gpu-screen-recorder"_s).toUtf8() + "\" \"$@\"\nexit 0\n");
        }
        Recorder r;
        r.game = [] { return u"A: Game"_s; };
        QSignalSpy saved(&r, &Recorder::saved), failed(&r, &Recorder::failed);
        r.start();
        QVERIFY(r.recording());
        const QString file = r.file();
        QVERIFY(file.contains("/Pelihalli/A Game 20"_L1));
        QTRY_VERIFY(QFileInfo(file).size() > 0);
        QTest::qWait(1300);
        QTRY_VERIFY(r.seconds() >= 1);
        r.stop();
        QVERIFY(r.saving());
        QTRY_COMPARE(saved.count(), 1);
        QVERIFY(failed.isEmpty() && !r.recording() && r.file().isEmpty());
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("start\nend\n"));
    }
    // The last while: saved twice, then with another length, then over
    script(u"bin/gpu-screen-recorder"_s, "echo \"$@\" >> \"$HOME/said\"\nfor f; do :; done\nn=0\ntrap 'n=$((n+1)); echo clip$n > \"$f/Replay_$n.mp4\"' USR1\ntrap 'exit 0' INT\nwhile :; do sleep 0.1; done\n");
    {
        Recorder r;
        bool focused = false;
        r.game = [] { return u"Tide"_s; };
        r.onGame = [&] { return focused; };
        QSignalSpy saved(&r, &Recorder::replaySaved), failed(&r, &Recorder::failed);
        r.setReplayWanted(true);
        QTest::qWait(3300);
        QVERIFY(!r.replaying()); // the game doesn't have the focus
        focused = true;
        QTRY_VERIFY(r.replaying());
        QCOMPARE(r.replayLength(), 30);
        QTest::qWait(500);
        for (int i = 1; i <= 2; ++i) {
            r.saveReplay();
            QVERIFY(r.savingReplay());
            QTRY_COMPARE(saved.count(), i);
            QFile f(saved.last().first().toString());
            QVERIFY(f.open(QIODevice::ReadOnly) && f.fileName().contains("/Pelihalli/Tide 20"_L1));
            QCOMPARE(f.readAll(), "clip" + QByteArray::number(i) + "\n");
            QTest::qWait(1100); // the names go by the second
        }
        QSettings().setValue(u"replayLength"_s, 60);
        r.follow();
        QTRY_VERIFY(!r.replaying());
        QTRY_VERIFY(r.replaying() && r.replayLength() == 60);
        r.follow();
        QVERIFY(r.replaying()); // nothing changed
        r.setReplayWanted(false);
        QTRY_VERIFY(!r.replaying());
        QTest::qWait(300);
        QVERIFY(failed.isEmpty());
        QSettings().remove(u"replayLength"_s);
    }
    // One that gives up
    script(u"bin/gpu-screen-recorder"_s, "echo 'gsr error: no monitor'\nexit 1\n");
    Recorder r;
    QSignalSpy failed(&r, &Recorder::failed);
    r.start();
    QTRY_COMPARE(failed.count(), 1);
    QVERIFY(failed.first().first().toString().endsWith("no monitor"_L1));
    {
        Recorder w;
        QSignalSpy gone(&w, &Recorder::failed);
        w.setReplayWanted(true);
        QTRY_COMPARE(gone.count(), 1);
        QTest::qWait(3300);
        QCOMPARE(gone.count(), 1); // said once, and not tried again
    }

    // What went to the home folder before
    QDir().mkpath(dir.filePath(u"old"_s));
    for (const char *n : { "Tide 2026-12-28 20-45-07.mp4", "holiday.mp4" }) {
        QFile f(dir.filePath(u"old/"_s + QLatin1String(n)));
        QVERIFY(f.open(QIODevice::WriteOnly));
    }
    QCOMPARE(Recorder::bringHome(dir.filePath(u"old"_s), dir.filePath(u"new"_s)), 1);
    QVERIFY(QFile::exists(dir.filePath(u"new/Tide 2026-12-28 20-45-07.mp4"_s)) && QFile::exists(dir.filePath(u"old/holiday.mp4"_s)));
    QCOMPARE(Recorder::bringHome(dir.filePath(u"old"_s), dir.filePath(u"new"_s)), 0);
    {
        QFile f(dir.filePath(u"user-dirs.dirs"_s));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("XDG_VIDEOS_DIR=\"$HOME/\"\nXDG_PICTURES_DIR=\"$HOME/Kuvat\"\n");
    }
    QCOMPARE(Captures::userFolder(QStandardPaths::MoviesLocation), dir.filePath(u"Videos"_s));
    QCOMPARE(Captures::userFolder(QStandardPaths::PicturesLocation), dir.filePath(u"Kuvat"_s));
    qputenv("PATH", path);
    home.isNull() ? qunsetenv("HOME") : qputenv("HOME", home);
    config.isNull() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", config);
    flatpaks.isNull() ? qunsetenv("FLATPAK_USER_DIR") : qputenv("FLATPAK_USER_DIR", flatpaks);
}

void TestCore::performance()
{
    const Performance::Busy first = Performance::busy("cpu  100 0 50 800 50 0 0 0 30 0\ncpu0 1 1 1 1\n");
    QCOMPARE(first.all, 1000);
    QCOMPARE(first.idle, 850);

    QTemporaryDir dir;
    const auto put = [&](const QString &name, const QByteArray &data) {
        QDir().mkpath(QFileInfo(dir.filePath(name)).path());
        QFile f(dir.filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    };
    put(u"proc/stat"_s, "cpu  160 0 65 825 50 0 0 0 30 0\n");
    put(u"proc/meminfo"_s, "MemTotal:       33554432 kB\nMemFree: 5 kB\nMemAvailable:   25165824 kB\n");
    put(u"sys/class/hwmon/hwmon0/name"_s, "nvme\n");
    put(u"sys/class/hwmon/hwmon0/temp1_input"_s, "31000\n");
    put(u"sys/class/hwmon/hwmon1/name"_s, "coretemp\n");
    put(u"sys/class/hwmon/hwmon1/temp1_input"_s, "61600\n");
    // A processor's own graphics, and a card
    for (const auto &[card, load, memory, warm] : { std::tuple{ "card0", "3", "536870912", "40000" }, std::tuple{ "card1", "97", "17179869184", "71000" } }) {
        const QString at = "sys/class/drm/"_L1 + QLatin1String(card) + "/device/"_L1;
        put(at + "gpu_busy_percent"_L1, load);
        put(at + "mem_info_vram_total"_L1, memory);
        put(at + "mem_info_vram_used"_L1, "4294967296");
        put(at + "hwmon/hwmon5/temp1_input"_L1, warm);
    }
    Performance::Busy last = first;
    const QVariantMap m = Performance::system(dir.path(), &last);
    QCOMPARE(m[u"cpu"_s].toInt(), 75);
    QCOMPARE(m[u"cpuTemp"_s].toInt(), 62);
    QCOMPARE(m[u"memory"_s].toDouble(), 8.0);
    QCOMPARE(m[u"memoryTotal"_s].toDouble(), 32.0);
    QCOMPARE(m[u"gpu"_s].toInt(), 97);
    QCOMPARE(m[u"gpuTemp"_s].toInt(), 71);
    QCOMPARE(m[u"vram"_s].toDouble(), 4.0);
    QVERIFY(Performance::system(u"/nothing"_s, &last).isEmpty());

    // MangoHud's log
    const QByteArray head = "os,cpu,gpu,ram,kernel,driver,cpuscheduler\nArch,x,y,1,2,3,4\nfps,frametime,cpu_load,cpu_power,gpu_load,cpu_temp,gpu_temp,gpu_core_clock,gpu_mem_clock,gpu_vram_used,gpu_power,ram_used,swap_used,process_rss,cpu_mhz,elapsed\n";
    const QByteArray rest = ",7,20,0,90,60,70,1,1,1,1,1,1,1,1,99\n";
    QVariantMap f = Performance::frames(head + "144.4" + rest + "60" + rest + "120" + rest + "13");
    QCOMPARE(f[u"fps"_s].toInt(), 120);
    QCOMPARE(f[u"average"_s].toInt(), 108);
    QCOMPARE(f[u"lowest"_s].toInt(), 60);
    QVERIFY(Performance::frames(head).isEmpty() && Performance::frames({}).isEmpty());
    put(u"log/game_1.csv"_s, head + "50" + rest);
    put(u"log/game_1_summary.csv"_s, "1,2\n");
    QCOMPARE(Performance::latest(dir.filePath(u"log"_s), 5)[u"fps"_s].toInt(), 50);
    put(u"log/game_2.csv"_s, head + ("30" + rest).repeated(2000));
    {
        QFile old(dir.filePath(u"log/game_1.csv"_s));
        QVERIFY(old.open(QIODevice::ReadWrite) && old.setFileTime(QDateTime::currentDateTime().addSecs(-100), QFileDevice::FileModificationTime));
    }
    QCOMPARE(Performance::latest(dir.filePath(u"log"_s), 5)[u"fps"_s].toInt(), 30);
    // Several processes that draw: some have nothing to tell, and the game was begun after its launcher
    const QString many = dir.filePath(u"many"_s);
    const auto age = [&](const QString &name, int seconds) {
        QFile f(dir.filePath(name));
        QVERIFY(f.open(QIODevice::ReadWrite) && f.setFileTime(QDateTime::currentDateTime().addSecs(-seconds), QFileDevice::FileModificationTime));
    };
    put(u"many/Game_2026-12-29_03-10-27.csv"_s, head + "72" + rest);
    age(u"many/Game_2026-12-29_03-10-27.csv"_s, 3);
    put(u"many/Helper_2026-12-29_03-10-40.csv"_s, head);
    QCOMPARE(Performance::latest(many, 6)[u"fps"_s].toInt(), 72);
    put(u"many/Helper_2026-12-29_03-10-40.csv"_s, head + "0.4" + rest);
    QCOMPARE(Performance::latest(many, 6)[u"fps"_s].toInt(), 72);
    put(u"many/Launcher_2026-12-29_03-10-02.csv"_s, head + "60" + rest);
    QCOMPARE(Performance::latest(many, 6)[u"fps"_s].toInt(), 72);
    age(u"many/Game_2026-12-29_03-10-27.csv"_s, 100);
    QCOMPARE(Performance::latest(many, 6)[u"fps"_s].toInt(), 60);

    // What the game is started with
    const QVariantMap tools{ { u"mangohud"_s, true }, { u"gamescope"_s, true } };
    const auto config = [&](const QVariantMap &x, bool windows) {
        for (const auto &[k, v] : Extras::wrap(x, tools, {}, windows).env)
            if (k == "MANGOHUD_CONFIG"_L1)
                return v;
        return QString();
    };
    QVERIFY(config({ { u"measure"_s, true } }, true).startsWith("read_cfg,no_display=0,alpha=0,"_L1));
    QVERIFY(config({ { u"measure"_s, true }, { u"fps"_s, 60 } }, true).endsWith("/pelihalli/fps,fps_limit=60"_L1));
    QVERIFY(config({ { u"measure"_s, true }, { u"hud"_s, true } }, false).startsWith("read_cfg,autostart_log=1,"_L1));
    QVERIFY(config({ { u"measure"_s, true }, { u"number"_s, true } }, true).startsWith("read_cfg,no_display=0,gpu_stats=0,cpu_stats=0,frametime=0,frame_timing=0,background_alpha=0,width=8000,table_columns=64,autostart_log=1,"_L1));
    QCOMPARE(config({ { u"fps"_s, 60 } }, true), u"read_cfg,no_display,fps_limit=60"_s);
    QVERIFY(Extras::wrap({ { u"measure"_s, true } }, {}, {}, true).env.isEmpty());
}

void TestCore::specs()
{
    const auto of = [](const QByteArray &json) { return Specs::parse(QJsonDocument::fromJson(json).object()); };
    const QJsonObject now = of(R"({"pc_requirements":{"minimum":"<strong>Minimum:</strong><br><ul class=\"bb_ul\"><li>Requires a 64-bit processor and operating system<br></li><li><strong>OS *:</strong> Windows 10<br></li><li><strong>Processor:</strong> Intel i5 &amp; up<br>AMD FX<br></li><li><strong>Memory:</strong> 8 GB RAM<br></li><li><strong>Storage:</strong> 50 GB available space<br></li><li><strong>Additional Notes:</strong> SSD</li></ul>",
        "recommended":"<strong>Recommended:</strong><br><ul class=\"bb_ul\"><li><strong>Memory:</strong> 32 GB RAM<br></li><li><strong>Graphics:</strong> RTX 3080<br></li></ul>"},"linux_requirements":[]})");
    QCOMPARE(now.keys(), QStringList{ u"windows"_s });
    const QVariantMap needs = now.value("windows"_L1).toObject().toVariantMap();
    const QVariantMap pc{ { u"os"_s, u"CachyOS"_s }, { u"memory"_s, 16.0 }, { u"graphics"_s, u"NVIDIA Quadro M1200"_s }, { u"vram"_s, 4.0 }, { u"free"_s, 40e9 } };
    QHash<QString, QVariantMap> rows;
    QStringList order;
    for (const QVariant &v : Specs::table(needs, pc, false)) {
        rows.insert(v.toMap()[u"label"_s].toString(), v.toMap());
        order << v.toMap()[u"label"_s].toString();
    }
    QCOMPARE(order, (QStringList{ u"System"_s, u"Processor"_s, u"Memory"_s, u"Storage"_s, u"Graphics"_s, u"Notes"_s }));
    QCOMPARE(rows[u"System"_s][u"minimum"_s].toString(), u"Windows 10"_s);
    QCOMPARE(rows[u"System"_s][u"own"_s].toString(), u"CachyOS"_s);
    QCOMPARE(rows[u"Processor"_s][u"minimum"_s].toString(), u"Intel i5 & up\nAMD FX"_s);
    QCOMPARE(rows[u"Memory"_s][u"state"_s].toString(), u"minimum"_s);
    QCOMPARE(rows[u"Storage"_s][u"state"_s].toString(), u"short"_s);
    QCOMPARE(rows[u"Graphics"_s][u"recommended"_s].toString(), u"RTX 3080"_s);
    QCOMPARE(rows[u"Graphics"_s][u"state"_s].toString(), QString());
    for (const QVariant &v : Specs::table(needs, pc, true))
        if (v.toMap()[u"label"_s] == u"Storage"_s)
            QCOMPARE(v.toMap()[u"state"_s].toString(), u"enough"_s);

    // How they were written in 1998
    const QJsonObject old = of(R"({"pc_requirements":{"minimum":"\r\n\t\t\t<p><strong>Minimum:</strong> 500 mhz processor, 96mb ram<br /></p>\r\n\t\t\t<p><strong>Recommended:</strong> 800 mhz processor<br /></p>\r\n\t\t\t"},"linux_requirements":{"minimum":"Minimum: OS X"}})").value("windows"_L1).toObject();
    QCOMPARE(old.value("minimum"_L1).toArray(), (QJsonArray{ QJsonArray{ QString(), u"500 mhz processor, 96mb ram"_s } }));
    QCOMPARE(old.value("recommended"_L1).toArray(), (QJsonArray{ QJsonArray{ QString(), u"800 mhz processor"_s } }));
    QVERIFY(of(R"({"pc_requirements":[]})").isEmpty() && of("{}").isEmpty());

    // A laptop with two graphics chips
    QTemporaryDir dir;
    const auto put = [&](const QString &name, const QByteArray &data) { write(dir.filePath(name), data); };
    put(u"etc/os-release"_s, "NAME=x\nPRETTY_NAME=\"CachyOS\"\n");
    put(u"proc/cpuinfo"_s, "processor\t: 0\nmodel name\t: Intel(R) Core(TM) i7-7820HQ CPU @ 2.90GHz\n");
    put(u"proc/meminfo"_s, "MemTotal:       49101616 kB\n");
    put(u"usr/share/hwdata/pci.ids"_s, "# list\n1002  AMD\n\t13b6  Wrong\n10de  NVIDIA Corporation\n\t13b6  GM107GLM [Quadro M1200 Mobile]\n\t\t1028 07b0  Precision\n8086  Intel Corporation\n\t591b  HD Graphics 630\n");
    put(u"sys/class/drm/card0/device/vendor"_s, "0x8086\n");
    put(u"sys/class/drm/card0/device/device"_s, "0x591b\n");
    QCOMPARE(Specs::hardware(dir.path())[u"graphics"_s].toString(), u"Intel HD Graphics 630"_s);
    put(u"sys/class/drm/card1/device/vendor"_s, "0x10de\n");
    put(u"sys/class/drm/card1/device/device"_s, "0x13b6\n");
    const QVariantMap h = Specs::hardware(dir.path());
    QCOMPARE(h[u"graphics"_s].toString(), u"NVIDIA Quadro M1200 Mobile"_s);
    QCOMPARE(h[u"processor"_s].toString(), u"Intel Core i7-7820HQ @ 2.90GHz"_s);
    QCOMPARE(h[u"memory"_s].toDouble(), 47.0);
    QCOMPARE(h[u"os"_s].toString(), u"CachyOS"_s);
}

// Which launchers the games on the wishlist are for, and what games in the library need
void TestCore::places()
{
    const auto parsed = Online::parsePlaces(R"([{"id":1,"name":"Starfall","slug":"starfall","external_games":[{"id":3,"uid":"55","external_game_source":1},{"id":4,"uid":"x","external_game_source":26},{"id":5,"uid":"9","external_game_source":11}],
        "websites":[{"id":1,"url":"https://www.ea.com/games/starfall"},{"id":2,"url":"https://notgog.com/x"},{"id":3,"url":"https://www.gog.com/game/starfall"}]}])");
    QCOMPARE(parsed.size(), 1);
    QCOMPARE(parsed[0].steam, QStringList{ u"55"_s });
    QCOMPARE(parsed[0].stores, (QStringList{ u"steam"_s, u"epic"_s, u"gog"_s, u"ea"_s }));

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QByteArrayList asked;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        QTcpSocket *s = server.nextPendingConnection();
        auto got = std::make_shared<QByteArray>();
        connect(s, &QTcpSocket::readyRead, s, [&, s, got] {
            *got += s->readAll();
            const qsizetype head = got->indexOf("\r\n\r\n");
            static const QRegularExpression length(u"content-length: (\\d+)"_s, QRegularExpression::CaseInsensitiveOption);
            if (head < 0 || got->size() - head - 4 < length.match(QString::fromLatin1(got->left(head))).captured(1).toLongLong())
                return;
            const QByteArray path = got->split(' ').value(1), body = got->mid(head + 4);
            asked << path + " | " + body;
            QByteArray out = "{}";
            if (path.startsWith("/store/api/storesearch"))
                out = path.contains("Tide") ? R"({"items":[{"type":"app","name":"Tide Letters 2","id":7},{"type":"app","name":"Tide Letters","id":8}]})" : R"({"items":[]})";
            else if (path.startsWith("/store/api/appdetails"))
                out = R"({"620":{"success":true,"data":{"name":"Portal 2","pc_requirements":{"minimum":"<li><strong>Memory:</strong> 2 GB RAM</li>"}}}})";
            else if (path.startsWith("/twitch"))
                out = R"({"access_token":"tok","expires_in":5000})";
            else if (path == "/igdb/games")
                out = R"([{"id":1,"name":"Tide Letters","slug":"tide-letters-x","external_games":[{"uid":"z","external_game_source":26}]},{"id":2,"name":"Portal 2","external_games":[{"uid":"620","external_game_source":1}],"websites":[{"url":"https://www.gog.com/x"}]}])";
            s->write("HTTP/1.1 200 X\r\nConnection: close\r\nContent-Length: " + QByteArray::number(out.size()) + "\r\n\r\n" + out);
            s->disconnectFromHost();
        });
    });
    const auto times = [&](const char *what) { return std::count_if(asked.begin(), asked.end(), [&](const QByteArray &a) { return a.contains(what); }); };
    const QString file = m_home.path() + "/.local/share/pelihalli/deals.json"_L1;
    QFile::remove(file);
    const auto back = qScopeGuard([&] { qputenv("PELIHALLI_ONLINE_API", "http://127.0.0.1:1"); Secrets::write(u"igdb-keys"_s, {}); QFile::remove(file); });
    qputenv("PELIHALLI_ONLINE_API", "http://127.0.0.1:" + QByteArray::number(server.serverPort()));
    Secrets::write(u"igdb-keys"_s, {});
    Database db;
    QVERIFY(db.open(u":memory:"_s));
    GameModel games;
    Game portal;
    portal.id = u"steam:620"_s; portal.source = u"steam"_s; portal.sourceId = u"620"_s; portal.name = u"Portal 2"_s;
    games.put(portal);
    // Info from before there were any requirements in it
    QVERIFY(db.saveInfo({ portal.id, {}, R"({"name":"Portal 2","description":"Cake.","compared":true})", QDateTime::currentSecsSinceEpoch(), false }));
    Online online(&db, &games);
    online.load();
    online.open(portal.id);
    const auto memory = [&] { return online.info(portal.id)[u"needs"_s].toMap()[u"windows"_s].toMap()[u"minimum"_s].toList().value(0).toList().value(1).toString(); };
    QTRY_COMPARE_WITH_TIMEOUT(memory(), u"2 GB RAM"_s, 10000);
    QCOMPARE(online.info(portal.id)[u"description"_s].toString(), u"Cake."_s);
    QVERIFY(db.infos()[0].json.contains("2 GB RAM"));
    online.open(portal.id);
    QTest::qWait(100);
    QCOMPARE(times("appdetails"), 1);

    Deals d(&games, &online);
    d.load();
    const auto on = [&](const QString &key) {
        for (const QVariant &v : d.wishes(u"name"_s))
            if (v.toMap()[u"key"_s] == key)
                return v.toMap()[u"on"_s].toStringList();
        return QStringList{ u"gone"_s };
    };
    // Without IGDB's keys Steam's store is all there is to ask
    QVERIFY(d.add(u"steam:620"_s, u"Portal 2"_s) && d.add(u"gg:tide-letters"_s, u"Tide Letters"_s) && d.add(u"gg:elsewhere"_s, u"Elsewhere"_s));
    QCOMPARE(on(u"steam:620"_s), QStringList{ u"steam"_s });
    QTRY_COMPARE_WITH_TIMEOUT(on(u"gg:tide-letters"_s), QStringList{ u"steam"_s }, 10000);
    QTRY_COMPARE_WITH_TIMEOUT(times("storesearch"), 2, 10000);
    QCOMPARE(on(u"gg:elsewhere"_s), QStringList());
    online.setIgdbKeys(u"id"_s, u"good"_s);
    QTRY_COMPARE_WITH_TIMEOUT(on(u"steam:620"_s), (QStringList{ u"steam"_s, u"gog"_s }), 10000);
    QCOMPARE(on(u"gg:tide-letters"_s), QStringList{ u"epic"_s });
    QVERIFY(asked.last().contains("external_games.uid = (\"620\")") && asked.last().contains("name = ("));
    QTest::qWait(300);
    QCOMPARE(times("external_game_source,"), 1);
    QCOMPARE(times("storesearch"), 2);
}

void TestCore::archive()
{
    const QString home = m_home.path(), config = home + "/.config/pelihalli/"_L1, data = home + "/.local/share/pelihalli/"_L1, out = home + "/kept"_L1;
    QDir().mkpath(out);
    const auto contents = [](const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); };
    QDir(data + "art/x"_L1).removeRecursively();
    write(data + "art/x/cover-chosen-1.png"_L1, "mine");
    write(data + "art/x/cover-found-1.png"_L1, "theirs");
    write(data + "notes/Tide.md"_L1, "a note");
    write(config + "steam-api-key"_L1, "secret");
    write(config + "pelihalli.conf"_L1, "[General]\narchiveTest=before\n");

    const QString lib = data + "library.db"_L1;
    for (const char *end : { "", "-wal", "-shm" })
        QFile::remove(lib + QLatin1String(end));
    Archive a;
    QSignalSpy failed(&a, &Archive::failed), message(&a, &Archive::message), checked(&a, &Archive::checked);
    {
        Database db;
        QVERIFY(db.open(lib));
        Game g;
        g.id = u"own:x"_s; g.source = u"own"_s; g.name = u"Tide"_s; g.kind = u"game"_s; g.playtime = 77; g.path = home + "/tide.sh"_L1;
        g.chosenCover = data + "art/x/cover-chosen-1.png"_L1;
        g.foundCover = data + "art/x/cover-found-1.png"_L1;
        QVERIFY(db.save(g));
        a.collect = [&](const QString &to) { return db.copyTo(to); };
        a.make(out, false);
        QTRY_COMPARE(message.count(), 1);
        a.make(out, true); // the same day
        QTRY_COMPARE(message.count(), 2);
    }
    const QStringList files = QDir(out).entryList(QDir::Files, QDir::Name);
    QCOMPARE(files.size(), 2);
    const QString plain = out + "/pelihalli-"_L1 + QDate::currentDate().toString(Qt::ISODate) + ".tar.gz"_L1, full = QString(plain).replace(".tar"_L1, "-2.tar"_L1);
    QCOMPARE(QFile::permissions(full) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
    QProcess tar;
    tar.start(u"tar"_s, { u"-tzf"_s, plain });
    QVERIFY(tar.waitForFinished());
    const QByteArray list = tar.readAllStandardOutput();
    QVERIFY(list.contains("notes/Tide.md") && list.contains("cover-chosen") && !list.contains("cover-found") && !list.contains("steam-api-key"));
    QVERIFY(QDir(data).entryList({ u"backup-*"_s }, QDir::Dirs).isEmpty());

    // Something else, and one with a link in it, which could lead anywhere
    write(home + "/bad.tar.gz"_L1, "no");
    a.check(home + "/bad.tar.gz"_L1);
    QTRY_COMPARE(failed.count(), 1);
    QVERIFY(!QFile::exists(data + "restore"_L1));
    {
        QTemporaryDir t;
        QCOMPARE(QProcess::execute(u"tar"_s, { u"-xzf"_s, plain, u"-C"_s, t.path() }), 0);
        QVERIFY(QFile::link(u"Tide.md"_s, t.path() + "/data/notes/Link.md"_L1));
        QCOMPARE(QProcess::execute(u"tar"_s, { u"-czf"_s, home + "/link.tar.gz"_L1, u"-C"_s, t.path(), u"."_s }), 0);
    }
    a.check(home + "/link.tar.gz"_L1);
    QTRY_COMPARE(failed.count(), 2);

    // Life goes on, and then it's put back
    const auto change = [&] {
        write(config + "pelihalli.conf"_L1, "[General]\narchiveTest=after\n");
        write(data + "notes/Tide.md"_L1, "changed");
        write(data + "notes/New.md"_L1, "new");
        write(config + "steam-api-key"_L1, "newer");
        QFile::remove(data + "art/x/cover-chosen-1.png"_L1);
        Database db;
        QVERIFY(db.open(lib));
        Game g = db.games().value(0);
        g.playtime = 99;
        QVERIFY(db.save(g));
    };
    change();
    a.check(plain);
    QTRY_COMPARE(checked.count(), 1);
    QCOMPARE(checked[0][0].toMap()[u"games"_s].toInt(), 1);
    QCOMPARE(checked[0][0].toMap()[u"notes"_s].toInt(), 1);
    QVERIFY(!checked[0][0].toMap()[u"keys"_s].toBool());
    QVERIFY(!Archive::apply()); // not wanted after all
    QVERIFY(!QFile::exists(data + "restore"_L1));
    QCOMPARE(contents(data + "notes/Tide.md"_L1), "changed");
    const auto agree = [&](const QString &file) {
        const auto before = checked.count();
        a.check(file);
        QTRY_COMPARE(checked.count(), before + 1);
        write(data + "restore/go"_L1, "");
    };
    agree(plain);
    QVERIFY(Archive::apply());
    QVERIFY(Archive::restored() > 0 && !QFile::exists(data + "restore"_L1));
    QCOMPARE(contents(data + "notes/Tide.md"_L1), "a note");
    QVERIFY(!QFile::exists(data + "notes/New.md"_L1) && QFile::exists(data + "before-restore/data/notes/New.md"_L1));
    QCOMPARE(contents(config + "steam-api-key"_L1), "newer"); // wasn't in it
    QCOMPARE(contents(data + "art/x/cover-chosen-1.png"_L1), "mine");
    QVERIFY(contents(config + "pelihalli.conf"_L1).contains("archiveTest=before"));
    {
        Database db;
        QVERIFY(db.open(lib));
        QCOMPARE(db.games().value(0).playtime, 77);
    }

    // On a computer with another user name, with the keys
    change();
    agree(full);
    {
        QFile f(data + "restore/about.json"_L1);
        QVERIFY(f.open(QIODevice::ReadWrite));
        const QByteArray text = f.readAll().replace(home.toUtf8(), "/home/else");
        f.resize(0);
        f.seek(0);
        f.write(text);
        f.close();
        QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, u"t"_s);
        db.setDatabaseName(data + "restore/data/library.db"_L1);
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec(u"UPDATE games SET path='/home/else/tide.sh', found_cover='/home/else/gone.png', chosen_cover=replace(chosen_cover, '%1', '/home/else')"_s.arg(home)));
    }
    QSqlDatabase::removeDatabase(u"t"_s);
    QVERIFY(Archive::apply());
    QCOMPARE(contents(config + "steam-api-key"_L1), "secret");
    {
        Database db;
        QVERIFY(db.open(lib));
        const Game g = db.games().value(0);
        QCOMPARE(g.path, home + "/tide.sh"_L1);
        QCOMPARE(g.chosenCover, data + "art/x/cover-chosen-1.png"_L1);
        QVERIFY(g.foundCover.isEmpty());
    }
    for (const char *end : { "", "-wal", "-shm" })
        QFile::remove(lib + QLatin1String(end));
    Secrets::write(u"steam-api-key"_s, {});
    QDir(data + "notes"_L1).removeRecursively();
    QDir(data + "before-restore"_L1).removeRecursively();
    QFile::remove(config + "pelihalli.conf"_L1);
}

// The library's filter looks at the games themselves, and copies of one count together
void TestCore::filterOrder()
{
    GameModel m;
    const auto put = [&](const QString &id, const QString &name, qint64 played, qint64 last, qint64 added, bool installed, bool favorite = false) {
        Game g;
        g.id = id; g.source = id.section(u':', 0, 0); g.sourceId = id.section(u':', 1); g.name = name; g.kind = u"game"_s;
        g.playtime = played; g.lastPlayed = last; g.added = added; g.installed = installed; g.favorite = favorite;
        m.put(g);
    };
    put(u"steam:1"_s, u"Portal 10"_s, 50, 5, 100, false);
    put(u"steam:2"_s, u"Portal 2"_s, 0, 0, 90, false);
    put(u"steam:3"_s, u"Tide"_s, 40, 9, 80, true);
    put(u"gog:3"_s, u"Tide™"_s, 30, 2, 10, false, true); // 70 with Steam's, and added first
    put(u"epic:4"_s, u"Äpple"_s, 60, 7, 95, true);
    GameFilter f;
    f.setSourceModel(&m);
    f.sort(0);
    const auto ids = [&] {
        QStringList out;
        for (int i = 0; i < f.rowCount(); ++i)
            out << f.idAt(i);
        return out.join(u' ');
    };
    f.setOrder(u"name"_s);
    QCOMPARE(ids(), u"epic:4 steam:2 steam:1 steam:3"_s);
    f.setOrder(u"playtime"_s);
    QCOMPARE(ids(), u"steam:3 epic:4 steam:1 steam:2"_s);
    f.setOrder(u"recent"_s);
    QCOMPARE(ids(), u"steam:3 epic:4 steam:1 steam:2"_s);
    f.setOrder(u"added"_s);
    QCOMPARE(ids(), u"steam:1 epic:4 steam:2 steam:3"_s);
    f.setView(u"favorites"_s);
    QCOMPARE(ids(), u"steam:3"_s); // the other copy is the favourite
    f.setView(u"installed"_s);
    QCOMPARE(ids(), u"epic:4 steam:3"_s);
    f.setSource(u"gog"_s); // that copy isn't installed
    QCOMPARE(ids(), QString());
    f.setView(u"all"_s);
    QCOMPARE(ids(), u"steam:3"_s);
    f.setSource({});
    f.setSearch(u"port 2"_s);
    QCOMPARE(ids(), u"steam:2"_s);
    f.setSearch({});
    f.setWithin({ u"gog:3"_s, u"steam:1"_s });
    f.setLimited(true);
    QCOMPARE(ids(), u"steam:1 steam:3"_s);
}

void TestCore::batteries()
{
    const auto look = [](uint type, double percent, uint state, bool supply = false, uint level = 0) {
        return Batteries::parse({ { u"Type"_s, type }, { u"Percentage"_s, percent }, { u"State"_s, state }, { u"PowerSupply"_s, supply }, { u"BatteryLevel"_s, level }, { u"IsPresent"_s, true }, { u"Model"_s, u" G Pro "_s } });
    };
    QCOMPARE(look(5, 54.6, 2), (QVariantMap{ { u"kind"_s, u"mouse"_s }, { u"model"_s, u"G Pro"_s }, { u"percent"_s, 55 }, { u"charging"_s, false } }));
    QCOMPARE(look(2, 80, 1, true)[u"kind"_s].toString(), u"laptop"_s);
    QVERIFY(look(2, 80, 1, true)[u"charging"_s].toBool());
    QCOMPARE(look(2, 80, 2)[u"kind"_s].toString(), u"other"_s);
    QCOMPARE(look(17, 0, 2, false, 3)[u"percent"_s].toInt(), 25);
    QVERIFY(look(1, 0, 0, true).isEmpty()); // a cable
    QVERIFY(look(17, 0, 0).isEmpty());      // switched off

    QTemporaryDir dir;
    const auto put = [&](const QString &name, const QByteArray &data) {
        QDir().mkpath(QFileInfo(dir.filePath(name)).path());
        QFile f(dir.filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    };
    put(u"AC/type"_s, "Mains\n");
    put(u"BAT0/type"_s, "Battery\n");
    put(u"BAT0/capacity"_s, "77\n");
    put(u"BAT0/status"_s, "Charging\n");
    put(u"hid-1/type"_s, "Battery\n");
    put(u"hid-1/scope"_s, "Device\n");
    put(u"hid-1/capacity"_s, "20\n");
    put(u"hid-1/model_name"_s, "Some Mouse\n");
    const QVariantList all = Batteries::fromKernel(dir.path());
    QCOMPARE(all.size(), 2);
    QCOMPARE(all[0].toMap()[u"kind"_s].toString(), u"laptop"_s);
    QCOMPARE(all[1].toMap()[u"model"_s].toString(), u"Some Mouse"_s);
}

// With a stand-in for pactl that tells of a new sound now and then
void TestCore::keepsVolume()
{
    QTemporaryDir dir;
    const auto put = [&](const QString &name, const QByteArray &data) {
        QFile f(dir.filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    };
    const auto log = [&] {
        QFile f(dir.filePath(u"log"_s));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    };
    const auto stream = [](int index, int pid, int level) { return u"{\"index\":%1,\"volume\":{\"mono\":{\"value_percent\":\"%3%\"}},\"properties\":{\"application.process.id\":\"%2\"}}"_s.arg(index).arg(pid).arg(level).toUtf8(); };
    put(u"streams"_s, "[" + stream(1, 999991, 100) + "," + stream(2, 999992, 100) + "]");
    put(u"pactl"_s, "#!/bin/sh\ncd \"" + dir.path().toUtf8() + "\"\ncase \"$*\" in subscribe) while :; do if [ -e ring ]; then rm ring; echo \"Event 'new' on sink-input #3\"; fi; sleep 0.1; done;; *sink-inputs) cat streams;; *clients) echo '[]';; set-*) echo \"$*\" >> log;; esac\n");
    const QByteArray path = qgetenv("PATH");
    qputenv("PATH", dir.path().toUtf8() + ":" + path);
    {
        Volume v;
        v.processes = [] { return QList<qint64>{ 999991, 999993 }; };
        v.keep(40);
        QTRY_COMPARE(log(), u"set-sink-input-volume 1 40%\n"_s);
        QTest::qWait(3000);
        QCOMPARE(log(), u"set-sink-input-volume 1 40%\n"_s); // only once, and not another program's
        put(u"streams"_s, "[" + stream(1, 999991, 70) + "," + stream(2, 999992, 100) + "," + stream(3, 999993, 100) + "]");
        put(u"ring"_s, "x");
        QTRY_COMPARE(log(), u"set-sink-input-volume 1 40%\nset-sink-input-volume 3 40%\n"_s);
        // By hand
        QSignalSpy set(&v, &Volume::gameSet);
        v.setWatching(true);
        QTRY_COMPARE(v.game(), 100);
        v.set(u"game"_s, 62);
        QCOMPARE(set.count(), 1);
        QCOMPARE(set.first().first().toInt(), 62);
        v.setWatching(false);
        v.keep(-1);
        put(u"streams"_s, "[" + stream(9, 999991, 100) + "]");
        QTest::qWait(400);
        QVERIFY(!log().contains("volume 9"_L1));
    }
    qputenv("PATH", path);
}

void TestCore::timesToBeat()
{
    const auto t = Beats::parse(R"([{"id":1,"game_id":7,"hastily":18000,"normally":36000,"completely":90000,"count":12},
        {"id":2,"game_id":8,"completely":3600,"count":1},{"id":3,"game_id":7,"hastily":1,"count":2},{"id":4,"hastily":5}])");
    QCOMPARE(t.size(), 2);
    QCOMPARE(t.value(7).story, 18000); // the entry more players stand behind
    QCOMPARE(t.value(7).typical(), 36000);
    QCOMPARE(t.value(8).typical(), 3600);
    QVERIFY(Beats::parse("{").isEmpty());
    QCOMPARE(Beats::length(0), QString());
    QCOMPARE(Beats::length(4 * 3600), u"short"_s);
    QCOMPARE(Beats::length(5 * 3600), u"medium"_s);
    QCOMPARE(Beats::length(20 * 3600), u"long"_s);
    QCOMPARE(Beats::length(50 * 3600), u"huge"_s);

    QTemporaryDir dir;
    Database db;
    QVERIFY(db.open(dir.filePath(u"b.db"_s)));
    {
        QSqlDatabase raw = QSqlDatabase::addDatabase(u"QSQLITE"_s, u"look"_s);
        raw.setDatabaseName(dir.filePath(u"b.db"_s));
        QVERIFY(raw.open());
        QSqlQuery q(raw);
        QVERIFY(q.exec(u"PRAGMA user_version"_s) && q.next());
        QCOMPARE(q.value(0).toInt(), Database::newest); // backups go by it
    }
    QSqlDatabase::removeDatabase(u"look"_s);
    GameModel model;
    const auto add = [&](const QString &id, const QString &source, const QString &name) {
        Game g;
        g.id = id;
        g.source = source;
        g.sourceId = id.section(u':', 1);
        g.name = name;
        g.installed = true;
        db.save(g);
        model.put(g);
    };
    add(u"steam:1"_s, u"steam"_s, u"Long One"_s);
    add(u"steam:2"_s, u"steam"_s, u"Short One"_s);
    add(u"steam:3"_s, u"steam"_s, u"A Mystery"_s);
    add(u"gog:9"_s, u"gog"_s, u"Short One"_s);
    QVERIFY(db.saveBeats({ { u"steam:1"_s, 90000, 100000, 0, 5, 1 }, { u"steam:2"_s, 7200, 0, 0, 3, 1 }, { u"steam:3"_s, 0, 0, 0, 0, 1 } }));
    Online online(&db, &model);
    Beats beats(&db, &model, &online);
    beats.load();
    QVERIFY(beats.any());
    QCOMPARE(beats.of(u"steam:1"_s).value(u"extras"_s).toInt(), 100000);
    QVERIFY(!beats.of(u"steam:1"_s).contains(u"all"_s));
    QVERIFY(beats.of(u"steam:3"_s).isEmpty());
    QCOMPARE(beats.of(u"gog:9"_s).value(u"story"_s).toInt(), 7200); // by the copy from Steam
    GameFilter filter;
    filter.setSourceModel(&model);
    filter.setOrder(u"length"_s);
    QCOMPARE(filter.idAt(filter.count() - 1), u"steam:3"_s); // nobody knows, so it comes last
    QCOMPARE(filter.idAt(filter.count() - 2), u"steam:1"_s);
    Collections c(&db, &model, &online);
    c.load();
    QCOMPARE(c.countFor({ { u"length"_s, u"short"_s } }), 1);
    QCOMPARE(c.countFor({ { u"length"_s, u"long"_s } }), 1);
    QCOMPARE(c.countFor({ { u"length"_s, u"huge"_s } }), 0);
    db.removeInfo(u"steam:2"_s);
    QCOMPARE(db.beats().size(), 2);
}

void TestCore::newsPosts()
{
    const auto posts = News::parse(R"j({"appnews":{"appid":1,"newsitems":[
        {"gid":"1","title":"An old  one","url":"javascript:alert(1)","contents":"x","date":100},
        {"gid":"2","title":"Version 2","url":"https://a.b/c","contents":"y","date":300,"tags":["patchnotes"]},
        {"gid":"3","title":"Hotfix 1.2","url":"","contents":"z","date":200},{"gid":"","title":"none"},{"gid":"5"}]}})j");
    QCOMPARE(posts.size(), 3);
    QCOMPARE(posts.at(0).key, u"2"_s);
    QVERIFY(posts.at(0).patch && posts.at(1).patch && !posts.at(2).patch);
    QCOMPARE(posts.at(2).title, u"An old one"_s);
    QVERIFY(posts.at(2).url.isEmpty()); // only web addresses are opened
    QVERIFY(News::parse("[]").isEmpty());
}

void TestCore::newsMarkup()
{
    const auto html = [](const QString &text) {
        QString all;
        for (const QVariant &v : News::blocks(text))
            all += v.toMap().contains(u"image"_s) ? "{"_L1 + v.toMap().value(u"image"_s).toString() + "}"_L1 : v.toMap().value(u"html"_s).toString();
        return all;
    };
    QCOMPARE(html(u"[b]Bold[/b] & <i>"_s), u"<b>Bold</b> &amp; &lt;i&gt;"_s);
    QCOMPARE(html(u"[list]\n[*]One\n[*]Two[b]x[/b]\n[/list]"_s), u"<ul><li>One</li><li>Two<b>x</b></li></ul>"_s);
    QCOMPARE(html(u"\n[p]One[/p]\n\n[h2]Two[/h2]\n\nThree\nFour\n"_s), u"<p>One</p><h3>Two</h3>Three<br>Four"_s);
    QCOMPARE(html(u"[list][*]A[list][*]B[/list][*]C[/list]"_s), u"<ul><li>A<ul><li>B</li></ul></li><li>C</li></ul>"_s);
    QCOMPARE(html(u"[list][*]A[/*][*]B[/*][/list]"_s), u"<ul><li>A</li><li>B</li></ul>"_s);
    QCOMPARE(html(u"[url=https://a.b/?x=1&y=2]go[/url]"_s), u"<a href=\"https://a.b/?x=1&amp;y=2\">go</a>"_s);
    QCOMPARE(html(u"[url=\"https://a.b/\" style=\"button\"]go[/url]"_s), u"<a href=\"https://a.b/\">go</a>"_s);
    QCOMPARE(html(u"[url]https://a.b[/url]"_s), u"<a href=\"https://a.b\">https://a.b</a>"_s);
    QCOMPARE(html(u"[url=file:///etc/passwd]go[/url]"_s), u"<span>go</span>"_s);
    QCOMPARE(html(u"[b]a[img]{STEAM_CLAN_IMAGE}/1/b.png[/img]c[/b]"_s), "<b>a</b>{"_L1 + Online::address(u"clan"_s, u"/1/b.png"_s) + "}<b>c</b>"_L1);
    QCOMPARE(html(u"[img src=\"{STEAM_CLAN_IMAGE}/1/b.png\"][/img]"_s), "{"_L1 + Online::address(u"clan"_s, u"/1/b.png"_s) + "}"_L1);
    QCOMPARE(html(u"[img]file:///home/x.png[/img]"_s), QString());
    QCOMPARE(html(u"[previewyoutube=dQw4w9WgXcQ;full][/previewyoutube]"_s), u"<a href=\"https://www.youtube.com/watch?v=dQw4w9WgXcQ\">YouTube</a>"_s);
    QCOMPARE(html(u"[Linux] works, [unknown thing] and [b]left open"_s), u"[Linux] works, [unknown thing] and <b>left open</b>"_s);
    QCOMPARE(html(u"[/b][/list]odd[*"_s), u"odd[*"_s);
    QCOMPARE(html(u"<p>Old <b>post</b></p><script>x</script>"_s), u"Old post<br>x"_s);
    QCOMPARE(News::plain(u"[img]a[/img][h2]Head[/h2][p]The first [b]words[/b] of a longer post[/p]"_s, 180), u"The first words of a longer post"_s);
    QCOMPARE(News::plain(u"[list][*]First thing here[*]Sec[b]ond[/b] thing[/list]"_s, 180), u"First thing here Second thing"_s);
    QCOMPARE(News::plain(u"one two three four five six"_s, 14), u"one two three…"_s);
}

void TestCore::downloadRules()
{
    QVERIFY(Pace::within(3, 1, 7) && Pace::within(1, 1, 7) && !Pace::within(7, 1, 7) && !Pace::within(0, 1, 7));
    QVERIFY(Pace::within(23, 22, 6) && Pace::within(0, 22, 6) && !Pace::within(6, 22, 6) && !Pace::within(12, 22, 6));
    QVERIFY(Pace::within(12, 5, 5));

    const QDateTime noon(QDate(2026, 12, 31), QTime(12, 30));
    Pace::Rules r;
    QVERIFY(Pace::work(r, u"a"_s, noon, false, {}).held.isEmpty());
    QCOMPARE(Pace::work(r, {}, noon, true, {}).held, u"paused"_s);
    r.limit = 2048;
    r.play = 512;
    QCOMPARE(Pace::work(r, {}, noon, false, {}).limit, 2048 * 1024);
    QCOMPARE(Pace::work(r, u"a"_s, noon, false, {}).limit, 512 * 1024);
    QVERIFY(Pace::work(r, u"a"_s, noon, false, {}).slowed);
    r.play = 4096; // the lower one counts
    QCOMPARE(Pace::work(r, u"a"_s, noon, false, {}).limit, 2048 * 1024);
    r.play = -1;
    QCOMPARE(Pace::work(r, u"a"_s, noon, false, {}).held, u"playing"_s);
    QVERIFY(Pace::work(r, u"a"_s, noon, false, u"playing:a"_s).held.isEmpty());
    QCOMPARE(Pace::work(r, u"b"_s, noon, false, u"playing:a"_s).held, u"playing"_s);
    r.hours = true;
    r.from = 22;
    r.to = 6;
    const auto now = Pace::work(r, {}, noon, false, {});
    QCOMPARE(now.held, u"hours"_s);
    QCOMPARE(now.begins, QDateTime(noon.date(), QTime(22, 0)).toSecsSinceEpoch());
    QVERIFY(Pace::work(r, {}, noon, false, u"hours"_s).held.isEmpty());
    r.from = 1;
    QCOMPARE(Pace::work(r, {}, noon, false, {}).begins, QDateTime(QDate(2027, 1, 1), QTime(1, 0)).toSecsSinceEpoch());
    QVERIFY(Pace::work(r, {}, noon.addSecs(-9 * 3600), false, {}).held.isEmpty());
}

void TestCore::speedLimit()
{
    QByteArray data(3 * 1024 * 1024, 'x');
    for (qsizetype i = 0; i < data.size(); i += 7)
        data[i] = char(i / 7);
    QList<QByteArray> asked;
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        QTcpSocket *s = server.nextPendingConnection();
        connect(s, &QTcpSocket::readyRead, s, [&, s] {
            asked << s->readAll();
            s->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(data.size()) + "\r\n\r\n" + data);
            s->disconnectFromHost();
        });
    });
    const QString address = u"http://127.0.0.1:%1/file?a=b"_s.arg(server.serverPort());
    Relay &relay = Relay::self();
    QNetworkAccessManager net;
    relay.fit(net);
    QCOMPARE(net.proxy().type(), QNetworkProxy::DefaultProxy); // nothing changes without a limit

    relay.setLimit(2 * 1024 * 1024);
    relay.setUsed(true);
    QVERIFY(relay.used());
    relay.fit(net);
    // Two at once share it: 6 MiB at 2 a second
    QElapsedTimer clock;
    clock.start();
    QNetworkReply *one = net.get(QNetworkRequest(QUrl(address))), *two = net.get(QNetworkRequest(QUrl(address)));
    QTest::qWait(1000);
    QVERIFY(one->bytesAvailable() > 300000 && two->bytesAvailable() > 300000);
    QTRY_VERIFY_WITH_TIMEOUT(one->isFinished() && two->isFinished(), 10000);
    QVERIFY2(clock.elapsed() > 2300 && clock.elapsed() < 4500, qPrintable(QString::number(clock.elapsed())));
    QVERIFY(one->readAll() == data && two->readAll() == data);
    // Lifting it counts at once
    clock.start();
    relay.setLimit(200 * 1024);
    QNetworkReply *three = net.get(QNetworkRequest(QUrl(address)));
    QTest::qWait(700);
    QVERIFY(!three->isFinished());
    relay.setLimit(0);
    QTRY_VERIFY_WITH_TIMEOUT(three->isFinished(), 3000);
    QVERIFY(three->readAll() == data);
    QNetworkReply *four = net.get(QNetworkRequest(QUrl(u"http://127.0.0.1:1/"_s))); // nobody there
    QTRY_VERIFY_WITH_TIMEOUT(four->isFinished(), 5000);
    QVERIFY(four->error() != QNetworkReply::NoError);

    // As a program asks: with the whole address, and the password from its environment
    QProcessEnvironment env;
    env.insert(u"no_proxy"_s, u"*"_s);
    relay.fit(env);
    QVERIFY(!env.contains(u"no_proxy"_s));
    const QUrl proxy(env.value(u"http_proxy"_s));
    QCOMPARE(env.value(u"HTTPS_PROXY"_s), proxy.toString());
    const auto ask = [&](const QByteArray &head) {
        QTcpSocket s;
        s.connectToHost(proxy.host(), quint16(proxy.port()));
        s.write(head);
        QByteArray got;
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 5000 && s.state() != QAbstractSocket::UnconnectedState && !got.contains("407")) {
            QTest::qWait(10);
            got += s.readAll();
        }
        return got + s.readAll();
    };
    asked.clear();
    QVERIFY(ask("GET " + address.toUtf8() + " HTTP/1.1\r\nHost: x\r\n\r\n").startsWith("HTTP/1.1 407"));
    QVERIFY(asked.isEmpty()); // nobody else may use it
    const QByteArray known = "Proxy-Authorization: Basic " + (proxy.userName() + u':' + proxy.password()).toUtf8().toBase64() + "\r\n";
    QVERIFY(ask("GET " + address.toUtf8() + " HTTP/1.1\r\nHost: x\r\nProxy-Connection: keep-alive\r\nConnection: keep-alive\r\n" + known + "\r\n").endsWith(data));
    QCOMPARE(asked.value(0), "GET /file?a=b HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n");
    QVERIFY(ask("nonsense\r\n" + known + "\r\n").startsWith("HTTP/1.1 400"));
    relay.setUsed(false);
    relay.fit(net);
    QCOMPARE(net.proxy().type(), QNetworkProxy::DefaultProxy);
}

void TestCore::otherSystems()
{
    QTemporaryDir dir;
    const QString store = dir.filePath(u"store/"_s), run = store + "run"_L1, own = store + "emulator"_L1, game = dir.filePath(u"game/start.sh"_s), image = dir.filePath(u"game/It.AppImage"_s);
    QVERIFY(QDir().mkpath(store) && QDir().mkpath(dir.filePath(u"game"_s)) && QDir().mkpath(dir.filePath(u"bin"_s)));
    for (const QString &f : { run, own, game, image })
        QVERIFY(QFile::copy(QFileInfo(u"/bin/sh"_s).canonicalFilePath(), f));
    const QString link = dir.filePath(u"bin/emulator"_s);
    QVERIFY(QFile::link(own, link));
    const auto fit = [&](const QStringList &command) { return Host::fit(command, run, store); };
    QCOMPARE(fit({ game, u"-x"_s }), QStringList({ run, game, u"-x"_s }));
    QCOMPARE(fit({ own, game }), QStringList({ own, game })); // made for this system, and so is what it opens
    QCOMPARE(fit({ link }), QStringList{ link });
    QCOMPARE(fit({ store + "nothing"_L1 }), QStringList{ store + "nothing"_L1 });
    QCOMPARE(fit({ u"no-such-program"_s, game }), QStringList({ u"no-such-program"_s, game }));
    QVERIFY(QFile::copy(own, store + "bash"_L1));
    QCOMPARE(fit({ store + "bash"_L1, u"-e"_s, game }), QStringList({ run, store + "bash"_L1, u"-e"_s, game }));
    QCOMPARE(fit({ store + "bash"_L1, u"-c"_s, u"true"_s }), QStringList({ store + "bash"_L1, u"-c"_s, u"true"_s }));
    QCOMPARE(Host::fit(QStringList{ game }, QString(), store), QStringList{ game }); // everywhere else

    QProcessEnvironment env;
    QCOMPARE(Host::fit(QStringList{ image }, env), QStringList{ image });
    QVERIFY(env.isEmpty());
    qputenv("PELIHALLI_RUN", run.toUtf8());
    QCOMPARE(Host::fit(QStringList{ image }, env), QStringList({ run, image }));
    QCOMPARE(env.value(u"APPIMAGE_EXTRACT_AND_RUN"_s), u"1"_s);
    qputenv("PELIHALLI_RUN", "/nothing/there");
    QCOMPARE(Host::fit(QStringList{ image }, env), QStringList{ image });
    qunsetenv("PELIHALLI_RUN");

    QCOMPARE(Host::without(u"/nix/store/a/plugins:/run/current-system/sw/lib/qt-6/plugins::/nix/store/b"_s, u"/nix/store/"_s), u"/run/current-system/sw/lib/qt-6/plugins"_s);
    // Shortcuts go on working after an update
    QCOMPARE(Host::program(), QCoreApplication::applicationFilePath());
    qputenv("PELIHALLI_PROGRAM", run.toUtf8());
    QCOMPARE(Host::file(), run);
    const QByteArray path = qgetenv("PATH");
    QVERIFY(QFile::link(run, dir.filePath(u"bin/pelihalli"_s)));
    qputenv("PATH", dir.filePath(u"bin"_s).toUtf8() + ':' + path);
    QCOMPARE(Host::program(), u"pelihalli"_s);
    qputenv("PATH", path);
    qunsetenv("PELIHALLI_PROGRAM");
    QCOMPARE(Trouble::look("NixOS cannot run dynamically linked executables intended for generic", {}).size(), 1);
}

static QStringList foundIn(const QString &folder, const QString &console)
{
    QStringList out;
    for (const Game &g : Emulators::gamesIn({ folder, console }))
        out << g.platform + u':' + g.name + u'|' + g.path.section(u'/', -1);
    out.sort();
    return out;
}

// A package as the Xbox 360 stores them: what it is, its name, and which disc of how many
static QByteArray package360(quint32 kind, const QString &name, char disc = 0, char of = 0)
{
    QByteArray d(0x1800, 0);
    d.replace(0, 4, "LIVE");
    for (int i = 0; i < 4; ++i)
        d[0x344 + i] = char(kind >> (24 - 8 * i));
    d[0x366] = disc;
    d[0x367] = of;
    for (qsizetype i = 0; i < name.size(); ++i) {
        d[0x411 + i * 2] = char(name.at(i).unicode() >> 8);
        d[0x412 + i * 2] = char(name.at(i).unicode());
    }
    return d;
}

void TestCore::xenia()
{
    QTemporaryDir dir;
    const QString roms = dir.path() + "/roms"_L1, x360 = roms + "/Xbox 360"_L1;
    const auto le = [](quint32 v) { QByteArray b; for (int i = 0; i < 4; ++i) b += char(v >> (8 * i)); return b; };
    // Unpacked, with other programs and files of its own
    write(x360 + "/Lantern Road (USA)/default.xex"_L1, "XEX2x");
    write(x360 + "/Lantern Road (USA)/extra/tool.xex"_L1, "XEX2x");
    write(x360 + "/Lantern Road (USA)/extra/data.iso"_L1, "x");
    // From a disc onto the hard disk, one from the store, an add-on, and what isn't a package at all
    const QString first(40, u'A'), second(40, u'B'), store(40, u'C'), addon(40, u'D');
    write(x360 + "/4D530001/00004000/"_L1 + first, package360(0x4000, u"Émile’s Deep Two"_s, 1, 2));
    write(x360 + "/4D530001/00004000/"_L1 + first + ".data/Data0000"_L1, package360(0x4000, u"No"_s));
    write(x360 + "/4D530001/00004000/"_L1 + second, package360(0x4000, u"Émile’s Deep Two"_s, 2, 2));
    write(x360 + "/584108A1/000D0000/"_L1 + store, package360(0xD0000, u"Paper Kites"_s));
    write(x360 + "/584108A1/00000002/"_L1 + addon, package360(2, u"More Kites"_s));
    write(x360 + "/README"_L1, QByteArray(9000, 'x'));
    write(x360 + "/Snow Atlas.zar"_L1, "x");
    // A whole disc has something else in front
    QByteArray disc(0x20600 + 0x11000, 0);
    disc.replace(0x20600 + 0x10000, 28, "MICROSOFT*XBOX*MEDIA" + le(33) + le(2048));
    disc.replace(0x20600 + 33 * 2048, 11, "Default.xex");
    write(roms + "/xbox/Whole.iso"_L1, disc);
    write(roms + "/atari/game.xex"_L1, QByteArray::fromHex("ffff0020"));

    const QStringList all{ u"xbox360:Lantern Road|default.xex"_s, u"xbox360:Paper Kites|"_s + store, u"xbox360:Snow Atlas|Snow Atlas.zar"_s, u"xbox360:Émile’s Deep Two|"_s + first, u"xbox360:Émile’s Deep Two|"_s + second };
    QCOMPARE(foundIn(x360, u"xbox360"_s), all);
    QStringList mixed = all;
    mixed << u"xbox360:Whole|Whole.iso"_s;
    mixed.sort();
    QCOMPARE(foundIn(roms, u"several"_s), mixed);
    QCOMPARE(foundIn(roms + "/xbox"_L1, u"xbox"_s), QStringList{ u"xbox360:Whole|Whole.iso"_s }); // both are often kept together
    QStringList rows;
    for (const QVariant &v : Emulators::look(roms))
        rows << v.toMap()[u"path"_s].toString().mid(roms.size()) + u'|' + v.toMap()[u"console"_s].toString() + u' ' + v.toMap()[u"count"_s].toString();
    QVERIFY2(rows.contains(u"/Xbox 360|xbox360 5"_s), qPrintable(rows.join(u", "_s)));

    // Two discs are one game with two versions
    QList<Game> discs;
    for (const Game &g : Emulators::gamesIn({ x360, u"xbox360"_s }))
        if (g.name.startsWith(u"É"_s))
            discs << g;
    std::sort(discs.begin(), discs.end(), Emulators::before);
    QCOMPARE(discs.size(), 2);
    QCOMPARE(Emulators::setOf(discs[0]), Emulators::setOf(discs[1]));
    QCOMPARE(Emulators::labels({ &discs[0], &discs[1] }), (QStringList{ u"Disc 1"_s, u"Disc 2"_s }));
    QCOMPARE(discs[0].path.section(u'/', -1), first);

    // Saves are in a folder for each profile
    const QString content = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Xenia/content"_L1;
    const auto back = qScopeGuard([&] { QDir(QFileInfo(content).path()).removeRecursively(); });
    write(content + "/0000000000000000/4D530001/00000002/addon"_L1, "x");
    QVERIFY(!Backups::sharedPlaces(u"xenia"_s, false).isEmpty() && !QFileInfo::exists(Backups::sharedPlaces(u"xenia"_s, false).first()));
    write(content + "/E03000001234ABCD/4D530001/00000001/save"_L1, "x");
    QCOMPARE(Backups::sharedPlaces(u"xenia"_s, false), QStringList{ content + "/E03000001234ABCD"_L1 });
}

void TestCore::arcade()
{
    QCOMPARE(Emulators::gameName(u"arcade"_s, u"/x/sf2.zip"_s), u"Street Fighter II: The World Warrior"_s);
    QCOMPARE(Emulators::gameName(u"arcade"_s, u"/x/005.zip"_s), u"005"_s); // the first of the list
    QCOMPARE(Emulators::gameName(u"neogeo"_s, u"/x/sonicwi2.zip"_s), u"Aero Fighters 2"_s);
    QCOMPARE(Emulators::gameName(u"arcade"_s, u"/x/tekken3.7z"_s), u"Tekken 3"_s); // from MAME's list
    QCOMPARE(Emulators::gameName(u"arcade"_s, u"/x/zzzzzz.zip"_s), u"zzzzzz"_s);
    QCOMPARE(Emulators::gameName(u"snes"_s, u"/x/sf2.zip"_s), u"sf2"_s);
    { // every line can be found
        QFile f(u":/data/arcade.txt"_s);
        QVERIFY(f.open(QIODevice::ReadOnly));
        int n = 0, bad = 0;
        for (const QByteArray &line : f.readAll().split('\n'))
            if (const qsizetype tab = line.indexOf('\t'); tab > 0 && ++n % 7 == 0)
                bad += Emulators::titled(u"arcade"_s, QString::fromUtf8(line.first(tab)) + ".zip"_L1) != QString::fromUtf8(line.mid(tab + 1)).replace(u'/', u'_') + u'.';
        QVERIFY(n > 30000);
        QCOMPARE(bad, 0);
    }

    QTemporaryDir dir;
    const QString roms = dir.path() + "/roms"_L1;
    for (const char *f : { "arcade/sf2.zip", "arcade/sf2ce.zip", "arcade/neogeo.zip", "arcade/samples/dkong.zip", "arcade/dkong.zip", "arcade/kinst.7z", "arcade/kinst/kinst.chd", "neogeo/mslug3.zip",
                           "Neo Geo CD/Sky Orchard (Japan).chd", "PC Engine/Hill.pce", "PC Engine/Moon Tide (Japan).chd", "amiga/Turtle (Disk 1).adf", "amiga/Rift (Europe).chd", "c64/Boulder Bay.d64", "dos/Harbor.zip", "naomi/18wheelr.zip" })
        write(roms + u'/' + QLatin1String(f), "x");
    write(roms + "/amiga/Turtle.m3u"_L1, "Turtle (Disk 1).adf\n");
    QCOMPARE(foundIn(roms + "/arcade"_L1, u"arcade"_s), (QStringList{ u"arcade:Donkey Kong|dkong.zip"_s, u"arcade:Killer Instinct|kinst.7z"_s, u"arcade:Street Fighter II': Champion Edition|sf2ce.zip"_s, u"arcade:Street Fighter II: The World Warrior|sf2.zip"_s }));
    const QStringList each = foundIn(roms, u"several"_s);
    for (const QString &want : { u"neogeo:Metal Slug 3|mslug3.zip"_s, u"neocd:Sky Orchard|Sky Orchard (Japan).chd"_s, u"pce:Hill|Hill.pce"_s, u"pcecd:Moon Tide|Moon Tide (Japan).chd"_s, u"amiga:Turtle|Turtle.m3u"_s,
                                 u"cd32:Rift|Rift (Europe).chd"_s, u"c64:Boulder Bay|Boulder Bay.d64"_s, u"dos:Harbor|Harbor.zip"_s, u"naomi:18 Wheeler|18wheelr.zip"_s })
        QVERIFY2(each.contains(want), qPrintable(want + u" in "_s + each.join(u", "_s)));
    QCOMPARE(each.size(), 13);
    // Names of folders that begin like another console's
    for (const auto &[folder, console] : { std::pair("Xbox 360 games", "xbox360"), std::pair("SNK - Neo Geo CD", "neocd"), std::pair("SNK - Neo Geo", "neogeo"), std::pair("NEC - PC Engine CD - TurboGrafx-CD", "pcecd"), std::pair("MAME", "arcade") }) {
        const QString at = dir.path() + "/named/"_L1 + QLatin1String(folder);
        write(at + "/thing."_L1 + Emulators::console(QLatin1String(console))->extensions.first(), "x");
        QCOMPARE(Emulators::look(at).first().toMap()[u"console"_s].toString(), QLatin1String(console));
    }

    // Sets of one game are its versions, told apart by what their titles say
    const auto rom = [](const QString &file) { Game g; g.source = u"rom"_s; g.platform = u"arcade"_s; g.path = "/x/"_L1 + file; g.name = Emulators::gameName(g.platform, file); return g; };
    const Game a = rom(u"sf2.zip"_s), b = rom(u"sf2ua.zip"_s);
    QCOMPARE(Emulators::setOf(a), Emulators::setOf(b));
    QVERIFY(Emulators::tags(a).first().startsWith("World"_L1) && Emulators::tags(b).first().startsWith("US"_L1));
    // Known by their short names there
    QCOMPARE(Achievements::romHash(u"/nowhere/sf2.zip"_s, u"arcade"_s), QString::fromLatin1(QCryptographicHash::hash("sf2", QCryptographicHash::Md5).toHex()));
    const auto boxes = Online::boxes({ u"Aero Fighters 2 _ Sonic Wings 2"_s, u"Street Fighter II_ The World Warrior (World 910522)"_s });
    QCOMPARE(Online::boxName(boxes, Emulators::titled(u"neogeo"_s, u"/x/sonicwi2.zip"_s)), u"Aero Fighters 2 _ Sonic Wings 2"_s);
    QCOMPARE(Online::boxName(boxes, Emulators::titled(u"arcade"_s, u"/x/sf2.zip"_s)), u"Street Fighter II_ The World Warrior (World 910522)"_s);

    // MAME by itself gets the name, and the folders to look in
    const auto back = qScopeGuard([&] { QSettings().clear(); QDir(QDir::homePath() + "/.mame"_L1).removeRecursively(); });
    write(QDir::homePath() + "/.mame/mame.ini"_L1, "# x\nrompath                   \"$HOME/mame/roms;/srv/my roms\"\nhashpath hash\n");
    const QString mame = dir.path() + "/mame-bin"_L1;
    write(mame, "x");
    Emulators e;
    e.setWay(u"mame"_s, mame);
    QCOMPARE(e.start(u"arcade"_s, roms + "/arcade/sf2.zip"_L1, {}).command,
             (QStringList{ mame, u"-rompath"_s, roms + "/arcade;"_L1 + roms + u';' + QDir::homePath() + "/mame/roms;/srv/my roms"_L1, u"-nowindow"_s, u"-skip_gameinfo"_s, u"sf2"_s }));
}

void TestCore::appImages()
{
    const QString apps = QDir::homePath() + "/Applications"_L1;
    QSettings().clear();
    const auto back = qScopeGuard([&] { QDir(apps).removeRecursively(); QSettings().clear(); });
    const auto put = [&](const QString &name, int daysOld, bool program = true) {
        write(apps + u'/' + name, "x");
        QFile f(apps + u'/' + name);
        QVERIFY(f.open(QIODevice::ReadWrite) && f.setFileTime(QDateTime::currentDateTime().addDays(-daysOld), QFileDevice::FileModificationTime));
        f.close();
        if (program)
            f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
    };
    const QString game = apps + "/roms/Snow.zar"_L1;
    write(game, "x");
    Emulators e;
    QVERIFY(e.missing(u"xbox360"_s).contains("Xenia"_L1));
    put(u"xenia_edge_20261201.0_linux.AppImage"_s, 20);
    put(u"Xenia/xenia_edge_20261230.0_linux.AppImage"_s, 1);
    put(u"xenia_edge_20261231.0_linux.AppImage"_s, 0, false); // not allowed to run
    put(u"Edenrock-notes.AppImage"_s, 0); // not Eden
    QTRY_COMPARE_WITH_TIMEOUT(e.start(u"xbox360"_s, game, {}).command, (QStringList{ apps + "/Xenia/xenia_edge_20261230.0_linux.AppImage"_L1, u"--fullscreen=true"_s, game }), 5000);
    QVERIFY(!e.start(u"switch"_s, game, {}).error.isEmpty());
    // One that was chosen counts until it's gone; then the newest does
    const QString old = apps + "/xenia_edge_20261201.0_linux.AppImage"_L1;
    e.setWay(u"xenia"_s, old);
    QCOMPARE(e.start(u"xbox360"_s, game, {}).command.first(), old);
    QVERIFY(QFile::remove(old));
    QCOMPARE(e.start(u"xbox360"_s, game, {}).command.first(), apps + "/Xenia/xenia_edge_20261230.0_linux.AppImage"_L1);
    for (const QVariant &v : e.list())
        if (v.toMap()[u"id"_s] == u"xenia"_s) {
            QCOMPARE(v.toMap()[u"way"_s].toString(), u"appimage"_s);
            QCOMPARE(v.toMap()[u"consoles"_s].toString(), u"Xbox 360"_s);
        }
}

static QByteArray contents(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void TestCore::retroSettings()
{
    const QString cfg = u"audio = \"x\"\nstdin_cmd_enable = \"true\"\nrewind_enable = \"true\"\nstate_slot = \"14\"\nsavestate_auto_index = \"false\"\nlast = \"$1 \\\\ y\"\n"_s;
    const QHash<QString, QString> ours{ { u"stdin_cmd_enable"_s, u"true"_s }, { u"rewind_enable"_s, u"true"_s }, { u"state_slot"_s, QString() }, { u"savestate_auto_index"_s, u"true"_s }, { u"nowhere"_s, u"1"_s } };
    const QHash<QString, QString> before{ { u"stdin_cmd_enable"_s, u"false"_s }, { u"state_slot"_s, u"2"_s }, { u"savestate_auto_index"_s, u"false"_s } };
    // What had no line loses it, the slot goes back whatever it is, and what was changed meanwhile stays
    QCOMPARE(States::restored(cfg, ours, before), u"audio = \"x\"\nstdin_cmd_enable = \"false\"\nstate_slot = \"2\"\nsavestate_auto_index = \"false\"\nlast = \"$1 \\\\ y\"\n"_s);
}

void TestCore::retroStates()
{
    QSettings().clear();
    QTemporaryDir dir;
    const QString config = dir.path() + "/retroarch"_L1, folder = dir.path() + "/states"_L1, game = dir.path() + "/roms/Kite (USA).sfc"_L1, cfg = config + "/retroarch.cfg"_L1;
    const QByteArray own = "video = \"gl\"\nstate_slot = \"3\"\nsavestate_auto_index = \"false\"\n";
    write(cfg, own);
    for (const char *f : { "Snes9x/Kite (USA).state", "Snes9x/Kite (USA).state4", "Snes9x/Kite (USA).state4.png", "Snes9x/Kite (USA).state.auto", "Snes9x/Kite.state9", "bsnes/Kite (USA).state7" })
        write(folder + u'/' + QLatin1String(f), "x");
    const States::Retro retro{ config, folder, false, u"Snes9x"_s };
    States s;
    QVERIFY(!s.of(u"a"_s)[u"works"_s].toBool());
    QCOMPARE(s.prepare(u"a"_s, u"tok"_s, u"snes"_s, game, retro), QStringList{ "--appendconfig="_L1 + config + "/pelihalli.cfg"_L1 });
    const QString extra = contents(config + "/pelihalli.cfg"_L1);
    for (const char *line : { "stdin_cmd_enable = \"true\"", "savestate_auto_index = \"true\"", "rewind_enable = \"true\"", "rewind_granularity = \"3\"" })
        QVERIFY2(extra.contains(QLatin1String(line)), line);
    QCOMPARE(contents(cfg), own); // only RetroArch itself writes there while it's on

    const auto slots_ = [&s] { QList<int> out; for (const QVariant &v : s.of(u"a"_s)[u"states"_s].toList()) out << v.toMap()[u"slot"_s].toInt(); std::sort(out.begin(), out.end()); return out; };
    QCOMPARE(slots_(), (QList<int>{ 0, 4 }));
    for (const QVariant &v : s.of(u"a"_s)[u"states"_s].toList())
        QCOMPARE(v.toMap()[u"picture"_s].toString().isEmpty(), v.toMap()[u"slot"_s].toInt() != 4);

    // A stand-in for RetroArch: writes down what it's told, and a state when it's told to
    const QString told = dir.path() + "/told"_L1;
    QProcess p;
    p.setStandardInputFile(s.input(u"a"_s));
    p.start(u"/bin/sh"_s, { u"-c"_s, u"while read -r l; do echo \"$l\" >> \"$0\"; [ \"$l\" = SAVE_STATE ] && echo new > \"$1\"; done"_s, told, folder + "/Snes9x/Kite (USA).state5"_L1 });
    QVERIFY(p.waitForStarted());
    QSignalSpy failed(&s, &States::failed);
    s.save(u"a"_s);
    QTRY_COMPARE(slots_(), (QList<int>{ 0, 4, 5 }));
    s.load(u"a"_s, 4);
    QTRY_VERIFY(contents(told).contains("LOAD_STATE_SLOT 4\n"));
    s.rewind(u"a"_s, 1);
    QTest::qWait(1400); // a third of the time it goes back by, after the wait
    const qsizetype steps = contents(told).count("REWIND\n");
    QVERIFY2(steps > 15 && steps <= 43, qPrintable(QString::number(steps)));
    s.fastForward(u"a"_s);
    QTRY_VERIFY(contents(told).endsWith("FAST_FORWARD\n"));
    QCOMPARE(failed.size(), 0);

    // Pelihalli was closed in between
    {
        States later;
        later.resume(u"a"_s, u"tok"_s);
        QVERIFY(later.of(u"a"_s)[u"works"_s].toBool() && later.of(u"a"_s)[u"rewinds"_s].toBool());
        later.load(u"a"_s, 0);
        QTRY_VERIFY(contents(told).endsWith("LOAD_STATE_SLOT 0\n"));
        later.resume(u"b"_s, u"none"_s);
        QVERIFY(!later.of(u"b"_s)[u"works"_s].toBool());
    }
    // A save that doesn't come is said
    p.kill();
    p.waitForFinished();
    s.save(u"a"_s);
    QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 12000);

    // It closes, and has written everything down
    write(cfg, "video = \"vulkan\"\nstate_slot = \"5\"\nsavestate_auto_index = \"true\"\nstdin_cmd_enable = \"true\"\nrewind_enable = \"true\"\nrewind_granularity = \"3\"\n");
    const QString pipe = s.input(u"a"_s);
    s.follow({ u"a"_s });
    QVERIFY(QFileInfo::exists(pipe));
    s.follow({});
    QVERIFY(!QFileInfo::exists(pipe) && s.input(u"a"_s).isEmpty());
    QCOMPARE(contents(cfg), QByteArray("video = \"vulkan\"\nstate_slot = \"3\"\nsavestate_auto_index = \"false\"\n"));
    QVERIFY(!QFileInfo::exists(config + "/pelihalli-before.json"_L1) && !QFileInfo::exists(config + "/pelihalli.cfg"_L1));

    // Rewinding is for the light ones, or as the user has it
    s.prepare(u"n"_s, u"t2"_s, u"n64"_s, game, retro);
    QVERIFY(!s.of(u"n"_s)[u"rewinds"_s].toBool() && !contents(config + "/pelihalli.cfg"_L1).contains("rewind"));
    s.follow({});
    write(cfg, "rewind_enable = \"true\"\nrewind_granularity = \"2\"\n");
    s.prepare(u"n"_s, u"t3"_s, u"n64"_s, game, retro);
    QVERIFY(s.of(u"n"_s)[u"rewinds"_s].toBool() && !contents(config + "/pelihalli.cfg"_L1).contains("rewind"));
    s.follow({});
    s.setOn(false);
    QVERIFY(s.prepare(u"n"_s, u"t4"_s, u"n64"_s, game, retro).isEmpty());
    QSettings().clear();
}

void TestCore::setups()
{
    QTemporaryDir dir;
    const auto process = [&](int pid, int parent, const QByteArray &line, const QByteArray &env) {
        const QString at = dir.path() + u"/proc/%1"_s.arg(pid);
        write(at + "/cmdline"_L1, line);
        write(at + "/environ"_L1, env);
        write(at + "/stat"_L1, QByteArray::number(pid) + " (x) S " + QByteArray::number(parent) + " 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 1 1 1");
        write(at + "/status"_L1, "Name:\tx\nPPid:\t" + QByteArray::number(parent) + "\n");
    };
    const QString proc = dir.path() + "/proc"_L1, tools = dir.path() + "/common/"_L1;
    write(tools + "Proton - Experimental/version"_L1, "1767000000 experimental-10.0-20261229\n");
    write(tools + "GE-Proton10-30/version"_L1, "1767000000 GE-Proton10-30\n");
    process(10, 1, QByteArray("gamescope\0-w\0001280\0-h\000720\0-F\0fsr\0--\0wine\0", 45), "A=1");
    process(11, 10, "game.exe", QByteArray("STEAM_COMPAT_TOOL_PATHS=" + tools.toUtf8() + "Proton - Experimental:/x/SteamLinuxRuntime_sniper") + '\0' + "LD_PRELOAD=:libgamemodeauto.so.0" + '\0' + "MANGOHUD_CONFIG=output_folder=/tmp,fps_limit=60" + '\0'
                            + "PROTON_LOG=1" + '\0' + "PROTON_USE_WINED3D=1" + '\0' + "DXVK_STATE_CACHE_PATH=/x" + '\0' + "WINEFSYNC=1" + '\0');
    const QVariantMap a = Reports::setupOf({ u"t"_s, 0, 0, { 11 }, {}, QSize(2560, 1440) }, proc);
    QCOMPARE(a[u"by"_s].toString(), u"Proton - Experimental (10.0-20261229)"_s);
    QCOMPARE(a[u"with"_s].toStringList(), (QStringList{ u"GameMode"_s, u"Gamescope 1280 × 720 FSR"_s, u"Limit of 60 fps"_s, u"PROTON_USE_WINED3D=1"_s, u"Screen at 2560 × 1440"_s }));
    process(12, 1, "game", "PROTONPATH=" + tools.toUtf8() + "GE-Proton10-30/");
    QCOMPARE(Reports::setupOf({ u"t"_s, 0, 0, { 12 } }, proc)[u"by"_s].toString(), u"GE-Proton10-30"_s);
    process(13, 1, "game", "STEAM_COMPAT_TOOL_PATHS=/x/SteamLinuxRuntime_sniper");
    QCOMPARE(Reports::setupOf({ u"t"_s, 0, 0, { 13 } }, proc)[u"by"_s].toString(), QString());
    QCOMPARE(Reports::setupOf({ u"t"_s, 0, 0, { 13 }, u"RetroArch · Snes9x"_s }, proc)[u"by"_s].toString(), u"RetroArch · Snes9x"_s);
    QVERIFY(Reports::setupOf({ u"t"_s, 0, 0, { 99 } }, proc).isEmpty());
}

void TestCore::setupsCompared()
{
    const auto report = [](const QString &by, const QStringList &with, int seconds, int fps, int low) {
        return QVariant(QVariantMap{ { u"setup"_s, QVariantMap{ { u"by"_s, by }, { u"with"_s, with } } }, { u"seconds"_s, seconds }, { u"fps"_s, fps }, { u"low"_s, low }, { u"gpuTemp"_s, 70 } });
    };
    const QString screen = u"Screen"_s;
    QVariantMap c = Reports::compared({ report(u"A"_s, { screen }, 3000, 50, 30), report(u"B"_s, { u"GameMode"_s, screen }, 1000, 70, 30), report(u"A"_s, { screen }, 1000, 90, 30),
                                        QVariantMap{ { u"fps"_s, 300 }, { u"seconds"_s, 10 } }, QVariantMap{ { u"setup"_s, QVariantMap{ { u"by"_s, u"C"_s } } }, { u"seconds"_s, 10 } } });
    QCOMPARE(c[u"verdict"_s].toString(), u"best"_s);
    QCOMPARE(c[u"common"_s].toStringList(), QStringList{ screen });
    QVariantList s = c[u"setups"_s].toList();
    QCOMPARE(s.size(), 2);
    QCOMPARE(s[0].toMap()[u"by"_s].toString(), u"B"_s);
    QCOMPARE(s[0].toMap()[u"with"_s].toStringList(), QStringList{ u"GameMode"_s });
    QCOMPARE(s[1].toMap()[u"fps"_s].toInt(), 60); // the long session counts three times as much
    QCOMPARE(s[1].toMap()[u"sessions"_s].toInt(), 2);
    // All at the screen's rate: the slow moments tell
    c = Reports::compared({ report(u"A"_s, {}, 100, 60, 40), report(u"B"_s, {}, 100, 59, 55) });
    QCOMPARE(c[u"setups"_s].toList()[0].toMap()[u"by"_s].toString(), u"B"_s);
    QCOMPARE(c[u"verdict"_s].toString(), u"best"_s);
    c = Reports::compared({ report(u"A"_s, {}, 100, 60, 54), report(u"B"_s, {}, 100, 59, 55) });
    QCOMPARE(c[u"verdict"_s].toString(), u"same"_s);
    QVERIFY(Reports::compared({ report(u"A"_s, { screen }, 1, 1, 1) })[u"verdict"_s].toString().isEmpty());
    QVERIFY(Reports::compared({})[u"setups"_s].toList().isEmpty());
}

void TestCore::padLayout()
{
    PadState s;
    s.set(PadState::A);
    s.axes[PadState::LeftTrigger] = 0.3f;
    s.axes[PadState::LeftX] = 0.5f;
    // As it is
    PadLayout l;
    QVERIFY(l.isPlain());
    QVERIFY(l.apply(s).pad == s && l.apply(s).keys.isEmpty());
    // Other buttons, a trigger as one and one as a trigger
    l = PadLayout::parse({ { u"on"_s, true }, { u"buttons"_s, QVariantMap{ { u"a"_s, u"righttrigger"_s }, { u"lefttrigger"_s, u"b"_s }, { u"b"_s, u"b"_s }, { u"x"_s, u"key:nonsense"_s }, { u"nothing"_s, u"a"_s } } } });
    QCOMPARE(l.buttons.size(), 2);
    PadLayout::Out o = l.apply(s);
    QVERIFY(!o.pad.has(PadState::A) && !o.pad.has(PadState::B));
    QCOMPARE(o.pad.axes[PadState::RightTrigger], 1.f);
    QCOMPARE(o.pad.axes[PadState::LeftTrigger], 0.f);
    s.axes[PadState::LeftTrigger] = 0.9f;
    QVERIFY(l.apply(s).pad.has(PadState::B));
    // There and back
    QCOMPARE(PadLayout::parse(l.toMap()).toMap(), l.toMap());
    QCOMPARE(PadLayout::parse(QJsonDocument::fromJson(QJsonDocument(QJsonObject::fromVariantMap(l.toMap())).toJson()).object().toVariantMap()).toMap(), l.toMap());

    // Around the middle nothing counts, and the edge is still the edge
    l = {};
    l.left.dead = 20;
    s = {};
    s.axes[PadState::LeftX] = 0.15f;
    s.axes[PadState::LeftY] = 0.1f;
    QCOMPARE(l.apply(s).pad.axes[PadState::LeftX], 0.f);
    s.axes[PadState::LeftY] = 0;
    s.axes[PadState::LeftX] = 0.6f;
    QVERIFY(std::abs(l.apply(s).pad.axes[PadState::LeftX] - 0.5f) < 0.001f);
    s.axes[PadState::LeftX] = -1;
    QVERIFY(std::abs(l.apply(s).pad.axes[PadState::LeftX] + 1) < 0.001f);

    l = PadLayout::preset(u"mouse"_s);
    QCOMPARE(PadLayout::parse(l.toMap()).toMap(), l.toMap()); // all of it is known
    s = {};
    s.axes[PadState::LeftY] = -1; // up
    s.axes[PadState::RightX] = 1;
    s.axes[PadState::RightTrigger] = 1;
    s.set(PadState::RightShoulder);
    o = l.apply(s);
    QCOMPARE(o.keys, (QSet<int>{ KEY_W, BTN_LEFT }));
    QCOMPARE(o.mouseX, 1.f);
    QCOMPARE(o.wheel, 1);
    QVERIFY(o.pad == PadState());
    for (const QString &name : { u"swapped"_s, u"arrows"_s })
        QCOMPARE(PadLayout::parse(PadLayout::preset(name).toMap()).toMap(), PadLayout::preset(name).toMap());
    QSet<int> codes;
    for (const PadLayout::Key &k : PadLayout::keys())
        codes << k.code;
    QCOMPARE(codes.size(), PadLayout::keys().size());
    QCOMPARE(PadLayout::codeOf(u"key:f12"_s), KEY_F12);
}

// The devices are sockets here: what's written to one end is what the other would see
class FakeRemapper : public Remapper
{
public:
    QHash<QString, int> real; // the test's ends
    QList<int> pads, taken;
    int keys = -1;
    ~FakeRemapper() override { end(); }
    static std::pair<int, int> pair() { int fd[2]; if (::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0, fd) != 0) return { -1, -1 }; return { fd[0], fd[1] }; }
    int openSource(const QString &path) override { const auto [a, b] = pair(); real[path] = a; return b; }
    int makePad(int, int) override { const auto [a, b] = pair(); pads << a; return b; }
    int makeKeys() override { const auto [a, b] = pair(); keys = a; return b; }
    bool take(int, bool on) override { const QMutexLocker l(&lock); taken << on; return true; }
    QMutex lock;
    static void send(int fd, const QList<std::array<int, 3>> &events)
    {
        QList<input_event> out;
        for (const auto &[type, code, value] : events) {
            input_event e{};
            e.type = type; e.code = code; e.value = value;
            out << e;
        }
        input_event end{};
        out << end;
        QVERIFY(::write(fd, out.constData(), out.size() * sizeof(input_event)) > 0);
    }
    // Everything that came, as "type:code=value"
    static QStringList got(int fd)
    {
        QStringList out;
        input_event e[64];
        for (ssize_t n; (n = ::read(fd, e, sizeof e)) > 0;)
            for (size_t i = 0; i < n / sizeof(input_event); ++i)
                if (e[i].type != EV_SYN)
                    out << u"%1:%2=%3"_s.arg(e[i].type).arg(e[i].code).arg(e[i].value);
        return out;
    }
};

static QString told(int type, int code, int value) { return u"%1:%2=%3"_s.arg(type).arg(code).arg(value); }

void TestCore::remapper()
{
    // A DualShock 4, as the kernel and SDL have it
    Remapper::Source ds4{ u"/dev/input/event7"_s, {}, { { ABS_X, { 0, 255 } }, { ABS_Y, { 0, 255 } }, { ABS_RX, { 0, 255 } }, { ABS_RY, { 0, 255 } }, { ABS_Z, { 0, 255 } }, { ABS_RZ, { 0, 255 } }, { ABS_HAT0X, { -1, 1 } }, { ABS_HAT0Y, { -1, 1 } } }, 0x054c, 0x09cc };
    for (const auto &[code, button] : { std::pair(BTN_SOUTH, int(PadState::A)), std::pair(BTN_EAST, int(PadState::B)), std::pair(BTN_SELECT, int(PadState::Back)) })
        ds4.binds << Remapper::Bind{ EV_KEY, code, 0, 1, button };
    ds4.binds << Remapper::Bind{ EV_ABS, ABS_HAT0Y, 0, -1, PadState::Up } << Remapper::Bind{ EV_ABS, ABS_HAT0Y, 0, 1, PadState::Down }
              << Remapper::Bind{ EV_ABS, ABS_X, -1, 1, -1, PadState::LeftX, -1, 1 } << Remapper::Bind{ EV_ABS, ABS_RX, -1, 1, -1, PadState::RightX, -1, 1 } << Remapper::Bind{ EV_ABS, ABS_Z, -1, 1, -1, PadState::LeftTrigger, 0, 1 };
    PadLayout swap = PadLayout::preset(u"swapped"_s);
    FakeRemapper r;
    QSignalSpy special(&r, &Remapper::special);
    QVERIFY(r.begin(swap, { ds4 }));
    QCOMPARE(r.pads.size(), 1);
    const int in = r.real[ds4.path], out = r.pads[0];
    const auto after = [](int fd, int count) { QStringList all; QElapsedTimer t; t.start(); while (all.size() < count && t.elapsed() < 2000) { all += FakeRemapper::got(fd); QTest::qWait(2); } QTest::qWait(40); return all + FakeRemapper::got(fd); };

    // The press that started the game isn't for it
    FakeRemapper::send(in, { { EV_KEY, BTN_SOUTH, 1 } });
    QTest::qWait(30);
    FakeRemapper::send(in, { { EV_KEY, BTN_SOUTH, 0 } });
    QCOMPARE(after(out, 0), QStringList());
    FakeRemapper::send(in, { { EV_KEY, BTN_SOUTH, 1 }, { EV_ABS, ABS_HAT0Y, -1 } });
    QCOMPARE(after(out, 2), (QStringList{ told(EV_KEY, BTN_EAST, 1), told(EV_ABS, ABS_HAT0Y, -1) }));
    FakeRemapper::send(in, { { EV_KEY, BTN_SOUTH, 0 }, { EV_ABS, ABS_HAT0Y, 0 }, { EV_ABS, ABS_X, 255 }, { EV_ABS, ABS_Z, 255 } });
    QCOMPARE(after(out, 4), (QStringList{ told(EV_KEY, BTN_EAST, 0), told(EV_ABS, ABS_HAT0Y, 0), told(EV_ABS, ABS_X, 32767), told(EV_ABS, ABS_Z, 255) }));
    FakeRemapper::send(in, { { EV_ABS, ABS_X, 0 }, { EV_ABS, ABS_Z, 0 }, { EV_KEY, BTN_SELECT, 1 } });
    QCOMPARE(after(out, 3), (QStringList{ told(EV_KEY, BTN_SELECT, 1), told(EV_ABS, ABS_X, -32767), told(EV_ABS, ABS_Z, 0) }));
    QTRY_COMPARE(special.size(), 1); // opens the overlay when it's held

    // Paused: everything is let go, and the controller too. What's pressed meanwhile isn't for the game, until all is let go once.
    r.pause(true);
    QCOMPARE(r.taken, (QList<int>{ 1, 0 }));
    QCOMPARE(after(out, 2), (QStringList{ told(EV_KEY, BTN_SELECT, 0), told(EV_ABS, ABS_X, 0) }));
    FakeRemapper::send(in, { { EV_KEY, BTN_SELECT, 0 }, { EV_ABS, ABS_X, 128 }, { EV_KEY, BTN_EAST, 1 } });
    r.pause(false);
    QCOMPARE(after(out, 0), QStringList());
    FakeRemapper::send(in, { { EV_KEY, BTN_EAST, 0 } });
    QTest::qWait(30);
    after(out, 0);
    FakeRemapper::send(in, { { EV_KEY, BTN_EAST, 1 } });
    QCOMPARE(after(out, 1), (QStringList{ told(EV_KEY, BTN_SOUTH, 1) }));
    FakeRemapper::send(in, { { EV_KEY, BTN_EAST, 0 } });
    after(out, 1);

    // Another layout in the middle of the game: a key, and the mouse goes on by itself
    PadLayout keys = PadLayout::preset(u"mouse"_s);
    r.change(keys);
    FakeRemapper::send(in, { { EV_KEY, BTN_SOUTH, 1 }, { EV_ABS, ABS_RX, 255 } });
    QTest::qWait(300);
    const QStringList moved = FakeRemapper::got(r.keys);
    QCOMPARE(moved.value(0), told(EV_KEY, KEY_SPACE, 1));
    int way = 0;
    for (const QString &m : moved)
        if (m.startsWith(u"%1:%2="_s.arg(EV_REL).arg(REL_X)))
            way += m.section(u'=', 1).toInt();
    QVERIFY2(way > 200 && way < 1100, qPrintable(QString::number(way))); // 1900 pixels a second
    // Unplugged: nothing stays held, and the game's controller is still there when it's back
    ::close(in);
    r.setSources({});
    QVERIFY(after(r.keys, 0).contains(told(EV_KEY, KEY_SPACE, 0)));
    ds4.path = u"/dev/input/event9"_s;
    r.change(swap);
    r.setSources({ ds4 });
    QTRY_VERIFY(r.real.contains(ds4.path));
    QCOMPARE(r.pads.size(), 1);
    after(out, 0);
    QTest::qWait(150); // it's resting
    FakeRemapper::send(r.real[ds4.path], { { EV_KEY, BTN_SOUTH, 1 } });
    QCOMPARE(after(out, 1), (QStringList{ told(EV_KEY, BTN_EAST, 1) }));
    r.end();
    QVERIFY(!r.isOn());
}

void TestCore::layouts()
{
    struct Maker : PadMaker {
        QStringList done;
        QStringList beginLayout(const PadLayout &l) override { done << u"begin"_s + QString::number(l.buttons.size()); return { u"0x054c/0x09cc"_s }; }
        void changeLayout(const PadLayout &l) override { done << u"change"_s + QString::number(l.buttons.size()); }
        void endLayout() override { done << u"end"_s; }
    } maker;
    QFile::remove(Layouts::file());
    Game own, steam, rom;
    own.id = u"own:1"_s; own.source = u"own"_s;
    steam.id = u"steam:1"_s; steam.source = u"steam"_s;
    rom.id = u"rom:1"_s; rom.source = u"rom"_s; rom.platform = u"snes"_s;
    QVERIFY(Layouts::covers(own) && !Layouts::covers(steam) && !Layouts::covers(rom));
    {
        Layouts l;
        l.set(own.id, Layouts::preset(u"swapped"_s));
        l.set(u"own:2"_s, Layouts::preset(u""_s));
        l.set(u"own:3"_s, { { u"on"_s, false } });
    }
    Layouts l;
    QCOMPARE(l.of(own.id)[u"buttons"_s].toMap().size(), 4);
    QVERIFY(!l.of(u"own:3"_s)[u"on"_s].toBool());
    QVERIFY(Layouts::command().contains("70-pelihalli.rules"_L1));
    QProcessEnvironment env;
    env.insert(u"SDL_GAMECONTROLLER_IGNORE_DEVICES"_s, u"0x1/0x2"_s);
    l.begin(own, env); // nobody makes controllers in the tests
    QCOMPARE(env.value(u"SDL_GAMECONTROLLER_IGNORE_DEVICES"_s), u"0x1/0x2"_s);
    Layouts::maker = &maker;
    const auto back = qScopeGuard([] { Layouts::maker = nullptr; QFile::remove(Layouts::file()); });
    l.begin(steam, env);
    QVERIFY(maker.done.isEmpty());
    if (!l.allowed()) {
        QSignalSpy failed(&l, &Layouts::failed);
        l.begin(own, env);
        QCOMPARE(failed.size(), 1);
        QVERIFY(maker.done.isEmpty());
        return;
    }
    l.begin(own, env);
    QCOMPARE(env.value(u"SDL_GAMECONTROLLER_IGNORE_DEVICES"_s), u"0x1/0x2,0x054c/0x09cc"_s);
    l.follow({ own });
    l.set(own.id, Layouts::preset(u"mouse"_s));
    l.follow({});
    l.follow({ steam, own });
    l.follow({});
    QCOMPARE(maker.done.first(), u"begin4"_s);
    QCOMPARE(maker.done.size(), 5);
}
#endif

QTEST_MAIN(TestCore)
#include "tst_core.moc"
