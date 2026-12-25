#include "modfiles.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

QString base(const QString &path) { return path.section(u'/', -1); }
QString join(const QString &a, const QString &b) { return a.isEmpty() ? b : b.isEmpty() ? a : a + u'/' + b; }
bool same(const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) == 0; }

// Files below a folder, relative to it. Links could point anywhere, so they aren't followed or used.
QStringList filesIn(const QString &folder)
{
    QStringList out;
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext())
        out << it.next().mid(folder.size() + 1);
    out.sort();
    return out;
}

// A path that stays below where it's put
bool harmless(const QString &path)
{
    if (path.isEmpty() || path.startsWith(u'/') || path.contains(u'\\') || path.contains(QChar(0)))
        return false;
    const QStringList parts = path.split(u'/');
    return std::none_of(parts.begin(), parts.end(), [](const QString &p) { return p.isEmpty() || p == "."_L1 || p == ".."_L1; });
}

void flatten(const QJsonArray &json, const QString &above, QList<ModFiles::Rule> &out)
{
    for (const QJsonValue &v : json) {
        const QJsonObject o = v.toObject();
        const QString route = join(above, o.value("route"_L1).toString());
        QStringList extensions;
        for (const QJsonValue &e : o.value("defaultFileExtensions"_L1).toArray())
            extensions << e.toString().toLower();
        out << ModFiles::Rule{ route, o.value("trackingMethod"_L1).toString(), extensions, o.value("isDefaultLocation"_L1).toBool() };
        flatten(o.value("subRoutes"_L1).toArray(), route, out);
    }
}

} // namespace

QList<ModFiles::Rule> ModFiles::rules(const QJsonArray &json)
{
    QList<Rule> out;
    flatten(json, {}, out);
    return out;
}

void ModFiles::straighten(const QString &folder)
{
    for (const QString &f : filesIn(folder)) {
        if (!f.contains(u'\\'))
            continue;
        const QString to = QString(f).replace(u'\\', u'/');
        if (harmless(to)) {
            QDir().mkpath(folder + u'/' + to.section(u'/', 0, -2));
            QFile::rename(folder + u'/' + f, folder + u'/' + to);
        }
    }
}

bool ModFiles::knows(const QString &loader)
{
    return loader == "bepinex"_L1 || loader == "melonloader"_L1 || loader == "recursive-melonloader"_L1;
}

// Folders called like the end of a route go there with what's in them. Other folders are only
// looked into: files in them go where their extension belongs, without the folder.
QList<ModFiles::File> ModFiles::package(const QString &folder, const QString &loader, const QList<Rule> &rules, const QStringList &leftOut, const QString &name)
{
    QList<File> out;
    const QStringList files = filesIn(folder);
    if (loader == "recursive-melonloader"_L1) {
        for (const QString &f : files)
            out << File{ f, f.startsWith("UserData/"_L1) ? "UserData/"_L1 + name + f.mid(8) : "Mods/"_L1 + name + u'/' + f };
        return out;
    }
    const auto put = [&](const QString &from, const Rule &r, const QString &inside) {
        const bool sub = r.tracking.startsWith("subdir"_L1);
        if (!sub && leftOut.contains(inside, Qt::CaseInsensitive))
            return;
        out << File{ from, join(join(r.route, sub ? name : QString()), r.tracking == "subdir-no-flatten"_L1 ? from : inside) };
    };
    for (const QString &f : files) {
        const QStringList parts = f.split(u'/');
        const Rule *found = nullptr;
        qsizetype at = 0;
        for (; at + 1 < parts.size() && !found; ++at) {
            int best = 0;
            for (const Rule &r : rules) {
                const QStringList route = r.route.split(u'/');
                int fits = 0;
                while (fits < route.size() && at - fits >= 0 && same(route.at(route.size() - 1 - fits), parts.at(at - fits)))
                    ++fits;
                if (fits > best) {
                    best = fits;
                    found = &r;
                }
            }
        }
        if (found) {
            put(f, *found, parts.mid(at).join(u'/'));
            continue;
        }
        qsizetype longest = 0;
        for (const Rule &r : rules)
            for (const QString &e : r.extensions)
                if (e.size() > longest && f.endsWith(e, Qt::CaseInsensitive)) {
                    longest = e.size();
                    found = &r;
                }
        for (const Rule &r : rules)
            if (!found && r.fallback)
                found = &r;
        if (found)
            put(f, *found, parts.last());
    }
    return out;
}

