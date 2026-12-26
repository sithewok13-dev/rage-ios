// Boards with jobs that one takes by oneself (idProp_JobPosting).
#pragma once
#include <string>
#include <vector>

#include "engine/game/world/world.h"

namespace rage::game {

// What can be taken from it now, in its order.
std::vector<std::string> jobsOnBoard(World& world, const Entity& board);

}  // namespace rage::game
