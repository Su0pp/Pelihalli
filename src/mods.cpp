#include "mods.h"
#include "library.h"
#include "online.h"
#include "secrets.h"
#include "stores.h"
#include "vdf.h"
#include "yaml.h"
#include "relay.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimer>
#include <QUrlQuery>
#include <QUuid>
#include <QVersionNumber>

#include <algorithm>
#include <filesystem>

using namespace Qt::StringLiterals;

namespace {

const QString modioSecret = u"mod-io"_s;
constexpr int perPage = 20;
constexpr qint64 checkEvery = 1800; // seconds between looks for newer versions

qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }
QString plainFile(const QString &name)
{
    static const QRegularExpression odd(u"[^A-Za-z0-9._+-]"_s);
    QString out = name;
    out.replace(odd, u"-"_s);
    return out.startsWith(u'.') ? u'-' + out : out;
}
// "Author-Mod" and its parts. Names have no "-" in them.
QString owner(const QString &full) { return full.section(u'-', 0, -2); }
QString titled(const QString &name) { return QString(name).replace(u'_', u' ').trimmed(); }
bool newer(const QString &a, const QString &b) { return QVersionNumber::fromString(a) > QVersionNumber::fromString(b); }

// Files are only taken from secure addresses, except from the tests' own servers
bool trusted(const QUrl &url) { return url.isValid() && (url.scheme() == "https"_L1 || !qEnvironmentVariable("PELIHALLI_ONLINE_API").isEmpty()); }

bool archive(const QString &file)
{
    static const QStringList kinds{ u".zip"_s, u".7z"_s, u".rar"_s, u".tar"_s, u".gz"_s, u".tgz"_s, u".xz"_s, u".bz2"_s, u".zst"_s };
    return std::any_of(kinds.begin(), kinds.end(), [&file](const QString &k) { return file.endsWith(k, Qt::CaseInsensitive); });
}

// The command that unpacks a file, or nothing when there's no program for it
QStringList unpacker(const QString &file, const QString &to)
{
    if (const QString p = QStandardPaths::findExecutable(u"bsdtar"_s); !p.isEmpty())
        return { p, u"-x"_s, u"--no-same-owner"_s, u"-f"_s, file, u"-C"_s, to };
    if (file.endsWith(".zip"_L1, Qt::CaseInsensitive))
        if (const QString p = QStandardPaths::findExecutable(u"unzip"_s); !p.isEmpty())
            return { p, u"-qo"_s, file, u"-d"_s, to };
    if (const QString p = QStandardPaths::findExecutable(u"7z"_s); !p.isEmpty())
        return { p, u"x"_s, u"-y"_s, u"-o"_s + to, file };
    return {};
}

QString size(qint64 bytes) { return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeSIFormat); }

// Whether there's a Windows program near the top of a folder
bool hasProgram(const QString &folder, int depth = 2)
{
    if (!QDir(folder).entryList({ u"*.exe"_s }, QDir::Files).isEmpty())
        return true;
    if (depth > 0)
        for (const QFileInfo &d : QDir(folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
            if (hasProgram(d.filePath(), depth - 1))
                return true;
    return false;
}

} // namespace

Mods::Mods(const GameModel *games, Online *online, QObject *parent)
    : QObject(parent), m_games(games), m_online(online)
{
    const QStringList kept = Secrets::read(modioSecret).split(u'\n');
    if (kept.size() == 2) {
        m_modioPath = kept.first();
        m_modioKey = kept.last();
    }
}

Mods::~Mods()
{
    for (const TaskPtr &t : std::as_const(m_tasks)) {
        if (t->reply)
            t->reply->disconnect(this);
        if (t->process) {
            t->process->disconnect(this);
            t->process->kill();
            t->process->waitForFinished(500);
        }
    }
}

// ---- What's kept

QString Mods::folderOf(const QString &id) const { return Stores::dataFolder("mods/"_L1 + plainFile(id)); }
QString Mods::folderOf(const QString &id, const QString &profile) const { return profile.isEmpty() ? folderOf(id) : folderOf(id) + "/profiles/"_L1 + profile; }
QString Mods::filesOf(const TaskPtr &t, const QString &key) const { return folderOf(t->game, t->profile) + "/files/"_L1 + plainFile(key); }

QString Mods::packageName(const Mod &m) { return m.site == "thunderstore"_L1 ? m.key.mid(3) : "Local-"_L1 + plainFile(m.name); }
bool Mods::isLoader(const Mod &m) const { return m.site == "thunderstore"_L1 && m_loaders.contains(m.key.mid(3).toLower()); }

QList<Mods::Mod> Mods::readMods(const QJsonArray &json)
{
    QList<Mod> out;
    for (const QJsonValue &v : json) {
        const QJsonObject m = v.toObject();
        const auto text = [&m](QLatin1StringView key) { return m.value(key).toString(); };
        Mod mod{ text("key"_L1), text("site"_L1), text("name"_L1), text("by"_L1), text("version"_L1), text("stamp"_L1), text("icon"_L1), text("page"_L1),
                 text("newest"_L1), {}, text("strip"_L1), text("to"_L1), m.value("on"_L1).toBool(true), m.value("automatic"_L1).toBool(), m.value("packed"_L1).toBool() };
        for (const QJsonValue &n : m.value("needs"_L1).toArray())
            mod.needs << n.toString();
        if (!mod.key.isEmpty())
            out << mod;
    }
    return out;
}

QJsonArray Mods::writeMods(const QList<Mod> &mods)
{
    QJsonArray out;
    for (const Mod &m : mods)
        out << QJsonObject{ { u"key"_s, m.key }, { u"site"_s, m.site }, { u"name"_s, m.name }, { u"by"_s, m.by }, { u"version"_s, m.version },
                            { u"stamp"_s, m.stamp }, { u"icon"_s, m.icon }, { u"page"_s, m.page }, { u"newest"_s, m.newest },
                            { u"needs"_s, QJsonArray::fromStringList(m.needs) }, { u"strip"_s, m.strip }, { u"to"_s, m.to },
                            { u"on"_s, m.on }, { u"automatic"_s, m.automatic }, { u"packed"_s, m.packed } };
    return out;
}

Mods::Shelf &Mods::shelf(const QString &id)
{
    if (const auto it = m_shelves.find(id); it != m_shelves.end())
        return *it;
    Shelf s;
    QFile f(folderOf(id) + "/mods.json"_L1);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        s.on = o.value("on"_L1).toBool(true);
        s.last = o.value("last"_L1).toString();
        const QJsonObject links = o.value("links"_L1).toObject();
        for (auto it = links.begin(); it != links.end(); ++it)
            s.links.insert(it.key(), { it->toObject().value("id"_L1).toString(), it->toObject().value("name"_L1).toString() });
        s.mods = readMods(o.value("mods"_L1).toArray());
        s.profile = o.value("profile"_L1).toString();
        s.name = o.value("name"_L1).toString();
        s.base = o.value("base"_L1).toString();
        for (const QJsonValue &v : o.value("start"_L1).toArray())
            s.start << v.toString();
        for (const QJsonValue &v : o.value("others"_L1).toArray()) {
            const QJsonObject p = v.toObject();
            s.others << Profile{ p.value("id"_L1).toString(), p.value("name"_L1).toString(), readMods(p.value("mods"_L1).toArray()) };
        }
    }
    if (s.name.isEmpty())
        s.name = tr("Default");
    return *m_shelves.insert(id, s);
}

const Mods::Shelf *Mods::known(const QString &id) const
{
    if (!m_shelves.contains(id))
        const_cast<Mods *>(this)->shelf(id);
    return &*m_shelves.constFind(id);
}

void Mods::save(const QString &id)
{
    const Shelf &s = shelf(id);
    QJsonArray others;
    for (const Profile &p : s.others)
        others << QJsonObject{ { u"id"_s, p.id }, { u"name"_s, p.name }, { u"mods"_s, writeMods(p.mods) } };
    QJsonObject links;
    for (auto it = s.links.begin(); it != s.links.end(); ++it)
        links.insert(it.key(), QJsonObject{ { u"id"_s, it->id }, { u"name"_s, it->name } });
    QDir().mkpath(folderOf(id));
    QSaveFile f(folderOf(id) + "/mods.json"_L1);
    if (!f.open(QIODevice::WriteOnly)
        || f.write(QJsonDocument(QJsonObject{ { u"on"_s, s.on }, { u"last"_s, s.last }, { u"links"_s, links }, { u"mods"_s, writeMods(s.mods) },
                                                 { u"profile"_s, s.profile }, { u"name"_s, s.name }, { u"others"_s, others }, { u"base"_s, s.base },
                                                 { u"start"_s, QJsonArray::fromStringList(s.start) } }).toJson()) < 0 || !f.commit())
        emit failed(tr("The list of mods couldn't be saved."));
    if (m_listed && !m_withMods.contains(id))
        m_withMods << id;
}

// ---- For the interface

bool Mods::covers(const QString &id, int) const
{
    const Game *g = m_games->find(id);
    return g && g->installed && g->kind == "game"_L1 && !g->emulated() && !g->minecraft() && !g->isLauncher() && (g->source == "steam"_L1 || !g->path.isEmpty());
}

bool Mods::idle(const QString &id) const { return m_games->state(id).isEmpty() && !m_tasks.contains(id); }

bool Mods::usable(const QString &id)
{
    const Game *g = m_games->find(id);
    if (!g)
        return false;
    QString why;
    if (m_tasks.contains(id))
        why = tr("Wait until the other mod is done.");
    else if (!m_games->state(id).isEmpty())
        why = tr("Close %1 first.").arg(g->name);
    else if (gameBusy && gameBusy(id))
        why = tr("Wait until %1 is downloaded.").arg(g->name);
    else if (!g->installed || !gameFolder || !QFileInfo(gameFolder(*g)).isDir())
        why = tr("%1 isn't installed.").arg(g->name);
    if (!why.isEmpty())
        emit failed(why);
    return why.isEmpty();
}

