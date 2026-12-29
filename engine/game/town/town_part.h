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

// Whether the plan for one is in the bag, and every part. And in words what to do for one, or which parts are missing:
// empty without a plan. `pad`: with the name of the button on a controller, see hints.h.
bool canMake(const Game& game, const std::string& item);
std::string howToMake(const Game& game, const std::string& item, bool pad);

// Weapons and thrown things that somebody sells or teaches to make: the hands need their models.
void addTownNeeds(DeclLibrary& decls, const Field& entity, std::vector<std::string>& items);

// Whether the game knows yet what to do with it. What it does not know is neither for sale nor on the workbench.
bool hasUse(DeclLibrary& decls, const std::string& item);

}  // namespace rage::game
