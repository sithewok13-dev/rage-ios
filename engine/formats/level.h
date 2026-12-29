// How a level is put together: entities, area tree and ambient light grid.
//
// For a map called "game/wasteland1/wellspring" the archive holds
//   maps/<map>.entities                     text: every placed object, light, trigger, start point
//   maps/<map>/_combo/<name>.proc           text: a tree that splits space into numbered areas
//   maps/<map>/_combo/_area<N>.bmodel       the static world, one model per area, in world space
//   maps/<map>/_combo/sky.bmodel            sky dome
//   maps/<map>/_combo/world.bcm             world collision (plus world.tbcm for the wastelands)
//   maps/<map>.ambient                      octree of ambient light samples
//   generated/buildgame/<map>.mapresources  which archive entries the map needs,
//                                           see MapResources in resources.h
// Units are inches with z up.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "decl.h"

namespace rage {

// ---- Paths. `map` is as in mapInfo, for example "game/wasteland1/wellspring".
std::string entitiesPath(const std::string& map);
std::string procPath(const std::string& map);
std::string areaModelPath(const std::string& map, int area);
std::string skyModelPath(const std::string& map);
std::string worldCollisionPath(const std::string& map);
std::string worldCollisionStreamPath(const std::string& map);
std::string ambientPath(const std::string& map);
std::string mapResourcesPath(const std::string& map);

// ---- Entities.
struct LevelEntity {
    std::string name, className, inherit;
    std::vector<std::string> layers;  // empty: always present
    // World = position + local.x * scale[0] * axis[0] + local.y * scale[1] * axis[1] + ...
    std::array<float, 3> position{{0, 0, 0}};
    std::array<std::array<float, 3>, 3> axis{{{{1, 0, 0}}, {{0, 1, 0}}, {{0, 0, 1}}}};
    std::array<float, 3> scale{{1, 1, 1}};
    std::string renderModel;     // as written; may be empty, "*.md6" (animated) or a .lwo source name
    std::string customMaterial;  // instead of all that the model has; may be empty
    std::array<float, 3> color{{1, 1, 1}};  // of light shafts and glows
    float strength = 1;                     // of the same: how much of them is seen
    std::string clipType;        // for example CLIPMODEL_NONE
    std::string clipModel;
    std::string bindParent;      // moves with this entity
    bool hidden = false;         // starts hidden
};

struct EntityFile {
    std::vector<LevelEntity> entities;
    std::vector<std::string> initialLayers;  // from the worldspawn entity
    // True if the entity is present when the level starts.
    bool initiallyActive(const LevelEntity& e) const;
};

// Parses one entity at a time to keep memory down on the big maps. `visit`, if given, also gets
// the entity's `edit` block (null if it has none), valid only during the call. Fields there may have
// a quoted C++ type in front of the name; entityField copes with that.
bool parseEntities(std::string_view text, EntityFile& out, std::string& error,
                   const std::function<void(const LevelEntity&, const DeclNode*)>& visit = {});

// The child `name = ...` or `"type" name = ...`, and its value as text ("" if absent).
const DeclNode* entityField(const DeclNode* parent, std::string_view name);
std::string_view entityValue(const DeclNode* parent, std::string_view name);

// A sensible place to start when nothing else is asked for: an idPlayerStart that is present at the
// start of the level, if possible the one for arriving on foot from the wasteland. Null if the map
// has none. The game itself goes by the spawnSpot name in the level transition that led here.
const LevelEntity* defaultPlayerStart(const EntityFile& file);

// ---- Areas.
struct ProcNode {
    float plane[4];    // front when dot(n, p) + plane[3] > 0
    int32_t child[2];  // [0] front, [1] back; negative c means area -1 - c
};
struct ProcFile {
    int numAreas = 0;
    std::vector<ProcNode> nodes;  // root is 0; children come after their parent
    int areaAt(float x, float y, float z) const;
};
bool parseProc(std::string_view text, ProcFile& out, std::string& error);

// ---- Ambient light. Child indices are range-checked, but nodes are shared and can point backwards,
// so limit the depth when walking the tree: a damaged file could contain a loop.
struct AmbientGrid {
    static constexpr uint16_t kLeaf = 0x8000;      // the rest indexes samples
    std::vector<std::array<uint16_t, 8>> nodes;    // root is 0
    // Six colours of three bytes, for normals along +x, -x, +y, -y, +z, -z, then where it was taken: x, y, z as big-endian
    // int16. There are only a few hundred in a level. Times two, they light a loose thing as its baked twin is lit.
    std::vector<std::array<uint8_t, 24>> samples;
};
bool parseAmbient(const uint8_t* data, size_t size, AmbientGrid& out, std::string& error);

}  // namespace rage
