// Tests of mutants: how they get over things, into a level and at the player, and of bodies that fall. All made up:
// a skeleton with the names of the game's own, clips that only move its root, and decls with the fields that count.
#include <cstring>
#include <random>

#include "engine/game/play/part.h"
#include "engine/game/play/bandit_moves.h"
#include "engine/game/play/ragdoll.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/anim_web.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

struct Bytes {
    std::vector<uint8_t> b;
    void u8(uint32_t v) { b.push_back(uint8_t(v)); }
    void be16(uint32_t v) { u8(v >> 8), u8(v); }
    void be32(uint32_t v) { be16(v >> 16), be16(v & 0xffff); }
    void f32(float v) {
        uint32_t u;
        std::memcpy(&u, &v, 4);
        be32(u);
    }
    void align() {
        while (b.size() % 16) u8(0);
    }
    void put16(size_t at, uint32_t v) { b[at] = uint8_t(v >> 8), b[at + 1] = uint8_t(v); }
};

// A clip of up to 60 frames whose root, or another of the first joints, is at `path(0..1)`; everything else stays as it is bound.
std::shared_ptr<const AnimClip> clipOf(const std::string& name, int frames, const std::function<Vec3(float)>& path, int joint = 0) {
    Bytes d;
    d.b.resize(144);
    d.put16(8, uint32_t(frames)), d.put16(10, 30), d.put16(12, 1);
    const size_t masks = d.b.size();
    for (uint32_t m : {0u, 0u, 0u, 0u, 0u, 1u << joint}) d.u8(m);  // constant and animated rotation, scale and translation
    for (size_t i = 0; i < 3; ++i) d.put16(18 + 2 * i, uint32_t(masks + i)), d.put16(34 + 2 * i, uint32_t(masks + 3 + i));
    d.put16(24, uint32_t(masks + 3)), d.put16(40, uint32_t(masks + 6));
    d.align();
    for (size_t f : {26u, 28u, 30u, 32u}) d.put16(f, uint32_t(d.b.size()));
    Bytes ends;
    const Vec3 end = path(1);
    for (float f : {0.f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f, end.x, end.y, end.z, 0.f}) ends.f32(f);
    std::copy(ends.b.begin(), ends.b.end(), d.b.begin() + 48);
    d.put16(14, uint32_t(d.b.size()));
    for (int f = 0; f < frames; ++f) d.u8(0);
    if (d.b.size() % 2) d.u8(0);
    const size_t table = d.b.size();
    d.put16(16, uint32_t(table));
    d.be16(0), d.be16(0);
    d.align();
    const size_t base = d.b.size();
    d.put16(table, uint32_t(base / 16)), d.put16(4, uint32_t(base));
    for (int i = 0; i < 17; ++i) d.be16(0);
    d.be16(0), d.be16(uint32_t(frames));
    for (char c : std::string("_FRAMESET_")) d.u8(uint8_t(c));
    const auto offset = [&](size_t field) { d.put16(base + field, uint32_t(d.b.size() - base)); };
    const auto vec = [&](Vec3 v) { d.f32(v.x), d.f32(v.y), d.f32(v.z); };
    offset(0), offset(2), offset(4);
    vec(path(0));
    d.align();
    offset(6), offset(8), offset(10), offset(12);
    for (int f = 1; f < frames; ++f) vec(path(float(f) / float(frames - 1)));
    d.align();
    offset(14), offset(16), offset(18), offset(20);
    for (int i = 0; i < (frames + 7) / 8; ++i) {
        uint32_t bits = 0;
        for (int k = 0; k < 8; ++k)
            if (i * 8 + k > 0 && i * 8 + k < frames) bits |= 0x80u >> k;
        d.u8(bits);
    }
    d.align();
    d.put16(base + 32, uint32_t(d.b.size() - base));
    d.put16(table + 2, uint32_t(d.b.size() / 16));
    d.put16(2, uint32_t(d.b.size()));
    Bytes f;
    f.be32(0x1636414d), f.be32(0), f.be32(0xffffffff);
    f.u8(uint32_t(name.size())), f.u8(0), f.u8(0), f.u8(0);
    for (char c : name) f.u8(uint8_t(c));
    for (int i = 0; i < 12; ++i) f.be16(0);
    f.be32(uint32_t(d.b.size()));
    f.b.insert(f.b.end(), d.b.begin(), d.b.end());
    f.be16(0);
    auto clip = std::make_shared<AnimClip>();
    std::string error;
    CHECK(clip->parse(f.b, error));
    if (!error.empty()) std::printf("%s\n", error.c_str());
    return clip;
}

// Stands upright, looks along +x, arms down.
Skeleton person() {
    Skeleton s;
    const auto joint = [&](const char* name, int parent, Vec3 at) {
        s.names.push_back(name), s.parents.push_back(parent);
        s.bind.push_back({{}, at, {1, 1, 1}});
        return int(s.names.size()) - 1;
    };
    const int hips = joint("hips", joint("origin", -1, {}), {0, 0, 45});
    const int chest = joint("spine2", joint("spine", hips, {0, 0, 7}), {0, 0, 7}), neck = joint("neck", chest, {0, 0, 9});
    joint("head", neck, {1, 0, 5});
    for (int side : {1, -1}) {
        const std::string n = side > 0 ? "left" : "right";
        const auto hang = [&](const std::string& what, int parent, Vec3 at) { return joint((n + what).c_str(), parent, at); };
        hang("hand", hang("forearm", hang("arm", chest, {0, 8.f * float(side), 7}), {0, 2.f * float(side), -11}), {2, 0, -10});
        hang("foot", hang("leg", hang("upleg", hips, {0, 5.f * float(side), -1}), {1, 0, -21}), {-1, 0, -20});
    }
    std::vector<JointMatrix> m;
    modelMatrices(s, s.bind, m);
    for (const JointMatrix& j : m) s.inverseBind.push_back(toMatrix(RigidTransform{{}, transformPoint(j, {}) * -1.0f}));
    return s;
}

std::string node(const std::string& name, const std::string& clip, const std::string& edges = "") {
    return "node \"" + name + "\" { blendTrees { tree { anims { alias {\nname \"" + clip + "\"\nwrap WRAP_CLAMP\n} } } } edges { " + edges + " } }\n";
}
std::string edge(const std::string& state, const std::string& web) { return "edge {\ntoState \"" + state + "\"\ntoSubWeb \"" + web + "\"\n} "; }

constexpr const char* kWeb =
    "ai/mutant_test/club/combined";
std::string webText() {
    return "{ subWebs { subWeb \"club_override\" {\n" + node("climbrail128", "over/up") + node("jumpdown", "over/down", edge("land_a", "club_override") + edge("land_b", "club_override") + edge("run", "club_combat")) +
           node("land_a", "over/land") + node("land_b", "over/land") + node("crawlpipe64", "over/through") + node("round", "over/up", edge("round", "club_override")) + "} subWeb \"club_combat\" { " + node("run", "club/combat/runforward") + "} } }";
}

struct MutantRig : Rig {
    std::map<std::string, std::shared_ptr<const AnimClip>> clips;
    std::shared_ptr<CharacterModel> body = std::make_shared<CharacterModel>();

    explicit MutantRig(std::vector<rig::Box> level = {}) : Rig(std::move(level)) {
        files["weapon/weapon/club"] = "{ edit = { initialAmmoDecl = \"ammo/c\"; animPrefix = \"club\"; } }";
        files["aibehavior/mutant"] =
            "{ edit = { rolePreferenceOrder = { num = 1; item[0] = \"ROLE_CHARGE\"; } closeMeleeDist = 90; leapAttackChance = 100; minLeapAttackDistance = 200; maxLeapAttackDistance = 320;"
            " minLeapAttackInterval = 100; maxLeapAttackInterval = 100; leapAttackTargetExtrapolate = 0.5; minCloseMeleeInterval = 500; maxCloseMeleeInterval = 500;"
            " rageBehaviors = { tauntRageAfterHitEnemyChance = 100; } dodging = { gunfireForwardDiveChance = 100; } } }";
        files["damage/damage/weaker"] = "{ edit = { maxDamage = 3; knockBack = 3000; } }";
        body->def = "mutants/test.md6";
        body->model.def.name = body->def;
        body->model.skeleton = person();
        assets.models[body->def] = body;
        assets.models["bandits/test.md6"] = body;
        assets.anims = [this](const Md6Def&, const std::string& alias, size_t) {
            const auto it = clips.find(alias);
            return it == clips.end() ? nullptr : it->second;
        };
        const auto still = [](float) { return Vec3{}; };
        clip("club/combat/idle", 30, still), clip("club/relaxed/idle", 30, still);
        clip("club/combat/runforward", 21, [](float t) { return Vec3{360 * t, 0, 0}; });
        DeclLibrary& d = *assets.decls;
        files[std::string("animweb/") + kWeb] = webText();
        assets.moves[kWeb] = std::make_shared<MoveTable>(AnimWeb(*d.find("animweb", kWeb)), kWeb);
    }
    void clip(const std::string& alias, int frames, const std::function<Vec3(float)>& path) { clips[alias] = clipOf("test/" + alias, frames, path); }
    void events(const std::string& alias, std::vector<AnimEvent> list) { body->model.def.events.push_back({"test/" + alias, std::move(list)}); }
    std::string clubman(int x, const std::string& more) const {
        return entity("man", "idAI2", at(x, 0, 0) + facing(-1, 0) + carries("weapon/club") + "maxHealth = 100; health = 100; renderModelInfo = { model = \"bandits/test.md6\"; }\n" +
                                          "aiEditable = { behaviors = { decl = \"bandit\"; } " + more + " }\n");
    }
    // As if the mission sent them.
    void send(const std::string& name) {
        const EntityId id = game->world().find(name)->id;
        game->world().setHidden(id, true);
        run(1 / 60.0);
        game->world().setHidden(id, false);
        run(1 / 60.0);
    }
    std::string mutant(const std::string& name, Vec3 p, const std::string& more, int fx = -1) const {
        return entity(name, "idAI2",
                      at(int(p.x), int(p.y), int(p.z)) + facing(fx, 0) + carries("weapon/club") + "health = 50; factionType = \"FACTIONTYPE_MUTANT\";\n" +
                          "renderModelInfo = { model = \"mutants/test.md6\"; }\naiConstants = { animation = { animWebs = { animWebs[0] = \"" + kWeb + "\"; } } movement = { moveSpeed = { maxRange = 260; } } }\n" +
                          "aiEditable = { behaviors = { decl = \"mutant\"; } " + more + " }\n");
    }
};

