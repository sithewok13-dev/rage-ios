#include "engine/game/town/dice.h"

#include <algorithm>

namespace rage::game {

namespace {
// One of three. Somebody who keeps playing gets back almost half as much again as he bets.
constexpr uint32_t kSides = 6, kCrosshairs = 2;
}  // namespace

void Tombstones::start() {
    *this = {};
    phase_ = Phase::Playing;
}

int Tombstones::hits() const { return int(std::count(face_.begin(), face_.end(), Face::Hit)); }

void Tombstones::roll(std::mt19937& rng) {
    if (phase_ != Phase::Playing) return;
    ++rolls_;
    for (Face& f : face_) f = std::uniform_int_distribution<uint32_t>(1, kSides)(rng) <= kCrosshairs ? Face::Hit : Face::Miss;
    down_ = std::min(kMutants, down_ + hits());
    if (standing() == 0) phase_ = Phase::Won;
    else if (rolls_ >= kRolls) phase_ = Phase::Lost;
}

}  // namespace rage::game