QVariantMap Mods::state(const QString &id, int) const
{
    const Game *g = m_games->find(id);
    if (!g)
        return {};
    const Shelf &s = *known(id);
    QVariantList mods;
    int count = 0, updates = 0;
    bool thunder = false, loader = false;
    QHash<QString, QStringList> needed;
    for (const Mod &m : s.mods)
        for (const QString &n : m.needs)
            needed[n] << m.name;
    for (const Mod &m : s.mods) {
        count += m.on;
        const bool update = !m.newest.isEmpty() && m.newest != m.stamp;
        updates += update;
        thunder |= packed(m) && m.on;
        loader |= m.on && isLoader(m);
        mods << QVariantMap{ { u"key"_s, m.key }, { u"site"_s, m.site }, { u"name"_s, m.name }, { u"by"_s, m.by }, { u"version"_s, m.version },
                             { u"update"_s, update }, { u"icon"_s, m.icon }, { u"page"_s, m.page }, { u"on"_s, m.on }, { u"automatic"_s, m.automatic },
                             { u"to"_s, m.to }, { u"neededBy"_s, needed.value(m.key) } };
    }
    QString note;
    if (thunder && s.on) {
        const Community *c = communityOf(id);
        if (!m_loaders.isEmpty() && !loader)
            note = tr("There's no mod loader yet, so these won't do anything. Look for it on Thunderstore: it's usually the most downloaded one.");
        else if (c && ModFiles::windowsOnly(c->loader) && gameFolder && g->source == "steam"_L1) {
            if (!m_wine.contains(id))
                m_wine.insert(id, hasProgram(gameFolder(*g)));
            if (!m_wine.value(id))
                note = tr("This is the Linux version of the game, and its mod loader is for the Windows one. In Steam, open Properties → Compatibility and choose a Proton version to get that.");
        }
    }
    QVariantMap out{ { u"on"_s, s.on }, { u"count"_s, count }, { u"updates"_s, updates }, { u"mods"_s, mods }, { u"note"_s, note },
                     { u"folder"_s, gameFolder ? gameFolder(*g) : QString() }, { u"options"_s, steamOptions(id) }, { u"missing"_s, m_missing.contains(id) },
                     { u"workshop"_s, m_workshop.value(id) }, { u"steam"_s, g->source == "steam"_L1 ? g->sourceId : QString() } };
    QVariantList profiles{ QVariantMap{ { u"id"_s, s.profile }, { u"name"_s, s.name }, { u"count"_s, s.mods.size() }, { u"active"_s, true } } };
    for (const Profile &p : s.others)
        profiles << QVariantMap{ { u"id"_s, p.id }, { u"name"_s, p.name }, { u"count"_s, p.mods.size() }, { u"active"_s, false } };
    // So that the list stays the same whichever is chosen
    std::sort(profiles.begin(), profiles.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(u"name"_s).toString().localeAwareCompare(b.toMap().value(u"name"_s).toString()) < 0;
    });
    out.insert(u"profiles"_s, profiles);
    out.insert(u"profile"_s, s.name);
    out.insert(u"next"_s, s.others.isEmpty() ? QString() : s.others.first().name); // when this one is removed
    out.insert(u"starts"_s, !arguments(id).isEmpty());
    out.insert(u"sharing"_s, m_sharing.contains(id));
    out.insert(u"code"_s, m_codes.value(id));
    if (const TaskPtr t = m_tasks.value(id)) {
        out.insert(u"step"_s, t->step);
        out.insert(u"progress"_s, t->progress);
        out.insert(u"title"_s, t->title);
        if (t->step == "asking"_L1) {
            QVariantList options;
            for (const Option &o : std::as_const(t->options))
                options << QVariantMap{ { u"label"_s, o.label }, { u"about"_s, o.about } };
            out.insert(u"question"_s, QVariantMap{ { u"kind"_s, t->kind }, { u"title"_s, t->title }, { u"options"_s, options } });
        }
    }
    return out;
}

QVariantMap Mods::site(const QString &id, const QString &site, int) const
{
    const Shelf &s = *known(id);
    const Link link = s.links.value(site);
    const SiteState st = m_sites.value(site + u' ' + id);
    QVariantList candidates;
    for (const Link &l : st.candidates)
        candidates << QVariantMap{ { u"id"_s, l.id }, { u"name"_s, l.name } };
    QString state = st.state, note = st.note;
    if (site == "modio"_L1 && m_modioKey.isEmpty())
        state = u"key"_s;
    return { { u"state"_s, state }, { u"id"_s, link.id }, { u"name"_s, link.name }, { u"note"_s, note }, { u"candidates"_s, candidates } };
}

QVariantMap Mods::results(const QString &id, const QString &site, int) const
{
    const Results r = m_results.value(site + u' ' + id);
    QSet<QString> have;
    for (const Mod &m : known(id)->mods)
        have << m.key;
    QVariantList items;
    for (const Item &i : r.items)
        items << QVariantMap{ { u"key"_s, i.key }, { u"name"_s, i.name }, { u"by"_s, i.by }, { u"about"_s, i.about }, { u"icon"_s, i.icon }, { u"page"_s, i.page },
                              { u"downloads"_s, i.downloads }, { u"likes"_s, i.likes }, { u"when"_s, i.when }, { u"installed"_s, have.contains(i.key) } };
    return { { u"state"_s, r.state }, { u"more"_s, r.more }, { u"items"_s, items } };
}

void Mods::open(const QString &id)
{
    const Game *g = m_games->find(id);
    if (!g)
        return;
    m_wine.remove(id);
    m_options.remove(id);
    if (g->source == "steam"_L1)
        readWorkshop(id);
    m_missing.remove(id);
    const Shelf &s = shelf(id);
    if (s.on && gameFolder && g->installed) {
        const QString root = gameFolder(*g);
        for (const QString &f : ModFiles::placed(folderOf(id) + "/placed"_L1))
            if (!QFileInfo::exists(root + u'/' + f)) {
                m_missing << id;
                break;
            }
    }
    if (idle(id))
        tellWine(id);
    if (Online::enabled()) {
        findSite(id, u"thunderstore"_s);
        check(id);
    }
    touch();
}

void Mods::openFolder(const QString &id) const
{
    if (const Game *g = m_games->find(id); g && gameFolder)
        QDesktopServices::openUrl(QUrl::fromLocalFile(gameFolder(*g)));
}

// ---- Thunderstore's own list of games

void Mods::json(const QUrl &url, const std::function<void(int, const QJsonDocument &)> &done, int tries)
{
    if (!Online::enabled()) {
        QMetaObject::invokeMethod(this, [done] { done(0, {}); }, Qt::QueuedConnection);
        return;
    }
    QPointer<Mods> me(this);
    m_online->get(url, [me, url, done, tries](int status, const QByteArray &body) {
        if (!me)
            return;
        if (status == 429 && tries > 1) // a profile with many mods asks a lot at once
            QTimer::singleShot(5000, me, [me, url, done, tries] { me->json(url, done, tries - 1); });
        else
            done(status, status == 200 ? QJsonDocument::fromJson(body) : QJsonDocument());
    });
}

void Mods::withSchema(const std::function<void()> &done)
{
    if (!m_communities.isEmpty()) {
        done();
        return;
    }
    m_waiting << done;
    if (m_schemaBusy)
        return;
    m_schemaBusy = true;
    const auto finish = [this] {
        m_schemaBusy = false;
        const auto waiting = std::exchange(m_waiting, {});
        for (const auto &w : waiting)
            w();
    };
    const QString path = Stores::dataFolder(u"mods/thunderstore.json"_s);
    const auto kept = [this, path] {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly))
            readSchema(f.readAll());
    };
    if (QFileInfo(path).lastModified().daysTo(QDateTime::currentDateTime()) < 7 && QFileInfo::exists(path)) {
        kept();
        if (!m_communities.isEmpty()) {
            finish();
            return;
        }
    }
    QPointer<Mods> me(this);
    m_online->get(QUrl(Online::address(u"thunderstore"_s, u"/api/experimental/schema/dev/latest/"_s)), [this, me, path, kept, finish](int status, const QByteArray &body) {
        if (!me)
            return;
        if (status == 200)
            readSchema(body);
        if (m_communities.isEmpty()) {
            kept(); // an old one is better than none
        } else {
            QDir().mkpath(QFileInfo(path).path());
            QSaveFile f(path);
            if (f.open(QIODevice::WriteOnly)) {
                f.write(body);
                f.commit();
            }
        }
        finish();
    });
}

void Mods::readSchema(const QByteArray &data)
{
    const QJsonObject all = QJsonDocument::fromJson(data).object(), games = all.value("games"_L1).toObject(), listed = all.value("communities"_L1).toObject();
    m_communities.clear();
    m_loaders.clear();
    for (auto it = games.begin(); it != games.end(); ++it) {
        const QJsonObject g = it->toObject();
        if (!g.value("thunderstore"_L1).isObject() && !listed.contains(it.key()))
            continue;
        Community c;
        c.label = it.key();
        c.name = g.value("meta"_L1).toObject().value("displayName"_L1).toString();
        const auto apps = [&c](const QJsonValue &from) {
            for (const QJsonValue &d : from.toArray())
                if (d.toObject().value("platform"_L1).toString().startsWith("steam"_L1))
                    c.steam << d.toObject().value("identifier"_L1).toString();
        };
        for (const QJsonValue &v : g.value("r2modman"_L1).toArray()) {
            const QJsonObject r = v.toObject();
            if (r.value("gameInstanceType"_L1).toString() == "server"_L1)
                continue;
            c.loader = r.value("packageLoader"_L1).toString();
            c.rules = ModFiles::rules(r.value("installRules"_L1).toArray());
            if (c.rules.isEmpty())
                c.rules = ModFiles::ownRules(c.loader);
            c.data = r.value("dataFolderName"_L1).toString();
            // Some games are in a folder of their folder, like "Hades II/Ship"
            c.base = r.value("steamFolderName"_L1).toString().replace(u'\\', u'/').section(u'/', 1);
            for (const QJsonValue &e : r.value("relativeFileExclusions"_L1).toArray())
                c.leftOut << e.toString();
            apps(r.value("distributions"_L1));
            break;
        }
        apps(g.value("distributions"_L1));
        m_communities << c;
    }
    for (const QJsonValue &v : all.value("modloaderPackages"_L1).toArray()) {
        const QJsonObject o = v.toObject();
        m_loaders.insert(o.value("packageId"_L1).toString().toLower(), { o.value("loader"_L1).toString(), o.value("rootFolder"_L1).toString() });
    }
}

const Mods::Community *Mods::communityOf(const QString &id) const
{
    const QString label = known(id)->links.value(u"thunderstore"_s).id;
    for (const Community &c : m_communities)
        if (c.label == label)
            return &c;
    return nullptr;
}

// ---- Finding a game on the sites

void Mods::findSite(const QString &id, const QString &site, const QString &typed)
{
    const Game *g = m_games->find(id);
    if (!g)
        return;
    const QString at = site + u' ' + id, name = typed.trimmed().isEmpty() ? g->name : typed.trimmed(), plain = Online::plainName(name);
    SiteState &st = m_sites[at];
    if (st.state == "loading"_L1)
        return;
    if (!Online::enabled()) {
        st = { u"failed"_s, tr("“Look games up online” is turned off in Settings."), {} };
        touch();
        return;
    }
    if (site == "modio"_L1 && m_modioKey.isEmpty())
        return;
    const bool linked = typed.trimmed().isEmpty() && !shelf(id).links.value(site).id.isEmpty();
    if (linked && site != "thunderstore"_L1) {
        st.state = u"ready"_s;
        touch();
        return;
    }
    if (linked && st.state == "ready"_L1)
        return;
    st = { u"loading"_s, {}, {} };
    touch();
    const bool automatic = typed.trimmed().isEmpty();
    const auto settle = [this, id, at, site, plain, automatic](const QList<Link> &found, bool reached) {
        SiteState &st = m_sites[at];
        st.candidates = found;
        st.state = !reached ? u"failed"_s : u"none"_s;
        st.note = reached ? QString() : tr("It couldn't be reached.");
        QList<Link> same;
        for (const Link &l : found)
            if (Online::plainName(l.name) == plain)
                same << l;
        if (automatic && same.size() == 1) { // otherwise it's being chosen by hand
            chooseSite(id, site, same.first().id, same.first().name);
            return;
        }
        touch();
    };
    if (site == "thunderstore"_L1) {
        withSchema([this, id, at, settle, linked, typed, plain] {
            if (m_communities.isEmpty()) {
                settle({}, false);
                return;
            }
            const Community *c = linked ? communityOf(id) : nullptr;
            const QString app = m_online->steamIdOf(id);
            QList<Link> close;
            for (const Community &o : std::as_const(m_communities)) {
                if (!c && typed.isEmpty() && !app.isEmpty() && o.steam.contains(app))
                    c = &o;
                if (!plain.isEmpty() && Online::plainName(o.name).contains(plain))
                    close << Link{ o.label, o.name };
            }
            if (c)
                chooseSite(id, u"thunderstore"_s, c->label, c->name);
            else
                settle(typed.isEmpty() ? QList<Link>(close.size() == 1 ? close : QList<Link>()) : close.mid(0, 20), true);
        });
        return;
    }
    if (site == "gamebanana"_L1) {
        QUrl url(Online::address(u"gamebanana"_s, u"/Util/Search/Results"_s));
        url.setQuery(QUrlQuery{ { u"_sModelName"_s, u"Game"_s }, { u"_sOrder"_s, u"best_match"_s }, { u"_sSearchString"_s, QString::fromLatin1(QUrl::toPercentEncoding(name)) } });
        json(url, [settle](int status, const QJsonDocument &doc) {
            QList<Link> found;
            for (const QJsonValue &v : doc.object().value("_aRecords"_L1).toArray()) {
                const QJsonObject o = v.toObject();
                if (o.value("_sModelName"_L1).toString(u"Game"_s) == "Game"_L1)
                    found << Link{ QString::number(o.value("_idRow"_L1).toInteger()), o.value("_sName"_L1).toString() };
            }
            settle(found.mid(0, 20), status == 200);
        });
        return;
    }
    json(modio(u"/games"_s, { { u"_q"_s, name }, { u"_limit"_s, u"20"_s } }), [settle](int status, const QJsonDocument &doc) {
        QList<Link> found;
        for (const QJsonValue &v : doc.object().value("data"_L1).toArray())
            found << Link{ QString::number(v.toObject().value("id"_L1).toInteger()), v.toObject().value("name"_L1).toString() };
        settle(found, status == 200);
    });
}