const std::string kAware = "spawnSettings = { initialState = \"AIOVERRIDE_FORCE_AWARENESS_OF_PLAYER\"; }";

// Two floors, x < 0 and x > 0, the second 128 higher. Only an animated move leads up.
void twoFloors(Rig& r, const std::string& move) {
    AasFile f;
    f.settings.bounds.min = {-24, -24, 0}, f.settings.bounds.max = {24, 24, 96};
    f.settings.maxStepHeight = 18, f.settings.groundSpeed = 250, f.settings.gravity = 1066, f.settings.maxFallHeight = 900;
    f.planes = {{}, {1, 0, 0, 0}};
    f.vertices = {{-1000, -500, 0}, {-1000, 500, 0}, {-24, 500, 0}, {-24, -500, 0}, {24, -500, 128}, {24, 500, 128}, {1000, 500, 128}, {1000, -500, 128}};
    f.edges.resize(1);
    f.edgeRefs.push_back(0);
    for (uint32_t i = 0; i < 8; ++i) {
        AasEdge e;
        e.v[0] = i, e.v[1] = i % 4 == 3 ? i - 3 : i + 1, e.flags = 1;
        f.edges.push_back(e), f.edgeRefs.push_back(int32_t(i + 1));
    }
    f.areas.resize(3);
    for (uint32_t a = 1; a < 3; ++a) f.areas[a].contents = 8, f.areas[a].flags = 2, f.areas[a].firstEdge = a * 4 - 3, f.areas[a].numEdges = 4;
    f.nodes.resize(2);
    f.nodes[1].plane = 1, f.nodes[1].child[0] = -2, f.nodes[1].child[1] = -1;
    f.traversals.resize(2);  // the first one of a file does not count
    f.traversals[1].start = {-40, 100, 0}, f.traversals[1].end = {60, 100, 128};
    f.traversals[1].animation = move, f.traversals[1].from = 1, f.traversals[1].to = 2;
    AasReach up;
    up.type = 0x2020000, up.time = 30, up.from = 1, up.to = 2, up.start = f.traversals[1].start, up.end = f.traversals[1].end;
    f.reaches.push_back(up);
    std::string error;
    CHECK(r.assets.nav.build(f, error));
    if (!error.empty()) std::printf("%s\n", error.c_str());
}

float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

}  // namespace

// One aims for where he is, also where the mission has him squat or lie.
TEST(who_squats_in_a_scene_is_aimed_at_where_he_is) {
    MutantRig r;
    HitBox trunk;
    trunk.joint = int(std::find(r.body->model.skeleton.names.begin(), r.body->model.skeleton.names.end(), "hips") - r.body->model.skeleton.names.begin());
    trunk.box = {{-8, -8, -8}, {8, 8, 8}}, trunk.damageGroup = "torso_low";
    r.body->hitBoxes.push_back(trunk);
    r.clip("set/squats", 30, [](float) { return Vec3{}; });
    const std::string told = "actionScript = { num = 2; item[0] = { eventName = \"action_SetScriptAbort\"; parms = { num = 2; item[0] = { type = 1; intVal = 0; } item[1] = { type = 1; intVal = 0; } } }"
                             " item[1] = { eventName = \"action_LoopAnim\"; parms = { num = 2; item[0] = { type = 1; strVal = \"web/body/set/squats\"; } item[1] = { type = 1; intVal = -1; } } } }";
    CHECK(r.start(r.mutant("digs", {600, 0, 0}, "spawnSettings = { " + told + " }") + r.mutant("stands", {600, 400, 0}, "")));
    r.run(0.5);
    CHECK(r.bandit("digs").ordered());
    const Vec3 at = r.bandit("digs").chest(), other = r.bandit("stands").chest();
    CHECK(std::fabs(at.z - r.bandit("digs").feet().z - 45) < 1 && std::fabs(at.x - 600) < 2);
    CHECK(other.z - r.bandit("stands").feet().z > 50);
    BodyHit hit;
    CHECK(r.bandit("digs").hitBy(r.game->playerEye(), at + (at - r.game->playerEye()), hit));
}

// Without any list of his own: the place he is put to says what he does there, and only that one.
TEST(who_is_put_to_a_place_does_what_is_done_there) {
    MutantRig r;
    HitBox trunk;
    trunk.joint = int(std::find(r.body->model.skeleton.names.begin(), r.body->model.skeleton.names.end(), "hips") - r.body->model.skeleton.names.begin());
    trunk.box = {{-8, -8, -8}, {8, 8, 8}}, trunk.damageGroup = "torso_low";
    r.body->hitBoxes.push_back(trunk);
    r.clip("set/squats", 30, [](float) { return Vec3{}; });
    const auto place = [](const char* name, Vec3 where, const char* node) {
        return entity(name, "idActionNode", at(where.x, where.y, where.z) + "anims = { num = 2; item[0] = { animWebNode = \"" + node + "\"; } item[1] = { animWebNode = \"web/body/set/other\"; } }");
    };
    const auto put = [](const char* to) { return "} " + target(to) + "rest = { "; };
    CHECK(r.start(r.mutant("digs", {600, 0, 0}, put("here"), 1) + r.mutant("far", {600, 400, 0}, put("there"), 1) + r.mutant("lost", {600, 800, 0}, put("nowhere"), 1) +
                  place("here", {600, 10, 0}, "web/body/set:squats") + place("there", {900, 400, 0}, "web/body/set/squats") + place("nowhere", {600, 800, 0}, "web/body/set/unknown")));
    r.run(0.5);
    const auto height = [&](const char* who) { return r.bandit(who).chest().z - r.bandit(who).feet().z; };
    CHECK(std::fabs(height("digs") - 45) < 1 && !r.bandit("digs").ordered());
    CHECK(height("far") > 50 && height("lost") > 50);
}

// A shot meets the same whether every step is drawn, as in the app, or none, or somebody asks in the middle of one.
TEST(where_a_body_is_does_not_depend_on_who_looks) {
    std::vector<Vec3> places[3];
    for (int way = 0; way < 3; ++way) {
        MutantRig r;
        HitBox head;
        head.joint = 7, head.box = {{-8, -8, -8}, {8, 8, 8}}, head.damageGroup = "head";
        r.body->hitBoxes.push_back(head);
        r.body->mesh = 1;
        // Each clip has the head elsewhere, so that much of the time it is on its way from one to the other.
        CHECK(r.body->model.skeleton.size() > 7);
        float side = -30;
        for (const char* name : {"club/combat/idle", "club/relaxed/idle", "club/combat/meleeforward", "club/combat/pain/twitch/front/a"})
            side += 20, r.clips[name] = clipOf(std::string("test/") + name, 30, [side](float t) { return Vec3{0, side, 5 * t}; }, head.joint);
        CHECK(r.start(r.mutant("m", {900, 300, 0}, "")));
        Bandit& b = r.bandit("m");
        DynamicFrame frame;
        for (int i = 0; i < 600; ++i) {
            if (way == 2) b.head();
            r.run(1 / 60.0);
            if (way > 0) r.game->draw(frame);
            if (i % 13 == 12) places[way].push_back(b.head());
            if (i % 120 == 60) r.game->strikeBody(b, nullptr, 1, b.chest(), {1, 0, 0}, r.game->world().player(), kHarmHealth);
        }
    }
    float moved = 0;
    for (size_t i = 0; i < places[0].size(); ++i) {
        CHECK(length(places[0][i] - places[1][i]) == 0 && length(places[0][i] - places[2][i]) == 0);
        moved = std::max(moved, length(places[0][i] - places[0][0]));
    }
    CHECK(moved > 50);
}

