// Boards with jobs that one takes by oneself (idProp_JobPosting).
#pragma once
#include <string>
#include <vector>

#include "engine/game/world/world.h"

namespace rage::game {

// What can be taken from it now, in its order. Shooting from a stand (sniperMission) is not there yet and left out.
std::vector<std::string> jobsOnBoard(World& world, const Entity& board);

}  // namespace rage::game
