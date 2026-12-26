// Fills in what the menu shows from the game that is played.
#pragma once
#include "engine/game/app/menu.h"

namespace rage::app {

// The jobs, the belongings, whether there is a map and whether one can save.
void tellOfGame(MenuFacts& facts, game::Game& game);
// "1:05 played", for a saved game.
std::string playedFor(double seconds);

}  // namespace rage::app
