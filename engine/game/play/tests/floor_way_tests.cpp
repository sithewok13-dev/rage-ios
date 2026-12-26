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
    // A beam at the height of the head shuts it.
    Ground shut({{{-600, -600, -50}, {600, 600, 0}}, {{-10, -600, 0}, {10, 300, 200}}, {{-10, 370, 0}, {10, 600, 200}}, {{-10, 300, 50}, {10, 370, 200}}});
    CHECK(shut.find({-300, -300, 0}, {300, -300, 0}).empty() && !shut.way.seeking());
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
    const std::vector<Aabb> shut{{{-5, -340, 0}, {5, -270, 120}}};
    const auto go = [&] {
        for (int i = 0; i < 2000 && g.way.seeking() && g.way.way(a).empty(); ++i) g.way.step(a, 600);
        return lengthOf(g.way.way(a));
    };
    g.way.seek(g.world, b, {}, shut);
    CHECK(go() > 1200);
    // Not if the way round is longer than it is worth.
    g.way.seek(g.world, b, {}, shut, 100);
    CHECK(go() < 750);
    g.way.seek(g.world, b, {}, {});
    CHECK(go() < 750);
}
