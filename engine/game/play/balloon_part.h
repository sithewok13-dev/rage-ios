// Balloons with a bomb below them, "idSplineFollower": they come along a path and burst at its end, before the player or
// when they are shot. A script shows some that harm nobody; those that spawn targets bring are drawn to the player.
#pragma once

namespace rage::game {

struct Entity;
bool drifts(const Entity& e);

}  // namespace rage::game
