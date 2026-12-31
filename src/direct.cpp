#include "direct.h"
#include "online.h"
#include "stores.h"
#include "relay.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QHttpMultiPart>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>
#include <filesystem>

using namespace Qt::StringLiterals;

namespace {

constexpr auto stageName = ".pelihalli-new"_L1, downloadName = ".pelihalli-download"_L1, listName = ".pelihalli-files.json"_L1;

// PELIHALLI_STORES_API sends everything to a test server instead
QString address(const QString &store, const QString &path)
{
    const QString test = qEnvironmentVariable("PELIHALLI_STORES_API");
    return (!test.isEmpty() ? test + u'/' + store : store == "itch"_L1 ? u"https:"_s + "//api.itch.io"_L1 : u"https:"_s + "//www.humblebundle.com"_L1) + path;
}

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

// What's in which bundle, so not every page of the library is read at every start
QString bundlesFile() { return Stores::dataFolder(u"humble.json"_s); }

QString text(const QJsonObject &o, QLatin1StringView key) { return o.value(key).toVariant().toString().trimmed(); }

// A name that can be a folder
QString folderName(QString name)
{
    static const QRegularExpression bad(u"[/\\\\:*?\"<>|\\x00-\\x1f]+"_s);
    name = name.replace(bad, u" "_s).simplified().left(100).trimmed();
    while (name.startsWith(u'.'))
        name.remove(0, 1);
    while (name.endsWith(u'.'))
        name.chop(1);
    return name.trimmed().isEmpty() ? u"Game"_s : name.trimmed();
}

QString fileName(const QString &name)
{
    const QString plain = folderName(name.section(u'/', -1));
    return plain;
}

bool archive(const QString &file)
{
    static const QRegularExpression known(u"\\.(zip|7z|rar|tar|tgz|tbz2?|txz|tar\\.(gz|bz2|xz|zst|lzma)|deb|rpm|cab)$"_s, QRegularExpression::CaseInsensitiveOption);
    return known.match(file).hasMatch();
}

QByteArray head(const QString &file, qint64 size)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? f.read(size) : QByteArray();
}

// How well a file suits this computer, by its name
int suits(const QString &name, bool native)
{
    const QString n = name.toLower();
    static const QRegularExpression small(u"(^|[^a-z0-9])(x86|i[36]86|32[ _-]?bit|win32|linux32|x32)([^a-z0-9_]|$)|(^|[^0-9])32($|[^0-9])"_s), big(u"x86_64|x64|amd64|64[ _-]?bit|win64|linux64|(^|[^0-9])64($|[^0-9])"_s),
        other(u"arm64|aarch64|armv?[678]|armhf|raspberry"_s), less(u"demo|soundtrack|(^|[^a-z])ost([^a-z]|$)|artbook|wallpaper|manual|server|source|sdk"_s);
    int score = 0;
    if (big.match(n).hasMatch())
        score += 10;
    else if (small.match(n).hasMatch())
        score -= 10;
    if (other.match(n).hasMatch())
        score -= 40;
    if (less.match(n).hasMatch())
        score -= 25;
    if (native) {
        if (n.endsWith(".rpm"_L1) || n.contains("rpm"_L1))
            score -= 16;
        else if (n.endsWith(".deb"_L1) || n.contains(".deb"_L1))
            score -= 12;
        else if (n.endsWith(".flatpak"_L1) || n.endsWith(".snap"_L1))
            score -= 60;
    } else if (n.endsWith(".exe"_L1) || n.endsWith(".msi"_L1)) {
        score -= 5; // an archive needs no installer
    }
    return score;
}

void best(QList<Direct::File> &files)
{
    std::stable_sort(files.begin(), files.end(), [](const Direct::File &a, const Direct::File &b) { return a.score > b.score; });
}

} // namespace

// ---- The account

QString Direct::sessionFile(const QString &store) { return Stores::configFolder(store) + "/session.json"_L1; }
QString Direct::secret(const QString &store) { return readJson(sessionFile(store)).value("secret"_L1).toString(); }

QString Direct::account(const QString &store) const
{
    const QJsonObject o = readJson(sessionFile(store));
    return o.value("secret"_L1).toString().isEmpty() ? QString() : o.value("name"_L1).toString();
}

// Only what can be one, so nothing else that was copied gets sent anywhere. For Humble it's taken
// out of whatever it's in, like a request copied from the browser's tools, and the rest is dropped.
QString Direct::secretIn(const QString &store, const QString &given)
{
    static const QRegularExpression session(u"\\b(ory_(?:kratos_)?session[A-Za-z0-9_-]*)\\s*[=:\\t]\\s*\"?([A-Za-z0-9+/=|%._~-]{20,4000})"_s), key(u"^[A-Za-z0-9_-]{20,200}$"_s);
    if (store == "humble"_L1) {
        const auto m = session.match(given);
        return m.hasMatch() ? m.captured(1) + u'=' + m.captured(2) : QString();
    }
    QString s = given.trimmed();
    if (s.size() > 2 && ((s.startsWith(u'"') && s.endsWith(u'"')) || (s.startsWith(u'\'') && s.endsWith(u'\''))))
        s = s.sliced(1, s.size() - 2);
    return key.match(s).hasMatch() ? s : QString();
}

void Direct::signIn(const QString &store, const QString &key, const std::function<void(const QString &)> &done)
{
    const bool itch = store == "itch"_L1;
    const Answer took = [store, itch, key, done](int status, const QByteArray &body) {
        const QJsonObject user = itch ? QJsonDocument::fromJson(body).object().value("user"_L1).toObject() : QJsonObject();
        // Humble shows a guest's page to a session it doesn't know
        const bool in = status == 200 && (itch ? !user.isEmpty() : body.contains("\"bundleItems\""));
        if (!in) {
            done(status == 0 || status >= 500 || status == 429 ? tr("It couldn't be reached. Try again later.")
                 : itch ? tr("itch.io didn't accept the key.") : tr("Humble Bundle didn't accept it. Sign in there in your browser again and copy it once more."));
            return;
        }
        QString name = text(user, "display_name"_L1);
        if (name.isEmpty())
            name = text(user, "username"_L1);
        if (name.isEmpty())
            name = itch ? u"itch.io"_s : u"Humble Bundle"_s;
        QSaveFile f(sessionFile(store));
        const bool saved = f.open(QIODevice::WriteOnly) && f.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
                           && f.write(QJsonDocument(QJsonObject{ { u"secret"_s, key }, { u"name"_s, name } }).toJson()) > 0 && f.commit();
        done(saved ? QString() : tr("%1 can't be written to.").arg(sessionFile(store)));
    };
    if (itch)
        get(store, u"/profile"_s, took, key);
    else
        page(u"/home/library"_s, true, took, key);
}

void Direct::signOut(const QString &store)
{
    QFile::remove(sessionFile(store));
    if (store == "humble"_L1)
        QFile::remove(bundlesFile());
}

QNetworkRequest Direct::request(const QString &store, const QUrl &url, const QString &key)
{
    QNetworkRequest r(url);
    r.setTransferTimeout(30000);
    r.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0 (X11; Linux) Pelihalli"_s);
    // Followed by hand where it matters, so the key never goes along to another server
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    r.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    r.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    if (store == "itch"_L1)
        r.setRawHeader("Authorization", "Bearer " + key.toLatin1());
    else
        r.setRawHeader("Cookie", key.toLatin1());
    return r;
}

void Direct::get(const QString &store, const QString &path, const Answer &done, const QString &key, int tries)
{
    QNetworkReply *reply = m_net.get(request(store, QUrl(address(store, path)), key.isEmpty() ? secret(store) : key));
    connect(reply, &QNetworkReply::finished, this, [this, reply, store, path, done, key, tries] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 429 && tries > 1) { // too much at once
            QTimer::singleShot(4000, this, [this, store, path, done, key, tries] { get(store, path, done, key, tries - 1); });
            return;
        }
        done(status == 200 && reply->error() != QNetworkReply::NoError ? 0 : status, reply->readAll());
    });
}

// ---- What's owned

