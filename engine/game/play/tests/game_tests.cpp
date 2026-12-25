// Tests of the playable level. The level, the decls and the script here are made up.
#include "tests/check.h"

#include "engine/game/play/game.h"
#include "engine/game/play/game_sound.h"

using namespace rage;
using namespace rage::game;

namespace {

struct Box {
    Vec3 min, max;
    uint32_t contents = 3;  // solid and opaque
};

BcmModel boxes(const std::vector<Box>& list) {
    static const int corners[6][4] = {{0, 2, 6, 4}, {1, 5, 7, 3}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 6, 7, 5}};
    BcmModel m;
    m.chunks.emplace_back();
    BcmChunk& c = m.chunks[0];
    for (const Box& b : list) {
        const uint16_t first = uint16_t(c.vertices.size());
        BcmMaterial material;
        material.contents = b.contents;
        c.materials.push_back(material);
        for (int i = 0; i < 8; ++i) c.vertices.push_back({i & 1 ? b.max.x : b.min.x, i & 2 ? b.max.y : b.min.y, i & 4 ? b.max.z : b.min.z});
        for (const auto& face : corners) {
            BcmPolygon p{};
            p.material = uint8_t(c.materials.size() - 1), p.numEdges = 4, p.firstEdge = uint16_t(c.edgeRefs.size());
            for (int k = 0; k < 4; ++k) {
                c.edgeRefs.push_back(uint16_t(c.edges.size()));
                c.edges.push_back({{uint16_t(first + face[k]), uint16_t(first + face[(k + 1) % 4])}});
            }
            for (int i = 0; i < 3; ++i) p.min[i] = int16_t(b.min[i]), p.max[i] = int16_t(b.max[i]);
            c.polygons.push_back(p);
        }
        for (int i = 0; i < 3; ++i) {
            c.bounds.min[i] = c.materials.size() == 1 ? b.min[i] : std::min(c.bounds.min[i], b.min[i]);
            c.bounds.max[i] = c.materials.size() == 1 ? b.max[i] : std::max(c.bounds.max[i], b.max[i]);
        }
    }
    BcmNode leaf;
    leaf.numPolygons = uint16_t(c.polygons.size());
    for (size_t i = 0; i < c.polygons.size(); ++i) c.refs.push_back(uint16_t(i));
    c.nodes.push_back(leaf);
    m.bounds = c.bounds;
    m.chunkInfo.push_back({c.bounds, 0, 0});
    return m;
}

std::string entity(const std::string& name, const std::string& cls, const std::string& edit, const std::string& inherit = "none") {
    return "entity {\nentityDef " + name + " {\ninherit = \"" + inherit + "\"; class = \"" + cls + "\"; expandInheritance = false; edit = {\n" + edit + "\n}\n}\n}\n";
}
std::string at(int x, int y, int z) {
    return "spawnPosition = { x = " + std::to_string(x) + "; y = " + std::to_string(y) + "; z = " + std::to_string(z) + "; }\n";
}
std::string target(const std::string& name) { return "targets = { num = 1; item[0] = \"" + name + "\"; }\n"; }
std::string facing(int x, int y) {
    return "spawnOrientation = { mat = { mat[0] = { x = " + std::to_string(x) + "; y = " + std::to_string(y) + "; } mat[1] = { x = " + std::to_string(-y) + "; y = " +
           std::to_string(x) + "; } } }\n";
}
std::string carries(const std::string& weapon) { return "startingInventory = { num = 1; item[0] = { inventoryDecl = \"" + weapon + "\"; } }\n"; }

// A floor with a wall at x = 2000. No models, animations or path data: everything must also do without.
struct Rig {
    std::map<std::string, std::string> files;
    GameAssets assets;
    std::unique_ptr<Game> game;
    std::string error;
    std::vector<std::string> log;

