// The way to where the player has to go: along the roads of an open level and over the walkable floor elsewhere. It
// tells where an arrow should point and marks the next stretch on the ground.
#pragma once
#include <functional>
#include <map>
#include <tuple>
#include <vector>

#include "engine/ai/nav/nav_mesh.h"
#include "engine/game/play/solids.h"
#include "engine/game/vehicle/roads.h"
#include "engine/scene/scene.h"

namespace rage::game {

// What the way to a goal leads through and stays closed. Much of what is closed opens when somebody comes, so it only
// counts once the player has stood before it for a while, if need be with short breaks.
class StaysShut {
public:
    // `closed`: what the way leads through now; `all`: what there is still. Every `seconds`.
    const std::vector<Aabb>& look(const std::vector<Aabb>& closed, const std::vector<Aabb>& all, Vec3 goal, Vec3 feet, float seconds);
    void forget() { shut_.clear(), before_ = 0; }  // the player is somewhere else, and what he waited for may yet come

private:
    std::vector<Aabb> shut_;
    Vec3 goal_;
    float before_ = 0;
};

class WayGuide {
public:
    // The floor under a point, for the marks; false if there is none near.
    using Floor = std::function<bool(Vec3 at, float& height)>;

    // Whether somebody gets straight from one point to the other on foot; sets the height of the second one to the ground there.
    using Leg = std::function<bool(Vec3 from, Vec3& to)>;
    // The paths of a level say little about the narrow places between a parked vehicle and a wall.
    void legs(Leg leg) { leg_ = std::move(leg); }

    // Finds the way anew; call it now and then, about twice a second. Either of roads and nav may be empty.
    void plan(const RoadNetwork& roads, const NavMesh& nav, Vec3 from, Vec3 to, bool driving, const Floor& floor, const std::vector<Ladder>& ladders = {}, const std::vector<Aabb>& inTheWay = {},
              const std::vector<Aabb>& parked = {}, const std::vector<Aabb>& walls = {});
    // On foot it goes round `inTheWay`, closed gates for one, if there is another way, else at least round those of them
    // that are `walls`, and past what is `parked`.
    // Takes a way that somebody else found.
    void follow(std::vector<Vec3> line, const Floor& floor);
    // The middles of the doors of a level, for rooms whose floor is not joined to the one outside.
    void doors(std::vector<Vec3> at) { doors_ = std::move(at); }
    // The boxes of locked doors: where possible it goes round all of them, or else round the first `firm`, which never open.
    void locked(std::vector<Aabb> doors, size_t firm) { locked_ = std::move(doors), firm_ = std::min(firm, locked_.size()); }
    // Goes through these first, from where the player is; the way planned last begins behind them.
    void begin(Vec3 from, const std::vector<Vec3>& through, const Floor& floor);
    // What is shut on the roads, also for a vehicle: only if no other road gets there it goes through that.
    void barred(const std::vector<Aabb>& boxes) {
        if (boxes.size() != barred_.size() || (!boxes.empty() && lengthSq(boxes[0].min - barred_[0].min) > 1)) barred_ = boxes, found_ = {}, others_.clear();
    }
    // How long that takes, about, as the distance one could walk meanwhile. If only a road through `closed` gets there it
    // takes ever so much longer.
    static float effort(const RoadNetwork& roads, Vec3 from, Vec3 to, bool driving, const std::vector<Aabb>& closed = {}, bool leaps = false, bool fetches = false);
    // Whether a driver also leaps over an edge where that is shorter.
    void hurry(bool on) { hurries_ = on; }
    void clear() { hide(), found_ = {}, others_.clear(); }
    // Shows nothing, but the ways found so far are good for the next plan.
    void hide() { line_.clear(), marks_.clear(), known_ = false; }

    // Whether the line follows roads or floor all the way; otherwise its ends are straight.
    bool known() const { return known_; }
    // What was `inTheWay` and the line still leads through, as the floor knows no way round it.
    std::vector<Aabb> closed() const;
    uint64_t work() const { return scratch_.work; }          // links looked at so far
    void rested() { scratch_.work = 0; }                      // counts anew
    const std::vector<Vec3>& line() const { return line_; }  // from the player to the goal
    float length() const;
    // Where a driver gets off, since only a path goes on from there; else the goal itself.
    Vec3 roadEnd() const { return roadEnd_; }
    // The point of the way this far ahead of a place near it.
    Vec3 ahead(Vec3 from, float distance) const;
    // The same for a driver, who has to see a turn coming: as far as `most`, but beyond `least` only while a straight line
    // there keeps to the road.
    Vec3 aheadOnRoad(Vec3 from, float least, float most) const;
    // How many of the marks shown now have the colour of those before an edge to leap over, see hurry().
    size_t warnings() const;