TEST(moves_come_from_the_web_and_belong_to_a_weapon) {
    MutantRig r;
    const MoveTable& t = *r.assets.moves[kWeb];
    CHECK(t.size() == 6);
    const int rail = t.find("ai/mutant_test/body/$weaponoverride/climbrail128", "club");
    CHECK(rail >= 0 && t.move(rail).clip == "over/up");
    CHECK(t.find("ai/mutant_test/body/club_override/ClimbRail128", "Club") == rail);
    CHECK(t.find("ANIMOVERRIDE_ENTRANCE_CLIMB_RAIL_128", "club") == rail);
    CHECK(t.find("ANIMOVERRIDE_ENTRANCE_CRAWL_PIPE_64", "club") >= 0);
    // Moves of others.
    CHECK(t.find("ai/mutant_test/body/dual_override/climbrail128", "club") == -1);
    CHECK(t.find("ai/mutant_test/body/dual_override/climbrail128", "club", true) == rail);
    CHECK(t.find("ai/sentrybot/body/$weaponoverride/climbrail128", "club") == -1);
    CHECK(t.find("ai/mutant_test/body/$weaponoverride/climbrail128", "dual") == -1 && t.find("ai/mutant_test/body/$weaponoverride/climbrail128", "") == -1);
    CHECK(t.find("", "club") == -1 && t.find("climbrail128", "club") == -1 && t.find("/", "club") == -1);
    // One of the landings follows, but not what is no move; and one that leads to itself comes to an end.
    std::mt19937 rng(1);
    CHECK((t.chain(t.find("ai/mutant_test/body/$weaponoverride/jumpdown", "club"), rng) == std::vector<std::string>{"over/down", "over/land"}));
    CHECK(t.chain(t.find("ai/mutant_test/body/$weaponoverride/round", "club"), rng).size() == 1);
    CHECK(t.chain(-1, rng).empty() && t.chain(100, rng).empty());
}

TEST(paths_use_only_the_moves_one_has) {
    Rig r;
    twoFloors(r, "x");
    const NavMesh& nav = r.assets.nav;
    NavScratch scratch;
    NavPath path;
    NavOptions o;
    const Vec3 from{-500, 0, 0}, to{500, 0, 128};
    CHECK(!nav.findPath(from, to, o, scratch, path));
    o.moves = kNavAllMoves;
    CHECK(nav.findPath(from, to, o, scratch, path));
    std::vector<int> mine(nav.traversals().size(), 0);
    o.traversals = &mine;
    CHECK(nav.findPath(from, to, o, scratch, path));
    mine[1] = -1;
    CHECK(!nav.findPath(from, to, o, scratch, path));
    mine.clear();
    CHECK(!nav.findPath(from, to, o, scratch, path));
}

TEST(a_mutant_climbs_to_the_player) {
    MutantRig r({{{0, -600, 0}, {1200, 600, 128}}});
    twoFloors(r, "ai/mutant_test/body/$weaponoverride/climbrail128");
    // The clip goes a little less far than the way does here, and is bent to fit.
    r.clip("over/up", 40, [](float t) { return Vec3{t < 0.5f ? 0 : 160 * (t - 0.5f), 0, 124 * std::min(1.0f, 2 * t)}; });
    CHECK(r.start(r.mutant("m", {-400, 0, 0}, kAware, 1)));
    r.game->placePlayer({600, 0, 130}, kPi);
    Bandit& m = r.bandit("m");
    bool climbed = false;
    float highest = 0;
    for (int i = 0; i < 60 * 8 && length(m.feet() - r.game->playerFeet()) > 110; ++i) {
        r.run(1 / 60.0);
        climbed |= m.state() == Bandit::State::Traverse;
        highest = std::max(highest, m.feet().z);
        if (m.state() == Bandit::State::Traverse) CHECK(m.feet().x > -80 && m.feet().x < 80 && std::fabs(m.feet().y - 100) < 40);
    }
    CHECK(climbed && r.logged("traverse m climbrail128") == 1);
    CHECK(length(m.feet() - r.game->playerFeet()) < 111);
    CHECK_NEAR(highest, 128, 4);
}

TEST(a_mutant_without_the_move_stays_below) {
    MutantRig r({{{0, -600, 0}, {1200, 600, 128}}});
    twoFloors(r, "ai/mutant_test/body/dual_override/climbrail128");
    r.clip("over/up", 40, [](float t) { return Vec3{80 * t, 0, 124 * t}; });
    CHECK(r.start(r.mutant("m", {-400, 0, 0}, kAware, 1)));
    r.game->placePlayer({600, 0, 130}, kPi);
    r.run(5);
    CHECK(r.logged("traverse") == 0 && r.bandit("m").feet().z < 10);
}

// Some come out of their hole into another one, beside the floor they know.
TEST(a_mutant_gets_out_of_a_hole_when_nobody_looks) {
    for (const bool looks : {false, true}) {
        std::vector<rig::Box> level{{{-1290, -80, 0}, {-1280, 80, 300}}, {{-1130, -80, 0}, {-1120, 80, 300}}, {{-1290, -90, 0}, {-1120, -80, 300}}, {{-1290, 80, 0}, {-1120, 90, 300}}};
        if (!looks) level.push_back({{-820, -400, 0}, {-800, 400, 300}});
        MutantRig r(level);
        twoFloors(r, "x");
        CHECK(r.start(r.mutant("m", {-1200, 0, 0}, kAware, 1)));
        r.game->placePlayer({-300, 0, 0}, kPi);
        const Bandit& m = r.bandit("m");
        r.run(3);
        CHECK(m.feet().x < -1130);
        r.run(5);
        CHECK(looks ? m.feet().x < -1130 : m.feet().x > -1040);
        CHECK(looks || m.fighting());
    }
}

TEST(entrances_lead_through_walls_and_onto_the_floor) {
    MutantRig r({{{-600, -300, 0}, {-560, 300, 400}}});
    r.clip("over/through", 40, [](float t) { return Vec3{200 * t, 0, -92 * t}; });
    CHECK(r.start(r.mutant("m", {-700, 0, 100}, "spawnSettings = { initialState = \"AIOVERRIDE_PLAY_ENTRANCE_ANIMATION\"; entranceAnim = \"ANIMOVERRIDE_ENTRANCE_CRAWL_PIPE_64\"; }", 1) +
                  r.mutant("odd", {-700, 200, 0}, "spawnSettings = { initialState = \"AIOVERRIDE_PLAY_ENTRANCE_ANIMATION\"; entranceAnim = \"ANIMOVERRIDE_ENTRANCE_NOBODY_HAS\"; }", 1)));
    r.send("m"), r.send("odd");
    Bandit& m = r.bandit("m");
    CHECK(m.state() == Bandit::State::Enter);
    CHECK(r.bandit("odd").state() == Bandit::State::Chase);
    r.run(0.6);
    CHECK(m.state() == Bandit::State::Enter && m.feet().z > 20 && m.feet().z < 90 && m.feet().x > -660);
    r.run(0.9);
    CHECK(m.state() != Bandit::State::Enter && m.feet().x > -560);
    CHECK_NEAR(m.feet().z, 0, 2);
}

// He falls while they are on their way in. Put back to where they were sent from they could never get in again.
TEST(who_is_coming_in_as_the_player_falls_gets_in) {
    for (const bool gate : {false, true}) {
        MutantRig r({{{-600, -900, 0}, {-560, 900, 400}}});
        r.clip("over/through", 40, [](float t) { return Vec3{200 * t, 0, 0}; });
        r.clip("over/up", 40, [](float t) { return Vec3{200 * t, 0, 0}; });
        CHECK(r.start(entity("way", "idInfoTraversal", at(-700, 0, 0) + "traversalAnim = \"ai/mutant_test/body/$weaponoverride/climbrail128\"; classB = true;\n") +
                      r.mutant("m", {-710, 0, 0}, gate ? "movement = { useTraversalClassB = true; } spawnSettings = { initialState = \"AIOVERRIDE_FORCE_MOVE_TO_TRAVERSAL\"; }"
                                                       : "spawnSettings = { initialState = \"AIOVERRIDE_PLAY_ENTRANCE_ANIMATION\"; entranceAnim = \"ANIMOVERRIDE_ENTRANCE_CRAWL_PIPE_64\"; }", 1)));
        r.send("m");
        const Bandit& m = r.bandit("m");
        r.run(0.4);
        CHECK(m.state() == (gate ? Bandit::State::Traverse : Bandit::State::Enter));
        r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
        r.run(0.1);
        r.game->respawn();
        r.run(2);
        CHECK(m.feet().x > -560);
        r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
        r.run(0.1);
        r.game->respawn();
        CHECK(m.feet().x > -560);
    }
}