    explicit Rig(std::vector<Box> level = {}) {
        level.push_back({{-5000, -5000, -50}, {5000, 5000, 0}});
        level.push_back({{2000, -5000, 0}, {2050, 5000, 500}});
        assets.map = "game/test";
        assets.solids.build(boxes(level));
        assets.decls = std::make_shared<DeclLibrary>([this](const std::string& type, const std::string& name, std::string& text) {
            const auto it = files.find(type + "/" + name);
            if (it == files.end()) return false;
            text = it->second;
            return true;
        });
        assets.volumes = [](const std::string& name, ClipVolume& v) {
            if (name != "test/box") return false;
            v.pieces.push_back({{{-50, -50, 0}, {50, 50, 100}}, {}});
            return true;
        };
        assets.shapes = [](const std::string& name) -> std::shared_ptr<const SolidShape> {
            return name == "test/leaf" ? makeShape(boxes({{{0, -4, 0}, {60, 4, 120}}})) : name == "test/crate" ? makeShape(boxes({{{-30, -30, 0}, {30, 30, 90}}})) : nullptr;
        };
        files["entitydef/none"] = "{ edit = { } }";
        files["weapon/weapon/pistol"] =
            "{ edit = { initialAmmoDecl = \"ammo/a\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/a\"; clipSize = 6; } }"
            " firingInterval = 200; maxRange = 4000; ironSightZoom = { zoomedFOV = 60; zoomTime = 100; } } }";
        files["weapon/weapon/rifle"] =
            "{ edit = { initialAmmoDecl = \"ammo/r\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/r\"; clipSize = 30; } }"
            " firingInterval = 100; initialBurstMode = \"BURSTMODE_FULLAUTO\"; } }";
        files["weapon/weapon/club"] = "{ edit = { initialAmmoDecl = \"ammo/c\"; } }";
        files["ammo/ammo/a"] = "{ edit = { projectileDecl = \"a\"; } }";
        files["ammo/ammo/r"] = "{ edit = { projectileDecl = \"r\"; } }";
        files["ammo/ammo/c"] = "{ edit = { projectileDecl = \"c\"; } }";
        files["projectile/a"] = "{ edit = { damageDecl = \"a\"; fireSound = \"bang\"; } }";
        files["projectile/r"] = "{ edit = { damageDecl = \"r\"; } }";
        files["projectile/c"] = "{ edit = { damageDecl = \"c\"; } }";
        files["damage/a"] = "{ edit = { maxDamage = 25; } }";
        files["damage/r"] = "{ edit = { maxDamage = 9; } }";
        files["damage/c"] = "{ edit = { maxDamage = 20; isMelee = true; } }";
    }
    bool start(const std::string& entities, GameOptions o = {}) {
        assets.entities = "Version 3\n" + entity("start", "idPlayerStart", at(0, 0, 10)) + entities;
        game = std::make_unique<Game>(assets);
        o.trace = true;
        const bool ok = game->start(o, error);
        if (!ok) std::printf("%s\n", error.c_str());
        return ok;
    }
    void run(double seconds, GameInput in = {}) {
        for (int n = int(seconds * 60 + 0.5); n > 0; --n) {
            game->step(in);
            in.yaw = in.pitch = 0;
            for (std::string& l : game->takeLog()) log.push_back(std::move(l));
        }
    }
    // Turns to a point and pulls the trigger once.
    void shoot(Vec3 p) {
        const Vec3 d = p - game->playerEye();
        GameInput in;
        in.yaw = std::remainder(std::atan2(d.y, d.x) - game->yaw(), 2 * kPi);
        in.pitch = std::atan2(d.z, std::sqrt(d.x * d.x + d.y * d.y)) - game->pitch();
        run(1 / 60.0, in);
        in = {};
        in.fire = true;
        run(1 / 60.0, in);
        run(0.3);
    }
    int logged(const std::string& part) const {
        int n = 0;
        for (const std::string& l : log) n += l.find(part) != std::string::npos;
        return n;
    }
    Bandit& bandit(const std::string& name) {
        for (const auto& b : game->bandits())
            if (game->world().get(b->entity())->name == name) return *b;
        static std::unique_ptr<Bandit> none;
        CHECK(!"no such bandit");
        std::abort();
    }
};

GameInput forward(bool sprint = false) {
    GameInput in;
    in.forward = 1, in.sprint = sprint;
    return in;
}

}  // namespace

