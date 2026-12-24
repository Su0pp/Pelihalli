#include "saveplaces.h"
#include "online.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace {

// A key or value as the list writes them: plain, "quoted" or 'quoted'
QString unquoted(QByteArrayView v)
{
    v = v.trimmed();
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') // the same escapes as JSON, but for \x
        if (const QJsonArray a = QJsonDocument::fromJson('[' + v.toByteArray().replace("\\x", "\\u00") + ']').array(); !a.isEmpty())
            return a.at(0).toString();
    if (v.size() >= 2 && v.front() == '\'' && v.back() == '\'')
        return QString::fromUtf8(v.sliced(1, v.size() - 2)).replace("''"_L1, "'"_L1);
    return QString::fromUtf8(v);
}

QString data(QStandardPaths::StandardLocation l) { return QStandardPaths::writableLocation(l); }

// Every path that a pattern leads to, below `base`. Windows' names don't mind upper and lower case.
void walk(const QString &base, const QStringList &parts, qsizetype at, bool anyCase, QStringList &out)
{
    if (out.size() > 200)
        return;
    if (at == parts.size()) {
        out << base;
        return;
    }
    const QString &part = parts[at];
    if (part.isEmpty() || part == "."_L1) {
        walk(base, parts, at + 1, anyCase, out);
        return;
    }
    if (part == ".."_L1) {
        walk(QFileInfo(base).path(), parts, at + 1, anyCase, out);
        return;
    }
    const QDir dir(base);
    const auto all = QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot;
    if (part == "**"_L1) {
        walk(base, parts, at + 1, anyCase, out);
        if (base.count(u'/') < 24)
            for (const QString &sub : dir.entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks))
                walk(base + u'/' + sub, parts, at, anyCase, out);
        return;
    }
    if (part.contains(u'*') || part.contains(u'?')) {
        const QRegularExpression like(QRegularExpression::wildcardToRegularExpression(part, QRegularExpression::NonPathWildcardConversion),
                                      anyCase ? QRegularExpression::CaseInsensitiveOption : QRegularExpression::NoPatternOption);
        for (const QString &name : dir.entryList(all, QDir::Name))
            if (like.match(name).hasMatch())
                walk(base + u'/' + name, parts, at + 1, anyCase, out);
        return;
    }
    if (QFileInfo::exists(base + u'/' + part)) {
        walk(base + u'/' + part, parts, at + 1, anyCase, out);
    } else if (anyCase) {
        for (const QString &name : dir.entryList(all, QDir::Name))
            if (name.compare(part, Qt::CaseInsensitive) == 0) {
                walk(base + u'/' + name, parts, at + 1, anyCase, out);
                return;
            }
    }
}

} // namespace

