// The small car with a bomb in it: what it needs to drive as a vehicle does.
#pragma once
#include <algorithm>
#include <cmath>

#include "engine/game/vehicle/vehicle_spec.h"

namespace rage::game::bomb_car {

// How far below the zero of the model its wheels end; 0 if they about stand on it.
inline float floorOf(const VehicleSpec& s) {
    float z = 0;
    for (const WheelSpec& w : s.wheels) z += (w.hub.z - w.radius) / float(s.wheels.size());
    return std::fabs(z) > 1 ? z : 0;
}

// It is modelled with its middle at zero, while a vehicle is to stand on z = 0. `floor` as above.
inline VehicleSpec raised(VehicleSpec s, float floor) {
    if (floor != 0) {
        float middle = 0, radius = 0;
        for (WheelSpec& w : s.wheels) w.hub.z -= floor, middle += w.hub.x / float(s.wheels.size()), radius += w.radius / float(s.wheels.size());
        s.box.min.z -= floor, s.box.max.z -= floor;
        s.centreOfMass = {middle, 0, 1.25f * radius};
    }
    s.acceleration *= 2.5f;  // light as it is, it gets up slopes
    return s;
}

}  // namespace rage::game::bomb_car
