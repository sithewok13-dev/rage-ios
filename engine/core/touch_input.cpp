#include "engine/core/touch_input.h"

namespace rage {

Vec2 applyDeadZone(Vec2 v, float dead) {
    float l = length(v);
    if (l <= dead || l == 0) return {};
    return v * (std::min(1.0f, (l - dead) / (1 - dead)) / l);
}

void TouchInput::began(uintptr_t id, Vec2 p) {
    if ((p.x < width_ * 0.5f) != mirrored) {
        if (stickId_) return;
        stickId_ = id;
        origin_ = stick_ = p;
    } else {
        if (lookId_) return;
        lookId_ = id;
        lookLast_ = p;
    }
}

void TouchInput::moved(uintptr_t id, Vec2 p) {
    if (id == stickId_) {
        stick_ = p;
        // Drag the base along once the finger outruns it, so reversing responds at once.
        Vec2 d = stick_ - origin_;
        float l = length(d), limit = stickRadius * 1.5f;
        if (l > limit) origin_ = stick_ - d * (limit / l);
    } else if (id == lookId_) {
        Vec2 d = p - lookLast_;
        lookLast_ = p;
        drag(d);
    }
}

void TouchInput::drag(Vec2 d) {
    look_.x -= d.x * lookSensitivity;
    look_.y -= d.y * lookSensitivity;
}

void TouchInput::ended(uintptr_t id) {
    if (id == stickId_) stickId_ = 0;
    if (id == lookId_) lookId_ = 0;
}

void TouchInput::cancelAll() {
    stickId_ = lookId_ = 0;
    look_ = {};
}

Vec2 TouchInput::stickKnob() const {
    Vec2 d = stick_ - origin_;
    float l = length(d);
    return l > stickRadius ? origin_ + d * (stickRadius / l) : stick_;
}

Vec2 TouchInput::move() const {
    if (!stickId_) return {};
    Vec2 d = (stickKnob() - origin_) * (1.0f / stickRadius);
    return applyDeadZone({d.x, -d.y}, deadZone);
}

Vec2 TouchInput::takeLook() {
    Vec2 r = look_;
    look_ = {};
    return r;
}

}  // namespace rage
