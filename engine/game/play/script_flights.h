#pragma once
// Level scripts send movers along splines: balloons that carry bandits past the player. The scripts themselves are not
// run. This picks the three numbers and the name of the path out of the ones that do only that.

#include "engine/core/math.h"

#include <map>
#include <string>
#include <vector>

namespace rage::game {

struct Flight {
    std::string path;  // name of the spline entity
    float seconds = 0, accelerate = 0, brake = 0;
};

// By name of the script object. Objects whose init() sets no time or whose onTrigger() starts no spline are left out.
std::map<std::string, Flight> readFlights(const std::string& script);

// Smooth curve through points, walked at a steady pace.
class Curve {
public:
    explicit Curve(const std::vector<Vec3>& points = {});
    bool empty() const { return points_.empty(); }
    float length() const { return points_.empty() ? 0 : at_.back(); }
    Vec3 point(float distance) const;
    Vec3 direction(float distance) const;  // of length 1

private:
    std::vector<Vec3> points_;
    std::vector<float> at_;  // distance of each point from the start
};

// Part of the way covered after `t` seconds, 0 to 1.
float flightProgress(const Flight& f, float t);

}  // namespace rage::game
