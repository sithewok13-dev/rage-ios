// The view from behind a vehicle. It follows the way the vehicle goes, can be turned with the look input, and
// is never behind or inside terrain: rays from the vehicle to every corner of the near plane decide how far
// back it can go.
#pragma once
#include "engine/game/vehicle/vehicle.h"

namespace rage::game {

struct CameraView {
    Vec3 eye;
    float yaw = 0, pitch = 0, fovY = radians(62);
};

class ChaseCamera {
public:
    // Jumps to its place at once. Call on getting in, and after Vehicle::place or a Recovered event.
    void reset(const Vehicle& v);
    // Once per Vehicle::step, after it. `look` is what the player turned since the last one: x yaw (left), y pitch (up).
    void step(const Vehicle& v, Vec2 look = {});
    CameraView view(float alpha = 1) const;  // between the last two steps

    float nearClearance = 9;  // half the size of the near plane, with some margin
    // Solid things only: clip surfaces that hold vehicles back are invisible.
    uint32_t contents = kContentsSolid;

private:
    CameraView make(const Vehicle& v, bool jump);
    CameraView now_, before_;
    float yaw_ = 0, turned_ = 0, pitched_ = 0, idle_ = 0;
    float range_ = 200, height_ = 0;
    float roofed_ = 0;  // 0 to 1
};

}  // namespace rage::game
