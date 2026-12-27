// What hills hide. In open country most of what is in front of the eye lies behind some rise of the ground, which is always
// seen too flatly to serve as a wall (see occlusion.h). So the solid ground is kept as a grid of heights, each no higher
// than the ground is anywhere in its cell. Around the eye, in narrow sectors, the steepest line of sight that still ends in
// the ground is found for each distance; what stays below that line further out cannot be seen. Unless one may look under
// the ground: where there is none for a stretch, lines that are below the ground at the end of it count for nothing.
#pragma once
#include <cstdint>
#include <vector>

#include "engine/render/draw_list.h"

namespace rage {

class Horizon {
public:
    static constexpr int kSectors = 512;

    void build(const Scene& scene, const DrawList& list, unsigned threads = 4);
    bool empty() const { return levels_.empty(); }
    size_t bytes() const;

    void look(Vec3 eye);  // from there, to all sides
    bool hidden(const Aabb& box) const;

    // How high the ground is at least in the cell there; far below everything where it is not known. For tests.
    float height(float x, float y) const;

private:
    static constexpr float kUnknown = -1e9f;
    struct Level {
        float cell = 0;
        int wide = 0, high = 0;
        std::vector<float> lowest, highest;  // of the ground; the lowest is kUnknown if there is a hole in it
    };
    struct Lines {
        float steepest, open;  // up to where they end in the ground, and above which
    };
    struct Known {  // of a sector: how many distances are worked out, only as far as somebody asks
        size_t count = 0;
        bool hole = false;
        float x = 0, y = 0;  // the way it goes
    };
    struct Fit {
        uint8_t fine, broad;  // levels that suit a distance: for heights, and for holes
    };
    Lines lines(int sector, size_t distance) const;
    size_t cellAt(float x, float y) const;
    struct Range {
        float lowest, highest;
    };
    Range around(const Level& l, float x, float y) const;

    float x0_ = 0, y0_ = 0;
    std::vector<Level> levels_;  // each with cells twice as large as the one before
    Vec3 eye_;
    bool above_ = false;
    std::vector<float> distances_;
    std::vector<Fit> fits_;
    mutable std::vector<Lines> lines_;  // by sector and distance
    mutable std::vector<Known> known_;
};

}  // namespace rage
