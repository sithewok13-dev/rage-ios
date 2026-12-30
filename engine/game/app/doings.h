// What the player does and what happens to them, a few words at a time, for the report about something that went wrong: who
// writes one seldom remembers the last half minute. Goes by what the game shows and what was pressed, so it changes nothing.
// Kept by runlog::did.
#pragma once
#include <string>
#include <vector>

#include "engine/game/play/game.h"

namespace rage::app {

class Doings {
public:
    // Once per frame that plays. After reset() the first one only looks.
    std::vector<std::string> look(const game::HudState& hud, const game::GameInput& in, Vec3 feet, float dt);
    void reset() { known_ = false; }

private:
    bool known_ = false;
    game::HudState last_;
    game::GameInput before_;
    float told_ = 0;       // the health that was told last
    Vec3 at_;              // the place that was
    float sincePlace_ = 0;
    std::string goal_;     // that was told last
    float sinceGoal_ = 0;
};

}  // namespace rage::app
