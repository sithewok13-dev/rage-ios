#include "engine/game/town/goods.h"

#include <algorithm>
#include <cmath>

namespace rage::game {

const char* const kDollars = "inventory/currency/currency_unit";
const char* const kCertificates = "inventory/currency/race_certificates";

namespace {

constexpr int kMostPrice = 1000000;

bool starts(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }

std::vector<const char*> typesOf(const std::string& n) {
    if (starts(n, "weapon/")) return {"weapon"};
    if (starts(n, "ammo/")) return {"ammo"};
    if (starts(n, "throwable/")) return {"throwable"};
    if (starts(n, "weaponupgrades/")) return {"weaponupgrade"};
    if (starts(n, "playerarmor/")) return {"playerarmor"};
    if (starts(n, "playerarmorupgrade/")) return {"playerarmorupgrade"};
    if (starts(n, "damageboost/")) return {"damageboost"};
    if (starts(n, "deployable/")) return {"inventoryitem"};
    if (starts(n, "vehicle/")) return {"vehiclequickuseitem", "inventoryitem"};
    if (starts(n, "inventory/health/")) return {"health", "inventoryitem"};
    if (starts(n, "inventory/collectorcard/")) return {"collectorcard"};
    if (starts(n, "inventory/vehicleupgrades/")) return {"vehicleupgrade"};
    if (starts(n, "inventory/keys/")) return {"key"};
    if (starts(n, "inventory/monocular")) return {"monocular", "inventoryitem"};
    if (starts(n, "inventory/authorityboost/")) return {"authorityboost"};
    if (starts(n, "inventory/")) return {"inventoryitem", "health", "defibupgrade"};
    return {};
}

Goods::Kind kindOf(const std::string& n, const Field& e) {
    using Kind = Goods::Kind;
    if (starts(n, "weapon/")) return Kind::Weapon;
    if (starts(n, "weaponupgrades/")) return Kind::Upgrade;
    if (starts(n, "playerarmor")) return Kind::Armor;
    if (starts(n, "ammo/vehicle/") || starts(n, "vehicle/quickuse/") || starts(n, "inventory/vehicleupgrades/") || starts(n, "inventory/keys/")) return Kind::Vehicle;
    if (starts(n, "ammo/")) return Kind::Ammo;
    if (starts(n, "inventory/currency/")) return Kind::Money;
    if (starts(n, "inventory/recipes/")) return Kind::Recipe;
    if (starts(n, "inventory/ingredients/")) return Kind::Ingredient;
    if (starts(n, "inventory/collectorcard/") || starts(n, "inventory/cardsets/")) return Kind::Card;
    if (starts(n, "inventory/sellable/")) return Kind::Junk;
    if (starts(n, "inventory/jobitems/") || e.text("itemUse") == "INVENTORY_USE_JOB") return Kind::Job;
    return Kind::Supply;
}

int whole(const Field& e, const char* key, int fallback, int least, int most) {
    const double v = e.number(key, fallback);
    return v >= least && v <= most ? int(v) : v > most ? most : least;
}

}  // namespace

const Field* findGoods(DeclLibrary& decls, const std::string& item) {
    const std::string n = lowerName(item);
    for (const char* type : typesOf(n))
        if (const Field* d = decls.find(type, n))
            if (const Field* e = d->find("edit")) return e;
    return nullptr;
}

bool readGoods(DeclLibrary& decls, const std::string& item, Goods& out) {
    using Kind = Goods::Kind;
    out = Goods();
    out.item = lowerName(item);
    const Field* e = findGoods(decls, out.item);
    if (!e) return false;
    const Kind kind = out.kind = kindOf(out.item, *e);
    out.name = e->text("displayName"), out.description = e->text("description"), out.icon = lowerName(e->text("icon"));
    out.most = whole(*e, "maxCount", 999999, 1, 999999);
    out.bundle = whole(*e, "buyCount", 1, 1, 999);
    // Thrown things name how many are sold at a time; everything else goes in the bundles it comes in.
    out.sellBundle = whole(*e, "sellCount", out.bundle, 1, 999);
    out.price = whole(*e, "price", 0, 0, kMostPrice), out.sellPrice = whole(*e, "sellPrice", 0, 0, kMostPrice);
    // The plainest rounds have only one of the two. All others of that weapon cost twice what one gets for them.
    if (kind == Kind::Ammo && out.price == 0) out.price = 2 * out.sellPrice;
    const std::string use = e->text("itemUse");
    out.once = e->boolean("singular") || use == "INVENTORY_USE_BUYABLE" || kind == Kind::Weapon || kind == Kind::Recipe || kind == Kind::Armor || kind == Kind::Upgrade ||
               starts(out.item, "inventory/vehicleupgrades/") || starts(out.item, "inventory/keys/") || starts(out.item, "inventory/monocular");
    // Weapons have a price in the data too, but nobody should part with the only one by a slip of the thumb.
    const bool keep = kind == Kind::Weapon || kind == Kind::Upgrade || kind == Kind::Armor || kind == Kind::Recipe || kind == Kind::Job || kind == Kind::Money ||
                      starts(out.item, "inventory/vehicleupgrades/") || starts(out.item, "inventory/keys/");
    if (keep || !e->boolean("playerCanSell", true)) out.sellPrice = 0;
    return true;
}

int receive(DeclLibrary& decls, const Purse& purse, const std::string& item, int count) {
    const std::string n = lowerName(item);
    const int taken = purse.give(n, count);
    if (taken <= 0) return 0;
    const Field* e = findGoods(decls, n);
    if (!e) return taken;
    for (const std::string& more : e->names("giveItemsOnReceive")) purse.give(lowerName(more), 1);
    for (const Field* more : e->list("giveItemsOnRecieveWithCount"))  // spelled like that
        purse.give(lowerName(more->text("item")), whole(*more, "count", 1, 1, 9999));
    // A better plan replaces the one before.
    if (const Field* r = e->text("recipe").empty() ? nullptr : decls.find("recipe", lowerName(e->text("recipe"))))
        if (const std::string old = lowerName(r->text("edit.recipeToReplace")); !old.empty() && old != n && purse.count(old) > 0) purse.take(old, purse.count(old));
    return taken;
}

Clothes clothesOf(DeclLibrary& decls, const std::vector<std::string>& items) {
    Clothes c;
    float suit = 0, plates = 0;
    for (const std::string& i : items) {
        if (!starts(i, "playerarmor")) continue;
        const Field* e = findGoods(decls, i);
        if (!e) continue;
        const float keeps = clampf(float(e->number("protectionPercent")) / 100, 0, 0.5f);
        // One wears one suit; plates of a later size take the place of the smaller ones.
        float& best = starts(i, "playerarmorupgrade/") ? plates : suit;
        best = std::max(best, keeps);
        c.discount = std::max(c.discount, clampf(float(e->number("charmValue")) / 100, 0, 0.5f));
        c.engineer |= e->boolean("engineerBoost");
    }
    c.protection = 1 - (1 - suit) * (1 - plates);
    return c;
}

}  // namespace rage::game
