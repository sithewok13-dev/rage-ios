// The paths of the characters may lead a long way round where the player just walks through.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/story.h"
#include "engine/game/world/entities.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

const Vec3 kGoal{300, 0, 0};

class Goal : public GamePart {
public:
    const char* name() const override { return "goal"; }
    explicit Goal(Vec3 at = kGoal) : at_(at) {}
    bool goal(Game&, Vec3& to) override { return to = at_, true; }

private:
    Vec3 at_;
};

// Two long halls side by side; characters only get from one to the other at the far end.
NavMesh halls(float far) {
    AasFile f;
    f.settings.bounds.min = {-24, -24, 0}, f.settings.bounds.max = {24, 24, 96};
    f.settings.maxStepHeight = 18, f.settings.groundSpeed = 250;
    f.planes = {{}, {1, 0, 0, -150}};
    f.vertices = {{-1000, -500, 0}, {-1000, far, 0}, {120, far, 0}, {120, -500, 0}, {180, -500, 0}, {180, far, 0}, {1000, far, 0}, {1000, -500, 0}};
    f.edges.resize(1), f.edgeRefs.push_back(0);
    for (uint32_t i = 0; i < 8; ++i) {
        AasEdge e;
        e.v[0] = i, e.v[1] = i % 4 == 3 ? i - 3 : i + 1, e.flags = 1;
        f.edges.push_back(e), f.edgeRefs.push_back(int32_t(i + 1));
    }
    f.areas.resize(3);
    for (uint32_t a = 1; a < 3; ++a) f.areas[a].contents = 8, f.areas[a].flags = 2, f.areas[a].firstEdge = a * 4 - 3, f.areas[a].numEdges = 4;
    f.nodes.resize(2);
    f.nodes[1].plane = 1, f.nodes[1].child[0] = -2, f.nodes[1].child[1] = -1;
    AasReach r;
    r.type = AasReach::kWalk, r.from = 1, r.to = 2, r.start = {120, far - 100, 0}, r.end = {180, far - 100, 0};
    f.reaches.push_back(r);
    NavMesh out;
    std::string error;
    CHECK(out.build(f, error));
    return out;
}

float wayOf(Rig& r, float far, bool* wrong = nullptr, bool* atOnce = nullptr) {
    r.assets.nav = halls(far);
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    o.part = [] { return std::make_unique<Goal>(); };
    CHECK(r.start("", o));
    for (int i = 0; i < 400; ++i) {
        r.run(0.05f);
        if (wrong && r.game->guide().known()) *wrong |= r.game->guide().length() > 2000;
        if (atOnce && i < 20) *atOnce |= r.game->guide().known();
    }
    CHECK(r.game->guide().known());
    return r.game->guide().length();
}

}  // namespace

TEST(a_gap_in_the_paths_is_no_reason_for_a_long_way_round) {
    Rig open;
    bool wrong = false;
    CHECK(wayOf(open, 9900, &wrong) < 500);
    CHECK(!wrong);  // not even until the short one is found
    // Behind a wall it is the way.
    Rig walled({{{140, -5000, 0}, {160, 4700, 300}}});
    bool atOnce = false;
    CHECK(wayOf(walled, 4900, nullptr, &atOnce) > 9000);
    CHECK(atOnce);  // and nobody waits for it, unless it goes round everything
}

// Nor is it shorter through what stands in the gap: the paths of the level know better.
TEST(a_rock_in_the_gap_is_no_shorter_way) {
    Rig r({{{140, 40, 0}, {160, 4700, 300}}, {{140, -5000, 0}, {160, -40, 300}}});
    r.assets.nav = halls(4900);
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    o.part = [] { return std::make_unique<Goal>(); };
    CHECK(r.start(entity("rock", "idDynamicEntity", at(150, 0, 0) + "\"bool\" solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }\n"), o));
    r.run(8);
    for (int i = 0; i < 60; ++i) {
        r.run(0.1f);
        CHECK(r.game->guide().known() && r.game->guide().length() > 9000);
    }
    // Once it is gone it is.
    r.game->world().find("rock")->hidden = true;
    r.run(20);
    CHECK(r.game->guide().length() < 500);
}

