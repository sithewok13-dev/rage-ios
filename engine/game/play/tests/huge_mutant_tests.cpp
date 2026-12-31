// The giant and the things that blow up, with made-up clips and fields named as the maps write them.
#include "engine/game/play/huge_mutant.h"
#include "engine/game/play/tests/clips.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

AnimEvent event(const char* type, int frame, std::vector<std::pair<std::string, std::string>> values = {}) {
    AnimEvent e;
    e.type = type, e.frame = frame, e.parameters = std::move(values);
    return e;
}

// It stands at x = 700 and looks at the player's place. Its heart is on the axis of its only joint, 100 up; the brain
// 200. A blow lands 700 ahead of it, which is where the player is.
struct Arena : Rig {
    std::map<std::string, std::shared_ptr<const AnimClip>> clips;

    Arena() {
        assets.effects.glow = 5, assets.effects.streak = 6;
        auto m = std::make_shared<CharacterModel>();
        m->def = "test/giant.md6", m->meshName = m->def, m->mesh = 7;
        Skeleton& s = m->model.skeleton;
        s.names = {"origin", "body"}, s.parents = {-1, 0};
        s.bind.resize(2), s.inverseBind.resize(2);
        const auto tag = [&](const char* name, Vec3 at) {
            JointTag t;
            t.name = name, t.joint = "body", t.offset.translation = at;
            m->model.def.tags.push_back(t);
        };
        tag("fx_heart", {0, 0, 100}), tag("brain", {0, 0, 200}), tag("laser_start", {0, 0, 210}), tag("right_hand", {50, 0, 150}), tag("arm", {700, 0, 0});
        const auto add = [&](const std::string& node, int frames, std::vector<AnimEvent> events = {}) {
            clips["combat/" + node] = makeClip(node, frames, {}, {});
            m->model.def.events.push_back({node, std::move(events)});
        };
        add("idle", 2), add("melee_idle", 31, {event("ae_pickTarget", 11)}), add("entrance", 61), add("entrance_retreat", 11), add("entrance_stagger", 11), add("retreat", 11), add("stagger", 11), add("death", 31), add("death_pose", 2);
        for (const char* n : {"throw_into_right", "throw_into_a2", "throw_into_b1"}) add(n, 61, {event("ae_showAttachment", 5), event("ae_pickTarget", 10), event("ae_heartExposed", 25)});
        for (const char* n : {"throw_out", "throw_out_a2", "throw_out_b1"}) add(n, 21, {event("ae_heartProtected", 2), event("ae_throwItem", 5)});
        add("throw_pain", 31, {event("ae_hideLaser", 2), event("ae_pickTarget", 20)}), add("throw_pain_b", 31, {event("ae_hideLaser", 2), event("ae_pickTarget", 20)}), add("rage_idle", 61, {event("ae_brainExposed", 30)});
        for (char n = '1'; n <= '6'; ++n)
            for (const char* kind : {"charge_p", "melee_p"})
                add(std::string(kind) + n, 31, {event("ae_hideLaser", 13), event("ae_radiusDamage", 15, {{"damage", "damage/fist"}, {"string", "arm"}}), event("ae_trigger", 15, {{"string", "dust"}})});
        assets.models[m->def] = m;
        assets.anims = [this](const Md6Def&, const std::string& alias, size_t) {
            const auto it = clips.find(alias);
            return it == clips.end() ? nullptr : it->second;
        };
        std::string web = "{ subWebs { subWeb \"combat\" {\n";
        for (const auto& [name, clip] : clips) web += "node \"" + name.substr(7) + "\" { blendTrees { tree { anims { alias {\nname \"" + name + "\"\nwrap WRAP_CLAMP\n} } } } edges { } }\n";
        files["animweb/cinematics/deadcity/huge_mutant"] = web + "} } }";
        files["damage/damage/fist"] = "{ edit = { minDamage = 10; maxDamage = 30; radius = 700; } }";
        files["damage/damage/rock"] = "{ edit = { maxDamage = 40; radius = 300; } }";
        files["throwable/throwable/rock"] = "{ edit = { projectileDecl = \"rock\"; } }";
        files["projectile/rock"] = "{ edit = { splashDamageDecl = \"damage/rock\"; } }";
    }
    std::string more;  // of the level
    bool fight(GameOptions o = {}) {
        return start(entity("giant", "idHugeMutant",
                            at(700, 0, 0) + facing(-1, 0) + "hide = true; deathTrigger = \"won\"; throwableDecl = \"throwable/rock\"; renderModelInfo = { model = \"test/giant.md6\"; }\n" +
                                "animWebParms = { webDecl = \"cinematics/deadcity/huge_mutant\"; initialWebNode = \"cinematics/deadcity/huge_mutant/combat/idle\"; }") +
                         entity("show", "idTarget_Show", target("giant")) + entity("won", "idTarget_Count", "call = \"won\";") + entity("dust", "idTarget_Count", "repeat = true; call = \"dust\";") + more,
                     o);
    }
    void begin() { game->world().activateByName("show", game->world().player()); }
    bool until(const std::string& line, double seconds) {
        for (double t = 0; t < seconds; t += 1 / 60.0) {
            const size_t before = log.size();
            run(1 / 60.0);
            for (size_t i = before; i < log.size(); ++i)
                if (log[i].find(line) != std::string::npos) return true;
        }
        return false;
    }
};

