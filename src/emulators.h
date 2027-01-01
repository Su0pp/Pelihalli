#pragma once

#include "game.h"
#include "states.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

// Games for consoles: folders of them, and the emulators that run them.
//
// A console's games come from the folders the user added for it. Each is an entry with the source
// "rom" and the console in `platform`; an own game with a console there is run the same way.
// Emulators are looked for as regular programs and as Flatpaks, or can be any file, such as an
// AppImage. RetroArch runs a console with one of the cores that were downloaded in it.
class Emulators : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    // [{ id, name, found, way, ways: [{ id, name }], consoles, needs }]. `way` is how it's started:
    // "native", "flatpak", "appimage" for the newest one there is, or the file chosen for it.
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
    // [{ path, console, name, there }]
    Q_PROPERTY(QVariantList folders READ folders NOTIFY changed)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
public:
    struct Console
    {
        QString id, name;
        QStringList folders;     // what a folder of its games is often called, in plain letters
        QStringList extensions;
        QStringList emulators;   // best first, without RetroArch
        QStringList cores;       // RetroArch's, best first
        QString covers;          // its names on RetroArch's server of covers, "a|b"; "" when it has none
        QByteArray igdb;         // its numbers on IGDB
    };
    // The console of a folder with games for more than one: each file is judged by itself
    static constexpr QLatin1StringView several{ "several" };
    struct Folder { QString path, console; };
    struct Start { QStringList command; bool flatpak = false; QString error, name; bool retro = false; States::Retro about = {}; }; // `name` of what runs it; `about` for RetroArch

    explicit Emulators(QObject *parent = nullptr);

    static const QList<Console> &consoles();
    static const Console *console(const QString &id);

    QVariantList list() const;
    QVariantList folders() const;
    bool scanning() const { return m_scanning; }
    Q_INVOKABLE static QVariantList consoleList(); // [{ id, name }]
    Q_INVOKABLE static QString consoleName(const QString &id);
    // The console a file is for, when that's plain from its name; "" otherwise
    Q_INVOKABLE static QString consoleOf(const QString &file);

    Q_INVOKABLE void setWay(const QString &emulator, const QString &way);
    // What can run a console's games here: [{ id, name }], ids like "mgba" or "retroarch:snes9x"
    Q_INVOKABLE QVariantList choices(const QString &console) const;
    Q_INVOKABLE QString choice(const QString &console) const; // the one that's used; "" when there's none
    Q_INVOKABLE QString missing(const QString &console) const; // what to do when there's none
    // System files that the emulator for a console's games doesn't have yet, in words; "" when all is there.
    // They're the user's own to bring, so this only tells what and where.
    Q_INVOKABLE QString needs(const QString &console, const QString &wanted) const;
    Q_INVOKABLE void choose(const QString &console, const QString &id);

    // What's in a folder: [{ path, console, count, about, unknown }], for itself, for subfolders
    // named after a console, or both. `unknown` counts files that are games, but don't say for
    // which console; a folder with only those comes with an empty console.
    Q_INVOKABLE static QVariantList look(const QString &path);
    Q_INVOKABLE static QVariantMap describe(const QString &path, const QString &console);
    // The same for the folders the emulators know, new ones only
    Q_INVOKABLE QVariantList suggestions() const;
    Q_INVOKABLE void add(const QVariantList &folders); // [{ path, console }]
    Q_INVOKABLE void remove(const QString &path);
    Q_INVOKABLE void scan();

    // How to run a game. `wanted` is an id from choices(), or "" for the console's own choice.
    Start start(const QString &console, const QString &file, const QString &wanted) const;

    // Whether a game is still where it was. ScummVM's are folders, with a file's name that needn't exist.
    static bool there(const Game &game);
    // Versions and discs of one game have the same of this. "" stands alone.
    static QString setOf(const Game &game);
    // What tells versions apart: "Europe", "Disc 2", "Rev 1"
    static QStringList tags(const Game &game);
    static QStringList labels(const QList<const Game *> &versions); // short, and different for each
    // The one to begin with goes first: the first disc, no trial version, the region that fits
    static bool before(const Game &a, const Game &b);

    // Opens an emulator by itself, for its settings. Returns what went wrong, or ""
    Q_INVOKABLE QString open(const QString &emulator) const;

    // Public for the tests
    static QList<Game> gamesIn(const Folder &folder, const QStringList &except = {}, QStringList *unknown = nullptr);
    QString report() const; // what was found and where, for `pelihalli --emulators`
    // The same from an arcade game's short name: ("arcade", "sf2.zip") → "Street Fighter II: The World Warrior"
    static QString gameName(const QString &console, const QString &file);
    // A name for the file as the usual lists of games write it, where its own is a short one
    static QString titled(const QString &console, const QString &file);
    Q_INVOKABLE static QString cleanName(const QString &file);  // "Zelda, The (USA) (Rev 1).gba" → "The Zelda"
    static QString discConsole(const QString &file); // from the disc itself, or ""
    static QHash<QString, QString> readSfo(const QByteArray &data);

signals:
    void changed();
    void scanningChanged();
    void found(const QList<Game> &games);

private:
    // `file` is where an emulator keeps `path`, which is `real` out here
    struct Hint { QString emulator, file, path, real = {}; };
    QList<Hint> hints() const;
    struct Program;
    static const QList<Program> &programs();
    static const Program *program(const QString &id);
    QString resolve(const QString &console, const QString &wanted) const; // the choice that counts
    static QString fileOf(const Program &p, const QString &way); // the program itself
    QString wayOf(const Program &p) const; // "" when it isn't there
    QStringList cores() const;             // that RetroArch has, without "_libretro.so"
    void save();
    void watch();

    QList<Folder> m_folders;
    QFileSystemWatcher m_watch;
    QTimer m_again;
    bool m_scanning = false, m_scanAgain = false;
};
