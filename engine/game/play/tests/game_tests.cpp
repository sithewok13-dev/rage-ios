// Tests of the playable level. The level, the decls and the script here are made up.
#include <algorithm>

#include "engine/game/play/game_sound.h"
#include "engine/game/play/tests/floor.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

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

TEST(who_is_struck_again_in_the_air_does_not_fly_higher) {
    const auto top = [](int strikes) {
        Rig r;
        CHECK(r.start(""));
        r.run(0.5);
        float z = 0;
        for (int i = 0; i < 120; ++i) {
            if (i % 6 == 0 && i / 6 < strikes) r.game->knock({200, 0, 250});
            r.run(1 / 60.0), z = std::max(z, r.game->playerFeet().z);
        }
        CHECK(r.game->playerGrounded() && r.game->playerFeet().x > 10);
        return z;
    };
    const float once = top(1);
    CHECK(once > 15);
    CHECK_NEAR(top(5), once, 2);
}

TEST(ladders_lead_up_and_down) {
    // A platform with a ladder at its edge, and an unseen fence all round the upper end.
    Rig r({{{200, -100, 0}, {500, 100, 200}}, {{194, -20, 0}, {199, 20, 200}, kContentsPlayerClip, kSurfaceLadder}, {{170, -100, 190}, {240, 100, 400}, kContentsPlayerClip | kContentsMonsterClip}});
    CHECK(r.start(""));
    CHECK(r.game->assets().solids.ladders().size() == 1);
    const Ladder& l = r.game->assets().solids.ladders()[0];
    CHECK(l.foot.x < 190 && l.foot.z < 5 && l.landing.x > 240 && l.landing.x < 300 && l.landing.z > 195);
    r.run(1.6, forward());
    CHECK(r.game->climbing() && r.game->playerFeet().z > 40 && r.game->playerFeet().z < 150);
    const float held = r.game->playerFeet().z;
    r.run(1);
    CHECK(r.game->climbing() && std::fabs(r.game->playerFeet().z - held) < 1);
    CHECK(r.game->playerAlive() && !r.game->calm());
    GameInput back;
    back.forward = -1;
    r.run(0.3, back);
    CHECK(r.game->playerFeet().z < held - 20);
    for (int i = 0; i < 40 && !(r.game->playerGrounded() && r.game->playerFeet().z > 195); ++i) r.run(0.1, forward());
    CHECK(!r.game->climbing() && r.game->playerGrounded() && r.game->playerFeet().x > 240 && r.game->playerFeet().z > 195);
    // Down again, by going toward it, and without a scratch.
    r.game->placePlayer(l.landing, kPi);
    r.run(0.2, forward());
    CHECK(!r.game->climbing());
    r.run(3.5, forward());
    CHECK(r.game->playerGrounded() && r.game->playerFeet().z < 5 && r.game->playerFeet().x < 200);
    CHECK(r.game->world().get(r.game->world().player())->actor->health > 99);
    // A jump lets go.
    r.game->placePlayer({150, 0, 0}, 0);
    r.run(1, forward());
    CHECK(r.game->climbing());
    GameInput jump;
    jump.jump = true;
    r.run(0.1, jump);
    CHECK(!r.game->climbing());
    r.run(1.5);
    CHECK(r.game->playerGrounded() && r.game->playerFeet().z < 5);
    // One that ends below a ceiling can still be climbed, but has no floor above.
    Rig shut({{{200, -100, 0}, {500, 100, 200}}, {{194, -20, 0}, {199, 20, 200}, kContentsPlayerClip, kSurfaceLadder}, {{-900, -900, 210}, {900, 900, 400}}});
    CHECK(shut.assets.solids.ladders().size() == 1 && !shut.assets.solids.ladders()[0].floorAbove);
}

TEST(a_shape_without_brushes_is_covered_by_what_it_takes_up) {
    // A balcony on two posts: one box round it would close the way below.
    BcmModel m = boxes({{{0, 0, 200}, {1200, 300, 220}}, {{0, 0, 0}, {20, 20, 200}}, {{1180, 0, 0}, {1200, 20, 200}}});
    for (BcmChunk& c : m.chunks) c.brushes.clear();
    const std::vector<Aabb> parts = makeShape(std::move(m))->parts[0];
    CHECK(parts.size() > 1 && parts.size() < 100);
    const auto covered = [&](Vec3 p) { return std::any_of(parts.begin(), parts.end(), [&](const Aabb& b) { return p.x >= b.min.x - 1 && p.y >= b.min.y - 1 && p.z >= b.min.z - 1 && p.x <= b.max.x + 1 && p.y <= b.max.y + 1 && p.z <= b.max.z + 1; }); };
    CHECK(!covered({600, 150, 60}) && !covered({300, 10, 100}));
    CHECK(covered({600, 150, 200}) && covered({10, 0, 100}) && covered({1190, 0, 30}) && covered({900, 300, 210}));
    // A straight wall is one.
    BcmModel wall = boxes({{{0, 0, 0}, {900, 10, 300}}});
    for (BcmChunk& c : wall.chunks) c.brushes.clear();
    CHECK(makeShape(std::move(wall))->parts[0].size() == 1);
}

TEST(a_flat_ladder_is_climbed_from_in_front) {
    // Something stands so close before it that nobody fits right at its foot, only beside it or a step away.
    Rig r({{{200, -100, 0}, {500, 100, 200}}, {{194, -20, 0}, {199, 20, 200}, kContentsPlayerClip, kSurfaceLadder}, {{170, -12, 60}, {180, 12, 74}}});
    CHECK(r.start(""));
    CHECK(r.game->assets().solids.ladders().size() == 1);
    const Ladder& l = r.game->assets().solids.ladders()[0];
    CHECK(l.foot.x < 170 && std::fabs(l.foot.y) < 1 && l.landing.x > 200 && std::fabs(l.landing.y) < 1);
}

TEST(a_ladder_put_into_the_level_can_be_climbed_while_it_is_there) {
    Rig r({{{200, -100, 0}, {500, 100, 200}}});
    CHECK(r.start(R"(entity { entityDef steps { class = "idDynamicEntity"; edit = { spawnPosition = { x = 196; y = 0; z = 100; }
        clipModelInfo = { clipModelName = "test/ladder"; } } } })"));
    CHECK(r.game->assets().solids.ladders().empty());
    World& w = r.game->world();
    w.setHidden(w.find("steps")->id, true);
    r.run(2, forward());
    CHECK(!r.game->climbing() && r.game->playerFeet().z < 5);
    w.setHidden(w.find("steps")->id, false);
    r.game->placePlayer({100, 0, 0}, 0);
    r.run(1.2, forward());
    CHECK(r.game->climbing());
    for (int i = 0; i < 40 && !(r.game->playerGrounded() && r.game->playerFeet().z > 195); ++i) r.run(0.1, forward());
    CHECK(!r.game->climbing() && r.game->playerGrounded() && r.game->playerFeet().x > 200 && r.game->playerFeet().z > 195);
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

