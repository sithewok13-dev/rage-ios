// Turns raw touches into movement: a floating stick on the left, drag-to-look on the right.
// Platform neutral so the behaviour can be tested without a device. Coordinates are points,
// origin top-left. Touch ids are any value that stays constant while a finger is down.
#pragma once
#include <cstdint>
#include <utility>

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

    // Swipes, for when each half of the screen waits for one: 1 up, 2 right, 3 down, 4 left, 0 none. Side 0 is the left
    // half, whoever is left-handed or not. A finger swipes once and has to come off the glass before it does again.
    uint8_t takeSwipe(int side) { return std::exchange(thumbs_[side & 1].way, uint8_t(0)); }
    bool bothDown() const { return thumbs_[0].id && thumbs_[1].id; }
    bool oneDown() const { return bool(thumbs_[0].id) != bool(thumbs_[1].id); }
    void forgetSwipes();  // those who are down begin where they are now

    bool mirrored = false;  // the stick on the right, looking on the left
    float stickRadius = 60;
    float deadZone = 0.12f;
    float lookSensitivity = 0.0055f;  // radians per point

private:
    struct Thumb {
        uintptr_t id = 0;
        Vec2 from, at;
        bool done = false;
        uint8_t way = 0;
    };
    float width_ = 1, height_ = 1;
    uintptr_t stickId_ = 0, lookId_ = 0;
    Vec2 origin_, stick_, lookLast_, look_;
    Thumb thumbs_[2];
};

// Radial dead zone with the remaining travel rescaled to 0..1. Shared with game controllers.
Vec2 applyDeadZone(Vec2 v, float deadZone);

// Which of the four ways it goes, y up, as in TouchInput::takeSwipe: at least that far, and not in between two.
uint8_t fourWay(Vec2 v, float least);

}  // namespace rage