// A barrier that stays shut, with nothing round it: the arrow leads to what clears it away, and then on.
TEST(what_clears_the_way_comes_before_the_way) {
    for (const bool shot : {true, false}) {
        Rig r({{{140, 40, 0}, {160, 5000, 300}}, {{140, -5000, 0}, {160, -40, 300}}});
        r.assets.nav = halls(9900);
        Story story(*r.assets.decls);
        story.newGame("game/test", "start");
        GameOptions o;
        o.story = &story;
        o.part = [] { return std::make_unique<Goal>(); };
        const std::string size = "clipModelInfo = { type = \"CLIPMODEL_BOX\"; size = { x = 30; y = 30; z = 60; } }\n";
        const std::string bar = "\"bool\" solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }\n";
        CHECK(r.start(entity("bar", "idDynamicEntity", at(150, 0, 0) + bar) + entity("gone", "idTarget_Hide", target("bar")) +
                          (shot ? entity("tank", "idProp_Breakable", at(-200, 200, 0) + size + "health = 5;" + target("gone"))
                                : entity("tank", "idProp_Moveable", at(-200, 200, 0) + size + "inventoryDecl = \"weapon/rifle\"; triggerTargets = true;" + target("gone"))),
                      o));
        const auto first = [&] {
            const Entity* e = r.game->world().get(r.game->wayOpener());
            return e ? e->name : std::string();
        };
        r.run(1);
        CHECK(first().empty());  // it may open yet
        for (int i = 0; i < 40 && first().empty(); ++i) r.run(0.5, forward());
        CHECK(first() == "tank");
        Entity* tank = r.game->world().find("tank");
        fire(r.game->world(), *tank, tank->id);
        r.run(2);
        CHECK(first().empty());
    }
}

class Handle : public EntityLogic {
    const char* prompt(World&, const Entity&) override { return "Up"; }
};

// The switch can be reached from beside the lift, but whoever stands there stays behind.
TEST(first_onto_the_lift_and_then_to_its_switch) {
    Rig r({{{270, -400, 200}, {900, 400, 300}}});
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) { return name == "test/lift" ? makeShape(boxes({{{-60, -60, -10}, {60, 60, 0}}})) : was(name); };
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    class Classes : public Goal {
    public:
        Classes() : Goal({600, 0, 300}) {}
        void classes(World& w) override { w.registerClass("idTestHandle", [] { return std::make_unique<Handle>(); }); }
    };
    o.part = [] { return std::make_unique<Classes>(); };
    CHECK(r.start(entity("lift", "idMover", at(200, 0, 10) + "clipModelInfo = { clipModelName = \"test/lift\"; }") + entity("handle", "idTestHandle", at(200, 50, 60)), o));
    World& w = r.game->world();
    w.passages().push_back({{200, 0, 10}, {200, 0, 300}, 110, w.find("handle")->id, false, w.find("lift")->id});
    r.game->placePlayer({110, 0, 0}, 0);
    r.run(3);
    CHECK(r.game->wayLever() == kNoEntity && r.game->wayOnto() && r.game->wayOnto()->x == 200);
    r.game->placePlayer({200, 0, 12}, 0);
    r.run(1);
    CHECK(r.game->wayLever() == w.find("handle")->id && !r.game->wayOnto());
}

