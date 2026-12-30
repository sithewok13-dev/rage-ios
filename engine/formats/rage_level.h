// Turns a level of the game into a Scene: world geometry, placed objects, sky, collision, start
// position and textures. registerFormatProviders() plugs this into the app and the preview tool.
//
// What is drawn: the _areaN models, the sky, and entities with a static model that are present when the
// level starts, plants and still water. What is not: animated characters (.md6), particles, breakables,
// flowing water, view-dependent and scrolling effects, shadows. Entities do not collide yet, only the world does.
//
// Baked surfaces come from the level's page files and are unlit, as in the game. Props are lit with the
// scene's default light, because the game's ambient light grid is not decoded.
#pragma once
#include <string>
#include <vector>

#include "engine/formats/bmodel.h"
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
    size_t missingTextures = 0;               // materials shown in a flat colour
    size_t virtualTextures = 0;               // page files in use; masked surfaces count separately
    size_t plants = 0;                        // pictures of them
    size_t squeezed = 0;                      // triangles whose texture repeats too often to be shown right
};

// `map` is for example "game/wasteland1/wellspring". Everything that never moves is merged into pieces of
// neighbouring geometry with one submesh per material. The textures of the level and of props are virtual:
// no page is read here, and options.memoryBudget decides the size of the pool for them.
// A model that has come apart, by its name in the declarations: "models/….lwo".
// Of "breakable/….break" the model that its decl names; anything else stays as it is.
std::string brokenModelOf(const GameData& game, const std::string& name);
bool loadBrokenModel(const GameData& game, const std::string& name, BrokenModel& out, std::string& error);

// The surface of an idDynamicWaterEntity, by its render model: "maps/game/…/func_dynamicwater_1".
bool loadWaterModel(const GameData& game, const std::string& name, WaterModel& out, std::string& error);

// The lights on a suit of armour are blue as long as it has a shield of energy, and red without. A material is meant that
// way if its program is regimeSuitLights and its two scales of colour differ; as ExtraMesh material, with this behind its
// name, it is red.
constexpr const char* kShieldless = " (no shield)";
bool showsShield(const GameData& game, const std::string& material);

// The largest pool for pages with that budget (LoadOptions::memoryBudget; 0: unknown). It only grows where a device has
// much to spare.
size_t mostForPages(size_t memoryBudget);
// The same where the GPU takes no compressed pictures: a page is eight times as large then, and with the usual room all that
// is near would be blurred. `used`: by meshes and pictures.
size_t mostForRawPages(size_t memoryBudget, size_t used);
bool loadRageLevel(const GameData& game, const std::string& map, const LoadOptions& options, Scene& out,
                   std::string& error, RageLevelReport* report = nullptr);

// The name of a level for people, from that of its file: "game/wasteland1/deadcity1" is "Dead City 1".
std::string levelTitle(const std::string& map);

// Maps that have world geometry, in archive order.
std::vector<std::string> rageMaps(const GameData& game);

}  // namespace rage
