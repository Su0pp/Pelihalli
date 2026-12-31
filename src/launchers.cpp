#include "launchers.h"
#include "library.h"
#include "stores.h"
#include "relay.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QSslConfiguration>
#include <QXmlStreamReader>

#include <csignal>

using namespace Qt::StringLiterals;

namespace {

struct Launcher
{
    QString id, name;
    QStringList programs; // below drive_c, the best first
    QString installer, file;
    QStringList arguments;
    QHash<QString, QString> env;
};

const QList<Launcher> &all()
{
    static const QList<Launcher> list{
        { u"ea"_s, u"EA app"_s,
          { u"Program Files/Electronic Arts/EA Desktop/EA Desktop/EALauncher.exe"_s, u"Program Files/Electronic Arts/EA Desktop/EA Desktop/EADesktop.exe"_s },
          u"https://origin-a.akamaihd.net/EA-Desktop-Client-Download/installer-releases/EAappInstaller.exe"_s, u"EAappInstaller.exe"_s,
          { u"EAX_LAUNCH_CLIENT=0"_s, u"IGNORE_INSTALLED=1"_s }, {} },
        { u"ubisoft"_s, u"Ubisoft Connect"_s,
          { u"Program Files (x86)/Ubisoft/Ubisoft Game Launcher/UbisoftConnect.exe"_s, u"Program Files/Ubisoft/Ubisoft Game Launcher/UbisoftConnect.exe"_s },
          u"https://static3.cdn.ubi.com/orbit/launcher_installer/UbisoftConnectInstaller.exe"_s, u"UbisoftConnectInstaller.exe"_s, { u"/S"_s }, {} },
        { u"battlenet"_s, u"Battle.net"_s,
          { u"Program Files (x86)/Battle.net/Battle.net.exe"_s, u"Program Files/Battle.net/Battle.net.exe"_s },
          u"https://downloader.battle.net/download/getInstaller?os=win&installer=Battle.net-Setup.exe"_s, u"Battle.net-Setup.exe"_s,
          { u"--installpath=C:\\Program Files (x86)\\Battle.net"_s, u"--lang=enUS"_s },
          { { u"WINE_SIMULATE_WRITECOPY"_s, u"1"_s } } },
    };
    return list;
}

const Launcher *find(const QString &id)
{
    for (const Launcher &l : all())
        if (l.id == id)
            return &l;
    return nullptr;
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// ---- Wine's registry files: only sections with a value that says where something is installed

struct Section { QString key; QHash<QString, QString> values; }; // both in lower case but the values

QString unescaped(QStringView s)
{
    QString out;
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (s[i] != u'\\' || i + 1 == s.size()) {
            out += s[i];
            continue;
        }
        const QChar c = s[++i];
        if (c == u'x') { // up to four digits
            qsizetype n = 0;
            while (n < 4 && i + 1 + n < s.size() && isxdigit(s[i + 1 + n].toLatin1()))
                ++n;
            out += QChar(char16_t(s.mid(i + 1, n).toUInt(nullptr, 16)));
            i += n;
        } else {
            out += c == u'n' ? QChar(u'\n') : c == u't' ? QChar(u'\t') : c == u'r' ? QChar(u'\r') : c;
        }
    }
    return out;
}

QList<Section> registry(const QString &prefix)
{
    static const QRegularExpression value(u"^\"((?:\\\\.|[^\"\\\\])+)\"=(?:str\\(\\d+\\):)?\"(.*)\"$"_s);
    QList<Section> out;
    QFile f(prefix + "/system.reg"_L1);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    Section now;
    auto keep = [&] {
        for (const QString &v : { u"installdir"_s, u"install dir"_s, u"installlocation"_s })
            if (now.values.contains(v)) {
                out << now;
                break;
            }
    };
    while (!f.atEnd()) {
        const QByteArray line = f.readLine();
        if (line.startsWith('[')) {
            keep();
            now = { unescaped(QString::fromUtf8(line.mid(1, line.lastIndexOf(']') - 1))).toLower(), {} };
        } else if (line.startsWith("\"Install") || line.startsWith("\"install") || line.startsWith("\"INSTALL")) {
            if (const auto m = value.match(QString::fromUtf8(line).trimmed()); m.hasMatch())
                now.values.insert(unescaped(m.capturedView(1)).toLower(), unescaped(m.capturedView(2)));
        }
    }
    keep();
    return out;
}

// ---- Protocol Buffers, as far as these files need: numbers and bytes

struct Field { int number = 0; quint64 value = 0; QByteArray bytes; };

QList<Field> fields(const QByteArray &data, bool *ok = nullptr)
{
    QList<Field> out;
    qsizetype at = 0;
    bool good = true;
    auto varint = [&] {
        quint64 v = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            if (at >= data.size())
                break;
            const quint8 b = quint8(data[at++]);
            v |= quint64(b & 0x7f) << shift;
            if (!(b & 0x80))
                return v;
        }
        good = false;
        return quint64(0);
    };
    while (good && at < data.size()) {
        const quint64 tag = varint();
        Field f{ int(tag >> 3), 0, {} };
        const int type = int(tag & 7);
        if (!good || f.number == 0) {
            good = false;
            break;
        }
        if (type == 0) {
            f.value = varint();
        } else {
            const quint64 size = type == 1 ? 8 : type == 5 ? 4 : type == 2 ? varint() : quint64(-1);
            if (!good || size > quint64(data.size() - at)) {
                good = false;
                break;
            }
            f.bytes = data.mid(at, qsizetype(size));
            at += qsizetype(size);
        }
        if (good)
            out << f;
    }
    if (ok)
        *ok = good;
    return out;
}

