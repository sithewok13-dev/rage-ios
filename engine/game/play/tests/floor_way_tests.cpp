// The way on foot that is looked for on the ground itself.
#include "engine/game/play/floor_way.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

struct Ground {
    SolidWorld world;
    FloorWay way;
    explicit Ground(std::vector<Box> level) { world.build(boxes(level)); }
    std::vector<Vec3> find(Vec3 from, Vec3 to, const FloorWay::Links& lifts = {}) {
        way.clear(), way.seek(world, to, lifts);
        for (int i = 0; i < 2000 && way.seeking() && way.way(from).empty(); ++i) way.step(from, 600);
        return way.way(from);
    }
};
float lengthOf(const std::vector<Vec3>& w) {
    float l = 0;
    for (size_t i = 1; i < w.size(); ++i) l += length(w[i] - w[i - 1]);
    return l;
}

}  // namespace

TEST(the_way_goes_through_the_gap) {
    Ground g({{{-600, -600, -50}, {600, 600, 0}}, {{-10, -600, 0}, {10, 300, 200}}, {{-10, 370, 0}, {10, 600, 200}}});
    const std::vector<Vec3> w = g.find({-300, -300, 0}, {300, -300, 0});
    CHECK(w.size() > 2 && w.size() < 14);
    CHECK(lengthOf(w) > 1300 && lengthOf(w) < 1700);
    CHECK(length(w.back() - Vec3{300, -300, 0}) < 1);
    CHECK(g.way.way({5000, 0, 0}).empty());
    // A beam at the height of the knees shuts it.
    Ground shut({{{-600, -600, -50}, {600, 600, 0}}, {{-10, -600, 0}, {10, 300, 200}}, {{-10, 370, 0}, {10, 600, 200}}, {{-10, 300, 35}, {10, 370, 200}}});
    CHECK(shut.find({-300, -300, 0}, {300, -300, 0}).empty() && !shut.way.seeking());
}

TEST(one_crouches_where_nothing_else_leads) {
    const std::vector<Box> room{{{-600, -600, -50}, {600, 600, 0}}, {{-10, -600, 0}, {10, 300, 200}}, {{-10, 370, 0}, {10, 600, 200}}, {{-10, 300, 60}, {10, 370, 200}}};
    const Vec3 a{-300, -300, 0}, b{300, -300, 0};
    Ground low(room);
    CHECK(lengthOf(low.find(a, b)) > 1300);
    const auto under = [](const FloorWay& way) {
        for (int x = -60; x <= 60; x += 4)
            if (way.low({float(x), 335, 0})) return true;
        return false;
    };
    CHECK(!low.way.low(a) && under(low.way) && !low.way.low(b));
    // Not to save a few steps.
    std::vector<Box> more = room;
    more[2] = {{-10, 370, 0}, {10, 480, 200}};
    Ground round(more);
    const std::vector<Vec3> w = round.find(a, b);
    CHECK(std::any_of(w.begin(), w.end(), [](Vec3 p) { return p.y > 480; }) && !under(round.way));
}

TEST(one_gets_onto_a_crate_where_nothing_else_leads) {
    // A window in a wall, high up, with a crate before it.
    for (const float high : {48.f, 80.f}) {
        Ground g({{{-600, -600, -50}, {600, 600, 0}}, {{-10, -600, 0}, {10, -60, 300}}, {{-10, 60, 0}, {10, 600, 300}}, {{-10, -60, 0}, {10, 60, high}}, {{-120, -60, 0}, {-10, 60, high}}});
        CHECK(g.find({-400, 0, 0}, {400, 0, 0}).empty() == (high > 60));
    }
}

TEST(stairs_drops_and_lifts) {
    std::vector<Box> level{{{-600, -600, -50}, {0, 600, 0}}, {{0, -600, -50}, {600, 600, 100}}};
    // Down is a jump, up there is no way.
    Ground g(level);
    CHECK(!g.find({300, 0, 100}, {-300, 0, 0}).empty());
    CHECK(g.find({-300, 0, 0}, {300, 0, 100}).empty());
    // With a lift there is.
    const std::vector<Vec3> w = g.find({-300, 0, 0}, {300, 0, 100}, {{{-40, 200, 0}, {-40, 200, 100}, 40}});
    CHECK(!w.empty() && lengthOf(w) > 700);
    for (int i = 0; i < 6; ++i) level.push_back({{-float(6 - i) * 16, 400, 0}, {0, 500, float(i + 1) * 16}});
    Ground stairs(level);
    CHECK(!stairs.find({-300, 0, 0}, {300, 0, 100}).empty());
}

