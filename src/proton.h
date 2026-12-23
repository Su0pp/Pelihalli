#pragma once

#include "steam.h"

#include <QCryptographicHash>
#include <QFile>
#include <QHash>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QProcess>
#include <QQmlEngine>
#include <QTemporaryDir>
#include <QVariantList>

class QNetworkReply;

// Proton versions: which are installed, and downloading more.
//
// GE-Proton, dwproton and UMU-Proton are downloaded from their projects' releases, checked
// against the published checksum and unpacked next to Steam's own compatibility tools, so
// Steam and umu-launcher find them too. Valve only hands out its Proton through Steam, so
// for that one Steam is asked to install it.
class Proton : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // [{ key, title, about, web }], in the order they're shown
    Q_PROPERTY(QVariantList sources READ sources CONSTANT)
    // [{ path, name, source, removable }]
    Q_PROPERTY(QVariantList installed READ installed NOTIFY installedChanged)
    // Valve's versions: [{ appId, name, installed }]
    Q_PROPERTY(QVariantList valve READ valve NOTIFY installedChanged)
    // source key → { state: "" | "loading" | "ready" | "failed", list: [{ tag, date, size, installed, preview }] }
    Q_PROPERTY(QVariantMap releases READ releases NOTIFY releasesChanged)
    // tag → { progress: 0–1, step: "waiting" | "downloading" | "checking" | "unpacking" }
    Q_PROPERTY(QVariantMap jobs READ jobs NOTIFY jobsChanged)

public:
    explicit Proton(QObject *parent = nullptr);
    ~Proton() override;

    struct Release { QString tag, date, url, archive, sumUrl, sha256; qint64 size = 0; bool preview = false; };
    struct Build { QString path, name, source; bool removable = false; };

    QVariantList sources() const;
    QVariantList installed() const;
    QVariantList valve() const;
    QVariantMap releases() const;
    QVariantMap jobs() const;

    Q_INVOKABLE void scan();
    // Looks up a source's releases; again only when `force` is set or it failed before.
    Q_INVOKABLE void fetch(const QString &source, bool force = false);
    Q_INVOKABLE void install(const QString &source, const QString &tag);
    Q_INVOKABLE void cancel(const QString &tag);
    Q_INVOKABLE void remove(const QString &path);
    Q_INVOKABLE void installValve(const QString &appId);
    Q_INVOKABLE void openFolder();

    // How a choice is shown: "" is the newest UMU-Proton, "GE-Proton" the newest GE-Proton
    // (umu-launcher fetches both by itself), anything else a build's folder.
    Q_INVOKABLE static QString nameOf(const QString &choice);

    // Public for the tests
    static QList<Release> parseReleases(const QByteArray &json, bool *ok);
    static QList<Build> findBuilds(const QString &steamRoot, const QString &home);
    static QString toolsFolder(const QString &steamRoot, const QString &home);

signals:
    void installedChanged();
    void releasesChanged();
    void jobsChanged();
    void message(const QString &text);
    void failed(const QString &text);

private:
    struct Job
    {
        Release release;
        QString step = QStringLiteral("waiting");
        double progress = 0;
        QPointer<QNetworkReply> reply;
        std::unique_ptr<QTemporaryDir> dir; // inside the tools folder, so the last step is a rename
        std::unique_ptr<QFile> file;
        QCryptographicHash sha512{ QCryptographicHash::Sha512 };
        QCryptographicHash sha256{ QCryptographicHash::Sha256 };
        QPointer<QProcess> tar;
        bool cancelled = false;
    };
    struct Listing { QString state; QList<Release> list; };

    void ask(const QString &source, const QStringList &urls);
    void next();
    void download(const std::shared_ptr<Job> &job);
    void check(const std::shared_ptr<Job> &job);
    void unpack(const std::shared_ptr<Job> &job);
    void end(const std::shared_ptr<Job> &job, const QString &error);
    void setProgress(const std::shared_ptr<Job> &job, double value);
    bool has(const QString &tag) const;

    Steam::Install m_steam;
    QString m_tools;
    QList<Build> m_builds;
    QHash<QString, QString> m_valveApps; // app id → name
    QHash<QString, Listing> m_releases;
    QList<std::shared_ptr<Job>> m_jobs;  // the first is being worked on
    QNetworkAccessManager m_net;
};
