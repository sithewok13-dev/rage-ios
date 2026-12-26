#include "engine/game/world/game_level.h"

#include "engine/formats/bcm.h"
#include "engine/formats/level.h"
#include "engine/game/world/map_script.h"

namespace rage::game {

ClipSource clipsFromGame(const GameData& game) {
    return [&game](const std::string& name, ClipVolume& out) {
        std::vector<uint8_t> bytes;
        std::string error;
        BcmModel model;
        const GameData::Hit hit = game.find("cm", name);
        if (!hit || !game.read(hit, bytes, error) || !parseBcm(bytes.data(), bytes.size(), model, error)) return false;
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

std::shared_ptr<const MapScript> mapScriptOf(const GameData& game, const std::string& map) {
    std::vector<uint8_t> bytes;
    std::string none;
    if (!runsMapScript(map) || !game.readFile("maps/" + map + ".script", bytes, none)) return nullptr;
    return MapScript::parse({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
}

bool loadLevel(World& world, const GameData& game, const std::string& map, WorldOptions options, std::string& error) {
    std::vector<uint8_t> bytes;
    if (!game.readFile(entitiesPath(map), bytes, error)) return false;
    const std::shared_ptr<const MapScript> script = mapScriptOf(game, map);
    if (script) installMapScript(world, script);
    return world.load({reinterpret_cast<const char*>(bytes.data()), bytes.size()}, map, clipsFromGame(game), std::move(options), error);
}

}  // namespace rage::game