// itch.io's lists come in pages, until there's one with nothing
void Direct::pages(const QString &path, const QString &name, const std::function<void(bool, int, const QList<QJsonObject> &)> &done, int page, const QList<QJsonObject> &before)
{
    get(u"itch"_s, path + "?page="_L1 + QString::number(page), [this, path, name, done, page, before](int status, const QByteArray &body) {
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        if (status != 200 || !o.contains(name)) {
            done(false, status, before);
            return;
        }
        QList<QJsonObject> all = before;
        const QJsonArray some = o.value(name).toArray(); // an empty one can be an object
        for (const QJsonValue &v : some)
            all << v.toObject();
        if (some.isEmpty() || page >= 400)
            done(true, status, all);
        else
            pages(path, name, done, page + 1, all);
    });
}

void Direct::collections(const std::function<void(const QList<QJsonObject> &)> &done)
{
    get(u"itch"_s, u"/profile/collections"_s, [this, done](int, const QByteArray &body) {
        const QJsonArray list = QJsonDocument::fromJson(body).object().value("collections"_L1).toArray();
        if (list.isEmpty()) {
            done({});
            return;
        }
        auto found = std::make_shared<QList<QJsonObject>>();
        auto open = std::make_shared<qsizetype>(list.size());
        for (const QJsonValue &v : list)
            pages(u"/collections/%1/collection-games"_s.arg(v.toObject().value("id"_L1).toInteger()), u"collection_games"_s, [found, open, done](bool, int, const QList<QJsonObject> &games) {
                *found << games;
                if (--*open == 0)
                    done(*found);
            });
    });
}

Direct::List Direct::parseItch(const QList<QJsonObject> &owned, const QList<QJsonObject> &collected)
{
    List out;
    const auto take = [&out](const QJsonObject &o, qint64 key) {
        const qint64 number = o.value("id"_L1).toInteger();
        const QString id = "itch:"_L1 + QString::number(number), title = text(o, "title"_L1), of = text(o, "classification"_L1);
        if (number <= 0 || title.isEmpty() || out.ids.contains(id) || (!of.isEmpty() && of != "game"_L1))
            return;
        QStringList traits;
        for (const QJsonValue &t : o.value("traits"_L1).toArray())
            traits << t.toString();
        QJsonArray platforms;
        for (const QString &p : { u"linux"_s, u"windows"_s })
            if (traits.contains("p_"_L1 + p))
                platforms << p;
        if (platforms.isEmpty()) {
            // For phones, a Mac or the browser only. Some don't say anything, though.
            if (std::any_of(traits.begin(), traits.end(), [](const QString &t) { return t.startsWith("p_"_L1); }) || text(o, "type"_L1) == "html"_L1)
                return;
            platforms = { u"linux"_s, u"windows"_s };
        }
        Game g;
        g.id = id;
        g.source = u"itch"_s;
        g.sourceId = QString::number(number);
        g.name = title;
        QString cover = text(o, "still_cover_url"_L1);
        if (cover.isEmpty())
            cover = text(o, "cover_url"_L1);
        g.details = QJsonDocument(QJsonObject{ { u"cover"_s, cover }, { u"hero"_s, cover }, { u"description"_s, text(o, "short_text"_L1) },
                                               { u"developers"_s, text(o.value("user"_L1).toObject(), "display_name"_L1) }, { u"platforms"_s, platforms },
                                               { u"folder"_s, folderName(title) }, { u"page"_s, text(o, "url"_L1) }, { u"key"_s, key } }).toJson(QJsonDocument::Compact);
        out.ids.insert(id);
        out.games << g;
    };
    for (const QJsonObject &k : owned)
        take(k.value("game"_L1).toObject(), k.value("id"_L1).toInteger());
    // Others only when they cost nothing: a collection is often a list of wishes
    for (const QJsonObject &c : collected)
        if (const QJsonObject g = c.value("game"_L1).toObject(); g.value("min_price"_L1).toInteger() == 0)
            take(g, 0);
    out.ok = true;
    return out;
}

void Direct::list(const QString &store, bool all, const std::function<void(const List &)> &done)
{
    if (store == "humble"_L1) {
        humbleList(all, done);
        return;
    }
    pages(u"/profile/owned-keys"_s, u"owned_keys"_s, [this, done](bool ok, int status, const QList<QJsonObject> &owned) {
        if (!ok) {
            done({ false, status == 401 || status == 403, {}, {}, 0 });
            return;
        }
        collections([owned, done](const QList<QJsonObject> &collected) { done(parseItch(owned, collected)); });
    });
}

// ---- Humble Bundle's pages

namespace {

// How long to wait when it was too much at once
int waitFor(QNetworkReply *reply)
{
    bool ok = false;
    const int seconds = reply->rawHeader("Retry-After").toInt(&ok);
    return ok && seconds >= 0 ? std::min(seconds, 60) * 1000 : 5000;
}

const QRegularExpression &plainId()
{
    static const QRegularExpression re(u"^[A-Za-z0-9][A-Za-z0-9._-]*$"_s);
    return re;
}

// What a file is for. Humble says it in the name of the group it's in ("memoria_linux"), and
// otherwise the file's own name has to do.
QString systemOf(const QString &group, const QString &file)
{
    static const QRegularExpression windows(u"(^|[^a-z])win(dows|32|64)?([^a-z]|$)"_s, QRegularExpression::CaseInsensitiveOption), forLinux(u"linux"_s, QRegularExpression::CaseInsensitiveOption),
        no(u"(^|[^a-z])(mac(os)?|osx|android|ebook|audio|video|asmjs|comic)([^a-z]|$)"_s, QRegularExpression::CaseInsensitiveOption),
        asLinux(u"\\.(deb|rpm|sh|run|bin|appimage|x86_64|x86|tar\\.(gz|bz2|xz))$|linux"_s, QRegularExpression::CaseInsensitiveOption), asWindows(u"\\.(exe|msi)$|(^|[^a-z])win(dows|32|64)?([^a-z]|$)"_s, QRegularExpression::CaseInsensitiveOption);
    if (forLinux.match(group).hasMatch())
        return u"linux"_s;
    if (windows.match(group).hasMatch())
        return u"windows"_s;
    if (no.match(group).hasMatch() || no.match(file).hasMatch())
        return {};
    return asLinux.match(file).hasMatch() ? u"linux"_s : asWindows.match(file).hasMatch() ? u"windows"_s : QString();
}

// Not something that belongs to a game but none by itself
bool isExtra(const QString &file)
{
    static const QRegularExpression re(u"\\.(pdf|epub|mobi|prc|cbz|cbr|mp3|flac|ogg|wav|m4a|mp4|mkv|webm|jpe?g|png|torrent|dmg|pkg|apk|air)$"_s, QRegularExpression::CaseInsensitiveOption);
    return re.match(file).hasMatch();
}

} // namespace

void Direct::page(const QString &path, bool data, const Answer &done, const QString &key, int tries)
{
    QNetworkRequest r = request(u"humble"_s, QUrl(address(u"humble"_s, path)), key.isEmpty() ? secret(u"humble"_s) : key);
    r.setRawHeader("Accept", data ? "text/x-component" : "text/html");
    if (data)
        r.setRawHeader("RSC", "1");
    QNetworkReply *reply = m_net.get(r);
    connect(reply, &QNetworkReply::finished, this, [this, reply, path, data, done, key, tries] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 429 && tries > 1) {
            QTimer::singleShot(waitFor(reply), this, [this, path, data, done, key, tries] { page(path, data, done, key, tries - 1); });
            return;
        }
        done(status == 200 && reply->error() != QNetworkReply::NoError ? 0 : status, reply->readAll());
    });
}

// The pages carry their data in pieces, as texts in small scripts
QByteArray Direct::flightOf(const QByteArray &html)
{
    static const QByteArray marker = "self.__next_f.push([1,";
    QByteArray out;
    for (qsizetype at = html.indexOf(marker); at >= 0; at = html.indexOf(marker, at)) {
        at += marker.size();
        if (at >= html.size() || html[at] != '"')
            continue;
        qsizetype to = at + 1;
        while (to < html.size() && html[to] != '"')
            to += html[to] == '\\' ? 2 : 1;
        if (to >= html.size())
            break;
        out += QJsonDocument::fromJson("[" + html.sliced(at, to - at + 1) + "]").array().at(0).toString().toUtf8();
        at = to;
    }
    return out;
}

