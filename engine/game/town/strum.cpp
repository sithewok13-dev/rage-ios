#include "engine/game/town/strum.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace rage::game {
namespace {

// By feel, but for one tune that grows by about three notes a round: that is what players of the original tell.
constexpr float kPause = 0.9f;     // seconds before the first note
constexpr float kSeen = 0.65f;     // of a beat; the same note twice needs a gap
constexpr float kPatience = 10;    // seconds for a note
constexpr int kFirstNotes = 4, kMoreNotes = 3;  // the tune grows by so many every round
constexpr std::array<double, Strum::kRounds> kPots = {1.4, 2, 3, 4.5, 7};  // times the bet, as at the other tables with rounds

}  // namespace

// Not under 0.6 s: sixteen notes have to be followed on a small screen.
float Strum::beat() const { return 0.7f - 0.025f * float(std::clamp(round_, 1, kRounds) - 1); }
float Strum::left() const { return phase_ == Phase::Playing ? std::clamp(1 - time_ / kPatience, 0.0f, 1.0f) : 1; }

int64_t Strum::pot(int bet) const {
    if (phase_ == Phase::Lost || phase_ == Phase::Betting) return 0;
    const int won = phase_ == Phase::Choice || phase_ == Phase::Won ? round_ : round_ - 1;
    return won <= 0 ? bet : int64_t(std::llround(double(bet) * kPots[size_t(std::min(won, kRounds) - 1)]));
}
int64_t Strum::next(int bet) const {
    const int n = phase_ == Phase::Choice ? round_ + 1 : std::max(1, round_);
    return int64_t(std::llround(double(bet) * kPots[size_t(std::min(n, kRounds) - 1)]));
}

void Strum::begin(std::mt19937& rng) {
    ++round_;
    // One tune for all rounds: what has been learned stays.
    size_t i = tune_.size();
    tune_.resize(size_t(kFirstNotes + kMoreNotes * (round_ - 1)));
    for (; i < tune_.size(); ++i) {
        std::uniform_int_distribution<int> any(0, kNotes - 1);
        tune_[i] = any(rng);
        // Three times the same is no tune.
        while (i >= 2 && tune_[i] == tune_[i - 1] && tune_[i] == tune_[i - 2]) tune_[i] = any(rng);
    }
    done_ = 0, time_ = kPause;
    phase_ = Phase::Listening;
}
void Strum::start(std::mt19937& rng) {
    *this = {};
    begin(rng);
}
void Strum::ride(std::mt19937& rng) {
    if (phase_ == Phase::Choice) begin(rng);
}
void Strum::take() {
    if (phase_ == Phase::Choice) phase_ = Phase::Won;
}

int Strum::sounding() const {
    if (phase_ != Phase::Listening || done_ == 0 || time_ <= beat() * (1 - kSeen)) return -1;
    return tune_[size_t(done_ - 1)];
}

int Strum::step(float dt) {
    dt = std::max(0.0f, dt);
    if (phase_ == Phase::Playing && (time_ += dt) >= kPatience) phase_ = Phase::Lost;
    if (phase_ != Phase::Listening || (time_ -= dt) > 0) return -1;
    if (done_ == length()) {
        phase_ = Phase::Playing, done_ = 0, time_ = 0;
        return -1;
    }
    time_ = beat();
    return tune_[size_t(done_++)];
}

Strum::Hit Strum::play(int note) {
    if (phase_ != Phase::Playing || note < 0 || note >= kNotes) return Hit::None;
    if (note != tune_[size_t(done_)]) {
        phase_ = Phase::Lost;
        return Hit::Wrong;
    }
    time_ = 0;
    if (++done_ < length()) return Hit::Right;
    phase_ = round_ >= kRounds ? Phase::Won : Phase::Choice;
    return Hit::RoundOver;
}

}  // namespace rage::game
