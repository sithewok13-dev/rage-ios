// Enemies that do as the mission tells them.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/clips.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/action_script.h"
#include "engine/game/world/script_machine.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

struct Step {
    std::string name;
    std::vector<std::string> parms;
};
std::string number(int n) { return "intVal = " + std::to_string(n) + ";"; }
std::string text(const std::string& s) { return "strVal = \"" + s + "\";"; }
std::string list(const std::vector<Step>& steps) {
    std::string s = "actionScript = { num = " + std::to_string(steps.size()) + ";\n";
    for (size_t i = 0; i < steps.size(); ++i) {
        s += "item[" + std::to_string(i) + "] = { eventName = \"action_" + steps[i].name + "\"; parms = { num = " + std::to_string(steps[i].parms.size()) + ";";
        for (size_t j = 0; j < steps[i].parms.size(); ++j) s += " item[" + std::to_string(j) + "] = { type = 1; " + steps[i].parms[j] + " }";
        s += " } }\n";
    }
    return s + "}\n";
}
std::string guard(const std::vector<Step>& steps, const std::string& more = {}) {
    return entity("guard", "idAI2", at(400, 0, 0) + facing(-1, 0) + "health = 100; " + carries("weapon/pistol") + more + "aiEditable = { spawnSettings = { " + list(steps) + "} }");
}
const std::string kPost = entity("post", "idInfo", at(400, 600, 0)), kGate = entity("gate", "idTarget_Count", "call = \"gate_opens\";");
const Step kStubborn{"SetScriptAbort", {number(0), number(0)}}, kFree{"SetScriptAbort", {number(1), number(1)}}, kGo{"MoveToEntityNoFail", {text("post"), number(1)}}, kOpen{"Trigger", {text("gate")}};

}  // namespace

TEST(an_enemy_goes_where_he_is_told_before_he_fights) {
    Rig r;
    CHECK(r.start(guard({kStubborn, {"EnableDamage", {number(0)}}, {"Wait", {number(500)}}, {"SetWalkState", {number(2)}}, kGo, kOpen, {"EnableDamage", {number(1)}}, kFree, {"SetPlayerEnemy", {}}}) + kPost + kGate));
    r.run(1);
    Bandit& b = r.bandit("guard");
    CHECK(b.ordered() && !b.fighting() && r.logged("gate_opens") == 0);
    CHECK(r.game->world().get(b.entity())->actor->unhurt);
    CHECK(b.feet().y > 20);
    r.run(4);
    CHECK(r.logged("gate_opens") == 1 && !b.ordered() && b.fighting());
    CHECK(!r.game->world().get(b.entity())->actor->unhurt);
    CHECK(b.feet().y > 400);
}

TEST(a_fight_ends_orders_only_where_it_may) {
    // Allowed outright: he sees the player and leaves it at that.
    Rig free;
    GameOptions o;
    o.damageToPlayer = 0.01f;  // or he would have won by then
    CHECK(free.start(guard({kFree, {"Wait", {number(6000)}}, kOpen}) + kGate, o));
    free.run(3);
    CHECK(free.bandit("guard").fighting());
    free.run(5);
    CHECK(free.logged("gate_opens") == 0);
    // Nothing said about it: only what has no end is left for a fight.
    Rig idle;
    CHECK(idle.start(guard({kOpen, {"Wait", {number(-1)}}}) + kGate));
    idle.run(3);
    CHECK(idle.bandit("guard").fighting() && idle.logged("gate_opens") == 1);
    Rig busy;
    CHECK(busy.start(guard({{"Wait", {number(3000)}}, kOpen}) + kGate));
    busy.run(2);
    CHECK(!busy.bandit("guard").fighting());
    busy.run(2);
    CHECK(busy.logged("gate_opens") == 1 && busy.bandit("guard").fighting());
}