// The game is saved while they are on their way in: in the middle of a pipe is no way on foot.
TEST(who_is_coming_in_as_the_game_is_saved_gets_in_after_loading) {
    for (const bool gate : {false, true}) {
        const auto begin = [&](MutantRig& r) {
            r.clip("over/through", 40, [](float t) { return Vec3{200 * t, 0, 0}; });
            r.clip("over/up", 40, [](float t) { return Vec3{200 * t, 0, 0}; });
            return r.start(entity("way", "idInfoTraversal", at(-700, 0, 0) + "traversalAnim = \"ai/mutant_test/body/$weaponoverride/climbrail128\"; classB = true;\n") +
                           r.mutant("m", {-710, 0, 0}, gate ? "movement = { useTraversalClassB = true; } spawnSettings = { initialState = \"AIOVERRIDE_FORCE_MOVE_TO_TRAVERSAL\"; }"
                                                            : "spawnSettings = { initialState = \"AIOVERRIDE_PLAY_ENTRANCE_ANIMATION\"; entranceAnim = \"ANIMOVERRIDE_ENTRANCE_CRAWL_PIPE_64\"; }", 1));
        };
        MutantRig r({{{-600, -900, 0}, {-560, 900, 400}}}), s({{{-600, -900, 0}, {-560, 900, 400}}});
        CHECK(begin(r) && begin(s));
        r.send("m");
        r.run(0.4);
        const Bandit::State on = gate ? Bandit::State::Traverse : Bandit::State::Enter;
        CHECK(r.bandit("m").state() == on);
        BanditMemory kept = r.bandit("m").memory();
        StateIo out;
        kept.io(out, 3);
        StateIo in(out.bytes());
        BanditMemory read;
        read.io(in, 3);
        CHECK(!in.failed() && !in.left());
        s.game->world().setHidden(s.bandit("m").entity(), false);
        s.bandit("m").recall(*s.game, read, true);
        CHECK(s.bandit("m").state() == on);
        s.run(2);
        CHECK(s.bandit("m").feet().x > -560 && s.bandit("m").fighting());
        // What a damaged save may say.
        read.clips = {"no/such"};
        s.bandit("m").recall(*s.game, read, true);
        s.run(0.1);
        CHECK(s.bandit("m").feet().x > -560);
        // From before the ways were kept.
        StateIo old;
        kept.io(old, 1);
        StateIo older(old.bytes());
        read.io(older, 1);
        CHECK(!older.failed() && !older.left() && !read.told);
        StateIo second;
        kept.io(second, 2);
        StateIo again(second.bytes());
        read.io(again, 2);
        CHECK(!again.failed() && !again.left() && read.told && read.on == kept.on && read.clips == kept.clips);
    }
}

// A gate that he has yet to walk to: he is shut in but for that.
TEST(who_is_told_how_to_come_in_still_knows_after_loading) {
    for (const bool old : {false, true}) {
        MutantRig r({{{-600, -900, 0}, {-560, 900, 400}}}), s({{{-600, -900, 0}, {-560, 900, 400}}});
        for (MutantRig* m : {&r, &s}) {
            m->clip("over/up", 40, [](float t) { return Vec3{200 * t, 0, 0}; });
            CHECK(m->start(entity("way", "idInfoTraversal", at(-700, 0, 0) + "traversalAnim = \"ai/mutant_test/body/$weaponoverride/climbrail128\"; classB = true;\n") +
                           m->mutant("m", {-1000, 0, 0}, "movement = { useTraversalClassB = true; } spawnSettings = { initialState = \"AIOVERRIDE_FORCE_MOVE_TO_TRAVERSAL\"; }", 1)));
        }
        r.send("m");
        r.run(0.2);
        BanditMemory kept = r.bandit("m").memory();
        CHECK(kept.on == BanditMemory::On::ToGate);
        if (old) kept.on = BanditMemory::On::Floor, kept.told = false;
        s.game->world().setHidden(s.bandit("m").entity(), false);
        s.bandit("m").recall(*s.game, kept, true);
        s.run(8);
        CHECK(old || s.bandit("m").feet().x > -560);
    }
}

TEST(who_is_in_the_air_as_the_game_is_saved_comes_down_after_loading) {
    MutantRig r, s;
    BanditMemory kept;
    for (MutantRig* m : {&r, &s}) {
        for (const char* weapon : {"", "claws/", "dual/", "melee/"}) {
            m->clip(std::string(weapon) + "combat/drop_cycle", 10, [](float) { return Vec3{}; });
            m->clip(std::string(weapon) + "combat/drop_toground", 20, [](float t) { return Vec3{0, 0, -280 * t}; });
        }
        CHECK(m->start(m->mutant("m", {-300, 0, 0}, "", 1)));
    }
    r.send("m");
    CHECK(r.bandit("m").dropFrom(*r.game, {-300, 0, 1500}));
    r.run(1);
    kept = r.bandit("m").memory();
    CHECK(r.bandit("m").dropping() && kept.on == BanditMemory::On::Drop && kept.from.z < 1450 && kept.from.z > 100);
    s.bandit("m").recall(*s.game, kept, true);
    CHECK(s.bandit("m").dropping() && s.bandit("m").feet().z > 100);
    s.run(6);
    CHECK(!s.bandit("m").dropping() && s.bandit("m").fighting());
    CHECK_NEAR(s.bandit("m").feet().z, 0, 2);
}

TEST(an_entrance_ends_on_the_floor_of_the_paths_and_not_below_it) {
    MutantRig r({{{0, -600, 120}, {1200, 600, 128}}});  // a walkway above the ground
    twoFloors(r, "none");
    r.clip("over/through", 40, [](float t) { return Vec3{200 * t, 0, -100 * t}; });
    CHECK(r.start(r.mutant("m", {200, 0, 160}, "spawnSettings = { initialState = \"AIOVERRIDE_PLAY_ENTRANCE_ANIMATION\"; entranceAnim = \"ANIMOVERRIDE_ENTRANCE_CRAWL_PIPE_64\"; }", 1)));
    r.game->placePlayer({900, 0, 130}, kPi);
    r.send("m");
    CHECK(r.bandit("m").state() == Bandit::State::Enter);
    r.run(1.6);
    CHECK(r.bandit("m").state() != Bandit::State::Enter);
    CHECK_NEAR(r.bandit("m").feet().z, 128, 3);
}

TEST(the_script_he_comes_with_can_begin_with_the_way_in) {
    MutantRig r({{{-600, -300, 0}, {-560, 300, 400}}});
    r.clip("over/through", 40, [](float t) { return Vec3{200 * t, 0, -92 * t}; });
    const auto orders = [](const char* first) {
        return std::string("spawnSettings = { actionScript = { item[0] = { eventName = \"action_SetAlertCycle\"; parms = { item[0] = { intVal = 3; } } } item[1] = { eventName = \"") + first +
               "\"; parms = { item[0] = { strVal = \"ANIMOVERRIDE_ENTRANCE_CRAWL_PIPE_64\"; } } } } }";
    };
    CHECK(r.start(r.mutant("m", {-700, 0, 100}, orders("action_WaitForAnim"), 1) + r.mutant("odd", {-700, 200, 0}, orders("action_Trigger"), 1)));
    r.send("m"), r.send("odd");
    CHECK(r.bandit("m").state() == Bandit::State::Enter && r.bandit("odd").state() != Bandit::State::Enter);
    r.run(1.5);
    CHECK(r.bandit("m").state() == Bandit::State::Chase && r.bandit("m").feet().x > -560);
}

// Over a rail or down a rope by order: from the middle of that no order leads on.
TEST(a_leap_by_order_is_made_after_loading) {
    for (const bool kept : {true, false}) {
        MutantRig r({{{-600, -900, 0}, {-560, 900, 400}}}), s({{{-600, -900, 0}, {-560, 900, 400}}});
        const std::string orders = "spawnSettings = { actionScript = { item[0] = { eventName = \"action_SetScriptAbort\"; parms = { item[0] = { intVal = 0; } } } "
                                   "item[1] = { eventName = \"action_WaitForAnim\"; parms = { item[0] = { strVal = \"web/over/rail\"; } } } "
                                   "item[2] = { eventName = \"action_Trigger\"; parms = { item[0] = { strVal = \"gate\"; } } } "
                                   "item[3] = { eventName = \"action_Wait\"; parms = { item[0] = { intVal = -1; } } } } }";
        for (MutantRig* m : {&r, &s}) {
            m->clip("over/rail", 60, [](float t) { return Vec3{200 * t, 0, 0}; });
            CHECK(m->start(entity("gate", "idTarget_Print", "") + m->mutant("m", {-700, 0, 0}, orders, 1)));
        }
        r.run(1);
        CHECK(r.bandit("m").state() == Bandit::State::Traverse && r.bandit("m").ordered());
        const Vec3 middle = r.bandit("m").feet();
        CHECK(middle.x > -660 && middle.x < -540);
        s.game->world().get(s.bandit("m").entity())->origin = middle;
        for (const char* name : {"fighters", "orders"}) {
            StateIo out;
            r.game->part(name)->state(out);
            StateIo in(out.bytes());
            if (kept || name != std::string("fighters")) s.game->part(name)->state(in);
            CHECK(!in.failed());
        }
        for (const char* name : {"fighters", "orders"}) s.game->part(name)->begin(*s.game);
        CHECK((s.bandit("m").state() == Bandit::State::Traverse) == kept);
        if (!kept) continue;
        s.run(1);
        CHECK(s.bandit("m").state() == Bandit::State::Traverse);
        s.run(1.5);
        CHECK(s.bandit("m").state() != Bandit::State::Traverse && s.bandit("m").feet().x > -510 && s.bandit("m").ordered());
    }
}

