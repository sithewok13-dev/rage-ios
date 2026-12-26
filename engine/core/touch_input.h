// Turns raw touches into movement: a floating stick on the left, drag-to-look on the right.
// Platform neutral so the behaviour can be tested without a device. Coordinates are points,
// origin top-left. Touch ids are any value that stays constant while a finger is down.
#pragma once
#include "engine/core/math.h"

namespace rage {

class TouchInput {
public:
    void setViewSize(float width, float height) { width_ = width, height_ = height; }
    void began(uintptr_t id, Vec2 p);
    void moved(uintptr_t id, Vec2 p);
    void ended(uintptr_t id);
    void cancelAll();
    void drag(Vec2 delta);  // look with a finger that something else tracks, such as the fire button

    bool stickActive() const { return stickId_ != 0; }
    Vec2 stickOrigin() const { return origin_; }
    Vec2 stickKnob() const;                  // clamped to the stick radius
    Vec2 move() const;                       // x right, y forward; length <= 1
    Vec2 takeLook();                         // radians since the last call: x yaw (+left), y pitch (+up)

    bool mirrored = false;  // the stick on the right, looking on the left
    float stickRadius = 60;
    float deadZone = 0.12f;
    float lookSensitivity = 0.0055f;  // radians per point

private:
    float width_ = 1, height_ = 1;
    uintptr_t stickId_ = 0, lookId_ = 0;
    Vec2 origin_, stick_, lookLast_, look_;
};

// Radial dead zone with the remaining travel rescaled to 0..1. Shared with game controllers.
Vec2 applyDeadZone(Vec2 v, float deadZone);

}  // namespace rage
