#pragma once

#include <QProcessEnvironment>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// The switches around a game: MangoHud, GameMode, Gamescope and a frame limit.
//
// Kept as a map with only what was chosen, for each game and as defaults for all:
//   hud: bool        MangoHud's numbers on the screen
//   gamemode: bool   Feral's GameMode
//   gamescope: bool  runs in a Gamescope of the screen's size, with
//     size: "1920x1080"   what the game sees; "" for the screen's own
//     window: "x11" | "sdl" | "wayland"      how Gamescope opens its window; "" for what suits
//     upscale: "fsr" | "nis" | "integer"     how that's made to fit; "" leaves it to Gamescope
//   screen, hz, vrr, hdr   the screen while it runs; see GameDisplay
//   fps: int         frames a second at most, 0 for no limit
//   measure: bool    MangoHud writes the frame rate down for the overlay; not kept, but added from Settings
namespace Extras {

// Which of the programs are there: { mangohud, mangoapp, gamemode, gamescope }, and whether
// NVIDIA's driver is in use: { nvidia }
QVariantMap tools();
// A game's own choices on top of the defaults
QVariantMap together(const QVariantMap &defaults, const QVariantMap &own);
QVariantMap parse(const QByteArray &json);
QByteArray write(const QVariantMap &extras);

struct Wrap { QStringList before; QList<std::pair<QString, QString>> env; };
// What to put before the command and in its environment. Missing programs are left out.
Wrap wrap(const QVariantMap &extras, const QVariantMap &tools, const QSize &screen, bool windows);
// What goes around a game of Steam's
Wrap steamWrap(const QVariantMap &extras, const QVariantMap &tools, const QSize &screen);
// The user's own launch options without what `ours` already does: the same variables, and the same programs
QString without(const QString &own, const Wrap &ours);
// Both together, as launch options for Steam
QString combine(const Wrap &ours, const QString &own);
// The same as launch options for Steam; empty when there's nothing to add
QString forSteam(const QVariantMap &extras, const QVariantMap &tools, const QSize &screen);

} // namespace Extras
