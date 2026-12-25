#include "engine/game/play/loot.h"

#include <algorithm>

namespace rage::game {

std::vector<LootItem> rollLoot(const std::vector<const Field*>& list, std::mt19937& rng, bool justOne) {
    std::vector<LootItem> out;
    std::uniform_real_distribution<float> percent(0, 100);
    for (const Field* f : list) {
        const std::string item = lowerName(f->text("item"));
        if (item.empty()) continue;
        const float chance = float(f->number("dropPercent", 100));
        if (chance < 100 && percent(rng) >= chance) continue;
        const int least = std::clamp(int(f->number("minCount", 1)), 0, 9999), most = std::clamp(int(f->number("maxCount", least)), least, 9999);
        const int n = std::uniform_int_distribution<int>(least, most)(rng);
        if (n > 0) out.push_back({item, n});
        if (n > 0 && justOne) break;
    }
    return out;
}

std::vector<LootItem> rollPool(DeclLibrary& decls, const std::string& pool, std::mt19937& rng) {
    const Field* d = decls.find("lootpool", pool);
    return d ? rollLoot(d->list("edit.lootBox.loot"), rng) : std::vector<LootItem>();
}

void LootTables::collect(const World& world) {
    pools_.clear();
    for (const Entity& e : world.entities())
        if (e.className == "idRandomLoot" && !e.fields.text("lootPool").empty()) pools_.push_back({lowerName(e.fields.text("lootClass")), e.fields.text("lootPool")});
}

std::string LootTables::poolFor(DeclLibrary& decls, const std::string& entityDef) const {
    // The closest ancestor that has one.
    std::string kind = lowerName(entityDef);
    for (int depth = 0; !kind.empty() && depth < 32; ++depth) {
        for (const Pool& p : pools_)
            if (p.kind == kind) return p.pool;
        const Field* d = decls.find("entitydef", kind);
        kind = d ? lowerName(d->text("inherit")) : "";
    }
    for (const Pool& p : pools_)
        if (p.kind.empty()) return p.pool;
    return {};
}

bool LootTables::search(World& world, const std::string& entityDef, const Entity& body, std::mt19937& rng, std::vector<LootItem>& out) const {
    out.clear();
    if (!body.fields.boolean("lootable", true)) return false;
    // Some of what it carried can be taken from it.
    for (const Field* i : body.fields.list("startingInventory"))
        if (i->boolean("lootable")) out.push_back({lowerName(i->text("inventoryDecl")), std::max(1, int(i->number("count", 1)))});
    if (body.fields.boolean("dropRandomLoot", true)) {
        const std::vector<LootItem> more = rollPool(world.decls(), poolFor(world.decls(), entityDef), rng);
        out.insert(out.end(), more.begin(), more.end());
    }
    return true;
}

std::vector<LootItem> LootTables::open(const Entity& container, std::mt19937& rng) {
    return rollLoot(container.fields.list("loot.loot"), rng, container.fields.boolean("onlyLootOneItem"));
}

}  // namespace rage::game
