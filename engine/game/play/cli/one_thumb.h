// Whoever plays with only one thumb, for the test player (rage_play --one-thumb): it is on the stick, or it looks around, or it
// is on one button, and on the way from one to the other it does nothing. What stays by itself on the glass stays: aiming and
// crouching. The fire button also looks around. How long it takes for the way and where it stays are guesses.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

#include "engine/game/play/game.h"

namespace rage::game {

class OneThumb {
public:
    // `climbs`: on a ladder it takes a pause for being stuck, and a jump would let go.
    GameInput step(const GameInput& all, bool driving, bool climbs, float seconds) {
        // What it wants to press is kept until it is there: the test player only taps.
        for (int i = 0; i < kButtons; ++i)
            if (all.*button(i) && !(driving && i == kBoost) && !(climbs && i == kJump)) wanted_[i] = 0.4f;
            else wanted_[i] -= seconds;
        if (all.weapon >= 0) weapon_ = all.weapon, weaponFor_ = 0.6f;
        else weaponFor_ -= seconds;
        const bool walks = std::hypot(all.forward, all.right) > 0.1f, turns = std::hypot(all.yaw, all.pitch) > (at_ == At::Look ? 0.002f : 0.01f);
        since_ += seconds, burst_ = driving ? 0.4f : 1.5f;  // at the wheel it lets go of the stick only for a moment
        choose(walks, turns);

        GameInput in;
        in.crouch = all.crouch, in.aim = all.aim, in.riseHalf = all.riseHold;
        in.riseLeft = all.riseLeft, in.riseRight = all.riseRight;  // one after the other already
        in.throttle = at_ == At::Stick || at_ == At::Look ? all.throttle : 0;
        if (since_ < kWay) return in;
        if (at_ == At::Stick) in.forward = all.forward, in.right = all.right, in.sprint = all.sprint;
        if (at_ == At::Look || (at_ == At::Button && on_ == kFire)) in.yaw = all.yaw, in.pitch = all.pitch;
        if (at_ == At::Button) {
            if (on_ == kButtons) in.weapon = std::exchange(weapon_, -1), weaponFor_ = 0;
            else in.*button(on_) = on_ != kFire || all.fire || since_ < kWay + 0.1f;
        }
        return in;
    }

private:
    enum class At : uint8_t { Stick, Look, Button };
    static constexpr float kWay = 0.18f, kTurn = 0.6f, kPress = 0.1f;  // seconds
    static constexpr int kButtons = 15, kJump = 2, kFire = 3, kBoost = 13;
    static bool GameInput::*button(int i) {
        static constexpr bool GameInput::* const all[kButtons] = {
            &GameInput::accept, &GameInput::decline, &GameInput::jump, &GameInput::fire, &GameInput::use, &GameInput::heal, &GameInput::reload, &GameInput::melee,
            &GameInput::throwItem, &GameInput::nextWeapon, &GameInput::nextAmmo, &GameInput::nextThrowable, &GameInput::gadget, &GameInput::boost, &GameInput::recover};
        return all[i];
    }
    void go(At to, int on = 0) {
        if (to == at_ && (to != At::Button || on == on_)) return void(since_ = std::min(since_, kWay + kPress));
        at_ = to, on_ = on, since_ = 0;
    }
    void choose(bool walks, bool turns) {
        if (since_ < kWay + kPress) return;
        if (at_ == At::Button) {
            // Long bursts, but in between it moves.
            if (on_ == kFire && wanted_[kFire] > 0.3f && (since_ < burst_ || (!walks && !turns))) return;
            if (on_ < kButtons) wanted_[on_] = 0;
        }
        // After a button it gets on for a while first, if there is anything to do.
        const bool rests = at_ != At::Button && (since_ >= 0.3f || (!walks && !turns));
        if (rests) {
            if (weaponFor_ > 0) return go(At::Button, kButtons);
            for (int i = 0; i < kButtons; ++i)
                if (wanted_[i] > 0) return go(At::Button, i);
        }
        if (at_ == At::Stick && turns && (since_ > kTurn || !walks)) return go(At::Look);
        if (at_ == At::Look && walks && (since_ > kTurn || !turns)) return go(At::Stick);
        if (at_ == At::Button) go(turns ? At::Look : At::Stick);
    }

    At at_ = At::Stick;
    int on_ = 0, weapon_ = -1;
    float since_ = 1, burst_ = 0, weaponFor_ = 0, wanted_[kButtons] = {};
};

}  // namespace rage::game