// How many lights of the giant's are to be seen.
int marks(Arena& a) {
    DynamicFrame frame;
    a.game->draw(frame);
    int n = 0;
    for (const DynamicInstance& d : frame.world) n += d.mesh == a.assets.effects.streak;
    return n;
}

}  // namespace

TEST(where_a_blow_lands_follows_from_its_clip) {
    Arena a;
    CHECK(a.fight());
    const Entity& e = *a.game->world().find("giant");
    const auto blows = readBlows(e, *a.assets.models.at("test/giant.md6"), *a.assets.decls, a.assets.anims, {"charge_p1", "idle", "nothing"});
    CHECK(blows.size() == 1);
    if (blows.empty()) return;
    CHECK(length(blows[0].at) < 1 && blows[0].seconds == 0.5f && blows[0].radius == 700 && blows[0].least == 10 && blows[0].most == 30);
}

TEST(the_giant_waits_until_it_is_shown_and_throws) {
    Arena a;
    CHECK(a.fight());
    a.run(5);
    CHECK(a.logged("giant: ") == 0 && a.game->hud().foe.empty() && !a.game->hud().foeOpen);
    a.begin();
    CHECK(a.until("giant: throw_into", 10));
    CHECK(!a.game->hud().foe.empty() && a.game->hud().foeHealth == 1);
    const float health = a.game->hud().health;
    CHECK(a.until("giant throws", 10));
    a.run(1.2);
    CHECK(a.logged("explosion of giant's rock") == 1 && a.game->hud().health < health);
}

TEST(who_has_no_rockets_for_the_giant_hears_of_the_new_ones) {
    const std::string launcher = "weapon/regimerocketlauncher", ammo = "ammo/regimerocketlauncher/standard";
    for (const int rockets : {0, 1}) {
        Arena a;
        GameOptions o;
        o.damageToPlayer = 0.01f;
        a.files["weapon/" + launcher] = "{ edit = { initialAmmoDecl = \"" + ammo + "\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"" + ammo + "\"; clipSize = 1; } } } }";
        a.files["ammo/" + ammo] = "{ edit = { projectileDecl = \"x\"; maxInventoryCount = 10; } }";
        a.files["projectile/x"] = "{ edit = { damageDecl = \"a\"; } }";
        a.more = entity("box", "idMover", at(-300, 0, 0) + "scriptObject = { type = \"rocket_dispenser\"; }");
        CHECK(a.fight(o));
        a.game->give(launcher, 1), a.game->selectWeapon(launcher);
        a.begin();
        a.game->world().activateByName("box", a.game->world().player());
        a.run(2);
        for (int i = 0; i < 40 && a.game->hud().clip + a.game->hud().reserve > rockets; ++i) a.shoot({0, 900, 40}), a.run(1);
        CHECK(a.game->hud().clip + a.game->hud().reserve == rockets);
        a.run(10);
        CHECK(a.logged("hint own/new_rockets") == 0);
        a.run(30);
        CHECK(a.logged("hint own/new_rockets") == (rockets ? 0 : 1));
    }
}

TEST(the_giant_is_hurt_at_its_heart_and_then_at_its_brain) {
    Arena a;
    GameOptions o;
    o.damageToPlayer = 0.01f;
    CHECK(a.fight(o));
    a.begin();
    CHECK(a.until("giant: throw_into", 10));
    a.shoot({700, 0, 100});  // too early
    CHECK(a.logged("where it hurts") == 0);
    while (!a.game->hud().foeOpen && a.log.size() < 1000) a.run(1 / 60.0);
    a.shoot(a.game->hud().foeAt);
    CHECK(a.logged("where it hurts") == 1 && a.logged("giant: throw_pain") == 0 && a.game->hud().foeHealth < 1);
    ProjectileDef rocket;
    rocket.name = "test", rocket.blast = 250, rocket.blastRadius = 200;
    a.game->explode(rocket, a.game->hud().foeAt, a.game->world().player());
    a.run(1 / 60.0);
    CHECK(a.logged("giant: throw_pain") == 1);
    // A light shows where the blow is going to be, and goes out just before it.
    CHECK(marks(a) == 0);
    CHECK(a.until("giant marks charge_p", 2));
    a.run(1 / 60.0);
    CHECK(marks(a) == 1);
    CHECK(a.until("giant: charge_p", 2));
    a.run(0.3);
    CHECK(marks(a) == 1 && a.logged(" lands,") == 0);
    a.run(0.16);
    CHECK(marks(a) == 0 && a.logged(" lands,") == 0);
    CHECK(a.until("lands", 5));
    CHECK(a.logged("ScriptCall dust") == 1);
    for (int i = 0; i < 2; ++i) CHECK(a.until("giant marks melee_p", 4) && a.until("giant: melee_p", 1));
    CHECK(a.until("giant: rage_idle", 20));
    CHECK(!a.game->hud().foeOpen);
    a.run(1.2);
    CHECK(a.game->hud().foeOpen && std::fabs(a.game->hud().foeAt.z - 200) < 1);
}

