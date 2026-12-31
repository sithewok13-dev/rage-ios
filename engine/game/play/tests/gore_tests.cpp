// Bodies that come apart. The body, its pieces and the decls are made up.
#include "engine/game/play/gore.h"
#include "engine/game/play/tests/clips.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/play/tumble.h"

using namespace rig;

namespace {

constexpr uint32_t kBody = 7, kStub = 20, kHead = 21, kArm = 22, kChunk = 30;

const char* const kGore =
    "{ edit = { breakableDef = \"breakable/all\"; fullBodyGibSound = \"splat\"; gibData = { num = 3;"
    " item[0] = { gibJoint = \"head\"; fxAttachJoint = \"neck\"; goreStub = \"models\\Stub.lwo\"; spawnEntity = \"prop/head\"; decapitation = true; damageRequiredToGib = 30;"
    "  gibSpray = { useSpray = true; } damageGroup = { num = 2; item[0] = \"Head\"; item[1] = \"neck\"; } }"
    " item[1] = { gibJoint = \"arm\"; fxAttachJoint = \"chest\"; spawnEntity = \"breakable/arm\"; dismemberment = true; damageGroup = { num = 1; item[0] = \"arm\"; } }"
    " item[2] = { gibJoint = \"tail\"; fxAttachJoint = \"chest\"; dismemberment = true; damageGroup = { num = 1; item[0] = \"chest\"; } } } } }";

struct Butcher : Rig {
    Butcher() {
        files["gore/test"] = kGore;
        files["throwable/throwable/wing"] = "{ edit = { projectileDecl = \"wing\"; maxCount = 9; } }";
        files["projectile/wing"] = "{ edit = { hitscan = false; maxRange = 1500; damageDecl = \"wing\"; notHitscanInfo = { speed = 900; wingstickInfo = { a = 1; } physicsProperties = { noGravity = true; } } } }";
        files["damage/wing"] = "{ edit = { maxDamage = 500; causesDecapitation = true; } }";
        files["breakable/breakable/all"] = "{ model models\\all.lwo\ndecal { materials { marks/red }\npieces { 2 9 }\nminSizeX 10\nmaxSizeX 20 }\ntrail { pieces { 1 } } }";
        files["breakable/breakable/arm"] = "{ model models/arm.lwo }";
        files["entitydef/prop/head"] = "{ edit = { renderModelInfo = { model = \"models/head.lwo\"; } } }";
        assets.gore["test"] = readGore(*assets.decls, "test", [](const std::string& model) {
            return model == "models/all.lwo" ? std::vector<BrokenPiece>{Mat4::translation({0, 0, 20}), Mat4::translation({0, 0, 60})} : model == "models/arm.lwo" ? std::vector<BrokenPiece>{Mat4::translation({0, 0, 50})} : std::vector<BrokenPiece>();
        });
        assets.props = {{"models/stub.lwo", kStub}, {"models/head.lwo", kHead}, {"models/arm.lwo#0", kArm}, {"models/all.lwo#0", kChunk}, {"models/all.lwo#1", kChunk}};
        auto m = std::make_shared<CharacterModel>();
        m->def = "test/man.md6", m->meshName = m->def, m->mesh = kBody;
        Skeleton& s = m->model.skeleton;
        s.names = {"origin", "chest", "neck", "head", "hat", "arm"}, s.parents = {-1, 0, 1, 2, 3, 1};
        for (const Vec3 at : {Vec3{}, {0, 0, 50}, {0, 0, 10}, {0, 0, 5}, {0, 0, 5}, {0, 15, 0}}) s.bind.push_back({{}, at, {1, 1, 1}});
        std::vector<JointMatrix> all;
        modelMatrices(s, s.bind, all);
        for (const JointMatrix& j : all) s.inverseBind.push_back(toMatrix(RigidTransform{{}, transformPoint(j, {}) * -1.0f}));
        for (const auto& [joint, group] : {std::pair<int, const char*>{3, "head"}, {5, "arm"}, {1, "chest"}}) {
            HitBox h;
            h.joint = joint, h.box = {{-5, -5, -5}, {5, 5, 5}}, h.damageGroup = group;
            m->hitBoxes.push_back(h);
        }
        assets.models[m->def] = m;
    }
    static std::string man(const std::string& name, const std::string& more = "") {
        return entity(name, "idAI2", at(400, 0, 0) + "team = 1; health = 100; renderModelInfo = { model = \"test/man.md6\"; } aiEditable = { death = { goreDef = \"Test\"; " + more + " } }\n");
    }
    void hit(const char* group, float damage, uint32_t kinds) {
        Bandit& b = bandit("man");
        const HitBox* where = nullptr;
        for (const HitBox& h : b.model()->hitBoxes)
            if (group && h.damageGroup == group) where = &h;
        game->strikeBody(b, where, damage, b.chest(), {1, 0, 0}, game->world().player(), kHarmHealth | kinds);
        run(1 / 60.0);
    }
    int drawn(uint32_t mesh, Vec3* where = nullptr) {
        DynamicFrame frame;
        game->draw(frame);
        int n = 0;
        for (const DynamicInstance& i : frame.world)
            if (i.mesh == mesh) {
                ++n;
                if (where) *where = {i.transform.m[12], i.transform.m[13], i.transform.m[14]};
            }
        return n;
    }
    // How many joints have shrunk to a point.
    int gone() {
        DynamicFrame frame;
        game->draw(frame);
        int n = 0;
        for (const DynamicInstance& i : frame.world)
            for (uint32_t k = 0; i.mesh == kBody && k < i.jointCount; ++k) {
                const float* m = frame.joints[i.firstJoint + k].m;
                n += length(Vec3{m[0], m[4], m[8]}) + length(Vec3{m[1], m[5], m[9]}) < 0.01f;
            }
        return n;
    }
};

}  // namespace