QList<ModFiles::File> ModFiles::loaderPackage(const QString &folder, const QString &loader, const QString &root)
{
    static const QStringList about{ u"manifest.json"_s, u"readme.md"_s, u"icon.png"_s, u"changelog.md"_s };
    QList<File> out;
    for (const QString &f : filesIn(folder)) {
        const QString inside = root.isEmpty() ? f : f.startsWith(root + u'/') ? f.mid(root.size() + 1) : QString();
        if (inside.isEmpty() || about.contains(inside.toLower()))
            continue;
        if (loader == "recursive-melonloader"_L1 && !inside.startsWith("MelonLoader/"_L1) && inside != "version.dll"_L1 && inside != "winhttp.dll"_L1)
            continue;
        out << File{ f, inside };
    }
    return out;
}

QList<ModFiles::File> ModFiles::asIs(const QString &folder, const QString &strip, const QString &to)
{
    QList<File> out;
    for (const QString &f : filesIn(folder))
        if (strip.isEmpty() || f.startsWith(strip + u'/'))
            out << File{ f, join(to, strip.isEmpty() ? f : f.mid(strip.size() + 1)) };
    return out;
}

QList<ModFiles::Place> ModFiles::places(const QString &folder, const QString &game, const QString &name, const QString &last)
{
    static const QSet<QString> notes{ u"txt"_s, u"md"_s, u"url"_s, u"png"_s, u"jpg"_s, u"jpeg"_s, u"html"_s, u"pdf"_s };
    static const QSet<QString> paks{ u"pak"_s, u"utoc"_s, u"ucas"_s, u"sig"_s };
    QList<Place> out;
    const auto add = [&out](const QString &strip, const QString &to, bool sure) {
        for (const Place &p : std::as_const(out))
            if (p.to == to && p.strip == strip)
                return;
        out << Place{ strip, to, sure && out.isEmpty() };
    };
    QStringList files = filesIn(folder);
    QStringList real;
    for (const QString &f : std::as_const(files))
        if (!notes.contains(f.section(u'.', -1).toLower()))
            real << f;
    if (real.isEmpty())
        real = files;
    // Archives often have everything in one folder, or several of those
    QString wrap;
    const QStringList there = QDir(game).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    const auto fits = [&](const QString &at) {
        return std::any_of(real.begin(), real.end(), [&](const QString &f) {
            if (!at.isEmpty() && !f.startsWith(at + u'/'))
                return false;
            const QString rest = at.isEmpty() ? f : f.mid(at.size() + 1), top = rest.section(u'/', 0, 0);
            return rest.contains(u'/') && (there.contains(top, Qt::CaseInsensitive) || same(top, u"BepInEx"_s));
        });
    };
    for (int depth = 0; depth < 4; ++depth) {
        if (fits(wrap)) {
            add(wrap, {}, true);
            break;
        }
        const QString top = real.value(0).mid(wrap.isEmpty() ? 0 : wrap.size() + 1);
        if (!top.contains(u'/'))
            break;
        const QString next = join(wrap, top.section(u'/', 0, 0));
        if (!std::all_of(real.begin(), real.end(), [&next](const QString &f) { return f.startsWith(next + u'/'); }))
            break;
        wrap = next;
    }
    const auto all = [&real](const QSet<QString> &kinds) {
        return std::all_of(real.begin(), real.end(), [&kinds](const QString &f) { return kinds.contains(f.section(u'.', -1).toLower()); });
    };
    // Unreal's games read these from a folder of their own
    if (!real.isEmpty() && all(paks))
        for (const QString &d : there)
            if (QFileInfo(game + u'/' + d + "/Content/Paks"_L1).isDir())
                add(wrap, d + "/Content/Paks/~mods"_L1, true);
    if (!real.isEmpty() && all({ u"dll"_s }) && QFileInfo(game + "/BepInEx/core"_L1).isDir())
        add(wrap, "BepInEx/plugins/"_L1 + name, true);
    if (!last.isEmpty())
        add({}, last == "."_L1 ? QString() : last, false);
    for (const QString &d : there)
        if (QStringList{ u"mods"_s, u"mod"_s, u"addons"_s, u"custom"_s, u"plugins"_s }.contains(d.toLower()))
            add({}, d, false); // with its folder, which often counts there
    add({}, {}, false);
    add(wrap, {}, false);
    return out;
}

// ---- Putting them there

namespace {

struct Entry
{
    QString key, from;      // which mod, and its file
    qint64 size = -1, when = 0;         // what was put there; -1 when that was cut short
    qint64 fromSize = 0, fromWhen = 0;  // and the mod's file then
};

struct Want { QString to, key, from; };

qint64 whenOf(const QFileInfo &f) { return f.lastModified().toMSecsSinceEpoch(); }

bool settings(const QString &path)
{
    static const QSet<QString> kinds{ u"cfg"_s, u"json"_s, u"ini"_s, u"txt"_s, u"yaml"_s, u"yml"_s, u"toml"_s, u"xml"_s };
    return kinds.contains(path.section(u'.', -1).toLower());
}

QHash<QString, Entry> load(const QString &keep)
{
    QFile f(keep + "/placed.json"_L1);
    QHash<QString, Entry> out;
    if (!f.open(QIODevice::ReadOnly))
        return out;
    const QJsonObject all = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = all.begin(); it != all.end(); ++it) {
        const QJsonObject o = it->toObject();
        out.insert(it.key(), { o.value("key"_L1).toString(), o.value("from"_L1).toString(), o.value("size"_L1).toInteger(-1), o.value("when"_L1).toInteger(),
                               o.value("fromSize"_L1).toInteger(), o.value("fromWhen"_L1).toInteger() });
    }
    return out;
}