Field first(const QList<Field> &list, int number)
{
    for (const Field &f : list)
        if (f.number == number)
            return f;
    return {};
}

Game made(const QString &launcher, const QString &prefix, const QString &id, const QString &name, const QString &path)
{
    Game g;
    g.id = launcher + u':' + id;
    g.source = launcher;
    g.sourceId = id;
    g.name = QString(name).remove(u'™').remove(u'®').simplified();
    g.path = path;
    g.installed = !path.isEmpty();
    g.platform = u"windows"_s;
    g.prefix = prefix;
    return g;
}

// ---- EA app: every game's folder has a description of it

QList<Game> eaGames(const QString &prefix)
{
    QStringList folders;
    for (const Section &s : registry(prefix))
        for (const QString &v : { u"install dir"_s, u"installlocation"_s, u"installdir"_s })
            if (s.values.contains(v))
                folders << Launchers::localPath(prefix, s.values.value(v));
    const QString usual = prefix + "/drive_c/Program Files/EA Games"_L1;
    for (const QString &name : QDir(usual).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        folders << usual + u'/' + name;

    QList<Game> out;
    QSet<QString> seen;
    for (const QString &folder : std::as_const(folders)) {
        const QString real = QFileInfo(folder).canonicalFilePath();
        if (real.isEmpty() || seen.contains(real))
            continue;
        seen.insert(real);
        const QByteArray data = readAll(Stores::findPath(folder, u"__Installer/installerdata.xml"_s));
        if (data.isEmpty())
            continue;
        QStringList ids;
        QString name, any, locale;
        QXmlStreamReader xml(data);
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement)
                continue;
            const QString tag = xml.name().toString().toLower();
            if (tag == "localeinfo"_L1)
                locale = xml.attributes().value("locale"_L1).toString();
            else if (tag == "contentid"_L1)
                ids << xml.readElementText().trimmed();
            else if (tag == "gametitle"_L1 || (tag == "title"_L1 && !locale.isEmpty())) {
                const QString of = tag == "title"_L1 ? locale : xml.attributes().value("locale"_L1).toString();
                const QString text = xml.readElementText(QXmlStreamReader::SkipChildElements).trimmed();
                if (any.isEmpty())
                    any = text;
                if (name.isEmpty() && of.startsWith("en"_L1))
                    name = text;
            }
        }
        ids.removeAll(QString());
        ids.removeDuplicates();
        if (ids.isEmpty())
            continue;
        Game g = made(u"ea"_s, prefix, ids.first(), !name.isEmpty() ? name : !any.isEmpty() ? any : QFileInfo(folder).fileName(), folder);
        g.version = ids.join(u','); // it's started with all of them
        out << g;
    }
    return out;
}

// ---- Ubisoft Connect: installs are in the registry, names and what you own in its cache