TEST(a_mutant_comes_in_by_the_traversal_it_is_told) {
    MutantRig r({{{-300, -600, 0}, {-260, 600, 60}}});
    r.clip("over/up", 40, [](float t) { return Vec3{120 * t, 0, 80 * std::sin(kPi * t)}; });
    const std::string way = at(-340, 0, 0) + "traversalAnim = \"ai/mutant_test/body/$weaponoverride/climbrail128\"; classB = true;\n" + target("end");
    CHECK(r.start(entity("way", "idInfoTraversal", way) + entity("end", "idInfo", at(-200, 0, 0)) + entity("other", "idInfoTraversal", at(-700, 0, 0) + "traversalAnim = \"ai/mutant_test/body/$weaponoverride/climbrail128\"; classA = true;\n") +
                  r.mutant("m", {-600, 100, 0}, "movement = { useTraversalClassB = true; } spawnSettings = { initialState = \"AIOVERRIDE_FORCE_MOVE_TO_TRAVERSAL\"; }", 1)));
    r.send("m");
    r.run(3.5);
    CHECK(r.logged("traverse m climbrail128 of way") == 1);
    CHECK(r.bandit("m").feet().x > -210);
}

TEST(a_move_that_goes_too_far_down_ends_on_the_ground) {
    MutantRig r({{{-800, -600, 0}, {-300, 600, 100}}});
    r.clip("over/up", 40, [](float t) { return Vec3{140 * t, 0, -140 * t}; });
    CHECK(r.start(entity("way", "idInfoTraversal", at(-340, 0, 100) + "traversalAnim = \"ai/mutant_test/body/$weaponoverride/climbrail128\"; classB = true;\n") +
                  r.mutant("m", {-600, 100, 100}, "movement = { useTraversalClassB = true; } spawnSettings = { initialState = \"AIOVERRIDE_FORCE_MOVE_TO_TRAVERSAL\"; }", 1)));
    r.send("m");
    r.run(5);
    CHECK(r.logged("traverse m climbrail128 of way") == 1 && !r.bandit("m").dead());
    CHECK_NEAR(r.bandit("m").feet().z, 0, 3);
}

// The floor there is higher than the clip says: he gets up to it on the way, and is not set up onto it in one step.
TEST(a_move_that_ends_below_the_floor_rises_to_it_on_the_way) {
    MutantRig r({{{-280, -600, 0}, {400, 600, 80}}});
    r.clip("over/up", 40, [](float t) { return Vec3{160 * t, 0, 5 * t}; });
    CHECK(r.start(entity("way", "idInfoTraversal", at(-340, 0, 0) + "traversalAnim = \"ai/mutant_test/body/$weaponoverride/climbrail128\"; classB = true;\n") +
                  r.mutant("m", {-600, 100, 0}, "movement = { useTraversalClassB = true; } spawnSettings = { initialState = \"AIOVERRIDE_FORCE_MOVE_TO_TRAVERSAL\"; }", 1)));
    r.send("m");
    float most = 0, before = r.bandit("m").feet().z;
    for (int i = 0; i < 300; ++i) r.run(1.0 / 60), most = std::max(most, std::fabs(r.bandit("m").feet().z - before)), before = r.bandit("m").feet().z;
    CHECK(r.logged("traverse m climbrail128 of way") == 1);
    CHECK(before > 75 && most < 12);
}

TEST(who_falls_out_of_the_level_is_dead) {
    MutantRig r;
    CHECK(r.start(r.mutant("m", {9000, 0, 0}, kAware, 1) + r.mutant("here", {-600, 0, 0}, "", 1)));
    r.run(8);
    CHECK(r.bandit("m").dead() && !r.bandit("here").dead());
}

TEST(nobody_strikes_through_bars) {
    for (const bool bars : {true, false}) {
        MutantRig r(bars ? std::vector<rig::Box>{{{-4, -300, 0}, {4, 300, 200}, kContentsShotClip | kContentsPlayerClip}} : std::vector<rig::Box>{});
        CHECK(r.start(r.mutant("m", {-300, 0, 0}, kAware, 1)));
        r.game->placePlayer({24, 0, 0}, kPi);
        for (int i = 0; i < 60 * 8; ++i) {
            r.run(1 / 60.0);
            // It may walk through these, as only the player is kept from it.
            if (r.bandit("m").feet().x > -12) break;
        }
        CHECK((r.logged("Damaged player1") > 0) == !bars);
    }
}

TEST(blows_hurt_while_the_swing_does) {
    MutantRig r;
    r.clip("club/combat/meleeforward", 31, [](float) { return Vec3{}; });
    // The hand is at the side of the body, so the blow is between it and a joint far in front.
    r.body->model.skeleton.names.push_back("reach"), r.body->model.skeleton.parents.push_back(0), r.body->model.skeleton.bind.push_back({{}, {70, 0, 60}, {1, 1, 1}}), r.body->model.skeleton.inverseBind.push_back({});
    r.events("club/combat/meleeforward", {{"ae_startMeleeTrace2", 10, {{"joint", "reach"}, {"joint", "hips"}, {"string", ""}}},
                                          {"ae_endMeleeTrace", 14, {}},
                                          {"ae_startMeleeTrace2", 20, {{"joint", "reach"}, {"joint", "hips"}, {"damage", "damage/weaker"}}},
                                          {"ae_endMeleeTrace", 24, {}}});
    GameOptions o;
    o.story = nullptr;
    CHECK(r.start(r.mutant("m", {80, 0, 0}, kAware), o));
    std::vector<std::pair<float, float>> hits;  // seconds into the blow, damage
    float began = -1;
    for (int i = 0; i < 60 * 2; ++i) {
        const float had = r.game->world().get(r.game->world().player())->actor->health;
        r.run(1 / 60.0);
        if (began < 0 && r.bandit("m").state() == Bandit::State::Strike) began = float(r.game->seconds());
        const float has = r.game->world().get(r.game->world().player())->actor->health;
        if (has < had && began >= 0) hits.push_back({float(r.game->seconds()) - began, had - has});
        if (hits.size() == 2) break;
    }
    CHECK(hits.size() == 2);
    if (hits.size() == 2) {
        CHECK_NEAR(hits[0].first, 10 / 30.0, 0.06);
        CHECK_NEAR(hits[0].second, 20, 0.5);
        CHECK_NEAR(hits[1].first, 20 / 30.0, 0.06);
        CHECK_NEAR(hits[1].second, 3, 0.5);
    }
    // Whoever is out of reach by then is not hit.
    MutantRig s;
    s.body->model.skeleton = r.body->model.skeleton, s.body->model.def.events = r.body->model.def.events;
    s.clip("club/combat/meleeforward", 31, [](float) { return Vec3{}; });
    CHECK(s.start(s.mutant("m", {80, 0, 0}, kAware)));
    for (int i = 0; i < 60 && s.bandit("m").state() != Bandit::State::Strike; ++i) s.run(1 / 60.0);
    s.game->placePlayer({-200, 0, 5}, 0);
    s.run(0.8);
    CHECK(s.logged("Damaged player") == 0);
}

TEST(the_arms_of_a_giant_do_not_all_hit_at_once) {
    // Three arms swing within a few frames.
    for (const int eye : {80, 200}) {
        MutantRig r;
        r.clip("club/combat/meleeforward", 31, [](float) { return Vec3{}; });
        r.body->model.skeleton.names.push_back("reach"), r.body->model.skeleton.parents.push_back(0), r.body->model.skeleton.bind.push_back({{}, {70, 0, 60}, {1, 1, 1}}), r.body->model.skeleton.inverseBind.push_back({});
        r.events("club/combat/meleeforward", {{"ae_startMeleeTrace2", 10, {{"joint", "reach"}, {"joint", "hips"}, {"damage", "damage/weaker"}}},
                                              {"ae_startMeleeTrace2", 11, {{"joint", "reach"}, {"joint", "hips"}, {"damage", "damage/weaker"}}},
                                              {"ae_startMeleeTrace2", 12, {{"joint", "reach"}, {"joint", "hips"}, {"damage", "damage/weaker"}}},
                                              {"ae_endMeleeTrace", 15, {}}});
        const std::string height = "actorConstants = { perception = { eyeOffset = { z = " + std::to_string(eye) + "; } } }\n";
        std::string who = r.mutant("m", {80, 0, 0}, kAware);
        who.insert(who.find("health = 50;"), height);
        CHECK(r.start(who));
        for (int i = 0; i < 60 && r.bandit("m").state() != Bandit::State::Strike; ++i) r.run(1 / 60.0);
        r.run(0.9);
        CHECK(r.logged("Damaged player") == (eye > 100 ? 1 : 3));
        CHECK((r.game->playerFeet().x < -40) == (eye > 100));  // thrown back, but only by the large one
    }
}

