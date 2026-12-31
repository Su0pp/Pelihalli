#include "news.h"

#include "library.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrlQuery>

using namespace Qt::StringLiterals;

namespace {
constexpr qint64 freshFor = 60 * 60, feedFor = 3 * 60 * 60; // seconds until it's asked again
constexpr int gap = 300;            // ms between two games
constexpr qsizetype followedMost = 40, feedMost = 120;
constexpr qint64 lately = 90 * 24 * 60 * 60;
QString fileOf(const QString &app) { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/pelihalli/news/"_L1 + app + ".json"_L1; }
}

News::News(const GameModel *games, Online *online, QObject *parent) : QObject(parent), m_games(games), m_online(online)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &News::next);
    connect(online, &Online::revisionChanged, this, [this] {
        if (!m_waiting.isEmpty() && !appOf(m_waiting).isEmpty())
            open(QString(m_waiting));
    });
}

QList<News::Post> News::parse(const QByteArray &json)
{
    static const QRegularExpression patch(u"\\b(patch|hot ?fix|change ?log|release notes|update notes)\\b"_s, QRegularExpression::CaseInsensitiveOption);
    QList<Post> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).object().value("appnews"_L1).toObject().value("newsitems"_L1).toArray()) {
        const QJsonObject o = v.toObject();
        Post p{ o.value("gid"_L1).toString(), o.value("title"_L1).toString().simplified(), o.value("url"_L1).toString(), o.value("contents"_L1).toString(), o.value("date"_L1).toInteger(), false };
        if (p.key.isEmpty() || p.title.isEmpty())
            continue;
        p.patch = o.value("tags"_L1).toArray().contains(u"patchnotes"_s) || patch.match(p.title).hasMatch();
        if (!p.url.startsWith("https://"_L1) && !p.url.startsWith("http://"_L1))
            p.url.clear();
        out << p;
    }
    std::stable_sort(out.begin(), out.end(), [](const Post &a, const Post &b) { return a.date > b.date; });
    return out;
}

// ---- Steam's markup

static QString picture(QString address)
{
    address = address.trimmed().remove(u'"');
    for (const auto own : { "{STEAM_CLAN_IMAGE}"_L1, "{STEAM_CLAN_LOC_IMAGE}"_L1 })
        if (address.startsWith(own))
            return Online::address(u"clan"_s, address.sliced(own.size()));
    return address.startsWith("https://"_L1) ? address : QString();
}

static const QRegularExpression &tagIn()
{
    static const QRegularExpression re(u"\\[(/?)([a-zA-Z][a-zA-Z0-9]*|\\*)((?:=|\\s)[^\\]]*)?\\]"_s);
    return re;
}

// Some old posts are in HTML
static QString withoutHtml(QString text)
{
    static const QRegularExpression some(u"</?(p|br|a|ul|li|div|strong|img)\\b"_s, QRegularExpression::CaseInsensitiveOption), breaks(u"<(br|/p|/li|/div)\\b[^>]*>"_s, QRegularExpression::CaseInsensitiveOption),
        tag(u"<[^>]*>"_s);
    if (!some.match(text).hasMatch())
        return text;
    return text.replace(breaks, u"\n"_s).remove(tag).replace("&nbsp;"_L1, " "_L1).replace("&lt;"_L1, "<"_L1).replace("&gt;"_L1, ">"_L1).replace("&quot;"_L1, "\""_L1).replace("&amp;"_L1, "&"_L1);
}

