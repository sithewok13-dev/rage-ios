#include "engine/game/world/game_level.h"

#include "engine/formats/bcm.h"
#include "engine/formats/bmodel.h"
#include "engine/formats/level.h"
#include "engine/game/world/script_machine.h"

namespace rage::game {

ClipSource clipsFromGame(const GameData& game) {
    return [&game](const std::string& name, ClipVolume& out) {
        std::vector<uint8_t> bytes;
        std::string error;
        BcmModel model;
        const GameData::Hit hit = game.find("cm", name);
        if (!hit) {
            // Some things are only drawn: then it is the box around that.
            const GameData::Hit drawn = game.find("model", name);
            Model shown;
            if (!drawn || !game.read(drawn, bytes, error) || !parseBModel(bytes.data(), bytes.size(), shown)) return false;
            Aabb box;
            for (const ModelSurface& s : shown.surfaces)
                for (const ModelVertex& v : s.vertices) box.add(Vec3{v.position[0], v.position[1], v.position[2]});
            if (box.valid()) out.pieces.push_back({box, {}});
            return box.valid();
        }
        if (!game.read(hit, bytes, error) || !parseBcm(bytes.data(), bytes.size(), model, error)) return false;
        for (const BcmChunk& chunk : model.chunks)
            for (const BcmBrush& b : chunk.brushes) {
                ClipVolume::Convex& c = out.pieces.emplace_back();
                c.bounds = {{float(b.min[0]), float(b.min[1]), float(b.min[2])}, {float(b.max[0]), float(b.max[1]), float(b.max[2])}};
                for (size_t i = 0; i < b.numPlanes; ++i) {
                    const BcmPlane& p = chunk.planes[size_t(b.firstPlane) + i];
                    c.planes.push_back({{p.n[0], p.n[1], p.n[2]}, p.d});
                }
            }
        if (out.pieces.empty()) {
            const BcmBounds& b = model.bounds;
            out.pieces.push_back({{{b.min[0], b.min[1], b.min[2]}, {b.max[0], b.max[1], b.max[2]}}, {}});
        }
        return true;
    };
}

void loadLevelScript(World& world, const GameData& game, const std::string& map) {
    std::vector<uint8_t> bytes;
    std::string ignored;
    const std::vector<std::string> parts = levelScriptParts(map);
    if ((runsLevelScript(map) || !parts.empty()) && game.readFile("maps/" + map + ".script", bytes, ignored)) useLevelScript(world, {reinterpret_cast<const char*>(bytes.data()), bytes.size()}, parts);
}

bool loadLevel(World& world, const GameData& game, const std::string& map, WorldOptions options, std::string& error) {
    std::vector<uint8_t> bytes;
    if (!game.readFile(entitiesPath(map), bytes, error)) return false;
    loadLevelScript(world, game, map);
    return world.load({reinterpret_cast<const char*>(bytes.data()), bytes.size()}, map, clipsFromGame(game), std::move(options), error);
}

}  // namespace rage::game
