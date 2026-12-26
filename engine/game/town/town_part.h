// Everything of the towns that happens in a level: who opens a shop when talked to, gambling tables, things that are
// used from the bag, guns that stand where one puts them, and locks that can be ground open.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "engine/game/town/town_screens.h"

namespace rage::game {

class Game;
class GamePart;

std::unique_ptr<GamePart> makeTownPart();  // may be null

// The player's things.
Purse purseOf(Game& game);

// Weapons and thrown things that somebody sells or teaches to make: the hands need their models.
void addTownNeeds(DeclLibrary& decls, const Field& entity, std::vector<std::string>& items);
std::string deployedModel(DeclLibrary& decls, const std::string& item);  // empty if it is not a gun to put up

// Whether the game knows yet what to do with it. What it does not know is neither for sale nor on the workbench.
bool hasUse(DeclLibrary& decls, const std::string& item);

}  // namespace rage::game