TEST(player_walks_sprints_crouches_and_jumps) {
    Rig r({{{-500, 300, 60}, {500, 700, 70}}});  // a ceiling at knee height off to the left
    CHECK(r.start(""));
    CHECK(r.game->playerGrounded() && r.game->playerAlive());
    CHECK_NEAR(r.game->playerFeet().z, 0, 0.5);
    r.run(1, forward());
    const float walked = r.game->playerFeet().x;
    CHECK(walked > 150 && walked < 205);
    r.run(1, forward(true));
    CHECK(r.game->playerFeet().x - walked > 260);
    r.run(0.5);
    GameInput jump;
    jump.jump = true;
    float top = 0;
    for (int i = 0; i < 60; ++i) r.run(1 / 60.0, jump), top = std::max(top, r.game->playerFeet().z);
    CHECK(top > 35 && top < 50 && r.game->playerGrounded());  // once per press
    // Under the ceiling only crouched, and no standing up below it.
    r.game->placePlayer({0, 200, 0}, kPi / 2);
    r.run(2, forward());
    CHECK(r.game->playerFeet().y < 300);
    GameInput low = forward();
    low.crouch = true;
    r.run(2, low);
    CHECK(r.game->playerFeet().y > 310 && r.game->playerCrouching());
    r.run(0.2);
    CHECK(r.game->playerCrouching());
    // Walls stop.
    r.game->placePlayer({1800, 0, 0}, 0);
    r.run(3, forward(true));
    CHECK(r.game->playerFeet().x < 2000);
}

TEST(doors_and_props_block_until_they_move) {
    const std::string leaf = "clipModelInfo = { clipModelName = \"test/leaf\"; } renderModelInfo = { model = \"test/leaf\"; }\n";
    const std::string crate = "clipModelInfo = { clipModelName = \"test/crate\"; } renderModelInfo = { model = \"test/crate\"; } solid = true;\n";
    Rig r({{{100, -500, 0}, {110, -30, 200}}, {{100, 30, 0}, {110, 500, 200}}});  // a wall with a doorway
    CHECK(r.start(entity("door", "idDoor_Parametric", at(105, -30, 0) + facing(0, 1) + leaf) + entity("crate", "idDynamicEntity", at(-200, 0, 0) + crate) +
                  entity("away", "idTarget_Remove", target("crate"))));
    CHECK(r.game->solids().movingCount() == 2);
    r.run(1.5, forward());
    CHECK(r.game->playerFeet().x < 100);
    CHECK(!r.game->solids().sees({50, 0, 50}, {200, 0, 50}));
    r.run(0.1);
    CHECK(r.game->useTarget() != kNoEntity && r.game->hud().prompt == "Open");
    GameInput use;
    use.use = true;
    r.run(1.5, use);
    CHECK(r.game->solids().sees({50, 0, 50}, {200, 0, 50}));
    r.run(1.5, forward());
    CHECK(r.game->playerFeet().x > 150);
    // The crate goes when the level takes it away.
    r.game->placePlayer({-60, 0, 0}, kPi);
    r.run(1, forward());
    CHECK(r.game->playerFeet().x > -170);
    r.game->world().activateByName("away", kNoEntity);
    r.run(1.5, forward());
    CHECK(r.game->playerFeet().x < -220);
}