bool store(const QString &keep, const QHash<QString, Entry> &entries)
{
    QJsonObject all;
    for (auto it = entries.begin(); it != entries.end(); ++it)
        all.insert(it.key(), QJsonObject{ { u"key"_s, it->key }, { u"from"_s, it->from }, { u"size"_s, it->size }, { u"when"_s, it->when },
                                          { u"fromSize"_s, it->fromSize }, { u"fromWhen"_s, it->fromWhen } });
    QDir().mkpath(keep);
    QSaveFile f(keep + "/placed.json"_L1);
    return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(all).toJson(QJsonDocument::Compact)) > 0 && f.commit();
}

// Windows doesn't mind "bepinex" for "BepInEx", but two folders here would. The names that are
// there win, and else the first one asked for.
class Speller
{
public:
    Speller(const QString &root, bool windows) : m_root(root), m_windows(windows) {}
    QString operator()(const QString &path)
    {
        if (!m_windows)
            return path;
        QString out;
        for (const QString &part : path.split(u'/')) {
            const QString asked = join(out, part).toLower();
            auto it = m_names.constFind(asked);
            if (it == m_names.constEnd()) {
                QString name = part;
                for (const QString &there : QDir(join(m_root, out)).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
                    if (same(there, part)) {
                        name = there;
                        if (there == part)
                            break;
                    }
                it = m_names.insert(asked, join(out, name));
            }
            out = *it;
        }
        return out;
    }

private:
    QString m_root;
    bool m_windows;
    QHash<QString, QString> m_names;
};

bool copyOver(const QString &from, const QString &to)
{
    QFile::remove(to);
    if (!QFile::copy(from, to))
        return false;
    QFile f(to); // a read-only file couldn't be changed by the game, or taken out
    f.setPermissions(f.permissions() | QFile::WriteOwner | QFile::WriteUser);
    return true;
}

} // namespace

QStringList ModFiles::placed(const QString &keep) { return load(keep).keys(); }

