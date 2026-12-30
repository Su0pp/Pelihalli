#include "steamlines.h"

#include "library.h"
#include "vdf.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

constexpr int lookEvery = 3000, lookSoon = 500;
constexpr int stillClosed = 2;      // looks in a row without Steam: it writes its files while it's closing
constexpr qint64 closeWithin = 60;  // seconds Steam gets to close

static const QStringList appsPath{ u"UserLocalConfigStore"_s, u"Software"_s, u"Valve"_s, u"Steam"_s, u"apps"_s };

SteamLines::SteamLines(const GameModel *games, QObject *parent) : QObject(parent), m_games(games)
{
    m_all = QSettings().value(u"steamLinesAll"_s, false).toBool();
    connect(&m_timer, &QTimer::timeout, this, &SteamLines::tick);
    m_later.setSingleShot(true);
    m_later.setInterval(200);
    connect(&m_later, &QTimer::timeout, this, &SteamLines::count);
}

QString SteamLines::file() const
{
    return m_steam.root + "/userdata/"_L1 + m_account + "/config/localconfig.vdf"_L1;
}

bool SteamLines::works() const { return m_steam.isValid() && !m_steam.flatpak && !m_account.isEmpty() && QFileInfo(file()).isWritable(); }

void SteamLines::setSteam(const Steam::Install &install, const QString &account)
{
    if (m_steam.root != install.root || m_account != account) {
        m_steam = install;
        m_account = account;
        m_readAt = -1;
        load();
    }
    follow();
}

void SteamLines::load()
{
    m_entries.clear();
    const QJsonObject all = QJsonDocument::fromJson(QSettings().value("steamLines/"_L1 + m_account).toByteArray()).object();
    for (auto it = all.begin(); it != all.end(); ++it) {
        const QJsonObject o = it->toObject();
        m_entries.insert(it.key(), { o.value("own"_L1).toString(), o.value("seen"_L1).toString(), o.value("set"_L1).toBool(), o.value("ours"_L1).toBool() });
    }
}

void SteamLines::save() const
{
    QJsonObject all;
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it)
        all.insert(it.key(), QJsonObject{ { u"own"_s, it->own }, { u"seen"_s, it->seen }, { u"set"_s, it->set }, { u"ours"_s, it->ours } });
    QSettings().setValue("steamLines/"_L1 + m_account, QJsonDocument(all).toJson(QJsonDocument::Compact));
}

QHash<QString, QString> SteamLines::read(const QByteArray &file)
{
    QHash<QString, QString> out;
    const Vdf root = Vdf::parse(file);
    const Vdf *at = &root;
    for (const QString &key : appsPath)
        at = &(*at)[key];
    for (const Vdf &app : at->children)
        if (const QString line = app.text(u"LaunchOptions"); !line.isEmpty())
            out.insert(app.name, line);
    return out;
}

// Everything in it as "a/b/c=value", without the lines that are to change
static void flatten(const Vdf &v, const QString &path, const QSet<QString> &leave, QStringList &out)
{
    for (const Vdf &c : v.children) {
        const QString here = path + u'/' + c.name.toLower();
        if (c.children.isEmpty() && !c.value.isEmpty() && !leave.contains(here))
            out << here + u'=' + c.value;
        flatten(c, here, leave, out);
    }
}

QByteArray SteamLines::written(const QByteArray &file, const QHash<QString, QString> &lines)
{
    if (!Vdf::whole(file))
        return {};
    QByteArray out = file;
    QSet<QString> changed;
    for (auto it = lines.cbegin(); it != lines.cend(); ++it) {
        const QStringList path = appsPath + QStringList{ it.key(), u"LaunchOptions"_s };
        if (!Vdf::put(out, path, appsPath.size(), it.value()))
            return {};
        changed.insert(u'/' + path.join(u'/').toLower());
    }
    // Read once more, before it replaces anything of Steam's
    QHash<QString, QString> now = read(out);
    for (auto it = lines.cbegin(); it != lines.cend(); ++it)
        if (now.value(it.key()) != it.value())
            return {};
    QStringList before, after;
    flatten(Vdf::parse(file), {}, changed, before);
    flatten(Vdf::parse(out), {}, changed, after);
    return before == after ? out : QByteArray();
}

QString SteamLines::copies()
{
    return qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + "/.local/state"_L1) + "/pelihalli/steam"_L1;
}