QString cached(const QString &prefix, const QString &what)
{
    QStringList folders{ prefix + "/drive_c/Program Files (x86)/Ubisoft/Ubisoft Game Launcher"_L1, prefix + "/drive_c/Program Files/Ubisoft/Ubisoft Game Launcher"_L1 };
    const QString users = prefix + "/drive_c/users"_L1;
    for (const QString &user : QDir(users).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        folders << users + u'/' + user + "/AppData/Local/Ubisoft Game Launcher"_L1;
    QFileInfo newest;
    for (const QString &folder : std::as_const(folders)) {
        const QFileInfo at(folder + "/cache/"_L1 + what);
        const QFileInfoList files = at.isDir() ? QDir(at.filePath()).entryInfoList(QDir::Files) : at.isFile() ? QFileInfoList{ at } : QFileInfoList();
        for (const QFileInfo &f : files)
            if (!newest.exists() || f.lastModified() > newest.lastModified())
                newest = f;
    }
    return newest.exists() ? newest.filePath() : QString();
}

QString ubisoftName(const QString &yaml)
{
    auto value = [&yaml](const QString &key, const QString &indent) {
        const QRegularExpression line(u"^"_s + indent + QRegularExpression::escape(key) + u":[ \\t]*(.+?)\\s*$"_s, QRegularExpression::MultilineOption);
        QString v = line.match(yaml).captured(1);
        if (v.size() > 1 && (v[0] == u'"' || v[0] == u'\'') && v.endsWith(v[0]))
            v = v.mid(1, v.size() - 2).replace(v[0] == u'\'' ? "''"_L1 : "\\\""_L1, v[0] == u'\'' ? "'"_L1 : "\""_L1);
        return v;
    };
    static const QStringList placeholders{ u"gamename"_s, u"l1"_s, u"l2"_s, u"thumbimage"_s, u""_s, u"ubisoft game"_s, u"name"_s };
    QString name = value(u"name"_s, u"[ \\t]{1,4}"_s);
    if (!placeholders.contains(name.toLower()))
        return name;
    // A placeholder for a text further down
    const QString text = name.isEmpty() ? QString() : value(name, u"[ \\t]+"_s);
    if (!placeholders.contains(text.toLower()))
        return text;
    const QString identifier = value(u"game_identifier"_s, u"[ \\t]+"_s);
    return placeholders.contains(identifier.toLower()) ? QString() : identifier;
}

QList<Game> ubisoftGames(const QString &prefix)
{
    struct About { QString name; bool plays = false; };
    QHash<quint64, About> known;
    for (const Field &entry : fields(readAll(cached(prefix, u"configuration/configurations"_s)))) {
        const QList<Field> parts = fields(entry.bytes);
        const QString yaml = QString::fromUtf8(first(parts, 3).bytes);
        static const QRegularExpression addOn(u"^\\s+is_(dlc|ulc):\\s*(yes|true)\\b"_s, QRegularExpression::MultilineOption);
        static const QRegularExpression elsewhere(u"^\\s+(third_party_)?steam:"_s, QRegularExpression::MultilineOption);
        const About a{ ubisoftName(yaml), yaml.contains("start_game:"_L1) && !addOn.match(yaml).hasMatch() && !elsewhere.match(yaml).hasMatch() };
        for (const int n : { 1, 2 })
            if (const quint64 id = first(parts, n).value; id && (!known.contains(id) || n == 1))
                known.insert(id, a);
    }

    QList<Game> out;
    QSet<QString> seen, names;
    static const QRegularExpression installs(u"\\\\ubisoft\\\\launcher\\\\installs\\\\(\\d+)$"_s);
    for (const Section &s : registry(prefix)) {
        const auto m = installs.match(s.key);
        const QString id = m.captured(1), folder = m.hasMatch() ? Launchers::localPath(prefix, s.values.value(u"installdir"_s)) : QString();
        if (folder.isEmpty() || !QFileInfo(folder).isDir() || QDir(folder).isEmpty() || seen.contains(id))
            continue;
        seen.insert(id);
        const QString name = known.value(id.toULongLong()).name;
        out << made(u"ubisoft"_s, prefix, id, name.isEmpty() ? QFileInfo(folder).fileName() : name, folder);
        names.insert(out.last().name.toLower());
    }

    // The list of what you own begins after a signature
    constexpr qsizetype signature = 0x108;
    bool ok = false;
    const QList<Field> owned = fields(readAll(cached(prefix, u"ownership"_s)).mid(signature), &ok);
    if (!ok)
        return out;
    for (const Field &entry : owned) {
        const quint64 id = first(fields(entry.bytes), 1).value;
        const About a = known.value(id);
        if (entry.number != 1 || !id || !a.plays || a.name.isEmpty() || seen.contains(QString::number(id)))
            continue;
        const Game g = made(u"ubisoft"_s, prefix, QString::number(id), a.name, {});
        if (names.contains(g.name.toLower())) // editions of one game
            continue;
        names.insert(g.name.toLower());
        out << g;
    }
    return out;
}

// ---- Battle.net: a small database of what its agent has installed

struct Product { QString name, code, folder; };

const QHash<QString, Product> &products()
{
    static const QHash<QString, Product> list{
        { u"s1"_s, { u"StarCraft"_s, u"S1"_s, {} } }, { u"s2"_s, { u"StarCraft II"_s, u"S2"_s, {} } },
        { u"wow"_s, { u"World of Warcraft"_s, u"WoW"_s, u"_retail_"_s } },
        { u"wow_classic"_s, { u"World of Warcraft Classic"_s, u"WoW_wow_classic"_s, u"_classic_"_s } },
        { u"wow_classic_era"_s, { u"World of Warcraft Classic Era"_s, u"WoW_wow_classic_era"_s, u"_classic_era_"_s } },
        { u"pro"_s, { u"Overwatch 2"_s, u"Pro"_s, {} } }, { u"w1"_s, { u"Warcraft: Orcs & Humans"_s, u"W1"_s, {} } },
        { u"w1r"_s, { u"Warcraft I: Remastered"_s, u"W1R"_s, {} } }, { u"w2bn"_s, { u"Warcraft II: Battle.net Edition"_s, u"W2BN"_s, {} } },
        { u"w2r"_s, { u"Warcraft II: Remastered"_s, u"W2R"_s, {} } }, { u"w3"_s, { u"Warcraft III: Reforged"_s, u"W3"_s, {} } },
        { u"gryphon"_s, { u"Warcraft Rumble"_s, u"GRY"_s, {} } }, { u"hsb"_s, { u"Hearthstone"_s, u"WTCG"_s, {} } },
        { u"hero"_s, { u"Heroes of the Storm"_s, u"Hero"_s, {} } }, { u"d3"_s, { u"Diablo III"_s, u"D3"_s, {} } },
        { u"fenris"_s, { u"Diablo IV"_s, u"Fen"_s, {} } }, { u"osi"_s, { u"Diablo II: Resurrected"_s, u"OSI"_s, {} } },
        { u"anbs"_s, { u"Diablo Immortal"_s, u"ANBS"_s, {} } }, { u"rtro"_s, { u"Blizzard Arcade Collection"_s, u"RTRO"_s, {} } },
        { u"viper"_s, { u"Call of Duty: Black Ops 4"_s, u"VIPR"_s, {} } }, { u"odin"_s, { u"Call of Duty: Modern Warfare"_s, u"ODIN"_s, {} } },
        { u"lazarus"_s, { u"Call of Duty: Modern Warfare 2 Campaign Remastered"_s, u"LAZR"_s, {} } },
        { u"zeus"_s, { u"Call of Duty: Black Ops Cold War"_s, u"ZEUS"_s, {} } }, { u"fore"_s, { u"Call of Duty: Vanguard"_s, u"FORE"_s, {} } },
        { u"auks"_s, { u"Call of Duty"_s, u"AUKS"_s, {} } }, { u"codhq"_s, { u"Call of Duty HQ"_s, u"CODHQ"_s, {} } },
        { u"pinta"_s, { u"Call of Duty: Modern Warfare III"_s, u"PNTA"_s, {} } }, { u"aris"_s, { u"DOOM: The Dark Ages"_s, u"ARIS"_s, {} } },
        { u"scorpio"_s, { u"Sea of Thieves"_s, u"SCOR"_s, {} } }, { u"arkansas"_s, { u"The Outer Worlds 2"_s, u"ARK"_s, {} } },
        { u"libra"_s, { u"Tony Hawk's Pro Skater 3 + 4"_s, u"LBRA"_s, {} } }, { u"aqua"_s, { u"Avowed"_s, u"AQUA"_s, {} } },
        { u"wlby"_s, { u"Crash Bandicoot 4: It's About Time"_s, u"WLBY"_s, {} } },
    };
    return list;
}

QList<Game> battlenetGames(const QString &prefix)
{
    QList<Game> out;
    QSet<QString> seen;
    for (const Field &entry : fields(readAll(prefix + "/drive_c/ProgramData/Battle.net/Agent/product.db"_L1))) {
        const QList<Field> install = fields(entry.bytes);
        const QString uid = QString::fromUtf8(first(install, 1).bytes), code = QString::fromUtf8(first(install, 2).bytes).toLower();
        if (entry.number != 1 || code.isEmpty() || code == "agent"_L1 || code == "bna"_L1 || seen.contains(code))
            continue;
        const QList<Field> state = fields(first(fields(first(install, 4).bytes), 1).bytes);
        if (!first(state, 1).value && !first(state, 2).value) // neither installed nor far enough to play
            continue;
        QString folder = Launchers::localPath(prefix, QString::fromUtf8(first(fields(first(install, 3).bytes), 1).bytes));
        if (folder.isEmpty() || !QFileInfo(folder).isDir())
            continue;
        const Product p = products().value(code);
        // The versions of World of Warcraft share one folder
        if (!p.folder.isEmpty() && QFileInfo(folder + u'/' + p.folder).isDir())
            folder += u'/' + p.folder;
        seen.insert(code);
        out << made(u"battlenet"_s, prefix, code, p.name.isEmpty() ? QFileInfo(folder).fileName() : p.name, folder);
    }
    return out;
}

// ---- What you own, listed earlier: [{ id, code, name, cover, hero, logo }]

QString listFile(const QString &launcher) { return Stores::dataFolder("launchers/"_L1 + launcher + ".json"_L1); }

QList<Game> withOwned(const QString &launcher, const QString &prefix, QList<Game> games)
{
    const QJsonArray list = QJsonDocument::fromJson(readAll(listFile(launcher))).array();
    QHash<QString, qsizetype> ids, names;
    for (qsizetype i = 0; i < games.size(); ++i) {
        ids.insert(games[i].sourceId, i);
        if (launcher == "ea"_L1) // a game can have several
            for (const QString &id : games[i].version.split(u','))
                ids.insert(id, i);
        names.insert(games[i].name.toLower(), i);
    }
    for (const QJsonValue &v : list) {
        const QJsonObject o = v.toObject();
        Game g = made(launcher, prefix, o.value("id"_L1).toString(), o.value("name"_L1).toString(), {});
        if (g.sourceId.isEmpty() || g.name.isEmpty())
            continue;
        g.version = o.value("code"_L1).toString();
        QJsonObject pictures;
        for (const QString &k : { u"cover"_s, u"hero"_s, u"logo"_s })
            if (const QString url = o.value(k).toString(); !url.isEmpty())
                pictures.insert(k, url);
        if (!pictures.isEmpty())
            g.details = QJsonDocument(pictures).toJson(QJsonDocument::Compact);
        const qsizetype same = ids.value(g.sourceId, ids.value(g.version, names.value(g.name.toLower(), -1)));
        if (same >= 0) { // installed, or another edition
            if (games[same].details.isEmpty())
                games[same].details = g.details;
            continue;
        }
        ids.insert(g.sourceId, games.size());
        names.insert(g.name.toLower(), games.size());
        games << g;
    }
    return games;
}

// The pass on EA's page. Firefox shows it as a table, without most of the quotes.
QString eaPass(const QString &text)
{
    static const QRegularExpression pass(u"\\baccess_token\\b\"?\\s*[:=]?\\s*\"?([\\w.~+/-]{16,}=*)"_s);
    return pass.match(text).captured(1);
}

QJsonArray battlenetOwned(const QString &text)
{
    QList<std::pair<quint32, QString>> found;
    for (const QJsonValue &v : QJsonDocument::fromJson(text.toUtf8()).object().value("gameAccounts"_L1).toArray())
        found.append({ quint32(v.toObject().value("titleId"_L1).toInteger()), v.toObject().value("localizedGameName"_L1).toString() });
    if (found.isEmpty()) { // copied from Firefox's table
        static const QRegularExpression entry(u"\\btitleId\\b\"?\\s*:?\\s*(\\d+)\\D[^\\0]*?\\blocalizedGameName\\b\"?\\s*:?\\s*\"([^\"\\n]*)\""_s);
        for (auto it = entry.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            found.append({ m.captured(1).toUInt(), m.captured(2) });
        }
    }
    QJsonArray out;
    QSet<QString> seen;
    for (const auto &[number, name] : std::as_const(found)) {
        // The number is the game's code, a letter in each byte
        QString code;
        for (int shift = 24; shift >= 0; shift -= 8)
            if (const char c = char(number >> shift & 0xff); c)
                code += QLatin1Char(c);
        static const QRegularExpression letters(u"^[A-Za-z0-9]{1,4}$"_s);
        if (!letters.match(code).hasMatch() || seen.contains(code))
            continue;
        seen.insert(code);
        QString id = code.toLower(), title = name;
        for (auto it = products().cbegin(); it != products().cend(); ++it) {
            if (it->code.compare(code, Qt::CaseInsensitive) == 0) {
                id = it.key();
                title = it->name;
                break;
            }
        }
        out << QJsonObject{ { u"id"_s, id }, { u"code"_s, code }, { u"name"_s, title } };
    }
    return out;
}

} // namespace

