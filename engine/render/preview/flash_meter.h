// How much a picture flashes, by the usual rule for what is safe for people with photosensitive epilepsy (WCAG 2.3.1):
// a flash is brighter and darker again (or the other way round) by a tenth of full brightness, where the darker of the
// two is below 0.8, or a swing to and from strong red; over a quarter of any ten degrees of what one sees. More than
// three of them in one second are too many. The rule names a computer's screen; here the ten degrees are those of a
// phone held 30 cm away: 3/8 of the width of the picture and 3/4 of its height.
//
// Only a tool measures with it, nothing in the game does.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <vector>

namespace rage {

struct Image;

class FlashMeter {
public:
    static constexpr int kWide = 32, kHigh = 16;                // cells
    static constexpr int kSeenWide = 12, kSeenHigh = 12;        // ten degrees
    static constexpr int kEnough = kSeenWide * kSeenHigh / 4;   // cells that have to change together
    static constexpr double kTogether = 0.1;                    // seconds
    static constexpr float kSwing = 0.1f, kDark = 0.8f, kRedSwing = 20 / 320.0f;

    struct Now {
        float light = 0;                 // of the whole picture, linear, 0 to 1
        float flashes = 0, red = 0;      // in the last second, where there were most
        float faint = 0;                 // the same with half of the swing: in the dark that is much, though the rule allows it
        float share = 0;                 // of the picture that changed in the newest swing
    };
    // Pictures one after the other, at most a second apart. While the eye moves, `before` is what was there at the time
    // of the last picture, seen from where the eye is now: then only what changed there counts, not the looking around.
    const Now& add(const Image& image, double time, const Image* before = nullptr);
    void clear() { *this = FlashMeter(); }

private:
    struct Cell {
        float value = 0;                 // with what looking around did left out
        float low = 0, high = 0;         // of that since the last swing: what the next one is counted from
        double rose = -1e9, fell = -1e9;
        int way = 0;                     // of the last swing: 1 up, -1 down
    };
    struct Place {                       // one of the ten degrees
        int way = 0;
        std::deque<double> swings;
    };
    struct Kind {
        std::array<Cell, size_t(kWide) * kHigh> cells;
        std::array<Place, size_t(kWide - kSeenWide + 1) * (kHigh - kSeenHigh + 1)> places;
    };
    struct Seen {
        std::vector<float> light, red;   // of each cell
    };
    static Seen look(const Image& image);
    float follow(Kind& kind, const std::vector<float>& values, const std::vector<float>& before, float swing, float dark, double time);

    Kind light_, red_, faint_;
    Now now_;
    Seen last_;
};

}  // namespace rage
