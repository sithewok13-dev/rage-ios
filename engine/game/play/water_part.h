// Where there is water to be hit or waded through. The dynamic ones are grids that say so for every corner.
#pragma once
#include <cstdint>
#include <vector>

#include "engine/core/math.h"

namespace rage {
struct WaterModel;
}

namespace rage::game {

struct WaterSheet {
    Vec3 min;  // of its grid, about the entity; z is that of the surface
    float spacing = 0;
    int columns = 0, rows = 0;
    std::vector<uint8_t> cover;  // by row; 0: none there
    bool covers(float x, float y) const {
        const float c = (x - min.x) / spacing + 0.5f, r = (y - min.y) / spacing + 0.5f;
        return spacing > 0 && c >= 0 && r >= 0 && c < float(columns) && r < float(rows) && cover[size_t(r) * size_t(columns) + size_t(c)] > 90;
    }
};
WaterSheet waterSheet(const WaterModel& m);  // without rows if it is no grid

}  // namespace rage::game