TEST(jumping_works_uphill_and_when_wedged) {
    struct Slope : SolidQuery {
        Vec3 n = normalize(Vec3{-0.4f, 0, 1});
        bool deepest(const Capsule& c, Vec3 feet, float tolerance, Contact& out) const override {
            out.normal = out.faceNormal = n;
            out.depth = c.radius - dot(n, feet + Vec3{0, 0, c.radius});
            return out.depth > tolerance;
        }
        bool support(const Capsule& c, Vec3 feet, float reach, float) const override { return c.radius + reach > dot(n, feet + Vec3{0, 0, c.radius}); }
    } slope;
    CharacterMotion up;
    MotionTuning t;
    t.capsule.radius = 16, t.capsule.height = 88, t.stepHeight = 20, t.gravity = 1066, t.walkSpeed = 200;
    up.feet = {0, 0, 5};
    for (int i = 0; i < 60; ++i) up.step(1 / 60.0f, {200, 0, 0}, 0, t, slope);
    CHECK(up.grounded);
    up.step(1 / 60.0f, {200, 0, 0}, 300, t, slope);
    for (int i = 0; i < 5; ++i) up.step(1 / 60.0f, {200, 0, 0}, 0, t, slope), CHECK(!up.grounded);
    for (int i = 0; i < 60; ++i) up.step(1 / 60.0f, {200, 0, 0}, 0, t, slope);
    CHECK(up.grounded);

    // Held up by the edges of two blocks, over nothing that can be stood on.
    struct Funnel : SolidQuery {
        bool deepest(const Capsule& c, Vec3 feet, float tolerance, Contact& out) const override {
            // Two walls that lean away from each other and meet at z = 0.
            const float s = 0.5f, n = std::sqrt(1 - s * s);
            const float ball = feet.z + c.radius;
            float best = tolerance;
            bool found = false;
            for (float side : {-1.0f, 1.0f}) {
                const Vec3 normal{-side * n, 0, s};
                const float depth = c.radius - (normal.x * feet.x + normal.z * ball);
                if (depth > best) best = depth, out.depth = depth, out.normal = out.faceNormal = normal, found = true;
            }
            return found;
        }
        bool support(const Capsule&, Vec3, float, float) const override { return false; }
    } funnel;
    CharacterMotion m;
    m.feet = {0, 0, 60};
    m.step(1 / 60.0f, {}, 0, t, funnel);
    CHECK(!m.canJump());
    for (int i = 0; i < 60; ++i) m.step(1 / 60.0f, {}, 0, t, funnel);
    CHECK(!m.grounded && m.canJump());
    const float z = m.feet.z;
    m.step(1 / 60.0f, {}, 300, t, funnel);
    m.step(1 / 60.0f, {}, 0, t, funnel);
    CHECK(m.feet.z > z + 5 && !m.canJump());
}

TEST(things_cannot_be_used_through_what_covers_them) {
    const std::string crate = "clipModelInfo = { clipModelName = \"test/crate\"; } renderModelInfo = { model = \"test/crate\"; } solid = true;\n";
    Rig r;
    CHECK(r.start(entity("line", "idProp_Zipline", at(130, 0, 80) + "ziplinePathParams = { travelPath = \"way\"; }") + entity("cover", "idDynamicEntity", at(60, 0, 20) + crate) +
                  entity("way", "idSplinePath", "controlPoints = { num = 2; item[0] = { x = 130; y = 0; z = 100; } item[1] = { x = 900; y = 0; z = 100; } }") +
                  entity("away", "idTarget_Remove", target("cover"))));
    GameInput use;
    use.use = true;
    r.run(0.1);
    CHECK(r.game->useTarget() == kNoEntity && r.game->hud().prompt.empty());
    r.run(0.1, use);
    CHECK(!r.game->riding());
    r.game->world().activateByName("away", kNoEntity);
    r.run(0.1);
    CHECK(r.game->useTarget() != kNoEntity);
    r.run(0.1, use);
    CHECK(r.game->riding());
}

TEST(bandits_fall_when_the_floor_goes) {
    const std::string crate = "clipModelInfo = { clipModelName = \"test/crate\"; } renderModelInfo = { model = \"test/crate\"; } solid = true;\n";
    Rig r;
    CHECK(r.start(entity("crate", "idDynamicEntity", at(800, 0, 0) + crate) + entity("guy", "idAI2", at(800, 0, 92) + facing(1, 0) + carries("weapon/club")) +
                  entity("away", "idTarget_Remove", target("crate"))));
    r.run(1);
    CHECK(r.bandit("guy").feet().z > 85);
    r.game->world().activateByName("away", kNoEntity);
    r.run(1.5);
    CHECK_NEAR(r.bandit("guy").feet().z, 0, 1);
}

TEST(respawning_keeps_low_and_keeps_the_end) {
    Rig r({{{-300, 300, 60}, {300, 900, 70}}});  // a ceiling one has to crouch under
    r.files["job/m"] = "{ edit = { } }";
    r.assets.playerStart = "begin";
    CHECK(r.start(entity("begin", "idPlayerStart", at(0, 0, 0) + target("accept")) + entity("accept", "idTarget_Job", "jobDecl = \"m\"; action = \"TARGETJOB_ACCEPTED\";") +
                  entity("ready", "idTarget_Job", "jobDecl = \"m\"; action = \"TARGETJOB_READYTOTURNIN\";")));
    GameInput low = forward();
    low.crouch = true;
    r.game->placePlayer({0, 200, 0}, kPi / 2);
    r.run(3, low);
    low.forward = 0;
    r.run(6, low);  // long enough to be a place to come back to
    const Vec3 safe = r.game->playerFeet();
    CHECK(safe.y > 350);
    r.game->world().activateByName("ready", kNoEntity);
    r.run(0.1, low);
    CHECK(r.game->phase() == Game::Phase::Complete);
    r.game->world().damage(r.game->world().player(), 1e6f, kNoEntity);
    r.run(0.1, low);
    CHECK(r.game->phase() == Game::Phase::Dead);
    r.game->respawn();
    CHECK(r.game->phase() == Game::Phase::Complete && r.game->playerCrouching());
    r.run(0.5);
    CHECK_NEAR(length(r.game->playerFeet() - safe), 0, 1);
}

