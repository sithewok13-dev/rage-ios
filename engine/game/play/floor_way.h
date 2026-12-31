// The way on foot where a level has neither roads nor a floor for its characters that leads all the way: looked for
// on the ground itself, in small squares, from the goal outwards until whoever goes there is found. That takes
// longer than one picture may, so it is done bit by bit and kept for as long as the goal is the same.
#pragma once
#include <functional>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

#include "engine/game/play/solids.h"

namespace rage::game {

class FloorWay {
public:
    FloorWay() = default;
    explicit FloorWay(float level) : level_(level), slopes_(true) {}  // how level the ground must be: the z of what stands upright on it
    using Links = std::vector<World::Passage>;  // ladders and lifts, both ways

    // What is locked: it may open on the way there, or never as far as one can tell.
    struct Shut {
        Aabb box;
        bool forGood = false;
        LevelSolids::Standing thing = {};  // if that fills only a part of the box
    };

    enum class To {
        There,
        Near,  // or only to the fence round it, best where one sees it from
        ByCar  // the bomb car does the rest: the way ends where only that gets on
    };

    // Does nothing while the goal stays about where it was. Through what is `shut` it only goes when there is no
    void seek(const SolidWorld& world, Vec3 goal, const Links& lifts, const std::vector<Shut>& shut = {}, To to = To::There, const LevelSolids* things = nullptr);
    // `things`: what stands about in the level and is as good as its ground. It has to outlive the search.
    void clear();  // what is known of the ground stays, as that does not change
    // Goes on looking until `from` is reached, but does no more than about this much: a ray is 1, as are a few places
    // looked at that were known. Counted and not timed, so that a game played again goes the same way.
    void step(Vec3 from, int work);
    // From there to the goal; empty if that is not known yet, or if there is no way.
    std::vector<Vec3> way(Vec3 from) const;

    // Where only the bomb car gets on: from there to the goal, square by square.
    std::vector<Vec3> beyond(Vec3 from) const;

    // While it still looks: what is left of the way last found to the same goal, for whoever is still on it.
    std::vector<Vec3> meanwhile(Vec3 from) const;

    // The nearest place that `fits` and from where a way was found that needs nothing to open; false if there is none so near.
    bool nearest(Vec3 from, float within, Vec3& to, const std::function<bool(Vec3)>& fits = {}) const;

    bool low(Vec3 from) const;  // whether one has to crouch there, or a few steps on

    // Whether whoever walks along that line has to go through the box.
    static bool crosses(Vec3 from, Vec3 to, const Aabb& box);
    static bool meets(Vec3 from, Vec3 to, const Shut& s, bool car);

    bool seeking() const { return world_ && (!queue_.empty() || (cells_.empty() && to_ == To::Near && wide_ < 3) || (to_ != To::ByCar && (leapt_ < cells_.size() || crawled_ < cells_.size()) && cells_.size() <= kMostCells)); }
    size_t size() const { return cells_.size(); }

private:
    static constexpr size_t kMostCells = 150000;
    struct Cell {
        Vec3 at;
        float cost;
        int32_t next;  // towards the goal; -1 there
        bool closed;
        bool car;  // the car drives here
        bool low;  // only crouching
    };
    void begin(float around, bool seen);  // where the way may end: near the goal, or only what sees it
    void widen();  // further off, once nothing is left to look at
    // What the level is like, whatever the goal: the floors of a piece of a column, and whether one gets from one to another.
    struct Spot {
        float z;
        bool stands, low;  // or only whoever crouches
    };
    struct Piece {
        uint32_t first = 0, count = 0;
    };
    Piece floors(int x, int y, int slab, bool car);
    enum class How { Upright, Low, Hop };
    bool joined(Vec3 from, Vec3 to, bool car, How how = How::Upright);
    void forget();

