// Path finding and floor queries for one size of character.
//
//   rage::NavMesh nav;
//   if (!rage::loadNavMesh(game, "game/wasteland1/ghost_hideout", "aas_monster48", nav, error)) ...
//   rage::NavScratch scratch;             // one per thread, reused between calls
//   rage::NavPath path;
//   if (nav.findPath(self, target, {}, scratch, path)) follow(path.points);
//
// Positions are the character's feet, in world units with z up. Following a path: walk straight to
// points[1]; when its move is not Walk, do that move from points[0] first, and so on. Heights of
// points lie on the simplified navigation floor, so let collision settle the character.
//
// All queries are const and may run on several threads, each with its own NavScratch.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "engine/ai/nav/aas.h"

namespace rage {

class GameData;

enum class NavMove : uint8_t {
    Walk,
    Drop,         // off a ledge, up to maxDrop
    BarrierDown,  // down from something waist-high
    BarrierUp,    // jump up onto something waist-high
    Traversal,    // plays an animation; see NavPoint::traversal
    Door,         // through a door that the file knows nothing of; only after joinDoors()
    Stairs,       // not in the file; see NavMesh::join
};
constexpr uint32_t navMoveBit(NavMove m) { return 1u << uint32_t(m); }
constexpr uint32_t kNavWalkOnly = navMoveBit(NavMove::Walk);
constexpr uint32_t kNavDefaultMoves = kNavWalkOnly | navMoveBit(NavMove::Drop) |
                                      navMoveBit(NavMove::BarrierDown) | navMoveBit(NavMove::BarrierUp);
constexpr uint32_t kNavAllMoves = kNavDefaultMoves | navMoveBit(NavMove::Traversal);

// Finds the few of many boxes that are near some place, seen from above.
class NavGrid {
public:
    void build(const Aabb* boxes, size_t count);
    // Calls fn(index), which says whether to stop; some may come more than once.
    template <class Fn>
    bool any(Vec3 low, Vec3 high, Fn&& fn) const {
        if (first_.empty() || !(low.x <= bounds_.max.x && low.y <= bounds_.max.y && high.x >= bounds_.min.x && high.y >= bounds_.min.y)) return false;
        const int x1 = cell(high.x, 0), y1 = cell(high.y, 1);
        for (int y = cell(low.y, 1); y <= y1; ++y)
            for (int x = cell(low.x, 0); x <= x1; ++x)
                for (uint32_t i = first_[size_t(y * kSide + x)]; i < first_[size_t(y * kSide + x) + 1]; ++i)
                    if (fn(items_[i])) return true;
        return false;
    }

private:
    static constexpr int kSide = 48;
    int cell(float at, int axis) const { return int(clampf((at - bounds_.min[axis]) * scale_[axis], 0, float(kSide - 1))); }

    Aabb bounds_;
    Vec3 scale_;
    std::vector<uint32_t> first_, items_;  // items_[first_[c]..first_[c + 1]) are those in cell c
};

// Things that are in the way right now, such as closed doors. Boxes are the obstacles themselves;
// queries grow them by the character's half width. A box the character is already in is ignored.
struct NavOptions {
    uint32_t moves = kNavDefaultMoves;
    float maxDrop = 1e9f;               // the files hold drops up to 900 units
    const Aabb* obstacles = nullptr;
    size_t obstacleCount = 0;
    float throughObstacle = 0;          // above 0: findPath may lead through one, as if it took so many seconds
    const NavGrid* grid = nullptr;      // of the obstacles; a search through many makes its own
    float snapDistance = 96;            // how far start and goal may be from the floor
    uint64_t mostWork = 0;              // above 0: findPath gives up after so many links, see NavScratch::work
    // Above 0: a way that does not lead to the goal is of no use unless it ends this near to it. Where that is known not to be, findPath
    // gives up at once and returns no points; it may still return one that ends further off.
    float within = 0;
    // One number for each of NavMesh::traversals(): those with a negative one are not for this character. Null: all are.
    const std::vector<int>* traversals = nullptr;
};

struct NavHit {
    uint32_t area = 0;  // 0: nothing found
    Vec3 position;      // on the floor of the area
    float distance = 0;
    explicit operator bool() const { return area != 0; }
};

struct NavPoint {
    Vec3 position;
    NavMove move = NavMove::Walk;  // how to get here from the previous point
    int32_t traversal = -1;        // index into NavMesh::traversals() if known
    uint32_t area = 0;
};

struct NavPath {
    std::vector<NavPoint> points;  // starts at the start position on the floor
    bool complete = false;         // false: ends as close to the goal as one can get
    float seconds = 0;             // estimate at the file's running speed
    float length() const;
};

struct NavWalk {
    bool reached = false;
    Vec3 end;           // the target on the floor, or where the floor or an obstacle stopped the walk
    uint32_t area = 0;
};

struct NavScratch {
    struct Node {
        float cost;
        uint32_t parent;
        uint32_t stamp = 0;
        bool closed;
        // What obstacles on the link itself cost, the same from wherever one comes to it.
        uint32_t heldStamp = 0;
        float held;
    };
    std::vector<Node> nodes;
    std::vector<std::pair<float, uint32_t>> heap;
    uint32_t stamp = 0;
    NavGrid grid;
    uint64_t work = 0;  // links looked at so far by all searches: what they cost, whatever the machine is busy with

