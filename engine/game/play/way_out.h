// Out of a place that the walkable floor of a level knows nothing of. In open country it leads right through the walls of
// a trailer or a shed: whoever follows it from inside stands before the wall for good.
#pragma once
#include <array>
#include <functional>
#include <map>
#include <queue>
#include <vector>

#include "engine/ai/nav/nav_mesh.h"
#include "engine/ai/nav/world_trace.h"

namespace rage::game {

// Whether nothing solid is on the first stretch of a way on foot, as high as somebody's chest.
bool wayIsFree(const BcmModel& solid, const std::vector<Vec3>& way, float stretch = 250);

// Whether somebody of the player's size walks straight from one point to another: over the ground, up and down no more
// than a step at a time or a drop that does no harm. `to` gets the height of the ground there. `trace` is what is solid.
using Traces = std::function<bool(Vec3 from, Vec3 to, TraceHit& hit)>;
bool walksTo(const Traces& trace, Vec3 from, Vec3& to);

// Whether something is above that place, not far over somebody's head.
bool hasRoof(const BcmModel& solid, Vec3 at);

// Whether the nearest floor is behind a wall, or there is none near.
bool isCutOff(const BcmModel& solid, const NavMesh& nav, Vec3 at);

// The same as findWayOut, but a piece at a time, so that it holds up no picture.
class WayOutSearch {
public:
    void begin(Vec3 from, Vec3 goal);
    void clear() { cells_.clear(), open_ = {}; }
    bool searching() const { return !cells_.empty(); }
    // Looks from so many more places. Whether it is found; it is over then, or if there is none.
    bool step(const BcmModel& solid, const NavMesh& nav, int places, std::vector<Vec3>& out);

private:
    struct Cell {
        Vec3 at;
        size_t before;
        float cost;
        bool done = false;
    };
    using Key = std::pair<int, int>;
    Vec3 goal_;
    std::vector<Cell> cells_;
    std::map<Key, size_t> known_;
    std::vector<Key> keys_;
    std::priority_queue<std::pair<float, size_t>, std::vector<std::pair<float, size_t>>, std::greater<>> open_;
    NavScratch scratch_;
    std::vector<Vec3> tried_;
};

// From `from` to a place on the floor from where the way to `goal` is free; `out` gets the corners, `from` not among
// them. False if there is none near. Takes a few milliseconds: only for who is cut off and has no free way.
bool findWayOut(const BcmModel& solid, const NavMesh& nav, Vec3 from, Vec3 goal, std::vector<Vec3>& out);

// Whether somebody is caught there: neither walking nor jumping nor dropping leads further than a few steps. In doubt it
// says no. `reached` gets what there is of it. A few milliseconds.
bool isPit(const Traces& trace, Vec3 from, Aabb& reached);

// The same, spread over many steps.
class PitSearch {
public:
    enum class Found : uint8_t { NotYet, Pit, NoPit };
    void begin(Vec3 from);
    void stop() { cells_.clear(); }
    bool searching() const { return !cells_.empty(); }
    Found step(const Traces& trace, int traces);  // about so many of them
    const Aabb& reached() const { return reached_; }

private:
    using Key = std::array<int, 3>;
    Key keyOf(Vec3 p) const;
    Found look(const Traces& trace, Vec3 at, int way, int& traces);  // one of the 16 ways from there
    Vec3 from_;
    std::vector<Vec3> cells_;
    std::map<Key, bool> known_;
    size_t cell_ = 0;
    int way_ = 0;
    Aabb reached_;
};

}  // namespace rage::game