// That a fight may end it does not end it: as long as he sees nobody he goes on.
TEST(orders_that_a_fight_may_end_last_until_there_is_one) {
    for (const bool endless : {true, false}) {
        Rig r({{{200, -600, 0}, {220, 600, 300}}});  // nobody sees anybody
        CHECK(r.start(guard(endless ? std::vector<Step>{kFree, {"Wait", {number(-1)}}} : std::vector<Step>{kFree, {"Wait", {number(1500)}}, kOpen, {"Wait", {number(-1)}}}) + kGate));
        r.run(3);
        CHECK(r.bandit("guard").ordered() && !r.bandit("guard").fighting());
        CHECK(r.logged("gate_opens") == (endless ? 0 : 1));
        r.game->placePlayer({300, 0, 0}, 0);
        r.run(2);
        CHECK(!r.bandit("guard").ordered() && r.bandit("guard").fighting());
    }
}

// A layer of the level brings him while nobody is to see him yet: what he does unseen he would not do again.
TEST(who_comes_hidden_begins_his_list_when_he_is_shown) {
    for (const bool hidden : {true, false}) {
        Rig r;
        std::string man = guard({kStubborn, {"Wait", {number(500)}}, kOpen, {"Wait", {number(-1)}}}, hidden ? "flags = { hide = true; }\n" : "");
        man.insert(man.find('{') + 1, "\nlayers { \"later\" }");
        CHECK(r.start(man + kGate));
        r.game->world().changeLayers({}, {"later"});
        r.run(2);
        const Entity* const e = r.game->world().find("guard");
        CHECK(e && e->present() != hidden && r.logged("gate_opens") == (hidden ? 0 : 1));
        if (!hidden || !e) continue;
        r.game->world().setHidden(e->id, false);
        r.run(2);
        CHECK(r.bandit("guard").ordered() && r.logged("gate_opens") == 1);
    }
}

// Allowed to fight first and told whom afterwards, without seeing anybody: a robot let down behind the player's back.
TEST(told_of_an_enemy_he_goes_for_him) {
    Rig r({{{180, -300, 0}, {200, 300, 300}}});
    CHECK(r.start(guard({kStubborn, {"Wait", {number(1000)}}, kFree, {"SetPlayerEnemy", {}}, {"Wait", {number(-1)}}})));
    r.run(0.5);
    CHECK(r.bandit("guard").ordered() && !r.bandit("guard").fighting());
    r.run(1.5);
    CHECK(!r.bandit("guard").ordered() && r.bandit("guard").fighting());
}

TEST(a_scene_of_the_level_moves_enemies_too) {
    Rig r;
    CHECK(r.start(guard({kStubborn, {"Wait", {number(-1)}}}) + kPost + kGate + entity("scene", "idTarget_ActionScript", target("guard") + list({{"SetWalkState", {number(2)}}, kGo, kOpen}))));
    r.run(1);
    Bandit& b = r.bandit("guard");
    CHECK(b.ordered() && b.feet().y < 1);
    r.game->world().activateByName("scene", r.game->world().player());
    r.run(5);
    CHECK(b.feet().y > 400 && r.logged("gate_opens") == 1);
}

// The scene may name the spawner instead: meant is who came from there.
TEST(a_scene_moves_whom_a_spawner_brought) {
    Rig r;
    r.files["maps/test/raider"] = "{ class = \"idAI2\"; expandInheritance = false; edit = { health = 50; " + carries("weapon/pistol") + " } }";
    CHECK(r.start(entity("hole", "idTarget_Spawn", at(400, 0, 0) + target("raider") + "entityDefs = { num = 1; item[0] = { name = \"raider\"; text = \"generated/maps/test/raider.decl\"; } }") + kPost + kGate +
                  entity("scene", "idTarget_ActionScript", target("hole") + list({kStubborn, {"SetWalkState", {number(2)}}, kGo, kOpen, kFree}))));
    r.game->world().activateByName("hole", r.game->world().player());
    r.run(0.2);
    CHECK(r.game->bandits().size() == 1);
    r.game->world().activateByName("scene", r.game->world().player());
    r.run(0.5);
    CHECK(r.game->bandits().size() == 1 && r.game->bandits()[0]->ordered());
    r.run(5);
    CHECK(r.logged("gate_opens") == 1 && r.game->bandits()[0]->feet().y > 400);
}

