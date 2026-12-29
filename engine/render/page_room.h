// How much memory the pages of a level may have while it is played: less when the system wants some back, and step by step
// more again once there is plenty for a good while. Only says so; PageStreamer::shrink() and grow() do it.
#pragma once
#include <algorithm>
#include <cstddef>

namespace rage {

class PageRoom {
public:
    static constexpr size_t kMegabyte = size_t(1) << 20;
    static constexpr size_t kSmallest = 24 * kMegabyte;
    static constexpr size_t kPlenty = 320 * kMegabyte;  // free beside the copy that is made for each step
    static constexpr double kCalm = 60;                 // seconds after a warning
    static constexpr double kBetween = 10;              // from one step to the next
    static constexpr double kSame = 10;                 // warnings so close together are one
    static constexpr int kSteps = 8;                    // from nothing to all
    static constexpr size_t kLeastStep = 16 * kMegabyte;  // or it might be less than a whole layer

    // A level begins with pools of so many bytes.
    void begin(size_t bytes) { start_ = bytes, squeezes_ = 0, stepped_ = -kBetween; }
    // The system wants memory back, or there is little left: what the pools may keep, or 0 if they are as small as can be.
    size_t cut(double now, size_t bytes) {
        if (!squeezes_ || now - warned_ > kSame) ++squeezes_;
        warned_ = now;
        const size_t to = std::max(kSmallest, bytes / 5 * 3);
        return to < bytes ? to : 0;
    }
    // What they may have now, or 0: leave them. `left`: bytes that the system still has for the app, 0 if it does not say.
    // After a second warning they stay as they are until the next level.
    size_t more(double now, size_t bytes, size_t left) {
        if (squeezes_ != 1 || bytes >= start_ || now - warned_ < kCalm || now - stepped_ < kBetween) return 0;
        const size_t to = std::min(start_, bytes + std::max(start_ / kSteps, kLeastStep));
        if (left < to + kPlenty) return 0;  // for a moment there are both
        stepped_ = now;
        return to;
    }

private:
    size_t start_ = 0;
    int squeezes_ = 0;
    double warned_ = 0, stepped_ = 0;
};

}  // namespace rage
