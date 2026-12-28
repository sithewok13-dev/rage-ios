// The game's two films, which the player has converted, as no part of iOS plays the originals: see docs/films.md.
#pragma once
#include <string>

#include "engine/game/app/settings.h"

namespace rage::app {

inline constexpr const char* kOpeningFilm = "rage_intro";
inline constexpr const char* kClosingFilm = "rage_outro";

// base/video/NAME.mp4 in the game's folder, however it is written; empty if it is not there or has nothing in it.
std::string findFilm(const std::string& gameDir, const std::string& name);

// Its music, effects and voices are one, so it is as loud as the loudest of them.
float filmVolume(const Settings& settings);

}  // namespace rage::app
