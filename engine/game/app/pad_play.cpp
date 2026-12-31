#include "engine/game/app/pad_play.h"

#include <algorithm>
#include <cmath>

#include "engine/core/touch_input.h"

namespace rage::app {
namespace {

constexpr float kChoiceAfter = 0.35f;  // seconds on the button for the next weapon

float pulled(float trigger) { return clampf((trigger - PadPlay::kTriggerDead) / (1 - PadPlay::kTriggerDead), 0, 1); }

}  // namespace

void PadPlay::hold() {
    held_ = crouch_ = menu_ = things_ = aim_ = cross_ = leftSide_ = rightSide_ = true;
    weaponFor_ = -1;
}

bool PadPlay::menu(const Pad& p) {
    const bool pressed = p.menu && !menu_;
    hold();
    menu_ = p.menu;
    return pressed;
}

PadPlay::Read PadPlay::rise(const Pad& p, game::GameInput& in) {
    Read r;
    const uint8_t left = fourWay(p.left, 0.6f), right = fourWay(p.right, 0.6f);
    const bool one = p.leftTrigger > kPulled, other = p.rightTrigger > kPulled;
    if (left) in.riseLeft = left;
    if (right) in.riseRight = right;
    in.riseHold |= one && other;
    in.riseHalf |= one || other;
    r.menu = menu(p);
    r.used = left || right || one || other || r.menu;
    return r;
}

PadPlay::Read PadPlay::read(const Pad& p, const PadScene& s, const Settings& set, float dt, bool aims, game::GameInput& in) {
    Read r;
    const Vec2 look = applyDeadZone(p.right, kLookDead);
    r.move = applyDeadZone(p.left, kMoveDead);
    const float speed = 3.0f * length(look) * dt * set.lookScale(true, aims);
    r.look = {-look.x * speed, look.y * speed * 0.7f};
    const bool fire = p.rightTrigger > kPulled, aim = p.leftTrigger > kPulled;
    if (!p.a && !p.b && !p.x && !p.y) held_ = false;
    if (!p.up && !p.down && !p.leftward && !p.rightward) cross_ = false;
    if (!p.leftShoulder) leftSide_ = false;
    if (!p.rightShoulder) rightSide_ = false;
    if (!aim) aim_ = false;
    if (s.offer) {
        if (!held_) in.accept |= p.a, in.decline |= p.b;
        if (p.a || p.b) held_ = true;
    } else if (s.driving) {
        weaponFor_ = -1;  // the button is the trigger here
        in.throttle = pulled(p.rightTrigger) - pulled(p.leftTrigger);
        if (!held_) in.boost |= p.a, in.handbrake |= p.x || p.b, in.use |= p.y;
        if (!rightSide_) in.fire |= p.rightShoulder;
        if (!leftSide_) in.nextWeapon |= p.leftShoulder;
        in.throwItem |= p.rightStick;
        if (!cross_) in.throwItem |= p.leftward, in.recover |= p.up, in.nextThrowable |= p.rightward, in.heal |= p.down;
    } else {
        in.fire |= fire;
        if (set.aimHolds(true)) in.aim |= aim;
        else if (aim && !aim_) r.toggleAim = true, in.aim = !s.aiming;
        if (held_) {
            // meant for something else
        } else if (s.remote) {
            in.boost |= p.a, in.handbrake |= p.x || p.b, in.use |= p.y;
        } else if (s.seated) {
            in.use |= p.y;
        } else {
            in.reload |= p.x, in.use |= p.y;
            bool low = s.crouching;
            if (set.crouchHolds()) in.crouch |= p.b;
            else if (p.b && !crouch_) r.toggleCrouch = true, low = !low, in.crouch = low;
            // Up first; the next press jumps. As on the glass.
            if (p.a && low) r.toggleCrouch = !r.toggleCrouch, in.crouch = false, held_ = true;
            else in.jump |= p.a;
        }
        if (!cross_) {
            in.heal |= p.up;
            in.previousWeapon |= p.down;
            (s.scoped ? in.nextScope : in.nextAmmo) |= p.leftward;
            (in.aim ? in.gadget : in.nextThrowable) |= p.rightward;
        }
        // Short: the next one. Held: all of them to choose from.
        if (p.rightShoulder) {
            if (weaponFor_ >= 0 && (weaponFor_ += dt) > kChoiceAfter) weaponFor_ = -1, r.arms = true;
        } else {
            in.nextWeapon |= weaponFor_ > 0;
            weaponFor_ = 0;
        }
        if (!leftSide_) in.throwItem |= p.leftShoulder;
        in.melee |= p.rightStick;
    }
    r.menu = p.menu && !menu_, r.things = p.options && !things_;
    r.used = length(r.move) > 0 || length(look) > 0 || fire || aim || p.a || p.b || p.x || p.y || p.leftShoulder || p.rightShoulder || p.up || p.down || p.leftward || p.rightward || p.leftStick ||
             p.rightStick || p.menu || p.options;
    in.triggers = s.driving && (s.inUse || r.used);
    crouch_ = p.b, menu_ = p.menu, things_ = p.options, aim_ = aim;
    return r;
}

std::vector<game::PadKey> TownKeys::update(const Pad& p, float dt) {
    const float x = p.left.x, y = p.left.y;
    const bool across = std::fabs(x) > std::fabs(y);
    // Trembling at the edge is not a second push.
    const auto limit = [&](int way) { return before_[size_t(way)] ? 0.35f : 0.55f; };
    const std::array<bool, 10> now = {p.up || (!across && y > limit(0)),        p.down || (!across && y < -limit(1)), p.leftward || (across && x < -limit(2)), p.rightward || (across && x > limit(3)), p.a, p.b, p.x, p.y,
                                      p.leftShoulder, p.rightShoulder};
    std::vector<game::PadKey> keys;
    for (int i = 0; i < 10; ++i) {
        const size_t k = size_t(i);
        bool act = now[k] && !before_[k];
        // A direction that is held goes on.
        if (i < 4 && act) way_ = i, repeat_ = 0.4f;
        else if (i == way_ && now[k] && (repeat_ -= dt) <= 0) act = true, repeat_ = 0.1f;
        before_[k] = now[k];
        if (act) keys.push_back(game::PadKey(i));
    }
    if (way_ >= 0 && !now[size_t(way_)]) way_ = -1;
    return keys;
}

}  // namespace rage::app