void SteamLines::readFile()
{
    const QFileInfo info(file());
    const qint64 at = info.exists() ? info.lastModified().toMSecsSinceEpoch() : -1;
    if (at == m_readAt && info.size() == m_size)
        return;
    m_readAt = at;
    m_size = info.size();
    QFile f(file());
    m_now = f.open(QIODevice::ReadOnly) ? read(f.readAll()) : QHash<QString, QString>();
}

SteamLines::Entry SteamLines::entry(const Game &game, const Extras::Wrap &w) const
{
    Entry e = m_entries.value(game.sourceId);
    const QString now = m_now.value(game.sourceId);
    if (now != e.seen) { // new here, or changed in Steam
        e.own = Extras::without(now, w);
        e.seen = now;
        e.ours = e.own != now.trimmed();
    }
    return e;
}

bool SteamLines::wanted(const Entry &e, const Game &game, const Extras::Wrap &w) const
{
    return e.set || (m_all && game.installed && game.kind == "game"_L1 && !(w.env.isEmpty() && w.before.isEmpty()));
}

QHash<QString, std::pair<QString, SteamLines::Entry>> SteamLines::pending() const
{
    QHash<QString, std::pair<QString, Entry>> out;
    if (!switches)
        return out;
    for (const Game &g : m_games->games()) {
        if (g.source != "steam"_L1 || (!m_entries.contains(g.sourceId) && (!m_all || !g.installed)))
            continue;
        const Extras::Wrap w = switches(g);
        Entry e = entry(g, w);
        const bool on = wanted(e, g, w);
        if (!on && !e.ours)
            continue;
        const QString line = on ? Extras::combine(w, e.own) : e.own;
        e.ours = on && line != e.own;
        if (line != m_now.value(g.sourceId)) {
            e.seen = line;
            out.insert(g.sourceId, { line, e });
        }
    }
    return out;
}

QVariantMap SteamLines::state(const QString &id, int) const
{
    const Game *g = m_games->find(id);
    if (!g || g->source != "steam"_L1 || !switches)
        return {};
    const Extras::Wrap w = switches(*g);
    const Entry e = entry(*g, w);
    const bool on = wanted(e, *g, w);
    const QString line = Extras::combine(w, e.own), now = m_now.value(g->sourceId);
    return { { u"line"_s, line }, { u"own"_s, e.own }, { u"now"_s, now }, { u"set"_s, on }, { u"asked"_s, e.set },
             { u"waiting"_s, on ? line != now : e.ours && e.own != now } };
}

void SteamLines::setOwn(const QString &id, const QString &text)
{
    const Game *g = m_games->find(id);
    if (!g || g->source != "steam"_L1 || !switches)
        return;
    Entry e = entry(*g, switches(*g));
    if (e.own == text.trimmed())
        return;
    e.own = text.trimmed();
    m_entries.insert(g->sourceId, e);
    save();
    count();
}

void SteamLines::set(const QString &id, bool on)
{
    const Game *g = m_games->find(id);
    if (!g || g->source != "steam"_L1 || !switches || !works())
        return;
    look();
    Entry e = entry(*g, switches(*g));
    e.set = on;
    m_entries.insert(g->sourceId, e);
    save();
    apply();
}

void SteamLines::setAll(bool on)
{
    if (m_all == on)
        return;
    m_all = on;
    QSettings().setValue(u"steamLinesAll"_s, on);
    look();
    apply();
}

void SteamLines::look()
{
    readFile();
    m_open = Steam::isOpen();
    count();
}

void SteamLines::follow() { m_later.start(); }

void SteamLines::count()
{
    if (!works()) {
        m_waiting = 0;
        m_timer.stop();
    } else {
        readFile();
        m_waiting = int(pending().size());
        if ((m_waiting || m_restarting) && !m_timer.isActive()) {
            m_closed = 0;
            m_timer.start(m_restarting ? lookSoon : lookEvery);
        } else if (!m_waiting && !m_restarting) {
            m_timer.stop();
        }
    }
    ++m_revision;
    emit changed();
}

