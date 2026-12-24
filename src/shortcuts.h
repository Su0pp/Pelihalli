#pragma once

#include "game.h"

#include <QObject>
#include <QQmlEngine>
#include <QTimer>

class GameModel;

// Games as entries of the system's app menu and files on the desktop, which start them with
// `pelihalli --play`. All that's installed can be in the menu by itself, or games one by one.
class Shortcuts : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool all READ all WRITE setAll NOTIFY changed) // every installed game is in the app menu
    Q_PROPERTY(int revision READ revision NOTIFY changed)
public:
    explicit Shortcuts(const GameModel *games, QObject *parent = nullptr);

    bool all() const;
    void setAll(bool on);
    int revision() const { return m_revision; }
    // { menu, desktop }: whether it has one of its own there
    Q_INVOKABLE QVariantMap state(const QString &id, int revision = 0) const;
    // `where` is "menu" or "desktop"
    Q_INVOKABLE void set(const QString &id, const QString &where, bool on);
    // Soon after games changed
    void follow() { m_soon.start(); }

    // Public for the tests
    static QByteArray entry(const Game &game, const QString &program, const QString &icon, bool automatic);
    static QString menuFolder();
    void sync();

signals:
    void changed();
    void message(const QString &text);
    void failed(const QString &text);

private:
    static QString fileFor(const QString &folder, const QString &id);
    static bool isAutomatic(const QString &file);
    static QString program();
    QString iconFor(const Game &game) const;
    bool write(const QString &file, const Game &game, bool automatic) const;

    const GameModel *m_games;
    QTimer m_soon;
    int m_revision = 0;
};
