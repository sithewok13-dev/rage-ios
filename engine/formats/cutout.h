// Cards with a plant on them are mostly empty, and a phone works out what is empty as well. This cuts a picture into a
// few rectangles that hold all of what can be seen of it.
#pragma once
#include <cstdint>
#include <vector>

#include "engine/core/math.h"

namespace rage {

// Each x, y, width, height as shares of the picture. `rgba` has w * h pixels. Less than `least` of the picture saved is
// not worth another piece. Empty if nothing can be seen; the whole picture if the sizes do not fit.
std::vector<Vec4> cutout(const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, size_t most, float least);

}  // namespace rage
