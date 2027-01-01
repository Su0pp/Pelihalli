#include "states.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

constexpr int untilFocus = 600;  // ms until the overlay is gone and the game has the focus again
constexpr int every = 8;         // ms between steps back: two for each frame, so none goes forward
constexpr int look = 250, looks = 24;

static QString runtimeFolder()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty())
        dir = QDir::tempPath();
    return dir + "/pelihalli"_L1;
}

static QString pipeOf(const QString &token) { return runtimeFolder() + "/retroarch-"_L1 + token; }

static QString readText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

static bool writeText(const QString &path, const QByteArray &text)
{
    QSaveFile f(path);
    f.setDirectWriteFallback(true);
    return f.open(QIODevice::WriteOnly) && f.write(text) == text.size() && f.commit();
}

static QRegularExpression lineOf(const QString &key)
{
    return QRegularExpression(u"^[ \\t]*%1[ \\t]*=[ \\t]*\"?([^\"\\r\\n]*)\"?[ \\t]*\\r?(?:\\n|\\z)"_s.arg(QRegularExpression::escape(key)), QRegularExpression::MultilineOption);
}

// Null when it isn't there
static QString valueOf(const QString &text, const QString &key)
{
    const auto m = lineOf(key).match(text);
    return m.hasMatch() ? u""_s + m.captured(1) : QString();
}

States::States(QObject *parent) : QObject(parent), m_on(QSettings().value(u"retroStates"_s, true).toBool()), m_rewinds(QSettings().value(u"retroRewind"_s, true).toBool()) { }

States::~States()
{
    for (const Game &g : std::as_const(m_games))
        if (g.pipe >= 0)
            ::close(g.pipe);
}

void States::setOn(bool on)
{
    if (on == m_on)
        return;
    m_on = on;
    QSettings().setValue(u"retroStates"_s, on);
    bump();
}

void States::setRewinds(bool on)
{
    if (on == m_rewinds)
        return;
    m_rewinds = on;
    QSettings().setValue(u"retroRewind"_s, on);
    bump();
}

bool States::isLight(const QString &console)
{
    static const QSet<QString> light{ u"nes"_s, u"snes"_s, u"gb"_s, u"gbc"_s, u"gba"_s, u"vb"_s, u"pokemini"_s, u"sg1000"_s, u"sms"_s, u"gg"_s, u"md"_s, u"pce"_s, u"ngpc"_s, u"wswan"_s,
                                      u"lynx"_s, u"a2600"_s, u"a5200"_s, u"a7800"_s, u"coleco"_s, u"intv"_s, u"vectrex"_s };
    return light.contains(console);
}

// ---- RetroArch's settings

QString States::restored(const QString &text, const QHash<QString, QString> &ours, const QHash<QString, QString> &before)
{
    QString out = text;
    for (auto it = ours.cbegin(); it != ours.cend(); ++it) {
        const auto m = lineOf(it.key()).match(out);
        // One without a value of ours changes by itself as states are saved
        if (!m.hasMatch() || (!it->isNull() && m.captured(1) != *it))
            continue;
        const QString old = before.value(it.key());
        out.replace(m.capturedStart(), m.capturedLength(), old.isNull() ? QString() : it.key() + " = \""_L1 + old + "\"\n"_L1);
    }
    return out;
}

// What was there before is next to the settings, in case Pelihalli is closed before RetroArch
static QString notesOf(const QString &config) { return config + "/pelihalli-before.json"_L1; }

void States::putBack(const QString &config)
{
    const QJsonObject o = QJsonDocument::fromJson(readText(notesOf(config)).toUtf8()).object();
    if (o.isEmpty())
        return;
    QHash<QString, QString> ours, before;
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QJsonObject v = it->toObject();
        ours.insert(it.key(), v.contains("ours"_L1) ? u""_s + v.value("ours"_L1).toString() : QString());
        before.insert(it.key(), v.contains("before"_L1) ? u""_s + v.value("before"_L1).toString() : QString());
    }
    const QString file = config + "/retroarch.cfg"_L1, text = readText(file), now = restored(text, ours, before);
    if (now == text || writeText(QFileInfo(file).canonicalFilePath(), now.toUtf8())) {
        QFile::remove(notesOf(config));
        QFile::remove(config + "/pelihalli.cfg"_L1);
    }
}

