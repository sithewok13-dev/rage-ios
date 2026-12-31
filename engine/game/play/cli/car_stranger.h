// The same as stranger.h at the wheel: every vehicle that the level has for the player, each of its guns with rounds and
// without, all that it can put to use, repair, and each button in the middle of each other one; and what goes on when he gets
// off, is dead, or lies on the roof meanwhile. The vehicle stays about where it is. Hands out all of it.
#pragma once
#include <functional>
#include <string>

#include "engine/game/play/game.h"

namespace rage::game {

struct CarStranger {
    std::function<Game&()> game;
    std::string place;
    bool mixed = true;
    bool things = false;  // only what lies about, and the vehicles of others
    int tryAll();  // prints a line for each thing; returns how many of them begin with ODD
};

}  // namespace rage::game
