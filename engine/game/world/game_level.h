// Feeds World from the game's archives.
#pragma once
#include <functional>
#include <string>

#include "engine/formats/resources.h"
#include "engine/game/world/world.h"

namespace rage::game {

// Reads .bcm files as volumes: their convex brushes, or the bounding box of a model without any.
// The archives must outlive the source.
ClipSource clipsFromGame(const GameData& game);

// The text of a script file with that of the files it includes in their places; `read` gives one by its path.
std::string withIncludes(const std::string& file, const std::function<bool(const std::string&, std::string&)>& read);
// The map's own one, whole.
std::string levelScript(const GameData& game, const std::string& map);

// Has the world run the map's own script, if it is one of those in runsLevelScript(); loadLevel does it too.
void loadLevelScript(World& world, const GameData& game, const std::string& map);

// Loads maps/<map>.entities, `map` as in "game/wasteland1/wellspring".
bool loadLevel(World& world, const GameData& game, const std::string& map, WorldOptions options, std::string& error);

}  // namespace rage::game