QStringList States::prepare(const QString &id, const QString &token, const QString &console, const QString &file, const Retro &retro)
{
    if (!m_on || retro.config.isEmpty())
        return {};
    Game g{ token, file, retro };
    const bool alone = std::none_of(m_games.cbegin(), m_games.cend(), [&](const Game &o) { return o.retro.config == retro.config; });
    if (alone) // left from a time that Pelihalli wasn't there when RetroArch closed
        putBack(retro.config);

    const QString text = readText(retro.config + "/retroarch.cfg"_L1);
    QHash<QString, QString> ours{ { u"stdin_cmd_enable"_s, u"true"_s }, { u"savestate_auto_index"_s, u"true"_s }, { u"savestate_thumbnail_enable"_s, u"true"_s } };
    g.rewinds = valueOf(text, u"rewind_enable"_s) == "true"_L1;
    if (g.rewinds) { // the user's own way
        g.step = std::max(1, valueOf(text, u"rewind_granularity"_s).toInt());
    } else if (m_rewinds && isLight(console)) {
        g.rewinds = true;
        g.step = 3; // goes back three times as fast as it went forward
        ours.insert(u"rewind_enable"_s, u"true"_s);
        ours.insert(u"rewind_granularity"_s, QString::number(g.step));
    }
    QByteArray lines;
    QJsonObject notes;
    for (auto it = ours.cbegin(); it != ours.cend(); ++it) {
        lines += it.key().toUtf8() + " = \"" + it->toUtf8() + "\"\n";
        if (const QString before = valueOf(text, it.key()); before != *it) {
            QJsonObject o{ { u"ours"_s, *it } };
            if (!before.isNull())
                o.insert(u"before"_s, before);
            notes.insert(it.key(), o);
        }
    }
    if (valueOf(text, u"savestate_auto_index"_s) != "true"_L1) { // the slot moves along with the states
        QJsonObject o;
        if (const QString before = valueOf(text, u"state_slot"_s); !before.isNull())
            o.insert(u"before"_s, before);
        notes.insert(u"state_slot"_s, o);
    }
    QDir().mkpath(retro.config);
    const QString extra = retro.config + "/pelihalli.cfg"_L1;
    if ((alone && !notes.isEmpty() && !writeText(notesOf(retro.config), QJsonDocument(notes).toJson(QJsonDocument::Compact))) || !writeText(extra, lines))
        return {};

    QDir().mkpath(runtimeFolder());
    const QString pipe = pipeOf(token);
    if (::mkfifo(QFile::encodeName(pipe).constData(), 0600) != 0 || !open(g))
        return {};
    writeText(pipe + ".json"_L1, QJsonDocument(QJsonObject{ { u"file"_s, file }, { u"config"_s, retro.config }, { u"states"_s, retro.states }, { u"beside"_s, retro.beside }, { u"core"_s, retro.coreName }, { u"rewinds"_s, g.rewinds }, { u"step"_s, g.step } }).toJson());
    m_games.insert(id, g);
    bump();
    return { "--appendconfig="_L1 + extra };
}

