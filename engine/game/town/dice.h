// Tombstones, the dice game of the towns. Four mutants come for the sheriff. Every roll has one die for each that is
// still up, and a crosshair ends one. Three rolls are all there is; the fewer it takes, the more it pays.
#pragma once
#include <array>
#include <cstdint>
#include <random>

namespace rage::game {

class Tombstones {
public:
    static constexpr int kMutants = 4, kRolls = 3;
    static constexpr std::array<int, 3> kPays = {10, 4, 1};  // times the bet, on top of it, after so many rolls
    enum class Phase : uint8_t { Betting, Playing, Won, Lost };
    enum class Face : uint8_t { None, Hit, Miss };

    void start();  // the bet is on the table
    void roll(std::mt19937& rng);
    // Back to the bets.
    void again() { *this = {}; }

    Phase phase() const { return phase_; }
    int rolls() const { return rolls_; }
    int standing() const;
    bool down(int mutant) const { return down_[size_t(mutant)]; }
    Face face(int mutant) const { return face_[size_t(mutant)]; }  // of the last roll; None: no die for this one
    // What comes back for a bet, the bet included; 0 while nothing is won.
    int64_t payout(int bet) const { return phase_ == Phase::Won && rolls_ >= 1 ? int64_t(bet) * (kPays[size_t(rolls_ - 1) % kPays.size()] + 1) : 0; }

private:
    Phase phase_ = Phase::Betting;
    int rolls_ = 0;
    std::array<bool, kMutants> down_{};
    std::array<Face, kMutants> face_{};
};

}  // namespace rage::game