TEST(what_a_body_comes_apart_into_is_read) {
    Butcher r;
    const GoreDef& d = r.assets.gore["test"];
    CHECK(d.body.size() == 2 && d.bodySound == "splat" && d.limbs.size() == 3);
    if (d.body.size() != 2 || d.limbs.size() != 3) return;
    CHECK(d.body[0].model == "models/all.lwo#0" && d.body[0].trails && d.body[0].stain.empty());
    CHECK(d.body[1].stain == "marks/red" && d.body[1].stainMin == 10 && d.body[1].stainMax == 20 && !d.body[1].trails);
    CHECK(d.limbs[0].whole && d.limbs[0].beheads && !d.limbs[0].dismembers && d.limbs[0].needs == 30 && d.limbs[0].sprays && d.limbs[0].stub == "models/stub.lwo");
    CHECK(d.limbs[0].groups == std::vector<std::string>({"head", "neck"}));
    CHECK(!d.limbs[1].whole && d.limbs[1].dismembers && d.limbs[1].pieces.size() == 1 && d.limbs[2].pieces.empty());
    CHECK(d.models().size() == 5 && d.stains() == std::vector<std::string>({"marks/red"}));
    CHECK(readGore(*r.assets.decls, "nothing", {}).limbs.empty() && readGore(*r.assets.decls, "", {}).body.empty());
}

TEST(a_hard_hit_costs_a_head) {
    Butcher r;
    CHECK(r.start(Butcher::man("man")));
    r.run(0.2);
    CHECK(r.drawn(kBody) == 1 && r.gone() == 0);
    r.hit("head", 10, kHarmBeheads);  // it lives
    CHECK(r.drawn(kHead) == 0 && r.gone() == 0);
    r.hit("head", 500, kHarmBeheads);
    CHECK(r.logged("lost head") == 1);
    Vec3 stub, head;
    CHECK(r.drawn(kBody) == 1 && r.gone() == 2);  // the hat is lost with it
    CHECK(r.drawn(kStub, &stub) == 1 && r.drawn(kHead, &head) == 1);
    CHECK_NEAR(double(stub.z - r.bandit("man").feet().z), 60, 3);
    CHECK_NEAR(double(head.z - stub.z), 7, 6);
    r.run(4);
    CHECK(r.drawn(kHead, &head) == 1 && head.z < 5);
    r.run(12);
    CHECK(r.drawn(kHead) == 0 && r.gone() == 2);
}