// It is a step up to it, but it is much too narrow to stand on: he would tremble up there and slip off again.
TEST(nobody_steps_up_on_a_rib_of_a_shut_door) {
    const std::vector<Box> leaf{{{100, -30, 0}, {110, 30, 200}}, {{99, -30, 8}, {100, 30, 16}}}, frame{{{100, -30, 0}, {120, 30, 15}}, {{100, -30, 120}, {120, 30, 200}}}, flat{{{60, -30, 0}, {200, 30, 15}}};
    for (const auto* const shape : {&leaf, &frame, &flat}) {
        Rig r({{{100, -500, 0}, {110, -30, 200}}, {{100, 30, 0}, {110, 500, 200}}});
        CHECK(r.start(entity("door", "idDoor_Animated", at(0, 0, 0))));
        World& w = r.game->world();
        r.game->solids().add(w, w.find("door")->id, makeShape(boxes(*shape)), {}, Axis());
        for (const float yaw : {0.0f, 0.2f, -0.6f}) {
            if (yaw != 0 && shape != &leaf) continue;  // he would walk past it
            r.game->placePlayer({shape == &flat ? 20.0f : 60.0f, 0, 1}, yaw);
            float up = 0;
            for (int i = 0; i < 120; ++i) r.run(1.0 / 60, forward()), up = std::max(up, r.game->playerFeet().z);
            CHECK(shape == &leaf ? up < 2 && r.game->playerFeet().x < 100 : up > 14);
            CHECK((r.game->playerFeet().x > 130) == (shape != &leaf));
        }
    }
}

// The nearest room is on the other side of a thin wall, and that is none.
TEST(what_appears_around_somebody_does_not_put_him_through_a_wall) {
    Rig r({{{-500, 18, 0}, {500, 20, 200}}, {{-500, -200, 0}, {500, -18, 200}}});
    CHECK(r.start(entity("board", "idDynamicEntity", at(-30, -6, 0) + "clipModelInfo = { clipModelName = \"test/leaf\"; } renderModelInfo = { model = \"test/leaf\"; } solid = true; hide = true;\n")));
    r.game->placePlayer({0, 0, 0}, 0);
    r.run(0.5);
    r.game->world().setHidden(r.game->world().find("board")->id, false);
    r.run(0.5);
    CHECK(std::fabs(r.game->playerFeet().y) < 18);
}

// An invisible wall fills a whole corner. From outside it holds, but who was thrown over it into the corner is not kept there.
TEST(an_invisible_wall_keeps_nobody_inside_it) {
    Rig r({{{200, -300, 0}, {600, 300, 400}, kContentsPlayerClip}});
    CHECK(r.start(""));
    GameInput in;
    in.forward = 1;
    r.game->placePlayer({0, 0, 1}, 0);
    r.run(3, in);
    CHECK(r.game->playerFeet().x > 150 && r.game->playerFeet().x < 200);
    r.game->placePlayer({300, 0, 1}, kPi);
    CHECK(r.assets.solids.insideClip(Mover::Player, r.game->playerFeet()) && !r.assets.solids.insideClip(Mover::Player, {0, 0, 1}));
    r.run(3, in);
    CHECK(r.game->playerFeet().x < 180);
}

TEST(things_are_as_solid_as_they_are_large) {
    Rig r;
    // The crate is 60 wide and 90 high. Its model may also lie beside its origin.
    r.assets.shapes = [](const std::string&) { return makeShape(boxes({{{170, -30, 0}, {230, 30, 90}}})); };
    const std::string model = "renderModelInfo = { model = \"test/crate\"; scale = { x = 2; y = 2; } }";
    CHECK(r.start(entity("crate", "idStaticEntity", at(0, 0, 0) + model)));
    const Aabb box = r.game->solids().boxOf(r.game->world().find("crate")->id);
    CHECK_NEAR(box.min.x, 340, 1);
    CHECK_NEAR(box.max.x, 460, 1);
    CHECK_NEAR(box.max.y, 60, 1);
    CHECK_NEAR(box.max.z, 90, 1);
    TraceHit hit;
    CHECK(r.game->solids().trace({250, 0, 40}, {600, 0, 40}, kContentsSolid, hit) && std::fabs(hit.position.x - 340) < 1);
    CHECK(!r.game->solids().trace({200, -200, 40}, {200, 200, 40}, kContentsSolid, hit));
    CHECK(!scaledShape(*r.assets.shapes(""), {1, 0, 1}));
    GameInput in;
    in.forward = 1;
    r.run(4, in);
    CHECK(r.game->playerFeet().x > 300 && r.game->playerFeet().x < 340);
}