TEST(a_locked_door_is_walked_round) {
    // Two openings; the nearer one is locked.
    Ground g({{{-600, -600, -50}, {600, 600, 0}}, {{-10, -600, 0}, {10, -340, 200}}, {{-10, -270, 0}, {10, 300, 200}}, {{-10, 370, 0}, {10, 600, 200}}});
    const Vec3 a{-300, -300, 0}, b{300, -300, 0};
    CHECK(lengthOf(g.find(a, b)) < 750);
    const Aabb near{{-5, -340, 0}, {5, -270, 120}}, far{{-5, 300, 0}, {5, 370, 120}};
    const auto go = [&] {
        for (int i = 0; i < 2000 && g.way.seeking() && g.way.way(a).empty(); ++i) g.way.step(a, 600);
        return lengthOf(g.way.way(a));
    };
    g.way.seek(g.world, b, {}, {{near}});
    CHECK(go() > 1200);
    // Both are, but the nearer one never opens.
    g.way.seek(g.world, b, {}, {{near}, {far}});
    CHECK(go() < 750);
    g.way.seek(g.world, b, {}, {{near, true}, {far}});
    CHECK(go() > 1200);
    g.way.seek(g.world, b, {}, {});
    CHECK(go() < 750);
    // While another one is looked for, the last one is still good for whoever is on it.
    g.way.seek(g.world, b, {}, {{near}});
    CHECK(g.way.way(a).empty());
    CHECK(lengthOf(g.way.meanwhile({0, -300, 0})) > 250 && lengthOf(g.way.meanwhile({0, -300, 0})) < 400);
    CHECK(g.way.meanwhile({-300, 300, 0}).empty());
    g.way.seek(g.world, a, {}, {{near}});
    CHECK(g.way.meanwhile({0, -300, 0}).empty());
    CHECK(FloorWay::crosses({-300, -300, 0}, {300, -300, 0}, near) && !FloorWay::crosses({-300, 0, 0}, {300, 0, 0}, near));
}

TEST(whoever_stands_on_a_lift_finds_the_way_off_it) {
    // A shaft with nothing in it but the lift, and a floor beside each of its ends.
    Ground g({{{-600, -600, -50}, {-150, 600, 0}}, {{150, -600, 350}, {600, 600, 400}}});
    const FloorWay::Links lift{{{0, 0, 0}, {0, 0, 400}, 180}};
    const std::vector<Vec3> up = g.find({40, 30, 24}, {400, 0, 400}, lift);
    CHECK(!up.empty() && lengthOf(up) > 700);
    CHECK(!g.find({40, 30, 424}, {400, 0, 400}, lift).empty());
    CHECK(!g.find({-400, 0, 0}, {400, 0, 400}, lift).empty());
    CHECK(g.find({40, 30, 200}, {400, 0, 400}, lift).empty());
    // Straight off it, from wherever he stands, and not to its middle first.
    const std::vector<Vec3> off = g.find({100, 30, 424}, {400, 0, 400}, lift);
    CHECK(off.size() > 1 && off[1].x > 100);
}

TEST(the_bomb_car_goes_where_nobody_walks) {
    // A wall across the room, with a gap under a part of it.
    Ground g({{{-900, -600, -50}, {900, 600, 0}}, {{-10, -600, 0}, {10, 300, 200}}, {{-10, 300, 40}, {10, 400, 200}}, {{-10, 400, 0}, {10, 600, 200}}});
    const Vec3 store{600, -200, 0}, player{-600, -200, 0};
    CHECK(g.find(player, store).empty());
    g.way.clear(), g.way.seek(g.world, store, {}, {}, FloorWay::To::ByCar);
    for (int i = 0; i < 2000 && g.way.seeking() && g.way.way(player).empty(); ++i) g.way.step(player, 600);
    const std::vector<Vec3> w = g.way.way(player);
    CHECK(w.size() > 1 && w.back().x < 0 && w.back().x > -100 && w.back().y > 250 && w.back().y < 450);
    const std::vector<Vec3> on = g.way.beyond(w.back());
    CHECK(on.size() > 10 && length(on.back() - store) < 1);
    // On this side it is the whole way.
    CHECK(!g.way.way({500, 0, 0}).empty() && length(g.way.way({500, 0, 0}).back() - store) < 100);
}

TEST(what_lies_in_a_niche_is_reached_from_before_it) {
    // A hole in a wall, behind a lip that is too high to step over.
    Ground g({{{-900, -900, -50}, {900, 900, 0}}, {{100, -900, 0}, {200, -40, 200}}, {{100, 40, 0}, {200, 900, 200}}, {{100, -40, 0}, {110, 40, 45}}, {{190, -40, 0}, {200, 40, 200}}});
    const std::vector<Vec3> w = g.find({-600, 300, 0}, {150, 0, 0});
    CHECK(lengthOf(w) > 750 && lengthOf(w) < 1000);
}

