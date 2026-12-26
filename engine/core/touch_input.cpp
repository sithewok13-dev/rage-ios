#include "engine/core/touch_input.h"

namespace rage {
namespace {
constexpr float kSwipe = 36;  // points
}

Vec2 applyDeadZone(Vec2 v, float dead) {
    float l = length(v);
    if (l <= dead || l == 0) return {};
    return v * (std::min(1.0f, (l - dead) / (1 - dead)) / l);
}

uint8_t fourWay(Vec2 v, float least) {
    const float x = std::fabs(v.x), y = std::fabs(v.y);
    if (std::max(x, y) < least || std::min(x, y) > 0.7f * std::max(x, y)) return 0;
    return y > x ? (v.y > 0 ? 1 : 3) : v.x > 0 ? 2 : 4;
}

void TouchInput::forgetSwipes() {
    for (Thumb& t : thumbs_) t.from = t.at, t.done = false, t.way = 0;
}

void TouchInput::began(uintptr_t id, Vec2 p) {
    if (Thumb& t = thumbs_[p.x < width_ * 0.5f ? 0 : 1]; !t.id) t = {id, p, p, false, t.way};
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
    for (Thumb& t : thumbs_) {
        if (t.id != id) continue;
        t.at = p;
        const Vec2 d = p - t.from;
        if (const uint8_t way = t.done ? 0 : fourWay({d.x, -d.y}, kSwipe)) t.way = way, t.done = true;
    }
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
    for (Thumb& t : thumbs_)
        if (t.id == id) t.id = 0;
    if (id == stickId_) stickId_ = 0;
    if (id == lookId_) lookId_ = 0;
}

void TouchInput::cancelAll() {
    stickId_ = lookId_ = 0;
    thumbs_[0] = thumbs_[1] = {};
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