void Mods::chooseSite(const QString &id, const QString &site, const QString &there, const QString &name)
{
    const QString at = site + u' ' + id;
    Shelf &s = shelf(id);
    const Link before = s.links.value(site);
    s.links.insert(site, { there, name });
    if (before.id != there) {
        m_results.remove(at);
        // Only kept with something worth keeping: a game that was looked at leaves no files
        if (!s.mods.isEmpty() || site != "thunderstore"_L1)
            save(id);
    }
    SiteState st{ u"ready"_s, {}, {} };
    if (site == "thunderstore"_L1) {
        if (const Community *c = communityOf(id); c && c->loader.isEmpty())
            st = { u"other"_s, tr("Thunderstore doesn't say how mods for %1 are put together. Their pages may, and Installed can add a file.").arg(c->name), {} };
        else if (c && !ModFiles::knows(c->loader))
            st = { u"other"_s, tr("Mods for %1 use a mod loader that Pelihalli can't set up. r2modman can.").arg(c->name), {} };
    }
    m_sites.insert(at, st);
    touch();
}

// ---- Looking through a site

QUrl Mods::modioAddress(const QString &typed)
{
    QString t = typed.trimmed();
    if (!t.contains("://"_L1))
        t.prepend("https://"_L1);
    QUrl url(t);
    const bool test = !qEnvironmentVariable("PELIHALLI_ONLINE_API").isEmpty();
    // The key goes along with every question, so it isn't sent anywhere else
    if (!test && (url.scheme() != "https"_L1 || !(url.host().endsWith(".modapi.io"_L1) || url.host() == "api.mod.io"_L1)))
        return {};
    QString path = url.path();
    while (path.endsWith(u'/'))
        path.chop(1);
    url.setPath(path.isEmpty() ? u"/v1"_s : path);
    url.setQuery(QString());
    url.setUserInfo({});
    return url;
}

QUrl Mods::modio(const QString &path, QList<std::pair<QString, QString>> query) const
{
    QUrl url(m_modioPath + path);
    QUrlQuery q;
    q.addQueryItem(u"api_key"_s, QString::fromLatin1(QUrl::toPercentEncoding(m_modioKey)));
    for (const auto &[k, v] : std::as_const(query))
        q.addQueryItem(k, QString::fromLatin1(QUrl::toPercentEncoding(v)));
    url.setQuery(q);
    return url;
}

void Mods::browse(const QString &id, const QString &site, const QString &text, const QString &sort, bool more)
{
    const QString at = site + u' ' + id, there = shelf(id).links.value(site).id;
    Results &r = m_results[at];
    if (there.isEmpty() || (more && (!r.more || r.state == "loading"_L1)))
        return;
    if (!more)
        r = { {}, text.trimmed(), sort, {}, 0, false, r.asked };
    r.state = u"loading"_s;
    const int asked = ++r.asked, page = r.page + 1;
    touch();
    const auto take = [this, at, asked, page](bool reached, const QList<Item> &items, bool more) {
        Results &r = m_results[at];
        if (r.asked != asked)
            return;
        r.state = reached ? u"ready"_s : u"failed"_s;
        if (reached) {
            r.page = page;
            r.more = more;
            for (const Item &i : items)
                if (std::none_of(r.items.cbegin(), r.items.cend(), [&i](const Item &o) { return o.key == i.key; }))
                    r.items << i;
        }
        touch();
    };
    const QString q = r.text;
    const auto encoded = [](const QString &t) { return QString::fromLatin1(QUrl::toPercentEncoding(t)); };
    const auto when = [](const QJsonValue &v) { return QDateTime::fromString(v.toString(), Qt::ISODateWithMs).toSecsSinceEpoch(); };

    if (site == "thunderstore"_L1) {
        QUrl url(Online::address(u"thunderstore"_s, "/api/cyberstorm/listing/"_L1 + there + u'/'));
        url.setQuery(QUrlQuery{ { u"q"_s, encoded(q) }, { u"page"_s, QString::number(page) }, { u"nsfw"_s, u"false"_s }, { u"deprecated"_s, u"false"_s },
                                { u"ordering"_s, sort == "updated"_L1 ? u"last-updated"_s : sort == "new"_L1 ? u"newest"_s : u"most-downloaded"_s } });
        json(url, [take, there, when](int status, const QJsonDocument &doc) {
            QList<Item> items;
            for (const QJsonValue &v : doc.object().value("results"_L1).toArray()) {
                const QJsonObject o = v.toObject();
                const QString by = o.value("namespace"_L1).toString(), name = o.value("name"_L1).toString();
                items << Item{ "ts:"_L1 + by + u'-' + name, titled(name), by, o.value("description"_L1).toString(), o.value("icon_url"_L1).toString(),
                               u"https://thunderstore.io/c/%1/p/%2/%3/"_s.arg(there, by, name), o.value("download_count"_L1).toInteger(-1),
                               o.value("rating_count"_L1).toInteger(-1), when(o.value("last_updated"_L1)) };
            }
            take(status == 200, items, !doc.object().value("next"_L1).toString().isEmpty());
        });
        return;
    }
    if (site == "gamebanana"_L1) {
        QUrl url;
        if (!q.isEmpty()) {
            url = QUrl(Online::address(u"gamebanana"_s, u"/Util/Search/Results"_s));
            url.setQuery(QUrlQuery{ { u"_sModelName"_s, u"Mod"_s }, { u"_sOrder"_s, u"best_match"_s }, { u"_idGameRow"_s, there },
                                    { u"_sSearchString"_s, encoded(q) }, { u"_nPage"_s, QString::number(page) } });
        } else {
            url = QUrl(Online::address(u"gamebanana"_s, u"/Mod/Index"_s));
            url.setQuery(QUrlQuery{ { u"_nPerpage"_s, QString::number(perPage) }, { u"_aFilters[Generic_Game]"_s, there }, { u"_nPage"_s, QString::number(page) },
                                    { u"_sSort"_s, sort == "updated"_L1 ? u"Generic_LatestModified"_s : sort == "new"_L1 ? u"Generic_Newest"_s : u"Generic_MostDownloaded"_s } });
        }
        json(url, [take](int status, const QJsonDocument &doc) {
            QList<Item> items;
            for (const QJsonValue &v : doc.object().value("_aRecords"_L1).toArray()) {
                const QJsonObject o = v.toObject();
                const QString shown = o.value("_sInitialVisibility"_L1).toString();
                if (o.value("_sModelName"_L1).toString(u"Mod"_s) != "Mod"_L1 || !o.value("_bHasFiles"_L1).toBool(true) || shown == "hide"_L1)
                    continue;
                const QJsonObject image = o.value("_aPreviewMedia"_L1).toObject().value("_aImages"_L1).toArray().first().toObject();
                const QString file = image.value("_sFile220"_L1).toString(image.value("_sFile"_L1).toString()), n = QString::number(o.value("_idRow"_L1).toInteger());
                items << Item{ "gb:"_L1 + n, o.value("_sName"_L1).toString(), o.value("_aSubmitter"_L1).toObject().value("_sName"_L1).toString(),
                               o.value("_aRootCategory"_L1).toObject().value("_sName"_L1).toString(),
                               file.isEmpty() || shown == "warn"_L1 ? QString() : image.value("_sBaseUrl"_L1).toString() + u'/' + file,
                               "https://gamebanana.com/mods/"_L1 + n, -1, o.value("_nLikeCount"_L1).toInteger(-1), o.value("_tsDateModified"_L1).toInteger() };
            }
            const QJsonObject meta = doc.object().value("_aMetadata"_L1).toObject();
            take(status == 200, items, !doc.object().value("_aRecords"_L1).toArray().isEmpty() && !meta.value("_bIsComplete"_L1).toBool(true));
        });
        return;
    }
    json(modio("/games/"_L1 + there + "/mods"_L1, { { u"_q"_s, q }, { u"_limit"_s, QString::number(perPage) }, { u"_offset"_s, QString::number((page - 1) * perPage) },
               { u"_sort"_s, sort == "updated"_L1 ? u"-date_updated"_s : sort == "new"_L1 ? u"-date_live"_s : u"-downloads_total"_s } }),
         [take, page](int status, const QJsonDocument &doc) {
        QList<Item> items;
        for (const QJsonValue &v : doc.object().value("data"_L1).toArray()) {
            const QJsonObject o = v.toObject(), stats = o.value("stats"_L1).toObject();
            items << Item{ "mi:"_L1 + QString::number(o.value("id"_L1).toInteger()), o.value("name"_L1).toString(), o.value("submitted_by"_L1).toObject().value("username"_L1).toString(),
                           o.value("summary"_L1).toString().simplified(), o.value("maturity_option"_L1).toInt() ? QString() : o.value("logo"_L1).toObject().value("thumb_320x180"_L1).toString(),
                           o.value("profile_url"_L1).toString(), stats.value("downloads_total"_L1).toInteger(-1), stats.value("ratings_positive"_L1).toInteger(-1),
                           o.value("date_updated"_L1).toInteger() };
        }
        take(status == 200, items, page * perPage < doc.object().value("result_total"_L1).toInteger());
    });
}

void Mods::setModio(const QString &path, const QString &key)
{
    const QString k = key.trimmed();
    if (path.trimmed().isEmpty() && k.isEmpty()) {
        if (!Secrets::write(modioSecret, {}))
            emit failed(tr("The key couldn't be removed."));
        m_modioKey.clear();
        m_modioPath.clear();
        emit keysChanged();
        touch();
        return;
    }
    const QUrl url = modioAddress(path);
    if (!url.isValid() || k.isEmpty() || m_modioChecking) {
        if (!m_modioChecking)
            emit failed(tr("The address looks like https://u-12345.modapi.io/v1. mod.io shows it next to the key."));
        return;
    }
    m_modioChecking = true;
    emit keysChanged();
    const QString oldPath = std::exchange(m_modioPath, url.toString()), oldKey = std::exchange(m_modioKey, k);
    const QUrl trial = modio(u"/games"_s, { { u"_limit"_s, u"1"_s } });
    m_modioPath = oldPath;
    m_modioKey = oldKey;
    json(trial, [this, url, k](int status, const QJsonDocument &doc) {
        m_modioChecking = false;
        if (status == 200 && doc.object().contains("data"_L1)) {
            if (Secrets::write(modioSecret, url.toString() + u'\n' + k)) {
                m_modioPath = url.toString();
                m_modioKey = k;
                emit message(tr("Mods can come from mod.io now."));
            } else {
                emit failed(tr("The key couldn't be saved."));
            }
        } else {
            // The address has the key in it, so no more than this is said
            emit failed(status == 401 || status == 403 ? tr("mod.io didn't accept the key.") : !Online::enabled() ? tr("“Look games up online” is turned off in Settings.") : tr("mod.io couldn't be reached at that address."));
        }
        emit keysChanged();
        touch();
    });
}

// ---- Steam Workshop