QString SavePlaces::userFolder(const QString &prefix)
{
    const QString users = prefix + "/drive_c/users"_L1;
    if (QFileInfo(users + "/steamuser"_L1).isDir())
        return users + "/steamuser"_L1;
    for (const QString &u : QDir(users).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (u.compare("public"_L1, Qt::CaseInsensitive) != 0)
            return users + u'/' + u;
    return users + "/steamuser"_L1;
}

// The list is always indented the same way, two spaces a level, so it's read line by line; as a
// whole it has close to a million of them.
QByteArray SavePlaces::index(const QByteArray &yaml)
{
    QByteArray out;
    QString name, alias, steam;
    QStringList gog, folders, steamMore;
    struct Path { QString path; bool save = false, tagged = false; QStringList systems, stores; };
    QList<Path> paths;
    QByteArray section, sub, inner;

    const auto finish = [&] {
        if (name.isEmpty())
            return;
        QJsonArray list;
        for (const Path &p : std::as_const(paths)) {
            const bool any = p.systems.isEmpty(), windows = any || p.systems.contains("windows"_L1) || p.systems.contains("dos"_L1), native = any || p.systems.contains("linux"_L1);
            // Settings alone aren't worth it; what isn't said to be either may be a save
            if ((p.save || !p.tagged) && (windows || native))
                list << QJsonArray{ p.path, QString((windows ? u"w"_s : QString()) + (native ? u"l"_s : QString())), p.stores.join(u' ') };
        }
        if (!alias.isEmpty() || !list.isEmpty()) {
            if (!steam.isEmpty())
                steamMore << steam;
            const auto ids = [](const QStringList &l) { return l.isEmpty() ? QByteArray() : ',' + l.join(u',').toUtf8() + ','; };
            out += Online::plainName(name).toUtf8() + '\t' + ids(steamMore) + '\t' + ids(gog) + '\t' + Online::plainName(alias).toUtf8() + '\t'
                + QJsonDocument(QJsonArray{ name, QJsonArray::fromStringList(folders), list }).toJson(QJsonDocument::Compact) + '\n';
        }
    };

    for (qsizetype from = 0; from < yaml.size();) {
        qsizetype to = yaml.indexOf('\n', from);
        if (to < 0)
            to = yaml.size();
        QByteArrayView line = QByteArrayView(yaml).sliced(from, to - from);
        from = to + 1;
        qsizetype indent = 0;
        while (indent < line.size() && line[indent] == ' ')
            ++indent;
        line = line.sliced(indent).trimmed();
        if (line.isEmpty() || line.front() == '#' || line == "---")
            continue;
        const bool item = line.startsWith("- ");
        if (item) {
            line = line.sliced(2);
            indent += 2;
        }
        // "key:", "key: value" or a bare value; a quoted key can have a colon in it
        QByteArrayView key = line, value;
        if (line.front() == '"' || line.front() == '\'') {
            qsizetype end = 1;
            while (end < line.size() && line[end] != line.front())
                end += line.front() == '"' && line[end] == '\\' ? 2 : 1;
            if (end + 1 < line.size() && line[end + 1] == ':') {
                key = line.first(end + 1);
                value = line.sliced(end + 2).trimmed();
            }
        } else if (const qsizetype colon = line.endsWith(':') ? line.size() - 1 : line.indexOf(": "); colon >= 0) {
            key = line.first(colon);
            value = line.sliced(colon + 1).trimmed();
        }

        if (indent == 0) {
            finish();
            name = unquoted(key);
            alias.clear();
            steam.clear();
            gog.clear();
            folders.clear();
            steamMore.clear();
            paths.clear();
            section.clear();
        } else if (indent == 2) {
            section = key.toByteArray();
            sub.clear();
            if (section == "alias")
                alias = unquoted(value);
        } else if (section == "files") {
            if (indent == 4) {
                paths << Path{ unquoted(key) };
            } else if (paths.isEmpty()) {
                continue;
            } else if (indent == 6) {
                inner = key.toByteArray();
            } else if (inner == "tags") {
                paths.last().tagged = true;
                paths.last().save |= line == "save";
            } else if (inner == "when") {
                if (key == "os")
                    paths.last().systems << QString::fromUtf8(value);
                else if (key == "store")
                    paths.last().stores << QString::fromUtf8(value);
            }
        } else if (section == "installDir" && indent == 4) {
            folders << unquoted(key);
        } else if (section == "steam" && key == "id") {
            steam = QString::fromUtf8(value);
        } else if (section == "gog" && key == "id") {
            gog << QString::fromUtf8(value);
        } else if (section == "id") {
            if (indent == 4 && !item)
                sub = key.toByteArray();
            else if (sub == "steamExtra")
                steamMore << QString::fromUtf8(line);
            else if (sub == "gogExtra")
                gog << QString::fromUtf8(line);
        }
    }
    finish();
    return out;
}

SavePlaces::Entry SavePlaces::find(const QByteArray &index, const QString &steam, const QString &gog, const QString &name)
{
    QByteArray wanted = Online::plainName(name).toUtf8();
    const QByteArray bySteam = steam.isEmpty() ? QByteArray() : ',' + steam.toUtf8() + ',', byGog = gog.isEmpty() ? QByteArray() : ',' + gog.toUtf8() + ',';
    const auto look = [&index](const QByteArray &needle, int column) -> QByteArrayView {
        if (needle.isEmpty())
            return {};
        for (qsizetype at = index.indexOf(needle); at >= 0; at = index.indexOf(needle, at + 1)) {
            const qsizetype start = index.lastIndexOf('\n', at) + 1, end = index.indexOf('\n', at);
            const QByteArrayView line = QByteArrayView(index).sliced(start, (end < 0 ? index.size() : end) - start);
            const auto before = line.first(at - start);
            if (std::count(before.begin(), before.end(), '\t') == column && (column > 0 || at == start))
                return line;
        }
        return {};
    };
    QByteArrayView line = look(bySteam, 1);
    if (line.isEmpty())
        line = look(byGog, 2);
    if (line.isEmpty() && !wanted.isEmpty())
        line = look(wanted + '\t', 0);
    for (int hops = 0; hops < 3 && !line.isEmpty(); ++hops) {
        const QList<QByteArray> parts = line.toByteArray().split('\t');
        const QJsonArray a = QJsonDocument::fromJson(parts.mid(4).join('\t')).array();
        if (!parts.value(3).isEmpty() && a.at(2).toArray().isEmpty()) { // it's under another name
            line = look(parts.value(3) + '\t', 0);
            continue;
        }
        Entry e;
        e.name = a.at(0).toString();
        for (const QJsonValue &v : a.at(1).toArray())
            e.folders << v.toString();
        for (const QJsonValue &v : a.at(2).toArray()) {
            const QJsonArray p = v.toArray();
            e.patterns << Pattern{ p.at(0).toString(), p.at(1).toString().contains(u'w'), p.at(1).toString().contains(u'l'), p.at(2).toString().split(u' ', Qt::SkipEmptyParts) };
        }
        return e;
    }
    return {};
}

bool SavePlaces::narrow(const QString &path, const Where &w)
{
    const QString home = QDir::homePath(), user = w.prefix.isEmpty() ? QString() : userFolder(w.prefix);
    QStringList shared{ home, data(QStandardPaths::GenericDataLocation), data(QStandardPaths::GenericConfigLocation), data(QStandardPaths::GenericCacheLocation),
                        data(QStandardPaths::DocumentsLocation), data(QStandardPaths::DownloadLocation), data(QStandardPaths::DesktopLocation),
                        home + "/.local/share"_L1, home + "/.config"_L1, home + "/.var/app"_L1, home + "/Games"_L1, w.game, w.steam };
    if (!user.isEmpty())
        for (const char *in : { "", "/AppData/Local", "/AppData/LocalLow", "/AppData/Roaming", "/Documents", "/Documents/My Games", "/Saved Games" })
            shared << user + QLatin1String(in);
    if (!w.prefix.isEmpty())
        for (const char *in : { "", "/drive_c/ProgramData", "/drive_c/users/Public", "/drive_c/users/Public/Documents", "/drive_c/windows", "/drive_c/Program Files", "/drive_c/Program Files (x86)" })
            shared << w.prefix + QLatin1String(in);
    if (path.count(u'/') < 2)
        return false;
    for (const QString &s : std::as_const(shared))
        if (!s.isEmpty() && (s + u'/').startsWith(path + u'/', Qt::CaseInsensitive))
            return false;
    return true;
}

QStringList SavePlaces::expand(const Entry &entry, const Where &w)
{
    const QString home = QDir::homePath(), user = w.prefix.isEmpty() ? QString() : userFolder(w.prefix);
    // The list's folder of the game may be above the one its program is in
    QString base = w.game;
    for (QString dir = w.game; !dir.isEmpty() && dir.count(u'/') > 1; dir = QFileInfo(dir).path())
        if (entry.folders.contains(QFileInfo(dir).fileName(), Qt::CaseInsensitive)) {
            base = dir;
            break;
        }
    QStringList out;
    for (const Pattern &p : entry.patterns) {
        if (!p.stores.isEmpty() && !p.stores.contains(w.source)) {
            // An own game can come from any store, but Microsoft's need Windows
            const bool foreign = p.stores.contains("microsoft"_L1) || p.stores.contains("discord"_L1);
            if (w.source != "own"_L1 || (foreign && p.stores.size() == 1))
                continue;
        }
        for (const bool windows : { true, false }) {
            if (windows ? !p.windows || user.isEmpty() : !p.linux_ || !w.native)
                continue;
            const QHash<QString, QString> places{
                { u"root"_s, w.steam }, { u"game"_s, QFileInfo(base).fileName() }, { u"base"_s, base },
                { u"home"_s, windows ? user : home }, { u"storeUserId"_s, u"*"_s }, { u"storeGameId"_s, w.storeId }, { u"osUserName"_s, windows ? QFileInfo(user).fileName() : QFileInfo(home).fileName() },
                { u"winAppData"_s, windows ? user + "/AppData/Roaming"_L1 : QString() }, { u"winLocalAppData"_s, windows ? user + "/AppData/Local"_L1 : QString() },
                { u"winLocalAppDataLow"_s, windows ? user + "/AppData/LocalLow"_L1 : QString() }, { u"winDocuments"_s, windows ? user + "/Documents"_L1 : QString() },
                { u"winPublic"_s, windows ? w.prefix + "/drive_c/users/Public"_L1 : QString() }, { u"winProgramData"_s, windows ? w.prefix + "/drive_c/ProgramData"_L1 : QString() },
                { u"winDir"_s, windows ? w.prefix + "/drive_c/windows"_L1 : QString() },
                { u"xdgData"_s, windows ? QString() : data(QStandardPaths::GenericDataLocation) }, { u"xdgConfig"_s, windows ? QString() : data(QStandardPaths::GenericConfigLocation) },
            };
            static const QRegularExpression variable(u"<(\\w+)>"_s);
            // The place it starts from is taken as it is; a folder's name may have a * or [ in it
            const auto first = variable.match(p.path);
            if (!first.hasMatch() || first.capturedStart() != 0)
                continue;
            const QString start = places.value(first.captured(1));
            QString rest = p.path.mid(first.capturedEnd());
            bool known = start.startsWith(u'/') && QFileInfo::exists(start);
            for (auto m = variable.match(rest); known && m.hasMatch(); m = variable.match(rest)) {
                const QString value = places.value(m.captured(1));
                known = !value.isEmpty();
                rest.replace(m.capturedStart(), m.capturedLength(), value);
            }
            if (!known)
                continue;
            QStringList found;
            walk(start, rest.split(u'/', Qt::SkipEmptyParts), 0, windows, found);
            for (const QString &f : std::as_const(found))
                if (const QString path = QDir::cleanPath(f); narrow(path, w) && !out.contains(path))
                    out << path;
        }
    }
    // One that's inside another comes along anyway
    out.sort();
    QStringList apart;
    for (const QString &p : std::as_const(out))
        if (apart.isEmpty() || !p.startsWith(apart.last() + u'/'))
            apart << p;
    return apart;
}