TEST(effects_end_in_time) {
    Rig r;
    CHECK(r.start(""));
    r.assets.effects.glow = r.assets.effects.mark = r.assets.effects.streak = 0;
    DynamicFrame frame;
    TraceHit wall;
    wall.position = {100, 0, 50}, wall.normal = {-1, 0, 0};
    r.game->impact(wall);  // lasts longer than the flash after it
    r.run(0.1);
    r.game->draw(frame);
    const size_t before = frame.world.size();
    r.game->flash({100, 0, 50}, 20);
    r.game->draw(frame);
    CHECK(frame.world.size() > before);
    r.run(0.1);
    r.game->draw(frame);
    CHECK(frame.world.size() == before);
}

TEST(gun_fires_reloads_and_runs_dry) {
    WeaponDef d;
    d.clipSize = 3, d.interval = 0.1f, d.spread = 0.01f, d.spreadPerShot = 0.02f, d.spreadMax = 0.03f, d.zoomSeconds = 0.1f, d.zoomSpread = 0.5f, d.zoomFov = 1;
    Gun g;
    g.equip(d, 9, 4, 0.5f);
    CHECK(g.clip() == 3 && g.reserve() == 4);
    const float dt = 1 / 60.0f;
    int fired = 0;
    for (int i = 0; i < 60; ++i) fired += g.step(dt, true, false, false).fired;
    CHECK(fired == 1 && g.clip() == 2);  // holding the trigger is one shot
    const float rest = g.spread(false, 0);
    g.step(dt, false, false, false);
    g.step(dt, true, false, false);
    CHECK(g.spread(false, 0) > rest);
    for (int i = 0; i < 20; ++i) g.step(dt, false, false, true);
    CHECK(g.zoom() == 1);
    CHECK(!g.step(dt, false, false, false).fired);
    CHECK(g.step(dt, false, true, false).reloadStarted && g.reloading());
    bool done = false;
    for (int i = 0; i < 40; ++i) done |= g.step(dt, false, false, false).reloadDone;
    CHECK(done && g.clip() == 3 && g.reserve() == 2);
    // Empty it for good.
    for (int i = 0; i < 600; ++i) fired += g.step(dt, i % 12 == 0, false, false).fired;
    CHECK(fired == 1 + 5 && g.clip() == 0 && g.reserve() == 0);
    CHECK(g.step(dt, true, false, false).dry);

    std::mt19937 rng(3);
    float widest = 0;
    for (int i = 0; i < 500; ++i) widest = std::max(widest, std::acos(clampf(dot(spreadDirection({0, 0, 1}, 0.1f, rng), {0, 0, 1}), -1, 1)));
    CHECK(widest <= 0.1001f && widest > 0.08f);
}

TEST(weapons_come_from_decls) {
    Rig r;
    WeaponDef w;
    CHECK(readWeapon(*r.assets.decls, "weapon/pistol", w) && w.clipSize == 6 && !w.melee && w.damage == 25 && w.shotSound == "bang");
    CHECK_NEAR(w.interval, 0.2, 1e-5);
    CHECK_NEAR(w.zoomFov, radians(60), 1e-5);
    CHECK(readWeapon(*r.assets.decls, "weapon/rifle", w) && w.automatic);
    CHECK(readWeapon(*r.assets.decls, "weapon/club", w) && w.melee);
    CHECK(!readWeapon(*r.assets.decls, "weapon/none", w));
}

