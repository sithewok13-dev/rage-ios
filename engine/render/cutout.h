// Cards with a plant, smoke or a glow on them are mostly empty, and a phone works out what is empty as well. This cuts
// such a picture into a few rectangles that hold all of what can be seen of it.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

#include "engine/core/math.h"

namespace rage {

// Each x, y, width, height as shares of the picture. `rgba` has w * h pixels. Less than `least` of the picture saved is
// not worth another piece. Empty if nothing can be seen; the whole picture if the sizes do not fit.
std::vector<Vec4> cutout(const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, size_t most, float least);

// Where something can be seen in a picture that sprites and glows show, or in one frame of it.
class PictureUse {
public:
    // `adds`: it only adds light, so black is nothing as well.
    PictureUse(const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, bool adds) { read(rgba, w, h, adds); }
    PictureUse() = default;  // all of any picture, until it is read. Not once somebody else may ask
    void read(const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, bool adds);
    // The pieces of the part between these two corners, as x, y, width, height in the whole picture. Worked out the first
    // time, then known. Null: all of it, as it lies outside or repeats. Good as long as this exists, from any thread.
    const std::vector<Vec4>* pieces(Vec2 a, Vec2 b) const;

private:
    uint32_t w_ = 0, h_ = 0;
    std::vector<bool> seen_;
    mutable std::mutex mutex_;
    mutable std::map<std::array<uint32_t, 4>, std::vector<Vec4>> known_;
};

}  // namespace rage
