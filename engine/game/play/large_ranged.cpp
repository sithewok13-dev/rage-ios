// The giant mutant with a gun for an arm: throws from far away what bursts where it lands, and stamps on those who
// come close.
#include <algorithm>

#include "engine/game/play/heavy_brute.h"
#include "engine/game/play/kind_data.h"

namespace rage::game {

std::unique_ptr<FighterKind> makeLargeRanged(DeclLibrary& decls, const Field& edit, const WeaponDef& weapon, const ClipSeconds& clips) {
    if (!webIs(edit, "ai/mutant_large/ranged") || clips("ranged/combat/walkforward") <= 0) return nullptr;
    const KindData d(decls, edit);
    BruteTable t;
    const std::string at = "ranged/combat/";
    const float close = std::clamp(d.number("closeMeleeDist", 200), 100.0f, 260.0f);
    auto add = [&](const char* clip, float least, float most, float damage) -> BruteTable::Attack& {
        BruteTable::Attack& a = t.attacks.emplace_back();
        a.clip = at + clip, a.least = least, a.most = most, a.damage = damage;
        a.from = -0.8f, a.to = 0.8f, a.waitLeast = 1, a.waitMost = 2.5f;
        return a;
    };
    const float kick = d.blow("closeMeleeKickDamage", 75), punch = d.blow("closeMeleePunchDamage", 50);
    BruteTable::Attack& stamp = add("melee_kick", 60, close + 60, kick);
    stamp.travels = true, stamp.waitLeast = 3, stamp.waitMost = 6;
    add("meleeforward2", 0, close, punch);
    add("meleeforward", 0, close, punch).reach = 110;

    t.shoot = at + "shoot2", t.shootAt = 9 / 30.0f;
    if (clips(t.shoot) <= 0) t.shoot = at + "shoot";
    t.range = weapon.range, t.least = std::max(close + 60, weapon.minRange);
    // It would like 1000 to 2200; a phone's screen wants to show what throws at one.
    t.near_ = std::min(500.0f, weapon.optimalMin), t.far_ = std::clamp(weapon.optimalMax, 600.0f, 1500.0f);
    const float shot = clips(t.shoot);
    t.restLeast = std::max(1.0f, d.seconds("minThrowInterval", 4) - shot), t.restMost = std::max(t.restLeast, d.seconds("maxThrowInterval", 5) - shot);
    t.narrow = 1;
    t.rages = {at + "rage3", at + "rage4"};
    t.rageLeast = d.seconds("rageBehaviors.minRageInterval", 15), t.rageMost = d.seconds("rageBehaviors.maxRageInterval", 20);
    t.staggerShare = d.number("staggerThresholdStanding", 0.05f), t.staggerWait = d.seconds("minStaggerPainInterval", 3);
    t.staggerFront = t.staggerBack = "pain/stagger/front/";
    t.turnRate = 1.8f;
    return std::make_unique<Brute>("large_ranged", std::move(t), clips);
}

}  // namespace rage::game