const QStringList &Launchers::ids()
{
    static const QStringList list{ u"ea"_s, u"ubisoft"_s, u"battlenet"_s };
    return list;
}

QString Launchers::nameOf(const QString &launcher)
{
    const Launcher *l = find(launcher);
    return l ? l->name : QString();
}

QHash<QString, QString> Launchers::environment(const QString &launcher)
{
    const Launcher *l = find(launcher);
    return l ? l->env : QHash<QString, QString>();
}

QString Launchers::localPath(const QString &prefix, const QString &windows)
{
    QString p = QString(windows).replace(u'\\', u'/');
    while (p.endsWith(u'/'))
        p.chop(1);
    if (p.size() < 3 || p[1] != u':' || p[2] != u'/')
        return {};
    const QChar drive = p[0].toLower();
    const QString root = drive == u'c' ? prefix + "/drive_c"_L1 : QFileInfo(prefix + "/dosdevices/"_L1 + drive + u':').canonicalFilePath();
    if (root.isEmpty() && drive != u'z')
        return {};
    return QDir::cleanPath(Stores::findPath(root.isEmpty() ? u"/"_s : root, p.mid(3)));
}

QString Launchers::program(const QString &launcher, const QString &prefix)
{
    const Launcher *l = find(launcher);
    if (!l || prefix.isEmpty())
        return {};
    for (const QString &p : l->programs)
        if (QFileInfo(prefix + "/drive_c/"_L1 + p).isFile())
            return prefix + "/drive_c/"_L1 + p;
    if (launcher == "ea"_L1) { // sometimes left in a folder named after its version
        const QString root = prefix + "/drive_c/Program Files/Electronic Arts/EA Desktop"_L1;
        const QStringList versions = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
        for (const QString &v : versions)
            for (const QString &name : { u"EALauncher.exe"_s, u"EADesktop.exe"_s })
                if (const QString p = root + u'/' + v + "/EA Desktop/"_L1 + name; QFileInfo(p).isFile())
                    return p;
    }
    return {};
}

