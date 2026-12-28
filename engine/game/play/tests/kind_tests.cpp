// The big ones, machines and shield bearers against a dummy on an empty plain, without a level or a model.
#include <map>
#include <set>

#include "engine/game/play/bandit.h"
#include "engine/game/play/heavy_brute.h"
#include "tests/check.h"

using namespace rage;
using namespace rage::game;

namespace {

Field fields(const std::string& text) {
    Decl d;
    std::string error;
    CHECK(d.parse(text, error));
    return fieldsFrom(&d.root());
}

// Plays a kind's orders: who walks, walks; a clip takes its time and goes its way.
struct Body {
    std::map<std::string, std::pair<float, float>> clips;  // seconds, and how far it goes
    DeclLibrary decls{[this](const std::string& type, const std::string& name, std::string& text) {
        const auto it = files.find(type + "/" + name);
        if (it == files.end()) return false;
        text = it->second;
        return true;
    }};
    std::map<std::string, std::string> files;
    std::unique_ptr<FighterKind> kind;
    std::mt19937 rng{7};
    KindSight sight;
    Vec3 at, enemy{800, 0, 0};
    float facing = 0;
    bool wall = false;  // between them
    uint32_t serial = 0;
    float in = 0, clock = 0;
    int shots = 0;
    float blows = 0;
    std::map<std::string, int> played;
    std::set<KindOrder::Do> did;
    float lastSpread = 0;

    ClipSeconds seconds() {
        return [this](const std::string& a) { return clips.count(a) ? clips.at(a).first : 0.0f; };
    }
    void run(float time) {
        for (int n = int(time * 60); n > 0; --n) {
            const Vec3 d = enemy - at;
            sight.distance = std::sqrt(d.x * d.x + d.y * d.y);
            sight.angle = std::remainder(std::atan2(d.y, d.x) - facing, 2 * kPi);
            sight.sees = sight.straight = !wall;
            sight.unseen = wall ? sight.unseen + sight.dt : 0;
            const KindOrder& o = kind->decide(sight, rng);
            clock += sight.dt;
            did.insert(o.what);
            if (o.what == KindOrder::Do::Perform && o.serial != serial) {
                serial = o.serial, in = 0;
                ++played[o.clip];
                CHECK(clips.count(o.clip));
                if (o.blow > 0 && sight.distance < 120) blows += o.blow;
            }
            in += sight.dt;
            const float length = o.what == KindOrder::Do::Perform && clips.count(o.clip) ? clips.at(o.clip).first : 0;
            sight.done = o.what == KindOrder::Do::Perform && !o.loop && in >= length;
            const float rate = (kind->turnRate > 0 ? kind->turnRate : 6) * o.turn * sight.dt;
            facing += std::clamp(sight.angle, -rate, rate) + (o.what == KindOrder::Do::Stand ? o.spin * sight.dt : 0);
            const float pace = o.what == KindOrder::Do::Approach ? 115 : o.what == KindOrder::Do::BackOff ? -90 : o.what == KindOrder::Do::Perform && o.travels ? clips.at(o.clip).second / length : 0;
            at.x += std::cos(facing) * pace * sight.dt, at.y += std::sin(facing) * pace * sight.dt;
            if (o.fire) ++shots, lastSpread = o.spread;
        }
    }
    int count(const std::string& part) const {
        int n = 0;
        for (const auto& [clip, k] : played) n += clip.find(part) != std::string::npos ? k : 0;
        return n;
    }
};

struct Heavy : Body {
    WeaponDef gun;
    Heavy(bool automatic, const std::string& behaviour = {}) {
        const std::string c = "heavy/combat/";
        for (const char* k : {"meleeforward", "meleeforward_kick", "meleeleft", "meleeright", "meleeback"}) clips[c + k] = {1.3f, 40};
        clips[c + "charge"] = {2.3f, 237}, clips[c + "meleeforward_charge"] = {1.3f, 230}, clips[c + "walkforward"] = {1, 117};
        clips[c + "shoot"] = {1.9f, 0}, clips[c + "shootinto"] = {1.3f, 24}, clips[c + "shootcycle"] = {2.9f, 0}, clips[c + "shootout"] = {0.9f, -24};
        clips[c + "ragetaunt_007"] = {3, 0};
        clips["heavy/pain/stagger/front/gut"] = clips["heavy/pain/stagger/back/gut"] = clips["heavy/pain/stagger/front/leftleg"] = {1.5f, 0};
        files["aibehavior/b"] = "{ edit = { minChargeDistance = 200; maxChargeDistance = 500; closeMeleePunchDamage = \"slam\"; closeMeleeKickDamage = \"slam\";"
                                " staggerThresholdStanding = 0.12; minStaggerPainInterval = 4000; rageBehaviors = { minRageInterval = 10000; maxRageInterval = 20000; } " + behaviour + " } }";
        files["damage/slam"] = "{ edit = { maxDamage = 50; playerDamageScale = 0.5; } }";
        gun.animPrefix = "heavy", gun.automatic = automatic, gun.interval = automatic ? 0.05f : 2;
        gun.range = automatic ? 8192 : 375, gun.optimalMin = automatic ? 0 : 100, gun.optimalMax = automatic ? 1024 : 200;
        gun.pauseMin = 0.5f, gun.pauseMax = 1.5f;
    }
    void make() {
        kind = makeKind(decls, fields("aiEditable = { behaviors = { decl = \"b\"; } }"), gun, seconds());
        CHECK(kind && std::string(kind->name()) == "heavy");
    }
};

}  // namespace

