// Where the buttons on the glass are, for either hand and in the size the player likes.
#pragma once
#include <array>

#include "engine/core/math.h"
#include "engine/game/play/game.h"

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
    TouchArea area;
    bool leftHanded = false;
    float stickRadius = 0;
};

// `size` 1 is the usual one. Left handed: all of it mirrored, except that nothing at the top moves.
TouchLayout layTouch(const TouchArea& area, float size, bool leftHanded, float stickRadius);
// The size of one at scale 1.
float touchSize(TouchButton b);
// Those that can be on the glass at the same time must not overlap; the others may share a place.
bool shownTogether(TouchButton a, TouchButton b);

// Which of them are on the glass now.
using TouchShown = std::array<bool, kTouchButtons>;
TouchShown touchShown(const game::HudState& hud);
// The one that a finger at `p` means, or -1. Small ones count for as much as a fingertip covers, and where two of those
// places meet the nearer button has it.
int touchAt(const TouchLayout& layout, const TouchShown& shown, Vec2 p);

// Where a text that reaches from `top` to `bottom` can be read: as wanted if no button lies over it, else moved towards
// the stick, and narrower if that is not enough.
struct TextPlace {
    float x = 0, width = 0;
};
TextPlace besideButtons(const TouchLayout& layout, const TouchShown& shown, TextPlace wanted, float top, float bottom);

// The health and what is loaded at the lower edge, side by side round `middle`, but between `from` and `to`. Where that is
// too little both get narrower. No limits if `to` is not above `from`.
struct LowerPlaces {
    TextPlace bar, ammo;
};
LowerPlaces lowerPlaces(float from, float to, float middle);

// One thumb can hold only one button. Who goes from aiming, crouching or the boost straight on to the trigger goes on
// with that for as long as he fires. Who starts to run instead has let go. `now` in seconds.
class TouchHolds {
public:
    void down(TouchButton b, double now);
    void up(TouchButton b, double now);
    void stick(bool atEnd);  // pushed all the way forward; each frame
    bool goesOn(TouchButton b, double now) const;
    void clear() { *this = {}; }

private:
    static int slot(TouchButton b);
    struct Hold {
        double left = -1e9;  // when the finger went off it
        bool kept = false;
    };
    Hold holds_[3];
    bool atEnd_ = false;
};

}  // namespace rage::app
