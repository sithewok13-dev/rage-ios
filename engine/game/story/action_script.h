// Scenes that settlers act out step by step: walk there, say this, wait, open the gate.
#pragma once
#include "engine/game/world/world.h"

namespace rage::game {

// The classes that take part in scenes. Call it for a new World before its load().
void registerSceneClasses(World& world);

}  // namespace rage::game