void Mods::readWorkshop(const QString &id)
{
    const Game *g = m_games->find(id);
    if (!g || !gameFolder)
        return;
    // …/steamapps/common/Game
    const QString apps = QDir::cleanPath(gameFolder(*g) + "/../.."_L1);
    const Vdf file = Vdf::load(apps + "/workshop/appworkshop_"_L1 + g->sourceId + ".acf"_L1);
    const Vdf &items = file[u"AppWorkshop"][u"WorkshopItemsInstalled"];
    QHash<QString, QVariantMap> before;
    for (const QVariant &v : m_workshop.value(id))
        before.insert(v.toMap().value(u"id"_s).toString(), v.toMap());
    QVariantList list;
    QUrlQuery ask;
    int unnamed = 0;
    for (const Vdf &i : items.children) {
        QVariantMap m = before.value(i.name, { { u"name"_s, QString() }, { u"icon"_s, QString() } });
        m.insert(u"id"_s, i.name);
        m.insert(u"size"_s, i.number(u"size"));
        m.insert(u"when"_s, i.number(u"timeupdated"));
        if (m.value(u"name"_s).toString().isEmpty() && unnamed < 100)
            ask.addQueryItem(u"publishedfileids[%1]"_s.arg(unnamed++), i.name);
        list << m;
    }
    m_workshop.insert(id, list);
    if (!unnamed || !Online::enabled())
        return;
    ask.addQueryItem(u"itemcount"_s, QString::number(unnamed));
    QNetworkRequest r{ QUrl(Online::address(u"steam"_s, u"/ISteamRemoteStorage/GetPublishedFileDetails/v1/"_s)) };
    r.setHeader(QNetworkRequest::ContentTypeHeader, u"application/x-www-form-urlencoded"_s);
    r.setTransferTimeout(20000);
    QNetworkReply *reply = m_net.post(r, ask.toString(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply, id] {
        reply->deleteLater();
        QHash<QString, QJsonObject> found;
        for (const QJsonValue &v : QJsonDocument::fromJson(reply->readAll()).object().value("response"_L1).toObject().value("publishedfiledetails"_L1).toArray())
            found.insert(v.toObject().value("publishedfileid"_L1).toString(), v.toObject());
        QVariantList &list = m_workshop[id];
        for (QVariant &v : list) {
            QVariantMap m = v.toMap();
            if (const QJsonObject o = found.value(m.value(u"id"_s).toString()); !o.isEmpty()) {
                m.insert(u"name"_s, o.value("title"_L1).toString());
                m.insert(u"icon"_s, o.value("preview_url"_L1).toString());
                v = m;
            }
        }
        std::stable_sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap().value(u"name"_s).toString().localeAwareCompare(b.toMap().value(u"name"_s).toString()) < 0;
        });
        touch();
    });
}

// ---- Newer versions

void Mods::check(const QString &id)
{
    const Shelf &s = shelf(id);
    if (s.mods.isEmpty() || nowSecs() - m_checked.value(id) < checkEvery)
        return;
    m_checked.insert(id, nowSecs());
    const auto found = [this, id](const QString &key, const QString &newest) {
        for (Mod &m : shelf(id).mods)
            if (m.key == key && m.newest != newest && !newest.isEmpty()) {
                m.newest = newest;
                save(id);
                touch();
            }
    };
    for (const Mod &m : s.mods) {
        const QString key = m.key, stamp = m.stamp;
        if (m.site == "thunderstore"_L1) {
            const QString full = key.mid(3);
            json(QUrl(Online::address(u"thunderstore"_s, "/api/experimental/package/"_L1 + owner(full) + u'/' + full.section(u'-', -1) + u'/')),
                 [found, key](int, const QJsonDocument &doc) { found(key, doc.object().value("latest"_L1).toObject().value("version_number"_L1).toString()); });
        } else if (m.site == "gamebanana"_L1) {
            json(QUrl(Online::address(u"gamebanana"_s, "/Mod/"_L1 + key.mid(3) + "/DownloadPage"_L1)), [found, key, stamp](int, const QJsonDocument &doc) {
                // Files of one mod can be variants of each other, so it's only sure when the one here was taken away
                const QJsonArray files = doc.object().value("_aFiles"_L1).toArray();
                qint64 newest = 0;
                QString at;
                for (const QJsonValue &v : files) {
                    const QString n = QString::number(v.toObject().value("_idRow"_L1).toInteger());
                    if (n == stamp)
                        return;
                    if (const qint64 when = v.toObject().value("_tsDateAdded"_L1).toInteger(); when >= newest) {
                        newest = when;
                        at = n;
                    }
                }
                found(key, at);
            });
        } else if (m.site == "modio"_L1 && hasModio()) {
            json(modio("/games/"_L1 + s.links.value(u"modio"_s).id + "/mods/"_L1 + key.mid(3)), [found, key](int, const QJsonDocument &doc) {
                if (const qint64 n = doc.object().value("modfile"_L1).toObject().value("id"_L1).toInteger())
                    found(key, QString::number(n));
            });
        }
    }
}

// ---- Getting mods

Mods::TaskPtr Mods::begin(const QString &id, const QString &title)
{
    auto t = std::make_shared<Task>();
    t->game = id;
    t->title = title;
    t->profile = shelf(id).profile;
    m_tasks.insert(id, t);
    m_codes.remove(id); // it's for the profile as it was
    touch();
    return t;
}

void Mods::end(const TaskPtr &t, const QString &error)
{
    if (m_tasks.value(t->game) != t)
        return;
    m_tasks.remove(t->game);
    t->cancelled = true; // answers that are still on their way are for nothing
    if (t->reply)
        t->reply->abort();
    if (t->process) {
        t->process->kill();
        t->process->waitForFinished(1000);
    }
    // What was unpacked for nothing
    for (const QFileInfo &f : QDir(folderOf(t->game, t->profile) + "/files"_L1).entryInfoList({ u"*.new"_s }, QDir::Dirs | QDir::NoDotAndDotDot))
        QDir(f.filePath()).removeRecursively();
    QDir(folderOf(t->game) + "/download"_L1).removeRecursively();
    if (!error.isEmpty())
        emit failed(error);
    else if (!t->said.isEmpty())
        emit message(t->said);
    touch();
    if (!m_queue.isEmpty())
        QMetaObject::invokeMethod(this, &Mods::nextUpdate, Qt::QueuedConnection);
}

void Mods::cancel(const QString &id)
{
    const TaskPtr t = m_tasks.value(id);
    if (!t || t->step == "placing"_L1) // that's quick, and shouldn't stop half way
        return;
    t->said.clear();
    end(t, {});
}

void Mods::install(const QString &id, const QString &key)
{
    if (!usable(id))
        return;
    if (key.startsWith("ts:"_L1)) {
        const Community *c = communityOf(id);
        if (!c || !ModFiles::knows(c->loader)) {
            emit failed(tr("Pelihalli can't set up mods from Thunderstore for this game."));
            return;
        }
    }
    QString title = key.mid(3);
    for (const Results &r : std::as_const(m_results))
        for (const Item &i : r.items)
            if (i.key == key)
                title = i.name;
    const TaskPtr t = begin(id, title);
    look(t, key, false);
}

void Mods::update(const QString &id, const QString &key)
{
    if (!usable(id))
        return;
    QList<Mod> which;
    for (const Mod &m : shelf(id).mods)
        if (m.key == key || (key.isEmpty() && !m.newest.isEmpty() && m.newest != m.stamp))
            which << m;
    if (which.isEmpty())
        return;
    const TaskPtr t = begin(id, which.size() == 1 ? which.first().name : tr("%n mod(s)", nullptr, int(which.size())));
    ++t->pending; // so that it isn't done after the first one
    for (const Mod &m : std::as_const(which))
        look(t, m.key, m.automatic);
    done(t);
}

void Mods::done(const TaskPtr &t)
{
    if (--t->pending == 0 && !t->cancelled)
        looked(t);
}

void Mods::look(const TaskPtr &t, const QString &key, bool automatic)
{
    if (t->seen.contains(key))
        return;
    t->seen << key;
    ++t->pending;
    if (key.startsWith("ts:"_L1))
        withSchema([this, t, key, automatic] { lookThunderstore(t, key, automatic); });
    else if (key.startsWith("gb:"_L1))
        lookGameBanana(t, key);
    else
        lookModio(t, key);
}

void Mods::lookThunderstore(const TaskPtr &t, const QString &key, bool automatic)
{
    const QString full = key.mid(3);
    json(QUrl(Online::address(u"thunderstore"_s, "/api/experimental/package/"_L1 + owner(full) + u'/' + full.section(u'-', -1) + u'/'
              + (t->versions.contains(key) ? t->versions.value(key) + u'/' : QString()))),
         [this, t, key, full, automatic](int, const QJsonDocument &doc) {
        if (t->cancelled)
            return;
        // One version is answered as it is
        const QJsonObject latest = t->versions.contains(key) ? doc.object() : doc.object().value("latest"_L1).toObject();
        const QUrl url(latest.value("download_url"_L1).toString());
        if (!trusted(url)) {
            t->missing << full;
            done(t);
            return;
        }
        Fetch f;
        f.mod = { key, u"thunderstore"_s, titled(full.section(u'-', -1)), owner(full), latest.value("version_number"_L1).toString(), {}, latest.value("icon"_L1).toString(),
                  u"https://thunderstore.io/c/%1/p/%2/%3/"_s.arg(shelf(t->game).links.value(u"thunderstore"_s).id, owner(full), full.section(u'-', -1)), {}, {}, {}, {}, true, automatic };
        f.mod.stamp = f.mod.newest = f.mod.version;
        f.mod.on = !t->off.contains(key);
        f.url = url;
        f.file = full + ".zip"_L1;
        for (const QJsonValue &v : latest.value("dependencies"_L1).toArray()) {
            const QString needed = v.toString(), package = needed.section(u'-', 0, -2), version = needed.section(u'-', -1);
            // r2modman is itself in the list of some mods
            if (package.isEmpty() || !package.contains(u'-') || package.compare("ebkr-r2modman"_L1, Qt::CaseInsensitive) == 0)
                continue;
            const QString k = "ts:"_L1 + package;
            f.mod.needs << k;
            if (t->import) // everything is in the list already
                continue;
            const Shelf &s = shelf(t->game);
            const auto have = std::find_if(s.mods.begin(), s.mods.end(), [&k](const Mod &m) { return m.key == k; });
            if (have == s.mods.end() || newer(version, have->version))
                look(t, k, have == s.mods.end() || have->automatic);
        }
        if (m_loaders.contains(full.toLower()))
            t->list.prepend(f);
        else
            t->list << f;
        done(t);
    });
}

