// What bought upgrades make of a weapon.
#pragma once
#include <string>
#include <vector>

#include "engine/game/play/weapon.h"

namespace rage::game {

// `items` are the names of all things the player has; those of other weapons do nothing.
void applyUpgrades(DeclLibrary& decls, const std::vector<std::string>& items, WeaponDef& w);

}  // namespace rage::game
