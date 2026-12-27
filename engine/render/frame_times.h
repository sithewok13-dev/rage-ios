// The mean and the longest of a number of times, for a line in the log. add() may be called from any thread.
#pragma once
#include <algorithm>
#include <cmath>
#include <mutex>

namespace rage {

class FrameTimes {
public:
    struct Result {
        double mean = 0, worst = 0;
        size_t count = 0;
    };
    void add(double ms) {
        if (!(ms >= 0) || !std::isfinite(ms)) return;
        std::lock_guard<std::mutex> l(lock_);
        sum_ += ms, worst_ = std::max(worst_, ms), ++count_;
    }
    // Since the last time, and begins again.
    Result take() {
        std::lock_guard<std::mutex> l(lock_);
        const Result r{count_ ? sum_ / double(count_) : 0, worst_, count_};
        sum_ = worst_ = 0, count_ = 0;
        return r;
    }

private:
    std::mutex lock_;
    double sum_ = 0, worst_ = 0;
    size_t count_ = 0;
};

}  // namespace rage