    float cast(Vec3 from, Vec3 to, float* up = nullptr, bool car = false) const;  // how far, 0 to 1
    bool clear(Vec3 from, Vec3 to, bool car = false) const { return cast(from, to, nullptr, car) >= 1; }
    bool sees(Vec3 from, Vec3 to) const;
    bool stands(Vec3 feet, bool car = false) const;
    bool passes(Vec3 from, Vec3 to, bool car = false, How how = How::Upright) const;
    float barred(Vec3 from, Vec3 to, bool car = false) const;  // what going there costs more
    float toll(Vec3 from, Vec3 to, bool car = false) const;    // the same on the way, where something long is paid for once
    bool straight(Vec3 from, Vec3 to) const;
    void offer(Vec3 at, float cost, int32_t next, bool car = false, bool low = false);
    int32_t cellAt(Vec3 from) const;
    std::vector<Vec3> wayFrom(Vec3 from) const;
    // The answer to who asked last, as long as nothing more is known: more than one asks from the same place.
    mutable bool answered_ = false;
    mutable Vec3 askedFrom_;
    mutable std::vector<Vec3> answer_;
    void expand(int32_t c);
    // Over gaps, once it is known that nothing else leads there: from where one can jump to that place.
    void leaps(int32_t c);
    void crawl(int32_t c);
    void more(int work);  // both of these, while nothing else is left to look at

    float level_ = 0.6f;
    bool slopes_ = false;  // whether that counts between two places as well, as on open ground
    const SolidWorld* world_ = nullptr;
    Vec3 goal_, from_;
    int wide_ = 0;  // how often the place where the way may end has been made wider
    size_t leapt_ = 0, crawled_ = 0;  // for so many of the cells that has been asked
    To to_ = To::There;
    Links links_;
    std::vector<Shut> shut_;
    std::vector<Cell> cells_;
    // Which cell is at a place. To forget all of them costs nothing, and each new goal begins with that.
    class Index {
    public:
        int32_t find(uint64_t key) const {  // -1: none
            if (slots_.empty()) return -1;
            const Slot& s = slots_[slotOf(key)];
            return s.age == age_ ? s.cell : -1;
        }
        // The one that is there, or else this one from now on.
        int32_t add(uint64_t key, int32_t cell, bool& fresh);
        void clear() {
            count_ = 0;
            if (++age_ == 0) slots_.clear(), age_ = 1;
        }

    private:
        struct Slot {
            uint64_t key = 0;
            uint32_t age = 0;  // what is older has been forgotten
            int32_t cell = -1;
        };
        size_t slotOf(uint64_t key) const;  // where it is, or belongs
        std::vector<Slot> slots_;           // a power of two of them
        size_t count_ = 0;
        uint32_t age_ = 1;
    };
    Index index_;
    std::vector<std::pair<float, int32_t>> queue_;
    mutable int rays_ = 0;
    mutable std::vector<Vec3> last_;
    const SolidWorld* ground_ = nullptr;
    const LevelSolids* things_ = nullptr;  // only to see whether they are still the same: step() may run beside the game
    std::vector<LevelSolids::Standing> stood_;  // those that it had then
    uint32_t thingsWere_ = 0;
    std::unordered_map<uint64_t, std::vector<uint32_t>> about_;  // which of them, by large squares
    void list();
    std::unordered_map<uint64_t, Piece> pieces_;
    std::vector<Spot> spots_;
    // A table that grows holds up a picture when it does, so this one never does: what is new takes the place of what
    // was there, and that is found out again if need be.
    class Known {
    public:
        // For reading, or for writing if it is `fresh`: then nothing is known of it yet.
        bool& at(uint64_t key, bool& fresh) {
            if (all_.empty()) all_.resize(size_t(1) << kBits);
            Slot& s = all_[size_t(key >> (64 - kBits))];
            fresh = s.key != key || s.age != age_;
            if (fresh) s = {key, age_, false};
            return s.yes;
        }
        void clear() {
            if (++age_ == 0) all_.clear(), age_ = 1;
        }

    private:
        static constexpr int kBits = 19;
        struct Slot {
            uint64_t key = 0;
            uint32_t age = 0;  // what is older has been forgotten
            bool yes = false;
        };
        std::vector<Slot> all_;
        uint32_t age_ = 1;
    };
    Known joins_;
    mutable std::unordered_map<uint64_t, bool> lines_;  // straight ones, as long as the same is shut
};

}  // namespace rage::game
