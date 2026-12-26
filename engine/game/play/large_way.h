// The way of somebody large to a place where he does not fit.
#pragma once
#include <functional>

#include "engine/ai/nav/nav_mesh.h"

namespace rage::game {

// As close to `goal` as `large` goes, along the way that one of ordinary size would take there. False: not a step closer.
bool wayTowards(const NavMesh& large, const NavMesh& ordinary, Vec3 from, Vec3 goal, const NavOptions& options, NavScratch& scratch, NavPath& out);

// For one who cannot get to the goal at all: where he stands nearest to it among the places around him that `open` says are
// good, as at a window; if none is, straight towards it as far as it goes.
Vec3 nearestOpen(const NavMesh& nav, Vec3 from, Vec3 goal, const NavOptions& options, const std::function<bool(Vec3 feet)>& open);

}  // namespace rage::game
