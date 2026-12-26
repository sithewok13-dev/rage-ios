// Out of a place that the walkable floor of a level knows nothing of. In open country it leads right through the walls of
// a trailer or a shed: whoever follows it from inside stands before the wall for good.
#pragma once
#include <vector>

#include "engine/ai/nav/nav_mesh.h"
#include "engine/ai/nav/world_trace.h"

namespace rage::game {

// Whether nothing solid is on the first stretch of a way on foot, as high as somebody's chest.
bool wayIsFree(const BcmModel& solid, const std::vector<Vec3>& way, float stretch = 250);

// Whether something is above that place, not far over somebody's head.
bool hasRoof(const BcmModel& solid, Vec3 at);

// Whether the nearest floor is behind a wall, or there is none near.
bool isCutOff(const BcmModel& solid, const NavMesh& nav, Vec3 at);

// From `from` to a place on the floor from where the way to `goal` is free; `out` gets the corners, `from` not among
// them. False if there is none near. Takes a few milliseconds: only for who is cut off and has no free way.
bool findWayOut(const BcmModel& solid, const NavMesh& nav, Vec3 from, Vec3 goal, std::vector<Vec3>& out);

}  // namespace rage::game
