// What the arrow has to know of levels that one goes through in a circle, and of what is asked for there.
#include <algorithm>

#include "engine/game/play/floor_way.h"
#include "engine/game/play/openers.h"
#include "engine/game/play/part.h"
#include "engine/game/play/tests/floor.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/story.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

class Goal : public GamePart {
public:
    const char* name() const override { return "goal"; }
    explicit Goal(Vec3 at) : at_(at) {}
    bool goal(Game&, Vec3& to) override { return to = at_, true; }

private:
    Vec3 at_;
};

const std::string kTouch = "clipModelInfo = { clipModelName = \"test/box\"; }\n";
const std::string kSize = "clipModelInfo = { type = \"CLIPMODEL_BOX\"; size = { x = 30; y = 30; z = 60; } }\n";
const std::string kBar = "\"bool\" solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }\n";

// A wall at x = 150 with an opening at y = 0, which something may bar, and another from y = 300 to 400.
std::vector<rig::Box> twoWays() { return {{{140, 40, 0}, {160, 300, 300}}, {{140, 400, 0}, {160, 5000, 300}}, {{140, -5000, 0}, {160, -40, 300}}}; }

struct Led : Rig {
    explicit Led(std::vector<rig::Box> level, Vec3 goal, const std::string& entities) : Rig(std::move(level)), story(*assets.decls) {
        assets.nav = floorTo(1900);
        story.newGame("game/test", "start");
        GameOptions o;
        o.story = &story;
        o.part = [goal] { return std::make_unique<Goal>(goal); };
        CHECK(start(entities, o));
    }
    std::string first() const {
        const Entity* e = game->world().get(game->wayOpener());
        return e ? e->name : std::string();
    }
    // How far to the side the way leads where it goes through the wall.
    float through() const {
        const std::vector<Vec3>& w = game->guide().line();
        for (size_t i = 1; i < w.size(); ++i)
            if (w[i - 1].x < 150 && w[i].x >= 150) return w[i - 1].y + (w[i].y - w[i - 1].y) * (150 - w[i - 1].x) / (w[i].x - w[i - 1].x);
        return -1;
    }
    Story story;
};

}  // namespace

TEST(a_function_that_calls_another_opens_what_that_opens) {
    Openers o;
    o.read("void open_it() { $door.rotateOnce( '0 90 0' ); }\nvoid crash( entity a, entity b ) { if ( x ) { open_it(); } }\nvoid other( entity a, entity b ) { sys.wait( 1 ); }\n");
    CHECK(o.functions().size() == 1);
    const std::vector<std::string>& by = o.functions().at("door");
    CHECK(by.size() == 2 && std::count(by.begin(), by.end(), "crash") == 1);
}

TEST(what_only_opens_from_behind_is_walked_round_at_once) {
    // Whoever is behind it opens it.
    Led behind(twoWays(), {600, 0, 0}, entity("bar", "idDynamicEntity", at(150, 0, 0) + kBar) + entity("gone", "idTarget_Hide", target("bar")) + entity("near", "idTrigger", at(500, 0, 0) + kTouch + target("gone")));
    behind.run(4);
    CHECK(behind.game->guide().known() && behind.through() > 280);
    CHECK(behind.first().empty());
}

TEST(what_a_trigger_on_this_side_opens_is_not_walked_round) {
    Led before(twoWays(), {600, 0, 0}, entity("bar", "idDynamicEntity", at(150, 0, 0) + kBar) + entity("gone", "idTarget_Hide", target("bar")) + entity("near", "idTrigger", at(-300, 200, 0) + kTouch + target("gone")));
    before.run(6);  // it has to stay closed for a while first
    CHECK(before.game->guide().known() && before.first() == "near");
}

TEST(one_is_told_to_crouch_only_under_what_is_low) {
    for (const int above : {60, 120}) {
        Led r({{{100, -5000, float(above)}, {300, 5000, 300}}}, {900, 0, 0}, "");
        r.run(1);
        CHECK(r.game->guide().known() && !r.game->wayLow());
        r.game->placePlayer({60, 0, 0}, 0);
        r.run(1);
        CHECK(r.game->wayLow() == (above == 60));
    }
}