TEST(one_drops_down_from_a_ledge_but_not_from_a_roof) {
    for (const float high : {200.f, 300.f, 400.f}) {
        Ground g({{{-900, -300, -50}, {900, 300, 0}}, {{-900, -300, 0}, {0, 300, high}}});
        CHECK(g.find({-600, 0, high}, {500, 0, 0}).empty() == (high > 380));
        CHECK(g.find({500, 0, 0}, {-600, 0, high}).empty());
    }
}

TEST(the_way_is_also_found_from_the_top_of_a_barrel) {
    Ground g({{{-900, -900, -50}, {900, 900, 0}}, {{-15, -15, 0}, {15, 15, 45}}});
    CHECK(lengthOf(g.find({0, 0, 45}, {500, 0, 0})) > 400);
}

TEST(what_is_fenced_in_is_reached_as_far_as_the_fence) {
    // A cage, with walls too high to climb.
    Ground g({{{-900, -900, -50}, {900, 900, 0}}, {{190, -110, 0}, {200, 110, 200}}, {{400, -110, 0}, {410, 110, 200}}, {{190, -110, 0}, {410, -100, 200}}, {{190, 100, 0}, {410, 110, 200}}});
    CHECK(g.find({-600, 0, 0}, {300, 0, 0}).empty());
    g.way.seek(g.world, {300, 0, 0}, {}, {}, FloorWay::To::Near);
    for (int i = 0; i < 2000 && g.way.seeking(); ++i) g.way.step({-600, 0, 0}, 600);
    CHECK(lengthOf(g.way.way({-600, 0, 0})) > 800);
    // Also under a roof.
    Ground in({{{-900, -900, -50}, {900, 900, 0}}, {{190, -110, 0}, {200, 110, 160}}, {{400, -110, 0}, {410, 110, 160}}, {{190, -110, 0}, {410, -100, 160}}, {{190, 100, 0}, {410, 110, 160}}, {{-900, -900, 160}, {900, 900, 180}}});
    in.way.seek(in.world, {300, 0, 0}, {}, {}, FloorWay::To::Near);
    for (int i = 0; i < 2000 && in.way.seeking(); ++i) in.way.step({-600, 0, 0}, 600);
    CHECK(lengthOf(in.way.way({-600, 0, 0})) > 800);
}

TEST(who_is_fenced_in_is_reached_at_the_fence_and_not_from_behind_a_wall_nearby) {
    // The cage again, and beside it a long wall that is open only at one end. Right behind that wall it is not far to the cage.
    Ground g({{{-900, -900, -50}, {900, 900, 0}}, {{190, -110, 0}, {200, 110, 200}}, {{400, -110, 0}, {410, 110, 200}}, {{190, -110, 0}, {410, -100, 200}}, {{190, 100, 0}, {410, 110, 200}}, {{480, -900, 0}, {490, 600, 200}}});
    g.way.seek(g.world, {300, 0, 0}, {}, {}, FloorWay::To::Near);
    for (int i = 0; i < 2000 && g.way.seeking(); ++i) g.way.step({700, 0, 0}, 600);
    CHECK(lengthOf(g.way.way({700, 0, 0})) > 1200);
}

TEST(who_stands_behind_a_counter_is_not_reached_through_the_wall_behind_him) {
    // The wall is no more than opaque and shut for the player, the counter only shut for him. The door is far to the right.
    for (const bool door : {true, false}) {
        std::vector<Box> level{{{-900, -900, -50}, {900, 900, 0}}, {{-900, 200, 0}, {door ? 700.0f : 900.0f, 210, 200}, kContentsOpaque | kContentsPlayerClip}};
        for (const Aabb& side : {Aabb{{-110, -110, 0}, {-100, 110, 200}}, Aabb{{100, -110, 0}, {110, 110, 200}}, Aabb{{-110, -110, 0}, {110, -100, 200}}, Aabb{{-110, 100, 0}, {110, 110, 200}}})
            level.push_back({side.min, side.max, kContentsPlayerClip});
        Ground g(level);
        g.way.seek(g.world, {0, 0, 0}, {}, {}, FloorWay::To::Near);
        for (int i = 0; i < 2000 && g.way.seeking(); ++i) g.way.step({0, 500, 0}, 600);
        const std::vector<Vec3> w = g.way.way({0, 500, 0});
        // Where there is none he is at least led up to the wall.
        CHECK(w.size() > 1 && (door ? lengthOf(w) > 1300 && w[w.size() - 2].y < 200 : lengthOf(w) < 700));
    }
}