QVariantList News::blocks(const QString &source, const QString &color)
{
    static const QHash<QString, QString> same{ { u"b"_s, u"b"_s }, { u"i"_s, u"i"_s }, { u"u"_s, u"u"_s }, { u"strike"_s, u"s"_s }, { u"h1"_s, u"h2"_s }, { u"h2"_s, u"h3"_s }, { u"h3"_s, u"h4"_s }, { u"h4"_s, u"h4"_s }, { u"h5"_s, u"h4"_s },
        { u"list"_s, u"ul"_s }, { u"olist"_s, u"ol"_s }, { u"quote"_s, u"blockquote"_s }, { u"code"_s, u"pre"_s }, { u"table"_s, u"table"_s }, { u"tr"_s, u"tr"_s }, { u"th"_s, u"th"_s }, { u"td"_s, u"td"_s }, { u"p"_s, u"p"_s } };
    const QString text = withoutHtml(source);
    struct Open { QString tag, html, close; };
    QList<Open> open;
    QVariantList out;
    QString html;
    const auto flush = [&] { // what's open goes on after a picture
        static const QRegularExpression tags(u"<[^>]*>"_s);
        // Headings and lists keep their distance by themselves, whatever empty lines are around them
        static const QRegularExpression before(u"(?:<br>\\s*)+(?=</?(?:h[2-4]|ul|ol|li|p|blockquote|table|tr|th|td)>)"_s), after(u"(</?(?:h[2-4]|ul|ol|li|p|blockquote|table|tr|th|td)>)(?:\\s*<br>)+"_s),
            ends(u"^(?:\\s*<br>)+|(?:<br>\\s*)+$"_s);
        QString all = html;
        for (qsizetype i = open.size(); i-- > 0;)
            all += open.at(i).close;
        all.remove(before).replace(after, u"\\1"_s).remove(ends);
        if (!QString(all).remove(tags).trimmed().isEmpty())
            out << QVariantMap{ { u"html"_s, all } };
        html.clear();
        for (const Open &o : std::as_const(open))
            html += o.html;
    };
    const auto write = [&](QString s) {
        s = s.toHtmlEscaped();
        const bool between = !open.isEmpty() && (open.last().tag == "list"_L1 || open.last().tag == "olist"_L1 || open.last().tag == "table"_L1 || open.last().tag == "tr"_L1);
        if (between && s.trimmed().isEmpty())
            return;
        static const QRegularExpression many(u"\\n{3,}"_s);
        html += s.remove(u'\r').replace(many, u"\n\n"_s).replace(u'\n', "<br>"_L1);
    };
    const auto close = [&](const QString &tag) {
        qsizetype at = open.size();
        while (at-- > 0 && open.at(at).tag != tag) {}
        if (at < 0)
            return;
        while (open.size() > at)
            html += open.takeLast().close;
    };
    const auto start = [&](const QString &tag, const QString &with, const QString &end) {
        open << Open{ tag, with, end };
        html += with;
    };
    const auto link = [&](const QString &tag, QString to) {
        to = to.trimmed();
        if (to.size() > 1 && to.startsWith(u'"') && to.endsWith(u'"'))
            to = to.mid(1, to.size() - 2);
        const bool safe = to.startsWith("https://"_L1) || to.startsWith("http://"_L1);
        start(tag, safe ? "<a href=\""_L1 + to.toHtmlEscaped() + "\""_L1 + (color.isEmpty() ? QString() : " style=\"color:"_L1 + color + "\""_L1) + ">"_L1 : u"<span>"_s, safe ? u"</a>"_s : u"</span>"_s);
    };
    static const QRegularExpression src(u"(?:src|href|manifest|poster)=\"([^\"]*)\""_s);

    qsizetype at = 0;
    for (auto it = tagIn().globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart() < at)
            continue; // inside of what was skipped
        const QString tag = m.captured(2).toLower(), value = m.captured(3);
        const bool ends = !m.captured(1).isEmpty();
        static const QSet<QString> others{ u"*"_s, u"img"_s, u"url"_s, u"hr"_s, u"previewyoutube"_s, u"video"_s, u"noparse"_s, u"spoiler"_s, u"dynamiclink"_s, u"carousel"_s, u"expand"_s, u"c"_s, u"sticker"_s, u"trailer"_s };
        if (!same.contains(tag) && !others.contains(tag))
            continue; // just a word in brackets
        write(text.sliced(at, m.capturedStart() - at));
        at = m.capturedEnd();
        // Up to the closing tag, for those whose inside isn't text
        const auto inside = [&] {
            const qsizetype end = text.indexOf("[/"_L1 + tag + ']'_L1, at, Qt::CaseInsensitive);
            const QString s = end < 0 ? QString() : text.sliced(at, end - at);
            if (end >= 0)
                at = end + tag.size() + 3;
            return s;
        };
        if (tag == "img"_L1 && !ends) {
            const QString in = inside(), own = src.match(value).captured(1);
            if (const QString p = picture(own.isEmpty() ? in : own); !p.isEmpty()) {
                flush();
                out << QVariantMap{ { u"image"_s, p } };
            }
        } else if (tag == "previewyoutube"_L1 && !ends) {
            inside();
            static const QRegularExpression id(u"^=?\"?([\\w-]{6,20})"_s);
            if (const auto y = id.match(value.trimmed()); y.hasMatch()) {
                link(tag, "https://www.youtube.com/watch?v="_L1 + y.captured(1));
                html += "YouTube"_L1;
                close(tag);
            }
        } else if ((tag == "video"_L1 || tag == "sticker"_L1 || tag == "trailer"_L1) && !ends) {
            inside();
        } else if (tag == "noparse"_L1 && !ends) {
            write(inside());
        } else if (tag == "hr"_L1) {
            if (!ends)
                html += "<br>"_L1;
        } else if (tag == "*"_L1) {
            if (ends) {
                close(tag);
                continue;
            }
            // The one before it ends here, unless a list has begun in it
            for (qsizetype i = open.size(); i-- > 0;) {
                if (open.at(i).tag == "list"_L1 || open.at(i).tag == "olist"_L1)
                    break;
                if (open.at(i).tag == "*"_L1) {
                    close(tag);
                    break;
                }
            }
            start(tag, u"<li>"_s, u"</li>"_s);
        } else if (tag == "url"_L1 || tag == "dynamiclink"_L1) {
            if (ends) {
                close(tag);
            } else {
                const QString own = src.match(value).captured(1);
                QString to = !own.isEmpty() ? own : value.startsWith(u'=') ? value.mid(1).section(u' ', 0, 0) : QString();
                if (to.isEmpty()) { // the address is the text
                    const qsizetype end = text.indexOf(u'[', at);
                    to = text.sliced(at, (end < 0 ? text.size() : end) - at);
                }
                link(tag, to);
                if (tag == "dynamiclink"_L1)
                    html += to.toHtmlEscaped();
            }
        } else if (const QString as = same.value(tag); !as.isEmpty()) {
            if (ends)
                close(tag);
            else
                start(tag, u'<' + as + u'>', "</"_L1 + as + u'>');
        }
    }
    write(text.sliced(at));
    while (!open.isEmpty())
        html += open.takeLast().close;
    flush();
    return out;
}