// It is up there: whoever stood under it was led to and fro between its middle and the lever beside it, and it came down on him.
TEST(a_lift_that_is_away_is_called_from_beside_it) {
    Rig r({{{270, -400, 200}, {900, 400, 300}}});
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) { return name == "test/lift" ? makeShape(boxes({{{-60, -60, -10}, {60, 60, 0}}})) : was(name); };
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    class Classes : public Goal {
    public:
        Classes() : Goal({600, 0, 300}) {}
        void classes(World& w) override { w.registerClass("idTestHandle", [] { return std::make_unique<Handle>(); }); }
    };
    o.part = [] { return std::make_unique<Classes>(); };
    CHECK(r.start(entity("lift", "idMover", at(200, 0, 300) + "clipModelInfo = { clipModelName = \"test/lift\"; }") + entity("handle", "idTestHandle", at(60, 40, 60)), o));
    World& w = r.game->world();
    w.passages().push_back({{200, 0, 0}, {200, 0, 300}, 70, w.find("handle")->id, false, w.find("lift")->id});
    for (const float x : {200.0f, 140.0f, 110.0f, 60.0f}) {
        r.game->placePlayer({x, 0, 1}, 0);
        r.run(1);
        CHECK(r.game->wayLever() == w.find("handle")->id && !r.game->wayOnto());
    }
}

// The lift is down there, and its lever with it: who came back at the upper end could only fall down the shaft again.
TEST(who_falls_down_a_shaft_comes_back_on_the_lift_that_left_him) {
    for (const bool aboard : {true, false}) {
        Rig r({{{270, -400, 0}, {900, 400, 600}}});
        const auto was = r.assets.shapes;
        r.assets.shapes = [was](const std::string& name) { return name == "test/lift" ? makeShape(boxes({{{-60, -60, -10}, {60, 60, 0}}})) : was(name); };
        CHECK(r.start(entity("lift", "idMover", at(200, 0, 10) + "clipModelInfo = { clipModelName = \"test/lift\"; }") +
                      entity("handle", "idInfo", at(200, 50, 60) + (aboard ? "bindInfo = { bindParent = \"lift\"; }" : ""))));
        World& w = r.game->world();
        w.passages().push_back({{200, 0, 10}, {200, 0, 610}, 110, w.find("handle")->id, false});
        r.game->placePlayer({500, 0, 601}, 0);
        r.run(6);
        r.game->placePlayer({215, 20, 12}, 0);
        w.damage(w.player(), 1e6f, kNoEntity);
        r.run(8);
        const Vec3 p = r.game->playerFeet();
        CHECK(r.game->playerAlive() && (aboard ? std::fabs(p.x - 200) < 20 && std::fabs(p.z - 10) < 5 : p.z > 590));
    }
}

// Upon the rail of a lift under way, and from there down beside it.
TEST(who_stood_on_a_part_of_a_lift_comes_back_on_its_floor) {
    Rig r;
    const auto was = r.assets.shapes;
    r.assets.shapes = [was](const std::string& name) {
        return name == "test/lift" ? makeShape(boxes({{{-60, -60, -10}, {60, 60, 0}}})) : name == "test/rail" ? makeShape(boxes({{{-20, -20, -10}, {20, 20, 0}}})) : was(name);
    };
    r.assets.script = "void main() { sys.wait( 1 ); $lift.setParmsForTime( 3, 0, 0 ); $lift.move( DIR_DOWN, 890 ); }";
    CHECK(r.start(entity("world", "idWorldspawn", "") + entity("lift", "idMover", at(200, 0, 900) + "clipModelInfo = { clipModelName = \"test/lift\"; }") +
                  entity("rail", "idMover", at(100, 0, 940) + "clipModelInfo = { clipModelName = \"test/rail\"; } bindInfo = { bindParent = \"lift\"; }")));
    World& w = r.game->world();
    r.game->placePlayer({100, 0, 941}, 0);
    r.run(2);
    CHECK(r.game->playerFeet().z < 800 && r.game->playerFeet().z > 400);
    r.game->placePlayer({-200, 0, 1}, 0);
    w.setHidden(w.find("rail")->id, true);
    r.run(2.5);
    w.damage(w.player(), 1e6f, kNoEntity);
    r.run(8);
    const Vec3 p = r.game->playerFeet();
    CHECK(r.game->playerAlive() && std::fabs(p.x - 200) < 20 && std::fabs(p.z - 10) < 6);
}