    // Soft lights on the ground. `disc` is a unit square facing +x.
    void draw(DynamicFrame& frame, uint32_t disc, Vec3 eye, float seconds) const;

private:
    struct Mark {
        Vec3 at;
        float along;
        bool leap = false;  // the way leads over an edge soon
    };
    size_t nearestStretch(Vec3 from, Vec3& on) const;  // on() is the nearest place on it
    std::vector<std::vector<Vec3>> edges_;             // that a driver in a hurry leaps over
    bool onTheRoad(const RoadNetwork& roads, const NavMesh& nav, Vec3 at, bool leaves, std::vector<Vec3>& walk, Vec3& place);
    bool byRoad(const RoadNetwork& roads, const NavMesh& nav, Vec3 from, Vec3 to, bool driving);
    // The ladder that leads up to, or down from, where no floor leads: from where to where it is.
    struct Climb {
        Vec3 before, from, to, after;
    };
    bool climb(const NavMesh& nav, const std::vector<Ladder>& ladders, Vec3 from, Vec3 to, bool driving, bool gently, Climb& out);  // `gently`: without deep falls
    bool reaches(const NavMesh& nav, Vec3 a, Vec3 b, const NavOptions& options);
    std::map<std::tuple<uint32_t, uint32_t, float>, std::vector<bool>> reach_;  // by area, moves and longest fall
    const NavMesh* reachNav_ = nullptr;
    // Where a road goes up or down a cliff there is a ladder for those on foot.
    void byLadders(const NavMesh& nav, const std::vector<Ladder>& ladders);
    // `walked` is what onFoot said to the same question, if it was asked, and `arrived` whether it got there.
    void planTo(const RoadNetwork& roads, const NavMesh& nav, Vec3 from, Vec3 to, bool driving, const std::vector<Vec3>* walked = nullptr, bool arrived = false);
    bool onFoot(const NavMesh& nav, Vec3 from, Vec3 to, std::vector<Vec3>& out);
    // From one piece of floor to another through a door between them.
    bool byDoor(const NavMesh& nav, Vec3 from, Vec3 to, std::vector<Vec3>& out);
    static bool nearGoal(const NavPath& path, Vec3 to);
    struct Asked {
        Vec3 from, to;
        std::vector<Vec3> way;
        bool there = false;
    };
    std::vector<Asked> asked_;  // of onFoot, by the plan that is being made
    void mark(bool driving, const Floor& floor);

    bool onFootPast(const NavMesh& nav, Vec3 from, Vec3 to, size_t locked, bool once, std::vector<Vec3>& out);  // `once`: no use in trying more than one way

    std::vector<Vec3> doors_;
    std::vector<Aabb> locked_;
    size_t firm_ = 0;
    bool hurries_ = false;
    std::vector<Vec3> line_;
    Vec3 roadEnd_;
    std::vector<Mark> marks_;
    bool known_ = false;
    // The way last found, as long as all is as it was then and one is still on it: to look for it anew takes long.
    void offEdges(const Floor& floor);
    static bool backOnto(const NavMesh& nav, Vec3 from, const std::vector<Aabb>& inTheWay, const std::vector<Aabb>& parked, std::vector<Vec3>& line);
    bool stillOnIt(const NavMesh& nav, Vec3 from, Vec3 to, bool driving, const std::vector<Aabb>& inTheWay, const std::vector<Aabb>& parked, const std::vector<Aabb>& walls, const std::vector<Vec3>& places);
    struct Found {
        std::vector<Vec3> line;
        std::vector<Aabb> inTheWay, parked, walls, locked;
        std::vector<Vec3> places;  // doors and ladders
        const NavMesh* nav = nullptr;
        size_t forGood = 0;
        Vec3 from, to, roadEnd;
        bool known = false, driving = false;
        int again = 0;  // so often it may still be taken
    } found_;
    std::vector<Found> others_;  // to other goals, the oldest first: what lies behind a gate, what opens that, and what opens this take turns
    bool goRound(const NavMesh& nav, const Aabb& box);
    bool wideRound(const Aabb& box, Vec3 a, Vec3 b, bool last, std::vector<Vec3>& out) const;  // by any places that are free
    Leg leg_;
    std::vector<Aabb> barred_;
    Vec3 downTo_{1e9f, 0, 0}, downFrom_;  // for this goal, where the road is left; found once
    std::vector<Vec3> down_;
    bool goesDown_ = false;
    void keep(const std::vector<Vec3>& before, Vec3 from);
    std::vector<Aabb> around_, closed_;  // what the last way had to go round
    bool drove_ = false;
    std::vector<Aabb> inTheWay_, walls_;  // closed gates and the like
    NavScratch scratch_;
};

}  // namespace rage::game
