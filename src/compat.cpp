#include "compat.h"
#include "library.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace {
constexpr qint64 week = 7 * 24 * 60 * 60;
QString listFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/pelihalli/anti-cheat.json"_L1; }
}

Compat::Compat(Database *db, const GameModel *games, Online *online, QObject *parent) : QObject(parent), m_db(db), m_games(games), m_online(online) {}

void Compat::load()
{
    const auto known = m_db->ratings();
    for (auto it = known.begin(); it != known.end(); ++it)
        m_ratings.insert(it.key(), { QJsonDocument::fromJson(it->first).object(), it->second });
    readList();
}

QHash<QString, QJsonObject> Compat::parseList(const QByteArray &json)
{
    QHash<QString, QJsonObject> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).array()) {
        const QJsonObject g = v.toObject();
        QStringList names;
        for (const QJsonValue &a : g.value("anticheats"_L1).toArray())
            names << a.toString();
        const QString status = g.value("status"_L1).toString().toLower(), slug = g.value("slug"_L1).toString();
        if (names.isEmpty() || !QStringList{ u"supported"_s, u"running"_s, u"planned"_s, u"broken"_s, u"denied"_s }.contains(status))
            continue;
        const QJsonObject entry{ { u"status"_s, status }, { u"names"_s, names.join(u", "_s) }, { u"slug"_s, slug }, { u"native"_s, g.value("native"_L1).toBool() } };
        if (const QString app = g.value("storeIds"_L1).toObject().value("steam"_L1).toString(); !app.isEmpty())
            out.insert("steam:"_L1 + app, entry);
        if (const QString plain = Online::plainName(g.value("name"_L1).toString()); !plain.isEmpty())
            out.insert(plain, entry);
    }
    return out;
}

void Compat::readList()
{
    QFile f(listFile());
    if (f.open(QIODevice::ReadOnly))
        m_list = parseList(f.readAll());
}

QVariantMap Compat::info(const QString &id, int) const
{
    const Game *g = m_games->find(id);
    if (!g || g->kind != "game"_L1)
        return {};
    QVariantMap out;
    const QString app = m_online->steamIdOf(id);
    if (const QJsonObject r = m_ratings.value(app).json; !app.isEmpty() && !r.isEmpty()) {
        out.insert(u"tier"_s, r.value("tier"_L1).toString());
        out.insert(u"trending"_s, r.value("trendingTier"_L1).toString());
        out.insert(u"reports"_s, r.value("total"_L1).toInt());
        out.insert(u"page"_s, "https://www.protondb.com/app/"_L1 + app);
    }
    const auto listed = m_list.contains("steam:"_L1 + app) ? m_list.constFind("steam:"_L1 + app) : g->emulated() ? m_list.cend() : m_list.constFind(Online::plainName(g->name));
    if (listed != m_list.cend()) {
        out.insert(u"antiCheat"_s, listed->value("status"_L1).toString());
        out.insert(u"names"_s, listed->value("names"_L1).toString());
        out.insert(u"antiCheatPage"_s, "https://areweanticheatyet.com/game/"_L1 + listed->value("slug"_L1).toString());
    }
    return out;
}

void Compat::open(const QString &id)
{
    const Game *g = m_games->find(id);
    if (!g || g->kind != "game"_L1 || !Online::enabled())
        return;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (!m_listAsked && QFileInfo(listFile()).lastModified().toSecsSinceEpoch() < now - week) {
        m_listAsked = true;
        m_online->get(QUrl(Online::address(u"anticheat"_s, u"/games.json"_s)), [this](int status, const QByteArray &body) {
            if (status != 200 || parseList(body).isEmpty()) // the old one goes on being used
                return;
            QDir().mkpath(QFileInfo(listFile()).absolutePath());
            QSaveFile f(listFile());
            if (f.open(QIODevice::WriteOnly)) {
                f.write(body);
                f.commit();
            }
            m_list = parseList(body);
            ++m_revision;
            emit changed();
        });
    }
    const QString app = m_online->steamIdOf(id);
    if (app.isEmpty() || m_asked.contains(app) || now - m_ratings.value(app).fetched < week)
        return;
    m_asked.insert(app);
    m_online->get(QUrl(Online::address(u"protondb"_s, "/api/v1/reports/summaries/"_L1 + app + ".json"_L1)), [this, app, now](int status, const QByteArray &body) {
        // 404: nobody has reported it yet
        const QJsonObject json = QJsonDocument::fromJson(body).object();
        if (status != 404 && !json.contains("tier"_L1)) {
            m_asked.remove(app);
            return;
        }
        const Rating r{ status == 404 ? QJsonObject() : json, now };
        m_ratings.insert(app, r);
        m_db->saveRating(app, QJsonDocument(r.json).toJson(QJsonDocument::Compact), now);
        ++m_revision;
        emit changed();
    });
}