// Lines of "number:JSON", or "number:T<length>,text" where the text can go over several lines
QList<QJsonValue> Direct::rowsOf(const QByteArray &flight)
{
    QList<QJsonValue> out;
    for (qsizetype i = 0; i < flight.size();) {
        if (flight[i] == '\n') {
            ++i;
            continue;
        }
        const qsizetype colon = flight.indexOf(':', i);
        if (colon < 0)
            break;
        const qsizetype from = colon + 1;
        if (from < flight.size() && flight[from] == 'T') {
            const qsizetype comma = flight.indexOf(',', from);
            bool ok = false;
            const qsizetype length = comma < 0 ? 0 : flight.sliced(from + 1, comma - from - 1).toLongLong(&ok, 16);
            if (!ok || length < 0)
                break;
            i = std::min(flight.size(), comma + 1 + std::min(length, flight.size()));
            continue;
        }
        const qsizetype line = flight.indexOf('\n', from), to = line < 0 ? flight.size() : line;
        i = to;
        QByteArray raw = flight.sliced(from, to - from);
        raw.replace("$undefined", "null");
        const QJsonDocument json = QJsonDocument::fromJson(raw);
        if (json.isObject())
            out << json.object();
        else if (json.isArray())
            out << json.array();
    }
    return out;
}

QJsonObject Direct::holding(const QJsonValue &in, const QString &key)
{
    if (in.isObject()) {
        const QJsonObject o = in.toObject();
        if (o.contains(key))
            return o;
        for (const QJsonValue &v : o)
            if (const QJsonObject found = holding(v, key); !found.isEmpty())
                return found;
    } else if (in.isArray()) {
        for (const QJsonValue &v : in.toArray())
            if (const QJsonObject found = holding(v, key); !found.isEmpty())
                return found;
    }
    return {};
}

QList<QJsonObject> Direct::allWith(const QByteArray &flight, const QString &key)
{
    QList<QJsonObject> out;
    const std::function<void(const QJsonValue &)> look = [&](const QJsonValue &v) {
        if (v.isObject()) {
            const QJsonObject o = v.toObject();
            if (o.contains(key))
                out << o;
            for (const QJsonValue &c : o)
                look(c);
        } else if (v.isArray()) {
            for (const QJsonValue &c : v.toArray())
                look(c);
        }
    };
    for (const QJsonValue &row : rowsOf(flight))
        look(row);
    return out;
}

static QJsonObject inPage(const QByteArray &flight, const QString &key)
{
    if (!flight.contains(key.toLatin1())) // most pieces are only about how it looks
        return {};
    for (const QJsonValue &row : Direct::rowsOf(flight))
        if (const QJsonObject o = Direct::holding(row, key); !o.isEmpty())
            return o;
    return {};
}

// The first that has any
static QJsonObject linksInside(const QByteArray &flight)
{
    if (flight.contains("signedUrls"))
        for (const QJsonValue &row : Direct::rowsOf(flight))
            if (const QJsonObject links = Direct::linksIn(Direct::holding(row, u"signedUrls"_s).value("signedUrls"_L1)); !links.isEmpty())
                return links;
    return {};
}

QJsonObject Direct::bundleOf(const QByteArray &html)
{
    // It can be mentioned before it's there
    for (const QJsonObject &o : allWith(flightOf(html), u"userLibraryItem"_s))
        if (const QJsonObject item = o.value("userLibraryItem"_L1).toObject(); !item.isEmpty())
            return item;
    return {};
}

// Group of files → name of the file → address
QJsonObject Direct::linksIn(const QJsonValue &v)
{
    const QJsonObject o = v.toObject();
    return o.value("signedUrls"_L1).toObject().value(o.value("subproductMachineName"_L1).toString()).toObject();
}

QList<Direct::File> Direct::parseDownloads(const QJsonObject &product, const QString &platform, const QJsonObject &links)
{
    QList<File> out;
    for (const QJsonValue &v : product.value("downloads"_L1).toArray()) {
        const QJsonObject group = v.toObject();
        const QString key = text(group, "key"_L1), told = text(group, "platform"_L1);
        for (const QJsonValue &s : group.value("downloadStruct"_L1).toArray()) {
            const QJsonObject o = s.toObject();
            const QString web = text(o.value("url"_L1).toObject(), "web"_L1);
            File f;
            f.name = fileName(web.section(u'?', 0, 0));
            if (web.isEmpty() || isExtra(f.name) || systemOf(told.isEmpty() ? key : told, f.name) != platform)
                continue;
            f.url = QUrl(links.value(key).toObject().value(web).toString());
            f.md5 = text(o, "md5"_L1).toLower();
            f.size = o.value("fileSize"_L1).toVariant().toLongLong();
            f.version = !f.md5.isEmpty() ? f.md5 : f.name + u'-' + QString::number(f.size);
            const QString shown = text(o, "name"_L1);
            f.id = shown.isEmpty() ? f.name : shown;
            f.label = shown.isEmpty() || shown == "Download"_L1 ? f.name : shown + " ("_L1 + f.name + u')';
            f.score = suits(shown + u' ' + f.name, platform == "linux"_L1);
            out << f;
        }
    }
    best(out);
    return out;
}

QList<Game> Direct::parseBundle(const QString &bundle, const QJsonObject &item, QStringList *others)
{
    QList<Game> out;
    for (const QJsonValue &v : item.value("entitlements"_L1).toObject().value("downloads"_L1).toArray()) {
        const QJsonObject p = v.toObject();
        const QString id = text(p, "id"_L1), name = text(p, "title"_L1);
        if (text(p, "type"_L1) != "download_drm_free"_L1 || name.isEmpty() || !plainId().match(id).hasMatch() || !plainId().match(bundle).hasMatch())
            continue;
        QJsonArray platforms;
        for (const QString &want : { u"linux"_s, u"windows"_s })
            if (!parseDownloads(p, want, {}).isEmpty())
                platforms << want;
        if (platforms.isEmpty()) { // books and music, mostly
            QStringList kinds;
            for (const QJsonValue &d : p.value("downloads"_L1).toArray()) {
                const QString of = text(d.toObject(), "platform"_L1), kind = of.isEmpty() ? text(d.toObject(), "key"_L1) : of;
                if (!kind.isEmpty() && !kinds.contains(kind))
                    kinds << kind;
            }
            if (others && !p.value("downloads"_L1).toArray().isEmpty())
                *others << name + " ("_L1 + (kinds.isEmpty() ? tr("no files for Linux or Windows") : kinds.join(u", "_s)) + u')';
            continue;
        }
        Game g;
        g.id = "humble:"_L1 + id;
        g.source = u"humble"_s;
        g.sourceId = id;
        g.name = name;
        g.details = QJsonDocument(QJsonObject{ { u"platforms"_s, platforms }, { u"folder"_s, folderName(name) }, { u"key"_s, bundle } }).toJson(QJsonDocument::Compact);
        out << g;
    }
    return out;
}

