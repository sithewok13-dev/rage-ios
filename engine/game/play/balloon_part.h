// Balloons with a bomb below them, "idSplineFollower": they come along a path and burst at its end, before the player or
// when they are shot. So far only those that harm nobody, which a script shows; the others are left alone.
#pragma once

namespace rage::game {

struct Entity;
bool driftsHarmless(const Entity& e);

}  // namespace rage::game
