// The sentry bot of the bandits: four legs, a machine gun under the head. It scurries about while it fires, leaps at
// one from afar and jumps aside when aimed at.
#include <algorithm>

#include "engine/game/play/heavy_brute.h"
#include "engine/game/play/kind_data.h"

namespace rage::game {

std::unique_ptr<FighterKind> makeSentrybot(DeclLibrary& decls, const Field& edit, const WeaponDef& weapon, const ClipSeconds& clips) {
    if (!webIs(edit, "ai/sentrybot") || clips("combat/runforward") <= 0) return nullptr;
    const KindData d(decls, edit);
    BruteTable t;
    const float strike = d.blow("closeMeleePunchDamage", 25), close = std::clamp(d.number("closeMeleeDist", 110), 60.0f, 160.0f);
    auto add = [&](const char* clip, float most, float from, float to) -> BruteTable::Attack& {
        BruteTable::Attack& a = t.attacks.emplace_back();
        a.clip = std::string("combat/") + clip, a.most = most, a.from = from, a.to = to, a.damage = strike;
        a.waitLeast = std::max(0.6f, d.seconds("minCloseMeleeInterval", 0.8f)), a.waitMost = a.waitLeast + 0.8f;
        return a;
    };
    add("meleeforward", close, -0.7f, 0.7f);
    add("meleekick", close, -0.6f, 0.6f);
    add("meleeleft", close, 0.7f, 2.3f);
    add("meleeright", close, -2.3f, -0.7f);
    add("meleeback", close, 2.3f, 3.2f);
    add("meleeback", close, -3.2f, -2.3f);
    // Its clip names the damage of the leap: 150, halved for the player. Half of that again, for he may have touch
    // controls, and it comes out of nowhere.
    BruteTable::Attack& leap = add("leapattack", std::max(200.0f, d.number("maxLeapAttackDistance", 400)), -0.5f, 0.5f);
    leap.least = std::max(180.0f, d.number("minLeapAttackDistance", 0));
    leap.damage = 0.5f * d.damage("damage/ai/melee/sentrybot_heavy_strike", 75), leap.reach = 60;
    leap.travels = leap.straight = true, leap.turn = 0.15f;
    leap.waitLeast = std::max(4.0f, d.seconds("minLeapAttackInterval", 4)), leap.waitMost = leap.waitLeast + d.seconds("maxLeapAttackInterval", 5);

    if (weapon.damage > 0 && !weapon.melee) {
        t.range = std::min(weapon.range, 2000.0f), t.near_ = std::max(200.0f, weapon.optimalMin);
        t.far_ = std::clamp(weapon.optimalMax, 500.0f, 900.0f);
        t.interval = std::clamp(weapon.interval, 0.05f, 0.5f);
        t.burstLeast = std::clamp(weapon.burstMin, 0.5f, 3.0f), t.burstMost = std::clamp(weapon.burstMax, t.burstLeast, 3.0f);
        t.restLeast = std::max(1.0f, weapon.pauseMin), t.restMost = std::max(t.restLeast, weapon.pauseMax);
        t.wide = 16, t.narrow = 5, t.stray = 66, t.least = close, t.late = 0.3f, t.circles = true;
    }
    t.dodgeLeft = "combat/dodgeleft", t.dodgeRight = "combat/dodgeright";
    t.dodgeChance = 0.35f, t.dodgeLeastWait = std::max(1.5f, d.seconds("minAimDodgeInterval", 1.5f)), t.dodgeMostWait = t.dodgeLeastWait + 3;
    t.staggerShare = std::min(0.35f, d.number("staggerThresholdStanding", 0.35f)), t.staggerWait = d.seconds("minStaggerPainInterval", 2);
    t.staggerFront = "pain/stagger/front/", t.staggerBack = "pain/stagger/back/";
    t.turnRate = 5;
    return std::make_unique<Brute>("sentrybot", std::move(t), clips);
}

}  // namespace rage::game