    // Where searches without a way got to before they knew it. Nothing leads out of there as long as no less is in the
    // way, so the next one that begins in there knows when it has come as close to its goal as it can. It finds what it
    // would have found, only sooner. Shared, as a copy of this is made now and then.
    struct Flood {
        uint64_t mesh = 0;
        uint32_t moves = 0;
        float maxDrop = 0;
        bool anyTraversal = true;
        std::vector<int> traversals;
        std::vector<Aabb> obstacles;
        std::vector<uint64_t> links;  // a bit for each
        size_t count = 0;
        bool has(uint32_t link) const { return links[link / 64] >> (link % 64) & 1; }
    };
    static constexpr size_t kFloods = 12;
    std::vector<std::shared_ptr<const Flood>> floods;  // the last one used comes last
    uint64_t isLong = 2000;                            // links; a shorter search is not worth it
    std::vector<uint32_t> begins, reached;             // links, of the search that is being made
};

class NavMesh {
public:
    // Areas that are not proper polygons are left out. False if nothing usable remains.
    bool build(const AasFile& file, std::string& error);

    bool empty() const { return areas_.empty(); }
    const AasSettings& settings() const { return settings_; }
    float agentRadius() const { return radius_; }
    const std::vector<AasCover>& cover() const { return cover_; }
    const std::vector<AasTraversal>& traversals() const { return traversals_; }

    // Area numbers are those of the file: 1 .. areaCount() - 1. Unusable ones have no corners.
    size_t areaCount() const { return areas_.size(); }
    size_t cornerCount(uint32_t area) const { return areas_[area].count; }
    Vec3 corner(uint32_t area, size_t i) const { return corners_[areas_[area].first + i]; }  // counter-clockwise

    // Some files end the floor on both sides of a door without a link. Joins such floors at the given doors, each within
    // `reach`; only who asks for NavMove::Door goes there. Returns how many it joined.
    size_t joinDoors(const std::vector<Vec3>& doors, float reach);

    // The closest point on the floor within maxDistance. Prefers floor below p to floor above it.
    NavHit nearest(Vec3 p, float maxDistance = 96) const;

    // The way from `from` to `to`. Returns false, with the way to the closest reachable place, when there
    // is none; points is empty if `from` or `to` is nowhere near the floor.
    bool findPath(Vec3 from, Vec3 to, const NavOptions& options, NavScratch& scratch, NavPath& out) const;

    // Which piece of floor an area belongs to: from one to another there is no way but an animated move. Rooms behind
    // some doors are pieces of their own.
    uint32_t island(uint32_t area) const { return islands_[area]; }

    // Which areas findPath can get to from this one while nothing is in the way, by area. Much faster than to look for
    // the way to each of many places.
    std::vector<bool> reach(uint32_t area, const NavOptions& options) const;

    // Can a character walk in a straight line, without jumping or dropping?
    NavWalk walkStraight(Vec3 from, Vec3 to, const NavOptions& options = {}) const;

    // Places between which the player can walk although the file does not say so. Only searches that ask for
    // NavMove::Stairs use them.
    struct Join {
        uint32_t from = 0, to = 0;  // areas
        Vec3 start, end;
    };
    void join(const std::vector<Join>& joins);

private:
    void findIslands();
    void changed();  // whenever the links are others
    // The flood that tells most about a search from links `begins`, and how near to `to` it can come: below 0 if none tells anything.
    float nearestLeft(const NavScratch& scratch, const NavOptions& options, uint32_t area, Vec3 to, size_t& flood) const;
    void remember(NavScratch& scratch, const NavOptions& options) const;
    struct Area {
        uint32_t first = 0, count = 0;            // corners_
        uint32_t firstHull = 0, hullCount = 0;    // hull_
        uint32_t firstLink = 0, linkCount = 0;    // links_
        Aabb box;
    };
    struct Link {
        Vec3 start, end;
        Vec3 left, right;  // for walking: the shared border, seen in the direction of travel
        uint32_t to = 0;
        float seconds = 0;
        NavMove move = NavMove::Walk;
        int32_t traversal = -1;
    };

    static bool allowed(const Link& l, const NavOptions& options);
    Vec3 closestOnArea(const Area& a, Vec3 p) const;
    float floorHeight(const Area& a, float x, float y) const;
    bool containsXY(const Area& a, float x, float y, float slack) const;
    uint32_t stepInto(uint32_t from, Vec3 p) const;
    NavWalk walk(uint32_t area, Vec3 from, Vec3 to, const NavOptions& options) const;
    bool blocked(Vec3 a, Vec3 b, const NavOptions& options) const;
    void addWalkRun(const std::vector<uint32_t>& chain, size_t first, size_t last, Vec3 from, Vec3 to,
                    uint32_t toArea, const NavOptions& options, NavPath& out) const;

    AasSettings settings_;
    float radius_ = 0;
    std::vector<Area> areas_;
    std::vector<Vec3> corners_;  // as in the file: carries the heights, and may be concave by a hair
    std::vector<Vec2> hull_;     // convex outline without superfluous corners, for tests from above
    std::vector<Link> links_;
    struct End {
        Vec3 at;
        uint32_t to;
    };
    std::vector<End> ends_;  // of the links once more, close together: all of them are looked at in a row
    uint64_t id_ = 0;        // no two that differ have the same
    std::vector<uint32_t> islands_;  // by area
    std::vector<uint32_t> stairs_;   // links
    std::vector<AasCover> cover_;
    std::vector<AasTraversal> traversals_;
};

// Fails when the map has no file for this size of character.
bool loadNavMesh(const GameData& game, const std::string& map, const std::string& aasName, NavMesh& out,
                 std::string& error);

}  // namespace rage
