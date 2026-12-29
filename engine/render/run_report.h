// How the game runs on a device: counted for every frame, told in a line now and then and at the end of a level, and in
// plain words for the feedback. Only what is played counts, not menus and loading. Not for several threads.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace rage {

class RunReport {
public:
    // What the device and the app are set to.
    struct State {
        int heat = 0;          // 0 normal, 1 fair, 2 serious, 3 critical, as iOS counts
        bool lowPower = false;
        float battery = -1;    // 0..1; negative: not known
        bool charging = false;
        int wanted = 60;       // frames per second
        float picture = 1, effects = 1;  // shares of the full size and of the full number
        bool chosen = false;   // the size, by the player
        std::string detail;    // a word
        size_t memoryMost = 0, memoryLimit = 0;  // bytes: the most in use since the level began to load, and what the system gives; 0: not known
    };
    static constexpr double kEvery = 600;  // seconds of playing between two lines

    void begin(const std::string& level, const State& now);
    // How long after the one before it came, and what the processor and the graphics chip took for it; 0: not known.
    void frame(double ms, double cpuMs, double gpuMs);
    // To be called now and then. True: it is time for a line, see part().
    bool look(const State& now);
    // A line about what was played since the last one, empty if that is less than `least` seconds.
    std::string part(double least = 0);
    // A line about the whole level, which is over with that. Empty if hardly any of it was played.
    std::string end();
    // Of all since the app was opened, in a few sentences. Empty before there is anything to tell. `device` as "iPhone".
    std::string words(const std::string& device) const;
    // A line for each level of those since the app was opened, the last ones: what somebody needs who compares devices.
    std::vector<std::string> levels() const;
    static constexpr size_t kLevels = 12;

private:
    struct Count {
        // Quarters of a millisecond, the last for all that is longer.
        static constexpr size_t kSteps = 1000;
        std::array<uint32_t, kSteps + 1> times{};
        uint64_t frames = 0, slow = 0;
        double seconds = 0, cpu = 0, gpu = 0, longest = 0;  // milliseconds for the last three
        void add(const Count& c);
        double slowest(double share) const;  // so long or longer took this share of the frames, in ms
    };
    std::string line(const Count& c, const State& from, int hottest) const;

    // What a level was like, however often it was entered.
    struct Place {
        std::string name;
        Count count;
        std::array<double, 101> pictures{};  // seconds with that many percent of the full size
        double effects = 0;                  // share times seconds
        State last;
        int hottest = 0;
        size_t memoryMost = 0;
    };
    std::vector<Place> places_;  // the last is the one that is played
    void seen(const State& now);
    std::string level_;
    Count part_, whole_, all_;   // since the last line; of the level before that; of all levels before that
    State first_, levelFrom_, partFrom_, now_;
    bool begun_ = false, everLowPower_ = false, everCharging_ = false;
    int levelHottest_ = 0, partHottest_ = 0;
    struct Warmth {
        int heat;
        double seconds;  // of playing
    };
    std::vector<Warmth> warmer_;  // when it first got that hot
    double played() const { return all_.seconds + whole_.seconds + part_.seconds; }
};

}  // namespace rage
