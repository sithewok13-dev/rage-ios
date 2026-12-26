// The way on foot where a level has neither roads nor a floor for its characters that leads all the way: looked for
// on the ground itself, in small squares, from the goal outwards until whoever goes there is found. That takes
// longer than one picture may, so it is done bit by bit and kept for as long as the goal is the same.
#pragma once
#include <unordered_map>
#include <utility>
#include <vector>

#include "engine/game/play/solids.h"

namespace rage::game {

class FloorWay {
public:
    using Links = std::vector<World::Passage>;  // ladders and lifts, both ways

    // What is locked: it may open on the way there, or never as far as one can tell.
    struct Shut {
        Aabb box;
        bool forGood = false;
    };

    enum class To {
        There,
        Near,  // or only to the fence round it
        ByCar  // the bomb car does the rest: the way ends where only that gets on
    };

    // Does nothing while the goal stays about where it was. Through what is `shut` it only goes when there is no
    void seek(const SolidWorld& world, Vec3 goal, const Links& lifts, const std::vector<Shut>& shut = {}, To to = To::There);
    void clear();  // what is known of the ground stays, as that does not change
    // Goes on looking until `from` is reached, but does no more than about this much: a ray is 1, as are a few places
    // looked at that were known. Counted and not timed, so that a game played again goes the same way.
    void step(Vec3 from, int work);
    // From there to the goal; empty if that is not known yet, or if there is no way.
    std::vector<Vec3> way(Vec3 from) const;

    // While it still looks: what is left of the way last found to the same goal, for whoever is still on it.
    std::vector<Vec3> meanwhile(Vec3 from) const;

    // Whether whoever walks along that line has to go through the box.
    static bool crosses(Vec3 from, Vec3 to, const Aabb& box);

    bool seeking() const { return world_ && !queue_.empty(); }
    size_t size() const { return cells_.size(); }

private:
    struct Cell {
        Vec3 at;
        float cost;
        int32_t next;  // towards the goal; -1 there
        bool closed;
        bool car;  // the car drives here
    };
    void begin(float around, bool seen);  // where the way may end: near the goal, or only what sees it
    // What the level is like, whatever the goal: the floors of a piece of a column, and whether one gets from one to another.
    struct Spot {
        float z;
        bool stands;
    };
    struct Piece {
        uint32_t first = 0, count = 0;
    };
    Piece floors(int x, int y, int slab, bool car);
    bool joined(Vec3 from, Vec3 to, bool car);
    void forget();

    float cast(Vec3 from, Vec3 to, float* up = nullptr, bool car = false) const;  // how far, 0 to 1
    bool clear(Vec3 from, Vec3 to, bool car = false) const { return cast(from, to, nullptr, car) >= 1; }
    bool stands(Vec3 feet, bool car = false) const;
    bool passes(Vec3 from, Vec3 to, bool car = false) const;
    float barred(Vec3 from, Vec3 to) const;  // what going there costs more
    bool straight(Vec3 from, Vec3 to) const;
    void offer(Vec3 at, float cost, int32_t next, bool car = false);
    int32_t cellAt(Vec3 from) const;
    void expand(int32_t c);

    const SolidWorld* world_ = nullptr;
    Vec3 goal_, from_;
    bool wide_ = false;
    To to_ = To::There;
    Links links_;
    std::vector<Shut> shut_;
    std::vector<Cell> cells_;
    std::unordered_map<uint64_t, int32_t> index_;
    std::vector<std::pair<float, int32_t>> queue_;
    mutable int rays_ = 0;
    mutable std::vector<Vec3> last_;
    const SolidWorld* ground_ = nullptr;
    std::unordered_map<uint64_t, Piece> pieces_;
    std::vector<Spot> spots_;
    std::unordered_map<uint64_t, bool> joins_;
    mutable std::unordered_map<uint64_t, bool> lines_;  // straight ones, as long as the same is shut
};

}  // namespace rage::game