void Mods::lookGameBanana(const TaskPtr &t, const QString &key)
{
    json(QUrl(Online::address(u"gamebanana"_s, "/Mod/"_L1 + key.mid(3) + "/ProfilePage"_L1)), [this, t, key](int, const QJsonDocument &doc) {
        if (t->cancelled)
            return;
        const QJsonObject o = doc.object();
        Fetch f;
        const QJsonObject image = o.value("_aPreviewMedia"_L1).toObject().value("_aImages"_L1).toArray().first().toObject();
        const QString picture = image.value("_sFile220"_L1).toString(image.value("_sFile"_L1).toString());
        f.mod = { key, u"gamebanana"_s, o.value("_sName"_L1).toString(), o.value("_aSubmitter"_L1).toObject().value("_sName"_L1).toString(), {}, {},
                  picture.isEmpty() ? QString() : image.value("_sBaseUrl"_L1).toString() + u'/' + picture, "https://gamebanana.com/mods/"_L1 + key.mid(3), {}, {}, {}, {}, true, false };
        if (f.mod.name.isEmpty()) {
            t->missing << t->title;
            done(t);
            return;
        }
        json(QUrl(Online::address(u"gamebanana"_s, "/Mod/"_L1 + key.mid(3) + "/DownloadPage"_L1)), [this, t, f](int, const QJsonDocument &doc) {
            if (t->cancelled)
                return;
            QList<Option> options;
            for (const QJsonValue &v : doc.object().value("_aFiles"_L1).toArray()) {
                const QJsonObject o = v.toObject();
                const QUrl url(o.value("_sDownloadUrl"_L1).toString());
                const QString checked = o.value("_sAvResult"_L1).toString();
                if (!trusted(url) || (!checked.isEmpty() && checked != "clean"_L1 && o.value("_sAvState"_L1).toString() == "done"_L1))
                    continue;
                Fetch one = f;
                one.url = url;
                one.file = o.value("_sFile"_L1).toString();
                one.size = o.value("_nFilesize"_L1).toInteger();
                one.md5 = o.value("_sMd5Checksum"_L1).toString();
                one.mod.stamp = one.mod.newest = QString::number(o.value("_idRow"_L1).toInteger());
                const QString date = QLocale().toString(QDateTime::fromSecsSinceEpoch(o.value("_tsDateAdded"_L1).toInteger()).date(), QLocale::ShortFormat);
                one.mod.version = o.value("_sVersion"_L1).toString();
                if (one.mod.version.isEmpty())
                    one.mod.version = date;
                const QString about = o.value("_sDescription"_L1).toString().simplified();
                options << Option{ about.isEmpty() ? one.file : about, one.file + u" · "_s + size(one.size) + u" · "_s + date, one, {} };
            }
            if (options.isEmpty()) {
                t->missing << f.mod.name;
            } else if (options.size() == 1) {
                t->list << options.first().fetch;
            } else if (t->kind.isEmpty() && !t->quiet) {
                choose(t, u"file"_s, options); // goes on in answer()
                return;
            } else { // of several updates, only one can ask
                t->unsure << f.mod.name;
            }
            done(t);
        });
    });
}

void Mods::lookModio(const TaskPtr &t, const QString &key)
{
    const QString game = shelf(t->game).links.value(u"modio"_s).id;
    json(modio("/games/"_L1 + game + "/mods/"_L1 + key.mid(3)), [this, t, key, game](int, const QJsonDocument &doc) {
        if (t->cancelled)
            return;
        const QJsonObject o = doc.object(), file = o.value("modfile"_L1).toObject();
        const QUrl url(file.value("download"_L1).toObject().value("binary_url"_L1).toString());
        if (!trusted(url) || file.value("virus_positive"_L1).toInt() != 0) {
            t->missing << (o.value("name"_L1).toString().isEmpty() ? t->title : o.value("name"_L1).toString());
            done(t);
            return;
        }
        Fetch f;
        f.mod = { key, u"modio"_s, o.value("name"_L1).toString(), o.value("submitted_by"_L1).toObject().value("username"_L1).toString(), file.value("version"_L1).toString(),
                  QString::number(file.value("id"_L1).toInteger()), o.value("logo"_L1).toObject().value("thumb_320x180"_L1).toString(), o.value("profile_url"_L1).toString(), {}, {}, {}, {}, true, false };
        f.mod.newest = f.mod.stamp;
        f.url = url;
        f.file = file.value("filename"_L1).toString();
        f.size = file.value("filesize"_L1).toInteger();
        f.md5 = file.value("filehash"_L1).toObject().value("md5"_L1).toString();
        t->list << f;
        if (!o.value("dependencies"_L1).toBool()) {
            done(t);
            return;
        }
        json(modio("/games/"_L1 + game + "/mods/"_L1 + key.mid(3) + "/dependencies"_L1), [this, t, key](int, const QJsonDocument &doc) {
            if (t->cancelled)
                return;
            QStringList needs;
            for (const QJsonValue &v : doc.object().value("data"_L1).toArray())
                needs << "mi:"_L1 + QString::number(v.toObject().value("mod_id"_L1).toInteger());
            for (Fetch &f : t->list)
                if (f.mod.key == key)
                    f.mod.needs = needs;
            const QList<Mod> have = shelf(t->game).mods;
            for (const QString &n : std::as_const(needs))
                if (std::none_of(have.begin(), have.end(), [&n](const Mod &m) { return m.key == n; }))
                    look(t, n, true);
            for (Fetch &f : t->list)
                f.mod.automatic |= f.mod.key != key && needs.contains(f.mod.key);
            done(t);
        });
    });
}

void Mods::choose(const TaskPtr &t, const QString &kind, const QList<Option> &options)
{
    t->kind = kind;
    t->options = options;
    t->step = u"asking"_s;
    touch();
}

void Mods::answer(const QString &id, int option)
{
    const TaskPtr t = m_tasks.value(id);
    if (!t || t->step != "asking"_L1 || option < 0 || option >= t->options.size())
        return;
    const Option o = t->options.at(option);
    t->options.clear();
    if (t->kind == "file"_L1) {
        t->step = u"looking"_s;
        t->list << o.fetch;
        touch();
        done(t);
        return;
    }
    Fetch &f = t->list.first();
    f.mod.strip = o.place.strip;
    f.mod.to = o.place.to;
    shelf(id).last = o.place.to.isEmpty() ? u"."_s : o.place.to;
    t->done << t->list.takeFirst();
    next(t);
}

void Mods::answerFolder(const QString &id, const QString &folder)
{
    const TaskPtr t = m_tasks.value(id);
    const Game *g = m_games->find(id);
    if (!t || !g || t->step != "asking"_L1 || t->kind != "place"_L1 || t->options.isEmpty())
        return;
    const QString root = QFileInfo(gameFolder(*g)).canonicalFilePath(), chosen = QFileInfo(folder).canonicalFilePath();
    if (chosen != root && !chosen.startsWith(root + u'/')) {
        emit failed(tr("Choose a folder inside of the game's own: %1").arg(root));
        return;
    }
    t->options = { Option{ {}, {}, {}, { {}, chosen.mid(root.size() + 1) } } };
    answer(id, 0);
}

void Mods::looked(const TaskPtr &t)
{
    if (t->list.isEmpty() && !t->done.isEmpty()) { // a file of the user's, which is unpacked already
        if (!t->missing.isEmpty())
            emit failed(tr("%1 couldn't be found, but other mods need it.").arg(t->missing.join(u", "_s)));
        next(t);
        return;
    }
    if (!t->unsure.isEmpty() && !t->list.isEmpty())
        emit failed(tr("%1 has several files now. Update it by itself to choose one.").arg(t->unsure.join(u", "_s)));
    if (t->list.isEmpty()) {
        end(t, !t->unsure.isEmpty() ? tr("%1 has several files now. Update it by itself to choose one.").arg(t->unsure.join(u", "_s))
               : t->missing.isEmpty() ? tr("There's nothing to download for %1.").arg(t->title) : tr("%1 couldn't be downloaded. Look at its page for what's wrong.").arg(t->missing.join(u", "_s)));
        return;
    }
    if (!t->missing.isEmpty())
        emit failed(t->import ? tr("%1 isn't on Thunderstore any more, so it's left out.").arg(t->missing.join(u", "_s)) : tr("%1 couldn't be found, but other mods need it.").arg(t->missing.join(u", "_s)));
    qint64 all = 0;
    for (const Fetch &f : std::as_const(t->list))
        all += f.size;
    QDir().mkpath(folderOf(t->game, t->profile) + "/files"_L1);
    if (all * 3 > QStorageInfo(folderOf(t->game)).bytesAvailable()) { // as downloaded, unpacked and in the game
        end(t, tr("There isn't enough space for %1.").arg(t->title));
        return;
    }
    if (t->said.isEmpty())
        t->said = t->list.size() > 1 ? tr("%1 is installed, with %n other(s) that it needs", nullptr, int(t->list.size()) - 1).arg(t->title) : tr("%1 is installed").arg(t->title);
    next(t);
}

void Mods::next(const TaskPtr &t)
{
    if (t->cancelled)
        return;
    if (t->list.isEmpty()) {
        settle(t);
        return;
    }
    const Fetch f = t->list.first();
    const int count = int(t->done.size() + t->list.size()), before = int(t->done.size());
    t->step = u"downloading"_s;
    t->progress = double(before) / count;
    touch();
    const QString folder = folderOf(t->game) + "/download"_L1, path = folder + u'/' + plainFile(f.file.isEmpty() ? u"mod.zip"_s : f.file);
    QDir().mkpath(folder);
    if (f.url.isLocalFile()) { // the user's own, which stays as it is
        QPointer<Mods> me(this);
        QThreadPool::globalInstance()->start([me, t, path, from = f.url.toLocalFile()] {
            QFile::remove(path);
            const bool copied = QFile::copy(from, path);
            QMetaObject::invokeMethod(qApp, [me, t, path, from, copied] {
                if (!me || t->cancelled)
                    return;
                if (copied)
                    me->unpack(t, path);
                else
                    me->end(t, tr("%1 couldn't be read.").arg(from));
            }, Qt::QueuedConnection);
        });
        return;
    }
    auto file = std::make_shared<QFile>(path);
    if (!file->open(QIODevice::WriteOnly)) {
        end(t, tr("%1 can't be written to.").arg(folder));
        return;
    }
    QNetworkRequest r(f.url);
    r.setHeader(QNetworkRequest::UserAgentHeader, u"Pelihalli"_s);
    r.setTransferTimeout(60000); // without anything arriving
    Relay::self().fit(m_net);
    QNetworkReply *reply = m_net.get(r);
    t->reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [reply, file] { file->write(reply->readAll()); });
    connect(reply, &QNetworkReply::downloadProgress, this, [this, t, f, before, count](qint64 now, qint64 total) {
        const qint64 all = total > 0 ? total : f.size;
        const double at = (before + (all > 0 ? std::min(1.0, double(now) / all) : 0)) / count;
        if (at - t->progress > 0.01) {
            t->progress = at;
            touch();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, t, f, reply, file, path] {
        reply->deleteLater();
        if (t->cancelled || m_tasks.value(t->game) != t)
            return;
        t->reply = nullptr;
        file->write(reply->readAll());
        const bool written = file->error() == QFile::NoError && file->flush();
        file->close();
        if (reply->error() != QNetworkReply::NoError || !written || QFileInfo(path).size() == 0) {
            // mod.io's address has a key in it, so Qt's message isn't shown
            end(t, written ? tr("Downloading %1 didn't work.").arg(f.mod.name) : tr("%1 couldn't be written. Is the disk full?").arg(f.mod.name));
            return;
        }
        if (!f.md5.isEmpty()) {
            QCryptographicHash hash(QCryptographicHash::Md5);
            if (!file->open(QIODevice::ReadOnly) || !hash.addData(file.get()) || QString::fromLatin1(hash.result().toHex()).compare(f.md5, Qt::CaseInsensitive) != 0) {
                end(t, tr("%1 didn't arrive as it should have. Try again.").arg(f.mod.name));
                return;
            }
            file->close();
        }
        unpack(t, path);
    });
}

void Mods::unpack(const TaskPtr &t, const QString &path)
{
    const Fetch f = t->list.first();
    const QString to = filesOf(t, f.mod.key) + ".new"_L1;
    QDir(to).removeRecursively();
    QDir().mkpath(to);
    t->step = u"unpacking"_s;
    touch();
    const Community *c = communityOf(t->game);
    const bool whole = c && ModFiles::zipped(c->loader) && f.mod.site == "thunderstore"_L1 && !isLoader(f.mod);
    if (!archive(path) || whole) { // a single file that goes as it is
        if (!QFile::rename(path, to + u'/' + QFileInfo(path).fileName())) {
            end(t, tr("%1 can't be written to.").arg(to));
            return;
        }
        unpacked(t);
        return;
    }
    const QStringList command = unpacker(path, to);
    if (command.isEmpty()) {
        end(t, tr("There's no program here to unpack %1. Install bsdtar (libarchive).").arg(QFileInfo(path).fileName()));
        return;
    }
    run(t, command, [this, t, path](bool worked) {
        QFile::remove(path);
        if (worked)
            unpacked(t);
        else
            end(t, tr("%1 couldn't be unpacked.").arg(t->list.first().mod.name));
    });
}

