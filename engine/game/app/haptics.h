// What the hand should feel, from what the display shows: shots, hits, harm and bumps. The platform turns each into a
// tap of the phone or of the controller.
#pragma once
#include <vector>

#include "engine/game/play/game.h"

namespace rage::app {

struct Haptic {
    enum class Kind : uint8_t { Shot, Hit, Kill, Hurt, Died, Loaded, Crash, Boost, Notice };
    Kind kind;
    float strength = 1;  // 0..1
    game::WeaponDef::Rumble rumble{};  // Shot: what the gun does to a controller; all 0: nothing is known of it
    bool dull = false;               // the same for a phone, which has one motor: a thump, no click
};

class Haptics {
public:
    // Once per frame that plays. After reset() the first one only looks.
    std::vector<Haptic> update(const game::HudState& hud, float dt);
    void reset() { known_ = false; }

private:
    bool known_ = false, boosting_ = false;
    game::HudState last_;
    float sinceShot_ = 1, sinceCrash_ = 1;
    float speed_ = 0;  // of the last tenth of a second
};

}  // namespace rage::app
