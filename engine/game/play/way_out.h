// Out of a place that the walkable floor of a level knows nothing of. In open country it leads right through the walls of
// a trailer or a shed: whoever follows it from inside stands before the wall for good.
#pragma once
#include <array>
#include <functional>
#include <map>
#include <queue>
#include <set>
#include <utility>
#include <vector>

#include "engine/ai/nav/nav_mesh.h"
#include "engine/ai/nav/world_trace.h"
#include "engine/core/character_motion.h"

namespace rage::game {

// Whether nothing solid is on the first stretch of a way on foot, as high as somebody's chest.
bool wayIsFree(const BcmModel& solid, const std::vector<Vec3>& way, float stretch = 250);

// Whether somebody of the player's size walks straight from one point to another: over the ground, up and down no more
// than a step at a time or a drop that does no harm. `to` gets the height of the ground there. `trace` is what is solid.
using Traces = std::function<bool(Vec3 from, Vec3 to, TraceHit& hit)>;
// `fits`, if given, is whether he has room there: a thin bar goes between the lines of a trace.
using Fits = std::function<bool(Vec3 feet)>;
bool walksTo(const Traces& trace, Vec3 from, Vec3& to, const Fits& fits = {});

// Where the first thing solid is on that stretch, as high as somebody's chest, and whether a way comes by a place.
bool wayMeets(const BcmModel& solid, const std::vector<Vec3>& way, float stretch, Vec3& at);
bool comesBy(const std::vector<Vec3>& way, Vec3 place, float near);

// Whether he walks so far along a way.
bool walksAlong(const BcmModel& solid, const std::vector<Vec3>& way, float stretch, const Fits& fits = {});
// Leaves out the corners before one that he walks straight to: a way round may meet the line and come back along it.
void cutShort(const BcmModel& solid, Vec3 from, std::vector<Vec3>& corners, float near, const Fits& fits = {});
bool walksAlong(const Traces& trace, const std::vector<Vec3>& way, float stretch, const Fits& fits = {});

// Whether something is above that place, not far over somebody's head.
bool hasRoof(const BcmModel& solid, Vec3 at);

// Whether the nearest floor is behind a wall, or there is none near.
bool isCutOff(const BcmModel& solid, const NavMesh& nav, Vec3 at);

// Both searches below would take many milliseconds at once, so they go on from step to step, each with so many traces.
constexpr int kTracesPerStep = 400;

constexpr float kOpenTo = 3000;     // so far it is looked whether the ground is free all the way to the goal,
constexpr float kBeforeGoal = 170;  // except for the last bit, as it may be large itself,
constexpr float kLevelWith = 100;   // and no further above or below it
// Whether somebody tries in vain to get on: he walks and stays where he is. Who only stands there, to talk or to look
// around, does not try. A way round that was in vain is not shown again for a while.
class VainTries {
public:
    void drop() { tried_ = 0, until_ = 0; }
    void at(Vec3 feet);  // from time to time
    void step(Vec3 feet, Vec3 wish, const Vec3* corner);  // each step; `corner`: where the arrow sends him, if round something
    bool stuck() const { return tried_ >= 180; }          // for three seconds
    void onwards() { tried_ = 0; }                        // he has another place to go to
    void giveUp(Vec3 corner, uint64_t now);
    bool vain(Vec3 corner, uint64_t now) const { return now < until_ && lengthSq(corner - corner_) < 60.0f * 60; }

private:
    Vec3 from_, corner_;
    int tried_ = 0;
    uint64_t until_ = 0;
};

// Right behind a wall nobody has to try first before a way round is looked for. But if that did not help twice at one
// place he has to, or he might go to and fro there for ever.
class WallBefore {
public:
    bool counts(Vec3 feet) {
        if (length(feet - at_) > 400) times_ = 0;
        return times_ < 2;
    }
    void looked(Vec3 feet) {
        if (++times_ == 1) at_ = feet;
    }

private:
    Vec3 at_;
    int times_ = 0;
};

// From where somebody is cut off to a place from where the way to `goal` is free: on the floor of the paths, or where
// `line`, the way that he was to go, can be walked on.
class WayOutSearch {
public:
    enum class State : uint8_t { Idle, Searching, Found, None };
    // `placed` knows what stands in the level now as well: the line may lead over a bridge that is let down.
    void begin(Vec3 from, Vec3 goal, std::vector<Vec3> line = {}, Fits fits = {}, Traces placed = {});
    // Only to one of these places, those of a road beyond a gorge or beside it; `leads`: whether that one leads to the goal.
    // `leaps`: also by a jump up, or down as far as one survives. Then `shutIn()` tells that nothing leads there at all.
    // `far`: down a whole mountain, in larger squares and many more of them.
    void onto(Vec3 from, std::vector<Vec3> places, std::function<bool(Vec3)> leads, Fits fits = {}, bool leaps = false, bool far = false);
    bool far() const { return cell_ > 60; }
    bool shutIn() const { return state_ == State::None && toPlaces() && open_.empty() && !dropped_; }
    bool toPlaces() const { return !places_.empty(); }
    void drop() { state_ = State::Idle; }
    State step(const BcmModel& solid, const NavMesh& nav, int most = kTracesPerStep);
    State state() const { return state_; }
    Vec3 from() const { return cells_.empty() ? Vec3{} : cells_[0].at; }
    const std::vector<Vec3>& corners() const { return out_; }  // `from` not among them
    Aabb reached() const;                                       // what there is of the ground looked at

private:
    struct Cell {
        Vec3 at;
        size_t before;
        float cost;
        bool done = false;
    };
    using Key = std::pair<int, int>;
    using Open = std::pair<float, size_t>;
    void start(Vec3 from);
    size_t most() const;
    bool leadsOn(const BcmModel& solid, const NavMesh& nav, size_t n, int& spent);
    float toLine(Vec3 at) const;  // how far it is at least
    float toPlace(Vec3 at) const;
    bool atPlace(const BcmModel& solid, size_t n, int& spent);
    bool backOnLine(const BcmModel& solid, size_t n, int& spent);
    bool straightOn(const BcmModel& solid, size_t n, int& spent);
    void take(size_t n, Vec3 last);
    void goOn(const std::vector<Vec3>& way);
    void fromTheWall(const BcmModel& solid, int& spent);
    void spread(const BcmModel& solid, size_t n, int& spent);