// The way on is shut until it is dead.
TEST(the_arrow_shows_the_giant_until_it_is_dead) {
    Arena a;
    a.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    a.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
    a.more = entity("goal", "idInfo", at(-900, 0, 0));
    Story story(*a.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story, o.damageToPlayer = 0.01f;
    CHECK(a.fight(o));
    a.game->world().applyJob("m", JobState::Accepted);
    const auto shown = [&] {
        const HudState h = a.game->hud();
        const float yaw = std::remainder(h.wayYaw + a.game->view().yaw, 2 * kPi);
        return !h.way ? 0 : std::fabs(yaw) < 0.3f ? 1 : -1;  // towards it, or away from it to the goal
    };
    a.run(2);
    CHECK(shown() == -1 && a.game->hud().wayName.empty());
    a.begin();
    CHECK(a.until("giant: throw_into", 10));
    a.run(1);
    CHECK(shown() == 1 && a.game->hud().wayName == "Enemy" && !a.game->guide().known());
    ProjectileDef big;
    big.name = "test", big.blast = 900, big.blastRadius = 500, big.blastOnPlayer = 0;
    for (int i = 0; i < 400 && !a.logged("the giant is dead"); ++i) {
        if (a.game->hud().foeOpen) a.game->explode(big, a.game->hud().foeAt, a.game->world().player());
        a.run(0.25);
    }
    a.run(2);
    CHECK(a.logged("the giant is dead") == 1 && shown() == -1 && a.game->hud().wayName.empty());
}

TEST(the_giant_dies_once_and_says_so) {
    Arena a;
    Story story(*a.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    CHECK(a.fight(o));
    a.begin();
    CHECK(a.until("giant: throw_into", 10));
    ProjectileDef big;
    big.name = "test", big.blast = 900, big.blastRadius = 500, big.blastOnPlayer = 0;
    // Beside its heart it does little.
    a.game->explode(big, {700, 0, 700}, a.game->world().player());
    a.run(0.1);
    const float after = a.game->hud().foeHealth;
    CHECK(after > 0.9f);
    a.run(1.2);
    CHECK(a.game->hud().foeOpen);
    for (int i = 0; i < 200 && !a.logged("the giant is dead"); ++i) {
        if (a.game->hud().foeOpen) a.game->explode(big, a.game->hud().foeAt, a.game->world().player());
        a.run(0.25);
    }
    CHECK(a.logged("the giant is dead") == 1);
    a.run(3);
    CHECK(a.logged("ScriptCall won") == 1 && a.game->hud().foe.empty());
    // Dead it stays, also after loading.
    a.game->store(), a.log.clear();
    CHECK(a.fight(o));
    a.run(3);
    CHECK(a.logged("the giant: ") == 0 && a.game->hud().foe.empty());
}

TEST(gas_bottles_burst_together) {
    Rig r;
    r.files["damage/damage/tank"] = "{ edit = { maxDamage = 100; radius = 300; playerDamageScale = 0.5; } }";
    const auto bottle = [](const char* name, int x, int y) {
        return entity(name, "idProp_Breakable",
                      at(x, y, 0) + target("door") + "health = 20; explodes = true; breakFromTrigger = true; explodeDamage = \"damage/tank\"; clipModelInfo = { size = { x = 60; y = 60; z = 90; } } renderModelInfo = { model = \"test/crate\"; }");
    };
    CHECK(r.start(bottle("near", 500, 0) + bottle("next", 500, 150) + bottle("far", 500, 900) + entity("door", "idTarget_Count", "count = 1; call = \"open\";")));
    const float health = r.game->hud().health;
    r.shoot({500, 300, 40});
    CHECK(r.logged("explosion") == 0);
    r.shoot({500, 0, 40});
    r.run(1);
    const auto there = [&](const char* name) { return r.game->world().find(name)->present(); };
    CHECK(!there("near") && !there("next") && there("far"));
    CHECK(r.logged("ScriptCall door") >= 1 && r.game->hud().health == health);
}
