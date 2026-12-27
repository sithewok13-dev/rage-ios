// Makes films for the screens of a level: every 16 x 16 pixels in one colour. See engine/formats/screen_video.h.
#pragma once
#include <cstdint>
#include <vector>

namespace screen_film {

struct Colour {
    int y = 0, co = 171, cg = 171;  // in steps of 3/8: -341 is black, 171 has no colour
};

struct Writer {
    std::vector<uint8_t> bytes;
    int free = 0;
    void put(uint32_t v, int n) {
        for (int i = n - 1; i >= 0; --i) {
            if (!free) bytes.push_back(0), free = 8;
            bytes.back() = uint8_t(bytes.back() | (v >> i & 1) << --free);
        }
    }
    // A step to the next level, and nothing else in the block.
    void level(int step, bool colour) {
        int size = 0;
        for (int v = step < 0 ? -step : step; v; v /= 2) ++size;
        if (colour) size < 3 ? put(uint32_t(size), 2) : put((1u << size) - 2, size);
        else if (size < 1) put(0, 2);
        else size < 6 ? put(uint32_t(size) + 1, 3) : put((1u << (size - 2)) - 2, size - 2);
        put(uint32_t(step < 0 ? step + (1 << size) - 1 : step), size);
        colour ? put(0, 2) : put(10, 4);
    }
};

inline std::vector<uint8_t> frame(const std::vector<Colour>& squares) {
    Writer w;
    Colour last{0, 0, 0};
    for (size_t i = 0; i < 64; ++i) {
        const Colour c = squares[i % squares.size()];
        w.level(c.y - last.y, false);
        for (int k = 0; k < 3; ++k) w.level(0, false);
        w.level(c.co - last.co, true), w.level(c.cg - last.cg, true);
        last = c;
    }
    return w.bytes;
}

inline std::vector<uint8_t> film(uint32_t rate, const std::vector<std::vector<uint8_t>>& frames) {
    std::vector<uint8_t> out;
    const auto put = [&](size_t v) { for (int s = 24; s >= 0; s -= 8) out.push_back(uint8_t(v >> s)); };
    put(0x00354456), put(rate), put(frames.size());
    size_t at = 12 + (frames.size() + 1) * 4;
    put(at);
    for (const auto& f : frames) put(at += f.size());
    for (const auto& f : frames) out.insert(out.end(), f.begin(), f.end());
    return out;
}

}  // namespace screen_film
