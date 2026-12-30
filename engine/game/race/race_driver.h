// Somebody who drives a race against the player: along a line of his own, slower into bends, round whoever is in the
// way, and back onto the road when he has got stuck.
#pragma once
#include <functional>
#include <vector>

#include "engine/game/race/race_track.h"
#include "engine/game/vehicle/vehicle.h"

namespace rage::game {

class RaceDriver {
public:
    RaceDriver() = default;
    // `side`: where on the road he likes to be, -1 right to 1 left. `skill`: 1 is as fast as he can.
    RaceDriver(RaceLine line, float side, float skill) : line_(std::move(line)), side_(side), skill_(skill) {}

    // `pace`: how hard he tries just now, about 1. `others`: where the rest are.
    DriveInput step(const Vehicle& self, const std::vector<const Vehicle*>& others, float pace);
    void moved(float along = -1) { s_ = along, still_ = back_ = best_ = 0, tries_ = 0; }  // he is somewhere else now; -1: the nearest place on his line
    void fares(float side, float skill) { side_ = side, skill_ = skill; }  // as he feels today, see the constructor
    void leaps(std::vector<float> at) { leaps_ = std::move(at); }  // see findLeaps
    bool lost() const { return tries_ > 2; }                   // he will not get away from here by himself
    const RaceLine& line() const { return line_; }
    float along() const { return std::max(0.0f, s_); }

private:
    RaceLine line_;
    float side_ = 0, skill_ = 1, s_ = -1, offset_ = 0;
    float still_ = 0, back_ = 0, backTurn_ = 0, best_ = 0;
    int tries_ = 0;
    std::vector<float> leaps_;
};

// Where along the line gaps begin that have to be jumped. `ground`: whether there is any not far below that point.
std::vector<float> findLeaps(const RaceLine& line, const std::function<bool(Vec3)>& ground);

}  // namespace rage::game