void Direct::humbleList(bool all, const std::function<void(const List &)> &done)
{
    page(u"/home/library"_s, true, [this, all, done](int status, const QByteArray &body) {
        const QJsonObject found = inPage(body, u"bundleItems"_s);
        if (status != 200 || found.isEmpty()) { // a session that has ended gets a guest's page
            done({ false, status == 200 || status == 401 || status == 403, {}, {}, 0 });
            return;
        }
        QStringList inBundles;
        for (const QJsonValue &v : found.value("bundleItems"_L1).toArray())
            inBundles << text(v.toObject(), "id"_L1);
        purchases([this, all, done, inBundles](const Purchases &bought) {
        if (bought.status == 401) {
            done({ false, true, {}, {}, 0 });
            return;
        }
        struct Work { QStringList left; QStringList order, others; QString problem; QJsonObject known, now; int open = 0, missing = 0; std::function<void()> next; };
        auto work = std::make_shared<Work>();
        work->known = readJson(bundlesFile()).value("purchases"_L1).toObject();
        QStringList wanted;
        for (const QJsonObject &o : bought.items) {
            const QString type = text(o, "type"_L1), title = text(o, "title"_L1);
            if (type == "download_drm_free"_L1)
                wanted << text(o, "productEntitlementId"_L1);
            else if (!title.isEmpty())
                work->others << tr("%1 (key for %2)").arg(title, type.isEmpty() ? tr("another store") : type);
        }
        if (!bought.ok) { // then at least the bundles
            wanted << inBundles;
            work->problem = bought.status == 200 || bought.status == 0 ? tr("no answer") : QString::number(bought.status);
        }
        const double today = double(QDateTime::currentSecsSinceEpoch());
        for (const QString &id : std::as_const(wanted)) {
            if (!plainId().match(id).hasMatch() || work->order.contains(id))
                continue;
            work->order << id;
            const QJsonObject before = work->known.value(id).toObject();
            if (!before.isEmpty())
                work->now.insert(id, before);
            if (all || before.isEmpty() || today - before.value("when"_L1).toDouble() > 30 * 86400)
                work->left << id;
        }
        work->next = [this, work, done, today] {
            while (work->open < 4 && !work->left.isEmpty()) {
                const QString id = work->left.takeFirst();
                ++work->open;
                page("/home/library/"_L1 + id, false, [work, id, today](int code, const QByteArray &html) {
                    --work->open;
                    if (const QJsonObject item = code == 200 ? bundleOf(html) : QJsonObject(); !item.isEmpty()) {
                        QJsonArray games;
                        QStringList others;
                        for (const Game &g : parseBundle(id, item, &others))
                            games << QJsonObject{ { u"id"_s, g.sourceId }, { u"name"_s, g.name }, { u"details"_s, detailsOf(g) } };
                        work->now.insert(id, QJsonObject{ { u"when"_s, today }, { u"games"_s, games }, { u"others"_s, QJsonArray::fromStringList(others) } });
                    } else if (!work->now.contains(id)) {
                        ++work->missing;
                    }
                    if (work->next)
                        work->next();
                });
            }
            if (work->open > 0 || !work->left.isEmpty())
                return;
            QJsonObject keep = readJson(bundlesFile());
            keep.remove("bundles"_L1); // from 0.19.0, which knew nothing else
            keep.insert(u"purchases"_s, work->now);
            QSaveFile f(bundlesFile());
            if (f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(keep).toJson(QJsonDocument::Compact)) > 0)
                f.commit();
            List out;
            out.ok = true;
            out.missing = work->missing;
            out.problem = work->problem;
            for (const QString &bundle : std::as_const(work->order)) {
                for (const QJsonValue &v : work->now.value(bundle).toObject().value("others"_L1).toArray())
                    out.others << v.toString();
                for (const QJsonValue &v : work->now.value(bundle).toObject().value("games"_L1).toArray()) {
                    Game g;
                    g.source = u"humble"_s;
                    g.sourceId = text(v.toObject(), "id"_L1);
                    g.id = "humble:"_L1 + g.sourceId;
                    g.name = text(v.toObject(), "name"_L1);
                    g.details = QJsonDocument(v.toObject().value("details"_L1).toObject()).toJson(QJsonDocument::Compact);
                    if (out.ids.contains(g.id))
                        continue;
                    out.ids.insert(g.id);
                    out.games << g;
                }
            }
            out.others << work->others;
            out.others.removeDuplicates();
            const auto finished = std::exchange(work->next, {}); // which holds this, so it has to live until here
            done(out);
        };
        const auto first = work->next;
        first();
        });
    });
}

// Where the files are: on the page of the product, or else the answer the site's own download button gets
void Direct::humbleLinks(const QString &bundle, const QString &product, const std::function<void(const QJsonObject &, int)> &done)
{
    page("/home/library/content/"_L1 + product, false, [this, bundle, product, done](int status, const QByteArray &html) {
        if (const QJsonObject links = status == 200 ? linksInside(flightOf(html)) : QJsonObject(); !links.isEmpty()) {
            done(links, 200);
            return;
        }
        if (status == 401 || status == 403) {
            done({}, status);
            return;
        }
        const QString name = u"getSignedUrlsForEntitlements"_s, from = "/home/library/"_L1 + bundle;
        findAction(name, from, [this, bundle, product, done, name, from](const QString &action, int code) {
            if (action.isEmpty()) {
                done({}, code);
                return;
            }
            askAction(bundle, product, action, [this, bundle, product, done, name, from](const QJsonObject &links, int answer) {
                if (!links.isEmpty() || answer == 401 || answer == 403 || answer == 429) {
                    done(links, answer);
                    return;
                }
                // Humble may have changed it meanwhile
                m_actions.clear();
                QJsonObject o = readJson(bundlesFile());
                o.remove("actions"_L1);
                if (QFile f(bundlesFile()); f.open(QIODevice::WriteOnly))
                    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
                findAction(name, from, [this, bundle, product, done](const QString &fresh, int code) {
                    if (fresh.isEmpty())
                        done({}, code);
                    else
                        askAction(bundle, product, fresh, done);
                });
            });
        });
    });
}

// They change with every new version of the site, so they're looked up in its scripts and kept
void Direct::findAction(const QString &name, const QString &path, const std::function<void(const QString &, int)> &done)
{
    if (m_actions.isEmpty())
        for (const QJsonObject o = readJson(bundlesFile()).value("actions"_L1).toObject(); const QString &k : o.keys())
            m_actions.insert(k, o.value(k).toString());
    if (const QString known = m_actions.value(name); !known.isEmpty()) {
        done(known, 200);
        return;
    }
    page(path, false, [this, name, done](int status, const QByteArray &html) {
        static const QRegularExpression script(u"(?:/_next/)?static/chunks/[A-Za-z0-9_./()%~@\\[\\]-]+?\\.js"_s);
        auto left = std::make_shared<QStringList>();
        for (auto it = script.globalMatch(QString::fromUtf8(html)); it.hasNext();) {
            QString at = it.next().captured();
            if (!at.startsWith(u'/'))
                at.prepend("/_next/"_L1);
            if (!left->contains(at) && !at.contains(".."_L1))
                *left << at;
        }
        auto next = std::make_shared<std::function<void()>>();
        *next = [this, left, next, done, name, status] {
            if (left->isEmpty()) {
                const auto hold = std::exchange(*next, {});
                done({}, status);
                return;
            }
            page(left->takeFirst(), false, [this, next, done, name](int, const QByteArray &js) {
                static const QRegularExpression number(u"createServerReference\\)\\(\"([0-9a-f]{40,64})\"[^)]{0,200}\"([A-Za-z]+)\""_s);
                for (auto it = number.globalMatch(QString::fromUtf8(js)); it.hasNext();)
                    if (const auto m = it.next(); m.captured(2) == "getSignedUrlsForEntitlements"_L1 || m.captured(2) == "filterUserLibrary"_L1)
                        m_actions.insert(m.captured(2), m.captured(1));
                if (m_actions.contains(name)) {
                    const auto hold = std::exchange(*next, {});
                    QJsonObject o = readJson(bundlesFile()), kept;
                    for (auto it = m_actions.cbegin(); it != m_actions.cend(); ++it)
                        kept.insert(it.key(), it.value());
                    o.insert(u"actions"_s, kept);
                    QSaveFile f(bundlesFile());
                    if (f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(o).toJson(QJsonDocument::Compact)) > 0)
                        f.commit();
                    done(m_actions.value(name), 200);
                    return;
                }
                const auto go = *next;
                if (go)
                    go();
            });
        };
        const auto first = *next;
        first();
    });
}