QString Launchers::launcherOf(const QString &program)
{
    const QString name = QFileInfo(program).fileName().toLower();
    if (name == "ealauncher.exe"_L1 || name == "eadesktop.exe"_L1)
        return u"ea"_s;
    if (name == "ubisoftconnect.exe"_L1 || name == "upc.exe"_L1 || name == "uplay.exe"_L1)
        return u"ubisoft"_s;
    if (name == "battle.net.exe"_L1 || name == "battle.net launcher.exe"_L1)
        return u"battlenet"_s;
    return {};
}

QList<Game> Launchers::games(const QString &launcher, const QString &prefix)
{
    if (launcher == "ubisoft"_L1)
        return ubisoftGames(prefix);
    return launcher == "ea"_L1 ? withOwned(launcher, prefix, eaGames(prefix)) : launcher == "battlenet"_L1 ? withOwned(launcher, prefix, battlenetGames(prefix)) : QList<Game>();
}

QStringList Launchers::arguments(const Game &g, bool install)
{
    if (g.source == "ea"_L1)
        return { u"origin2://game/launch?offerIds=%1&autoDownload=1"_s.arg(g.version.isEmpty() ? g.sourceId : g.version) }; // offers to install it when it isn't
    if (g.source == "ubisoft"_L1)
        return { (install ? u"uplay://install/%1"_s : u"uplay://launch/%1/0"_s).arg(g.sourceId) };
    const QString code = products().value(g.sourceId).code;
    return { u"--exec=%1 %2"_s.arg(install ? u"install"_s : u"launch"_s, !code.isEmpty() ? code : !g.version.isEmpty() ? g.version : g.sourceId) };
}

