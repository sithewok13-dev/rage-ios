#include "engine/game/play/inventory.h"

#include <algorithm>

#include "engine/game/play/weapon.h"

namespace rage::game {
namespace {

bool startsWith(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }

}  // namespace

bool isWeapon(const std::string& name) { return startsWith(lowerName(name), "weapon/"); }
bool isAmmo(const std::string& name) { return startsWith(lowerName(name), "ammo/"); }
bool isThrowable(const std::string& name) { return startsWith(lowerName(name), "throwable/"); }
bool isItem(const std::string& name) {
    const std::string n = lowerName(name);
    for (const char* kind : {"weapon/", "ammo/", "throwable/", "inventory/", "health/", "collectorcard/"})
        if (startsWith(n, kind)) return true;
    return false;
}
bool isBandage(const std::string& name) { return lowerName(name).find("bandage") != std::string::npos && lowerName(name).find("recipe") == std::string::npos; }

const Field* findItem(DeclLibrary& decls, const std::string& name) {
    const std::string n = lowerName(name);
    if (!isItem(n)) return nullptr;
    // The kind of the decl is mostly the first part of its name.
    std::vector<std::string> kinds;
    const std::string first = n.substr(0, n.find('/'));
    if (isBandage(n) || n.find("/health/") != std::string::npos) kinds.push_back("health");
    if (first != "inventory" && first != "health") kinds.push_back(first);
    for (const char* k : {"inventoryitem", "health", "collectorcard"}) kinds.push_back(k);
    for (const std::string& k : kinds)
        if (const Field* d = decls.find(k, n))
            if (const Field* e = d->find("edit")) return e;
    return nullptr;
}

bool Inventory::State::operator==(const State& o) const {
    return items == o.items && held == o.held && throwable == o.throwable && weapons.size() == o.weapons.size() &&
           std::equal(weapons.begin(), weapons.end(), o.weapons.begin(), [](const Weapon& a, const Weapon& b) { return a.name == b.name && a.ammo == b.ammo && a.clip == b.clip; });
}

int Inventory::count(const std::string& item) const {
    const std::string n = lowerName(item);
    if (isWeapon(n)) return int(std::count_if(state_.weapons.begin(), state_.weapons.end(), [&](const Weapon& w) { return w.name == n; }));
    const auto it = state_.items.find(n);
    return it == state_.items.end() ? 0 : it->second;
}

void Inventory::set(const std::string& item, int count) {
    if (count > 0) state_.items[lowerName(item)] = count;
    else state_.items.erase(lowerName(item));
}

int Inventory::give(DeclLibrary& decls, const std::string& item, int n) {
    const std::string name = lowerName(item);
    if (name.empty() || n <= 0) return 0;
    if (isWeapon(name)) {
        WeaponDef def;
        const bool known = readWeapon(decls, name, def);
        if (weapon(name)) return !def.ammo.empty() && !def.melee && give(decls, def.ammo, def.clipSize) > 0 ? 1 : 0;
        const auto slot = [&](const std::string& w) {
            WeaponDef d;
            readWeapon(decls, w, d);
            return d.slot;
        };
        const auto at = std::find_if(state_.weapons.begin(), state_.weapons.end(), [&](const Weapon& w) { return slot(w.name) > def.slot; });
        state_.weapons.insert(at, {name, lowerName(def.ammo), known && !def.melee ? def.clipSize : 0});
        if (state_.held.empty()) state_.held = name;
        return 1;
    }
    const Field* decl = findItem(decls, name);
    const int most = decl ? int(decl->number("maxCount", 999999)) : 999999, have = count(name);
    const int taken = std::clamp(most - have, 0, n);
    if (taken > 0) set(name, have + taken);
    if (taken > 0 && isThrowable(name) && state_.throwable.empty()) state_.throwable = name;
    return taken;
}

bool Inventory::take(const std::string& item, int n) {
    if (n < 0 || count(item) < n) return false;
    set(item, count(item) - n);
    return true;
}

int Inventory::bandages() const {
    int n = 0;
    for (const auto& [name, count] : state_.items) n += isBandage(name) ? count : 0;
    return n;
}

bool Inventory::useBandage() {
    for (const auto& [name, count] : state_.items)
        if (isBandage(name)) return take(std::string(name), 1);
    return false;
}

Inventory::Weapon* Inventory::weapon(const std::string& name) {
    const std::string n = lowerName(name);
    for (Weapon& w : state_.weapons)
        if (w.name == n) return &w;
    return nullptr;
}

bool Inventory::hold(const std::string& name) {
    if (!weapon(name)) return false;
    state_.held = lowerName(name);
    return true;
}

std::string Inventory::next(int steps) const {
    const int n = int(state_.weapons.size());
    if (n < 2) return {};
    int at = 0;
    for (int i = 0; i < n; ++i)
        if (state_.weapons[size_t(i)].name == state_.held) at = i;
    return state_.weapons[size_t(((at + steps) % n + n) % n)].name;
}

std::string Inventory::throwable() const {
    if (count(state_.throwable) > 0) return state_.throwable;
    for (const auto& [name, count] : state_.items)
        if (isThrowable(name)) return name;
    return {};
}

bool Inventory::chooseThrowable(const std::string& name) {
    if (!isThrowable(name) || count(name) <= 0) return false;
    state_.throwable = name;
    return true;
}

void Inventory::nextThrowable() {
    const std::string now = throwable();
    std::string first;
    bool passed = false;
    for (const auto& [name, count] : state_.items) {
        if (!isThrowable(name)) continue;
        if (first.empty()) first = name;
        if (passed) {
            state_.throwable = name;
            return;
        }
        passed = name == now;
    }
    state_.throwable = first;
}

}  // namespace rage::game
