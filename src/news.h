#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QVariantList>

class GameModel;
class Online;

// What games' makers post on Steam: news and patch notes, for every game that's sold there wherever
// this copy is from. Kept in ~/.cache/pelihalli/news.
class News : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool looking READ looking NOTIFY changed)
public:
    News(const GameModel *games, Online *online, QObject *parent = nullptr);

    int revision() const { return m_revision; }
    bool looking() const { return !m_queue.isEmpty() || !m_asked.isEmpty(); }

    // A game's posts, newest first: [{ key, title, date, patch, url, about, picture,
    // fresh: since it was last played }]
    Q_INVOKABLE QVariantList of(const QString &id, int revision = 0) const;
    // One to read: [{ html }] and [{ image }], in turn
    Q_INVOKABLE QVariantList article(const QString &id, const QString &key) const;
    Q_INVOKABLE void open(const QString &id);

    // The posts of the games that are installed, favourites or were played lately, all together and newest
    // first; as in of(), with id, game (its name) and hero
    Q_INVOKABLE QVariantList feed(int revision = 0) const;
    Q_INVOKABLE void look(bool now = false);

    struct Post { QString key, title, url, text; qint64 date = 0; bool patch = false; };
    // Public for the tests
    static QList<Post> parse(const QByteArray &json);
    static QVariantList blocks(const QString &text, const QString &color = {}); // Steam's own markup as HTML that Qt shows
    static QString plain(const QString &text, qsizetype most); // the first words

signals:
    void changed();

private:
    struct Page { QList<Post> posts; qint64 fetched = 0; };
    const Page &page(const QString &app) const;
    QString appOf(const QString &id) const;
    QStringList followed() const; // games, those played last first
    void ask(const QString &app);
    void next();
    QVariantMap entry(const Post &p, qint64 lastPlayed) const;

    const GameModel *m_games;
    Online *m_online;
    mutable QHash<QString, Page> m_pages; // by app
    QStringList m_queue;
    QSet<QString> m_asked;
    QTimer m_timer;
    QString m_waiting; // the game that's open, while it isn't known yet which it is on Steam
    int m_revision = 0;
};
