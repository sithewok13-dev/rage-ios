// For whoever gets stuck in a level: what the log is to say about it, so that a report tells where that happens, and when
// to offer a way out without being asked.
#pragma once
#include <string>

#include "engine/game/play/game.h"

namespace rage::app {

// "Stuck in game/wasteland1/well at 10 20 30, facing 90, with the goal "...": back to where the player came into ..."
std::string stuckLine(game::Game& game, const game::SaveInfo& backTo);

// Whether somebody keeps dying at the same place: the last save may be one from which there is no way on.
class Deaths {
public:
    static constexpr int kOften = 3;
    static constexpr double kNear = 90;  // seconds of play between two that belong together; a save that is gone back to sets that clock back too
    // The player died there. True for every third time in a row.
    bool died(const std::string& map, double playSeconds);

private:
    std::string map_;
    double at_ = 0;
    int count_ = 0;
};

}  // namespace rage::app