TEST(leaps_are_stretched_to_where_the_player_is) {
    for (const float distance : {230.f, 300.f}) {
        MutantRig r;
        r.clip("club/combat/charge", 45, [](float t) { return Vec3{220 * t, 0, t > 0.25f && t < 0.75f ? 40 * std::sin((t - 0.25f) * 2 * kPi) : 0}; });
        r.events("club/combat/charge", {{"ae_deltaScaleToTarget", 11, {{"float", "0.5"}, {"float", "2"}, {"string", "origin"}, {"float", "-32"}}}, {"ae_deltaScaleStrikeFrame", 33, {{"string", "origin"}}}});
        CHECK(r.start(r.mutant("m", {distance, 0, 0}, kAware)));
        Bandit& m = r.bandit("m");
        for (int i = 0; i < 300 && m.state() != Bandit::State::Strike; ++i) r.run(1 / 60.0);
        CHECK(m.state() == Bandit::State::Strike);
        r.run(33 / 30.0 + 0.05);
        CHECK(m.state() == Bandit::State::Strike);
        CHECK(flat(m.feet() - r.game->playerFeet()) < 56 && flat(m.feet() - r.game->playerFeet()) > 30);
    }
}

TEST(a_mutant_has_a_show_of_its_own) {
    MutantRig r;
    r.clip("club/combat/ragetaunt", 40, [](float) { return Vec3{}; });
    r.clip("club/combat/diveforward", 30, [](float t) { return Vec3{200 * t, 0, 0}; });
    r.clip("club/combat/meleeforward", 20, [](float) { return Vec3{}; });
    CHECK(r.start(r.mutant("near", {80, 0, 0}, kAware)));
    r.run(1.2);
    CHECK(r.logged("react near club/combat/ragetaunt") >= 1);

    MutantRig s;
    s.clip("club/combat/diveforward", 30, [](float t) { return Vec3{200 * t, 0, 0}; });
    CHECK(s.start(s.mutant("far", {1200, 0, 0}, kAware)));
    s.send("far");
    s.run(0.2);
    s.shoot(s.bandit("far").chest());
    CHECK(s.logged("react far club/combat/diveforward") == 1);
    const float x = s.bandit("far").feet().x;
    s.run(0.5);
    CHECK(s.bandit("far").feet().x < x - 60);
}

// A man staggers if the hit took enough of his health, by the part that was hit. Where nothing is said about him: a quarter.
TEST(a_man_staggers_from_a_hard_hit) {
    for (const char* least : {"0.1", "0.9", "1", ""}) {
        MutantRig r;
        r.files["aibehavior/bandit"] = "{ edit = { damageBehaviors = { " + (*least ? "staggerThresholdStanding = " + std::string(least) + "; staggerThresholdWalking = " + least + "; staggerThresholdRunning = " + least + ";" : std::string()) + " minStaggerPainInterval = 2000; } } }";
        for (const char* c : {"club/pain/stagger/front/chest", "club/pain/moving/front/upper"}) r.clip(c, 20, [](float) { return Vec3{}; });
        CHECK(r.start(r.clubman(1500, "")));
        Bandit& b = r.bandit("man");
        b.turnOn(*r.game, r.game->world().player());
        r.run(1.5);
        const auto hit = [&](float share) {
            bool stopped = false;
            b.takes(*r.game, nullptr, share * 100, {}, false, stopped), b.hurt(*r.game, nullptr, {});
        };
        hit(0.05f), r.run(0.1);
        CHECK(r.logged("react man") == 0);
        hit(0.3f), r.run(0.1);
        CHECK(r.logged("react man club/pain/") == (std::string(least) == "0.1" || !*least ? 1 : 0));
        r.run(1), hit(0.3f), r.run(0.1);
        CHECK(r.logged("react man") <= 1);  // not again so soon
    }
}

TEST(a_man_dives_away_from_a_grenade) {
    for (const char* avoids : {"usesAvoid = true;", "usesAvoid = false;"}) {
        MutantRig r;
        r.files["aibehavior/bandit"] = "{ edit = { usesAvoidDive = true; dodging = { avoidDiveChance = 100; } " + std::string(avoids) + " } }";
        r.clip("club/combat/diveback", 30, [](float t) { return Vec3{-200 * t, 0, 0}; });
        CHECK(r.start(r.clubman(900, "")));
        Bandit& b = r.bandit("man");
        b.turnOn(*r.game, r.game->world().player());
        r.run(0.5);
        ProjectileDef g;
        g.kind = ProjectileDef::Kind::Grenade, g.blast = 1, g.blastRadius = 200, g.fuse = g.fuseLeast = 3;
        const Vec3 ahead{std::cos(b.yaw()), std::sin(b.yaw()), 0};
        r.game->launch(g, r.game->world().player(), b.feet() + ahead * 600.0f + Vec3{0, 0, 10}, {});
        r.run(0.1);
        CHECK(r.logged("react man") == 0);  // too far away to matter
        r.game->launch(g, r.game->world().player(), b.feet() + ahead * 100.0f + Vec3{0, 0, 10}, {});
        r.run(0.2);
        CHECK(r.logged("react man club/combat/diveback") == (avoids[12] == 't' ? 1 : 0));
    }
}

// Shot at he throws himself to a side, hit or not, and then not again for some seconds.
TEST(a_man_dives_when_he_is_shot_at) {
    for (const char* chance : {"100", "0"}) {
        MutantRig r;
        r.files["aibehavior/bandit"] = "{ edit = { dodging = { gunfireForwardDiveChance = " + std::string(chance) + "; minAimDodgeInterval = 3000; maxAimDodgeInterval = 3000; } } }";
        r.clip("club/combat/diveforward", 30, [](float t) { return Vec3{200 * t, 0, 0}; });
        CHECK(r.start(r.clubman(1900, "")));
        Bandit& b = r.bandit("man");
        b.turnOn(*r.game, r.game->world().player());
        r.run(1.6);
        const Vec3 side = normalize(cross(b.chest() - r.game->playerEye(), Vec3{0, 0, 1}));
        r.shoot(b.chest() + side * 300.0f);
        CHECK(r.logged("react man") == 0);  // nowhere near him
        r.shoot(b.chest() + side * 40.0f);
        CHECK(r.logged("react man club/combat/diveforward") == (chance[0] == '1' ? 1 : 0));
        r.run(0.8), r.shoot(b.chest() + side * 40.0f);
        CHECK(r.logged("react man") == (chance[0] == '1' ? 1 : 0));
    }
}

// The same when the player only takes aim, but not if he looks elsewhere.
TEST(a_man_dives_when_he_is_aimed_at) {
    for (const bool aims : {true, false}) {
        MutantRig r;
        r.files["aibehavior/bandit"] = "{ edit = { dodging = { aimForwardDiveChance = { setting = { setting[0] = 100; setting[1] = 100; setting[2] = 100; setting[3] = 100; } } minAimDodgeInterval = 3000; maxAimDodgeInterval = 3000; } } }";
        r.clip("club/combat/diveforward", 30, [](float t) { return Vec3{200 * t, 0, 0}; });
        CHECK(r.start(r.clubman(1900, "")));
        Bandit& b = r.bandit("man");
        b.turnOn(*r.game, r.game->world().player());
        r.run(1.5);
        for (int i = 0; i < 40; ++i) {
            const Vec3 d = b.chest() + Vec3{0, aims ? 0.0f : 300.0f, 0} - r.game->playerEye();
            GameInput in;
            in.yaw = std::remainder(std::atan2(d.y, d.x) - r.game->yaw(), 2 * kPi), in.pitch = std::atan2(d.z, flat(d)) - r.game->pitch();
            r.run(1 / 60.0, in);
        }
        CHECK(r.logged("dodges the aim") == (aims ? 1 : 0));
        CHECK(r.logged("react man club/combat/diveforward") == (aims ? 1 : 0));
    }
}

