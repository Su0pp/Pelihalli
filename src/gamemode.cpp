#include "gamemode.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>

using namespace Qt::StringLiterals;

GameMode::GameMode() : m_enabled(QSettings().value(u"tellShell"_s, true).toBool()) {}

void GameMode::setEnabled(bool on)
{
    m_enabled = on;
    m_told.clear();
    QSettings().setValue(u"tellShell"_s, on);
}

QString GameMode::program()
{
    if (const QString found = QStandardPaths::findExecutable(u"NewShell"_s); !found.isEmpty())
        return found;
    // Started from the folder it was built in, perhaps
    for (const QString &pid : QDir(u"/proc"_s).entryList({ u"[0-9]*"_s }, QDir::Dirs)) {
        const QString exe = QFile::symLinkTarget("/proc/"_L1 + pid + "/exe"_L1);
        if (exe.endsWith("/NewShell"_L1) && QFileInfo(exe).isExecutable())
            return exe;
    }
    return {};
}

static qint64 parentOf(qint64 pid, const QString &proc)
{
    QFile f(proc + u'/' + QString::number(pid) + "/stat"_L1);
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    // "12 (name) S 1 …", where the name may hold anything, brackets too
    const QByteArray line = f.readAll();
    return line.mid(line.lastIndexOf(')') + 2).split(' ').value(1).toLongLong();
}

qint64 GameMode::outermost(const QList<qint64> &pids, const QString &proc)
{
    QList<qint64> tops;
    for (const qint64 pid : pids)
        if (!pids.contains(parentOf(pid, proc)))
            tops << pid;
    // Several when something came loose from the rest; the oldest is the likely one
    return tops.isEmpty() ? 0 : *std::min_element(tops.begin(), tops.end());
}

void GameMode::follow(const QHash<QString, QList<qint64>> &playing)
{
    m_told.removeIf([&](const auto &told) { return !playing.contains(told.key()); });
    QString shell;
    for (auto it = playing.begin(); it != playing.end(); ++it) {
        // Its first process may leave while the game goes on: then it's another one's turn
        if (it->contains(m_told.value(it.key())))
            continue;
        const qint64 pid = outermost(*it);
        if (!pid)
            continue;
        m_told.insert(it.key(), pid);
        if (shell.isEmpty() && (shell = program()).isEmpty())
            return;
        // One that's too old for this says so and does nothing
        QProcess p;
        p.setProgram(shell);
        p.setArguments({ u"game-mode"_s, u"hold"_s, QString::number(pid) });
        p.setStandardOutputFile(QProcess::nullDevice());
        p.setStandardErrorFile(QProcess::nullDevice());
        p.startDetached();
    }
}