TEST(a_way_that_falls_too_deep_is_none_without_a_lift) {
    Rig r;
    CHECK(r.start(""));
    const std::vector<Vec3> fall{{0, 0, 1500}, {40, 0, 1500}, {60, 0, 0}, {500, 0, 0}}, slope{{0, 0, 1500}, {4000, 0, 0}}, step{{0, 0, 100}, {20, 0, 0}};
    CHECK(r.game->plunges(fall) && !r.game->plunges(slope) && !r.game->plunges(step) && !r.game->plunges({}));
    r.game->world().passages().push_back({{50, 0, 1500}, {50, 0, 0}, 40, kNoEntity});
    CHECK(!r.game->plunges(fall));
}

// Boards over a hole, which break under whoever comes near: that is a way down, one way only.
TEST(boards_that_break_are_a_way_down) {
    for (const bool hole : {true, false}) {
        std::vector<rig::Box> level{{{400, -400, 350}, {740, 400, 400}}, {{860, -400, 350}, {1200, 400, 400}}, {{740, -400, 350}, {860, -60, 400}}, {{740, 60, 350}, {860, 400, 400}}};
        if (!hole) level.push_back({{740, -60, 350}, {860, 60, 400}});
        Rig r(level);
        CHECK(r.start(entity("boards", "idProp_Breakable", at(800, 0, 400)) + entity("bang", "idTarget_ApplyExplosionImpulse", at(800, 0, 400) + "radius = { value = 100; }\n")));
        const auto& all = r.game->world().passages();
        const auto down = std::find_if(all.begin(), all.end(), [](const World::Passage& p) { return p.down && p.a.z - p.b.z > 300; });
        CHECK((down != all.end()) == hole);
        if (down != all.end()) CHECK(std::hypot(down->a.x - 800, down->a.y) < 60 && std::fabs(down->b.z) < 5);
    }
}

TEST(a_trigger_that_still_sleeps_is_known_as_the_one_that_opens_a_door) {
    Rig r(twoWays());
    CHECK(r.start(entity("bar", "idDynamicEntity", at(150, 0, 0) + kBar) + entity("asleep", "idTrigger", at(-400, 200, 0) + kTouch + "triggerFirst = true; call = \"crash\";\n") + entity("other", "idTrigger", at(-400, 400, 0) + kTouch + "call = \"nothing\";\n")));
    Openers o;
    o.read("void crash( entity a, entity b ) { $bar.hide(); }\n");
    World& world = r.game->world();
    const Entity& bar = *world.find("bar");
    const std::vector<EntityId> by = o.callers(world, bar);
    CHECK(by.size() == 1 && by[0] == world.find("asleep")->id);
    CHECK(o.find(world, bar, {}) == kNoEntity);  // nobody can go and set it off yet
}

TEST(of_two_that_open_a_door_the_same_one_stays_the_goal) {
    std::vector<rig::Box> level = twoWays();
    level.push_back({{140, 300, 0}, {160, 400, 300}});
    Led r(level, {600, 0, 0}, entity("bar", "idDynamicEntity", at(150, 0, 0) + kBar) + entity("gone", "idTarget_Hide", target("bar")) + entity("left", "idTrigger", at(-700, 330, 0) + kTouch + target("gone")) + entity("right", "idTrigger", at(-700, -300, 0) + kTouch + target("gone")));
    for (int i = 0; i < 40 && r.first().empty(); ++i) r.run(0.5);
    CHECK(r.first() == "right");
    // Now the other one is a little nearer.
    r.game->placePlayer({0, 60, 0}, 0);
    r.run(2);
    CHECK(r.first() == "right");
}

TEST(a_trigger_that_wants_a_look_is_led_to_and_then_shows_where) {
    std::vector<rig::Box> level = twoWays();
    level.push_back({{140, 300, 0}, {160, 400, 300}});
    Led r(level, {600, 0, 0}, entity("bar", "idDynamicEntity", at(150, 0, 0) + kBar) + entity("gone", "idTarget_Hide", target("bar")) + entity("look", "idTrigger_Facing", at(-300, 200, 0) + kTouch + target("gone") + "facingTarget = \"spot\";\n") +
                                  entity("spot", "idInfo_Trigger_Facing_Target", at(-900, 200, 60) + "radius = { value = 60; }\n"));
    for (int i = 0; i < 40 && r.first().empty(); ++i) r.run(0.5, forward());
    CHECK(r.first() == "look");
    r.game->placePlayer({-300, 200, 0}, 0);
    r.run(1);
    const std::vector<Vec3>& w = r.game->guide().line();
    CHECK(w.size() > 1 && w.back().x < -800);
    CHECK(r.game->world().find("bar")->present());
    r.game->placePlayer({-300, 200, 0}, kPi);
    r.run(1);
    CHECK(!r.game->world().find("bar")->present());
}