    State state_ = State::Idle;
    float cell_ = 50;
    bool guided_ = false;  // first toward the line
    int shift_ = 0;        // of the squares against where he stands, by half a one: 1 along x, 2 along y
    bool stood_ = false;   // where he has room
    bool leaps_ = false, dropped_ = false;  // the last: some were left out, or none leads on
    Vec3 goal_;
    std::vector<Cell> cells_;
    std::vector<Key> keys_;
    std::map<Key, size_t> known_;
    std::priority_queue<Open, std::vector<Open>, std::greater<>> open_;
    std::vector<Vec3> tried_, straight_, out_, line_;
    std::vector<Vec3> places_;
    std::function<bool(Vec3)> leads_;
    Fits fits_;
    Traces placed_;
    NavScratch scratch_;
    NavPath path_;
};

// Whether somebody is caught there: neither walking nor jumping nor dropping leads further than a few steps. In doubt it
// is no pit.
class PitSearch {
public:
    enum class State : uint8_t { Idle, Searching, Pit, Free };
    // A hall: up to 3000 units each way, and looked at more coarsely. `voids`: in doubt he gets out, as where there is no floor
    // at all; else he only jumps as high as he can, and stands on nothing steep. `far`: who gets further is out.
    void begin(Vec3 from, bool hall = false, bool voids = true, float far = 0);
    void drop() { state_ = State::Idle; }
    State step(const Traces& trace, int most = kTracesPerStep);
    State state() const { return state_; }
    const Aabb& reached() const { return reached_; }  // what there is of it
    bool has(Vec3 p) const;                           // whether that is a place in there, or right beside one
    bool below(const Aabb& box) const;                // whether a place in there is

private:
    using Key = std::array<int, 3>;
    Key key(Vec3 p) const;
    bool leap(const Traces& trace, Vec3 at, int way);

    State state_ = State::Idle;
    Vec3 from_;
    std::vector<Vec3> cells_;
    std::set<Key> known_;
    Aabb reached_;
    size_t next_ = 0;
    int way_ = 0, traces_ = 0;
    float square_ = 0, far_ = 0;
    bool hall_ = false, voids_ = true;
};

// The same for a gap that is hardly larger than himself: how he moves there is what tells, for a line gets through where
// he does not. He walks, jumps and crouches every way from wherever that has led him. In doubt he is free.
class WedgeSearch {
public:
    using State = PitSearch::State;
    struct Moves {
        MotionTuning tuning;
        float run, crouch, jump, low;  // speeds, and how high he is when he crouches
    };
    // `reach`: who gets further than this is free; more than 110 for a niche in which he can take some steps.
    void begin(const CharacterMotion& from, const Moves& moves, float reach = 110);
    void drop() { state_ = State::Idle; }
    State step(const SolidQuery& world, int most = 20);  // so many steps of his
    State state() const { return state_; }
    const Aabb& reached() const { return reached_; }
    bool crouched() const { return hows_ > 2 && reach_ > 110; }  // free only by crouching; told for a niche only
    Vec3 out() const { return body_.feet; }                       // if free: where that has led him

private:
    void start();
    bool on();  // to the next try; false after the last

    State state_ = State::Idle;
    Moves moves_{};
    Vec3 from_;
    std::vector<CharacterMotion> places_;
    std::set<std::array<int, 3>> known_;
    Aabb reached_;
    size_t next_ = 0;
    int try_ = 0, steps_ = 0, still_ = 0;
    int hows_ = 3;
    float reach_ = 110;
    CharacterMotion body_;
};

}  // namespace rage::game
