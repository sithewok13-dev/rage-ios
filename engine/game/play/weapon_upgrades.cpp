#include "engine/game/play/weapon_upgrades.h"

#include <algorithm>

namespace rage::game {
namespace {

// The decls give the brass knuckles a blow like that of bare fists. This is for weapons without a meleeDamageScale. Guess
constexpr float kKnuckles = 1.5f;

const Field* edit(DeclLibrary& decls, const char* type, const std::string& name) {
    const Field* d = name.empty() ? nullptr : decls.find(type, name);
    return d ? d->find("edit") : nullptr;
}

void show(WeaponDef& w, const Field& decl, const char* info) {
    const std::string at = info;
    for (const std::string& part : decl.names(at + ".meshesShownWithUpgrade"))
        w.hiddenParts.erase(std::remove_if(w.hiddenParts.begin(), w.hiddenParts.end(), [&](const std::string& h) { return sameName(h, part); }), w.hiddenParts.end());
    for (const std::string& part : decl.names(at + ".meshesHiddenWithUpgrade")) w.hiddenParts.push_back(part);
}

}  // namespace

bool isWeaponUpgrade(const std::string& item) { return lowerName(item).rfind("weaponupgrades/", 0) == 0; }

std::vector<WeaponUpgrade> upgradesOf(DeclLibrary& decls, const std::string& weapon) {
    std::vector<WeaponUpgrade> out;
    const Field* w = edit(decls, "weapon", lowerName(weapon));
    if (!w) return out;
    for (const std::string& name : w->names("upgradeDeclList")) {
        const Field* u = edit(decls, "weaponupgrade", lowerName(name));
        if (!u) continue;
        out.push_back({lowerName(name), lowerName(weapon), u->text("displayName"), u->boolean("upgradeMagazine"), u->boolean("upgradeStabilizer"),
                       u->boolean("upgradeConcentrator"), u->boolean("upgradeLaserPointer"), u->boolean("upgradeMelee")});
    }
    return out;
}

Upgraded applyUpgrades(DeclLibrary& decls, WeaponDef& w, const std::function<bool(const std::string&)>& has) {
    Upgraded out;
    const Field* d = edit(decls, "weapon", lowerName(w.name));
    if (!d || !has) return out;
    // First the sights, and a step closer the monocular.
    if (!w.lens.empty() && has("inventory/monocular")) w.scopes = w.lens, w.scoped = true;
    const auto factor = [&](const char* key) { return clampf(float(d->number(key, 1)), 0, 1); };
    for (const WeaponUpgrade& u : upgradesOf(decls, w.name)) {
        if (!has(u.item)) continue;
        if (u.magazine) {
            for (const Field* clip : d->list("validAmmoClips")) {
                const std::string ammo = clip->text("validAmmoDecl");
                const int size = int(clampf(float(clip->number("upgradedClipSize")), 0, 1000)), shells = int(clampf(float(clip->number("upgradedAmmoPerReload")), 0, 1000));
                if (size > 0)
                    for (WeaponDef::Load& l : w.loads)
                        if (sameName(l.ammo, ammo)) l.clipSize = size;
                if (!sameName(ammo, w.ammo)) continue;
                if (size > 0) w.clipSize = size;
                if (shells > 0 && w.shellsPerReload > 0) w.shellsPerReload = shells;
            }
            show(w, *d, "magazineUpgradeMD6Info");
        }
        if (u.stabilizer) {
            const float f = factor("kickReductionWithStabilizerUpgrade");
            w.recoilPitch *= f, out.kick *= f;
            show(w, *d, "stabilizerUpgradeMD6Info");
        }
        if (u.concentrator) {
            const float f = factor("spreadReductionWithConcentratorUpgrade");
            w.spread *= f, w.spreadPerShot *= f, w.spreadMax *= f;
            show(w, *d, "concentratorUpgradeMD6Info");
        }
        if (u.laser) {
            out.laser = true;
            show(w, *d, "laserUpgradeMD6Info");
        }
        if (u.melee) {
            const Field* p = edit(decls, "projectile", d->text("upgradedPistolWhipProjectile"));
            const Field* harm = p ? edit(decls, "damage", p->text("damageDecl")) : nullptr;
            const float said = harm ? float(harm->number("maxDamage")) : 0;
            w.blow.damage = std::max(said, w.blow.damage * clampf(float(d->number("meleeDamageScale", kKnuckles)), 1, 10));
            if (p) w.blow.reach = std::max(w.blow.reach, float(p->number("maxRange", w.blow.reach)));
            show(w, *d, "MeleeUpgradeMD6Info");
        }
    }
    return out;
}

}  // namespace rage::game
