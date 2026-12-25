// Turns a level of the game into a Scene: world geometry, placed objects, sky, collision, start
// position and textures. registerFormatProviders() plugs this into the app and the preview tool.
//
// What is drawn: the _areaN models, the sky, and entities with a static model that are present when the
// level starts. What is not: animated characters (.md6), particles, breakables, foliage, water,
// view-dependent and scrolling effects, shadows. Entities do not collide yet, only the world does.
//
// Baked surfaces come from the level's page files and are unlit, as in the game. Props are lit with the
// scene's default light, because the game's ambient light grid is not decoded.
#pragma once
#include <string>
#include <vector>

#include "engine/formats/resources.h"
#include "engine/scene/level_provider.h"

namespace rage {

constexpr float kRageUnitsPerMeter = 39.37f;  // inches
// Collision contents that stop the player. 0x1 is solid; 0x8 and 0x100 are clip surfaces that some
// levels need for their floors. The other bits are not understood.
constexpr uint32_t kPlayerContents = 0x109;

struct RageLevelReport {
    size_t areas = 0, missingAreas = 0;       // area models
    size_t entities = 0, missingModels = 0;   // placed; without a readable static model
    size_t missingTextures = 0;               // materials shown in a flat colour, and unreadable pages
    size_t pages = 0, finestPages = 0;        // virtual texture pages used, and those at full detail
};

// `map` is for example "game/wasteland1/wellspring". With options.memoryBudget set, texture detail is
// reduced to fit, first far from the start position. The budget counts textures at the size they have when
// expanded to RGBA8, since GPUs without BC formats need that.
bool loadRageLevel(const GameData& game, const std::string& map, const LoadOptions& options, Scene& out,
                   std::string& error, RageLevelReport* report = nullptr);

// Maps that have world geometry, in archive order.
std::vector<std::string> rageMaps(const GameData& game);

}  // namespace rage