// ---- Listing what you own

void Launchers::openSite(const QString &launcher)
{
    QDesktopServices::openUrl(QUrl(launcher == "ea"_L1 ? u"https://www.ea.com/"_s : u"https://account.battle.net/"_s));
}

void Launchers::openList(const QString &launcher)
{
    QDesktopServices::openUrl(QUrl(launcher == "ea"_L1 ? u"https://accounts.ea.com/connect/auth?client_id=ORIGIN_JS_SDK&response_type=token&redirect_uri=nucleus:rest&prompt=none"_s
                                                       : u"https://account.battle.net/api/games-and-subs"_s));
}

bool Launchers::takeListFromClipboard(const QString &launcher)
{
    QClipboard *clipboard = QGuiApplication::clipboard();
    if (!takeList(launcher, clipboard->text()))
        return false;
    if (launcher == "ea"_L1) // it opens the account to whoever pastes it next
        clipboard->clear();
    return true;
}

struct Launchers::Listing
{
    QString pass, next;
    QStringList offers;
    QJsonArray games;
    int pages = 0;
};

bool Launchers::takeList(const QString &launcher, const QString &text)
{
    if (m_listing.contains(launcher))
        return false;
    if (launcher == "battlenet"_L1) {
        const QJsonArray games = battlenetOwned(text);
        if (games.isEmpty())
            return false;
        keep(launcher, games);
        return true;
    }
    auto l = std::make_shared<Listing>();
    l->pass = eaPass(text);
    if (launcher != "ea"_L1 || l->pass.isEmpty())
        return false;
    m_listing.insert(launcher);
    emit changed();
    eaPage(l);
    return true;
}

// The questions are the ones Lutris asks (lutris/services/ea_app.py)
void Launchers::eaAsk(const std::shared_ptr<Listing> &l, const QString &query, const QJsonObject &variables, const std::function<void(const QJsonObject &data)> &done)
{
    const QString test = qEnvironmentVariable("PELIHALLI_LAUNCHERS_API");
    QNetworkRequest request{ QUrl(test.isEmpty() ? u"https://service-aggregation-layer.juno.ea.com/graphql"_s : test + "/graphql"_L1) };
    request.setTransferTimeout(30000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy); // the pass goes nowhere else
    request.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    request.setRawHeader("Authorization", "Bearer " + l->pass.toUtf8());
    QSslConfiguration ssl = request.sslConfiguration();
    ssl.setSslOption(QSsl::SslOptionDisableLegacyRenegotiation, false); // EA's servers still ask for it
    request.setSslConfiguration(ssl);
    QNetworkReply *reply = m_net.post(request, QJsonDocument(QJsonObject{ { u"query"_s, query }, { u"variables"_s, variables } }).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, done] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject data = QJsonDocument::fromJson(reply->readAll()).object().value("data"_L1).toObject();
        if (status == 200 && !data.isEmpty()) {
            done(data);
            return;
        }
        m_listing.remove(u"ea"_s);
        emit changed();
        emit failed(status == 401 || status == 403 ? tr("EA didn't accept that. It only lasts for a few hours, so open the page again and copy it once more.")
                    : status == 0                  ? tr("EA couldn't be reached. Try again later.")
                                                   : tr("EA didn't answer with your games (error %1). Try again later.").arg(status));
    });
}