// `done` isn't called when the task was stopped
void Mods::run(const TaskPtr &t, const QStringList &command, const std::function<void(bool)> &done)
{
    auto *p = new QProcess(this);
    t->process = p;
    p->setStandardInputFile(QProcess::nullDevice());
    p->setStandardOutputFile(QProcess::nullDevice());
    p->setStandardErrorFile(QProcess::nullDevice());
    connect(p, &QProcess::finished, this, [t, p, done](int code, QProcess::ExitStatus how) {
        p->deleteLater();
        if (t->cancelled)
            return;
        t->process = nullptr;
        // 1 is for small faults that are only worth a warning
        done(how == QProcess::NormalExit && (code == 0 || code == 1));
    });
    connect(p, &QProcess::errorOccurred, this, [t, p, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || t->cancelled)
            return;
        p->deleteLater();
        t->process = nullptr;
        done(false);
    });
    p->start(command.first(), command.mid(1));
}

void Mods::unpacked(const TaskPtr &t)
{
    Fetch &f = t->list.first();
    const QString folder = filesOf(t, f.mod.key) + ".new"_L1;
    ModFiles::straighten(folder);
    if (QDir(folder).isEmpty()) {
        end(t, tr("There are no files in %1.").arg(f.mod.name));
        return;
    }
    // A package made for Thunderstore says so itself, also when it came as a file
    QStringList needs;
    if (f.url.isLocalFile()) {
        QFile file(folder + "/manifest.json"_L1);
        if (const Community *c = communityOf(t->game); c && ModFiles::knows(c->loader) && !ModFiles::zipped(c->loader) && file.open(QIODevice::ReadOnly)) {
            QByteArray text = file.readAll();
            if (text.startsWith("\xEF\xBB\xBF"))
                text = text.mid(3);
            const QJsonObject m = QJsonDocument::fromJson(text).object();
            if (!m.value("name"_L1).toString().isEmpty() && !m.value("version_number"_L1).toString().isEmpty()) {
                f.mod.packed = true;
                f.mod.version = m.value("version_number"_L1).toString();
                if (f.mod.site != "thunderstore"_L1)
                    f.mod.name = titled(m.value("name"_L1).toString());
                for (const QJsonValue &v : m.value("dependencies"_L1).toArray())
                    if (const QString d = v.toString().section(u'-', 0, -2); d.contains(u'-') && d.compare("ebkr-r2modman"_L1, Qt::CaseInsensitive) != 0)
                        needs << "ts:"_L1 + d;
                f.mod.needs = needs;
            }
        }
    }
    if (!packed(f.mod)) {
        const Game *g = m_games->find(t->game);
        const Shelf &s = shelf(t->game);
        const auto have = std::find_if(s.mods.begin(), s.mods.end(), [&f](const Mod &m) { return m.key == f.mod.key; });
        // An update goes where the mod went before
        if (have != s.mods.end() && !ModFiles::asIs(folder, have->strip, have->to).isEmpty()) {
            f.mod.strip = have->strip;
            f.mod.to = have->to;
        } else {
            const QList<ModFiles::Place> places = g ? ModFiles::places(folder, gameFolder(*g), plainFile(f.mod.name), s.last) : QList<ModFiles::Place>();
            if (places.isEmpty() || ModFiles::asIs(folder, {}, {}).isEmpty()) {
                end(t, tr("There are no files in %1.").arg(f.mod.name));
                return;
            }
            if (!places.first().sure && t->quiet) {
                end(t, tr("%1 has to be updated by itself: it isn't clear where its files go.").arg(f.mod.name));
                return;
            }
            if (!places.first().sure) {
                QList<Option> options;
                for (const ModFiles::Place &p : places) {
                    QStringList inside;
                    for (const ModFiles::File &one : ModFiles::asIs(folder, p.strip, p.to))
                        inside << one.to;
                    options << Option{ p.to.isEmpty() ? tr("The game's folder") : p.to, tr("As %1").arg(inside.mid(0, 3).join(u", "_s) + (inside.size() > 3 ? u" …"_s : QString())), {}, p };
                }
                choose(t, u"place"_s, options);
                return;
            }
            f.mod.strip = places.first().strip;
            f.mod.to = places.first().to;
        }
    }
    t->done << t->list.takeFirst();
    const QList<Mod> &have = shelf(t->game).mods;
    needs.removeIf([&have](const QString &k) { return std::any_of(have.begin(), have.end(), [&k](const Mod &m) { return m.key == k; }); });
    if (needs.isEmpty() || !Online::enabled()) {
        next(t);
        return;
    }
    t->step = u"looking"_s;
    ++t->pending;
    for (const QString &k : std::as_const(needs))
        look(t, k, true);
    done(t);
}

// ---- Into the game

void Mods::settle(const TaskPtr &t)
{
    Shelf &s = shelf(t->game);
    Profile fresh{ t->profile, t->name, {} };
    for (const Fetch &f : std::as_const(t->done)) {
        const QString folder = filesOf(t, f.mod.key);
        QDir(folder).removeRecursively();
        if (!QDir().rename(folder + ".new"_L1, folder)) {
            end(t, tr("%1 can't be written to.").arg(folder));
            return;
        }
        if (t->import) {
            if (isLoader(f.mod))
                fresh.mods.prepend(f.mod);
            else
                fresh.mods << f.mod;
            continue;
        }
        const auto have = std::find_if(s.mods.begin(), s.mods.end(), [&f](const Mod &m) { return m.key == f.mod.key; });
        if (have == s.mods.end()) {
            if (isLoader(f.mod))
                s.mods.prepend(f.mod);
            else
                s.mods << f.mod;
        } else {
            const bool automatic = have->automatic && f.mod.automatic;
            *have = f.mod;
            have->automatic = automatic;
        }
    }
    if (t->import) {
        // They're written as seen from where the mod loader goes
        const Community *c = communityOf(t->game);
        const Game *g = m_games->find(t->game);
        const QString kept = folderOf(t->game, t->profile) + "/settings"_L1;
        const QString to = c && g && !c->base.isEmpty() && QFileInfo(gameFolder(*g) + u'/' + c->base).isDir() ? kept + u'/' + c->base : kept;
        QDir().mkpath(QFileInfo(to).path());
        QDir().rename(t->settings, to);
        QDir(folderOf(t->game) + "/download"_L1).removeRecursively();
        s.others << fresh;
        s.on = true;
        change(t, fresh.id);
        return;
    }
    // What a new mod needs has to be on
    QStringList needs;
    for (const Fetch &f : std::as_const(t->done))
        needs << f.mod.needs;
    for (qsizetype i = 0; i < needs.size(); ++i)
        for (Mod &m : s.mods)
            if (m.key == needs.at(i) && !m.on) {
                m.on = true;
                needs << m.needs;
            }
    s.on = true;
    QDir(folderOf(t->game) + "/download"_L1).removeRecursively();
    save(t->game);
    apply(t);
}

void Mods::apply(const TaskPtr &t)
{
    t->step = u"placing"_s;
    t->progress = 1;
    touch();
    const QString id = t->game;
    withSchema([this, t, id] {
        const Game *g = m_games->find(id);
        Shelf &s = shelf(id);
        const Community *c = communityOf(id);
        const Community community = c ? *c : Community();
        struct Job { Mod mod; QString folder; bool loader = false; QString root; };
        QList<Job> jobs;
        bool loader = false;
        if (s.on)
            for (const Mod &m : s.mods)
                if (m.on) {
                    if (packed(m) && !c) {
                        end(t, tr("Thunderstore couldn't be asked how this game's mods are put together. Try again later."));
                        return;
                    }
                    jobs << Job{ m, filesOf(t, m.key), isLoader(m), isLoader(m) ? m_loaders.value(m.key.mid(3).toLower()).root : QString() };
                    loader |= isLoader(m);
                }
        const QString folder = g && gameFolder ? gameFolder(*g) : QString(), keep = folderOf(id) + "/placed"_L1, profile = t->profile;
        const QString base = !community.base.isEmpty() && QFileInfo(folder + u'/' + community.base).isDir() ? community.base : QString();
        const bool windows = !folder.isEmpty() && ((isWindows && isWindows(*g)) || hasProgram(folder));
        const QStringList start = loader ? ModFiles::startArguments(community.loader) : QStringList();
        if (s.start != start || s.base != base) {
            s.start = start;
            s.base = base;
            save(id);
        }
        const auto below = [base](const QString &path) { return base.isEmpty() ? path : path.isEmpty() ? base : base + u'/' + path; };
        QStringList wanted, own;
        for (const QString &f : ModFiles::folders(community.loader))
            wanted << below(f);
        for (const QString &f : ModFiles::settingsFolders(community.loader))
            own << below(f);
        // For changing the profile
        const bool change = t->change;
        const QString before = folderOf(id, t->before), now = folderOf(id, profile), copyFrom = t->copyFrom.isNull() ? QString() : folderOf(id, t->copyFrom);
        QPointer<Mods> me(this);
        QThreadPool::globalInstance()->start([me, t, id, jobs, community, folder, keep, windows, profile, below, wanted, own, change, before, now, copyFrom, loader] {
            QString error = folder.isEmpty() ? u"The game's folder isn't there."_s : QString();
            if (change && error.isEmpty()) {
                // The settings of the old profile's mods go back to it, then what appeared while playing
                error = ModFiles::apply(folder, keep, {}, windows);
                if (error.isEmpty())
                    ModFiles::stash(folder, own, before + "/settings"_L1);
                if (error.isEmpty() && !copyFrom.isEmpty()) {
                    namespace fs = std::filesystem;
                    std::error_code failed;
                    const auto path = [](const QString &p) { return fs::path(QFile::encodeName(p).toStdString()); };
                    QDir().mkpath(now);
                    // The same files under a second name take no space. They're never written into, only replaced.
                    if (QFileInfo::exists(copyFrom + "/files"_L1))
                        fs::copy(path(copyFrom + "/files"_L1), path(now + "/files"_L1), fs::copy_options::recursive | fs::copy_options::create_hard_links, failed);
                    if (!failed && QFileInfo::exists(copyFrom + "/settings"_L1))
                        fs::copy(path(copyFrom + "/settings"_L1), path(now + "/settings"_L1), fs::copy_options::recursive, failed);
                    if (failed)
                        error = tr("The profile couldn't be copied. Is the disk full?");
                }
            }
            QList<ModFiles::Layer> layers;
            for (const Job &j : jobs) {
                // Two profiles may have the same mod, but not the same settings of it
                ModFiles::Layer l{ profile.isEmpty() ? j.mod.key : profile + u'/' + j.mod.key, j.folder, {}, j.mod.stamp.isEmpty() ? j.mod.version : j.mod.stamp };
                l.files = j.loader ? ModFiles::loaderPackage(j.folder, community.loader, j.root, community.data)
                        : packed(j.mod) ? ModFiles::package(j.folder, community.loader, community.rules, community.leftOut, packageName(j.mod))
                                        : ModFiles::asIs(j.folder, j.mod.strip, j.mod.to);
                if (packed(j.mod))
                    for (ModFiles::File &f : l.files)
                        f.to = below(f.to);
                layers << l;
            }
            if (error.isEmpty())
                error = ModFiles::apply(folder, keep, layers, windows);
            if (error.isEmpty() && change)
                ModFiles::unstash(folder, now + "/settings"_L1);
            if (!folder.isEmpty())
                for (const QString &f : wanted) {
                    if (loader) {
                        QDir().mkpath(folder + u'/' + f);
                    } else if (QDir().rmdir(folder + u'/' + f)) { // only when it's empty
                        QDir().rmdir(folder + u'/' + f.section(u'/', 0, -2));
                    }
                }
            QMetaObject::invokeMethod(qApp, [me, t, id, error] {
                if (!me)
                    return;
                if (error.isEmpty() && !t->drop.isNull()) {
                    me->shelf(id).others.removeIf([&t](const Profile &p) { return p.id == t->drop; });
                    me->save(id);
                    const QString gone = me->folderOf(id, t->drop);
                    if (t->drop.isEmpty()) {
                        QDir(gone + "/files"_L1).removeRecursively();
                        QDir(gone + "/settings"_L1).removeRecursively();
                    } else {
                        QDir(gone).removeRecursively();
                    }
                }
                me->m_missing.remove(id);
                me->tellWine(id);
                me->end(t, error);
            }, Qt::QueuedConnection);
        });
    });
}

