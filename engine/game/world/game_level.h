// Feeds World from the game's archives.
#pragma once
#include <string>

#include "engine/formats/resources.h"
#include "engine/game/world/world.h"

namespace rage::game {

// Reads .bcm files as volumes: their convex brushes, or the bounding box of a model without any.
// The archives must outlive the source.
ClipSource clipsFromGame(const GameData& game);

// Has the world run the map's own script, if it is one of those in runsLevelScript(); loadLevel does it too.
void loadLevelScript(World& world, const GameData& game, const std::string& map);

// Loads maps/<map>.entities, `map` as in "game/wasteland1/wellspring".
bool loadLevel(World& world, const GameData& game, const std::string& map, WorldOptions options, std::string& error);

}  // namespace rage::game
