// Tombstones, the dice game of the towns. Four mutants come for the sheriff. Every roll has all four dice, and
// each crosshair ends one of them. Three rolls are all there is; the fewer it takes, the more it pays. The rules are those
// that the original's own screen for it (swf/comets2) goes by.
#pragma once
#include <array>
#include <cstdint>
#include <random>

namespace rage::game {

class Tombstones {
public:
    static constexpr int kMutants = 4, kDice = 4, kRolls = 3;
    static constexpr int kMostBet = 25;  // dollars, whatever the table says
    static constexpr std::array<int, 3> kPays = {10, 4, 1};  // times the bet, in all, after so many rolls
    enum class Phase : uint8_t { Betting, Playing, Won, Lost };
    enum class Face : uint8_t { None, Hit, Miss };

    void start();  // the bet is on the table
    void roll(std::mt19937& rng);
    // Back to the bets.
    void again() { *this = {}; }

    Phase phase() const { return phase_; }
    int rolls() const { return rolls_; }
    int standing() const { return kMutants - down_; }
    int hits() const;                                        // of the last roll
    bool down(int mutant) const { return mutant < down_; }  // from the left
    Face face(int die) const { return face_[size_t(die)]; }  // of the last roll; None: not thrown yet
    // What comes back for a bet, the bet included; 0 while nothing is won.
    int64_t payout(int bet) const { return phase_ == Phase::Won && rolls_ >= 1 ? int64_t(bet) * kPays[size_t(rolls_ - 1) % kPays.size()] : 0; }

private:
    Phase phase_ = Phase::Betting;
    int rolls_ = 0, down_ = 0;
    std::array<Face, kDice> face_{};
};

}  // namespace rage::game