TEST(kind_of_nobody_special) {
    Body b;
    b.clips["rifle/combat/idle"] = {1, 0};
    WeaponDef gun;
    gun.animPrefix = "rifle";
    CHECK(!makeKind(b.decls, fields("health = 5;"), gun, b.seconds()));
    // Without the clips for it nobody becomes a heavy.
    gun.animPrefix = "heavy";
    CHECK(!makeKind(b.decls, fields("health = 5;"), gun, b.seconds()));
}

TEST(heavy_shotgun_walks_up) {
    Heavy h(false);
    h.make();
    h.run(3);
    CHECK(h.shots == 0 && h.at.x > 250);  // too far away for his gun
    h.run(12);
    CHECK(h.shots >= 1 && h.count("charge") >= 1 && h.count("/shoot") - h.shots <= 1);  // the last one may be on its way
    CHECK(h.count("shootinto") == 0);
    // Next to him one is hit, not all the time, by half of what the decl says as it is the player.
    h.enemy = h.at + Vec3{70, 0, 0}, h.facing = 0, h.blows = 0;
    h.run(10);
    CHECK(h.blows >= 50 && h.blows <= 25 * 5);
    CHECK(h.count("melee") >= 2);
}

TEST(heavy_minigun_bursts) {
    Heavy h(true);
    h.make();
    h.enemy = {600, 0, 0};
    h.run(2.2f);
    CHECK(h.count("shootinto") == 1 && h.count("shootcycle") == 1);
    const int early = h.shots;
    CHECK(early > 0 && h.lastSpread > 10);
    h.run(1.6f);
    CHECK(h.lastSpread < 8.5f);
    h.run(20);
    // Between bursts he rests: at 20 a second he would have fired more than 400.
    CHECK(h.shots > 90 && h.shots < 330 && h.count("shootout") >= 2);
    // He gives up on whoever hides.
    h.wall = true;
    h.run(2);
    const int before = h.shots;
    h.run(4);
    CHECK(h.shots == before && h.did.count(KindOrder::Do::Approach));
}

TEST(heavy_staggers) {
    Heavy h(true);
    h.make();
    h.run(1);
    h.kind->hurt(0.05f, true, "gut", false), h.run(0.1f);
    CHECK(h.count("stagger") == 0);
    h.kind->hurt(0.08f, true, "leftleg", false), h.run(0.1f);
    CHECK(h.count("front/leftleg") == 1);
    h.kind->hurt(0.5f, true, "tail", false), h.run(3);
    CHECK(h.count("stagger") == 1);  // not again so soon
    h.run(2);
    h.kind->hurt(0.5f, false, "tail", true), h.run(0.1f);
    CHECK(h.count("back/gut") == 1);
}

TEST(heavy_jet_keeps_away) {
    Heavy h(false);
    h.gun.hitscan = false, h.gun.range = 768, h.gun.optimalMin = 384, h.gun.optimalMax = 700;
    h.make();
    h.enemy = {190, 0, 0};
    h.run(0.4f);
    CHECK(h.did.count(KindOrder::Do::BackOff) && h.shots == 0);
}