void Direct::purchases(const std::function<void(const Purchases &)> &done, int number, const QList<QJsonObject> &before, int tries)
{
    const bool known = !m_actions.isEmpty() || readJson(bundlesFile()).value("actions"_L1).toObject().contains("filterUserLibrary"_L1);
    findAction(u"filterUserLibrary"_s, u"/home/library"_s, [this, done, number, before, tries, known](const QString &action, int code) {
        if (action.isEmpty()) {
            done({ false, code, before });
            return;
        }
        QNetworkRequest r = request(u"humble"_s, QUrl(address(u"humble"_s, u"/home/library"_s)), secret(u"humble"_s));
        r.setRawHeader("Accept", "text/x-component");
        r.setRawHeader("Next-Action", action.toLatin1());
        r.setRawHeader("Origin", "https://www.humblebundle.com");
        r.setRawHeader("Referer", "https://www.humblebundle.com/home/library");
        auto *form = new QHttpMultiPart(QHttpMultiPart::FormDataType);
        const auto field = [form](const char *name, const QByteArray &value) {
            QHttpPart part;
            part.setHeader(QNetworkRequest::ContentDispositionHeader, "form-data; name=\""_L1 + QLatin1String(name) + u'"');
            part.setBody(value);
            form->append(part);
        };
        // The one called 0 has to be the last, or the others don't count
        field("_1_requestId", "1");
        field("_1_query", "");
        field("_1_sort", "mostRecent");
        field("_1_page", QByteArray::number(number));
        field("_1_limit", "1000");
        field("0", "[null,\"$K1\"]");
        QNetworkReply *reply = m_net.post(r, form);
        form->setParent(reply);
        connect(reply, &QNetworkReply::finished, this, [this, reply, done, number, before, tries, known] {
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            const QList<QJsonObject> some = allWith(body, u"productEntitlementId"_s);
            const bool answered = status == 200 && body.contains("\"totalDocs\"");
            if (answered) {
                QList<QJsonObject> all = before;
                for (const QJsonObject &o : some)
                    if (!all.contains(o))
                        all << o;
                const qint64 total = inPage(body, u"totalDocs"_s).value("totalDocs"_L1).toInteger();
                if (all.size() < total && all.size() > before.size() && number < 50)
                    purchases(done, number + 1, all);
                else
                    done({ true, status, all });
                return;
            }
            if (status == 429 && tries > 1) {
                QTimer::singleShot(waitFor(reply), this, [this, done, number, before, tries] { purchases(done, number, before, tries - 1); });
                return;
            }
            if (body.contains("not_authenticated")) {
                done({ false, 401, before });
                return;
            }
            if (known && tries > 1 && status != 403) { // Humble may have changed the number meanwhile
                m_actions.clear();
                QJsonObject o = readJson(bundlesFile());
                o.remove("actions"_L1);
                if (QFile f(bundlesFile()); f.open(QIODevice::WriteOnly))
                    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
                purchases(done, number, before, 1);
                return;
            }
            done({ false, status, before });
        });
    });
}

void Direct::askAction(const QString &bundle, const QString &product, const QString &action, const std::function<void(const QJsonObject &, int)> &done, int tries)
{
    // Where in the site this is asked from, the way its own pages say it
    QJsonArray part{ u"__PAGE__"_s, QJsonObject(), QJsonValue(), QJsonValue(), 0 };
    part = { QJsonArray{ u"id"_s, bundle, u"d"_s, QJsonValue() }, QJsonObject{ { u"children"_s, part } }, QJsonValue(), QJsonValue(), 0 };
    part = { u"library"_s, QJsonObject{ { u"children"_s, QJsonArray{ part, QJsonValue(), QJsonValue(), 4 } } }, QJsonValue(), QJsonValue(), 8 };
    part = { u"home"_s, QJsonObject{ { u"children"_s, part } }, QJsonValue(), QJsonValue(), 8 };
    part = { u"(account)"_s, QJsonObject{ { u"children"_s, part } }, QJsonValue(), QJsonValue(), 8 };
    part = { u"(default)"_s, QJsonObject{ { u"children"_s, part } }, QJsonValue(), QJsonValue(), 24 };
    QJsonArray tree;
    tree.append(QJsonArray{ QString(), QJsonObject{ { u"children"_s, part } } });

    const QString path = "/home/library/"_L1 + bundle;
    QNetworkRequest r = request(u"humble"_s, QUrl(address(u"humble"_s, path)), secret(u"humble"_s));
    r.setRawHeader("Accept", "text/x-component");
    r.setRawHeader("Next-Action", action.toLatin1());
    r.setRawHeader("Next-Router-State-Tree", QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(tree).toJson(QJsonDocument::Compact))));
    r.setRawHeader("Origin", "https://www.humblebundle.com");
    r.setRawHeader("Referer", address(u"humble"_s, path).toLatin1());
    r.setHeader(QNetworkRequest::ContentTypeHeader, u"text/plain;charset=UTF-8"_s);
    QJsonArray body;
    body.append(QJsonArray{ product });
    QNetworkReply *reply = m_net.post(r, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, bundle, product, action, done, tries] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 429 && tries > 1) {
            QTimer::singleShot(waitFor(reply), this, [this, bundle, product, action, done, tries] { askAction(bundle, product, action, done, tries - 1); });
            return;
        }
        done(status == 200 ? linksInside(reply->readAll()) : QJsonObject(), status);
    });
}

// ---- What there is of a game

QList<Direct::File> Direct::parseUploads(const QByteArray &json, const QString &platform)
{
    QList<File> out, untold;
    static const QStringList extras{ u"soundtrack"_s, u"book"_s, u"video"_s, u"documentation"_s, u"mod"_s, u"audio_assets"_s, u"graphical_assets"_s, u"sourcecode"_s, u"other"_s, u"html"_s, u"flash"_s, u"unity"_s };
    for (const QJsonValue &v : QJsonDocument::fromJson(json).object().value("uploads"_L1).toArray()) {
        const QJsonObject o = v.toObject();
        const qint64 id = o.value("id"_L1).toInteger();
        if (id <= 0 || extras.contains(text(o, "type"_L1)) || text(o, "storage"_L1) == "external"_L1)
            continue;
        QStringList traits;
        for (const QJsonValue &t : o.value("traits"_L1).toArray())
            traits << t.toString();
        const bool told = std::any_of(traits.begin(), traits.end(), [](const QString &t) { return t.startsWith("p_"_L1); });
        if (told && !traits.contains("p_"_L1 + platform))
            continue;
        File f;
        f.id = QString::number(id);
        f.name = fileName(text(o, "filename"_L1));
        f.md5 = text(o, "md5_hash"_L1).toLower();
        const qint64 build = o.value("build_id"_L1).toInteger();
        if (build > 0) // the hash is of the first file then, if there is one
            f.md5.clear();
        f.version = build > 0 ? "b"_L1 + QString::number(build) : !f.md5.isEmpty() ? f.md5 : text(o, "updated_at"_L1);
        f.size = o.value("size"_L1).toInteger();
        const QString shown = text(o, "display_name"_L1);
        f.label = shown.isEmpty() ? f.name : shown;
        f.score = suits(f.name + u' ' + shown, platform == "linux"_L1) - (traits.contains("demo"_L1) || o.value("demo"_L1).toBool() ? 25 : 0);
        (told ? out : untold) << f;
    }
    if (out.isEmpty()) {
        // Some don't say what they're for. The name often does.
        static const QRegularExpression windows(u"\\.(exe|msi)$|(^|[^a-z])win"_s, QRegularExpression::CaseInsensitiveOption), forLinux(u"linux|\\.appimage$|\\.x86_64$|\\.deb$|\\.tar\\."_s, QRegularExpression::CaseInsensitiveOption),
            no(u"mac|osx|darwin|\\.dmg$|\\.apk$|\\.pdf$|\\.pkg$|android"_s, QRegularExpression::CaseInsensitiveOption);
        for (File &f : untold) {
            const QString n = f.name + u' ' + f.label;
            const bool w = windows.match(n).hasMatch(), l = forLinux.match(n).hasMatch();
            if (no.match(n).hasMatch() || (platform == "linux"_L1 ? w && !l : l && !w))
                continue;
            out << f;
        }
    }
    best(out);
    return out;
}