TEST(a_wingstick_goes_for_the_head_that_it_was_thrown_at) {
    for (const bool high : {true, false}) {
        Butcher r;
        CHECK(r.start(Butcher::man("man")));
        r.game->give("throwable/wing", 3);
        r.run(0.2);
        Bandit& b = r.bandit("man");
        CHECK(b.headBox() && std::fabs(b.head().z - b.feet().z - 65) < 3);
        const Vec3 to = (high ? b.head() : b.feet() + Vec3{0, 0, 30}) - r.game->playerEye();
        r.game->placePlayer(r.game->playerFeet(), std::atan2(to.y, to.x));
        GameInput in;
        in.pitch = std::atan2(to.z, std::sqrt(to.x * to.x + to.y * to.y)) - r.game->pitch();
        r.run(1 / 60.0, in);
        in.pitch = 0, in.throwItem = true;
        r.run(1 / 60.0, in);
        r.run(2);
        CHECK(b.dead());
        CHECK(r.logged("lost head") == high);
    }
}

TEST(only_the_right_hit_takes_something_off) {
    const auto left = [](const char* group, float damage, uint32_t kinds, const char* more = "", bool on = true) {
        Butcher r;
        CHECK(r.start(Butcher::man("man", more)));
        r.game->setTears(on);
        r.run(0.2);
        r.hit(group, damage, kinds);
        CHECK(r.logged("Died man") == 1);
        return r.logged("lost ") + 10 * r.logged("torn to pieces");
    };
    CHECK(left("arm", 500, kHarmDismembers) == 1);
    CHECK(left("arm", 500, kHarmBeheads) == 0 && left("head", 500, kHarmDismembers) == 0 && left("head", 500, 0) == 0);
    CHECK(left("chest", 500, kHarmDismembers | kHarmBeheads) == 0);  // that joint is not in this body
    CHECK(left("arm", 500, kHarmDismembers, "hasDismemberment = false;") == 0);
    CHECK(left(nullptr, 500, kHarmDismembers) == 0);
    CHECK(left(nullptr, 500, kHarmGibs) == 10 && left(nullptr, 500, kHarmGibs, "hasDismemberment = false;") == 10);
    CHECK(left(nullptr, 500, kHarmGibs, "", false) == 0 && left("arm", 500, kHarmDismembers, "", false) == 0);
}

TEST(an_explosion_leaves_only_pieces) {
    Butcher r;
    CHECK(r.start(Butcher::man("man")));
    r.run(0.2);
    r.hit(nullptr, 500, kHarmGibs);
    CHECK(r.drawn(kBody) == 0 && r.drawn(kStub) == 0 && r.drawn(kChunk) == 2);
    r.hit(nullptr, 500, kHarmGibs);  // once is enough
    CHECK(r.drawn(kChunk) == 2 && r.logged("torn to pieces") == 1);
    r.run(16);
    CHECK(r.drawn(kChunk) == 0 && r.drawn(kBody) == 0);
}

TEST(what_a_body_lost_is_saved) {
    for (const bool all : {false, true}) {
        Butcher r;
        Story story(*r.assets.decls);
        story.newGame("game/test", "start");
        GameOptions o;
        o.story = &story;
        CHECK(r.start(Butcher::man("man"), o));
        r.run(0.2);
        r.hit(all ? nullptr : "head", 500, all ? kHarmGibs : kHarmBeheads);
        r.run(3);
        r.game->store();
        std::string error;
        CHECK(story.load(story.save(r.game->world()), error));
        CHECK(r.start(Butcher::man("man"), o));
        r.run(0.1);
        CHECK(r.bandit("man").dead());
        CHECK(all ? r.drawn(kBody) == 0 : r.drawn(kBody) == 1 && r.gone() == 2 && r.drawn(kStub) == 1);
        CHECK(r.drawn(kHead) == 0 && r.drawn(kChunk) == 0);
    }
}