TEST(planks_up_to_a_wall_are_ground_and_no_obstacle) {
    const std::string tilted = "spawnOrientation = { mat = { mat[0] = { x = 0.866; z = 0.5; } mat[1] = { y = 1; } mat[2] = { x = -0.5; z = 0.866; } } }";
    for (const int kind : {0, 1, 2}) {
        Rig r;
        const Aabb slab = kind == 2 ? Aabb{{-5, -100, 0}, {5, 100, 150}} : Aabb{{-120, -50, 0}, {120, 50, 10}};
        r.assets.shapes = [slab](const std::string&) { return makeShape(boxes({{slab.min, slab.max}})); };
        CHECK(r.start(entity("plank", "idDynamicEntity", at(500, 0, 60) + "solid = true; clipModelInfo = { clipModelName = \"test/plank\"; }" + (kind == 0 ? tilted : ""))));
        CHECK((r.game->solids().standing().size() == 1) == (kind == 0) && r.game->solids().obstacles(Mover::Player).empty() == (kind == 0));
        CHECK(r.game->solids().boxOf(r.game->world().find("plank")->id).valid());
        r.game->world().find("plank")->hidden = true;
        r.run(0.1f);
        CHECK(r.game->solids().standing().empty());
    }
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
    // Nor has he to know that: who wants to walk climbs out.
    for (int i = 0; i < 120; ++i) m.step(1 / 60.0f, {}, 0, t, funnel);
    float top = m.feet.z;
    CHECK(top < z + 1);
    for (int i = 0; i < 40; ++i) m.step(1 / 60.0f, {0, 200, 0}, 0, t, funnel), top = std::max(top, m.feet.z);
    CHECK(top > z + 20 && m.feet.y > 20);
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

// 75 units before the end of the line is right before a railing: on to behind it, but only if there is a way on.
TEST(a_zipline_does_not_end_before_a_railing) {
    for (const int kind : {0, 1, 2}) {
        std::vector<Box> more;
        if (kind > 0) more.push_back({{635, -400, 0}, {640, 400, 200}});
        if (kind > 1) more.push_back({{690, -400, 0}, {1000, 400, 200}});
        Rig r(more);
        CHECK(r.start(entity("line", "idProp_Zipline", at(130, 0, 80) + "ziplinePathParams = { travelPath = \"way\"; endDist = 75; }") +
                      entity("way", "idSplinePath", "controlPoints = { num = 2; item[0] = { x = 130; y = 0; z = 180; } item[1] = { x = 690; y = 0; z = 180; } }")));
        GameInput use;
        use.use = true;
        r.run(0.1), r.run(0.1, use);
        CHECK(r.game->riding());
        r.run(4);
        const float x = r.game->playerFeet().x;
        CHECK(!r.game->riding() && (kind == 1 ? x > 655 : x < 625 && x > 600));
    }
}

TEST(a_ride_is_no_longer_heard_however_it_ended) {
    for (const bool dies : {false, true}) {
        Rig r;
        CHECK(r.start(entity("line", "idProp_Zipline", at(130, 0, 80) + "ziplinePathParams = { travelPath = \"way\"; } ziplineSounds = { sndStart = \"start\"; sndMoveDown = \"down\"; sndMoveMinVolume = -20; sndMoveMaxVolumeSpeed = 500; }") +
                      entity("way", "idSplinePath", "controlPoints = { num = 2; item[0] = { x = 130; y = 0; z = 180; } item[1] = { x = 690; y = 0; z = 180; } }")));
        GameInput use;
        use.use = true;
        r.run(0.1), r.run(0.1, use);
        CHECK(r.game->riding());
        r.run(0.3);
        std::map<std::string, uint64_t> heard;
        const auto listen = [&] {
            for (const SoundCue& c : r.game->takeSounds()) {
                if (c.kind == SoundCue::Kind::Play && c.sound == "start") heard[c.sound] = c.owner;
                if (c.kind != SoundCue::Kind::Stop || !c.channel.empty()) continue;
                for (auto it = heard.begin(); it != heard.end();) it = it->second == c.owner ? heard.erase(it) : std::next(it);
            }
        };
        listen();
        CHECK(heard.size() == 1 && heard["start"]);
        // The faster, the louder.
        CHECK(r.game->hums().size() == 1 && *r.game->hums()[0].sound == "down" && r.game->hums()[0].volume < -10 && r.game->hums()[0].volume > -20);
        if (dies) r.game->world().damage(r.game->world().player(), 1000, kNoEntity);
        r.run(dies ? 0.1 : 4);
        CHECK(!r.game->riding());
        listen();
        CHECK(heard.empty() && r.game->hums().empty());
    }
}

TEST(who_stands_right_under_a_line_can_take_hold_of_it) {
    for (const float yaw : {0.f, 2.f, -2.f}) {
        Rig r;
        CHECK(r.start(entity("line", "idProp_Zipline", at(301, 2, 180) + "ziplinePathParams = { travelPath = \"way\"; }") +
                      entity("way", "idSplinePath", "controlPoints = { num = 2; item[0] = { x = 300; y = 0; z = 180; } item[1] = { x = 900; y = 0; z = 100; } }")));
        r.game->placePlayer({300, 0, 1}, yaw);
        r.run(0.1);
        CHECK(r.game->useTarget() == r.game->world().find("line")->id);
        GameInput use;
        use.use = true;
        r.run(0.1, use);
        CHECK(r.game->riding());
    }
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
    const auto drawn = [&] {
        frame = {};
        r.game->draw(frame);
        return frame.world.size();
    };
    const size_t nothing = drawn();
    wall.position = {100, 0, 50}, wall.normal = {-1, 0, 0};
    r.game->impact(wall);
    r.run(1);
    CHECK(drawn() == nothing);  // there is no wall: a mark would hang in the air
    wall.position = {100, 0, 0}, wall.normal = {0, 0, 1};
    r.game->impact(wall);  // lasts longer than the flash after it
    r.run(0.1);
    r.game->draw(frame);
    const size_t before = frame.world.size();
    CHECK(before > nothing);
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
    // The other button says so too, once for each press, and nothing is loaded.
    for (int i = 0; i < 30; ++i) g.step(dt, false, false, false);
    int dry = 0;
    for (int i = 0; i < 60; ++i) {
        const Gun::Result r = g.step(dt, false, i == 0 || i == 40, false);
        dry += r.dry;
        CHECK(!r.reloadStarted && !r.fired);
    }
    CHECK(dry == 2 && g.clip() == 0);
    // Pulling on and on does not keep a slow one from being reloaded.
    d.interval = 0.9f;
    g = Gun();
    g.equip(d, 0, 6, 1.0f);
    for (int i = 0; i < 240; ++i) g.step(dt, i % 19 == 0, false, false);
    CHECK(g.clip() + g.reserve() < 6);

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

TEST(those_from_one_place_do_not_stand_in_each_other) {
    Rig r;
    CHECK(r.start(entity("start2", "idTarget_Count", "")));
    r.files["entitydef/guy"] = "{ class = \"idAI2\"; edit = { health = 60; " + carries("weapon/rifle") + " } }";
    for (int i = 0; i < 4; ++i) CHECK(r.game->world().spawn("guy", {1500, 0, 0}, Axis(), "guy", {}) != kNoEntity);
    r.run(0.1);
    const auto apart = [&] {
        float least = 1e9f;
        for (const auto& a : r.game->bandits())
            for (const auto& b : r.game->bandits())
                if (a != b) least = std::min(least, length(a->feet() - b->feet()));
        return least;
    };
    CHECK(r.game->bandits().size() == 4 && apart() > 40);
    r.game->respawn();
    CHECK(apart() > 40);
}

TEST(one_can_leave_in_the_middle_of_a_fight) {
    Rig r;
    GameOptions o;
    o.damageToPlayer = 0;
    CHECK(r.start(entity("guy", "idAI2", at(800, 0, 0) + facing(-1, 0) + "health = 60;" + carries("weapon/rifle")), o));
    r.run(3);
    CHECK(r.bandit("guy").fighting() && !r.game->calm() && r.game->canLeave());
    // With little health too: Game::store sees to it that he can go on from there.
    r.game->world().get(r.game->world().player())->actor->health = 20;
    CHECK(r.game->canLeave());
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

TEST(a_bandit_goes_round_what_only_stops_bullets) {
    Rig r({{{200, -200, 0}, {240, 200, 200}, kContentsShotClip}});
    GameOptions o;
    o.damageToPlayer = 0.1f;
    CHECK(r.start(entity("guy", "idAI2", at(700, 0, 0) + facing(-1, 0) + carries("weapon/rifle")), o));
    CHECK(r.game->solids().sees({700, 0, 60}, {0, 0, 60}) && !r.game->solids().shootsPast({700, 0, 60}, {0, 0, 60}) && r.game->solids().shootsPast({700, 0, 60}, {300, 0, 60}));
    r.run(12);
    CHECK(r.bandit("guy").fighting() && r.bandit("guy").feet().x < 260 && r.logged("Damaged player1") > 0);
}

// Two clips, which is all that he may have when he comes back, would never bring down a heavy one that is whole again.
TEST(the_heavy_ones_keep_their_wounds_when_the_player_falls) {
    Rig r;
    CHECK(r.start(entity("heavy", "idAI2", at(3000, 0, 0) + facing(1, 0) + "health = 500; maxHealth = 500;" + carries("weapon/club")) +
                  entity("light", "idAI2", at(3000, 300, 0) + facing(1, 0) + "health = 200; maxHealth = 200;" + carries("weapon/club"))));
    const auto health = [&](const char* name) { return r.game->world().find(name)->actor->health; };
    r.game->world().get(r.bandit("heavy").entity())->actor->health = 180;
    r.game->world().get(r.bandit("light").entity())->actor->health = 80;
    r.game->hurtPlayer(9000, {500, 0, 40}, kNoEntity);
    CHECK(!r.game->playerAlive());
    for (int i = 0; i < 60 * 10 && !r.game->playerAlive(); ++i) r.run(1 / 60.0);
    CHECK(r.game->playerAlive() && health("heavy") == 180 && health("light") == 200);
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

TEST(nobody_wakes_up_at_the_edge_of_a_chasm) {
    Rig r;
    CHECK(r.start(""));
    r.game->placePlayer({-4500, 0, 0}, 0);
    r.run(15);
    r.game->placePlayer({-4975, 0, 0}, 0);
    r.run(15);
    r.game->placePlayer({20000, 0, 0}, 0);
    for (int i = 0; i < 60 * 15 && r.logged("respawn") < 1; ++i) r.run(1 / 60.0);
    CHECK(r.logged("respawn at -4500 ") == 1);
}

TEST(who_dies_without_a_round_gets_two_magazines_and_more_only_in_a_hard_place) {
    Rig r;
    CHECK(r.start(entity("guy", "idAI2", at(500, 0, 0) + facing(-1, 0) + carries("weapon/rifle"))));
    // With an empty gun, shot into the air.
    const auto die = [&] {
        r.game->placePlayer(r.game->playerFeet(), kPi);
        for (int i = 0; i < 2000 && r.game->hud().clip + r.game->hud().reserve > 0; ++i) {
            GameInput in;
            in.fire = r.game->hud().clip > 0 && i % 2 == 0, in.reload = r.game->hud().clip == 0 && i % 40 == 0;
            r.run(0.1, in);
            r.game->world().get(r.game->world().player())->actor->health = 100;
        }
        CHECK(r.game->hud().clip + r.game->hud().reserve == 0);
        r.game->world().damage(r.game->world().player(), 1e6f, kNoEntity);
        r.run(0.1);
        r.game->respawn();
        return r.game->hud().clip + r.game->hud().reserve;
    };
    const int clip = r.game->gun().def().clipSize;
    for (const int magazines : {2, 2, 3, 4, 5, 6, 6, 6}) CHECK(die() == magazines * clip);  // it does not add up, and there is an end to it
    CHECK(r.game->inventory().bandages() == 2);
    r.game->placePlayer({-4000, 0, 1}, kPi);
    CHECK(die() == 2 * clip);  // elsewhere it begins anew
}

TEST(an_empty_bag_holds_the_weapons_only) {
    Rig r;
    CHECK(r.start(""));
    r.game->give("weapon/pistol");
    for (const char* item : {"ammo/a", "inventory/health/bandage", "throwable/wingstick", "inventory/ingredients/cloth", "inventory/currency/currency_unit", "inventory/recipes/bandages"}) r.game->give(item, 5, true);
    const size_t weapons = r.game->inventory().weapons().size();
    r.game->emptyBag();
    r.run(0.1);
    const HudState h = r.game->hud();
    CHECK(h.clip == 0 && h.reserve == 0 && h.bandages == 0 && h.throwables == 0);
    CHECK(r.game->inventory().weapons().size() == weapons && r.game->inventory().count("inventory/recipes/bandages") > 0);
    for (const auto& [item, n] : r.game->inventory().state().items) CHECK(n > 0 && item.find("/recipes/") != std::string::npos);
}

TEST(in_a_hard_place_enemies_hurt_less_each_time) {
    Rig r;
    CHECK(r.start(entity("guy", "idAI2", at(500, 0, 0) + facing(-1, 0) + carries("weapon/rifle"))));
    const EntityId self = r.game->world().player(), guy = r.game->world().find("guy")->id;
    const auto hurts = [&](Vec3 where) {
        r.game->placePlayer(where, 0);
        for (int i = 0; i < 1000 && r.game->spared(); ++i) r.game->world().get(self)->actor->health = 100, r.run(0.1, forward());
        r.game->placePlayer(where, 0);
        r.game->world().get(self)->actor->health = 100;
        r.game->hurtPlayer(20, {500, 0, 60}, guy);
        const float lost = 100 - r.game->world().get(self)->actor->health;
        r.game->world().damage(self, 1e6f, kNoEntity);
        r.run(0.1);
        r.game->respawn();
        return lost;
    };
    const Vec3 here{0, 0, 1};
    float before = hurts(here);
    CHECK(before == 20);
    for (int i = 1; i < 5; ++i) CHECK(hurts(here) == before);
    for (int i = 0; i < 3; ++i) {
        const float now = hurts(here);
        CHECK(now < before && now > 10);
        before = now;
    }
    CHECK(hurts(here) == 10 && hurts(here) == 10);  // never less than half
    r.game->tune(1, 0, 1, false);
    CHECK(hurts(here) == 20);
    r.game->tune(1, 0, 1, true);
    CHECK(hurts({-4000, 0, 1}) == 20 && hurts(here) == 20);
}

TEST(who_is_back_has_some_peace_and_rounds) {
    Rig r;
    GameOptions o;
    o.damageToPlayer = 10;
    CHECK(r.start(entity("guy", "idAI2", at(500, 0, 0) + facing(-1, 0) + carries("weapon/rifle") + "health = 100000;"), o));
    const auto lives = [&] {
        double from = r.game->seconds();
        for (int i = 0; i < 60 * 60 && r.game->playerAlive(); ++i) r.run(1 / 60.0);
        CHECK(!r.game->playerAlive());
        return r.game->seconds() - from;
    };
    const auto back = [&] {
        r.game->respawn();
        const Gun& g = r.game->gun();
        CHECK(r.game->spared() && (g.def().melee || g.clip() + g.reserve() >= 2 * g.def().clipSize));
    };
    lives(), back();
    CHECK(lives() > 6);
    back();
    CHECK(lives() > 12);  // the same fight again
}

TEST(a_bandage_goes_on_through_a_hit_and_is_not_doubled) {
    Rig r;
    CHECK(r.start(""));
    r.game->give("inventory/health/bandage", 3, true);
    r.game->hurtPlayer(80, {100, 0, 50}, kNoEntity);
    r.run(0.1);
    const int had = r.game->hud().bandages;
    GameInput heal, none;
    heal.heal = true;
    r.run(0.05, heal), r.run(0.1, none), r.run(0.05, heal), r.run(0.1, none);
    CHECK(had > 0 && r.game->hud().bandages == had - 1);
    r.game->hurtPlayer(10, {100, 0, 50}, kNoEntity);
    r.run(1.6);
    CHECK(r.game->hud().health > 95);
}

TEST(the_great_ones_keep_their_wounds_when_the_player_dies) {
    for (const int whole : {1000, 100}) {
        Rig r;
        CHECK(r.start(entity("guy", "idAI2", at(500, 0, 0) + facing(1, 0) + "health = " + std::to_string(whole) + ";" + carries("weapon/club"))));
        r.run(0.5);
        Entity* e = r.game->world().get(r.bandit("guy").entity());
        r.shoot(r.bandit("guy").chest());
        const float left = e->actor->health;
        CHECK(left < float(whole) && left > 0);
        r.game->hurtPlayer(1e6f, {}, kNoEntity);
        for (int i = 0; i < 60 * 6 && r.logged("respawn") < 1; ++i) r.run(1 / 60.0);
        CHECK(r.logged("respawn") == 1 && e->actor->health == (whole > 500 ? left : float(whole)));
    }
}

TEST(nobody_comes_back_outside_of_a_gate_that_closed_behind_him) {
    const std::string crate = "clipModelInfo = { clipModelName = \"test/crate\"; } renderModelInfo = { model = \"test/crate\"; } solid = true;\n";
    for (const bool shut : {true, false}) {
        // A wall with an opening that is as wide as the crate.
        Rig r({{{270, -500, 0}, {330, -30, 200}}, {{270, 30, 0}, {330, 500, 200}}});
        r.assets.nav = floorTo(1000);
        CHECK(r.start(entity("gate", "idDynamicEntity", at(300, 0, -500) + crate)));
        r.run(5);
        for (int i = 0; i < 60 * 12 && r.game->playerFeet().x < 500; ++i) r.run(1 / 60.0, forward());
        CHECK(r.game->playerFeet().x >= 500);
        World& w = r.game->world();
        if (shut) w.setTransform(w.find("gate")->id, {300, 0, 0}, Axis());
        r.run(0.1);
        r.game->hurtPlayer(1e6f, {}, kNoEntity);
        for (int i = 0; i < 60 * 6 && r.logged("respawn") < 1; ++i) r.run(1 / 60.0);
        CHECK(r.game->playerAlive());
        if (shut) CHECK(r.game->playerFeet().x > 340 && r.game->playerFeet().x < 520);
        else CHECK(r.game->playerFeet().x < 200);
    }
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

TEST(translations_have_quotation_marks_in_the_text) {
    StringTable t;
    CHECK(t.load("{\r\n\t\"#str_1\"\t\"say \"no\" to it\"\r\n\"#str_2\" \"the \"end\"\" // said\n\"#str_3\" \"\"\n\"#str_4\" \"a\" \"#str_5\" \"b\"}") == 5);
    CHECK(t.get("#str_1") == "say \"no\" to it" && t.get("#str_2") == "the \"end\"" && t.get("#str_3", "x").empty() && t.get("#str_4") == "a" && t.get("#str_5") == "b");
    CHECK(t.load("{ \"#str_1\" \"other\" }") == 5 && t.get("#str_1") == "other" && t.get("#str_5") == "b");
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

TEST(who_moves_takes_his_sounds_along) {
    Rig r;
    CHECK(r.start(entity("guy", "idAI2", at(600, 0, 0) + facing(-1, 0) + carries("weapon/rifle"))));
    const EntityId guy = r.game->world().find("guy")->id, player = r.game->world().player();
    const auto follows = [&](uint64_t owner) {
        r.game->takeSounds();
        r.game->sound("roar", {600, 0, 60}, owner);
        const std::vector<SoundCue> all = r.game->takeSounds();
        return all.size() == 1 ? all[0].follows : EntityId(-2);
    };
    CHECK(follows(uint64_t(guy)) == guy);
    CHECK(follows(0) == kNoEntity && follows(uint64_t(player)) == kNoEntity && follows(1ull << 54) == kNoEntity);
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

TEST(slow_motion_is_as_slow_at_any_frame_rate) {
    for (const float pace : {0.35f, 0.3f, 0.9f}) {
        for (const float rate : {30.0f, 60.0f, 120.0f}) {
            Rig r;
            CHECK(r.start(""));
            r.game->pace(pace);
            const uint64_t from = r.game->ticks();
            for (int i = 0; i < int(rate) * 4; ++i) r.game->update(1 / rate, {});
            CHECK_NEAR(float(r.game->ticks() - from), 240 * pace, 1.5f);
        }
    }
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

// A deep hole beside the way, without anything in it.
TEST(who_falls_where_nothing_leads_out_is_put_back_up) {
    // Nothing, a lamp that nothing in the level ever touches, one that something hides, and what can be used.
    for (const int what : {0, 1, 2, 3}) {
        const bool thing = what > 1;
        Rig r;
        r.assets.solids.build(boxes({{{-2000, -2000, -20}, {500, 2000, 0}}, {{800, -2000, -20}, {3000, 2000, 0}}, {{500, 150, -20}, {800, 2000, 0}}, {{500, -2000, -20}, {800, -150, 0}},
                                     {{400, -300, -420}, {900, 300, -400}}, {{480, -170, -400}, {500, 170, -20}}, {{800, -170, -400}, {820, 170, -20}}, {{480, 150, -400}, {820, 170, -20}}, {{480, -170, -400}, {820, -150, -20}}}));
        const std::string lamp = what == 1 || what == 2 ? entity("lamp", "idDynamicEntity", at(650, 100, -390) + "solid = true; clipModelInfo = { clipModelName = \"test/crate\"; }") : "";
        CHECK(r.start(what == 2 ? lamp + entity("hide", "idTarget_Hide", target("lamp")) : what == 1 ? lamp : thing ? entity("lever", "idProp_Zipline", at(650, 0, -380)) + entity("box", "idMover", at(650, 100, -390) + "clipModelInfo = { clipModelName = \"test/crate\"; }") : std::string()));
        r.run(3);
        r.game->placePlayer({460, 0, 1}, 0);
        r.run(2, forward());
        CHECK(r.game->playerFeet().z < -390);
        for (int i = 0; i < 120 && !r.logged("nothing leads out of there"); ++i) r.run(0.1, forward());
        CHECK((r.game->playerFeet().z > -10) == !thing && (thing || r.logged("nothing leads out of there") == 1));
    }
}

// Somebody who came down after him is no way out, and what might have been one is asked about again once it is gone.
TEST(who_is_down_there_with_an_enemy_is_put_back_up_too) {
    for (const bool enemy : {true, false}) {
        Rig r;
        r.assets.solids.build(boxes({{{-2000, -2000, -20}, {500, 2000, 0}}, {{800, -2000, -20}, {3000, 2000, 0}}, {{500, 150, -20}, {800, 2000, 0}}, {{500, -2000, -20}, {800, -150, 0}},
                                     {{400, -300, -420}, {900, 300, -400}}, {{480, -170, -400}, {500, 170, -20}}, {{800, -170, -400}, {820, 170, -20}}, {{480, 150, -400}, {820, 170, -20}}, {{480, -170, -400}, {820, -150, -20}}}));
        CHECK(r.start(enemy ? entity("guy", "idAI2", at(740, 100, -400) + facing(-1, 0) + "health = 100000; ") : entity("box", "idMover", at(650, 100, -390) + "clipModelInfo = { clipModelName = \"test/crate\"; }")));
        r.run(3);
        r.game->placePlayer({460, 0, 1}, 0);
        r.run(2, forward());
        CHECK(r.game->playerFeet().z < -390);
        for (int i = 0; i < 120 && !r.logged("nothing leads out of there"); ++i) r.run(0.1, forward());
        CHECK(r.logged("nothing leads out of there") == int(enemy));
        if (enemy) continue;
        r.game->world().setHidden(r.game->world().find("box")->id, true);
        for (int i = 0; i < 400 && !r.logged("nothing leads out of there"); ++i) r.run(0.1, forward());
        CHECK(r.logged("nothing leads out of there") == 1 && r.game->playerFeet().z > -10);
    }
}

// A lift came down over the hollow he had dropped into, and its lever is up there. He might crawl out by a low gap, but who would know. Not
// where no lever moves it, nor where he can walk out.
TEST(who_is_shut_in_under_a_lift_is_put_onto_it) {
    enum { Lid, NoLever, WayOut, Crouches, Beside, Niches };  // the last: beside the lift, and now and then crawling into a niche that leads nowhere
    for (const int how : {Lid, NoLever, WayOut, Crouches, Beside, Niches}) {
        Rig r;
        const float low = how == WayOut ? -40.f : -90.f;  // the ceiling of the way out
        std::vector<Box> all({{{-2000, -2000, -20}, {500, 2000, 0}}, {{1300, -2000, -20}, {3000, 2000, 0}}, {{500, 150, -20}, {800, 2000, 0}}, {{500, -2000, -20}, {800, -150, 0}},
                                     {{400, -300, -160}, {2000, 300, -140}}, {{480, -170, -140}, {500, 170, -20}}, {{480, 150, -140}, {820, 170, -20}}, {{480, -170, -140}, {820, -150, -20}},
                                     {{800, -170, low}, {820, 170, 0}}, {{820, -170, -140}, {1300, -150, 0}}, {{820, 150, -140}, {1300, 170, 0}}});
        // The hollow goes on to one side, below the floor up there.
        if (how >= Beside)
            all[4] = {{400, -300, -160}, {2000, 700, -140}}, all[6] = {{480, 640, -140}, {820, 660, 0}}, all.push_back({{480, 150, -140}, {500, 660, 0}}), all.push_back({{800, 150, -140}, {820, 660, 0}});
        if (how == Niches) all.push_back({{500, 560, -85}, {800, 640, 0}});
        r.assets.solids.build(boxes(all));
        const auto was = r.assets.shapes;
        r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> { return name == "test/deck" ? makeShape(boxes({{{-145, -145, -10}, {145, 145, 0}}})) : was(name); };
        CHECK(r.start(entity("start", "idPlayerStart", at(-300, 0, 1)) + entity("lift", "idMover", at(650, 0, 0) + "clipModelInfo = { clipModelName = \"test/deck\"; }") +
                      (how == NoLever ? std::string() : entity("lever", "idMover", at(300, 0, 50) + "targets = { num = 1; item[0] = \"lift\"; }"))));
        r.run(3);
        r.game->placePlayer({650, how >= Beside ? 400.0f : 0.0f, -139}, how >= Beside ? kPi / 2 : 0);
        GameInput in = forward();
        in.crouch = how == Crouches;
        bool shut = false;
        for (int i = 0; i < (how == Niches ? 220 : 90); ++i) {
            if (how == Niches) in.crouch = i / 12 % 2, in.forward = in.crouch || i % 12 > 2 ? 1.0f : -0.5f;
            r.run(0.5, in), shut |= r.logged("put onto it") > 0;
        }
        CHECK(shut == (how == Lid || how >= Beside));
        if (how == Lid || how >= Beside) CHECK(r.logged("put onto it") == 1);
    }
}

// A lift that only starts with somebody on it is up there, and he is down here: for good, without help. Not if it is here, nor by the way
// or if it has a lever.
TEST(who_waits_for_a_lift_that_nobody_can_call_is_put_onto_it) {
    enum { Away, Here, Aside, Lever };
    for (const int how : {Away, Here, Aside, Lever}) {
        Rig r;
        r.assets.solids.build(boxes({{{-2000, -2000, -20}, {2000, 2000, 0}}}));
        const auto was = r.assets.shapes;
        r.assets.shapes = [was](const std::string& name) -> std::shared_ptr<const SolidShape> { return name == "test/deck" ? makeShape(boxes({{{-145, -145, -10}, {145, 145, 0}}})) : was(name); };
        const std::string ends = "scriptObject = { down_pos = \"low\"; up_pos = \"high\"; lift_trigger = \"plate\"; }";
        CHECK(r.start(entity("start", "idPlayerStart", at(-300, 0, 1)) + entity("low", "idInfo", at(600, 0, 12)) + entity("high", "idInfo", at(600, 0, 500)) + entity("plate", "idTrigger", at(0, 0, 900)) +
                      entity("lift", "idMover", at(600, 0, how == Here ? 12 : 500) + ends + "clipModelInfo = { clipModelName = \"test/deck\"; }") +
                      (how == Lever ? entity("lever", "idMover", at(300, 0, 50) + "targets = { num = 1; item[0] = \"lift\"; }") : std::string()) + entity("post", "idMover", at(660, 0, 0) + "clipModelInfo = { clipModelName = \"test/crate\"; }")));
        r.run(1);
        r.game->placePlayer({how == Aside ? -1500.0f : 600.0f, 0, how == Here ? 14.0f : 1.0f}, 0);
        GameInput in = forward();
        for (int i = 0; i < 35; ++i) in.forward = i % 2 ? 0.6f : -0.6f, r.run(1, in);
        CHECK(!r.logged("nobody there"));
        for (int i = 0; i < 10; ++i) in.forward = i % 2 ? 0.6f : -0.6f, r.run(1, in);
        CHECK(r.logged("nobody there") == (how == Away ? 1 : 0));
        if (how == Away) CHECK(r.game->playerFeet().z > 400);
    }
}

// He may also have come down there without a fall, by a slope say: then it takes a minute until he is helped.
TEST(who_got_down_without_a_fall_is_put_back_up_later) {
    for (const bool closed : {true, false}) {
        Rig r;
        std::vector<Box> all{{{-2000, -2000, -20}, {500, 2000, 0}}, {{800, -2000, -20}, {3000, 2000, 0}}, {{500, 150, -20}, {800, 2000, 0}}, {{500, -2000, -20}, {800, -150, 0}},
                             {{400, -300, -420}, {900, 300, -400}}, {{480, -170, -400}, {500, 170, -20}}, {{480, 150, -400}, {820, 170, -20}}, {{480, -170, -400}, {820, -150, -20}}};
        if (closed) all.push_back({{800, -170, -400}, {820, 170, -20}});
        r.assets.solids.build(boxes(all));
        CHECK(r.start(entity("start", "idPlayerStart", at(-300, 0, 1))));
        r.run(3);
        r.game->placePlayer({650, 0, -399}, closed ? 0 : kPi);
        r.run(40, forward());
        CHECK(r.game->playerFeet().z < -390 && r.logged("nothing leads out of there") == 0);
        for (int i = 0; i < 600 && !r.logged("nothing leads out of there"); ++i) r.run(0.1, forward());
        CHECK((r.game->playerFeet().z > -10) == closed && r.logged("nothing leads out of there") == int(closed));
    }
}

// A gap in the floor, too deep to jump out of and hardly wider than the player.
TEST(who_gets_into_a_gap_and_not_out_again_is_put_beside_it) {
    for (const bool lever : {false, true}) {
        Rig r;
        r.assets.solids.build(boxes({{{-900, -900, -100}, {900, 900, -80}}, {{-900, -900, -80}, {280, 900, 0}}, {{330, -900, -80}, {900, 900, 0}}, {{280, -900, -80}, {330, -25, 0}}, {{280, 25, -80}, {330, 900, 0}}}));
        CHECK(r.start(lever ? entity("box", "idMover", at(305, 45, -70) + "clipModelInfo = { clipModelName = \"test/crate\"; }") : entity("start", "idPlayerStart", at(-300, 0, 1))));
        r.run(1);
        r.game->placePlayer({305, 0, -79}, 0);
        r.run(5, forward());
        CHECK(r.game->playerFeet().z < -30);
        for (int i = 0; i < 400 && !r.logged("wedged in there"); ++i) r.run(0.1, forward());
        CHECK((r.game->playerFeet().z > -5) == !lever && r.logged("wedged in there") == (lever ? 0 : 1));
    }
}

// The same below something so low that he only gets in crouched: he cannot jump there, and is not taken to stand in it. If there
// is room to get up beside it he is left alone, as he may well jump out.
TEST(who_has_crawled_into_a_gap_and_cannot_get_up_is_helped_too) {
    for (const bool room : {false, true}) {
        Rig r;
        std::vector<Box> all{{{-900, -900, -100}, {900, 900, -45}}, {{-900, -900, -45}, {280, 900, 0}}, {{330, -900, -45}, {900, 900, 0}}, {{280, -900, -45}, {330, -25, 0}}, {{280, 25, -45}, {330, 900, 0}}, {{280, -25, 12}, {300, 25, 16}}};
        if (!room) all.push_back({{300, -25, 12}, {330, 25, 16}});
        r.assets.solids.build(boxes(all));
        CHECK(r.start(entity("start", "idPlayerStart", at(-300, 0, 1))));
        GameInput in = forward();
        in.crouch = true;
        r.run(1, in);
        r.game->placePlayer({room ? 296.0f : 305.0f, 0, -44}, kPi);
        r.run(5, in);
        CHECK(r.game->playerFeet().z < -30 && r.game->playerCrouching());
        for (int i = 0; i < 200 && !r.logged("wedged in there"); ++i) r.run(0.1, in);
        CHECK(r.logged("wedged in there") == (room ? 0 : 1) && (r.game->playerFeet().z > -5) == !room);
    }
}

// Not so narrow: some steps along a ledge between bars that he sees through. Then it takes longer, and not if there is a gap.
TEST(who_gets_into_a_niche_and_not_out_again_is_put_where_the_way_goes_on) {
    for (const bool open : {false, true}) {
        Rig r;
        std::vector<Box> all{{{-900, -900, -20}, {900, 900, 0}}, {{100, -20, 0}, {120, 20, 10}}};
        // Bars all round, 160 by 40, with room between them for a look but not for him.
        for (float z = 10; z < 200; z += 30) {
            all.push_back({{200, -30, z}, {380, -25, z + 4}}), all.push_back({{200, 25, z}, {380, 30, z + 4}}), all.push_back({{195, -30, z}, {200, 30, z + 4}});
            if (!open) all.push_back({{380, -30, z}, {385, 30, z + 4}});
        }
        r.assets.solids.build(boxes(all));
        CHECK(r.start(entity("start", "idPlayerStart", at(-300, 0, 1))));
        r.run(1);
        r.game->placePlayer({290, 0, 1}, open ? kPi : 0);
        r.run(30, forward());
        CHECK(r.game->playerFeet().x > 200 && r.logged("nothing leads out of that niche") == 0);
        for (int i = 0; i < 900 && !r.logged("nothing leads out of that niche"); ++i) r.run(0.1, forward());
        CHECK(r.logged("nothing leads out of that niche") == int(!open) && (r.game->playerFeet().x < 190) == !open);
    }
}

TEST(who_does_not_think_of_crouching_is_put_outside_of_the_niche) {
    Rig r;
    std::vector<Box> all{{{-900, -900, -20}, {900, 900, 0}}, {{190, -30, 0}, {200, 30, 200}}, {{190, -40, 0}, {900, -30, 200}}, {{190, 30, 0}, {900, 40, 200}}, {{380, -30, 52}, {420, 30, 200}}};
    r.assets.solids.build(boxes(all));
    CHECK(r.start(entity("start", "idPlayerStart", at(-300, 0, 1))));
    r.run(1);
    r.game->placePlayer({290, 0, 1}, 0);
    r.run(30, forward());
    CHECK(r.game->playerFeet().x < 380 && r.logged("only crouching leads out") == 0);
    for (int i = 0; i < 900 && !r.logged("only crouching leads out"); ++i) r.run(0.1, forward());
    CHECK(r.logged("only crouching leads out") == 1 && r.logged("nothing leads out of that niche") == 0 && r.game->playerFeet().x > 420);
}

// Over a railing and down to a floor that goes on for ever, below everything that the characters walk on. Without their paths
// nobody can tell: it may be a part of the level.
TEST(who_gets_below_the_whole_level_is_put_back_up) {
    for (const bool paths : {true, false}) {
        Rig r;
        r.assets.solids.build(boxes({{{-900, -900, -20}, {400, 900, 0}}, {{-9000, -9000, -660}, {9000, 9000, -640}}}));
        if (paths) r.assets.nav = floorTo(380);
        CHECK(r.start(entity("start", "idPlayerStart", at(-300, 0, 1))));
        r.run(3);
        r.game->placePlayer({350, 0, 1}, 0);
        r.run(3, forward());
        CHECK(r.game->playerFeet().z < -630);
        for (int i = 0; i < 300 && !r.logged("below everything there is"); ++i) r.run(0.1, forward());
        CHECK(r.logged("below everything there is") == int(paths) && (r.game->playerFeet().z > -10) == paths);
    }
}

// There is nothing below the opening for a long way.
TEST(who_would_fall_on_crouching_out_of_a_niche_is_put_back) {
    Rig r;
    r.assets.solids.build(boxes({{{-900, -900, -20}, {440, 900, 0}}, {{440, -900, -700}, {2000, 900, -680}}, {{190, -30, 0}, {200, 30, 200}}, {{190, -40, 0}, {440, -30, 200}}, {{190, 30, 0}, {440, 40, 200}}, {{380, -30, 52}, {420, 30, 200}}}));
    CHECK(r.start(entity("start", "idPlayerStart", at(-300, 0, 1))));
    r.run(1);
    r.game->placePlayer({290, 0, 1}, 0);
    for (int i = 0; i < 900 && !r.logged("crouching leads out of that niche"); ++i) r.run(0.1, forward());
    CHECK(r.logged("to where nothing leads on") == 1 && r.game->playerFeet().x < 190 && r.game->playerFeet().z > -10);
}

// He has just come back into his game there, so nobody knows any more where he was before, and nothing leads from the start to here.
TEST(who_is_in_a_niche_after_loading_is_not_put_to_a_start_that_he_cannot_get_away_from) {
    Rig r;
    r.assets.solids.build(boxes({{{-900, -900, -20}, {440, 900, 0}}, {{60, -900, 0}, {70, 900, 400}}, {{440, -900, -700}, {2000, 900, -680}}, {{190, -30, 0}, {200, 30, 200}}, {{190, -40, 0}, {440, -30, 200}}, {{190, 30, 0}, {440, 40, 200}}, {{380, -30, 52}, {420, 30, 200}}}));
    r.assets.nav = floorTo(40);
    CHECK(r.start(entity("start_fromwasteland", "idPlayerStart", at(290, 0, 1))));  // the other one is at the middle
    bool told = false;
    for (int i = 0; i < 600; ++i) r.run(0.1, forward()), told |= r.game->hud().text.find("Crouch") != std::string::npos;
    CHECK(told && r.game->playerFeet().x > 200 && r.game->playerFeet().x < 440);
}

// Who has lost the player looks into the marked corners nearby, each of them only once, and not where another one just does.
TEST(who_lost_the_player_looks_into_corners) {
    // A chamber without a door, into which he vanishes.
    Rig r({{{-150, -850, 0}, {150, -830, 300}}, {{-150, -570, 0}, {150, -550, 300}}, {{-150, -850, 0}, {-130, -550, 300}}, {{130, -850, 0}, {150, -550, 300}}});
    r.assets.nav = floorTo(1000);
    const auto mark = [](const std::string& name, const char* type, int x, int y, const std::string& more = {}) { return entity(name, type, at(x, y, 0) + more); };
    CHECK(r.start(entity("guy", "idAI2", at(600, 0, 0) + facing(-1, 0) + carries("weapon/pump")) + entity("pal", "idAI2", at(640, 80, 0) + facing(-1, 0) + carries("weapon/pump")) +
                  mark("near", "idAISearchHintAuto", 300, -400) + mark("wall", "idAISearchHintAnimation", 500, -450, "searchAnim = \"ANIMOVERRIDE_SEARCH_LOOK_LEFT\";") +
                  mark("far", "idAISearchHintAuto", 300, 5000)));
    r.run(2);
    CHECK(!r.game->bandits().empty() && r.game->bandits()[0]->fighting());
    r.game->placePlayer({0, -700, 1}, 0);
    r.run(60);
    const int near = r.logged("searches at near"), wall = r.logged("searches at wall");
    CHECK(near >= 1 && near <= 2 && wall >= 1 && wall <= 2 && r.logged("searches at far") == 0);
    for (const std::unique_ptr<Bandit>& b : r.game->bandits()) CHECK(b->state() == Bandit::State::Idle);
}

// A pane with a wall over it that is shut on one side only: what lifts his head off that would set him down behind the glass.
TEST(nobody_is_pushed_out_behind_a_pane) {
    struct Pane : SolidQuery {
        bool deepest(const Capsule& c, Vec3 feet, float tolerance, Contact& out) const override {
            const float in = c.radius - feet.x;
            if (feet.x < -c.radius || in <= tolerance) return false;
            // High up the side counts that is nearer to him who is over the edge by now.
            const bool behind = feet.z > 80;
            out.normal = out.faceNormal = {behind ? -1.0f : 1.0f, 0, 0};
            out.depth = behind ? feet.x + c.radius + 0.1f : in;
            return true;
        }
        bool support(const Capsule&, Vec3, float, float) const override { return false; }
    } pane;
    const Capsule c{20, 72};
    // Low down it holds him off, and lets him slide along.
    Vec3 low = slideCapsule(pane, c, {20, 0, 40}, {-4, 4, 0}, false, 0.7f, nullptr);
    CHECK(low.x > 19 && low.y > 3);
    // Over the edge he stays on his side.
    const Vec3 high = slideCapsule(pane, c, {20, 0, 79}, {-3, 0, 3}, false, 0.7f, nullptr);
    CHECK(high.x > 15);
    // Who sits deep in something, as when a door shut on him, is let out all the same.
    CHECK(slideCapsule(pane, c, {8, 0, 40}, {0, 1, 0}, false, 0.7f, nullptr).x > 19);
}