TEST(a_script_tells_an_enemy_one_thing_after_another) {
    Rig r;
    r.assets.script = "void main() { sys.wait( 0.2 ); $guard.action_SetScriptAbort( false, false ); $guard.action_SetWalkState( 2 ); $guard.action_MoveToEntity( $post, 0, 0, false, '0 0 0' ); }";
    CHECK(r.start(entity("world", "idWorldspawn", "") + guard({}) + kPost));
    r.run(5);
    CHECK(r.bandit("guard").feet().y > 550);
    CHECK(r.logged("left out") == 0);
}

TEST(orders_survive_nonsense) {
    Rig r;
    CHECK(r.start(guard({{"MoveToEntity", {}}, {"MoveToEntityNoFail", {text("nowhere")}}, {"StartAnim", {text("no/such/clip"), number(1)}}, {"ForceAnimState", {}}, {"ChangeAnimStateVia", {number(0), text("a"), text("b/c")}},
                         {"SetFocus", {text("nobody")}}, {"PullTriggerRight", {}}, {"TurnToEntity", {}}, {"WaitForEntity", {}}, {"SetWalkState", {number(-7)}}, {"NoSuchThing", {number(1)}}, {"Trigger", {}}, kOpen}) + kGate));
    r.run(4);
    CHECK(r.logged("gate_opens") == 1 && r.logged("scene step left out: action_NoSuchThing") == 1);
    const SceneStep far = readOrder("action_MoveToPoint", "1 nan 1e400|inf|"), none = readOrder("action_", "|||");
    CHECK(far.kind == SceneStep::Kind::MoveTo && far.spot && std::isfinite(far.at.y) && std::isfinite(far.at.z) && none.kind == SceneStep::Kind::Skip);
    const SceneStep round = readOrder("action_TurnToEntityWithOffset", "player1|60"), point = readOrder("action_TurnToPoint", "10 20 30");
    CHECK(round.kind == SceneStep::Kind::TurnTo && round.entity == "player1" && round.number == 60 && point.kind == SceneStep::Kind::TurnTo && point.spot && point.at.y == 20);
    GamePart* p = r.game->part("orders");
    CHECK(p);
    StateIo out;
    p->state(out);
    for (size_t n = 0; n < out.bytes().size(); ++n) {
        const std::vector<uint8_t> cut(out.bytes().begin(), out.bytes().begin() + std::ptrdiff_t(n));
        StateIo in(cut);
        p->state(in);
        CHECK(in.failed());
    }
}

TEST(a_dead_man_does_nothing_more) {
    Rig r;
    CHECK(r.start(guard({kStubborn, {"Wait", {number(2000)}}, kOpen}) + kGate));
    r.run(0.5);
    for (int i = 0; i < 5; ++i) r.shoot({400, 0, 60});
    CHECK(r.bandit("guard").dead());
    r.run(3);
    CHECK(r.logged("gate_opens") == 0);
}

TEST(one_who_is_sent_to_look_for_the_player_leaves_its_scene) {
    Rig r;
    CHECK(r.start(guard({kStubborn, {"Wait", {number(-1)}}}) + kGate + entity("scene", "idTarget_ActionScript", target("guard") + list({{"SearchToTarget", {text("$player1")}}, kOpen}))));
    r.run(1);
    CHECK(r.bandit("guard").ordered() && !r.bandit("guard").fighting());
    r.game->world().activateByName("scene", r.game->world().player());
    r.run(0.5);
    CHECK(!r.bandit("guard").ordered() && r.bandit("guard").fighting());
}

TEST(who_was_set_upon_somebody_does_not_stay_at_its_post) {
    for (const bool told : {true, false}) {
        Rig r({{{200, -3000, 0}, {220, 3000, 600}}});  // never in sight
        const Step wait{"Wait", {number(100)}};
        CHECK(r.start(guard({kFree, told ? Step{"SetPlayerEnemy", {}} : wait, wait})));
        r.run(30);
        bool out = false;
        for (int i = 0; i < 40; ++i) r.run(1), out |= r.bandit("guard").fighting();
        CHECK(out == told);
    }
}

