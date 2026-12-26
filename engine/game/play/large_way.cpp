#include "engine/game/play/large_way.h"

#include <algorithm>
#include <cmath>

namespace rage::game {

bool wayTowards(const NavMesh& large, const NavMesh& ordinary, Vec3 from, Vec3 goal, const NavOptions& options, NavScratch& scratch, NavPath& out) {
    constexpr float kApart = 150;  // units between the places that are tried
    constexpr int kTries = 12;
    NavOptions walk = options;
    walk.traversals = nullptr, walk.moves = NavOptions().moves;  // the numbers are those of the other mesh
    NavPath way;
    out.points.clear();
    if (!ordinary.findPath(from, goal, walk, scratch, way) || way.points.size() < 2) return false;
    int tries = 0;
    float since = kApart;
    for (size_t i = way.points.size() - 1; i > 0; --i) {
        const Vec3 b = way.points[i].position, a = way.points[i - 1].position;
        const float l = length(b - a);
        float t = kApart - since;
        for (; t <= l && tries < kTries; t += kApart, ++tries) {
            const Vec3 to = b + (a - b) * (l > 0 ? t / l : 0);
            if (length(to - from) < 60) return false;
            if (large.findPath(from, to, options, scratch, out)) return true;
        }
        since = l - (t - kApart);
        if (tries >= kTries) break;
    }
    out.points.clear();
    return false;
}

Vec3 nearestOpen(const NavMesh& nav, Vec3 from, Vec3 goal, const NavOptions& options, const std::function<bool(Vec3)>& open) {
    const Vec3 ahead = nav.walkStraight(from, goal, options).end;
    Vec3 best = ahead;
    float least = 1e9f;
    const auto look = [&](Vec3 p) {
        // Not to and fro between two that are as good.
        const float d = length(goal - p) + 0.5f * length(p - from);
        if (d < least && open(p)) least = d, best = p;
    };
    look(ahead), look(from);
    for (int i = 0; i < 12; ++i)
        for (const float far : {40.0f, 90.0f, 160.0f}) {
            const float a = float(i) * kPi / 6;
            look(nav.walkStraight(from, from + Vec3{std::cos(a), std::sin(a), 0} * far, options).end);
        }
    return best;
}

}  // namespace rage::game
