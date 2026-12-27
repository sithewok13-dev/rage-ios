// Where the buttons on the glass are, for either hand and in the size the player likes.
#pragma once
#include "engine/core/math.h"

namespace rage::app {

enum class TouchButton : int {
    Fire, Aim, Reload, Jump, Crouch, Use, Heal, Weapon, Throw, NextThrow, Ammo, Melee, Scope, Gadget, Boost, Handbrake, Recover, Accept, Decline, Count
};
constexpr int kTouchButtons = int(TouchButton::Count);

struct TouchArea {
    float width = 0, height = 0;
    float left = 0, top = 0, right = 0, bottom = 0;  // to keep clear of: the notch and the home bar
};

struct TouchLayout {
    struct Spot {
        Vec2 middle;
        float size = 0;  // across
    };
    Spot button[kTouchButtons];
    float scale = 1;    // what the size came to: large buttons get smaller where there is no room for them
    Vec2 stick;         // where the resting stick is shown
    float textFrom = 0, textTo = 0;  // between the two there is room for writing at the lower edge, 80 points high
};

// `size` 1 is the usual one. Left handed: all of it mirrored, except that nothing at the top moves.
TouchLayout layTouch(const TouchArea& area, float size, bool leftHanded, float stickRadius);
// The size of one at scale 1.
float touchSize(TouchButton b);
// Those that can be on the glass at the same time must not overlap; the others may share a place.
bool shownTogether(TouchButton a, TouchButton b);

}  // namespace rage::app
