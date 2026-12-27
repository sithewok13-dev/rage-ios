// Turns what a ScreenPlayer shows into a picture, on the CPU.
#pragma once
#include <cstdint>
#include <vector>

#include "engine/swf/screen_player.h"

namespace rage {

// The picture that belongs to a file, as decodeBImage gives it.
struct ScreenAtlas {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;
};

struct ScreenPicture {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;  // for the screen as it is, times alpha; rows from the top
};

class ScreenPainter {  // keep one around to reuse its memory
public:
    // Into a picture of the size asked for.
    void paint(const ScreenDrawing& drawing, const ScreenAtlas& atlas, uint32_t width, uint32_t height, ScreenPicture& out);

private:
    struct Box { int x0, y0, x1, y1; };
    Box cover(const Vec2* v, uint32_t count, Vec2 scale);  // fills cover_
    void maskFor(const ScreenDrawing& d, int mask, Vec2 scale);
    uint32_t width_ = 0, height_ = 0;
    std::vector<uint16_t> cover_;  // 0..kFull, how much of each pixel is inside
    std::vector<uint16_t> mask_;
    int masked_ = -1;
};

}  // namespace rage
