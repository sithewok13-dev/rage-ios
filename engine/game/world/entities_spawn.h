// What a spawner brought in, for scripts that ask.
#pragma once
#include "engine/game/world/world.h"

namespace rage::game {

// Who the idTarget_Spawn `spawner` brought in last; kNoEntity if nobody.
EntityId lastSpawned(World& world, EntityId spawner);

// How many it has brought in.
int spawnedBy(World& world, EntityId spawner);

}  // namespace rage::game
