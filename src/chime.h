#pragma once

#include <QString>

// The sound for an achievement, played by PipeWire's or PulseAudio's own player.
namespace Chime {

bool canPlay();
// With the user's volume, and the user's own file if there's one
void play(bool rare);

} // namespace Chime
