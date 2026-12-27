// Fills in what the menu shows from the game that is played.
#pragma once
#include "engine/formats/installation.h"
#include "engine/game/app/menu.h"

namespace rage::app {

// The jobs, the belongings, whether there is a map and whether one can save.
void tellOfGame(MenuFacts& facts, game::Game& game);
// What `here`, the game's folder on this device, lacks. Of the levels only those that have an end, see Campaign::openMaps.
std::vector<MenuFacts::Place> missingPlaces(const Installation& here);
// "1:05 played", for a saved game.
std::string playedFor(double seconds);

}  // namespace rage::app
