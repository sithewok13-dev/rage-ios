// Reader for the pictures on the consoles inside levels: "swf/x.swf" is stored as "generated/swf/x.bswf" with one
// picture, "x.bimage", that holds all bitmaps.
//
// Everything in it is big-endian, apart from the length in front of a string (u32) and the records inside the
// timelines, which are little-endian as in the published SWF format description:
//    0  "BSW\x10", u32 source time stamp
//    8  f32 width, height; u16 frames per second * 256; u32 width, height of the picture with the bitmaps
//   26  the main timeline
//       u32 count, then that many characters: u32 kind, then
//         0  nothing (number 0 is always that)
//         1  bitmap: string (always "."), u32 width, x, height, y in the picture, f32 factors for r, g, b, a
//         2  shape: bounds twice, fills, lines, both already cut into triangles
//         4  sprite: a timeline
//         5  font: string, three u16 and a u32 that are 0. The letters are those of the game's font of that name
//         7  text field
// A timeline: u16 frames, u32 count (frames + 1) with the number of the first record of each frame, u32 count of
// labels (u32 frame, from 1; string), u32 size and the bytes of all records, u32 count of records (u32 SWF tag, u32
// size), u32 0. The records are the bodies of the tags PlaceObject2 (26), PlaceObject3 (70), RemoveObject2 (28) and
// DoAction (12).
// The kinds 3 and 6 (in the SWF format there are morphing shapes and fixed text) and gradients were in no file seen,
// so they are refused.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "engine/core/math.h"

namespace rage {

struct ScreenMatrix {  // x' = a x + c y + tx, y' = b x + d y + ty
    float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
    Vec2 apply(Vec2 p) const { return {a * p.x + c * p.y + tx, b * p.x + d * p.y + ty}; }
};
ScreenMatrix operator*(const ScreenMatrix& outer, const ScreenMatrix& inner);

struct ScreenColors {  // 0..1; what comes out is clamped
    Vec4 times{1, 1, 1, 1}, plus{0, 0, 0, 0};
    Vec4 apply(Vec4 c) const;
};
ScreenColors operator*(const ScreenColors& outer, const ScreenColors& inner);

struct ScreenBox { Vec2 min, max; };

struct ScreenPlace {
    bool move = false, hasCharacter = false, hasMatrix = false, hasColors = false, hasRatio = false, hasBlend = false;
    uint16_t depth = 0, character = 0;
    uint16_t ratio = 0;      // for a sprite, the frame in which it was put there
    uint16_t clipDepth = 0;  // not 0: everything up to this depth only shows inside this shape
    uint8_t blend = 0;       // 0, 1 normal, 3 multiply, 8 add, ...
    ScreenMatrix matrix;
    ScreenColors colors;
    std::string name;
};

struct ScreenStep {
    enum class Kind : uint8_t { Place, Remove, Script } kind = Kind::Place;
    uint32_t index = 0;  // of the place or the script; the depth for Remove
};

using ScreenScript = std::vector<uint8_t>;

struct ScreenTimeline {
    struct Label { uint32_t frame = 0; std::string name; };  // frame: from 0
    std::vector<uint32_t> first;  // by frame, and the end
    std::vector<Label> labels;
    std::vector<ScreenStep> steps;
    std::vector<ScreenPlace> places;
    std::vector<std::shared_ptr<const ScreenScript>> scripts;
    uint32_t frames() const { return first.empty() ? 0 : uint32_t(first.size() - 1); }
};

struct ScreenBitmap {
    uint32_t x = 0, y = 0, width = 0, height = 0;
    Vec4 scale{1, 1, 1, 1};
};

struct ScreenFill {
    int bitmap = -1;        // the character, or a colour
    bool repeats = false;
    Vec4 color{1, 1, 1, 1};
    ScreenMatrix toShape;   // of pixels of the bitmap
    std::vector<Vec2> vertices;
    std::vector<uint16_t> indices;  // three to a triangle
};

struct ScreenLine {
    float width = 1;
    Vec4 color{1, 1, 1, 1};
    std::vector<Vec2> vertices;
    std::vector<uint16_t> indices;  // of the triangles a, b, b: from a to b
};

struct ScreenShape {
    ScreenBox bounds;
    std::vector<ScreenFill> fills;
    std::vector<ScreenLine> lines;
};

struct ScreenText {
    ScreenBox bounds;
    uint32_t flags = 0;
    uint16_t font = 0;  // character
    float size = 12, leading = 0, left = 0, right = 0, indent = 0;
    int align = 0;      // 0 left, 1 right, 2 middle
    Vec4 color{1, 1, 1, 1};
    std::string variable, text;  // "#str_..." stands for a line of the game's text
};

struct ScreenCharacter {
    enum class Kind : uint8_t { None, Bitmap, Shape, Sprite, Font, Text } kind = Kind::None;
    uint32_t index = 0;  // in the list of its kind
};

struct ScreenFile {
    float width = 0, height = 0, rate = 60;
    uint32_t atlasWidth = 0, atlasHeight = 0;
    ScreenTimeline main;
    std::vector<ScreenCharacter> characters;
    std::vector<ScreenBitmap> bitmaps;
    std::vector<ScreenShape> shapes;
    std::vector<ScreenTimeline> sprites;
    std::vector<std::string> fonts;
    std::vector<ScreenText> texts;

    const ScreenCharacter* find(uint32_t number, ScreenCharacter::Kind kind) const {
        return number < characters.size() && characters[number].kind == kind ? &characters[number] : nullptr;
    }
};

// On failure returns false and says in *error what is wrong and where.
bool parseScreenFile(const std::vector<uint8_t>& file, ScreenFile& out, std::string* error = nullptr);

// "swf/x.swf" -> "generated/swf/x" (without ".bswf" or ".bimage").
std::string screenPath(const std::string& name);

}  // namespace rage
