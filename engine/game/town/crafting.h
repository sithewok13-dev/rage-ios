// Making things from parts by the recipes one has: the game's "engineering". It works anywhere.
#pragma once
#include <string>
#include <vector>

#include "engine/game/town/goods.h"

namespace rage::game {

struct Recipe {
    std::string item;     // the plan in the bag, "inventory/recipes/bandages"
    std::string makes;
    int yields = 1, yieldsMore = 1;  // more: for who wears the engineer's clothes
    struct Part {
        std::string item;
        int count = 1;
        bool used = true;  // up
    };
    std::vector<Part> parts;
};
// False if `item` is not a recipe that can be used.
bool readRecipe(DeclLibrary& decls, const std::string& item, Recipe& out);

class Workbench {
public:
    Workbench(DeclLibrary& decls, Purse purse) : decls_(decls), purse_(std::move(purse)) {}

    // All plans the player has, by the order of their names.
    std::vector<Recipe> recipes() const;
    int yields(const Recipe& r) const;
    int times(const Recipe& r) const;  // how often there is enough of everything, and room for what comes out
    bool full(const Recipe& r) const;
    bool make(const Recipe& r);        // once; false, and nothing changes, if it cannot be
    const Purse& purse() const { return purse_; }

private:
    DeclLibrary& decls_;
    Purse purse_;
};

}  // namespace rage::game
