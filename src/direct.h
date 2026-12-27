#pragma once

#include "game.h"

#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <memory>

// itch.io and Humble Bundle: stores that give out plain files instead of having a program of
// their own. This lists what's owned, downloads a file, unpacks it and finds what to start in it.
//
// itch.io has an interface for this, with a key that you make on its site. Humble Bundle has none
// since November 2026, so its library pages are read, with the session of your browser. How they
// are put together was learned from humble-cli (github.com/smbl64/humble-cli, MIT licence); they
// can change any day. Key and session are in ~/.config/pelihalli/<store>/session.json, which only
// you can read, and are only ever sent to the store itself: not to the servers the files come
// from, and not to any log.
//
// The game's folder also gets .pelihalli-files.json, the list of what was put there, so an update
// can take out what's no longer part of the game and leave alone what isn't on it.
class Direct : public QObject
{
    Q_OBJECT
public:
    explicit Direct(QObject *parent = nullptr) : QObject(parent) {}

    struct File
    {
        QString id, name, version, md5; // the name of the file, as the store has it
        QString label;
        QUrl url;
        qint64 size = 0;
        int score = 0;
    };
    struct List { bool ok = false, refused = false; QSet<QString> ids; QList<Game> games; int missing = 0;
        QStringList others; // what's there but can't be installed, and why: "Name (Steam key)"
        QString problem; };  // why the list may not be all of it
    struct Progress { QString step; qint64 done = 0, total = 0; double speed = 0; }; // bytes, and a second

    QString account(const QString &store) const; // its name, "" when signed out
    void signIn(const QString &store, const QString &secret, const std::function<void(const QString &error)> &done);
    void signOut(const QString &store);
    // With `all`, what's known about Humble's bundles is looked up again
    void list(const QString &store, bool all, const std::function<void(const List &)> &done);
    // What there is to download of a game for a platform, the best first. Humble's addresses only
    // work for a while and take longer to get, so they're empty unless `links` is set.
    void files(const Game &game, const QString &platform, bool links, const std::function<void(const QList<File> &, const QString &error)> &done);
    // The one that was chosen, or what comes closest to it now
    static File same(const QList<File> &files, const QString &chosen);

    // One at a time. `done` has the file that's there now, and isn't called after stop().
    void install(const Game &game, const std::function<void(const Progress &)> &progress, const std::function<void(const File &, const QString &error)> &done);
    void stop();
    bool placing() const; // the files are being put in place, which is no moment to stop

    // ---- What's in a game's folder. Public for the tests.
    static bool put(const QString &stage, const QString &folder); // false when it can't be written
    static QStringList programs(const QString &folder, bool windows, const QString &name); // best first, as full paths
    static QString installerIn(const QString &folder);
    static QString installerKind(const QString &file); // "inno", "nsis", "msi", "other" or "" when it's none
    static QStringList installerCommand(const QString &file, const QString &to);
    static QString secretIn(const QString &store, const QString &text);
    static List parseItch(const QList<QJsonObject> &owned, const QList<QJsonObject> &collected);
    static QList<File> parseUploads(const QByteArray &json, const QString &platform);
    static QByteArray flightOf(const QByteArray &html); // the data in a page of Humble's
    static QList<QJsonValue> rowsOf(const QByteArray &flight);
    static QJsonObject holding(const QJsonValue &in, const QString &key); // the first object with that key
    static QJsonObject bundleOf(const QByteArray &html); // what's in a bundle, or a page of one product
    static QList<Game> parseBundle(const QString &bundle, const QJsonObject &item, QStringList *others = nullptr);
    static QList<QJsonObject> allWith(const QByteArray &flight, const QString &key); // every object with it
    static QList<File> parseDownloads(const QJsonObject &product, const QString &platform, const QJsonObject &links);
    static QJsonObject linksIn(const QJsonValue &signedUrls);

private:
    using Answer = std::function<void(int status, const QByteArray &body)>;
    struct Run
    {
        Game game;
        File file;
        std::function<void(const Progress &)> progress;
        std::function<void(const File &, const QString &)> done;
        std::shared_ptr<QFile> out;
        QPointer<QNetworkReply> reply;
        QPointer<QProcess> process;
        QElapsedTimer clock;
        Progress now;
        qint64 expected = 0; // by the server, 0 when it didn't say
        qint64 since = 0; // bytes at the last look at the clock
        int tries = 0;
        bool stopped = false, placing = false, resumed = false, restarted = false;
    };
    using RunPtr = std::shared_ptr<Run>;

    static QString sessionFile(const QString &store);
    static QString secret(const QString &store);
    static QNetworkRequest request(const QString &store, const QUrl &url, const QString &key);
    void get(const QString &store, const QString &path, const Answer &done, const QString &key = {}, int tries = 4);
    void pages(const QString &path, const QString &name, const std::function<void(bool ok, int status, const QList<QJsonObject> &)> &done, int page = 1, const QList<QJsonObject> &before = {});
    // A page of Humble's, or its data only; `post` calls one of its actions
    void page(const QString &path, bool data, const Answer &done, const QString &key = {}, int tries = 3);
    void humbleList(bool all, const std::function<void(const List &)> &done);
    void humbleLinks(const QString &bundle, const QString &product, const std::function<void(const QJsonObject &links, int status)> &done);
    void findAction(const QString &name, const QString &path, const std::function<void(const QString &action, int status)> &done);
    // Everything under "Purchased", which has more than the bundles that are in the page itself
    struct Purchases { bool ok = false; int status = 0; QList<QJsonObject> items; };
    void purchases(const std::function<void(const Purchases &)> &done, int page = 1, const QList<QJsonObject> &before = {}, int tries = 3);
    void askAction(const QString &bundle, const QString &product, const QString &action, const std::function<void(const QJsonObject &links, int status)> &done, int tries = 3);
    void look(const RunPtr &run); // gets the address and starts or goes on with the download
    void collections(const std::function<void(const QList<QJsonObject> &)> &done);
    void end(const RunPtr &run, const QString &error);
    void download(const RunPtr &run, const QUrl &url, bool signedUrl);
    void receive(const RunPtr &run, QNetworkReply *reply, qint64 from);
    void arrived(const RunPtr &run);
    void unpack(const RunPtr &run, const QString &file, bool again);
    void place(const RunPtr &run);
    void start(const RunPtr &run, const QStringList &command, const std::function<void(bool)> &done);

    QNetworkAccessManager m_net;
    RunPtr m_run;
    QHash<QString, QString> m_actions; // the numbers of the site's actions, until Humble changes them
};
