// Narrow stairs and steps that the floor of the characters leaves out, because these are wider than the player.
#pragma once
#include <vector>

#include "engine/ai/nav/nav_mesh.h"

namespace rage::game {

class SolidWorld;

// Looks at the edges of the floor and lets somebody of the player's size walk from one to another that is close by and
// higher or lower. What gets there joins the two.
std::vector<NavMesh::Join> findStairs(const NavMesh& nav, const SolidWorld& world);

}  // namespace rage::game