// Hurt from afar some stop and roar at the player, before they would stagger; none does near by.
TEST(a_mutant_that_is_hurt_may_rage) {
    for (const int from : {900, 250}) {
        MutantRig r;
        std::string& d = r.files["aibehavior/mutant"];
        d.replace(d.find("tauntRageAfterHitEnemyChance = 100;"), 35, "angryRageAfterHurtChance = 100;    ");
        r.clip("club/combat/rageangry", 40, [](float) { return Vec3{}; });
        r.clip("club/pain/stagger/front/chest", 20, [](float) { return Vec3{}; });
        CHECK(r.start(r.mutant("m", {float(from), 0, 0}, kAware)));
        r.send("m");
        r.run(0.2);
        for (int i = 0; i < 3; ++i) r.shoot(r.bandit("m").chest()), r.run(0.2);
        CHECK(r.logged("react m club/combat/rageangry") == (from > 350 ? 1 : 0));
    }
}

// Hit in the leg most, he limps on it: slower, and only where the level lets him.
TEST(a_wounded_man_limps) {
    for (const bool may : {true, false}) {
        MutantRig r;
        r.files["aibehavior/bandit"] = "{ edit = { damageBehaviors = { injuredRunMode = \"AIINJUREDRUNMODE_MOSTDAMAGED\"; } } }";
        r.clip("club/combat/runforward", 20, [](float t) { return Vec3{160 * t, 0, 0}; });
        r.clip("club/combat/runforward_injured_leftleg", 30, [](float t) { return Vec3{140 * t, 0, 0}; });
        r.clip("club/combat/runforward_injured_chest", 24, [](float t) { return Vec3{160 * t, 0, 0}; });
        CHECK(r.start(r.clubman(1500, may ? "death = { canBecomeInjured = true; }" : "death = { canBecomeInjured = false; }")));
        Bandit& b = r.bandit("man");
        b.turnOn(*r.game, r.game->world().player());
        r.run(3);
        const auto pace = [&] {
            const float x = b.feet().x;
            r.run(1);
            return x - b.feet().x;
        };
        const float whole = pace();
        HitBox leg, chest;
        leg.painGroup = "pain_left_leg", chest.painGroup = "pain_chest";
        const auto hit = [&](const HitBox& where, float damage) { r.game->strikeBody(b, &where, damage, b.chest(), {1, 0, 0}, r.game->world().player(), kHarmHealth); };
        hit(chest, 10), r.run(0.1);
        CHECK(r.logged("wounded man") == 0);
        hit(leg, 35);
        r.run(0.6);
        CHECK(r.logged("wounded man club/combat/runforward_injured_leftleg") == (may ? 1 : 0));
        const float after = pace();
        CHECK(whole > 150 && (may ? after < 0.75f * whole && after > 80 : after > 0.9f * whole));
    }
}

namespace {

// Lets a body fall from where it stands and says whether all is well with it.
Ragdoll drop(Rig& r, Vec3 feet, Vec3 speed, float yaw = 0) {
    const Skeleton s = person();
    std::vector<JointMatrix> joints;
    modelMatrices(s, s.bind, joints);
    const JointMatrix place = toMatrix(RigidTransform{axisAngle({0, 0, 1}, yaw), feet});
    for (JointMatrix& j : joints) j = place * j;
    Ragdoll d;
    // The head leads, or it might stay in balance.
    CHECK(d.start(s, joints, [&](int j) { return speed * (transformPoint(joints[size_t(j)], {}).z - feet.z) * (1 / 60.0f); }, feet + Vec3{0, 0, 40}, r.game->solids()));
    for (int i = 0; i < 60 * 8 && !d.resting(); ++i) d.step(1 / 60.0f, r.game->solids());
    CHECK(d.resting());
    d.pose(joints);
    for (const JointMatrix& j : joints)
        for (float v : j.m) CHECK(std::isfinite(v));
    return d;
}

float height(const Ragdoll& d) {
    float z = -1e9f;
    for (const Ragdoll::Ball& b : d.balls()) z = std::max(z, b.at.z);
    return z;
}

}  // namespace

TEST(bodies_come_to_rest_on_the_floor) {
    Rig r({{{-1000, -200, 0}, {-990, 200, 200}}, {{-2000, 400, 0}, {-1500, 900, 150}}});
    CHECK(r.start(""));
    for (const Vec3 push : {Vec3{120, 0, 0}, Vec3{-120, 0, 0}, Vec3{0, 150, 0}, Vec3{60, -90, 0}}) {
        const Ragdoll d = drop(r, {-500, 0, 1}, push);
        CHECK(height(d) < 26);
        CHECK(d.lowest() > -1.5f && d.lowest() < 3);
        CHECK(d.supported(r.game->solids()));
        // It is still of one piece: the bones are as long as they were.
        const auto far = [&](size_t a, size_t b) { return length(d.balls()[a].at - d.balls()[b].at); };
        CHECK_NEAR(far(10, 12), std::sqrt(21 * 21 + 1.0), 2.5);
        CHECK_NEAR(far(0, 1), 14, 2);
    }
    // From up in the air, and over the edge of something.
    CHECK(height(drop(r, {-500, 0, 300}, {50, 0, 0})) < 26);
    const Ragdoll over = drop(r, {-1505, 650, 151}, {250, 0, 0});
    CHECK(over.lowest() < 3);
}

// What a ball knows of its surroundings answers just as the whole level does.
TEST(near_a_body_the_level_is_the_same) {
    std::mt19937 rng(7);
    const auto any = [&](float a, float b) { return a + (b - a) * float(rng() % 10000) * 1e-4f; };
    std::vector<rig::Box> blocks;
    for (int i = 0; i < 60; ++i) {
        const Vec3 p{any(-200, 200), any(-200, 200), any(-20, 60)};
        blocks.push_back({p, p + Vec3{any(4, 60), any(4, 60), any(2, 40)}, i % 3 ? uint32_t(kContentsSolid) : uint32_t(kContentsMonsterClip)});
    }
    Rig r(blocks);
    CHECK(r.start(""));
    const LevelSolids& all = r.game->solids();
    const LevelSolids::Query solid(all, Mover::Character, kNoEntity, false, false);
    int hits = 0, touches = 0;
    for (int i = 0; i < 300; ++i) {
        const Vec3 at{any(-200, 200), any(-200, 200), any(-10, 90)};
        LevelSolids::Around near;
        std::vector<uint32_t> things;
        const Aabb box{at - Vec3{20, 20, 20}, at + Vec3{20, 20, 20}};
        all.around(box, near), all.things(box, things);
        for (int k = 0; k < 20; ++k) {
            const Vec3 a = at + Vec3{any(-20, 20), any(-20, 20), any(-20, 20)}, b = at + Vec3{any(-20, 20), any(-20, 20), any(-20, 20)};
            for (const uint32_t what : {uint32_t(kContentsSolid), uint32_t(kContentsMonsterClip)}) {
                TraceHit h, n;
                const bool found = all.trace(a, b, what, h);
                CHECK(all.trace(near, things, a, b, what, n) == found);
                CHECK(!found || (h.fraction == n.fraction && lengthSq(h.position - n.position) == 0 && lengthSq(h.normal - n.normal) == 0));
                hits += found;
            }
            const Vec3 feet = at + Vec3{any(-14, 14), any(-14, 14), any(-19, 7)};
            Contact c, d;
            const bool in = solid.deepest({6, 12}, feet, 0.01f, c);
            CHECK(all.deepest(near, things, {6, 12}, feet, 0.01f, d) == in);
            CHECK(!in || (c.depth == d.depth && lengthSq(c.normal - d.normal) == 0));
            touches += in;
        }
    }
    CHECK(hits > 500 && touches > 500);
}

// A foot between two edges may shake for ever without getting anywhere.
TEST(bodies_do_not_tremble_for_long) {
    std::mt19937 rng(28);
    const auto any = [&](float a, float b) { return a + (b - a) * float(rng() % 10000) * 1e-4f; };
    std::vector<rig::Box> rubble;
    for (int i = 0; i < 250; ++i) {
        const Vec3 p{any(-300, 300), any(-300, 300), -5};
        rubble.push_back({p, p + Vec3{any(6, 40), any(6, 40), any(8, 35)}});
    }
    Rig r(rubble);
    CHECK(r.start(""));
    const Skeleton s = person();
    std::vector<JointMatrix> stand;
    modelMatrices(s, s.bind, stand);
    int longest = 0;
    for (int i = 0; i < 60; ++i) {
        const Vec3 feet{any(-250, 250), any(-250, 250), 40}, push{any(-150, 150), any(-150, 150), any(0, 200)};
        std::vector<JointMatrix> joints = stand;
        const JointMatrix place = toMatrix(RigidTransform{axisAngle({0, 0, 1}, any(-3, 3)), feet});
        for (JointMatrix& j : joints) j = place * j;
        Ragdoll d;
        CHECK(d.start(s, joints, [&](int) { return push; }, feet + Vec3{0, 0, 40}, r.game->solids()));
        std::vector<Ragdoll::Ball> then = d.balls();
        for (int step = 0, stays = 0; step < 60 * 8 && !d.resting(); ++step) {
            d.step(1 / 60.0f, r.game->solids());
            bool away = false;
            for (size_t b = 0; b < then.size(); ++b) away |= length(d.balls()[b].at - then[b].at) > 1;
            if (away) then = d.balls(), stays = 0;
            longest = std::max(longest, ++stays);
        }
        CHECK(d.resting());
    }
    CHECK(longest < 60);
}

