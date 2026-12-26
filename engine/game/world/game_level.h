// Feeds World from the game's archives.
#pragma once
#include <string>

#include "engine/formats/resources.h"
#include "engine/game/world/map_script.h"
#include "engine/game/world/world.h"

namespace rage::game {

// Reads .bcm files as volumes: their convex brushes, or the bounding box of a model without any.
// The archives must outlive the source.
ClipSource clipsFromGame(const GameData& game);

// The map's own script, for the maps that run theirs; null for the others.
std::shared_ptr<const MapScript> mapScriptOf(const GameData& game, const std::string& map);

// Loads maps/<map>.entities, with its script. `map` as in "game/wasteland1/wellspring".
bool loadLevel(World& world, const GameData& game, const std::string& map, WorldOptions options, std::string& error);

}  // namespace rage::game
