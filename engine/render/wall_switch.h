// Whether to look for what walls hide (see occlusion.h). That takes time of the processor, and saves some of it as well as
// of the GPU, since less has to be sent there. So where the processor is what holds a phone up, both ways are tried in
// turn for a moment, and the quicker one stays for a while. The picture is the same either way.
#pragma once
#include <algorithm>
#include <cmath>

namespace rage {

class WallSwitch {
public:
    static constexpr float kTurn = 0.5f, kStays = 20;  // seconds
    static constexpr int kTurns = 4;                   // of a trial: with, without, with, without

    explicit WallSwitch(float budgetMs = 1000.0f / 60) : budget_(budgetMs) {}
    void setBudget(float ms) { *this = WallSwitch(ms); }
    bool on() const { return trying() ? turn_ % 2 == 0 : on_; }
    bool trying() const { return turn_ >= 0; }

    // Once per frame: what the processor worked on it, without waiting, and the GPU on a recent one; 0 if that is not known.
    void add(float cpuMs, float gpuMs, float dt) {
        if (!(cpuMs > 0) || !std::isfinite(cpuMs) || !(dt > 0)) return;
        dt = std::min(dt, 0.1f), cpuMs = std::min(cpuMs, budget_ * 6);
        const float share = std::min(1.0f, dt / 0.25f);
        cpu_ += (cpuMs - cpu_) * share;
        if (gpuMs > 0 && std::isfinite(gpuMs)) gpu_ += (std::min(gpuMs, budget_ * 6) - gpu_) * share;
        if (gpu_ > budget_ * 0.95f) {  // it needs all the help there is
            on_ = true, turn_ = -1, slow_ = stays_ = 0;
            return;
        }
        if (trying()) {
            sum_[turn_ % 2] += cpuMs, ++count_[turn_ % 2];
            if ((time_ += dt) < kTurn) return;
            time_ = 0;
            if (++turn_ < kTurns) return;
            turn_ = -1, stays_ = kStays;
            // In doubt with it: that is what the GPU likes.
            on_ = sum_[1] / float(count_[1]) > sum_[0] / float(count_[0]) * 0.98f;
            return;
        }
        if (stays_ > 0) {
            if ((stays_ -= dt) <= 0) on_ = true, slow_ = 0;
            return;
        }
        slow_ = cpu_ > budget_ * 0.95f ? slow_ + dt : 0;
        if (slow_ > kTurn) turn_ = 0, time_ = sum_[0] = sum_[1] = 0, count_[0] = count_[1] = 0;
    }

private:
    float budget_, cpu_ = 0, gpu_ = 0, slow_ = 0, stays_ = 0, time_ = 0, sum_[2] = {};
    int count_[2] = {}, turn_ = -1;
    bool on_ = true;
};

}  // namespace rage