TEST(bodies_do_not_stick_in_walls) {
    Rig r({{{-1000, -200, 0}, {-990, 200, 200}}});
    CHECK(r.start(""));
    for (const float y : {-60.f, 0.f, 60.f}) {
        // Thrown at it, turned so that an arm reaches through it at the start.
        const Ragdoll d = drop(r, {-984, y, 1}, {-200, 20, 0}, kPi / 2);
        for (const Ragdoll::Ball& b : d.balls()) CHECK(b.at.x > -990 + 0.5f * b.radius);
    }
}

TEST(bodies_fall_when_the_floor_goes_and_rubbish_is_refused) {
    Rig r;
    CHECK(r.start(""));
    Ragdoll d = drop(r, {-500, 0, 1}, {120, 0, 0});
    Rig none;
    none.assets.solids.build(boxes({{{-5000, -5000, -300}, {5000, 5000, -250}}}));
    CHECK(none.start(""));
    CHECK(!d.supported(none.game->solids()));
    d.wake();
    for (int i = 0; i < 400 && !d.resting(); ++i) d.step(1 / 60.0f, none.game->solids());
    CHECK(d.lowest() < -245);

    Ragdoll e;
    Skeleton s = person();
    std::vector<JointMatrix> joints;
    modelMatrices(s, s.bind, joints);
    joints[3].m[3] = std::nanf("");
    CHECK(!e.start(s, joints, nullptr, {}, r.game->solids()) && !e.active());
    joints.resize(3);
    CHECK(!e.start(s, joints, nullptr, {}, r.game->solids()));
    s.names[1] = "tail";
    CHECK(!Ragdoll::fits(s) && !e.start(s, joints, nullptr, {}, r.game->solids()));
    e.step(1 / 60.0f, r.game->solids());
    e.pose(joints);
    CHECK(joints.empty() && !e.resting() && e.supported(r.game->solids()));
}

TEST(the_dead_fall_down_even_if_their_clip_leaves_them_standing) {
    MutantRig r({{{300, -200, 0}, {500, 200, 200}}});
    r.clip("death/light/front/head", 10, [](float) { return Vec3{}; });
    r.body->deaths.clear();
    r.body->falls = {{"death/light/front/head", "front", "head"}, {"death/light/back/head", "back", "head"}};
    r.clips["death/light/back/head"] = r.clips["death/light/front/head"];
    r.events("death/light/front/head", {{"ae_startRagdoll", 4, {}}});
    CHECK(r.start(r.mutant("m", {400, 0, 200}, "death = { fadeOutTime = 1; }")));
    Bandit& m = r.bandit("m");
    r.run(0.1);
    r.game->world().damage(m.entity(), 1000, r.game->world().player());
    r.run(0.1);
    CHECK(m.dead() && !m.ragdoll().active());
    r.run(0.2);
    CHECK(m.ragdoll().active());
    r.run(7);
    CHECK(m.ragdoll().resting());
    CHECK(height(m.ragdoll()) < 226);
    // It goes away after a while, but not as long as somebody looks at it, even from afar.
    r.game->placePlayer({-1000, 0, 5}, 0);
    r.run(20);
    CHECK(!m.gone());
    r.game->placePlayer({-1000, 0, 5}, kPi);
    r.run(1);
    CHECK(m.gone());
    DynamicFrame frame;
    m.draw(frame, *r.game, 0.5f);
    CHECK(frame.world.empty());
}

// Dark clothes are lit more, as long as somebody is a danger, and that does not end from one picture to the next.
TEST(who_wears_dark_things_is_lit_more_until_dead) {
    CHECK(darkness(-1) == 0 && darkness(0) == 1 && darkness(0.08f) == 1 && darkness(0.3f) == 0);
    CHECK(darkness(0.12f) > 0.2f && darkness(0.12f) < 0.5f);
    MutantRig r;
    CHECK(r.start(r.mutant("m", {400, 0, 5}, "")));
    r.body->mesh = 3, r.body->dark = 0.8f;
    r.run(0.1);
    const auto foe = [&] {
        DynamicFrame frame;
        r.bandit("m").draw(frame, *r.game, 0.5f);
        return frame.world.empty() ? -1.0f : frame.world[0].foe;
    };
    CHECK_NEAR(foe(), 0.8f, 1e-4);
    r.game->world().damage(r.bandit("m").entity(), 1000, r.game->world().player());
    r.run(0.5);
    CHECK(foe() > 0.2f && foe() < 0.6f);
    r.run(0.7);
    CHECK_NEAR(foe(), 0, 1e-4);
}

// Struck down in the middle of his swing, which must not keep him from anything afterwards.
TEST(a_heavy_comes_again_after_the_player_fell) {
    MutantRig r({{{-800, -3000, 0}, {-780, 3000, 300}}});
    r.files["weapon/weapon/club"] = "{ edit = { initialAmmoDecl = \"ammo/c\"; animPrefix = \"heavy\"; } }";
    const auto still = [](float) { return Vec3{}; };
    for (const char* c : {"idle", "meleeforward", "ragetaunt_007"}) r.clip(std::string("heavy/combat/") + c, 30, still);
    r.clip("heavy/relaxed/idle", 30, still);
    r.clip("heavy/combat/walkforward", 30, [](float t) { return Vec3{117 * t, 0, 0}; });
    CHECK(r.start(r.mutant("big", {90, 0, 0}, kAware)));
    r.send("big");
    const auto swings = [&] { return r.logged("does heavy/combat/meleeforward big"); };
    for (int i = 0; i < 100 && !swings(); ++i) r.run(0.1);
    CHECK(swings() > 0);
    r.game->world().damage(r.game->world().player(), 1e6f, kNoEntity);
    r.run(0.1);
    r.game->respawn();
    const int before = r.logged("does heavy/combat/");
    r.run(20);
    CHECK(r.logged("does heavy/combat/") > before + 1);
}

// The clip goes on for as long as the highest hook needs it; the floor below this one is nearer.
TEST(who_is_let_down_from_a_hook_stands_on_the_first_floor) {
    MutantRig r({{{300, -100, 80}, {500, 100, 100}}});
    r.clip("club/override/letdown", 31, [](float t) { return Vec3{0, 0, -280 * t}; });
    CHECK(r.start(r.mutant("hung", {400, 0, 300}, "spawnSettings = { actionScript = { num = 2;"
                                                  " item[0] = { eventName = \"action_SetScriptAbort\"; parms = { num = 2; item[0] = { intVal = 0; } item[1] = { intVal = 0; } } }"
                                                  " item[1] = { eventName = \"action_StartAnim\"; parms = { num = 3; item[0] = { strVal = \"ai/mutant_test/body/club_override/letdown\"; }"
                                                  " item[1] = { intVal = 1; } item[2] = { intVal = 1; } } } } } } bindInfo = { bindParent = \"hook\";",
                           -1) + entity("hook", "idMover", at(400, 0, 340))));
    r.run(0.5);
    CHECK(r.bandit("hung").feet().z > 110 && r.bandit("hung").feet().z < 290);
    r.run(1.5);
    CHECK(std::fabs(r.bandit("hung").feet().z - 100) < 2);
}

// Data never say when it is over, and whoever died with the motor of a minigun running was heard until the level was left.
TEST(what_goes_on_and_on_in_a_motion_ends_with_it) {
    MutantRig r;
    AnimEvent motor;
    motor.type = "ae_soundWeapon", motor.frame = 4, motor.parameters = {{"sound", "gun/motor"}};
    r.events("club/combat/runforward", {motor});
    r.clip("club/death/front", 30, [](float) { return Vec3{}; }), r.events("club/death/front", {motor});
    DeathClip end;
    end.alias = "club/death/front", end.side = "front";
    r.body->deaths.push_back(end);
    CHECK(r.start(r.mutant("runs", {1500, 0, 0}, kAware)));
    const EntityId id = r.game->world().find("runs")->id;
    int going = 0, begun = 0;
    const auto listen = [&] {
        for (const SoundCue& c : r.game->takeSounds())
            if (c.sound == "gun/motor") CHECK(c.owner == uint64_t(id)), ++going, ++begun;
            else if (c.kind == SoundCue::Kind::StopLoops && c.owner == uint64_t(id)) going = 0;
    };
    for (int i = 0; i < 210; ++i) r.run(1 / 60.0), listen(), CHECK(going <= 1);  // never two at once, however often it comes round
    CHECK(going == 1 && begun >= 2);
    r.game->world().damage(id, 1000, kNoEntity);
    r.run(0.05), listen();
    CHECK(r.bandit("runs").dead() && going == 0);
    // Nor what the fall itself brings along.
    const int before = begun;
    r.run(3), listen();
    CHECK(begun == before + 1 && going == 0);
}
