// What the player buys for his weapons: a longer magazine, a steadier grip, a laser... An upgrade is an item of its own;
// the weapon's decl lists those that fit it and says what they do.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "engine/game/play/weapon.h"

namespace rage::game {

struct WeaponUpgrade {
    std::string item, weapon;  // "weaponupgrades/rifle_magazine", "weapon/rifle"
    std::string name;          // a string id
    bool magazine = false, stabilizer = false, concentrator = false, laser = false, melee = false;
};
bool isWeaponUpgrade(const std::string& item);  // by its name
// Those that fit this weapon.
std::vector<WeaponUpgrade> upgradesOf(DeclLibrary& decls, const std::string& weapon);

struct Upgraded {
    float kick = 1;      // factor on all that a shot does to the view
    bool laser = false;  // shows where it points
};
// Changes what readWeapon gave, with the ammunition that is loaded, by the upgrades that `has` knows.
Upgraded applyUpgrades(DeclLibrary& decls, WeaponDef& weapon, const std::function<bool(const std::string& item)>& has);

}  // namespace rage::game
