// The heavy bandits with shotgun, minigun and jet pack, their boss, and the elite guard, who all move alike. They
// walk, never run or hide; their charge and swings are slow to start, and a big enough hit throws them off.
#include <algorithm>

#include "engine/game/play/heavy_brute.h"
#include "engine/game/play/kind_data.h"

namespace rage::game {

std::unique_ptr<FighterKind> makeHeavy(DeclLibrary& decls, const Field& edit, const WeaponDef& weapon, const ClipSeconds& clips) {
    if (weapon.animPrefix != "heavy" || clips("heavy/combat/walkforward") <= 0) return nullptr;
    const KindData d(decls, edit);
    BruteTable t;
    const std::string at = "heavy/combat/";
    const float strike = d.blow("closeMeleePunchDamage", 50), kick = d.blow("closeMeleeKickDamage", strike);
    const float close = std::clamp(d.number("closeMeleeDist", 90), 60.0f, 160.0f);
    auto add = [&](const char* clip, float least, float most, float from, float to, float damage, float reach) -> BruteTable::Attack& {
        BruteTable::Attack& a = t.attacks.emplace_back();
        a.clip = at + clip, a.least = least, a.most = most, a.from = from, a.to = to, a.damage = damage, a.reach = reach;
        return a;
    };
    add("meleeforward", 0, close + 20, -0.7f, 0.7f, strike, 0).travels = true;
    add("meleeforward_kick", 0, close + 30, -0.5f, 0.5f, kick, 0).travels = true;
    add("meleeleft", 0, close, 0.7f, 2.3f, strike, 0);
    add("meleeright", 0, close, -2.3f, -0.7f, strike, 0);
    add("meleeback", 0, close, 2.3f, 3.2f, strike, 0);
    add("meleeback", 0, close, -3.2f, -2.3f, strike, 0);
    const float chargeLeast = std::max(close, d.number("minChargeDistance", 200)), chargeMost = d.number("maxChargeDistance", 500);
    // The clip runs about 240 units and ends in a punch: from further away it would never arrive.
    BruteTable::Attack& charge = add("charge", chargeLeast, std::min(chargeMost, 340.0f), -0.5f, 0.5f, strike, 90);
    charge.travels = charge.straight = true, charge.turn = 0.3f, charge.waitLeast = 6, charge.waitMost = 11;
    BruteTable::Attack& lunge = add("meleeforward_charge", std::max(close, d.number("minLeapAttackDistance", 200)), std::max(250.0f, d.number("maxLeapAttackDistance", 250)), -0.4f, 0.4f, strike, 80);
    lunge.travels = lunge.straight = true, lunge.turn = 0.2f;
    lunge.waitLeast = d.seconds("minLeapAttackInterval", 5), lunge.waitMost = d.seconds("maxLeapAttackInterval", 10);

    t.range = std::min(weapon.range, 1600.0f), t.near_ = weapon.optimalMin, t.far_ = weapon.optimalMax > 0 ? weapon.optimalMax : 0.6f * t.range;
    if (weapon.automatic) {
        // Minigun and plasma rifle: warms up, sweeps, cools down.
        // As the data has it: the time between shots, how fast he turns, the damage, and that the barrels take as long to
        // spin up as the clip lasts. Our guess, and gentler than the data so that somebody with cover can win: bursts of a few
        // seconds (for the minigun the data says 100 s, so for as long as he sees anyone), the pauses (0.5 to 1.5 s there), the
        // spread (0.75 degrees there), and that he turns slower while he fires. How long he goes on at a wall that somebody
        // went behind is in no decl: 0.8 s, see Brute::decide.
        t.into = at + "shootinto", t.cycle = at + "shootcycle", t.out = at + "shootout";
        t.interval = std::clamp(weapon.interval, 0.05f, 1.0f);
        t.burstLeast = 2, t.burstMost = 3.2f, t.restLeast = 1.2f, t.restMost = 2.2f;
        // A third of it hits somebody who stands there, and little of it somebody who runs across.
        t.wide = weapon.hitscan ? 16 : 4, t.narrow = weapon.hitscan ? 5 : 1.5f, t.stray = weapon.hitscan ? 66 : 20, t.late = weapon.hitscan ? 0.3f : 0.15f;
        t.far_ = std::min(t.far_, 800.0f), t.near_ = std::max(t.near_, 250.0f);
    } else {
        t.shoot = at + "shoot", t.shootAt = 19 / 30.0f, t.late = weapon.hitscan ? 0.2f : 0;
        t.restLeast = weapon.pauseMin, t.restMost = weapon.pauseMax;
        t.narrow = 0.5f;
        if (weapon.interval > 1.9f) t.restLeast = std::max(t.restLeast, weapon.interval - 1.9f), t.restMost = std::max(t.restMost, t.restLeast + 0.5f);
        // What explodes is not for close by.
        t.backsOff = !weapon.hitscan && weapon.optimalMin > 300;
        if (t.backsOff) t.least = 200;
    }
    t.rages = {at + "ragetaunt_007"};
    t.rageLeast = d.seconds("rageBehaviors.minRageInterval", 10), t.rageMost = d.seconds("rageBehaviors.maxRageInterval", 20);
    t.staggerShare = d.number("staggerThresholdStanding", 0.12f), t.staggerWait = d.seconds("minStaggerPainInterval", 4);
    t.staggerFront = "heavy/pain/stagger/front/", t.staggerBack = "heavy/pain/stagger/back/";
    // The decl gives a range; at the slow end one can still run around him.
    t.turnRate = radians(std::clamp(float(edit.number("aiConstants.movement.bodyTurnRate.minRange", 180)), 60.0f, 360.0f));
    return std::make_unique<Brute>("heavy", std::move(t), clips);
}

}  // namespace rage::game
