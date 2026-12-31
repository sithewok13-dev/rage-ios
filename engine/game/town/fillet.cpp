#include "engine/game/town/fillet.h"

#include <algorithm>
#include <cmath>

namespace rage::game {
namespace {

// Players of the original tell of rounds that are always the same but for the last, of 11 stabs in the first, 25 in the
// fourth and 32 in the last. The orders themselves and all the rest are by feel. The speeds are such that somebody whose
// thumb is off by a twentieth of a second gets through each round about as often as when all had 8 stabs.
constexpr float kWarmup = 2.4f;      // seconds
constexpr float kReach = 0.4f;       // spaces that a stab may be off
constexpr std::array<float, Fillet::kRounds> kSpeeds = {2.5f, 3.1f, 3.6f, 4.0f, 4.3f};  // spaces a second
// The spaces, from 0. Never one next to the last, for which there would be no time.
constexpr std::array<const char*, Fillet::kRounds - 1> kOrders = {"24253513024", "302531420351304", "41352031425024153025", "2513042035240531413502413"};
constexpr std::array<double, Fillet::kRounds> kPots = {1.4, 2, 3, 4.5, 7};  // times the bet

}  // namespace

float Fillet::speed() const { return kSpeeds[size_t(std::clamp(round_, 1, kRounds) - 1)]; }
// The knife comes by at least twice.
float Fillet::limit() const { return 3.2f * float(kSpaces - 1) / speed(); }

int64_t Fillet::pot(int bet) const {
    if (phase_ == Phase::Lost || phase_ == Phase::Betting) return 0;
    const int done = phase_ == Phase::Choice || phase_ == Phase::Won ? round_ : round_ - 1;
    return done <= 0 ? bet : int64_t(std::llround(double(bet) * kPots[size_t(std::min(done, kRounds) - 1)]));
}
int64_t Fillet::next(int bet) const {
    const int n = phase_ == Phase::Choice ? round_ + 1 : std::max(1, round_);
    return int64_t(std::llround(double(bet) * kPots[size_t(std::min(n, kRounds) - 1)]));
}

void Fillet::begin(std::mt19937& rng) {
    ++round_;
    stabs_ = strikes_ = 0, warmup_ = kWarmup, knife_ = 0, back_ = false, marked_ = 0;
    phase_ = Phase::Warmup;
    mark(rng);
}
void Fillet::start(std::mt19937& rng) {
    *this = {};
    begin(rng);
}
void Fillet::ride(std::mt19937& rng) {
    if (phase_ == Phase::Choice) begin(rng);
}
void Fillet::take() {
    if (phase_ == Phase::Choice) phase_ = Phase::Won;
}

void Fillet::mark(std::mt19937& rng) {
    patience_ = limit();
    if (round_ < kRounds) {
        marked_ = kOrders[size_t(round_ - 1)][stabs_] - '0';  // after a strike the same again
        return;
    }
    std::array<int, kSpaces> far{};
    int n = 0;
    for (int i = 0; i < kSpaces; ++i)
        if (std::abs(i - marked_) >= 2) far[size_t(n++)] = i;
    marked_ = far[std::uniform_int_distribution<size_t>(0, size_t(n - 1))(rng)];
}

Fillet::Hit Fillet::strike(std::mt19937& rng) {
    if (++strikes_ >= kStrikes) phase_ = Phase::Lost;
    else mark(rng);
    return Hit::Finger;
}

Fillet::Hit Fillet::step(float dt, std::mt19937& rng) {
    if (phase_ == Phase::Warmup) {
        if ((warmup_ -= dt) <= 0) warmup_ = 0, phase_ = Phase::Playing;
        return Hit::None;
    }
    if (phase_ != Phase::Playing) return Hit::None;
    constexpr float end = float(kSpaces - 1);
    float to = back_ ? 2 * end - knife_ : knife_;
    to = std::fmod(to + speed() * std::max(0.0f, dt), 2 * end);
    back_ = to > end, knife_ = back_ ? 2 * end - to : to;
    return (patience_ -= dt) <= 0 ? strike(rng) : Hit::None;
}

Fillet::Hit Fillet::stab(std::mt19937& rng) {
    if (phase_ != Phase::Playing) return Hit::None;
    if (std::fabs(knife_ - float(marked_)) > kReach) return strike(rng);
    ++stabs_;
    if (toGo() > 0) {
        mark(rng);
        return Hit::Table;
    }
    phase_ = round_ >= kRounds ? Phase::Won : Phase::Choice;
    return Hit::RoundOver;
}

}  // namespace rage::game
