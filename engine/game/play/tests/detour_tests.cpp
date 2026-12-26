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
    bool goal(Game&, Vec3& to) override { return to = kGoal, true; }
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