// A second mesh in the stained skin shows where somebody was hit, and stays at that place of the body.
TEST(a_hit_leaves_a_wound) {
    constexpr uint32_t kStained = 8;
    Butcher r;
    CHECK(r.start(Butcher::man("man")));
    r.run(0.2);
    const auto twin = [&](DynamicFrame& frame) -> const DynamicInstance* {
        frame.clear();
        r.game->draw(frame);
        for (const DynamicInstance& i : frame.world)
            if (i.mesh == kStained) return &i;
        return nullptr;
    };
    DynamicFrame frame;
    r.hit("chest", 5, 0);
    CHECK(!twin(frame) && frame.wounds.empty());  // no such skin
    r.assets.models["test/man.md6"]->wounded = kStained;
    r.hit("chest", 0, 0);
    CHECK(!twin(frame));
    r.hit("chest", 5, 0);
    const DynamicInstance* i = twin(frame);
    CHECK(i && i->wounded && i->woundCount == 1 && frame.wounds.size() == 1);
    if (!i || frame.wounds.empty()) return;
    const Vec4 first = frame.wounds[0];
    CHECK(first.w > 5 && first.w < 16);
    CHECK(r.drawn(kBody) == 1);
    for (const DynamicInstance& other : frame.world)
        if (other.mesh == kBody) CHECK(!other.wounded && other.woundCount == 1 && other.firstJoint == i->firstJoint && other.jointCount == i->jointCount);
    // The joint takes it along: it is given for the stored pose, in which this body stands.
    const Vec3 chest = r.bandit("man").chest() - r.bandit("man").feet();
    CHECK_NEAR(double(first.z), double(chest.z), 3);
    r.hit("chest", 5, 0);
    i = twin(frame);
    CHECK(i && i->woundCount == 1 && frame.wounds[0].w > first.w);  // the same place
    r.hit("chest", 500, 0);
    r.run(1);
    CHECK(twin(frame));  // the dead keep them
}

TEST(blood_lands_behind_who_is_hit) {
    Butcher r;
    Scene scene;
    scene.materials.resize(2);
    scene.materials[1].albedoTexture = 0, scene.materials[1].alphaMode = AlphaMode::Blend;
    Mesh m;
    m.name = std::string(kSpriteMeshes) + "drops";
    m.submeshes.emplace_back();
    m.submeshes[0].material = 1;
    scene.meshes.push_back(m);
    r.assets.particles.addMark("drops"), r.assets.particles.bind(scene);
    CHECK(r.start(Butcher::man("man", "hurtSprayDecalParms = { decalMat = \"drops\"; lifetime = 3000; }") + entity("other", "idAI2", at(400, 300, 0) + "team = 1; health = 100;")));
    r.run(0.2);
    const auto marks = [&] {
        DynamicFrame frame;
        r.game->draw(frame);
        return std::count_if(frame.sprites.begin(), frame.sprites.end(), [](const Sprite& s) { return s.material == 1 && s.normal.z > 0.9f; });
    };
    const auto shoot = [&](const char* who, Vec3 way) { r.game->strikeBody(r.bandit(who), nullptr, 5, r.bandit(who).chest(), normalize(way), r.game->world().player(), kHarmHealth); };
    shoot("other", {1, 0, -1});
    CHECK(marks() == 0);
    for (int i = 0; i < 8; ++i) shoot("man", {1, 0, -1});  // the pellets of one shot
    CHECK(marks() == 1);
    r.run(0.2);
    shoot("man", {1, 0, 0});  // no wall there
    CHECK(marks() == 2);
    r.run(4);
    CHECK(marks() == 0);
}