void Launchers::eaPage(const std::shared_ptr<Listing> &l)
{
    QJsonObject variables{ { u"limit"_s, 100 } };
    if (!l->next.isEmpty())
        variables.insert(u"next"_s, l->next);
    eaAsk(l, uR"(query getEntitlements($limit: Int, $next: String) { me { ownedGameProducts(locale: "DEFAULT" entitlementEnabled: true storefronts: [EA]
        type: [DIGITAL_FULL_GAME, PACKAGED_FULL_GAME] platforms: [PC] paging: { limit: $limit, next: $next }) {
        next items { originOfferId product { baseItem { gameType } } } } } })"_s, variables, [this, l](const QJsonObject &data) {
        const QJsonObject products = data.value("me"_L1).toObject().value("ownedGameProducts"_L1).toObject();
        for (const QJsonValue &v : products.value("items"_L1).toArray())
            if (v.toObject().value("product"_L1).toObject().value("baseItem"_L1).toObject().value("gameType"_L1).toString() == "BASE_GAME"_L1)
                if (const QString offer = v.toObject().value("originOfferId"_L1).toString(); !offer.isEmpty())
                    l->offers << offer;
        l->next = products.value("next"_L1).toString();
        if (!l->next.isEmpty() && ++l->pages < 50)
            eaPage(l);
        else
            eaOffers(l);
    });
}

void Launchers::eaOffers(const std::shared_ptr<Listing> &l)
{
    if (l->offers.isEmpty()) {
        m_listing.remove(u"ea"_s);
        keep(u"ea"_s, l->games);
        return;
    }
    const QStringList now = l->offers.mid(0, 100);
    l->offers = l->offers.mid(100);
    eaAsk(l, uR"(query getOffers($offerIds: [String!]!) { legacyOffers(offerIds: $offerIds, locale: "DEFAULT") { offerId: id contentId }
        gameProducts(offerIds: $offerIds, locale: "DEFAULT") { items { originOfferId baseItem { title
        keyArt { largestImage { path } } packArt { largestImage { path } } primaryLogo { largestImage { path } } } } } })"_s,
          { { u"offerIds"_s, QJsonArray::fromStringList(now) } }, [this, l](const QJsonObject &data) {
        QHash<QString, QString> content;
        for (const QJsonValue &v : data.value("legacyOffers"_L1).toArray())
            content.insert(v.toObject().value("offerId"_L1).toString(), v.toObject().value("contentId"_L1).toString());
        for (const QJsonValue &v : data.value("gameProducts"_L1).toObject().value("items"_L1).toArray()) {
            const QString offer = v.toObject().value("originOfferId"_L1).toString();
            const QJsonObject item = v.toObject().value("baseItem"_L1).toObject();
            const QString id = content.value(offer).isEmpty() ? offer : content.value(offer);
            if (id.isEmpty() || item.value("title"_L1).toString().isEmpty())
                continue;
            auto picture = [&item](QLatin1StringView kind) { return item.value(kind).toObject().value("largestImage"_L1).toObject().value("path"_L1); };
            l->games << QJsonObject{ { u"id"_s, id }, { u"code"_s, id }, { u"name"_s, item.value("title"_L1) },
                                     { u"cover"_s, picture("packArt"_L1) }, { u"hero"_s, picture("keyArt"_L1) }, { u"logo"_s, picture("primaryLogo"_L1) } };
        }
        eaOffers(l);
    });
}

void Launchers::keep(const QString &launcher, const QJsonArray &games)
{
    emit changed();
    if (games.isEmpty()) {
        emit message(tr("%1 lists no PC games on that account").arg(nameOf(launcher)));
        return;
    }
    QDir().mkpath(QFileInfo(listFile(launcher)).path());
    QSaveFile f(listFile(launcher));
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(games).toJson()) <= 0 || !f.commit()) {
        emit failed(tr("The list couldn't be saved."));
        return;
    }
    emit message(games.size() == 1 ? tr("%1 lists 1 game on your account").arg(nameOf(launcher)) : tr("%1 lists %2 games on your account").arg(nameOf(launcher)).arg(games.size()));
    emit owned(launcher);
}

void Launchers::forget(const QString &launcher)
{
    QFile::remove(listFile(launcher));
}

// ---- Setting one up

Launchers::Launchers(const Runner &run, QObject *parent) : QObject(parent), m_run(run)
{
    m_look.setInterval(1000);
    connect(&m_look, &QTimer::timeout, this, &Launchers::look);
}

Launchers::~Launchers()
{
    for (const auto &j : std::as_const(m_jobs)) {
        if (j->reply)
            j->reply->disconnect(this);
        if (j->process) { // an installer that's open goes on by itself
            j->process->disconnect(this);
            j->process->setParent(nullptr);
        }
    }
}

QVariantMap Launchers::list() const
{
    QVariantMap out;
    for (const Launcher &l : all()) {
        const auto job = m_jobs.value(l.id);
        out.insert(l.id, QVariantMap{ { u"name"_s, l.name }, { u"state"_s, job ? job->step : m_ready.contains(l.id) ? u"ready"_s : u"none"_s },
                                      { u"progress"_s, job ? job->progress : 0 }, { u"own"_s, m_ready.value(l.id) },
                                      { u"lists"_s, l.id != "ubisoft"_L1 }, { u"listing"_s, m_listing.contains(l.id) } });
    }
    return out;
}

