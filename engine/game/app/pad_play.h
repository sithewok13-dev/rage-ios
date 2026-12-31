// What the buttons of a controller do while one plays. The app reads the controller and says what goes on; this makes the
// game's input of it. For menus there is pad_keys.h, for the screens of a town PadKey.
#pragma once
#include "engine/core/math.h"
#include "engine/game/app/settings.h"
#include "engine/game/play/game.h"

namespace rage::app {

struct Pad {
    Vec2 left, right;  // the sticks; right and up are positive
    float leftTrigger = 0, rightTrigger = 0;  // 0..1
    bool a = false, b = false, x = false, y = false;
    bool leftShoulder = false, rightShoulder = false;
    bool up = false, down = false, leftward = false, rightward = false;  // of the D-pad
    bool leftStick = false, rightStick = false;  // pressed
    bool menu = false, options = false;
};

// What of the game decides about the buttons.
struct PadScene {
    bool inUse = false;    // the controller was the last that somebody used, and not the glass
    bool offer = false;    // a job, to accept or not
    bool driving = false, remote = false, seated = false, scoped = false;  // see HudState
    bool aiming = false, crouching = false;  // what stays on until it is pressed again
};

class PadPlay {
public:
    // Whatever is held now was for what was in front of the game: it counts again once it has been let go.
    void hold();

    struct Read {
        Vec2 move, look;  // the look in radians
        bool used = false;                   // somebody has it in his hands
        bool menu = false, things = false;   // to be opened
        bool arms = false;                   // the quick choice of weapons as well
        bool toggleAim = false, toggleCrouch = false;
    };
    Read read(const Pad& pad, const PadScene& scene, const Settings& settings, float dt, bool aims, game::GameInput& in);  // `aims`: he does, for the speed of the look

    // On the ground, with the defibrillator. The menu is all that there is beside it.
    Read rise(const Pad& pad, game::GameInput& in);
    // The menu's button alone, where something else has the rest.
    bool menu(const Pad& pad);

    // A stick or trigger that does not quite come back to its middle does nothing.
    static constexpr float kMoveDead = 0.12f, kLookDead = 0.10f, kTriggerDead = 0.06f, kPulled = 0.4f;

private:
    bool held_ = true;  // the letters
    bool crouch_ = true, menu_ = true, things_ = true, aim_ = true, cross_ = true, leftSide_ = true, rightSide_ = true;
    float weaponFor_ = -1;  // how long the button for the next weapon is down; below 0: it has done something else already
};

}  // namespace rage::app