TEST(hit_boxes_tell_body_parts_apart) {
    std::vector<HitBox> body(2);
    body[0].joint = 0, body[0].box = {{-10, -10, 0}, {10, 10, 60}}, body[0].damageGroup = "torso";
    body[1].joint = 1, body[1].box = {{-6, -6, 0}, {6, 6, 14}}, body[1].damageGroup = "head";
    std::vector<JointMatrix> joints(2);
    joints[1] = toMatrix(RigidTransform{Quat(), {0, 0, 62}});
    BodyHit h;
    CHECK(hitBody(body, joints, {-100, 0, 30}, {100, 0, 30}, h) && h.box->damageGroup == "torso");
    CHECK_NEAR(h.fraction, 0.45, 1e-4);
    h = {};
    CHECK(hitBody(body, joints, {-100, 0, 70}, {100, 0, 70}, h) && h.box->damageGroup == "head");
    h = {};
    CHECK(!hitBody(body, joints, {-100, 0, 90}, {100, 0, 90}, h));
    CHECK(!hitBody(body, joints, {-100, 0, 30}, {-20, 0, 30}, h));  // stops short
    body[1].joint = 7;  // no such joint
    h = {};
    CHECK(!hitBody(body, joints, {-100, 0, 70}, {100, 0, 70}, h));
}

TEST(a_bandit_notices_shoots_and_dies) {
    Rig r({{{400, -2000, 0}, {420, 100, 300}}});  // hides the bandit from the start
    GameOptions o;
    o.damageToPlayer = 0.2f;
    CHECK(r.start(entity("guy", "idAI2", at(800, 0, 0) + facing(-1, 0) + "health = 60;" + carries("weapon/rifle")), o));
    Bandit& b = r.bandit("guy");
    r.run(3);
    CHECK(b.state() == Bandit::State::Idle);
    r.game->placePlayer({600, 0, 0}, kPi);
    r.run(4);
    CHECK(b.fighting());
    CHECK(r.game->hud().health < 100 && r.logged("Damaged player1 by guy") > 0);
    CHECK(r.game->hud().hurt > 0 && std::fabs(std::fabs(r.game->hud().hurtYaw) - kPi) < 0.6f);  // from behind
    const int clip = r.game->hud().clip;
    for (int i = 0; i < 12 && !b.dead(); ++i) r.shoot(b.chest());
    CHECK(b.dead() && r.game->hud().kills == 1 && r.game->hud().clip < clip);
    const float health = r.game->hud().health;
    r.run(2);
    CHECK(r.game->hud().health >= health);
    // What it had on it.
    const int rounds = r.game->hud().clip + r.game->hud().reserve;
    r.game->placePlayer(b.feet(), 0);
    r.run(0.2);
    CHECK(r.game->hud().clip + r.game->hud().reserve > rounds);
}

TEST(a_shot_calls_bandits_and_clubs_need_reach) {
    Rig r;
    CHECK(r.start(entity("guy", "idAI2", at(900, 0, 0) + facing(1, 0) + "health = 1000;" + carries("weapon/club"))));
    Bandit& b = r.bandit("guy");
    r.run(2);
    CHECK(b.state() == Bandit::State::Idle);  // looks the other way
    r.shoot({0, 900, 50});
    r.run(1);
    CHECK(b.fighting() && r.game->hud().health == 100);
    r.run(6);
    CHECK(length(b.feet() - r.game->playerFeet()) < 120);
    CHECK(length(b.feet() - r.game->playerFeet()) > 25);  // no walking through each other
    CHECK(r.game->hud().health < 100);
}

TEST(player_dies_and_comes_back) {
    Rig r;
    GameOptions o;
    o.damageToPlayer = 10;
    CHECK(r.start(entity("guy", "idAI2", at(500, 0, 0) + facing(-1, 0) + carries("weapon/rifle")), o));
    for (int i = 0; i < 60 * 10 && r.game->playerAlive(); ++i) r.run(1 / 60.0);
    CHECK(r.logged("Died player1") == 1 && r.game->phase() == Game::Phase::Dead && r.game->hud().dead);
    for (int i = 0; i < 60 * 10 && r.logged("respawn") < 1; ++i) r.run(1 / 60.0);
    CHECK(r.logged("respawn") == 1 && r.game->playerAlive() && r.game->phase() == Game::Phase::Playing && r.game->hud().health == 100);
    CHECK_NEAR(r.game->playerFeet().x, 0, 1);
    CHECK(!r.bandit("guy").fighting());
    // Falling out of the world is no way out either.
    r.game->placePlayer({20000, 0, 0}, 0);
    r.run(9);
    CHECK(r.logged("respawn") >= 2 && std::fabs(r.game->playerFeet().x) < 5000);
}

