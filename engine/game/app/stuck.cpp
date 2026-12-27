#include "engine/game/app/stuck.h"

#include <cmath>
#include <cstdio>

namespace rage::app {

std::string stuckLine(game::Game& game, const game::SaveInfo& backTo) {
    const Vec3 at = game.playerFeet();
    char s[160];
    std::snprintf(s, sizeof s, " at %.0f %.0f %.0f, facing %.0f", double(at.x), double(at.y), double(at.z), double(game.yaw()) * 180 / 3.14159265);
    const game::Story* story = game.story();
    std::string line = "Stuck in " + (story ? story->map() : game.assets().map) + s;
    if (!game.playerAlive()) line += ", dead";
    if (game.driving()) line += ", driving";
    if (const std::string goal = game.hud().objective; !goal.empty()) line += ", with the goal \"" + goal + "\"";
    line += ": back to where the player came into " + backTo.map;
    if (story) {
        std::snprintf(s, sizeof s, ", %.0f s of play before", story->playSeconds() - backTo.playSeconds);
        line += s;
    }
    return line;
}

bool Deaths::died(const std::string& map, double playSeconds) {
    count_ = map == map_ && std::fabs(playSeconds - at_) < kNear ? count_ + 1 : 1;
    map_ = map, at_ = playSeconds;
    if (count_ < kOften) return false;
    count_ = 0;
    return true;
}

}  // namespace rage::app
