#include "engine/game/town/crafting.h"

#include <algorithm>
#include <climits>

namespace rage::game {

bool readRecipe(DeclLibrary& decls, const std::string& item, Recipe& out) {
    out = Recipe();
    out.item = lowerName(item);
    const Field* plan = findGoods(decls, out.item);
    const std::string name = plan ? lowerName(plan->text("recipe")) : "";
    const Field* r = name.empty() ? nullptr : decls.find("recipe", name);
    if (r) r = r->find("edit");
    if (!r) return false;
    out.makes = lowerName(r->text("produces"));
    const auto count = [](const Field& f, const char* key, int fallback) { return int(clampf(float(f.number(key, fallback)), 1, 999)); };
    // The two bounds are the same wherever they are given.
    out.yields = count(*r, "minCount", 1);
    out.yieldsMore = std::max(out.yields, count(*r, "boostMinCount", out.yields));
    for (const Field* p : r->list("ingredients")) {
        Recipe::Part part;
        part.item = lowerName(p->text("inventoryDecl"));
        part.count = count(*p, "count", 1);
        part.used = p->boolean("remove", true);
        if (part.item.empty()) return false;
        // The same twice is the sum.
        const auto same = std::find_if(out.parts.begin(), out.parts.end(), [&](const Recipe::Part& o) { return o.item == part.item && o.used == part.used; });
        if (same != out.parts.end()) same->count += part.count;
        else out.parts.push_back(std::move(part));
    }
    return !out.makes.empty() && !out.parts.empty();
}

std::vector<Recipe> Workbench::recipes() const {
    std::vector<Recipe> out;
    Recipe r;
    for (const std::string& i : purse_.items())
        if (i.rfind("inventory/recipes/", 0) == 0 && purse_.count(i) > 0 && readRecipe(decls_, i, r)) out.push_back(r);
    return out;
}

int Workbench::yields(const Recipe& r) const { return clothesOf(decls_, purse_.items()).engineer ? r.yieldsMore : r.yields; }

bool Workbench::full(const Recipe& r) const {
    Goods g;
    return readGoods(decls_, r.makes, g) && purse_.count(r.makes) >= g.most;
}

int Workbench::times(const Recipe& r) const {
    if (full(r)) return 0;
    int n = INT_MAX;
    for (const Recipe::Part& p : r.parts) n = std::min(n, p.used ? purse_.count(p.item) / p.count : purse_.count(p.item) >= p.count ? INT_MAX : 0);
    return n == INT_MAX ? 1 : n;
}

bool Workbench::make(const Recipe& r) {
    if (times(r) <= 0) return false;
    for (const Recipe::Part& p : r.parts)
        if (p.used) purse_.take(p.item, p.count);
    if (purse_.give(r.makes, yields(r)) > 0) return true;
    for (const Recipe::Part& p : r.parts)
        if (p.used) purse_.give(p.item, p.count);
    return false;
}

}  // namespace rage::game
