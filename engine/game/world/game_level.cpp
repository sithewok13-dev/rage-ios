#include "engine/game/world/game_level.h"

#include <filesystem>
#include <set>

#include "engine/formats/bcm.h"
#include "engine/formats/bmodel.h"
#include "engine/formats/level.h"
#include "engine/formats/rage_level.h"
#include "engine/game/world/legend.h"
#include "engine/game/world/script_machine.h"

namespace rage::game {

ClipSource clipsFromGame(const GameData& game) {
    return [&game](const std::string& name, ClipVolume& out) {
        std::vector<uint8_t> bytes;
        std::string error;
        BcmModel model;
        // Of what is made to come apart it is the box around its pieces.
        if (constexpr std::string_view kBroken = ".break"; name.size() > kBroken.size() && name.compare(name.size() - kBroken.size(), kBroken.size(), kBroken) == 0) {
            BrokenModel whole;
            if (!loadBrokenModel(game, brokenModelOf(game, name), whole, error)) return false;
            Aabb box;
            for (const BrokenModel::Piece& p : whole.pieces)
                for (size_t i = 0; i + 2 < p.corners.size(); i += 3) {
                    const float *m = p.placement, x = p.corners[i], y = p.corners[i + 1], z = p.corners[i + 2];
                    box.add(Vec3{m[0] * x + m[1] * y + m[2] * z + m[3], m[4] * x + m[5] * y + m[6] * z + m[7], m[8] * x + m[9] * y + m[10] * z + m[11]});
                }
            if (box.valid()) out.pieces.push_back({box, {}});
            return box.valid();
        }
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

std::string withIncludes(const std::string& file, const std::function<bool(const std::string&, std::string&)>& read) {
    constexpr size_t kMost = 64, kLargest = 4 << 20;
    std::set<std::string> seen;
    std::string out;
    // Each file once; one that is missing is left out.
    const std::function<void(const std::string&)> add = [&](const std::string& name) {
        std::string text;
        if (seen.size() >= kMost || !seen.insert(name).second || !read(name, text) || out.size() + text.size() > kLargest) return;
        for (size_t at = 0; at < text.size();) {
            const size_t end = std::min(text.find('\n', at), text.size());
            const std::string line = text.substr(at, end - at);
            at = end + 1;
            const size_t from = line.find_first_not_of(" \t"), open = line.find('"'), close = open == std::string::npos ? open : line.find('"', open + 1);
            if (from == std::string::npos || line.compare(from, 8, "#include") != 0 || close == std::string::npos) {
                out += line, out += '\n';
                continue;
            }
            const std::filesystem::path to = (std::filesystem::path(name).parent_path() / line.substr(open + 1, close - open - 1)).lexically_normal();
            if (!to.is_absolute() && to.begin() != to.end() && *to.begin() != "..") add(lowerName(to.generic_string()));
        }
    };
    add(file);
    return out;
}

std::string levelScript(const GameData& game, const std::string& map) {
    return withIncludes("maps/" + map + ".script", [&](const std::string& file, std::string& into) {
        std::vector<uint8_t> bytes;
        std::string ignored;
        if (!game.readFile(file, bytes, ignored)) return false;
        into.assign(bytes.begin(), bytes.end());
        return true;
    });
}

void loadLevelScript(World& world, const GameData& game, const std::string& map) {
    const std::vector<std::string> parts = levelScriptParts(map);
    if (!runsLevelScript(map) && parts.empty()) return;
    if (const std::string text = levelScript(game, map); !text.empty()) useLevelScript(world, text, parts, isLegendMap(map));
}

bool loadLevel(World& world, const GameData& game, const std::string& map, WorldOptions options, std::string& error) {
    std::vector<uint8_t> bytes;
    if (!game.readFile(entitiesPath(map), bytes, error)) return false;
    loadLevelScript(world, game, map);
    return world.load({reinterpret_cast<const char*>(bytes.data()), bytes.size()}, map, clipsFromGame(game), std::move(options), error);
}

}  // namespace rage::game