// Things that break do so with the blast and the pieces that their decl names.
TEST(a_thing_breaks_into_burning_pieces) {
    Butcher r;
    r.files["breakable/breakable/tank"] = "{\n model models\\all.lwo\n bouncyness 0.1\n gravity 0 0 -1000\n maxSimulationTime 3\n trail {\n pieces { 1 }\n particleTrail test/fire\n trailSpacing 4\n minTrailVelocity 0\n duration 2\n }\n"
                                          " explosion {\n position 0 0 0\n radius 100\n fx Test/Blast\n }\n}";
    const auto two = [](const std::string&) { return std::vector<BrokenPiece>{Mat4::translation({0, 0, 20}), Mat4::translation({0, 0, 60})}; };
    const BreakDef& d = r.assets.breakables["breakable/tank"] = readBreakable(*r.assets.decls, "Breakable/Tank", two);
    CHECK(d.pieces.size() == 2 && d.blast == "test/blast" && d.gravity == 1000 && d.bounce == 0.1f && d.seconds == 3);
    if (d.pieces.size() != 2) return;
    CHECK(d.pieces[0].trail == "test/fire" && d.pieces[0].trailEvery == 4 && d.pieces[0].trailFor == 2 && !d.pieces[0].trails && d.pieces[1].trail.empty());
    CHECK(readBreakable(*r.assets.decls, "nothing", two).pieces.empty() && readBreakable(*r.assets.decls, "", {}).blast.empty());
    FxDef blast;
    std::string error;
    CHECK(parseFx("{\n FXVersion 1\n {\n startCondition FX_NONE\n particle \"test/puff\"\n duration 1\n }\n}", blast, error));
    r.assets.effectDecls.add("test/blast", std::move(blast));
    ParticleDef puff;
    CHECK(parseParticle("{\n \"stage\" {\n count 10\n material m\n time constant \"1.0\"\n sizeX constant \"5.0\"\n }\n}", {}, puff, error));
    for (ParticleStage& s : puff.stages) s.sceneMaterial = 0;
    r.assets.particles.put("test/puff", std::move(puff));
    std::string level;
    for (const auto& [name, x] : {std::pair<const char*, float>{"one", 400.0f}, {"two", 440.0f}, {"far", 900.0f}}) level += entity(name, "idProp_Breakable", at(x, 0, 0) + "health = 10; breakable = \"breakable/tank\";\n");
    CHECK(r.start(level));
    World& w = r.game->world();
    const auto seen = [&] {
        DynamicFrame frame;
        r.game->draw(frame);
        return frame.sprites.size();
    };
    CHECK(r.drawn(kChunk) == 0 && seen() == 0);
    w.activateByName("one", w.player()), r.run(0.35);
    CHECK(r.drawn(kChunk) == 2);
    const size_t once = seen();
    CHECK(once > 1 && once < 6);
    w.activateByName("two", w.player()), r.run(0.05);  // beside it: pieces, but no more smoke
    CHECK(r.drawn(kChunk) == 4);
    const size_t beside = seen();
    CHECK(beside <= once + 1);
    w.activateByName("far", w.player()), r.run(0.35);
    CHECK(r.drawn(kChunk) == 6 && seen() >= beside + 5);  // three more of the first, and all of its own
    r.run(6);
    CHECK(r.drawn(kChunk) == 0 && seen() == 0);
}

// A weapon that lies about is seen until it is taken.
TEST(what_has_joints_lies_about_too) {
    Butcher r;
    const std::string gun = "renderModelInfo = { model = \"test/man.md6\"; scale = { x = 2; } }\n";
    CHECK(r.start(entity("gun", "idProp_Moveable", at(300, 0, 0) + gun) + entity("other", "idMover", at(300, 90, 0) + gun)));
    const int with = r.drawn(kBody);
    World& w = r.game->world();
    if (Entity* e = w.find("gun")) w.remove(e->id);
    r.run(0.1);
    CHECK(with > 0 && r.drawn(kBody) == with - 1);
}

