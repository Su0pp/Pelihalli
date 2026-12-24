#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QVariantMap>

class Database;
class GameModel;
class Online;

// How well a game runs on Linux: ProtonDB's rating by its players, and what Are We Anti-Cheat Yet?
// knows about its anti-cheat. Ratings are asked for when a game's page opens and kept for a
// week; the anti-cheat list is one file, fetched once a week.
class Compat : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY changed)
public:
    Compat(Database *db, const GameModel *games, Online *online, QObject *parent = nullptr);
    void load();
    int revision() const { return m_revision; }

    // { tier: "platinum" | "gold" | "silver" | "bronze" | "borked" | "native" | "pending" | "",
    //   trending, reports, page,
    //   antiCheat: "supported" | "running" | "planned" | "broken" | "denied" | "", names, antiCheatPage }
    Q_INVOKABLE QVariantMap info(const QString &id, int revision = 0) const;
    // Looks up what isn't known about a game
    Q_INVOKABLE void open(const QString &id);

    // Public for the tests: the list by "steam:<app>" and by plain name
    static QHash<QString, QJsonObject> parseList(const QByteArray &json);

signals:
    void changed();

private:
    void readList();

    Database *m_db;
    const GameModel *m_games;
    Online *m_online;
    struct Rating { QJsonObject json; qint64 fetched = 0; };
    QHash<QString, Rating> m_ratings; // by Steam app
    QHash<QString, QJsonObject> m_list;
    QSet<QString> m_asked;
    bool m_listAsked = false;
    int m_revision = 0;
};