void Launchers::setReady(const QHash<QString, bool> &ready)
{
    if (m_ready == ready)
        return;
    m_ready = ready;
    emit changed();
}

void Launchers::setUp(const QString &launcher)
{
    const Launcher *l = find(launcher);
    if (!l || m_jobs.contains(launcher) || m_ready.contains(launcher))
        return;
    auto job = std::make_shared<Job>();
    job->step = u"downloading"_s;
    m_jobs.insert(launcher, job);
    emit changed();

    // PELIHALLI_LAUNCHERS_API points this at a test server.
    const QString test = qEnvironmentVariable("PELIHALLI_LAUNCHERS_API");
    QNetworkRequest request{ QUrl(test.isEmpty() ? l->installer : test + u'/' + launcher) };
    request.setTransferTimeout(30000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    Relay::self().fit(m_net);
    QNetworkReply *reply = job->reply = m_net.get(request);
    connect(reply, &QNetworkReply::downloadProgress, this, [this, job](qint64 got, qint64 total) {
        const double p = total > 0 ? double(got) / double(total) : 0;
        if (p - job->progress >= 0.02 || p >= 1) {
            job->progress = p;
            emit changed();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, launcher, l, job, reply] {
        reply->deleteLater();
        job->reply = nullptr;
        if (job->cancelled) {
            finish(launcher);
            return;
        }
        const QByteArray data = reply->readAll();
        // Whatever else comes back, such as a page asking to sign in to a network, isn't run
        if (reply->error() != QNetworkReply::NoError || !data.startsWith("MZ")) {
            finish(launcher, reply->error() != QNetworkReply::NoError ? tr("Its installer couldn't be downloaded. Try again later.") : tr("What was downloaded isn't an installer. Try again later."));
            return;
        }
        const QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/pelihalli/installers"_L1;
        QDir().mkpath(folder);
        QSaveFile f(folder + u'/' + l->file);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
            finish(launcher, tr("Its installer couldn't be saved."));
            return;
        }
        install(launcher, folder + u'/' + l->file);
    });
}

void Launchers::install(const QString &launcher, const QString &file)
{
    const Launcher *l = find(launcher);
    const auto job = m_jobs.value(launcher);
    job->step = u"installing"_s;
    emit changed();
    QHash<QString, QString> env = l->env;
    env.insert(u"PROTON_ENABLE_WAYLAND"_s, u"0"_s);
    QProcess *p = job->process = m_run(launcher, QStringList{ file } + l->arguments, env);
    if (!p) { // it has been told why
        finish(launcher);
        return;
    }
    p->setParent(this);
    connect(p, &QProcess::finished, this, [job, p] { p->deleteLater(); job->process = nullptr; });
    connect(p, &QProcess::errorOccurred, this, [this, launcher, job, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        p->deleteLater();
        job->process = nullptr;
        finish(launcher, tr("umu-launcher couldn't be started."));
    });
    p->start();
    m_look.start();
}

// Battle.net's installer goes on as Battle.net itself, so being done is seen by the program being there.
void Launchers::look()
{
    const QStringList now = m_jobs.keys();
    for (const QString &launcher : now) {
        const auto job = m_jobs.value(launcher);
        if (!job || job->step != "installing"_L1)
            continue;
        if (job->cancelled) {
            if (!job->process)
                finish(launcher);
            continue;
        }
        Game g;
        g.id = entryId(launcher);
        const QString found = program(launcher, Library::prefixOf(g));
        if (!found.isEmpty() && (!job->process || (launcher == "battlenet"_L1 && ++job->waited > 20))) {
            if (job->process) { // it's Battle.net by now, and stays open without us
                job->process->disconnect(this);
                job->process->setParent(nullptr);
                connect(job->process, &QProcess::finished, job->process, &QObject::deleteLater);
                job->process = nullptr;
            }
            finish(launcher);
            emit installed(launcher, found);
        } else if (!job->process && ++job->waited > 5) {
            finish(launcher, tr("Its installer closed before it was done."));
        }
    }
}

void Launchers::finish(const QString &launcher, const QString &error)
{
    m_jobs.remove(launcher);
    if (std::none_of(m_jobs.cbegin(), m_jobs.cend(), [](const auto &j) { return j->step == "installing"_L1; }))
        m_look.stop();
    emit changed();
    if (!error.isEmpty())
        emit failed(nameOf(launcher) + ": "_L1 + error);
}

void Launchers::cancel(const QString &launcher)
{
    const auto job = m_jobs.value(launcher);
    if (!job)
        return;
    job->cancelled = true;
    if (job->reply) {
        job->reply->abort();
        return;
    }
    // Everything it has started carries its name
    for (qint64 pid : Processes::scan().tokens.value("setup-"_L1 + launcher))
        ::kill(pid_t(pid), SIGTERM);
}