void SteamLines::tick()
{
    const bool open = Steam::isOpen();
    m_closed = open ? 0 : m_closed + 1;
    if (open != m_open) {
        m_open = open;
        ++m_revision;
        emit changed();
    }
    if (m_closed >= stillClosed) {
        apply();
        if (m_restarting) {
            m_restarting = false;
            const QStringList cmd = Steam::program(m_steam);
            QProcess p;
            p.setProgram(cmd.first());
            p.setArguments(cmd.mid(1) << u"-silent"_s);
            p.setStandardOutputFile(QProcess::nullDevice()); // it says a lot
            p.setStandardErrorFile(QProcess::nullDevice());
            if (!p.startDetached())
                emit failed(tr("Steam couldn't be started."));
            count();
        }
    } else if (m_restarting && QDateTime::currentSecsSinceEpoch() > m_deadline) {
        m_restarting = false;
        m_timer.stop();
        count();
        emit failed(tr("Steam hasn't closed. The launch options are set once it has."));
    }
}

void SteamLines::apply()
{
    if (!works() || Steam::isOpen()) {
        m_open = works();
        count();
        return;
    }
    m_open = false;
    const QString path = file();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        count();
        return;
    }
    const QByteArray data = f.readAll();
    f.close();
    m_now = read(data);
    const auto todo = pending();
    if (todo.isEmpty()) {
        count();
        return;
    }
    QHash<QString, QString> lines;
    for (auto it = todo.cbegin(); it != todo.cend(); ++it)
        lines.insert(it.key(), it->first);
    const auto give = [this](const QString &why) {
        m_timer.stop(); // it wouldn't go better the next time
        m_waiting = 0;
        ++m_revision;
        emit changed();
        if (!std::exchange(m_told, true))
            emit failed(why);
    };
    const QByteArray fresh = written(data, lines);
    if (fresh.isEmpty())
        return give(tr("Steam's file with the launch options looks different than expected, so it was left alone."));

    // As it was before, only for the user to read. The newest five are kept.
    const auto own = QFile::ReadOwner | QFile::WriteOwner;
    QDir().mkpath(copies());
    QFile::setPermissions(copies(), own | QFile::ExeOwner);
    const QString copy = copies() + "/localconfig-"_L1 + m_account + u'-' + QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss-zzz"_s) + ".vdf"_L1;
    QFile old(copy);
    if (!old.open(QIODevice::WriteOnly | QIODevice::NewOnly, own) || old.write(data) != data.size() || !old.flush())
        return give(tr("Steam's file couldn't be copied first, so it was left alone."));
    old.close();
    const QStringList kept = QDir(copies()).entryList({ "localconfig-"_L1 + m_account + "-*.vdf"_L1 }, QDir::Files, QDir::Name | QDir::Reversed);
    for (const QString &name : kept.mid(5))
        QFile::remove(copies() + u'/' + name);

    QSaveFile out(path);
    if (Steam::isOpen()) { // just now
        count();
        return;
    }
    if (!out.open(QIODevice::WriteOnly) || out.write(fresh) != fresh.size() || !out.commit())
        return give(tr("The launch options couldn't be written to Steam's file."));
    for (auto it = todo.cbegin(); it != todo.cend(); ++it) {
        const Entry &e = it->second;
        if (e.set || e.ours)
            m_entries.insert(it.key(), e);
        else
            m_entries.remove(it.key()); // back to how it was without Pelihalli
    }
    save();
    m_told = false;
    m_readAt = -1;
    count();
    emit message(todo.size() == 1 ? tr("The launch options are set in Steam") : tr("The launch options of %1 games are set in Steam").arg(todo.size()));
}

void SteamLines::restartSteam()
{
    if (m_restarting || !works())
        return;
    if (const QString name = playing ? playing() : QString(); !name.isEmpty()) {
        emit failed(tr("%1 is running. Close it first, as it would close along with Steam.").arg(name));
        return;
    }
    if (!Steam::isOpen()) {
        apply();
        return;
    }
    const QStringList cmd = Steam::program(m_steam);
    QProcess p;
    p.setProgram(cmd.first());
    p.setArguments(cmd.mid(1) << u"-shutdown"_s);
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    if (!p.startDetached()) {
        emit failed(tr("Steam couldn't be asked to close."));
        return;
    }
    m_restarting = true;
    m_deadline = QDateTime::currentSecsSinceEpoch() + closeWithin;
    m_closed = 0;
    m_timer.start(lookSoon);
    ++m_revision;
    emit changed();
}