TEST(who_sits_against_something_solid_is_reached_from_where_he_is_seen) {
    // What he leans on goes round his chest, but not as high as his head: from close by no place looks as if it were his.
    Ground g({{{-900, -900, -50}, {900, 900, 0}}, {{-20, -20, 40}, {20, 20, 60}}});
    g.way.seek(g.world, {0, 0, 0}, {}, {}, FloorWay::To::Near);
    CHECK(g.way.size() == 0 && g.way.seeking());
    for (int i = 0; i < 2000 && g.way.seeking(); ++i) g.way.step({-700, 0, 0}, 600);
    CHECK(lengthOf(g.way.way({-700, 0, 0})) > 250);
    // And where there is no floor at all it comes to an end.
    Ground none({{{5000, 5000, -50}, {5100, 5100, 0}}});
    none.way.seek(none.world, {0, 0, 0}, {}, {}, FloorWay::To::Near);
    for (int i = 0; i < 20 && none.way.seeking(); ++i) none.way.step({-700, 0, 0}, 600);
    CHECK(!none.way.seeking() && none.way.way({-700, 0, 0}).empty());
}

TEST(a_long_drop_is_only_taken_downwards) {
    Ground g({{{-600, -600, -50}, {0, 600, 0}}, {{0, -600, -50}, {600, 600, 500}}});
    const Vec3 low{-300, 0, 0}, high{300, 0, 500};
    CHECK(g.find(high, low).empty());
    const FloorWay::Links drop{{{40, 200, 500}, {-60, 200, 0}, 40, kNoEntity, true}};
    const std::vector<Vec3> w = g.find(high, low, drop);
    CHECK(!w.empty() && lengthOf(w) > 900 && lengthOf(w) < 1700);
    CHECK(g.find(low, high, drop).empty() && !g.way.seeking());
}

TEST(what_stands_askew_is_not_as_big_as_its_box) {
    // A passage with a door across it at an angle, and the player close before that: he has to go out and round.
    Ground g({{{-900, -600, -50}, {900, 600, 0}}, {{-400, 100, 0}, {400, 110, 200}}, {{-400, -110, 0}, {400, -100, 200}}});
    const Vec3 player{-20, 40, 0}, goal{300, 0, 0};
    const float half = 150, k = std::sqrt(0.5f);
    const std::shared_ptr<const SolidShape> leaf = boxShape({{-half, -5, 0}, {half, 5, 150}});
    CHECK(leaf);
    const LevelSolids::Standing door{leaf, {}, Axis{{k, k, 0}, {-k, k, 0}, {0, 0, 1}}, {{-half * k, -half * k, 0}, {half * k, half * k, 150}}};
    CHECK(lengthOf(g.find(player, goal)) < 400);
    g.way.seek(g.world, goal, {}, {{door.box, true, door}});
    for (int i = 0; i < 2000 && g.way.seeking() && g.way.way(player).empty(); ++i) g.way.step(player, 600);
    CHECK(lengthOf(g.way.way(player)) > 900);
}

TEST(the_way_along_a_ledge_keeps_off_its_edge) {
    // A platform that is reached from one end, right at its edge.
    Ground g({{{-900, -300, -50}, {900, 300, 0}}, {{-600, 10, 0}, {600, 300, 64}}, {{-660, 10, 0}, {-600, 40, 32}}, {{-720, 10, 0}, {-660, 40, 16}}, {{-630, 10, 0}, {-600, 40, 48}}});
    const std::vector<Vec3> w = g.find({-800, 16, 0}, {560, 20, 64});
    CHECK(w.size() > 1);
    for (size_t i = 1; i + 1 < w.size(); ++i) {
        // What is a straight line for longer has the platform to both sides.
        if (std::min(w[i - 1].z, w[i].z) < 60 || length(w[i] - w[i - 1]) < 60) continue;
        for (float t = 0.1f; t < 1; t += 0.1f) CHECK(lerp(w[i - 1], w[i], t).y > 10 + 11);
    }
}

TEST(nobody_drops_through_a_floor) {
    // An upper floor over all of it, with a hole in one corner.
    Ground g({{{-600, -600, -50}, {600, 600, 0}}, {{-600, -600, 116}, {600, 400, 136}}, {{-600, 400, 116}, {400, 600, 136}}, {{-620, -620, 0}, {-600, 620, 300}}, {{600, -620, 0}, {620, 620, 300}},
              {{-620, -620, 0}, {620, -600, 300}}, {{-620, 600, 0}, {620, 620, 300}}});
    const std::vector<Vec3> w = g.find({-300, -300, 136}, {-300, -300, 0});
    CHECK(w.size() > 2 && std::any_of(w.begin(), w.end(), [](Vec3 p) { return p.x > 380 && p.y > 380; }));
}

