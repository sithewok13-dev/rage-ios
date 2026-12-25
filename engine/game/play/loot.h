// What bodies and containers hold. A lootpool decl lists things with their chances; the level says which
// pool belongs to which kind of character.
#pragma once
#include <random>
#include <string>
#include <vector>

#include "engine/game/world/world.h"

namespace rage::game {

struct LootItem {
    std::string item;
    int count = 1;
};

// Draws from a list of { item, dropPercent, minCount, maxCount }. `justOne`: at most one of them.
std::vector<LootItem> rollLoot(const std::vector<const Field*>& list, std::mt19937& rng, bool justOne = false);
std::vector<LootItem> rollPool(DeclLibrary& decls, const std::string& pool, std::mt19937& rng);

class LootTables {
public:
    void collect(const World& world);
    // Empty: the level gives none.
    std::string poolFor(DeclLibrary& decls, const std::string& entityDef) const;
    // What a dead character has on it. False if it must not be searched. Without pools in the level the
    // list stays empty: there is nothing to say what it might have.
    bool search(World& world, const std::string& entityDef, const Entity& body, std::mt19937& rng, std::vector<LootItem>& out) const;
    // What is in a container.
    static std::vector<LootItem> open(const Entity& container, std::mt19937& rng);
    bool empty() const { return pools_.empty(); }

private:
    struct Pool {
        std::string kind, pool;  // an entityDef, or empty for everyone else
    };
    std::vector<Pool> pools_;
};

}  // namespace rage::game