TEST(sentrybot_scurries) {
    Body b;
    for (const char* k : {"runforward", "meleeforward", "meleekick", "meleeleft", "meleeright", "meleeback", "dodgeleft", "dodgeright"}) b.clips[std::string("combat/") + k] = {1.2f, 0};
    b.clips["combat/leapattack"] = {1.7f, 251}, b.clips["pain/stagger/front/head"] = {0.9f, 0};
    b.files["aibehavior/s"] = "{ edit = { maxLeapAttackDistance = 400; closeMeleeDist = 110; staggerThresholdStanding = 1; minStaggerPainInterval = 2000; } }";
    WeaponDef gun;
    gun.animPrefix = "hands", gun.interval = 0.05f, gun.damage = 4, gun.burstMin = 2, gun.burstMax = 3, gun.pauseMin = 2, gun.pauseMax = 3, gun.optimalMax = 1024;
    b.kind = makeKind(b.decls, fields("aiConstants = { animation = { animWebs = { animWebs[0] = \"ai/sentrybot/body\"; } } } aiEditable = { behaviors = { decl = \"s\"; } }"), gun, b.seconds());
    CHECK(b.kind && std::string(b.kind->name()) == "sentrybot");
    if (!b.kind) return;
    b.enemy = {600, 0, 0};
    b.run(15);
    CHECK(b.shots > 60 && b.shots < 220 && b.did.count(KindOrder::Do::Circle) && b.count("dodge") >= 1);
    CHECK(b.count("leapattack") == 0);
    b.at = {}, b.enemy = {300, 0, 0};
    b.run(8);
    CHECK(b.count("leapattack") >= 1 && b.count("leapattack") <= 2);
}

TEST(large_ranged_throws) {
    Body b;
    const std::string c = "ranged/combat/";
    for (const char* k : {"walkforward", "melee_kick", "meleeforward", "meleeforward2", "shoot2", "rage3"}) b.clips[c + k] = {2, 0};
    WeaponDef gun;
    gun.animPrefix = "ranged", gun.range = 4096, gun.optimalMin = 1000, gun.optimalMax = 2200, gun.minRange = 200, gun.hitscan = false;
    b.kind = makeKind(b.decls, fields("aiConstants = { animation = { animWebs = { animWebs[0] = \"ai/mutant_large/ranged/body\"; } } }"), gun, b.seconds());
    CHECK(b.kind && std::string(b.kind->name()) == "large_ranged");
    if (!b.kind) return;
    b.enemy = {1200, 0, 0};
    b.run(20);
    CHECK(b.shots >= 3 && b.shots <= 6 && b.count("melee") == 0);
    b.enemy = b.at + Vec3{120, 0, 0};
    const int shots = b.shots;
    b.run(10);
    CHECK(b.shots <= shots + 1 && b.count("melee") >= 2);
}

TEST(shield_bearer) {
    Body b;
    const std::string c = "shield/combat/";
    for (const char* k : {"walkforward", "crouch/idle", "meleeforward", "meleekick", "meleeleft", "meleeright", "meleeback", "activateshield", "sheildgoesaway", "crouch/shieldgoesaway"}) b.clips[c + k] = {1, 0};
    for (const char* k : {"front_a", "front_crouch", "back_a", "back_crouch"}) b.clips[std::string("shield/pain/explosion/") + k] = {2, -60};
    b.clips["shield/pain/stagger/front/gut"] = {1, 0};
    WeaponDef gun;
    gun.animPrefix = "rifle", gun.range = 512, gun.optimalMin = 175, gun.optimalMax = 350, gun.pauseMin = 2.5f, gun.pauseMax = 3;
    b.kind = makeKind(b.decls, fields("shieldPoints = 200; maxShieldPoints = 200; aiEditable = { attachment = { name = \"shield.lwo\"; } }"), gun, b.seconds());
    CHECK(b.kind && std::string(b.kind->name()) == "shield" && b.kind->shielded);
    if (!b.kind) return;
    b.run(2);
    CHECK(b.shots == 0 && b.at.x > 200);
    b.run(15);
    CHECK(b.shots >= 3 && b.shots <= 6 && b.did.count(KindOrder::Do::Stand) && b.kind->shielded);
    CHECK(b.enemy.x - b.at.x > 200);  // no closer than he needs to be
    b.kind->hurt(0.5f, true, "gut", true), b.run(0.5f);
    CHECK(b.count("explosion") == 1 && !b.kind->shielded);  // knocked down
    b.run(2);
    CHECK(!b.kind->shielded);  // a while without it
    b.run(6);
    CHECK(b.kind->shielded && b.kind->renews == 0.5f);
    b.kind->renews = 0, b.played.clear();
    b.kind->shieldBroke(), b.run(2);
    CHECK(b.count("goesaway") == 1 && !b.kind->shielded && b.did.count(KindOrder::Do::AsUsual));
    b.run(6);
    CHECK(!b.kind->shielded && b.kind->renews == 0);
    b.run(3);
    CHECK(b.kind->shielded && b.kind->renews == 0.5f && b.count("activateshield") == 1);
}