TEST(clips_that_are_not_there_hold_nobody_up) {
    Rig r;
    CHECK(r.start(guard({kStubborn, {"StartAnim", {text("web/body/set/jump"), "", ""}}, {"WaitForTraversalAnim", {text("web/body/set/jump")}}, {"SetEnemy", {text("nobody")}}, {"SetAccuracy", {""}}, kOpen}) + kGate));
    r.run(1);
    CHECK(r.logged("gate_opens") == 1 && r.logged("left out") == 0);
}

// A clip carries him somewhere, and the level counts on it. The player may stand in the way.
TEST(a_player_in_the_way_does_not_keep_somebody_from_where_a_clip_leads) {
    for (const bool wall : {false, true}) {
        std::vector<rig::Box> level;
        if (wall) level.push_back({{200, -300, 0}, {220, 300, 300}});
        Rig r(level);
        const auto m = std::make_shared<CharacterModel>();
        m->def = "test/man.md6", m->meshName = m->def, m->mesh = 7;
        Skeleton& s = m->model.skeleton;
        s.names = {"origin", "body"}, s.parents = {-1, 0};
        s.bind.resize(2), s.inverseBind.resize(2);
        r.assets.models[m->def] = m;
        std::map<std::string, std::shared_ptr<const AnimClip>> clips{{"body/squat", makeClip("squat", 30, {}, {})}, {"body/go", makeClip("go", 60, {}, {300, 0, 0}, {}, true)}};
        r.assets.anims = [&clips](const Md6Def&, const std::string& alias, size_t) {
            const auto it = clips.find(alias);
            return it == clips.end() ? nullptr : it->second;
        };
        CHECK(r.start(guard({kStubborn, {"Wait", {number(500)}}, {"ChangeAnimStateVia", {number(0), text("web/body/squat"), text("web/body/go")}}, kOpen, {"LoopAnim", {text("web/body/squat"), number(-1)}}}, "renderModelInfo = { model = \"test/man.md6\"; }\n") + kGate));
        const float from = r.bandit("guard").feet().x;
        r.game->placePlayer({from - 150, 8, 0}, 0);
        r.run(4);
        const float went = from - r.bandit("guard").feet().x;
        CHECK(wall ? went < 200 : went > 290);
        CHECK(std::fabs(r.bandit("guard").feet().y) < 1);
        // The player is not stuck in him or behind him.
        const Vec3 was = r.game->playerFeet();
        GameInput walk;
        walk.forward = 1;
        r.run(1, walk);
        CHECK(length(r.game->playerFeet() - was) > 60);
        CHECK(r.logged("gate_opens") == 1);
    }
}

// Over a rail or up to a roof by order: from the middle of that no order leads on.
TEST(a_leap_by_order_is_made_after_loading) {
    std::map<std::string, std::shared_ptr<const AnimClip>> clips{{"body/go", makeClip("go", 60, {}, {300, 0, 0}, {}, true)}};
    for (const bool waits : {false, true}) {
        Rig r, s;
        const auto m = std::make_shared<CharacterModel>();
        m->def = "test/man.md6", m->meshName = m->def, m->mesh = 7;
        Skeleton& bones = m->model.skeleton;
        bones.names = {"origin", "body"}, bones.parents = {-1, 0};
        bones.bind.resize(2), bones.inverseBind.resize(2);
        const Step go{"StartAnim", {text("web/body/go"), "", ""}}, wait{"WaitForTraversalAnim", {text("web/body/go")}};
        const std::vector<Step> steps = waits ? std::vector<Step>{kStubborn, go, wait, kOpen, {"Wait", {number(-1)}}} : std::vector<Step>{kStubborn, wait, kOpen, {"Wait", {number(-1)}}};
        for (Rig* one : {&r, &s}) {
            one->assets.models[m->def] = m;
            one->assets.anims = [&clips](const Md6Def&, const std::string& alias, size_t) {
                const auto it = clips.find(alias);
                return it == clips.end() ? nullptr : it->second;
            };
            CHECK(one->start(guard(steps, "renderModelInfo = { model = \"test/man.md6\"; }\n") + kGate));
        }
        const float from = r.bandit("guard").feet().x;
        r.run(1);
        CHECK(from - r.bandit("guard").feet().x > 50 && from - r.bandit("guard").feet().x < 250);
        for (const char* name : {"fighters", "orders"}) {
            StateIo out;
            r.game->part(name)->state(out);
            StateIo in(out.bytes());
            s.game->part(name)->state(in);
            CHECK(!in.failed());
        }
        for (const char* name : {"fighters", "orders"}) s.game->part(name)->begin(*s.game);
        s.run(1);
        CHECK(s.logged("gate_opens") == 0);
        s.run(2);
        CHECK(from - s.bandit("guard").feet().x > 290 && from - s.bandit("guard").feet().x < 310);
        CHECK(s.logged("gate_opens") == 1 && s.bandit("guard").ordered());
    }
}