TEST(one_jumps_over_a_gap_only_if_nothing_else_leads_there) {
    const Box left{{-900, -300, -50}, {-60, 300, 0}}, right{{60, -300, -50}, {900, 300, 0}};
    const Vec3 a{-600, 0, 0}, b{600, 0, 0};
    Ground gap({left, right});
    CHECK(!gap.find(a, b).empty() && lengthOf(gap.way.way(a)) < 1500);
    Ground bridge({left, right, {{-60, 200, -50}, {60, 300, 0}}});
    const std::vector<Vec3> w = bridge.find(a, b);
    CHECK(std::any_of(w.begin(), w.end(), [](Vec3 p) { return p.y > 150; }));
    // But not first through what never opens.
    bridge.way.seek(bridge.world, b, {}, {{{{-60, 200, 0}, {60, 300, 120}}, true}});
    for (int i = 0; i < 2000 && bridge.way.seeking() && bridge.way.way(a).empty(); ++i) bridge.way.step(a, 600);
    CHECK(!bridge.way.way(a).empty() && lengthOf(bridge.way.way(a)) < 1250);
    // Too wide, too high, and through a wall.
    Ground wide({{{-900, -300, -50}, {-150, 300, 0}}, right});
    CHECK(wide.find(a, b).empty() && !wide.way.seeking());
    Ground high({left, {{60, -300, -50}, {900, 300, 60}}});
    CHECK(high.find(a, {600, 0, 60}).empty());
    Ground wall({left, right, {{-5, -300, -50}, {5, 300, 200}}});
    CHECK(wall.find(a, b).empty());
}

// A hollow with a run up to its rim on one side: whoever is in it already gets out with a hop, and does not go back for the run.
TEST(nobody_goes_back_for_a_run_that_he_does_not_need) {
    const std::vector<Box> all{{{-900, -300, -50}, {-60, 300, 30}}, {{-60, -300, -50}, {40, 300, 15}}, {{40, -300, -50}, {900, 300, 55}}};
    Ground g(all);
    const Vec3 b{600, 0, 55};
    CHECK(!g.find({-600, 0, 30}, b).empty());
    const std::vector<Vec3> w = g.way.way({-10, 0, 15});
    CHECK(w.size() > 1);
    for (const Vec3 p : w) CHECK(p.x > -20);
}

TEST(one_crouches_only_if_nothing_else_leads_there) {
    // A wall with a hole at its foot, for whoever crouches if it is high enough.
    const std::vector<Box> all{{{-600, -600, -50}, {600, 600, 0}}, {{-60, -600, 0}, {60, 300, 200}}, {{-60, 370, 0}, {60, 600, 200}}};
    const Vec3 a{-300, 335, 0}, b{300, 335, 0};
    for (const float high : {58.f, 45.f}) {
        std::vector<Box> level = all;
        level.push_back({{-60, 300, high}, {60, 370, 200}});
        Ground g(level);
        const std::vector<Vec3> w = g.find(a, b);
        CHECK(w.empty() == (high < 50) && (!w.empty() || !g.way.seeking()));
        for (const Vec3 p : w) CHECK(std::fabs(p.x) > 60 || (p.y > 300 && p.y < 370));
    }
    // With a gap further on, he goes there.
    std::vector<Box> level{all[0], {{-60, -200, 0}, {60, 300, 200}}, {{-60, 300, 58}, {60, 370, 200}}, all[2]};
    Ground open(level);
    CHECK(lengthOf(open.find(a, b)) > 1000);
}

TEST(nobody_falls_through_the_floor_of_a_storey) {
    // Two storeys, lower than a drop: down only where the upper floor ends.
    const Box low{{-900, -300, -50}, {900, 300, 0}};
    Ground closed({low, {{-900, -300, 90}, {900, 300, 100}}, {{-900, -300, 0}, {900, -290, 300}}});
    CHECK(closed.find({-600, 0, 100}, {600, 0, 0}).empty() && !closed.way.seeking());
    Ground open({low, {{-900, -300, 90}, {300, 300, 100}}});
    const std::vector<Vec3> w = open.find({-600, 0, 100}, {-600, 200, 0});
    CHECK(std::any_of(w.begin(), w.end(), [](Vec3 p) { return p.x > 290; }));
}
