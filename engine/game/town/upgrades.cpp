#include "engine/game/town/upgrades.h"

#include <algorithm>

#include "engine/game/town/goods.h"

namespace rage::game {
namespace {

// No field says how much these two do; chosen by feel.
constexpr float kFaster = 1.25f, kLaserSpread = 0.6f;

std::string plain(std::string s) {
    s = lowerName(s);
    s = s.substr(s.rfind('/') + 1);
    s.erase(std::remove(s.begin(), s.end(), '_'), s.end());
    return s;
}

}  // namespace

void applyUpgrades(DeclLibrary& decls, const std::vector<std::string>& items, WeaponDef& w) {
    const Field* own = nullptr;
    const std::string name = plain(w.name);
    for (const std::string& i : items) {
        if (i.rfind("weaponupgrades/", 0) != 0) continue;
        const Field* u = findGoods(decls, i);
        if (!u || plain(u->text("weaponToUpgrade")) != name) continue;
        if (!own && !(own = findGoods(decls, w.name))) return;
        // Like the other factors of these decls: the share that is left.
        const auto share = [&](const char* key) { return clampf(float(own->number(key, 1)), 0.05f, 1); };
        if (u->boolean("upgradeMagazine"))
            for (const Field* clip : own->list("validAmmoClips")) {
                const int size = int(clampf(float(clip->number("upgradedClipSize")), 0, 1000)), again = int(clampf(float(clip->number("upgradedAmmoPerReload")), 0, 1000));
                const bool loaded = sameName(clip->text("validAmmoDecl"), w.ammo);
                if (size > 0)
                    for (WeaponDef::Load& l : w.loads)
                        if (sameName(l.ammo, clip->text("validAmmoDecl"))) l.clipSize = size;
                if (loaded && size > 0) w.clipSize = size;
                if (loaded && again > 0 && w.shellsPerReload > 0) w.shellsPerReload = again;
            }
        if (u->boolean("upgradeStabilizer")) w.recoilPitch *= share("kickReductionWithStabilizerUpgrade");
        if (u->boolean("upgradeConcentrator")) {
            const float k = share("spreadReductionWithConcentratorUpgrade");
            w.spread *= k, w.spreadPerShot *= k, w.spreadMax *= k;
        }
        if (u->boolean("upgradeRateOfFire")) w.interval = std::max(0.03f, w.interval / kFaster);
        if (u->boolean("upgradeLaserPointer")) w.spread *= kLaserSpread;
        if (u->boolean("upgradeMelee"))
            if (const Field* p = decls.find("projectile", own->text("upgradedPistolWhipProjectile")))
                if (const Field* d = decls.find("damage", p->text("edit.damageDecl"))) {
                    const float damage = clampf(float(d->number("edit.maxDamage")), 0, 10000);
                    if (damage > w.blow.damage) w.blow.damage = damage;
                    if (w.melee) w.damage = std::max(w.damage, damage);
                }
    }
}

}  // namespace rage::game