TEST(what_hurts_only_others_is_not_walked_round) {
    for (const bool me : {true, false}) {
        Rig r;  // no path data: the way is looked for on the ground
        Story story(*r.assets.decls);
        story.newGame("game/test", "start");
        GameOptions o;
        o.story = &story;
        o.part = [] { return std::make_unique<Goal>(Vec3{600, 0, 0}); };
        CHECK(r.start(entity("fire", "idTrigger_Hurt", at(300, 0, 0) + kTouch + (me ? "" : "playerCanActivate = false;\n") + "aiCanActivate = true;\n"), o));
        r.run(6);
        const std::vector<Vec3>& w = r.game->guide().line();
        bool in = false;
        for (size_t i = 1; i < w.size(); ++i) in |= FloorWay::crosses(w[i - 1], w[i], {{270, -30, 0}, {330, 30, 100}});
        CHECK(r.game->guide().known() && in == !me);
    }
}

TEST(a_fire_that_somebody_has_put_out_is_not_walked_round) {
    Rig r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    o.part = [] { return std::make_unique<Goal>(Vec3{600, 0, 0}); };
    CHECK(r.start(entity("fire", "idTrigger_Hurt", at(300, 0, 0) + kTouch + "triggerOnce = false; wait = 0.1;\n"), o));
    const auto through = [&] {
        const std::vector<Vec3>& w = r.game->guide().line();
        bool in = false;
        for (size_t i = 1; i < w.size(); ++i) in |= FloorWay::crosses(w[i - 1], w[i], {{270, -30, 0}, {330, 30, 100}});
        return in;
    };
    r.run(6);
    CHECK(r.game->guide().known() && !through());
    const EntityId fire = r.game->world().find("fire")->id;
    const auto turn = [&] { r.game->world().find("fire")->touchable = !r.game->world().find("fire")->touchable; };
    turn();
    r.run(4);
    CHECK(r.game->world().get(fire) && through());
    // But not where it comes and goes by itself.
    for (int i = 0; i < 8; ++i) turn(), r.run(1.5f);
    turn(), r.run(2), turn(), r.run(2);
    CHECK(!through());
}

TEST(a_long_fire_is_paid_for_once) {
    SolidWorld world;
    // Straight on it never opens; round the wall it burns all along.
    world.build(boxes({{{-1000, -1000, -50}, {1000, 1000, 0}}, {{-10, -1000, 0}, {10, -40, 200}}, {{-10, 40, 0}, {10, 900, 200}}}));
    const std::vector<FloorWay::Shut> shut{{{{-5, -40, 0}, {5, 40, 120}}, true}, {{{-900, 100, 0}, {-20, 1000, 60}}, false}, {{{20, 100, 0}, {900, 1000, 60}}, false}};
    FloorWay way;
    const Vec3 from{-300, 0, 0}, to{300, 0, 0};
    way.seek(world, to, {}, shut);
    for (int i = 0; i < 4000 && way.seeking() && way.way(from).empty(); ++i) way.step(from, 600);
    const std::vector<Vec3> w = way.way(from);
    float l = 0;
    for (size_t i = 1; i < w.size(); ++i) l += length(w[i] - w[i - 1]);
    CHECK(l > 1700);
}

TEST(a_board_that_leans_somewhere_is_a_way_up) {
    for (const bool board : {true, false}) {
        Rig base;
        Led r({{{400, -5000, 0}, {5000, 5000, 80}}}, {600, 0, 80}, "");
        const auto was = r.assets.shapes;
        r.assets.shapes = [was](const std::string& name) { return name == "test/board" ? makeShape(boxes({{{-100, -40, -4}, {100, 40, 4}}})) : was(name); };
        r.assets.nav = {};
        GameOptions o;
        o.story = &r.story;
        o.part = [] { return std::make_unique<Goal>(Vec3{600, 0, 80}); };
        // 27 degrees: from the floor at x = 230 to the edge at 400.
        CHECK(r.start(board ? entity("board", "idDynamicEntity", at(315, 0, 36) + "\"bool\" solid = true; clipModelInfo = { clipModelName = \"test/board\"; } spawnOrientation = { mat = { mat[0] = { x = 0.891; z = 0.454; } mat[2] = { x = -0.454; z = 0.891; } } }\n") : std::string(), o));
        r.run(6);
        CHECK(r.game->guide().known() == board);
    }
}

