// What flickers in pictures taken one after the other from the same place: pixels that get brighter and darker again and
// again within a few pictures. Surfaces that fight for the same depth do so, sorting that is not settled, and shapes for
// the distance that go to and fro; lamps, fire and leaves do it as well, so somebody has to look at what it finds.
//
// Only a tool measures with it, nothing in the game does.
#pragma once
#include <cstdint>
#include <vector>

namespace rage {

struct Image;

class FlickerMeter {
public:
    static constexpr int kSwing = 14;    // of 255
    static constexpr int kSoon = 6;      // pictures from one turn to the next, or it is a slow change
    static constexpr int kCell = 16;     // pixels

    void add(const Image& image);  // all of one size
    int pictures() const { return count_; }
    // Turns of each pixel, up to down or down to up, that came soon after the one before.
    const std::vector<uint16_t>& turns() const { return turns_; }
    struct Spot {
        uint32_t x = 0, y = 0;  // the middle of a cell
        float share = 0;        // of its pixels that turn at least `least` times
        float often = 0;        // times they turn on average
    };
    std::vector<Spot> spots(int least) const;  // the worst first; cells where at least a tenth does
    float share(int least) const;              // of the whole picture
    Image map(const Image& below) const;       // in red, over a grey picture

private:
    struct Pixel {
        uint8_t low = 0, high = 0;
        int8_t way = 0;
        int since = 1 << 20;
    };
    uint32_t width_ = 0, height_ = 0;
    int count_ = 0;
    std::vector<Pixel> pixels_;
    std::vector<uint16_t> turns_;
};

}  // namespace rage
