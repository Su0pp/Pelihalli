#pragma once

#include "game.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QProcess>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QVariantMap>

#include <functional>
#include <memory>

// The EA app, Ubisoft Connect and Battle.net. Their games only run through them, so each is set up
// once in a Windows folder of its own, and shows up in the library as a tool. What it has installed
// is read from its own files there; nothing of it is changed.
class Launchers : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    // launcher → { state: "none" | "downloading" | "installing" | "ready", progress: 0–1, name, own,
    //              lists: whether it can show what you own, listing: being fetched }
    // `own` is true when its Windows folder is Pelihalli's, not another program's.
    Q_PROPERTY(QVariantMap list READ list NOTIFY changed)

public:
    static const QStringList &ids(); // "ea", "ubisoft", "battlenet": also the `source` of their games
    static QString nameOf(const QString &launcher);
    static QString entryId(const QString &launcher) { return launcher + QStringLiteral(":launcher"); }

    // Starts something in a launcher's Windows folder: the program with its arguments, what to add to
    // the environment, and where output goes. Returns the process, or null after telling the user.
    using Runner = std::function<QProcess *(const QString &launcher, const QStringList &command, const QHash<QString, QString> &env)>;
    Launchers(const Runner &run, QObject *parent = nullptr);
    ~Launchers() override;

    QVariantMap list() const;
    // What's ready, as the library knows it: launcher → whether the Windows folder is Pelihalli's
    void setReady(const QHash<QString, bool> &ready);

    // Downloads the launcher's installer from its maker and runs it.
    Q_INVOKABLE void setUp(const QString &launcher);
    Q_INVOKABLE void cancel(const QString &launcher);
    Q_INVOKABLE static QString nameFor(const QString &launcher) { return nameOf(launcher); }

    // The games you own, for EA and Battle.net. Their sites show them to a browser that's signed in: for
    // Battle.net the list itself, for EA a pass that lasts a few hours, which is used once and not kept.
    // The person copies the page. takeList() is false when there's nothing of the kind in the text.
    Q_INVOKABLE static void openSite(const QString &launcher);
    Q_INVOKABLE static void openList(const QString &launcher);
    Q_INVOKABLE bool takeList(const QString &launcher, const QString &text);
    Q_INVOKABLE bool takeListFromClipboard(const QString &launcher);
    void forget(const QString &launcher); // the list

    // The launcher's program in a Windows folder; empty when it isn't there.
    static QString program(const QString &launcher, const QString &prefix);
    // Which launcher a program is, or "".
    static QString launcherOf(const QString &program);
    // Its games: the installed ones and those you own, as far as they've been listed. Reads files, so it
    // belongs on a thread.
    static QList<Game> games(const QString &launcher, const QString &prefix);
    // What the launcher's program is given to play a game, or to install it.
    static QStringList arguments(const Game &game, bool install);
    static QHash<QString, QString> environment(const QString &launcher);
    // "C:\Games\X" in a Windows folder as a path here; empty when its drive isn't known.
    static QString localPath(const QString &prefix, const QString &windows);

signals:
    void changed();
    void owned(const QString &launcher); // there's a new list
    void installed(const QString &launcher, const QString &program);
    void failed(const QString &text);
    void message(const QString &text);

private:
    struct Job { QString step; double progress = 0; QNetworkReply *reply = nullptr; QProcess *process = nullptr; bool cancelled = false; int waited = 0; };
    void install(const QString &launcher, const QString &file);
    void finish(const QString &launcher, const QString &error = {});
    void look();
    struct Listing;
    void eaPage(const std::shared_ptr<Listing> &l);
    void eaOffers(const std::shared_ptr<Listing> &l);
    void eaAsk(const std::shared_ptr<Listing> &l, const QString &query, const QJsonObject &variables, const std::function<void(const QJsonObject &data)> &done);
    void keep(const QString &launcher, const QJsonArray &games);

    Runner m_run;
    QHash<QString, bool> m_ready;
    QHash<QString, std::shared_ptr<Job>> m_jobs;
    QSet<QString> m_listing;
    QNetworkAccessManager m_net;
    QTimer m_look;
};