TEST(a_script_leads_somebody_step_by_step) {
    const std::string text = "object leader { void init(); void on(); };\n"
                             "void leader::init() { action_SetScriptAbort( false, false ); action_HideAttachment( 0 ); action_Wait( -1 ); }\n"
                             "void leader::on() { action_SetWalkState( 2 ); action_MoveToPointNoFail( '400 300 0', 0, 0, 0, '0 1 0' ); action_MoveToEntity( $post, 0, 0, false, '0 0 0' ); action_Trigger( $gate ); action_ShowAttachment( 0 ); action_Wait( -1 ); }\n"
                             "void lead( entity a, entity b ) { sys.threadCall( $guard, \"on\" ); }\n";
    const std::string level = entity("world", "idWorldspawn", "") + guard({}, "scriptObject = { type = \"leader\"; } hide = true; ") + kPost + kGate + entity("lead", "idTarget_Count", "call = \"lead\";") + entity("show", "idTarget_Show", target("guard"));
    Rig r;
    r.assets.script = text;
    CHECK(r.start(level));
    r.run(1);
    // Nothing is done before he is there.
    CHECK(r.game->bandits().empty() && r.game->world().find("guard")->actor->scripted);
    r.game->world().activateByName("show", r.game->world().player());
    r.run(1);
    CHECK(r.bandit("guard").unarmed() && r.bandit("guard").ordered() && !r.bandit("guard").fighting());
    r.game->world().activateByName("lead", r.game->world().player());
    r.run(1);
    CHECK(r.bandit("guard").feet().y > 20 && r.logged("gate_opens") == 0 && r.bandit("guard").unarmed());
    r.run(6);
    CHECK(r.bandit("guard").feet().y > 550 && r.logged("gate_opens") == 1);
    CHECK(!r.bandit("guard").unarmed() && r.bandit("guard").ordered() && !r.bandit("guard").fighting());
}

TEST(who_has_no_weapon_in_his_hands_has_none_after_loading) {
    Rig r;
    CHECK(r.start(guard({kStubborn, {"HideAttachment", {number(0)}}, {"Wait", {number(-1)}}})));
    r.run(1);
    CHECK(r.bandit("guard").unarmed());
    StateIo out;
    r.game->part("orders")->state(out);
    Rig s;
    CHECK(s.start(guard({})));
    StateIo in(out.bytes());
    s.game->part("orders")->state(in);
    CHECK(!in.failed());
    s.game->part("orders")->begin(*s.game);
    CHECK(s.bandit("guard").unarmed());
}

TEST(who_is_told_where_and_how_to_stand_stands_exactly_so) {
    const auto spot = [](const char* x, const char* y) { return std::string("subType = 18; floatVal = { x = ") + x + "; y = " + y + "; z = 0; }"; };
    Rig r;
    CHECK(r.start(guard({kStubborn, {"MoveToPointNoFail", {spot("400", "300"), number(1), number(2), number(1), spot("1", "0")}}, kOpen, {"Wait", {number(-1)}}}) + kGate));
    r.run(6);
    const Bandit& b = r.bandit("guard");
    CHECK(r.logged("gate_opens") == 1);
    CHECK(std::fabs(b.feet().x - 400) < 2 && std::fabs(b.feet().y - 300) < 2);
    CHECK(r.game->world().get(b.entity())->axis.x.x > 0.999f);
}