QString ModFiles::apply(const QString &game, const QString &keep, const QList<Layer> &layers, bool windows)
{
    const QString root = QFileInfo(game).canonicalFilePath(), originals = keep + "/originals/"_L1;
    if (root.isEmpty() || root == "/"_L1 || root == QDir::homePath())
        return u"The game's folder isn't there."_s;
    // Also through a link inside the game's folder, nothing outside of it is touched
    const auto inside = [&root](const QString &path) {
        QString at = path.section(u'/', 0, -2);
        while (!QFileInfo::exists(at) && at.size() > root.size())
            at = at.section(u'/', 0, -2);
        const QString real = QFileInfo(at).canonicalFilePath();
        return real == root || real.startsWith(root + u'/');
    };
    QHash<QString, Entry> entries = load(keep);
    Speller spell(root, windows);
    for (auto it = entries.cbegin(); it != entries.cend(); ++it)
        spell(it.key());

    QHash<QString, Want> wanted;
    for (const Layer &l : layers)
        for (const File &f : l.files) {
            if (!harmless(f.to) || !harmless(f.from))
                return u"“%1” wants to put a file outside of the game's folder."_s.arg(l.key.section(u':', 1));
            const QString to = spell(f.to);
            wanted.insert(to, { to, l.key, l.folder + u'/' + f.from });
        }

    // Out with what isn't wanted any more, or is there in another version
    for (const QString &to : entries.keys()) {
        const Entry e = entries.value(to);
        const QString path = root + u'/' + to, original = originals + to;
        const QFileInfo now(path), source(e.from);
        const auto w = wanted.constFind(to);
        const bool changed = now.exists() && e.size >= 0 && (now.size() != e.size || whenOf(now) != e.when);
        if (w != wanted.constEnd() && w->key == e.key && now.exists() && e.size >= 0) {
            const QFileInfo next(w->from);
            const bool sameSource = next.size() == e.fromSize && whenOf(next) == e.fromWhen;
            // The game's own update came over it when there's an original, so that is the new original
            if ((sameSource && !changed) || (changed && settings(to) && !QFile::exists(original))) {
                Entry kept = e; // still with its first size, to know that it was changed
                kept.from = w->from;
                kept.fromSize = next.size();
                kept.fromWhen = whenOf(next);
                entries.insert(to, kept);
                wanted.erase(w);
                continue;
            }
        }
        if (now.exists() && inside(path)) {
            if (changed && QFile::exists(original)) {
                QFile::remove(original);
                entries.remove(to);
                continue;
            }
            if (changed && settings(to) && source.exists())
                copyOver(path, e.from); // for when it's turned on again
            if (!QFile::remove(path)) {
                store(keep, entries);
                return u"%1 couldn't be removed."_s.arg(path);
            }
        }
        if (QFile::exists(original) && inside(path)) {
            QDir().mkpath(path.section(u'/', 0, -2));
            if (!QFile::rename(original, path)) {
                store(keep, entries);
                return u"%1 couldn't be put back."_s.arg(path);
            }
        }
        entries.remove(to);
        for (QString dir = path.section(u'/', 0, -2); dir.size() > root.size() && QDir().rmdir(dir);)
            dir = dir.section(u'/', 0, -2);
    }

    // Noted before anything is put there, in case that's cut short
    for (const Want &w : std::as_const(wanted))
        entries.insert(w.to, { w.key, w.from, -1, 0, 0, 0 });
    if (!store(keep, entries))
        return u"%1 can't be written to."_s.arg(keep);
    QString error;
    for (const Want &w : std::as_const(wanted)) {
        const QString path = root + u'/' + w.to;
        if (!inside(path)) {
            error = u"%1 is outside of the game's folder."_s.arg(path);
            break;
        }
        QDir().mkpath(path.section(u'/', 0, -2));
        const QFileInfo there(path);
        if (there.isDir()) {
            error = u"%1 is a folder, but a mod has a file with that name."_s.arg(path);
            break;
        }
        if (there.exists() || there.isSymLink()) {
            const QString original = originals + w.to;
            QDir().mkpath(original.section(u'/', 0, -2));
            if (!QFile::exists(original) && !QFile::rename(path, original)) {
                error = u"%1 couldn't be kept."_s.arg(path);
                break;
            }
        }
        if (!copyOver(w.from, path)) {
            error = u"%1 couldn't be written."_s.arg(path);
            break;
        }
        const QFileInfo now(path), source(w.from);
        entries.insert(w.to, { w.key, w.from, now.size(), whenOf(now), source.size(), whenOf(source) });
    }
    if (!store(keep, entries) && error.isEmpty())
        error = u"%1 can't be written to."_s.arg(keep);
    return error;
}

// ---- Wine

QStringList ModFiles::overrides(const QStringList &placed)
{
    static const QStringList known{ u"winhttp"_s, u"version"_s, u"winmm"_s, u"dinput8"_s, u"dxgi"_s, u"d3d11"_s, u"d3d9"_s, u"dsound"_s, u"xinput1_3"_s, u"dwmapi"_s };
    QStringList out;
    for (const QString &path : placed)
        for (const QString &k : known)
            // Not from a mod loader's own folders
            if (same(base(path), k + ".dll"_L1) && !path.startsWith("BepInEx/"_L1, Qt::CaseInsensitive) && !path.startsWith("MelonLoader/"_L1, Qt::CaseInsensitive)
                && !path.startsWith("Mods/"_L1, Qt::CaseInsensitive) && !out.contains(k))
                out << k;
    out.sort();
    return out;
}

// [Software\\Wine\\DllOverrides] 1700000000
// #time=1d9…
// "winhttp"="native,builtin"
QByteArray ModFiles::withOverrides(const QByteArray &registry, const QStringList &libraries)
{
    const QByteArray head = "[Software\\\\Wine\\\\DllOverrides]";
    QList<QByteArray> lines = registry.split('\n');
    qsizetype at = -1;
    for (qsizetype i = 0; i < lines.size() && at < 0; ++i)
        if (lines.at(i).startsWith(head))
            at = i + 1;
    if (at < 0) {
        while (!lines.isEmpty() && lines.last().trimmed().isEmpty())
            lines.removeLast();
        lines << "" << head + " 1700000000" << "";
        at = lines.size() - 1;
    }
    while (at < lines.size() && lines.at(at).startsWith('#'))
        ++at;
    for (const QString &l : libraries) {
        const QByteArray name = '"' + l.toLatin1() + "\"=", line = name + "\"native,builtin\"";
        qsizetype i = at;
        while (i < lines.size() && !lines.at(i).trimmed().isEmpty() && !lines.at(i).startsWith(name))
            ++i;
        if (i < lines.size() && lines.at(i).startsWith(name))
            lines[i] = line;
        else
            lines.insert(i, line);
    }
    return lines.join('\n');
}
