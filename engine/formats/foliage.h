// Plants of a level: .bfoliage, and the foliage decls that say what they look like.
//
// The file is a list of upright pictures standing on the ground. All numbers are big-endian, strings start with
// a little-endian length.
//   "FOL" 7   u32 numNames, names   u32 numNodes, 8 bytes each (a tree over the cells, not used here)
//   u32 numCells, then per cell:
//     s16 min[3], 0, max[3], 0   u16 height (guess), 0   u16 sizes of the two blocks
//     block of plants, block of patches painted on the ground (not read)
//   block of plants: u32 count, offset of the pictures, count, offset of the types
//     picture 16 bytes: s16 position[3]  u8 type of this cell  u8 turn  u8 red, green, blue  u8 second
//                       u8 normal[3] (0..255 is -1..1)  u8 0
//     type 32 bytes: f32 rectangle in a texture that is not shipped[4]  u16 name  u16 width, height
//                    u8 width and height variation in percent  u8 may be mirrored  u8 two pictures that cross
//                    u8 sway  5 x 0
// Plants of two crossing pictures are stored twice, once with `second` set.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace rage {

struct FoliageType {
    uint32_t name = 0;  // index into FoliageFile::names
    float width = 0, height = 0;                  // units
    float widthVariation = 0, heightVariation = 0;  // share, up and down
    float sway = 0;          // share of the height; see swayNow()
    bool mirrored = false;   // half of them
    bool crossed = false;    // otherwise the game turns them to the viewer
};
struct FoliagePlant {
    float position[3];
    uint32_t type;  // index into FoliageFile::types
    float turn;     // radians
    uint8_t color[3];
    bool second;
    float normal[3];
};
struct FoliageFile {
    std::vector<std::string> names;  // of foliage decls
    std::vector<FoliageType> types;
    std::vector<FoliagePlant> plants;
};
bool parseFoliage(const uint8_t* data, size_t size, FoliageFile& out, std::string& error);

std::string foliagePath(const std::string& map);
// The material named in a foliage decl, or empty.
std::string foliageMaterial(const std::string& declText);

}  // namespace rage
