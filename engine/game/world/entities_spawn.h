// What a spawner brought in, for scripts that ask.
#pragma once
#include "engine/game/world/world.h"

namespace rage::game {

// Who the idTarget_Spawn `spawner` brought in last; kNoEntity if nobody.
EntityId lastSpawned(World& world, EntityId spawner);

// Brings the next of those that `spawner` has, but to this place and at once: a drop ship lets them out itself. How many
// the spawner may make does not count. kNoEntity if it is no idTarget_Spawn or has nobody.
EntityId spawnFrom(World& world, EntityId spawner, Vec3 origin, const Axis& axis);

// How many it has brought in.
int spawnedBy(World& world, EntityId spawner);

}  // namespace rage::game
