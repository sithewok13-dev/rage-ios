// What things are worth and good for: prices, bundles and what may be sold, from the item decls. Names are those of the
// decls in lower case, as in Inventory.
#pragma once
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "engine/game/world/decl_library.h"

namespace rage::game {

extern const char* const kDollars;       // items that are money
extern const char* const kCertificates;  // won in races; the garage takes them for parts

struct Goods {
    enum class Kind : uint8_t { Weapon, Upgrade, Ammo, Supply, Ingredient, Recipe, Armor, Vehicle, Card, Junk, Job, Money, Other };
    std::string item;
    Kind kind = Kind::Other;
    std::string name, description;  // string ids
    std::string icon;               // a material
    int price = 0, bundle = 1;      // so many for the price; no price: not for sale
    int sellPrice = 0, sellBundle = 1;  // no price: nobody wants it
    int most = 999999;              // one can have
    bool once = false;              // one is enough for good
};

// The `edit` block of anything that can be had, whatever kind of decl it is; null if there is none.
const Field* findGoods(DeclLibrary& decls, const std::string& item);
bool readGoods(DeclLibrary& decls, const std::string& item, Goods& out);

// The player's belongings, as shops and workbenches use them.
struct Purse {
    std::function<int(const std::string& item)> count;
    std::function<int(const std::string& item, int count)> give;   // how many were taken
    std::function<bool(const std::string& item, int count)> take;  // false, and nothing changes, if there are not enough
    std::function<std::vector<std::string>()> items;               // of which there are any
};

// Gives something new along with what comes with it: a recipe brings the parts for its first piece. How many of the
// thing itself were taken.
int receive(DeclLibrary& decls, const Purse& purse, const std::string& item, int count);

// What the clothes of the player do for him.
struct Clothes {
    float discount = 0;     // share taken off what is paid in dollars
    bool engineer = false;  // makes more of the same parts
    float protection = 0;   // share of damage kept away, armour plates included
};
Clothes clothesOf(DeclLibrary& decls, const std::vector<std::string>& items);

}  // namespace rage::game