TEST(what_a_script_turns_counts_as_opened) {
    Openers o;
    o.read("void swing( entity a, entity b ) { $door.rotateOnce( '0 90 0' ); $lid.rotateDownTo( 1 ); $lamp.rotateSpeed( 2 ); }\n");
    CHECK(o.scripted("Door") && o.scripted("lid") && !o.scripted("lamp"));
}

namespace {

// A job about this level alone, that something in it ends.
struct Job : Rig {
    Job() : story(*assets.decls) {
        files["job/jobs/clean"] = "{ edit = { relevantMaps = { num = 1; item[0] = \"maps/game/test.map\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/one\"; } } } }";
        files["jobnotes/note/one"] = "{ edit = { jobDeclReference = \"jobs/clean\"; hudInformation = \"#one\"; } }";
        files["jobnotes/note/two"] = "{ edit = { jobDeclReference = \"jobs/clean\"; hudInformation = \"#two\"; removeNote = \"note/one\"; } }";
        assets.nav = floorTo(1900);
        story.newGame("game/test", "start");
    }
    void begin(const std::string& entities) {
        GameOptions o;
        o.story = &story;
        CHECK(start(entities, o));
        game->world().applyJob("jobs/clean", JobState::Accepted);
        run(2);
    }
    Vec3 end() const { return game->guide().known() ? game->guide().line().back() : Vec3{}; }
    Story story;
};

const std::string kEnds = entity("ends", "idTarget_Job", "jobDecl = \"jobs/clean\"; action = \"TARGETJOB_READYTOTURNIN\";\n");

}  // namespace

TEST(a_job_that_names_no_place_leads_to_what_ends_it) {
    Job r;
    const auto core = [](const char* name, int x) {
        return entity(name, "idRegimeTile", at(x, 0, 0) + kSize + "maxHealth = 20; damageable = true; nonEMPDamageScale = 1; powerDownTime = -1; propogationDelay = 10;\n" + target("relay"));
    };
    r.begin(kEnds + entity("relay", "idTarget_Count", "count = 2; " + target("ends")) + core("east", 700) + core("west", -800));
    const auto next = [&] {
        const Entity* e = r.game->world().get(r.game->wayOpener());
        return e ? e->name : std::string();
    };
    CHECK(next() == "east" && r.end().x > 600);
    // From where the other one is nearer it still is the first.
    r.game->placePlayer({-300, 0, 0}, 0);
    r.run(2);
    CHECK(next() == "east");
    r.game->world().activateByName("east", r.game->world().player());  // as a shot does
    r.run(5);
    CHECK(next() == "west" && r.end().x < -700);
}

TEST(the_next_note_is_had_by_shooting_a_core) {
    Job r;
    r.begin(entity("gives", "idTarget_GiveJobNote", at(0, 1500, 0) + "jobNote = \"note/two\";\n") +
            entity("core", "idRegimeTile", at(900, 100, 0) + kSize + "maxHealth = 20; damageable = true; nonEMPDamageScale = 1; powerDownTime = -1; propogationDelay = 10;\n" + target("gives")));
    CHECK(r.game->world().get(r.game->wayOpener()) == r.game->world().find("core"));
    CHECK(r.end().x > 800);
}

// What was put there by the level's script has a number behind its name.
TEST(a_note_may_lead_to_whatever_begins_with_a_name) {
    const std::string note = "jobnote/wl2/distil/4_fill1";
    for (const bool there : {true, false}) {
        Job r;
        r.files["jobnotes/" + note] = "{ edit = { jobDeclReference = \"jobs/clean\"; hudInformation = \"#fill\"; } }";
        r.begin(kEnds + entity(there ? "game_prop_inventory_jobitems_full_bottle_17" : "game_prop_inventory_jobitems_full_17", "idItem", at(700, 100, 0) + kSize + "inventoryDecl = \"inventory/bottle\";\n"));
        CHECK(r.game->world().jobs().giveNote(note));
        r.run(2);
        const Entity* e = r.game->world().get(r.story.objective(r.game->world()).entity);
        CHECK((e && e->name == "game_prop_inventory_jobitems_full_bottle_17") == there);
    }
}