TEST(mission_is_tracked_to_its_end) {
    Rig r;
    r.files["job/m"] =
        "{ edit = { jobNameId = \"#str_name\"; jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
    r.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; } }";
    CHECK(r.assets.strings.load("{ \"#str_name\" \"The Job\" \"#str_go\" \"Go there\" }") == 2);
    r.assets.playerStart = "begin";
    const std::string level = entity("begin", "idPlayerStart", at(0, 0, 0) + target("accept")) +
                              entity("accept", "idTarget_Job", "jobDecl = \"m\"; action = \"TARGETJOB_ACCEPTED\";") +
                              entity("ready", "idTarget_Job", "jobDecl = \"m\"; action = \"TARGETJOB_READYTOTURNIN\";") +
                              entity("guy", "idAI2", at(1500, 0, 0) + facing(1, 0) + "health = 20; aiEditable = { death = { trigger = \"ready\"; } }" + carries("weapon/club"));
    CHECK(r.start(level));
    r.run(0.1);
    HudState h = r.game->hud();
    CHECK(h.objective == "Go there" && h.title == "The Job" && !h.complete);
    for (int i = 0; i < 30 && !r.bandit("guy").dead(); ++i) r.shoot(r.bandit("guy").chest());
    r.run(0.1);
    h = r.game->hud();
    CHECK(h.complete && r.game->phase() == Game::Phase::Complete && !h.title.empty() && h.kills == 1);
    // One may walk on, and start over.
    const float x = r.game->playerFeet().x;
    r.run(0.5, forward());
    CHECK(r.game->playerFeet().x != x);
    CHECK(r.game->start({}, r.error) && r.game->phase() == Game::Phase::Playing && r.game->hud().kills == 0);
}

TEST(cinematics_pass_quickly_and_fire_their_triggers) {
    Rig r;
    r.assets.films = [](const std::string&, const std::string& name, GameAssets::Film& f) {
        f.seconds = 30, f.triggers = {{10, "crate"}};
        return name == "scene";
    };
    CHECK(r.start(entity("camera", "idFuncCameraAnimated", "animation = \"scene\"; anim = \"scene\"; playAnim = \"scene\";") +
                  entity("crate", "idDynamicEntity", at(500, 0, 0))));
    r.game->world().emit(Event::Type::CinematicStarted, r.game->world().find("camera")->id, r.game->world().player(), "scene");
    r.run(0.1, forward());
    CHECK(r.game->phase() == Game::Phase::Cinematic);
    r.run(8);
    CHECK(r.game->phase() == Game::Phase::Playing && r.game->hud().fade < 0.1f && r.logged("crate") > 0);
    CHECK(r.game->world().seconds() > 30);  // the level lived through all of it
}

TEST(scripts_send_movers_along_splines) {
    const std::string script =
        "/* void old::init() { self.time( 9 ); } */\nobject ship { void init(); void onTrigger( entity e ); };\n"
        "void ship::init() {\n\tself.time( 10 );  // slow\n\tself.accelTime( 2 );\n\tself.decelTime( 1 );\n}\n"
        "void ship::onTrigger( entity e ) {\n\twhile( true ) { self.startSpline( $lane ); sys.waitFor( self ); }\n}\n"
        "void lamp::init() { self.time( 3 ); }\nvoid main() { }\n";
    const auto flights = readFlights(script);
    CHECK(flights.size() == 1 && flights.count("ship"));
    const Flight f = flights.empty() ? Flight() : flights.begin()->second;
    CHECK(f.path == "lane" && f.seconds == 10 && f.accelerate == 2 && f.brake == 1);
    CHECK(flightProgress(f, 0) == 0 && flightProgress(f, 10) == 1);
    for (float t = 0.1f; t < 10; t += 0.1f) CHECK(flightProgress(f, t) > flightProgress(f, t - 0.1f));
    for (size_t n = 0; n < script.size(); ++n) readFlights(script.substr(0, n));  // cut off anywhere

    const Curve c({{0, 0, 0}, {100, 0, 0}, {100, 100, 0}});
    CHECK(c.length() > 170 && c.length() < 230);
    CHECK_NEAR(c.point(1e9f).y, 100, 0.01);
    CHECK_NEAR(c.direction(0).x, 1, 0.1);
    CHECK(Curve().empty() && Curve().length() == 0);

    Rig r;
    r.assets.flights = flights;
    CHECK(r.start(entity("boat", "idMover", at(0, 500, 50) + "scriptObject = { type = \"ship\"; }") +
                  entity("lane", "idSplinePath", "controlPoints = { num = 2; item[0] = { x = 0; y = 500; z = 40; } item[1] = { x = 1000; y = 500; z = 40; } }") +
                  entity("rider", "idAI2", at(0, 540, 60) + "bindInfo = { bindParent = \"boat\"; }" + carries("weapon/club"))));
    r.game->world().activateByName("boat", r.game->world().player());
    r.run(5);
    const Entity* boat = r.game->world().find("boat");
    CHECK(boat->origin.x > 300 && boat->origin.x < 700);
    CHECK_NEAR(boat->origin.z, 50, 0.5);
    CHECK_NEAR(r.bandit("rider").feet().x, boat->origin.x, 5);  // does not fall off
    CHECK_NEAR(r.bandit("rider").feet().z, 60, 0.5);
}

