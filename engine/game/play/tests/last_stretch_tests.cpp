// The way up to a door on a slope that no road leads to.
#include "engine/game/play/last_stretch.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

struct Slope {
    SolidWorld world;
    LastStretch last;
    explicit Slope(const std::vector<Box>& level) { world.build(boxes(level)); }
    std::vector<Vec3> look(Vec3 feet, Vec3 goal) {
        const Traces trace = [&](Vec3 a, Vec3 b, TraceHit& hit) { return traceSegment(world.model(), a, b, kContentsSolid | kContentsPlayerClip, hit); };
        return last.look(world, nullptr, trace, {feet, goal}, feet, goal);
    }
    std::vector<Vec3> find(Vec3 feet, Vec3 goal) {
        std::vector<Vec3> way = look(feet, goal);
        for (int i = 0; i < 4000 && way.empty() && last.seeking(); ++i) {
            last.step(feet, 800);
            if (i % 30 == 0) way = look(feet, goal);
        }
        return way.empty() ? look(feet, goal) : way;
    }
};

// A terrace as high as somebody, with steps up to it at the far end.
std::vector<Box> terrace(bool steps) {
    std::vector<Box> all{{{-1200, -1200, -50}, {1200, 1200, 0}}, {{200, -1200, 0}, {1200, 1200, 90}}};
    for (int i = 0; i < 5 && steps; ++i) all.push_back({{200 - 40.0f * float(5 - i), 900, 0}, {200, 1100, 15.0f * float(i + 1)}});
    return all;
}

}  // namespace

TEST(where_the_straight_line_goes_up_a_wall_the_ground_is_searched) {
    Slope s(terrace(true));
    const Vec3 feet{-500, 0, 0}, door{700, 0, 90};
    const std::vector<Vec3> way = s.find(feet, door);
    CHECK(s.last.needed() && way.size() > 2);
    CHECK(std::any_of(way.begin(), way.end(), [](Vec3 p) { return p.y > 850; }));
    CHECK(!way.empty() && length(way.back() - door) < 1);
    // Another goal, to which one just walks.
    CHECK(s.look(feet, {-500, 900, 0}).empty() && !s.last.needed());
}

TEST(where_nothing_leads_up_the_search_ends) {
    Slope s(terrace(false));
    CHECK(s.find({-500, 0, 0}, {700, 0, 90}).empty());
    CHECK(s.last.needed() && !s.last.seeking());
}

TEST(what_is_near_or_very_far_is_no_last_stretch) {
    Slope s(terrace(true));
    CHECK(s.look({-100, 0, 0}, {300, 0, 90}).empty() && !s.last.needed());
    CHECK(s.look({-9000, 0, 0}, {700, 0, 90}).empty() && !s.last.needed());
}