QString News::plain(const QString &source, qsizetype most)
{
    static const QRegularExpression skipped(u"\\[(img|previewyoutube|video|sticker|trailer)\\b[^\\]]*\\].*?\\[/\\1\\]"_s, QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption),
        heads(u"\\[(h[1-5])\\b[^\\]]*\\].*?\\[/\\1\\]"_s, QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    QString s = withoutHtml(source).remove(skipped);
    static const QRegularExpression marks(u"\\[/?(b|i|u|url|strike|c|dynamiclink|noparse|spoiler)\\b[^\\]]*\\]"_s, QRegularExpression::CaseInsensitiveOption); // in the middle of words
    const auto bare = [](QString t) { return t.remove(marks).replace(tagIn(), u" "_s).simplified(); };
    if (const QString body = bare(QString(s).remove(heads)); body.size() > 20)
        s = body;
    else
        s = bare(s);
    if (s.size() <= most)
        return s;
    const qsizetype end = s.lastIndexOf(u' ', most);
    return s.left(end > most / 2 ? end : most) + u'…';
}

// ---- Keeping it

const News::Page &News::page(const QString &app) const
{
    auto it = m_pages.find(app);
    if (it == m_pages.end()) {
        Page p;
        QFile f(fileOf(app));
        if (f.open(QIODevice::ReadOnly)) {
            p.fetched = f.fileTime(QFileDevice::FileModificationTime).toSecsSinceEpoch();
            p.posts = parse(f.readAll());
        }
        it = m_pages.insert(app, p);
    }
    return *it;
}

QString News::appOf(const QString &id) const
{
    if (const QString app = m_online->steamIdOf(id); !app.isEmpty())
        return app;
    for (const QString &copy : m_games->copies(id))
        if (const QString app = m_online->steamIdOf(copy); !app.isEmpty())
            return app;
    return {};
}

QVariantMap News::entry(const Post &p, qint64 lastPlayed) const
{
    static const QRegularExpression first(u"\\[img(?:\\s[^\\]]*?src=\"([^\"]+)\"[^\\]]*)?\\]([^\\[]*)\\[/img\\]"_s, QRegularExpression::CaseInsensitiveOption);
    const auto m = first.match(p.text);
    return { { u"key"_s, p.key }, { u"title"_s, p.title }, { u"date"_s, p.date }, { u"patch"_s, p.patch }, { u"url"_s, p.url }, { u"about"_s, plain(p.text, 260) },
             { u"picture"_s, m.hasMatch() ? picture(m.captured(1).isEmpty() ? m.captured(2) : m.captured(1)) : QString() }, { u"fresh"_s, lastPlayed > 0 && p.date > lastPlayed } };
}

QVariantList News::of(const QString &id, int) const
{
    const QString app = id.isEmpty() ? QString() : appOf(id);
    if (app.isEmpty())
        return {};
    qint64 last = 0;
    for (const QString &copy : m_games->copies(id) + QStringList{ id })
        if (const Game *g = m_games->find(copy))
            last = std::max(last, g->lastPlayed);
    QVariantList out;
    for (const Post &p : page(app).posts)
        out << entry(p, last);
    return out;
}

QVariantList News::article(const QString &id, const QString &key) const
{
    for (const Post &p : page(appOf(id)).posts)
        if (p.key == key)
            return blocks(p.text, u"#7aa2f7"_s);
    return {};
}

void News::open(const QString &id)
{
    const Game *g = m_games->find(id);
    m_waiting.clear();
    if (!g || g->kind != "game"_L1 || !Online::enabled())
        return;
    const QString app = appOf(id);
    if (app.isEmpty())
        m_waiting = id;
    if (app.isEmpty() || QDateTime::currentSecsSinceEpoch() - page(app).fetched < freshFor)
        return;
    m_queue.removeAll(app);
    ask(app); // it's being looked at, so it doesn't wait
}

QStringList News::followed() const
{
    const qint64 since = QDateTime::currentSecsSinceEpoch() - lately;
    QList<const Game *> all;
    for (const Game &g : m_games->games())
        if (g.kind == "game"_L1 && !g.hidden && (!g.absent || g.installed) && (g.installed || g.favorite || g.lastPlayed > since) && m_games->lead(g.id) == g.id)
            all << &g;
    std::stable_sort(all.begin(), all.end(), [](const Game *a, const Game *b) { return a->lastPlayed > b->lastPlayed; });
    QStringList out;
    QSet<QString> seen;
    for (const Game *g : std::as_const(all)) {
        const QString app = appOf(g->id);
        if (app.isEmpty() || seen.contains(app))
            continue;
        seen.insert(app);
        out << g->id;
        if (out.size() == followedMost)
            break;
    }
    return out;
}

QVariantList News::feed(int) const
{
    struct Item { const Post *post; const Game *game; };
    QList<Item> all;
    const QStringList games = followed();
    for (const QString &id : games)
        page(appOf(id)); // read before pointing into them
    for (const QString &id : games)
        for (const Post &p : page(appOf(id)).posts)
            all << Item{ &p, m_games->find(id) };
    std::stable_sort(all.begin(), all.end(), [](const Item &a, const Item &b) { return a.post->date > b.post->date; });
    QVariantList out;
    for (const Item &i : all.first(std::min(feedMost, all.size()))) {
        QVariantMap m = entry(*i.post, i.game->lastPlayed);
        m.insert(u"id"_s, i.game->id);
        m.insert(u"game"_s, m_games->nameOf(*i.game));
        m.insert(u"hero"_s, m_games->art(*i.game, u"hero"));
        out << m;
    }
    return out;
}

void News::look(bool now)
{
    if (!Online::enabled())
        return;
    const qint64 time = QDateTime::currentSecsSinceEpoch();
    for (const QString &id : followed())
        if (const QString app = appOf(id); !m_queue.contains(app) && !m_asked.contains(app) && (now || time - page(app).fetched > feedFor))
            m_queue << app;
    if (!m_queue.isEmpty() && !m_timer.isActive())
        m_timer.start(0);
    ++m_revision;
    emit changed();
}

void News::next()
{
    if (m_queue.isEmpty())
        return;
    ask(m_queue.takeFirst());
    if (!m_queue.isEmpty())
        m_timer.start(gap);
}

void News::ask(const QString &app)
{
    if (m_asked.contains(app))
        return;
    m_asked.insert(app);
    QUrl url(Online::address(u"steam"_s, u"/ISteamNews/GetNewsForApp/v2/"_s));
    url.setQuery(QUrlQuery{ { u"appid"_s, app }, { u"count"_s, u"12"_s }, { u"feeds"_s, u"steam_community_announcements"_s } });
    m_online->get(url, [this, app](int status, const QByteArray &body) {
        m_asked.remove(app);
        const bool answered = status == 200 && QJsonDocument::fromJson(body).object().contains("appnews"_L1);
        // Some have none, which Steam says with 403 or 404. That's kept as well.
        if (answered || status == 403 || status == 404) {
            const QByteArray data = answered ? body : QByteArray("{}");
            QDir().mkpath(QFileInfo(fileOf(app)).path());
            QSaveFile f(fileOf(app));
            if (f.open(QIODevice::WriteOnly)) {
                f.write(data);
                f.commit();
            }
            m_pages.insert(app, { parse(data), QDateTime::currentSecsSinceEpoch() });
        }
        ++m_revision;
        emit changed();
    });
}