void Direct::files(const Game &g, const QString &platform, bool links, const std::function<void(const QList<File> &, const QString &)> &done)
{
    const QJsonObject d = detailsOf(g);
    const auto refused = [](int status) {
        return status == 401 || status == 403 ? tr("The store didn't accept the saved sign-in. Sign in again in Settings.")
             : status == 429 ? tr("The store asks to wait a little. Try again in a few minutes.") : tr("The store couldn't be reached. Try again later.");
    };
    const auto nothing = [platform] { return tr("There's no file for %1 that Pelihalli can install.").arg(platform == "linux"_L1 ? u"Linux"_s : u"Windows"_s); };
    if (g.source == "itch"_L1) {
        const qint64 owned = d.value("key"_L1).toInteger();
        const QString key = owned > 0 ? "?download_key_id="_L1 + QString::number(owned) : QString();
        get(g.source, "/games/"_L1 + g.sourceId + "/uploads"_L1 + key, [platform, done, key, refused, nothing](int status, const QByteArray &body) {
            if (status != 200) {
                done({}, refused(status));
                return;
            }
            QList<File> all = parseUploads(body, platform);
            for (File &f : all)
                f.url = QUrl(address(u"itch"_s, "/uploads/"_L1 + f.id + "/download"_L1 + key));
            done(all, all.isEmpty() ? nothing() : QString());
        });
        return;
    }
    const QString bundle = d.value("key"_L1).toString();
    page("/home/library/"_L1 + bundle, false, [this, platform, links, bundle, done, refused, nothing, id = g.sourceId](int status, const QByteArray &html) {
        const QJsonObject item = status == 200 ? bundleOf(html) : QJsonObject();
        if (item.isEmpty()) {
            done({}, refused(status == 200 ? 401 : status));
            return;
        }
        QJsonObject product;
        for (const QJsonValue &v : item.value("entitlements"_L1).toObject().value("downloads"_L1).toArray())
            if (text(v.toObject(), "id"_L1) == id)
                product = v.toObject();
        const QJsonObject there = linksIn(product.value("signedUrls"_L1));
        const QList<File> all = parseDownloads(product, platform, there);
        if (all.isEmpty()) {
            done({}, nothing());
            return;
        }
        if (!links || !there.isEmpty()) {
            done(all, {});
            return;
        }
        humbleLinks(bundle, id, [product, platform, done, refused](const QJsonObject &found, int code) {
            if (found.isEmpty())
                done({}, code == 200 || code == 404 ? tr("Humble Bundle didn't say where the files are. Try again later, or download the game on its site and choose its folder in the install window.") : refused(code));
            else
                done(parseDownloads(product, platform, found), {});
        });
    });
}

Direct::File Direct::same(const QList<File> &files, const QString &chosen)
{
    for (const File &f : files)
        if (f.id == chosen)
            return f;
    return files.value(0);
}

// ---- Installing

void Direct::end(const RunPtr &run, const QString &error)
{
    if (run->stopped)
        return;
    run->stopped = true;
    m_run.reset();
    const auto done = run->done;
    done(run->file, error);
}

void Direct::stop()
{
    const RunPtr run = std::exchange(m_run, {});
    if (!run)
        return;
    run->stopped = true;
    if (run->reply)
        run->reply->abort();
    if (run->out)
        run->out->close();
    if (run->process) {
        run->process->disconnect(this);
        run->process->kill();
        run->process->waitForFinished(2000);
        run->process->deleteLater();
    }
}

bool Direct::placing() const { return m_run && m_run->placing; }

void Direct::install(const Game &game, const std::function<void(const Progress &)> &progress, const std::function<void(const File &, const QString &)> &done)
{
    stop();
    auto run = std::make_shared<Run>();
    run->game = game;
    run->progress = progress;
    run->done = done;
    m_run = run;
    look(run);
}

void Direct::look(const RunPtr &run)
{
    files(run->game, run->game.platform, true, [this, run](const QList<File> &all, const QString &error) {
        if (run->stopped)
            return;
        if (!error.isEmpty()) {
            end(run, error);
            return;
        }
        run->file = same(all, run->file.id.isEmpty() ? detailsOf(run->game).value("language"_L1).toString() : run->file.id);
        const QString folder = run->game.path + u'/' + downloadName;
        // Another version's beginning is of no use
        if (readJson(folder + "/about.json"_L1).value("version"_L1).toString() != run->file.version)
            QDir(folder).removeRecursively();
        QDir().mkpath(folder);
        QFile about(folder + "/about.json"_L1);
        if (!about.open(QIODevice::WriteOnly) || about.write(QJsonDocument(QJsonObject{ { u"version"_s, run->file.version } }).toJson()) <= 0) {
            end(run, tr("%1 can't be written to.").arg(run->game.path));
            return;
        }
        about.close();
        download(run, run->file.url, run->game.source == "humble"_L1);
    });
}

// itch.io answers with the address of the file, which is on another server and signed for this download
void Direct::download(const RunPtr &run, const QUrl &url, bool signedUrl)
{
    const bool safe = url.scheme() == "https"_L1 || !qEnvironmentVariableIsEmpty("PELIHALLI_STORES_API");
    if (!safe || !url.isValid()) {
        end(run, tr("The store gave an address that can't be used."));
        return;
    }
    const QString path = run->game.path + u'/' + downloadName + u'/' + run->file.name;
    const qint64 have = QFileInfo(path).size();
    QNetworkRequest r = signedUrl ? QNetworkRequest(url) : request(run->game.source, url, secret(run->game.source));
    r.setTransferTimeout(60000);
    r.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0 (X11; Linux) Pelihalli"_s);
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, signedUrl ? QNetworkRequest::NoLessSafeRedirectPolicy : QNetworkRequest::ManualRedirectPolicy);
    r.setRawHeader("Accept-Encoding", "identity");
    if (have > 0)
        r.setRawHeader("Range", "bytes=" + QByteArray::number(have) + '-');
    Relay::self().fit(m_net);
    QNetworkReply *reply = m_net.get(r);
    reply->setReadBufferSize(16 * 1048576);
    run->reply = reply;
    receive(run, reply, have);
}

void Direct::receive(const RunPtr &run, QNetworkReply *reply, qint64 from)
{
    const QString path = run->game.path + u'/' + downloadName + u'/' + run->file.name;
    auto begun = std::make_shared<bool>(false);
    const auto take = [this, run, reply, from, path, begun] {
        if (run->stopped)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status != 200 && status != 206)
            return;
        if (!*begun) {
            *begun = true;
            const bool goesOn = status == 206 && from > 0;
            run->out = std::make_shared<QFile>(path);
            if (!run->out->open(goesOn ? QIODevice::WriteOnly | QIODevice::Append : QIODevice::WriteOnly | QIODevice::Truncate)) {
                reply->abort();
                end(run, tr("%1 can't be written to.").arg(path));
                return;
            }
            const qint64 length = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
            run->resumed = goesOn;
            run->now.done = goesOn ? from : 0;
            run->expected = length > 0 ? run->now.done + length : 0;
            run->now.total = run->expected > 0 ? run->expected : run->file.size;
            run->now.step = u"downloading"_s;
            run->since = run->now.done;
            run->clock.start();
        }
        while (reply->bytesAvailable() > 0) {
            const QByteArray some = reply->read(1048576);
            if (some.isEmpty())
                break;
            if (run->out->write(some) != some.size()) {
                reply->abort();
                end(run, tr("It couldn't be saved. Is the disk full?"));
                return;
            }
            run->now.done += some.size();
        }
        if (const qint64 ms = run->clock.elapsed(); ms >= 500) {
            run->now.speed = double(run->now.done - run->since) * 1000 / double(ms);
            run->since = run->now.done;
            run->clock.restart();
            run->progress(run->now);
        }
    };
    connect(reply, &QNetworkReply::readyRead, this, take);
    connect(reply, &QNetworkReply::finished, this, [this, run, reply, take, from, path] {
        reply->deleteLater();
        if (run->stopped)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QUrl next = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        if (status >= 300 && status < 400 && !next.isEmpty()) {
            download(run, reply->url().resolved(next), true); // without the key
            return;
        }
        take();
        if (run->stopped)
            return;
        if (run->out) {
            run->out->close();
            run->out.reset();
        }
        if (status == 416 && from > 0 && (run->file.size <= 0 || from == run->file.size)) { // all of it is there already
            run->resumed = true;
            arrived(run);
            return;
        }
        const bool cut = run->expected > 0 && run->now.done < run->expected;
        if ((status == 200 || status == 206) && reply->error() == QNetworkReply::NoError && !cut) {
            arrived(run);
            return;
        }
        if (status == 401 || status == 403 || status == 404) {
            end(run, tr("The store refused the download. Refresh its games in Settings and try again."));
            return;
        }
        if (status == 416)
            QFile::remove(path);
        // The connection was lost: a few more times, from where it stopped, with a new address
        if (++run->tries > 5) {
            end(run, tr("The connection was lost. What was downloaded stays, so it goes on from there."));
            return;
        }
        QTimer::singleShot(qEnvironmentVariableIsEmpty("PELIHALLI_STORES_API") ? 3000 * run->tries : 50, this, [this, run] {
            if (!run->stopped)
                look(run);
        });
    });
}