// A case in the left hand goes with the hand: the level has it where that is while the arms are spread.
TEST(what_is_tied_to_a_hand_goes_with_it) {
    for (const char* const joint : {"hand", "", "tail"}) {
        Rig r;
        const auto m = std::make_shared<CharacterModel>();
        m->def = "test/man.md6", m->meshName = m->def, m->mesh = kBody;
        Skeleton& s = m->model.skeleton;
        s.names = {"origin", "hand"}, s.parents = {-1, 0};
        s.bind = {{{}, {}, {1, 1, 1}}, {{}, {0, 40, 55}, {1, 1, 1}}};
        s.inverseBind = {toMatrix(RigidTransform{}), toMatrix(RigidTransform{{}, {0, -40, -55}})};
        r.assets.models[m->def] = m;
        // It hangs down, and is turned: what was to the left of the hand is below it.
        r.assets.anims = [](const Md6Def&, const std::string&, size_t) { return makeClip("stand", 30, {0, 15, 30}, {0, 15, 30}, axisAngle({1, 0, 0}, -kPi / 2)); };
        CHECK(r.start(entity("man", "idAI2", at(400, 0, 0) + facing(-1, 0) + "team = 1; health = 100; renderModelInfo = { model = \"test/man.md6\"; }\n") +
                      entity("case", "idMover", at(400, -48, 55) + "bindInfo = { bindParent = \"MAN\"; bindToJoint = \"" + joint + "\"; }\n")));
        r.run(0.5);
        const Entity* const c = r.game->world().find("case");
        CHECK(c);
        if (!c) return;
        const Vec3 on = r.bandit("man").feet();
        const bool held = std::string(joint) == "hand";
        CHECK_NEAR(double(c->origin.y - on.y), held ? -15 : -48, 0.5);
        CHECK_NEAR(double(c->origin.z - on.z), held ? 22 : 55, 0.5);
        CHECK(held ? c->axis.y.z > 0.99f : c->axis.y.y > 0.99f);
    }
}

// A heap that is searched falls apart.
TEST(a_heap_falls_apart_when_it_is_searched) {
    Butcher r;
    r.files["breakable/breakable/bones"] = "{\n model models/all.lwo\n}";
    r.assets.breakables["breakable/bones"] = readBreakable(*r.assets.decls, "breakable/bones", [](const std::string&) { return std::vector<BrokenPiece>{Mat4::translation({0, 0, 20})}; });
    CHECK(r.start(entity("heap", "idProp_BreakableLoot", at(300, 0, 0) + "effectsDef = { parts = { num = 1; item[0] = \"breakable/bones\"; } }\n")));
    World& w = r.game->world();
    Entity* heap = w.find("heap");
    CHECK(heap && heap->logic);
    if (!heap || !heap->logic) return;
    heap->logic->use(w, *heap, w.player()), r.run(0.1);
    CHECK(r.drawn(kChunk) == 1 && !w.find("heap"));
}

// A board that falls on its end does not stay standing there.
TEST(boards_lie_down) {
    Rig r;
    CHECK(r.start(""));
    Tumbling t;
    t.at = t.before = r.game->playerFeet() + Vec3{100, 0, 60}, t.half = {20, 4, 1}, t.radius = 0.5f;
    t.axis = {{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}};
    const float floor = r.game->playerFeet().z;
    TraceHit hit;
    for (int i = 0; i < 300; ++i) {
        t.step(r.game->solids(), 1 / 60.0f, hit);
        CHECK(t.at.z > floor);
    }
    CHECK(t.rests && std::fabs(t.axis.z.z) > 0.999f && std::fabs(length(t.axis.x) - 1) < 0.01f && std::fabs(dot(t.axis.x, t.axis.y)) < 0.01f);
    CHECK_NEAR(double(t.at.z - floor), 1, 0.3);
}
