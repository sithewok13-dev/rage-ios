// Bodies that come apart. The body, its pieces and the decls are made up.
#include "engine/game/play/gore.h"
#include "engine/game/play/tests/rig.h"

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
        files["breakable/breakable/all"] = "{ model models\\all.lwo\ndecal { materials { marks/red }\npieces { 2 9 }\nminSizeX 10\nmaxSizeX 20 }\ntrail { pieces { 1 } } }";
        files["breakable/breakable/arm"] = "{ model models/arm.lwo }";
        files["entitydef/prop/head"] = "{ edit = { renderModelInfo = { model = \"models/head.lwo\"; } } }";
        assets.gore["test"] = readGore(*assets.decls, "test", [](const std::string& model) {
            return model == "models/all.lwo" ? std::vector<Mat4>{Mat4::translation({0, 0, 20}), Mat4::translation({0, 0, 60})} : model == "models/arm.lwo" ? std::vector<Mat4>{Mat4::translation({0, 0, 50})} : std::vector<Mat4>();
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
