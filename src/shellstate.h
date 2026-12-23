// SPDX-FileCopyrightText: 2026 Kuva contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDir>
#include <QFileInfo>
#include <QString>

// Where NewShell keeps its state (the wallpaper of each monitor, among others).
namespace ShellState {

// $XDG_STATE_HOME (Qt only knows it from 6.7 on).
inline QString root()
{
    const QString state = qEnvironmentVariable("XDG_STATE_HOME");
    return state.isEmpty() ? QDir::homePath() + QStringLiteral("/.local/state") : state;
}

// NewShell was called shell-new before, and moves the old folder to the new name on its
// first start, but only while the new one doesn't exist. So the old folder is used as
// long as it is the only one, and "newshell" is never created next to it.
inline QString dir()
{
    const QString now = root() + QStringLiteral("/newshell");
    const QString before = root() + QStringLiteral("/shell-new");
    return !QFileInfo(now).isDir() && QFileInfo(before).isDir() ? before : now;
}

} // namespace ShellState