void Direct::arrived(const RunPtr &run)
{
    run->now.speed = 0;
    run->now.step = u"checking"_s;
    run->progress(run->now);
    const QString path = run->game.path + u'/' + downloadName + u'/' + run->file.name;
    QPointer<Direct> me(this);
    // Humble's list has a few wrong ones, so there it only tells whether two halves fit together
    const bool counts = run->game.source != "humble"_L1 || run->resumed || run->now.done != run->file.size;
    QThreadPool::globalInstance()->start([me, run, path, md5 = counts ? run->file.md5 : QString()] {
        bool fine = QFileInfo(path).size() > 0;
        static const QRegularExpression hash(u"^[0-9a-f]{32}$"_s);
        if (hash.match(md5).hasMatch()) {
            QFile f(path);
            QCryptographicHash sum(QCryptographicHash::Md5);
            fine = f.open(QIODevice::ReadOnly) && sum.addData(&f) && QString::fromLatin1(sum.result().toHex()) == md5;
        }
        QMetaObject::invokeMethod(qApp, [me, run, path, fine] {
            if (!me || run->stopped)
                return;
            if (!fine) {
                QFile::remove(path);
                if (run->resumed && !std::exchange(run->restarted, true)) { // the two halves didn't fit
                    me->look(run);
                    return;
                }
                me->end(run, tr("The download was damaged. Try again."));
                return;
            }
            run->now.step = u"finishing"_s;
            run->progress(run->now);
            const QString stage = run->game.path + u'/' + stageName;
            QDir(stage).removeRecursively();
            if (!QDir().mkpath(stage)) {
                me->end(run, tr("%1 can't be written to.").arg(run->game.path));
                return;
            }
            me->unpack(run, path, false);
        }, Qt::QueuedConnection);
    });
}

void Direct::start(const RunPtr &run, const QStringList &command, const std::function<void(bool)> &done)
{
    auto *p = new QProcess(this);
    run->process = p;
    p->setStandardInputFile(QProcess::nullDevice());
    p->setStandardOutputFile(QProcess::nullDevice());
    p->setStandardErrorFile(QProcess::nullDevice());
    connect(p, &QProcess::finished, this, [p, done](int code, QProcess::ExitStatus how) {
        p->deleteLater();
        done(how == QProcess::NormalExit && code == 0);
    });
    connect(p, &QProcess::errorOccurred, this, [p, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        p->deleteLater();
        done(false);
    });
    p->start(command.first(), command.mid(1));
}

void Direct::unpack(const RunPtr &run, const QString &file, bool again)
{
    const QString stage = run->game.path + u'/' + stageName;
    const QByteArray first = head(file, 200000);
    // Linux installers are a script with the files behind it. Those are taken out, and what the
    // installer would do besides is left out.
    const bool script = first.startsWith("#!"), made = script && first.contains("Makeself");
    const bool zipBehind = script || (first.startsWith("\x7f""ELF") && file.contains("mojo"_L1, Qt::CaseInsensitive)) || file.endsWith("-bin"_L1);
    if (!archive(file) && !zipBehind) {
        if (!QFile::rename(file, stage + u'/' + QFileInfo(file).fileName()))
            end(run, tr("%1 can't be written to.").arg(run->game.path));
        else
            place(run);
        return;
    }
    QStringList command;
    if (made) {
        command = { u"/bin/sh"_s, file, u"--noexec"_s, u"--nochown"_s, u"--target"_s, stage };
    } else if (const QString tar = QStandardPaths::findExecutable(u"bsdtar"_s); !tar.isEmpty()) {
        command = { tar, u"-x"_s, u"--no-same-owner"_s, u"-f"_s, file, u"-C"_s, stage };
    } else if (const QString zip = QStandardPaths::findExecutable(u"unzip"_s); !zip.isEmpty() && (script || file.endsWith(".zip"_L1, Qt::CaseInsensitive))) {
        command = { zip, u"-qo"_s, file, u"-d"_s, stage };
    } else if (const QString seven = QStandardPaths::findExecutable(u"7z"_s); !seven.isEmpty()) {
        command = { seven, u"x"_s, u"-y"_s, u"-o"_s + stage, file };
    } else {
        end(run, tr("There's no program here to unpack %1. Install bsdtar (libarchive).").arg(QFileInfo(file).fileName()));
        return;
    }
    start(run, command, [this, run, file, stage, again, script](bool worked) {
        if (run->stopped)
            return;
        const QStringList inside = QDir(stage).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        if (script && inside.isEmpty()) { // it's the game itself, not an installer
            QFile::rename(file, stage + u'/' + QFileInfo(file).fileName());
            place(run);
            return;
        }
        if (!worked && !(script && !inside.isEmpty())) {
            end(run, tr("%1 couldn't be unpacked.").arg(QFileInfo(file).fileName()));
            return;
        }
        // A Debian package has the files in an archive of its own
        const QStringList data = QDir(stage).entryList({ u"data.tar*"_s }, QDir::Files);
        if (!again && !data.isEmpty() && QFile::exists(stage + "/debian-binary"_L1)) {
            const QString inner = run->game.path + u'/' + downloadName + u'/' + data.first();
            QFile::remove(inner);
            QFile::rename(stage + u'/' + data.first(), inner);
            QDir(stage).removeRecursively();
            QDir().mkpath(stage);
            unpack(run, inner, true);
            return;
        }
        place(run);
    });
}

void Direct::place(const RunPtr &run)
{
    run->placing = true;
    QPointer<Direct> me(this);
    QThreadPool::globalInstance()->start([me, run, folder = run->game.path] {
        const bool worked = put(folder + u'/' + stageName, folder);
        if (worked)
            QDir(folder + u'/' + downloadName).removeRecursively();
        QMetaObject::invokeMethod(qApp, [me, run, worked] {
            if (me)
                me->end(run, worked ? QString() : tr("The files couldn't be put into %1. Is the disk full?").arg(run->game.path));
        }, Qt::QueuedConnection);
    });
}

// Everything below `from`, also links. Doesn't look into linked folders.
static QStringList below(const QString &from)
{
    QStringList out;
    QDirIterator it(from, QDir::AllEntries | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext())
        if (const QFileInfo i = it.nextFileInfo(); i.isSymLink() || !i.isDir())
            out << i.filePath().mid(from.size() + 1);
    return out;
}

bool Direct::put(const QString &stage, const QString &folder)
{
    namespace fs = std::filesystem;
    const auto path = [](const QString &p) { return fs::path(QFile::encodeName(p).toStdString()); };
    QDir(stage + "/__MACOSX"_L1).removeRecursively();
    // Mostly there's one folder around it all, with the version in its name
    QString top = stage;
    for (int i = 0; i < 4; ++i) {
        const QFileInfoList in = QDir(top).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        if (in.size() != 1 || in.first().isSymLink() || !in.first().isDir())
            break;
        top = in.first().filePath();
    }
    // MojoSetup, which many Linux installers are made with, has the files by architecture
    QStringList roots{ top };
    if (QFileInfo(top + "/data"_L1).isDir() && (QFile::exists(top + "/scripts/config.lua"_L1) || QFile::exists(top + "/scripts/config.luac"_L1) || QFileInfo(top + "/guis"_L1).isDir())) {
        roots.clear();
        for (const auto part : { "/data/noarch"_L1, "/data/x86"_L1, "/data/x86_64"_L1 }) // the last one wins
            if (QFileInfo(top + part).isDir())
                roots << top + part;
        if (roots.isEmpty())
            roots << top + "/data"_L1;
    }

    // What was there before and isn't any more goes; what isn't on the list, like saves, stays
    QHash<QString, QString> now; // where → from
    for (const QString &root : std::as_const(roots))
        for (const QString &f : below(root))
            now.insert(f, root + u'/' + f);
    if (now.isEmpty())
        return false;
    for (const QJsonValue &v : readJson(folder + u'/' + listName).value("files"_L1).toArray()) {
        const QString f = v.toString();
        if (now.contains(f) || f.startsWith(u'/') || f.split(u'/').contains(".."_L1))
            continue;
        QFile::remove(folder + u'/' + f);
        for (QString dir = QFileInfo(folder + u'/' + f).path(); dir.size() > folder.size() && QDir().rmdir(dir);)
            dir = QFileInfo(dir).path();
    }
    QJsonArray files;
    for (auto it = now.cbegin(); it != now.cend(); ++it) {
        const QString to = folder + u'/' + it.key();
        // A link or a file where a folder has to be
        for (qsizetype slash = it.key().indexOf(u'/'); slash > 0; slash = it.key().indexOf(u'/', slash + 1))
            if (const QFileInfo i(folder + u'/' + it.key().first(slash)); i.isSymLink() || i.isFile())
                QFile::remove(i.filePath());
        QDir().mkpath(QFileInfo(to).path());
        if (const QFileInfo i(to); i.isDir() && !i.isSymLink())
            QDir(to).removeRecursively();
        std::error_code failed;
        fs::rename(path(it.value()), path(to), failed);
        if (failed)
            return false;
        files << it.key();
        // Archives made on Windows don't know which files are programs
        if (const QFileInfo i(to); !i.isSymLink() && i.isFile() && !i.isExecutable())
            if (const QByteArray start = head(to, 4); start.startsWith("\x7f""ELF") || start.startsWith("#!"))
                QFile::setPermissions(to, i.permissions() | QFile::ExeOwner | QFile::ExeUser);
    }
    QDir(stage).removeRecursively();
    QSaveFile f(folder + u'/' + listName);
    return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(QJsonObject{ { u"files"_s, files } }).toJson(QJsonDocument::Compact)) > 0 && f.commit();
}