// ---- Profiles

void Mods::change(const TaskPtr &t, const QString &to)
{
    Shelf &s = shelf(t->game);
    const auto at = std::find_if(s.others.begin(), s.others.end(), [&to](const Profile &p) { return p.id == to; });
    if (at == s.others.end()) {
        end(t, tr("That profile isn't there any more."));
        return;
    }
    const Profile next = *at;
    *at = { s.profile, s.name, s.mods };
    t->change = true;
    t->before = s.profile;
    t->profile = s.profile = next.id;
    s.name = next.name;
    s.mods = next.mods;
    m_checked.remove(t->game);
    save(t->game);
    apply(t);
}

QString Mods::freeName(const QString &id, const QString &name) const
{
    const Shelf &s = *known(id);
    const auto taken = [&s](const QString &n) {
        return s.name.compare(n, Qt::CaseInsensitive) == 0 || std::any_of(s.others.begin(), s.others.end(), [&n](const Profile &p) { return p.name.compare(n, Qt::CaseInsensitive) == 0; });
    };
    const QString plain = name.simplified().left(60).isEmpty() ? tr("Profile") : name.simplified().left(60);
    QString out = plain;
    for (int n = 2; taken(out); ++n)
        out = plain + u' ' + QString::number(n);
    return out;
}

void Mods::switchProfile(const QString &id, const QString &profile)
{
    if (shelf(id).profile == profile || !usable(id))
        return;
    const TaskPtr t = begin(id, {});
    change(t, profile);
}

void Mods::addProfile(const QString &id, const QString &name, bool copy)
{
    if (!usable(id))
        return;
    Shelf &s = shelf(id);
    const TaskPtr t = begin(id, {});
    const Profile fresh{ QUuid::createUuid().toString(QUuid::Id128).left(12), freeName(id, name), copy ? s.mods : QList<Mod>() };
    if (copy)
        t->copyFrom = s.profile.isNull() ? u""_s : s.profile;
    s.others << fresh;
    change(t, fresh.id);
}

void Mods::renameProfile(const QString &id, const QString &name)
{
    Shelf &s = shelf(id);
    if (name.simplified().isEmpty() || name.simplified() == s.name)
        return;
    s.name.clear();
    s.name = freeName(id, name);
    m_codes.remove(id);
    save(id);
    touch();
}

void Mods::removeProfile(const QString &id)
{
    Shelf &s = shelf(id);
    if (s.others.isEmpty() || !usable(id))
        return;
    const TaskPtr t = begin(id, {});
    t->drop = s.profile.isNull() ? u""_s : s.profile;
    t->said = tr("The profile %1 is removed").arg(s.name);
    change(t, s.others.first().id);
}

// ---- r2modman's profiles
//
// A zip with export.r2x, which lists the mods, and settings: BepInEx's in config/, others where they
// are in the game's folder. A code stands for one of those that was uploaded, as Base64.

QVariantMap Mods::readExport(const QString &yaml)
{
    const QVariantMap all = Yaml::parse(yaml);
    static const QRegularExpression full(u"^[A-Za-z0-9_]+(-[A-Za-z0-9_]+)+$"_s), number(u"^[0-9]{1,9}$"_s);
    QVariantList mods;
    for (const QVariant &v : all.value(u"mods"_s).toList()) {
        const QVariantMap m = v.toMap(), version = m.value(u"version"_s).toMap();
        const QStringList parts{ version.value(u"major"_s).toString(), version.value(u"minor"_s).toString(), version.value(u"patch"_s).toString() };
        const QString name = m.value(u"name"_s).toString();
        if (full.match(name).hasMatch() && std::all_of(parts.begin(), parts.end(), [](const QString &p) { return number.match(p).hasMatch(); }))
            mods << QVariantMap{ { u"name"_s, name }, { u"version"_s, parts.join(u'.') }, { u"on"_s, m.value(u"enabled"_s).toString() != "false"_L1 } };
    }
    return { { u"name"_s, all.value(u"profileName"_s).toString() }, { u"mods"_s, mods } };
}

QByteArray Mods::writeExport(const QVariantMap &profile)
{
    // JSON's way to write text is also YAML's
    const auto quoted = [](const QString &t) { return QJsonDocument(QJsonArray{ t }).toJson(QJsonDocument::Compact).chopped(1).mid(1); };
    QByteArray out = "profileName: " + quoted(profile.value(u"name"_s).toString()) + "\nmods:";
    const QVariantList mods = profile.value(u"mods"_s).toList();
    if (mods.isEmpty())
        out += " []";
    out += '\n';
    for (const QVariant &v : mods) {
        const QVariantMap m = v.toMap();
        const QStringList parts = m.value(u"version"_s).toString().split(u'.');
        out += "  - name: " + m.value(u"name"_s).toString().toUtf8() + "\n    version:\n      major: " + parts.value(0, u"0"_s).toUtf8() + "\n      minor: " + parts.value(1, u"0"_s).toUtf8()
             + "\n      patch: " + parts.value(2, u"0"_s).toUtf8() + "\n    enabled: " + (m.value(u"on"_s).toBool() ? "true" : "false") + '\n';
    }
    return out;
}

void Mods::importCode(const QString &id, const QString &typed)
{
    static const QRegularExpression code(u"^[0-9a-fA-F-]{8,64}$"_s);
    const QString c = typed.trimmed();
    if (!code.match(c).hasMatch()) {
        emit failed(tr("A code looks like 01234567-89ab-cdef-0123-456789abcdef."));
        return;
    }
    if (!Online::enabled()) {
        emit failed(tr("“Look games up online” is turned off in Settings."));
        return;
    }
    if (!usable(id))
        return;
    const TaskPtr t = begin(id, tr("the profile"));
    QPointer<Mods> me(this);
    m_online->get(QUrl(Online::address(u"thunderstore"_s, "/api/experimental/legacyprofile/get/"_L1 + c + u'/')), [this, me, t](int status, const QByteArray &body) {
        if (!me || t->cancelled)
            return;
        const QByteArray head = "#r2modman";
        if (status != 200 || !body.startsWith(head)) {
            end(t, status == 404 ? tr("Thunderstore doesn't know that code. They expire after a while.") : tr("The profile couldn't be downloaded."));
            return;
        }
        const QString folder = folderOf(t->game) + "/download"_L1, path = folder + "/profile.zip"_L1;
        QDir().mkpath(folder);
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(QByteArray::fromBase64(body.mid(head.size()).trimmed())) <= 0) {
            end(t, tr("The profile couldn't be read."));
            return;
        }
        f.close();
        readImport(t, path);
    });
}

void Mods::importFile(const QString &id, const QString &path)
{
    if (!usable(id))
        return;
    const TaskPtr t = begin(id, tr("the profile"));
    const QString folder = folderOf(id) + "/download"_L1, to = folder + "/profile.zip"_L1;
    QDir().mkpath(folder);
    QFile::remove(to);
    if (QFileInfo(path).size() > 200000000 || !QFile::copy(path, to)) {
        end(t, tr("%1 couldn't be read.").arg(path));
        return;
    }
    readImport(t, to);
}

void Mods::readImport(const TaskPtr &t, const QString &path)
{
    const QString to = path.chopped(4);
    QDir(to).removeRecursively();
    QDir().mkpath(to);
    const QStringList command = unpacker(path, to);
    if (command.isEmpty()) {
        end(t, tr("There's no program here to unpack %1. Install bsdtar (libarchive).").arg(QFileInfo(path).fileName()));
        return;
    }
    run(t, command, [this, t, to](bool worked) {
        QVariantMap profile;
        ModFiles::straighten(to);
        if (QFile f(to + "/export.r2x"_L1); worked && f.open(QIODevice::ReadOnly))
            profile = readExport(QString::fromUtf8(f.read(4000000)));
        const QVariantList mods = profile.value(u"mods"_s).toList();
        if (mods.isEmpty()) {
            end(t, tr("There's no list of mods in it that Pelihalli can read."));
            return;
        }
        // BepInEx's settings are written without its folder
        if (QFileInfo(to + "/config"_L1).isDir()) {
            QDir().mkpath(to + "/BepInEx"_L1);
            QDir().rename(to + "/config"_L1, to + "/BepInEx/config"_L1);
        }
        ModFiles::onlySettings(to);
        withSchema([this, t, to, mods, profile] {
            const Community *c = communityOf(t->game);
            if (!c || !ModFiles::knows(c->loader)) {
                end(t, tr("Pelihalli can't set up mods from Thunderstore for this game."));
                return;
            }
            t->import = true;
            t->settings = to;
            t->name = freeName(t->game, profile.value(u"name"_s).toString());
            t->profile = QUuid::createUuid().toString(QUuid::Id128).left(12);
            t->said = tr("The profile %1 is ready").arg(t->name);
            ++t->pending;
            for (const QVariant &v : mods) {
                const QVariantMap m = v.toMap();
                const QString key = "ts:"_L1 + m.value(u"name"_s).toString();
                t->versions.insert(key, m.value(u"version"_s).toString());
                if (!m.value(u"on"_s).toBool())
                    t->off << key;
            }
            for (const QVariant &v : mods)
                look(t, "ts:"_L1 + v.toMap().value(u"name"_s).toString(), false);
            done(t);
        });
    });
}

