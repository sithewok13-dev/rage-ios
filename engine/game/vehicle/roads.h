// The roads of an open level, as the game's own route finder has them: the map places idQuestNavSplinePath
// entities along every road, with a width at each point. Here they become a graph.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "engine/core/math.h"
#include "engine/formats/decl.h"

namespace rage::game {

struct RoadPoint {
    Vec3 position;     // on the ground, about
    float width = 350;  // how far from the middle one is still on the road
    bool onFoot = false;  // of a way that only people can take
};

class RoadNetwork {
public:
    struct Road {
        std::string name;
        std::vector<RoadPoint> points;
        bool onFoot = false;  // through doors and up stairs, not for vehicles
        int whole = 0;        // the pieces of what was one road have the same number here, all others 0
        bool leap = false;    // over an edge and down, so only from its first point to its last, and only in a vehicle
    };
    // Text of the level's .entities file. False if it has no roads.
    bool load(std::string_view entities, std::string& error);
    void build(std::vector<Road> roads);  // the same from a list
    // Some roads run through the corner of an invisible wall. Who drives takes another one, unless that is far longer.
    void avoid(const std::function<bool(Vec3 a, Vec3 b)>& walled);

    // Wide roads have rocks in the middle, and the line between two of their points may run through one. It is led round
    // them, as far to the side as the road is wide. `ground` moves a point onto the ground near it, or says that there is
    // none. Roads for people stay as they are. Returns how many places; call it before avoid().
    int bend(const std::function<bool(Vec3 a, Vec3 b)>& free, const std::function<bool(Vec3& p)>& ground);

    // A few points hang high in the air, where nobody who walks can follow. They go down onto the ground if the road runs
    // on over it to both sides; those at the ends stay, for other roads meet there. Returns how many; call it before bend().
    int lower(const std::function<bool(Vec3 a, Vec3 b)>& free, const std::function<bool(Vec3& p)>& ground);

    // Some places end for a vehicle at a wall that only it cannot pass, though the road goes on. There one gets off: a
    // short way for people joins the two pieces. `shut` says whether all of the road is, and where. Returns how many.
    int part(const std::function<bool(const RoadPoint& a, const RoadPoint& b, Vec3& at)>& shut);

    // Some places lie inside a large rock, and other roads meet there: they move out of it, to the nearest one from where all
    // of those go on. `buried` says so of a place, the others are as above. Returns how many; call it before bend().
    int unbury(const std::function<bool(Vec3 p)>& buried, const std::function<bool(Vec3 a, Vec3 b)>& free, const std::function<bool(Vec3& p)>& ground);

    // Between two of its points a road is a straight line, which the ground may well leave by a few metres. Whoever walks
    // goes by the ground, or he would take a road that he stands on for one up a cliff. Call it last; `ground` as above.
    void settle(const std::function<bool(Vec3& p)>& ground);

    // One more, that joins the others at its ends.
    void add(Road road);

    bool empty() const { return roads_.empty(); }
    const std::vector<Road>& roads() const { return roads_; }

    struct Place {
        size_t road = SIZE_MAX;
        float along = 0;     // point number and fraction
        Vec3 position;
        float width = 0;
        float distance = 1e30f;  // from the point asked about
        explicit operator bool() const { return road != SIZE_MAX; }
    };
    static bool crosses(const Aabb& box, Vec3 a, Vec3 b);  // the line from a to b
    // How far a place is for somebody who walks there: right above him, on a bridge or up a cliff, it is further than it looks.
    static float toWalk(Vec3 from, Vec3 to);
    // `climbs`: measured like that.
    Place nearest(Vec3 p, bool onFoot = false, const std::vector<Aabb>& closed = {}, bool climbs = false, bool leaps = false) const;
    // The quickest way along roads, from the place nearest to `from` to the one nearest to `to`, with points at most
    // `spacing` apart. Empty when they are not connected. Ways that only people can take are left out by a driver; one
    // who gets off in the end uses them where no road goes. No way leads through the boxes of `closed`.
    // Who is in a hurry leaps as well, where the others drive round.
    enum class Use { Drive, Walk, DriveThenWalk, LeapThenWalk };
    std::vector<RoadPoint> route(Vec3 from, Vec3 to, Use use = Use::Drive, float spacing = 200, const std::vector<Aabb>& closed = {}) const;

private:
    struct Link {
        uint32_t to;
        float cost;
        float drive = 1;  // times that for somebody in a vehicle
    };
    Vec3 pointOf(uint32_t node) const;
    float lies(size_t road, float along) const;  // how far the ground is above the line there

    std::vector<Road> roads_;
    std::vector<uint32_t> first_;           // node of a road's first point
    std::vector<std::vector<Link>> links_;  // by node
    std::vector<bool> walkers_;             // nodes of roads that are only for people
    std::vector<bool> leapers_;             // and of those that lead over an edge
    std::vector<std::vector<float>> lies_;  // by the node that a stretch begins at: at equal distances, from one end to the other
};

}  // namespace rage::game
