#pragma once

#include <QHash>
#include <QList>
#include <QString>

// Tells NewShell which program is the running game, so that its game mode is also on for games
// in a window. NewShell watches that program itself and ends game mode when it's gone, whatever
// happens to Pelihalli meanwhile.
class GameMode
{
public:
    GameMode();
    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);

    // The processes of each running game, by its id. Called again and again while one runs.
    void follow(const QHash<QString, QList<qint64>> &playing);

    // NewShell: from PATH, or else the one that is running. Empty when there's none.
    static QString program();
    // The process the others came from: it's there from the start until the game is over
    static qint64 outermost(const QList<qint64> &pids, const QString &proc = QStringLiteral("/proc"));

private:
    bool m_enabled;
    QHash<QString, qint64> m_told; // game → the process NewShell was told about
};