void Mods::share(const QString &id, bool withSettings)
{
    const Game *g = m_games->find(id);
    const Shelf &s = shelf(id);
    if (!g || m_sharing.contains(id) || m_tasks.contains(id))
        return;
    QVariantList mods;
    int others = 0;
    for (const Mod &m : s.mods) {
        if (m.site == "thunderstore"_L1)
            mods << QVariantMap{ { u"name"_s, m.key.mid(3) }, { u"version"_s, m.version }, { u"on"_s, m.on } };
        else
            ++others;
    }
    if (mods.isEmpty() || !Online::enabled()) {
        emit failed(mods.isEmpty() ? tr("Only mods from Thunderstore can be in a code, and there are none.") : tr("“Look games up online” is turned off in Settings."));
        return;
    }
    const QString tar = QStandardPaths::findExecutable(u"bsdtar"_s), zip = QStandardPaths::findExecutable(u"zip"_s);
    if (tar.isEmpty() && zip.isEmpty()) {
        emit failed(tr("There's no program here to make a zip file. Install bsdtar (libarchive)."));
        return;
    }
    m_sharing << id;
    m_codes.remove(id);
    touch();
    const Community *c = communityOf(id);
    QStringList own;
    for (const QString &f : c && withSettings && s.on ? ModFiles::settingsFolders(c->loader) : QStringList())
        own << f;
    const QString from = gameFolder ? gameFolder(*g) + (s.base.isEmpty() ? QString() : u'/' + s.base) : QString();
    const QByteArray list = writeExport({ { u"name"_s, s.name }, { u"mods"_s, mods } });
    QPointer<Mods> me(this);
    QThreadPool::globalInstance()->start([me, id, own, from, list, tar, zip, others] {
        QTemporaryDir box;
        const QString in = box.path() + "/in"_L1, out = box.path() + "/profile.zip"_L1;
        QDir().mkpath(in);
        for (const QString &f : own) {
            std::error_code failed;
            QDir().mkpath(QFileInfo(in + u'/' + f).path());
            std::filesystem::copy(QFile::encodeName(from + u'/' + f).toStdString(), QFile::encodeName(in + u'/' + f).toStdString(),
                                  std::filesystem::copy_options::recursive | std::filesystem::copy_options::skip_symlinks, failed);
        }
        ModFiles::onlySettings(in);
        if (QFileInfo(in + "/BepInEx/config"_L1).isDir()) {
            QDir().rename(in + "/BepInEx/config"_L1, in + "/config"_L1);
            QDir().rmdir(in + "/BepInEx"_L1);
        }
        QByteArray data;
        QStringList names{ u"export.r2x"_s };
        for (const QString &d : QDir(in).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            names << d;
        if (QFile f(in + "/export.r2x"_L1); f.open(QIODevice::WriteOnly) && f.write(list) == list.size()) {
            f.close();
            QProcess p;
            p.setWorkingDirectory(in);
            p.start(tar.isEmpty() ? zip : tar, (tar.isEmpty() ? QStringList{ u"-qr"_s, out } : QStringList{ u"--format"_s, u"zip"_s, u"-cf"_s, out }) + names);
            if (QFile made(out); p.waitForFinished(60000) && p.exitCode() == 0 && made.open(QIODevice::ReadOnly))
                data = "#r2modman\n" + made.readAll().toBase64();
        }
        QMetaObject::invokeMethod(qApp, [me, id, data, others] {
            if (!me)
                return;
            const auto finish = [me, id](const QString &code, const QString &error) {
                me->m_sharing.remove(id);
                if (error.isEmpty())
                    me->m_codes.insert(id, code);
                else
                    emit me->failed(error);
                me->touch();
            };
            if (data.isEmpty()) {
                finish({}, tr("The profile couldn't be packed."));
                return;
            }
            QNetworkRequest r{ QUrl(Online::address(u"thunderstore"_s, u"/api/experimental/legacyprofile/create/"_s)) };
            r.setHeader(QNetworkRequest::ContentTypeHeader, u"application/octet-stream"_s);
            r.setHeader(QNetworkRequest::UserAgentHeader, u"Pelihalli"_s);
            r.setTransferTimeout(60000);
            QNetworkReply *reply = me->m_net.post(r, data);
            connect(reply, &QNetworkReply::finished, me, [me, reply, finish, others] {
                reply->deleteLater();
                const QString code = QJsonDocument::fromJson(reply->readAll()).object().value("key"_L1).toString();
                finish(code, code.isEmpty() ? tr("Thunderstore didn't take the profile. Try again later.") : QString());
                if (!code.isEmpty() && others)
                    emit me->message(tr("%n mod(s) from other places can't be in a code", nullptr, others));
            });
        }, Qt::QueuedConnection);
    });
}

// ---- Files of the user's own

void Mods::installFile(const QString &id, const QString &path)
{
    if (!usable(id))
        return;
    const QFileInfo file(path);
    if (!file.isFile()) {
        emit failed(tr("%1 couldn't be read.").arg(path));
        return;
    }
    static const QRegularExpression full(u"^([A-Za-z0-9_]+)-([A-Za-z0-9_]+)-([0-9]+\\.[0-9]+\\.[0-9]+)$"_s);
    const QRegularExpressionMatch m = full.match(file.completeBaseName());
    const Community *c = communityOf(id);
    Fetch f;
    f.url = QUrl::fromLocalFile(file.absoluteFilePath());
    f.file = file.fileName();
    if (c && ModFiles::knows(c->loader) && m.hasMatch() && file.suffix().compare("zip"_L1, Qt::CaseInsensitive) == 0) {
        // As Thunderstore names them, so it can be updated from there
        const QString name = m.captured(1) + u'-' + m.captured(2);
        f.mod = { "ts:"_L1 + name, u"thunderstore"_s, titled(m.captured(2)), m.captured(1), m.captured(3), {}, {},
                  u"https:"_s + "//thunderstore.io/c/"_L1 + c->label + "/p/"_L1 + m.captured(1) + u'/' + m.captured(2) + u'/', {}, {}, {}, {}, true, false, true };
        f.mod.stamp = f.mod.newest = f.mod.version;
    } else {
        const QString name = file.completeBaseName();
        f.mod = { "file:"_L1 + plainFile(name), u"file"_s, titled(name), {}, {}, {}, {}, {}, {}, {}, {}, {}, true, false, false };
        f.mod.version = QLocale().toString(QDate::currentDate(), QLocale::ShortFormat);
    }
    const TaskPtr t = begin(id, f.mod.name);
    t->seen << f.mod.key;
    t->list << f;
    t->said = tr("%1 is installed").arg(f.mod.name);
    QDir().mkpath(folderOf(id, t->profile) + "/files"_L1);
    withSchema([this, t] { next(t); });
}

// ---- All games at once

const QStringList &Mods::withMods() const
{
    if (!m_listed) {
        m_listed = true;
        for (const Game &g : m_games->games())
            if (QFile::exists(folderOf(g.id) + "/mods.json"_L1))
                m_withMods << g.id;
    }
    return m_withMods;
}

QVariantList Mods::updates(int) const
{
    QVariantList out;
    for (const QString &id : withMods()) {
        const Game *g = m_games->find(id);
        if (!g || !g->installed)
            continue;
        QStringList names;
        for (const Mod &m : known(id)->mods)
            if (!m.newest.isEmpty() && m.newest != m.stamp)
                names << m.name;
        if (!names.isEmpty())
            out << QVariantMap{ { u"id"_s, id }, { u"count"_s, names.size() }, { u"names"_s, names }, { u"working"_s, m_tasks.contains(id) || m_queue.contains(id) } };
    }
    return out;
}

void Mods::checkAll()
{
    if (!Online::enabled())
        return;
    const QStringList all = withMods();
    for (const QString &id : all)
        if (const Game *g = m_games->find(id); g && g->installed)
            check(id);
}

void Mods::updateAll(const QString &only)
{
    for (const QVariant &v : updates())
        if (const QString id = v.toMap().value(u"id"_s).toString(); (only.isEmpty() || id == only) && !m_queue.contains(id) && !m_tasks.contains(id))
            m_queue << id;
    touch();
    nextUpdate();
}

// One game after the other
void Mods::nextUpdate()
{
    while (m_tasks.isEmpty() && !m_queue.isEmpty()) {
        const QString id = m_queue.takeFirst();
        update(id);
        if (const TaskPtr t = m_tasks.value(id))
            t->quiet = true;
    }
    touch();
}

void Mods::remove(const QString &id, const QString &key)
{
    if (!usable(id))
        return;
    Shelf &s = shelf(id);
    const auto at = std::find_if(s.mods.begin(), s.mods.end(), [&key](const Mod &m) { return m.key == key; });
    if (at == s.mods.end())
        return;
    const TaskPtr t = begin(id, at->name);
    t->said = tr("%1 is removed").arg(at->name);
    QStringList gone{ key };
    s.mods.erase(at);
    // And what was only there because of it
    for (bool more = true; more;) {
        more = false;
        for (qsizetype i = 0; i < s.mods.size(); ++i) {
            const Mod m = s.mods.at(i);
            if (m.automatic && std::none_of(s.mods.begin(), s.mods.end(), [&m](const Mod &o) { return o.needs.contains(m.key); })) {
                gone << m.key;
                s.mods.removeAt(i--);
                more = true;
            }
        }
    }
    save(id);
    for (const QString &k : std::as_const(gone)) // what's in the game comes out in apply()
        QDir(filesOf(t, k)).removeRecursively();
    apply(t);
}

void Mods::setOn(const QString &id, const QString &key, bool on)
{
    if (!usable(id))
        return;
    QStringList keys{ key };
    Shelf &s = shelf(id);
    for (qsizetype i = 0; i < keys.size(); ++i)
        for (Mod &m : s.mods)
            if (m.key == keys.at(i) && m.on != on) {
                m.on = on;
                if (on)
                    keys << m.needs;
            }
    save(id);
    apply(begin(id, {}));
}

void Mods::setAllOn(const QString &id, bool on)
{
    if (!usable(id))
        return;
    shelf(id).on = on;
    save(id);
    apply(begin(id, {}));
}

void Mods::repair(const QString &id)
{
    if (usable(id))
        apply(begin(id, {}));
}

// ---- Wine

QStringList Mods::overrides(const QString &id) const
{
    return ModFiles::overrides(ModFiles::placed(folderOf(id) + "/placed"_L1));
}

bool Mods::active(const QString &id) const
{
    const Shelf &s = *known(id);
    return s.on && std::any_of(s.mods.cbegin(), s.mods.cend(), [](const Mod &m) { return m.on; });
}

QStringList Mods::arguments(const QString &id) const
{
    const Game *g = m_games->find(id);
    const Shelf &s = *known(id);
    if (!g || !g->installed || !gameFolder || !s.on || s.start.isEmpty())
        return {};
    const QString folder = gameFolder(*g) + (s.base.isEmpty() ? QString() : u'/' + s.base);
    if (!m_wine.contains(id))
        m_wine.insert(id, (isWindows && isWindows(*g)) || hasProgram(gameFolder(*g)));
    QStringList out;
    for (QString a : s.start)
        out << a.replace(u'@', (m_wine.value(id) ? u"Z:"_s : QString()) + folder); // Wine's name for the whole disk
    return out;
}

QString Mods::registryOf(const Game &g) const
{
    return g.source == "steam"_L1 && gameFolder ? QDir::cleanPath(gameFolder(g) + "/../../compatdata/"_L1 + g.sourceId + "/pfx/user.reg"_L1) : QString();
}

static bool toldIn(const QByteArray &registry, const QStringList &libraries) { return ModFiles::withOverrides(registry, libraries) == registry; }

// Steam starts its games itself, so for those it goes into the game's own Windows folder
void Mods::tellWine(const QString &id)
{
    m_options.remove(id);
    const Game *g = m_games->find(id);
    const QStringList libraries = g && g->source == "steam"_L1 ? overrides(id) : QStringList();
    QFile f(g ? registryOf(*g) : QString());
    if (libraries.isEmpty() || !m_games->state(id).isEmpty() || !f.open(QIODevice::ReadOnly))
        return;
    const QByteArray before = f.readAll();
    f.close();
    if (!before.startsWith("WINE REGISTRY") || toldIn(before, libraries))
        return;
    const QString backup = f.fileName() + ".before-mods"_L1;
    if (!QFile::exists(backup) && !QFile::copy(f.fileName(), backup))
        return;
    QSaveFile out(f.fileName());
    if (out.open(QIODevice::WriteOnly)) {
        out.write(ModFiles::withOverrides(before, libraries));
        out.commit();
    }
}

// The first start made the game's Windows folder. Wine writes its settings a moment after the game ends.
void Mods::afterPlay(const QString &id)
{
    if (!overrides(id).isEmpty())
        QTimer::singleShot(15000, this, [this, id] {
            if (idle(id)) {
                tellWine(id);
                touch();
            }
        });
}

QString Mods::steamOptions(const QString &id) const
{
    if (const auto it = m_options.constFind(id); it != m_options.cend())
        return *it;
    QString &out = m_options[id];
    const Game *g = m_games->find(id);
    const QStringList libraries = g && g->source == "steam"_L1 ? overrides(id) : QStringList();
    QFile f(g ? registryOf(*g) : QString());
    const bool told = libraries.isEmpty() || (f.open(QIODevice::ReadOnly) && toldIn(f.readAll(), libraries));
    const QStringList start = g && g->source == "steam"_L1 ? arguments(id) : QStringList();
    if (told && start.isEmpty())
        return out;
    // Pelihalli says the rest itself, but Steam doesn't know it when the game is started there
    out = told ? u"%command%"_s : "WINEDLLOVERRIDES=\""_L1 + libraries.join(u',') + "=n,b\" %command%"_L1;
    for (const QString &a : start)
        out += a.contains(u' ') ? " \""_L1 + a + u'"' : u' ' + a;
    return out;
}