TEST(a_scene_that_forbids_a_fight_still_does_after_loading) {
    const std::string level = guard({}) + entity("scene", "idTarget_ActionScript", target("guard") + list({kStubborn, {"LoopAnim", {text("web/body/set/work"), number(-1)}}}));
    Rig r;
    CHECK(r.start(level));
    r.game->world().activateByName("scene", r.game->world().player());
    r.run(2);
    CHECK(r.bandit("guard").ordered() && !r.bandit("guard").fighting());
    StateIo scene, orders;
    sceneOf(r.game->world().find("scene"))->state(scene);
    r.game->part("orders")->state(orders);
    Rig s;
    CHECK(s.start(level));
    StateIo a(scene.bytes()), b(orders.bytes());
    sceneOf(s.game->world().find("scene"))->state(a);
    s.game->part("orders")->state(b);
    CHECK(!a.failed() && !b.failed());
    s.game->part("orders")->begin(*s.game);
    s.run(4);
    CHECK(s.bandit("guard").ordered() && !s.bandit("guard").fighting());
}

// A corpse that comes into view only falls; somebody whose death matters is alive, whatever he looks like.
TEST(who_looks_like_a_corpse_may_be_alive) {
    const std::string looks = "health = 100; renderModelInfo = { model = \"settlers/corpse/corpse.md6\"; } flags = { hide = true; }\n";
    Rig r;
    CHECK(r.start(entity("fallen", "idAI2", at(400, 0, 0) + looks) + entity("welder", "idAI2", at(400, 200, 0) + looks + "aiEditable = { death = { trigger = \"lost\"; } }") +
                  entity("lost", "idTarget_Count", "call = \"is_lost\";")));
    r.run(0.2);
    for (const char* name : {"fallen", "welder"}) r.game->world().setHidden(r.game->world().find(name)->id, false);
    r.run(0.5);
    CHECK(r.game->world().find("fallen")->actor->dead && !r.game->world().find("welder")->actor->dead && r.logged("is_lost") == 0);
}

// A fight that put up a wall for people alone never takes it down; whoever comes back later finds the way free.
TEST(walls_of_an_earlier_fight_do_not_stay_for_ever) {
    Rig r;
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> {
        const rig::Box b{{-10, -100, 0}, {10, 100, 140}, name == "test/fence" ? uint32_t(kContentsPlayerClip | kContentsMonsterClip) : 3u};
        return name == "test/fence" || name == "test/rubble" ? makeShape(boxes({b})) : was(name);
    };
    const auto wall = [](const char* name, const char* shape, bool hidden) { return entity(name, "idDynamicEntity", at(600, 0, 0) + "clipModelInfo = { clipModelName = \"" + shape + "\"; }\n" + (hidden ? "flags = { hide = true; }\n" : "")); };
    CHECK(r.start(wall("fence", "test/fence", true) + wall("rubble", "test/rubble", true) + wall("border", "test/fence", false)));
    r.run(0.1);
    CHECK(r.game->solids().leftStanding(r.game->world()).empty());
    for (const char* name : {"fence", "rubble"}) r.game->world().setHidden(r.game->world().find(name)->id, false);
    r.run(0.1);
    const std::vector<EntityId> left = r.game->solids().leftStanding(r.game->world());
    CHECK(left.size() == 1 && left[0] == r.game->world().find("fence")->id);
}

// A wall that is there for characters only, as where the paths end over a stand for archers: he is to get there all the same,
// on his own feet and not put there. One that holds everybody holds him too.
TEST(whom_the_level_sends_no_wall_for_characters_holds) {
    for (const uint32_t what : {uint32_t(kContentsMonsterClip), uint32_t(kContentsSolid)}) {
        Rig r({{{-1500, 295, 0}, {1900, 305, 300}, what}});
        CHECK(r.start(guard({kStubborn, {"SetWalkState", {number(2)}}, kGo, kOpen, {"Wait", {number(-1)}}}) + kPost + kGate));
        Bandit& b = r.bandit("guard");
        r.run(4.5);
        CHECK((b.feet().y > 500) == (what == kContentsMonsterClip) && r.logged("put there") == 0);
        CHECK(r.logged("gate_opens") == int(what == kContentsMonsterClip));
    }
}