// As when the player dies: nobody plays that blow to its end.
TEST(a_blow_that_is_broken_off_is_not_waited_for) {
    Body b;
    for (const char* k : {"walkforward", "meleeforward", "meleekick", "activateshield", "sheildgoesaway"}) b.clips[std::string("shield/combat/") + k] = {1, 0};
    WeaponDef gun;
    gun.range = 512, gun.optimalMin = 175, gun.optimalMax = 350;
    b.kind = makeKind(b.decls, fields("shieldPoints = 200; maxShieldPoints = 200; aiEditable = { attachment = { name = \"shield.lwo\"; } }"), gun, b.seconds());
    CHECK(b.kind);
    if (!b.kind) return;
    b.enemy = {60, 0, 0};
    b.run(0.2f);
    KindSight far = b.sight;
    far.sees = far.done = false, far.distance = 900;
    CHECK(b.count("melee") == 1 && b.kind->decide(far, b.rng).what == KindOrder::Do::Perform);
    b.kind->calm();
    CHECK(b.kind->decide(far, b.rng).what == KindOrder::Do::Approach);
    // The same while he puts up his shield again: then he has it.
    b.kind->shieldBroke();
    for (int i = 0; i < 60 * 12 && !b.count("activateshield"); ++i) b.run(1.01f / 60);
    CHECK(b.count("activateshield") == 1 && !b.kind->shielded);
    b.kind->calm();
    CHECK(b.kind->decide(far, b.rng).what == KindOrder::Do::Approach && b.kind->shielded);
}

// He turns by the clip, to where the enemy was: who runs round him near by gets ahead of the shield, from afar nobody does.
TEST(shield_bearer_can_be_got_round_near_by) {
    struct Try { float pace, away, eases, least, most; };  // the last two: seconds of 20 in which there is something to hit
    for (const auto& [pace, away, eases, least, most] : {Try{200, 140, 1, 8, 20}, {200, 340, 1, 0, 0.5f}, {60, 140, 1, 0, 0.5f}, {200, 200, 1, 0, 6}, {200, 200, 2, 8, 20}, {60, 140, 2, 0, 0.5f}}) {
        Body b;
        for (const char* k : {"walkforward", "crouch/idle", "activateshield", "sheildgoesaway"}) b.clips[std::string("shield/combat/") + k] = {1, 0};
        for (const char* k : {"turn90left", "turn90right", "crouch/turn90left", "crouch/turn90right"}) b.clips[std::string("shield/combat/") + k] = {0.55f, 0};
        WeaponDef gun;
        gun.range = 1500, gun.optimalMin = 200, gun.optimalMax = 500;
        b.kind = makeKind(b.decls, fields("shieldPoints = 200; maxShieldPoints = 200; aiEditable = { attachment = { name = \"shield.lwo\"; } }"), gun, b.seconds());
        CHECK(b.kind && b.kind->shielded);
        if (!b.kind) return;
        b.kind->eases = eases;
        float open = 0, round = 0;
        for (int i = 0; i < 60 * 20; ++i) {
            round += pace / away / 60;
            b.enemy = b.at + Vec3{std::cos(round), std::sin(round), 0} * away;
            b.run(1.01f / 60);
            const Vec3 d = b.enemy - b.at;
            open += std::fabs(std::remainder(std::atan2(d.y, d.x) - b.facing, 2 * kPi)) > Bandit::kShieldHalf + 0.05f ? 1 / 60.0f : 0;
        }
        CHECK(open >= least && open <= most);
        CHECK(pace > 100 || b.shots > 0);  // he fires between two turns
    }
}