// For reading as well: then it opens without anybody at the other end, which QProcess needs, and writing to it
// never fails when RetroArch is gone
bool States::open(Game &g)
{
    g.pipe = ::open(QFile::encodeName(pipeOf(g.token)).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    return g.pipe >= 0;
}

QString States::input(const QString &id) const
{
    const auto it = m_games.constFind(id);
    return it != m_games.cend() && it->pipe >= 0 ? pipeOf(it->token) : QString();
}

void States::resume(const QString &id, const QString &token)
{
    const QJsonObject o = QJsonDocument::fromJson(readText(pipeOf(token) + ".json"_L1).toUtf8()).object();
    Game g{ token, o.value("file"_L1).toString(), { o.value("config"_L1).toString(), o.value("states"_L1).toString(), o.value("beside"_L1).toBool(), o.value("core"_L1).toString() }, o.value("rewinds"_L1).toBool(), std::max(1, o.value("step"_L1).toInt()) };
    if (o.isEmpty() || !open(g))
        return;
    m_games.insert(id, g);
    bump();
}

void States::follow(const QSet<QString> &running)
{
    bool gone = false;
    for (auto it = m_games.begin(); it != m_games.end();) {
        if (running.contains(it.key())) {
            ++it;
            continue;
        }
        const Game g = *it;
        it = m_games.erase(it);
        ::close(g.pipe);
        QFile::remove(pipeOf(g.token));
        QFile::remove(pipeOf(g.token) + ".json"_L1);
        if (std::none_of(m_games.cbegin(), m_games.cend(), [&](const Game &o) { return o.retro.config == g.retro.config; }))
            putBack(g.retro.config);
        gone = true;
    }
    if (gone)
        bump();
}

// ---- States

// "Game.state" is slot 0, "Game.state7" slot 7. They're in RetroArch's folder of states, in one of those for each
// core or folder of games in it, or beside the game.
static int slotOf(const QString &name, const QString &game)
{
    const QString start = game + ".state"_L1;
    if (!name.startsWith(start))
        return -1;
    if (name.size() == start.size())
        return 0;
    bool number = false;
    const int slot = name.mid(start.size()).toInt(&number);
    return number && slot > 0 ? slot : -1;
}

QHash<QString, qint64> States::written(const Game &g) const
{
    const QString name = QFileInfo(g.file).completeBaseName();
    QStringList dirs;
    if (g.retro.beside) {
        dirs << QFileInfo(g.file).absolutePath();
    } else {
        dirs << g.retro.states;
        const auto below = [](const QString &dir) {
            QStringList out;
            for (const QString &d : QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                out << dir + u'/' + d;
            return out;
        };
        // States of another core can't be loaded
        const QStringList first = below(g.retro.states);
        QStringList its = first;
        if (!g.retro.coreName.isEmpty() && first.contains(g.retro.states + u'/' + g.retro.coreName))
            its = { g.retro.states + u'/' + g.retro.coreName };
        for (const QString &d : std::as_const(its))
            dirs << d << below(d);
    }
    QHash<QString, qint64> out;
    for (const QString &dir : std::as_const(dirs))
        for (const QFileInfo &f : QDir(dir).entryInfoList(QDir::Files))
            if (slotOf(f.fileName(), name) >= 0)
                out.insert(f.filePath(), f.lastModified().toMSecsSinceEpoch());
    return out;
}

QVariantMap States::of(const QString &id, int) const
{
    const auto g = m_games.constFind(id);
    if (g == m_games.cend())
        return { { u"works"_s, false }, { u"rewinds"_s, false }, { u"states"_s, QVariantList() } };
    const QString name = QFileInfo(g->file).completeBaseName();
    QList<QPair<qint64, QString>> files;
    const QHash<QString, qint64> all = written(*g);
    for (auto it = all.cbegin(); it != all.cend(); ++it)
        files.append({ *it, it.key() });
    std::sort(files.begin(), files.end(), std::greater<>());
    QVariantList states;
    QSet<int> seen; // the same slot in an older folder isn't the one RetroArch takes
    for (const auto &[when, path] : std::as_const(files)) {
        const int slot = slotOf(QFileInfo(path).fileName(), name);
        if (seen.contains(slot))
            continue;
        seen.insert(slot);
        const QString picture = path + ".png"_L1;
        states << QVariantMap{ { u"slot"_s, slot }, { u"saved"_s, when / 1000 }, { u"picture"_s, QFileInfo::exists(picture) ? QUrl::fromLocalFile(picture).toString(QUrl::FullyEncoded) + "?"_L1 + QString::number(when) : QString() } };
    }
    return { { u"works"_s, true }, { u"rewinds"_s, g->rewinds }, { u"states"_s, states } };
}

bool States::say(const QString &id, const QByteArray &line)
{
    const auto g = m_games.constFind(id);
    return g != m_games.cend() && ::write(g->pipe, line.constData(), size_t(line.size())) == line.size();
}

void States::after(const QString &id, int ms, const std::function<void()> &then)
{
    const QString token = m_games.value(id).token;
    if (!token.isEmpty())
        QTimer::singleShot(ms, this, [this, id, token, then] {
            if (m_games.value(id).token == token)
                then();
        });
}

void States::save(const QString &id)
{
    after(id, untilFocus, [this, id] {
        const QHash<QString, qint64> before = written(m_games.value(id));
        say(id, "SAVE_STATE\n");
        // Its picture comes a moment later
        const auto seen = std::make_shared<std::function<void(int)>>();
        *seen = [this, id, before, seen](int left) {
            const QHash<QString, qint64> now = written(m_games.value(id));
            for (auto it = now.cbegin(); it != now.cend(); ++it)
                if (*it != before.value(it.key(), -1)) {
                    after(id, 1000, [this] { bump(); });
                    bump();
                    *seen = {};
                    return;
                }
            if (left > 0) {
                after(id, look, [seen, left] { if (*seen) { const auto again = *seen; again(left - 1); } });
                return;
            }
            emit failed(tr("RetroArch didn't save a state. Some cores can't, and it isn't allowed in the hardcore mode of RetroAchievements."));
            *seen = {};
        };
        after(id, look, [seen] { const auto first = *seen; first(looks); });
    });
}

void States::load(const QString &id, int slot)
{
    after(id, untilFocus, [this, id, slot] { say(id, "LOAD_STATE_SLOT " + QByteArray::number(slot) + "\n"); });
}

void States::fastForward(const QString &id)
{
    after(id, untilFocus, [this, id] { say(id, "FAST_FORWARD\n"); });
}

void States::rewind(const QString &id, int seconds)
{
    after(id, untilFocus, [this, id, seconds] {
        const QString token = m_games.value(id).token;
        auto *t = new QTimer(this);
        t->setTimerType(Qt::PreciseTimer);
        const qint64 until = QDateTime::currentMSecsSinceEpoch() + qint64(seconds) * 1000 / m_games.value(id).step;
        connect(t, &QTimer::timeout, this, [this, id, token, t, until] {
            if (m_games.value(id).token != token || QDateTime::currentMSecsSinceEpoch() >= until || !say(id, "REWIND\n"))
                t->deleteLater();
        });
        t->start(every);
    });
}

bool States::remove(const QString &id, int slot)
{
    const Game g = m_games.value(id);
    if (g.token.isEmpty())
        return false;
    const QString name = QFileInfo(g.file).completeBaseName();
    bool gone = false;
    const QHash<QString, qint64> all = written(g);
    // The newest is the one that was shown
    QString file;
    for (auto it = all.cbegin(); it != all.cend(); ++it)
        if (slotOf(QFileInfo(it.key()).fileName(), name) == slot && (file.isEmpty() || *it > all.value(file)))
            file = it.key();
    if (!file.isEmpty() && QFile::moveToTrash(file)) {
        gone = true;
        if (QFile::exists(file + ".png"_L1))
            QFile::moveToTrash(file + ".png"_L1);
    }
    bump();
    return gone;
}
