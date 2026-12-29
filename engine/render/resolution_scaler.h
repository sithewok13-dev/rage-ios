// Chooses how large a picture to draw so that frames keep up with the display: smaller soon after the GPU falls
// behind, larger again only when there is clearly time for it.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace rage {

class ResolutionScaler {
public:
    static constexpr float kSteps[] = {1.0f, 0.85f, 0.72f, 0.6f, 0.5f};  // of the sides
    static constexpr int kStepCount = 5;

    // `budgetMs`: how long the GPU may take for a frame.
    explicit ResolutionScaler(float budgetMs = 1000.0f / 60) : budget_(budgetMs) {}
    void setBudget(float ms) { budget_ = ms; }
    float budget() const { return budget_; }
    float scale() const { return kSteps[step_]; }
    // How much of the smoke and fire to draw. Much of it on top of each other is what costs most.
    bool behind() const { return step_ > 0; }
    bool farBehind() const { return step_ > 1; }
    float effectShare() const { return step_ < 2 ? 1 : 1 - 0.2f * float(step_ - 1); }
    void reset() { *this = ResolutionScaler(budget_); }

    // Once per frame, with the GPU time of the latest finished one. True if scale() has changed.
    bool add(float gpuMs, float dt) {
        if (!(gpuMs > 0) || !(dt > 0)) return false;
        dt = std::min(dt, 0.1f);
        settle_ -= dt;
        if (settle_ > 0) return false;  // the frames under way still have the old size
        average_ = average_ > 0 ? average_ + (std::min(gpuMs, budget_ * 6) - average_) * std::min(1.0f, dt / 0.25f) : gpuMs;
        slow_ = average_ > budget_ * 0.95f ? slow_ + dt : 0;
        const bool roomAbove = step_ > 0 && average_ * growth() < budget_ * 0.80f;
        fast_ = roomAbove ? fast_ + dt : 0;
        if (slow_ > 0.5f && step_ + 1 < kStepCount) {
            // If the last enlargement did not last, wait longer before the next.
            if (sinceUp_ < 10) patience_ = std::min(patience_ * 2, 60.0f);
            do ++step_, average_ *= (kSteps[step_] * kSteps[step_]) / (kSteps[step_ - 1] * kSteps[step_ - 1]);
            while (average_ > budget_ && step_ + 1 < kStepCount);
            return changed();
        }
        sinceUp_ += dt;
        if (sinceUp_ > 60) patience_ = 4;
        if (fast_ > patience_) {
            --step_;
            sinceUp_ = 0;
            return changed();
        }
        return false;
    }

private:
    float growth() const { return step_ ? kSteps[step_ - 1] * kSteps[step_ - 1] / (kSteps[step_] * kSteps[step_]) : 1; }
    bool changed() {
        slow_ = fast_ = average_ = 0;
        settle_ = 0.15f;
        return true;
    }
    float budget_, average_ = 0, slow_ = 0, fast_ = 0, settle_ = 0, sinceUp_ = 1000, patience_ = 4;
    int step_ = 0;
};

// Whether there is time for what is only nice to have: the glare, the lights on walls. They are the first to go when the
// device gets warm or falls behind, and are slow to come back, so that they do not go on and off all the time. If that
// does not help for some seconds, much of the smoke, the marks and the shadows go as well, and come back with them.
class ExtraEffects {
public:
    static constexpr float kWait = 60, kLongestWait = 600, kNoHelp = 10, kFade = 0.5f;  // seconds
    bool on() const { return on_; }
    bool least() const { return least_; }
    // How much of them there is on the way to on() or off: shiny metal would turn dark at a stroke. RenderQuality::extras.
    float share() const { return share_; }
    bool fading() const { return share_ != (on_ ? 1.0f : 0.0f); }
    // While they go, a little too slow is no reason yet to make the picture smaller: that may be all it takes.
    bool mayHelp(float gpuMs, float budgetMs) const { return !on_ && fading() && gpuMs < budgetMs * 1.3f; }
    void reset() { *this = ExtraEffects(); }
    // Once per frame, with the GPU time of the latest finished one and what it may take. `behind`: the picture is made
    // smaller already, `far`: much smaller. `warm`: the device says that it is hot. True if on() or least() has changed.
    bool add(float gpuMs, float budgetMs, bool behind, bool far, bool warm, float dt) {
        if (!(dt > 0)) return false;
        dt = std::min(dt, 0.1f);
        share_ = on_ ? std::min(1.0f, share_ + dt / kFade) : std::max(0.0f, share_ - dt / kFade);
        if (gpuMs > 0) average_ = average_ > 0 ? average_ + (std::min(gpuMs, budgetMs * 6) - average_) * std::min(1.0f, dt / 0.25f) : gpuMs;
        slow_ = average_ > budgetMs * 0.95f ? slow_ + dt : 0;
        const bool hard = far || warm || slow_ > 0.25f, trouble = hard || behind;
        hard_ = hard ? hard_ + dt : 0;
        since_ += dt;
        calm_ = trouble ? 0 : calm_ + dt;
        if (on_ && trouble) {
            // If they did not last, wait longer before the next time.
            wait_ = tried_ && since_ < kWait ? std::min(wait_ * 2, kLongestWait) : kWait;
            on_ = false, since_ = hard_ = 0;
            return true;
        }
        if (!on_ && !least_ && hard_ > kNoHelp) return least_ = true;
        if (on_ || calm_ < wait_) return false;
        on_ = tried_ = true, least_ = false, since_ = 0;
        return true;
    }

private:
    bool on_ = true, tried_ = false, least_ = false;
    float average_ = 0, slow_ = 0, hard_ = 0, calm_ = 0, since_ = 0, wait_ = kWait, share_ = 1;
};

}  // namespace rage