TEST(strings_survive_damage) {
    const std::string text = "{\n\"#str_1\" \"one\"\n\"#str_2\" \"two \\\"2\\\"\"\n}";
    StringTable t;
    CHECK(t.load(text) == 2 && t.get("#str_1") == "one" && t.get("plain") == "plain" && t.get("#str_9", "x") == "x");
    for (size_t n = 0; n < text.size(); ++n) {
        StringTable cut;
        CHECK(cut.load(std::string_view(text).substr(0, n)) <= 2);
    }
}

TEST(damaged_levels_are_refused) {
    Rig r;
    CHECK(r.start(""));
    const std::string good = r.assets.entities;
    for (size_t n = 0; n < good.size(); n += 7) {
        r.assets.entities = good.substr(0, n);
        std::string why;
        Game g(r.assets);
        if (!g.start({}, why)) CHECK(!why.empty());
    }
    GameAssets a;
    std::string why;
    CHECK(!loadGameAssets("/nowhere", "game/test", a, why) && !why.empty());
    CHECK(isPlayable("sp:game/wasteland1/ghost_hideout") && !isPlayable("sp:game/test") && !isPlayable(""));
}

TEST(sound_follows_the_game_without_data) {
    Rig r;
    CHECK(r.start(entity("guy", "idAI2", at(600, 0, 0) + facing(-1, 0) + carries("weapon/rifle"))));
    GameSound sound(r.assets);
    sound.begin(*r.game);
    GameInput fire;
    std::vector<float> left(800), right(800);
    for (int i = 0; i < 120; ++i) {
        fire.fire = i % 30 == 0;
        r.game->step(fire);
        sound.update(1 / 60.0f, *r.game);
        sound.mixer().render(left.data(), right.data(), 800);
    }
    CHECK(r.game->takeSounds().empty());
}

TEST(short_taps_count_at_any_frame_rate) {
    Rig r;
    CHECK(r.start(""));
    const int clip = r.game->hud().clip;
    r.game->update(1 / 60.0f, {});
    GameInput tap;
    tap.fire = true, tap.yaw = 0.1f;
    r.game->update(1 / 240.0f, tap);  // too early for a step
    CHECK(r.game->hud().clip == clip);
    CHECK_NEAR(r.game->yaw(), 0.1, 1e-5);
    for (int i = 0; i < 8; ++i) r.game->update(1 / 240.0f, {});
    CHECK(r.game->hud().clip == clip - 1);
    CHECK_NEAR(r.game->yaw(), 0.1, 1e-5);
}

TEST(the_same_seed_plays_the_same) {
    Vec3 where[2];
    float health[2];
    for (int k = 0; k < 2; ++k) {
        Rig r;
        CHECK(r.start(entity("guy", "idAI2", at(700, 50, 0) + facing(-1, 0) + carries("weapon/rifle"))));
        r.run(5, forward());
        where[k] = r.bandit("guy").feet(), health[k] = r.game->hud().health;
    }
    CHECK(length(where[0] - where[1]) == 0 && health[0] == health[1]);
}

int main() { return check::runAll(); }
