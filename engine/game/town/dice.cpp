#include "engine/game/town/dice.h"

#include <algorithm>

namespace rage::game {

namespace {
// One of three. The house then keeps about a seventh of what is bet.
constexpr uint32_t kSides = 6, kCrosshairs = 2;
}  // namespace

void Tombstones::start() {
    *this = {};
    phase_ = Phase::Playing;
}

int Tombstones::standing() const { return int(std::count(down_.begin(), down_.end(), false)); }

void Tombstones::roll(std::mt19937& rng) {
    if (phase_ != Phase::Playing) return;
    ++rolls_;
    for (size_t i = 0; i < down_.size(); ++i) {
        face_[i] = Face::None;
        if (down_[i]) continue;
        const bool hit = std::uniform_int_distribution<uint32_t>(1, kSides)(rng) <= kCrosshairs;
        face_[i] = hit ? Face::Hit : Face::Miss, down_[i] = hit;
    }
    if (standing() == 0) phase_ = Phase::Won;
    else if (rolls_ >= kRolls) phase_ = Phase::Lost;
}

}  // namespace rage::game
