#pragma once

#include <QProcessEnvironment>
#include <QStringList>

// What differs on NixOS. Programs made for other distributions don't start there, so Pelihalli's package
// (nix/package.nix) brings the ones it needs and names them in the environment:
//   PELIHALLI_PROGRAM     the file that starts Pelihalli, since the running one is wrapped
//   PELIHALLI_LEGENDARY, PELIHALLI_GOGDL, PELIHALLI_COMET     instead of the ones it would download
//   PELIHALLI_RUN         starts a program with the libraries and paths other distributions have
//   PELIHALLI_PCI_IDS, PELIHALLI_CORE_INFO     lists that are under /usr elsewhere
// Without them everything is as on any other distribution.
namespace Host {

// The file or folder that such a variable names, or "" when it isn't there
QString named(const char *variable);

// How others start Pelihalli: "pelihalli" when that leads here, or the whole path
QString program();
// The same as a path, to start it again right away
QString file();

// The command for a program that may be made for other distributions. `env` is what it runs with.
QStringList fit(const QStringList &command, QProcessEnvironment &env);
// Public for the tests: `store` is where Nix keeps everything
QStringList fit(const QStringList &command, const QString &runner, const QString &store = QStringLiteral("/nix/store/"));

// Takes the package's own Qt folders out of the environment, which games would load the wrong Qt from.
// Called once Qt has read them.
void tidy();
QString without(const QString &paths, const QString &store); // for the tests

}
