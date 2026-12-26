// The picture that the game has of its open country, from above, and where things are on it. Read from the user's copy:
// tiles of 200 x 200 in _vmtr.pages, named textures/guis/minimap/<area>_<row>_<column>.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "engine/core/math.h"

namespace rage {
class GameData;
}

namespace rage::app {

struct AreaMap {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
    float unitsPerPixel = 1;
    Vec2 middle;  // of the level's origin, in pixels

    bool empty() const { return rgba.empty(); }
    // In pixels from the top left; north (+y) is up.
    Vec2 place(Vec3 world) const { return {middle.x + world.x / unitsPerPixel, middle.y - world.y / unitsPerPixel}; }
};

// Whether there can be one for a level such as "game/wasteland1/wasteland1".
bool hasAreaMap(const std::string& map);
// Takes a moment: not on the main thread. Tiles that cannot be read stay dark; false if none can.
bool loadAreaMap(const GameData& game, const std::string& map, AreaMap& out, std::string& error);

}  // namespace rage::app