// ---- What to start

QString Direct::installerKind(const QString &file)
{
    if (file.endsWith(".msi"_L1, Qt::CaseInsensitive))
        return u"msi"_s;
    if (!file.endsWith(".exe"_L1, Qt::CaseInsensitive))
        return {};
    static const QRegularExpression named(u"(^|[^a-z])(setup|install(er)?)([^a-z]|$)|setup\\.exe$|installer\\.exe$"_s, QRegularExpression::CaseInsensitiveOption);
    const QString name = QFileInfo(file).fileName();
    if (name.startsWith("unins"_L1, Qt::CaseInsensitive) || name.contains("portable"_L1, Qt::CaseInsensitive))
        return {};
    const QByteArray start = head(file, 3 * 1048576);
    if (start.contains("Inno Setup"))
        return u"inno"_s;
    if (start.contains("NullsoftInst") || start.contains("Nullsoft Install System"))
        return u"nsis"_s;
    return start.contains("InstallShield") || start.contains("WiseMain") || named.match(name).hasMatch() ? u"other"_s : QString();
}

// How a folder is called inside Proton, where Z: is the whole system
static QString windowsPath(const QString &path) { return "Z:"_L1 + QString(path).replace(u'/', u'\\'); }

QStringList Direct::installerCommand(const QString &file, const QString &to)
{
    const QString kind = installerKind(file), dir = windowsPath(to);
    if (kind == "inno"_L1)
        return { file, u"/VERYSILENT"_s, u"/SUPPRESSMSGBOXES"_s, u"/NORESTART"_s, u"/SP-"_s, u"/NOICONS"_s, "/DIR="_L1 + dir };
    if (kind == "nsis"_L1)
        return { file, u"/S"_s, "/D="_L1 + dir }; // has to be the last, and can't be in quotes
    if (kind == "msi"_L1)
        return { u"msiexec"_s, u"/i"_s, windowsPath(file), u"/qn"_s, "TARGETDIR="_L1 + dir, "INSTALLDIR="_L1 + dir };
    return { file };
}

QString Direct::installerIn(const QString &folder)
{
    // What games bring along for themselves isn't one
    static const QRegularExpression parts(u"redist|dxsetup|dxwebsetup|dotnet|oalinst|prereq|directx|physx"_s, QRegularExpression::CaseInsensitiveOption);
    QStringList found;
    for (const QString &f : below(folder))
        if (f.count(u'/') <= 2 && !f.startsWith(".pelihalli"_L1) && !parts.match(f).hasMatch() && !installerKind(folder + u'/' + f).isEmpty())
            found << f;
    std::sort(found.begin(), found.end(), [](const QString &a, const QString &b) { return std::pair(a.count(u'/'), a) < std::pair(b.count(u'/'), b); });
    return found.isEmpty() ? QString() : folder + u'/' + found.first();
}

QStringList Direct::programs(const QString &folder, bool windows, const QString &name)
{
    struct Found { QString path; double score; };
    QList<Found> found;
    // Its makers can say so themselves
    static const QRegularExpression action(u"\\[\\[actions\\]\\]([^\\[]*)"_s), path(u"^\\s*path\\s*=\\s*[\"']([^\"']+)[\"']"_s, QRegularExpression::MultilineOption), platform(u"^\\s*platform\\s*=\\s*[\"']([^\"']+)[\"']"_s, QRegularExpression::MultilineOption);
    QStringList told;
    for (auto it = action.globalMatch(QString::fromUtf8(head(folder + "/.itch.toml"_L1, 100000))); it.hasNext();) {
        const QString part = it.next().captured(1), of = platform.match(part).captured(1);
        if (const QString p = path.match(part).captured(1); !p.isEmpty() && (of.isEmpty() || of == (windows ? "windows"_L1 : "linux"_L1)))
            told << QDir::cleanPath(folder + u'/' + p);
    }
    static const QRegularExpression skippedFolders(u"(^|/)([^/]*_Data|MonoBleedingEdge|__pycache__|_?CommonRedist|redist[^/]*|prereq[^/]*|\\.pelihalli[^/]*|node_modules|lib|libs|lib64|locales|plugins|Common Files|Internet Explorer|Windows [^/]*)/"_s, QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression skipped(u"^(unins|vc_?redist|dxsetup|dxwebsetup|dotnet|oalinst|unitycrashhandler|crashpad|crashreport|crashsender|crash_?handler|notification_helper|pythonw?\\.|zsync|elevate|ue4prereq|ueprereq|xdg-|createdump|chrome[-_]sandbox|chrome_crashpad)"_s, QRegularExpression::CaseInsensitiveOption),
        library(u"\\.(so|dll|node|pdf|py|pyc|rb|pl|txt|desktop)(\\.|$)"_s, QRegularExpression::CaseInsensitiveOption), lesser(u"(editor|server|settings|config|tool|uninstall|update|patch|benchmark|test)"_s, QRegularExpression::CaseInsensitiveOption);
    const QString plain = Online::plainName(name);
    for (const QString &f : below(folder)) {
        const QString file = f.section(u'/', -1), full = folder + u'/' + f;
        const int depth = int(f.count(u'/'));
        if (depth > 5 || skippedFolders.match(f).hasMatch() || skipped.match(file).hasMatch() || QFileInfo(full).isDir())
            continue;
        const bool jar = !windows && file.endsWith(".jar"_L1, Qt::CaseInsensitive);
        double score = -10 * depth;
        if (windows) {
            if (!file.endsWith(".exe"_L1, Qt::CaseInsensitive) || !installerKind(full).isEmpty())
                continue;
        } else if (!jar) {
            if (library.match(file).hasMatch())
                continue;
            const QByteArray start = head(full, 20);
            if (start.startsWith("\x7f""ELF") && start.size() == 20) {
                const int machine = quint8(start[18]) | quint8(start[19]) << 8; // 62 is a 64-bit PC, 3 a 32-bit one
                if ((machine != 62 && machine != 3) || (start[16] != 2 && start[16] != 3))
                    continue;
                score += machine == 62 ? 10 : -5;
            } else if (start.startsWith("#!")) {
                static const QRegularExpression starter(u"^(start|run|launch|play)"_s, QRegularExpression::CaseInsensitiveOption);
                score += starter.match(file).hasMatch() ? 25 : 12; // it knows how to start what's next to it
            } else {
                continue;
            }
        }
        const QString own = Online::plainName(QFileInfo(file).completeBaseName());
        if (!own.isEmpty() && !plain.isEmpty() && (plain.contains(own) || own.contains(plain)))
            score += 40;
        score += std::min(10.0, std::log10(double(std::max<qint64>(1, QFileInfo(full).size()))));
        if (lesser.match(file).hasMatch())
            score -= 25;
        score += suits(file, !windows) / 2.0;
        if (told.contains(full))
            score += 1000 - told.indexOf(full);
        found << Found{ full, score };
    }
    std::sort(found.begin(), found.end(), [](const Found &a, const Found &b) { return a.score != b.score ? a.score > b.score : a.path < b.path; });
    QStringList out;
    for (const Found &f : std::as_const(found))
        if (out.size() < 30)
            out << f.path;
    return out;
}
