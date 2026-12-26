#include "engine/game/play/large_way.h"
#include "engine/game/play/tests/floor.h"
#include "tests/check.h"

using namespace rage;
using namespace rage::game;

TEST(a_large_one_comes_as_near_as_it_fits) {
    const NavMesh large = floorTo(400), ordinary = floorTo(1000);
    NavScratch scratch;
    NavPath way;
    const NavOptions o;
    CHECK(!large.findPath({-900, 0, 0}, {900, 0, 0}, o, scratch, way));
    CHECK(wayTowards(large, ordinary, {-900, 0, 0}, {900, 0, 0}, o, scratch, way));
    CHECK(!way.points.empty() && way.points.back().position.x > 250 && way.points.back().position.x <= 500);
    // Already as near as it gets; and nowhere at all.
    CHECK(!wayTowards(large, ordinary, {395, 0, 0}, {900, 0, 0}, o, scratch, way) && way.points.empty());
    CHECK(!wayTowards(large, ordinary, {-900, 0, 0}, {3000, 0, 0}, o, scratch, way));
}

TEST(one_who_cannot_come_stands_where_he_is_seen) {
    const NavMesh room = floorTo(400);
    const NavOptions o;
    const Vec3 from{0, 0, 0}, goal{900, 0, 0};
    // A wall with a window, a little to the left.
    const auto window = [](Vec3 p) { return p.y > 30 && p.y < 60; };
    const Vec3 there = nearestOpen(room, from, goal, o, window);
    CHECK(window(there) && there.x > 0);
    CHECK(length(nearestOpen(room, there, goal, o, window) - there) < 1.0f || nearestOpen(room, there, goal, o, window).x >= there.x);
    CHECK(nearestOpen(room, from, goal, o, [](Vec3) { return false; }).x > 250);
}
