// A made-up level to test the game in.
#pragma once
#include <algorithm>

#include "engine/game/play/game.h"
#include "tests/check.h"

namespace rig {

using namespace rage;
using namespace rage::game;

struct Box {
    Vec3 min, max;
    uint32_t contents = 3;  // solid and opaque
    uint32_t surface = 0;
};

inline BcmModel boxes(const std::vector<Box>& list) {
    static const int corners[6][4] = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};  // anticlockwise from outside
    BcmModel m;
    m.chunks.emplace_back();
    BcmChunk& c = m.chunks[0];
    for (const Box& b : list) {
        const uint16_t first = uint16_t(c.vertices.size());
        BcmMaterial material;
        material.contents = b.contents, material.surfaceFlags = b.surface;
        m.contents |= b.contents;
        c.materials.push_back(material);
        for (int i = 0; i < 8; ++i) c.vertices.push_back({i & 1 ? b.max.x : b.min.x, i & 2 ? b.max.y : b.min.y, i & 4 ? b.max.z : b.min.z});
        for (const auto& face : corners) {
            BcmPolygon p{};
            p.material = uint8_t(c.materials.size() - 1), p.numEdges = 4, p.firstEdge = uint16_t(c.edgeRefs.size());
            for (int k = 0; k < 4; ++k) {
                c.edgeRefs.push_back(uint16_t(c.edges.size()));
                c.edges.push_back({{uint16_t(first + face[k]), uint16_t(first + face[(k + 1) % 4])}});
            }
            for (int i = 0; i < 3; ++i) p.min[i] = int16_t(b.min[i]), p.max[i] = int16_t(b.max[i]);
            c.polygons.push_back(p);
        }
        for (int i = 0; i < 3; ++i) {
            c.bounds.min[i] = c.materials.size() == 1 ? b.min[i] : std::min(c.bounds.min[i], b.min[i]);
            c.bounds.max[i] = c.materials.size() == 1 ? b.max[i] : std::max(c.bounds.max[i], b.max[i]);
        }
    }
    BcmNode leaf;
    leaf.numPolygons = uint16_t(c.polygons.size());
    for (size_t i = 0; i < c.polygons.size(); ++i) c.refs.push_back(uint16_t(i));
    c.nodes.push_back(leaf);
    m.bounds = c.bounds;
    m.chunkInfo.push_back({c.bounds, 0, 0});
    return m;
}

inline std::string entity(const std::string& name, const std::string& cls, const std::string& edit, const std::string& inherit = "none") {
    return "entity {\nentityDef " + name + " {\ninherit = \"" + inherit + "\"; class = \"" + cls + "\"; expandInheritance = false; edit = {\n" + edit + "\n}\n}\n}\n";
}
inline std::string at(int x, int y, int z) {
    return "spawnPosition = { x = " + std::to_string(x) + "; y = " + std::to_string(y) + "; z = " + std::to_string(z) + "; }\n";
}
inline std::string target(const std::string& name) { return "targets = { num = 1; item[0] = \"" + name + "\"; }\n"; }
inline std::string facing(int x, int y) {
    return "spawnOrientation = { mat = { mat[0] = { x = " + std::to_string(x) + "; y = " + std::to_string(y) + "; } mat[1] = { x = " + std::to_string(-y) + "; y = " +
           std::to_string(x) + "; } } }\n";
}
inline std::string carries(const std::string& weapon) { return "startingInventory = { num = 1; item[0] = { inventoryDecl = \"" + weapon + "\"; } }\n"; }

// A floor with a wall at x = 2000. No models, animations or path data: everything must also do without.
// What would still be heard if all sounds went on and on, as some do in the data without anything there that ends them.
struct Sounding {
    struct One { std::string sound, channel; uint64_t owner; };
    std::vector<One> all;
    void hear(Game& game) {
        for (const SoundCue& c : game.takeSounds()) {
            const bool play = c.kind == SoundCue::Kind::Play;
            if (!play && c.kind != SoundCue::Kind::Stop && c.kind != SoundCue::Kind::StopLoops) continue;
            // Of nobody's, one goes through once.
            all.erase(std::remove_if(all.begin(), all.end(), [&](const One& o) {
                return o.owner == c.owner && (play ? (!c.channel.empty() && o.channel == c.channel) || o.sound == c.sound : c.kind == SoundCue::Kind::StopLoops || c.channel.empty() || o.channel == c.channel);
            }), all.end());
            if (play && c.owner && !c.sound.empty()) all.push_back({c.sound, c.channel, c.owner});
        }
    }
    int of(const std::string& sound) const {
        return int(std::count_if(all.begin(), all.end(), [&](const One& o) { return o.sound == sound; }));
    }
};

struct Rig {
    std::map<std::string, std::string> files;
    GameAssets assets;
    std::unique_ptr<Game> game;
    std::string error;
    std::vector<std::string> log;

    explicit Rig(std::vector<Box> level = {}) {
        level.push_back({{-5000, -5000, -50}, {5000, 5000, 0}});
        level.push_back({{2000, -5000, 0}, {2050, 5000, 500}});
        assets.map = "game/test";
        assets.solids.build(boxes(level));
        assets.decls = std::make_shared<DeclLibrary>([this](const std::string& type, const std::string& name, std::string& text) {
            const auto it = files.find(type + "/" + name);
            if (it == files.end()) return false;
            text = it->second;
            return true;
        });
        assets.volumes = [](const std::string& name, ClipVolume& v) {
            if (name != "test/box") return false;
            v.pieces.push_back({{{-50, -50, 0}, {50, 50, 100}}, {}});
            return true;
        };
        assets.shapes = [](const std::string& name) -> std::shared_ptr<const SolidShape> {
            return name == "test/wide" ? makeShape(boxes({{{-4, -2100, 0}, {4, 2100, 300}}})) : name == "test/hall" ? makeShape(boxes({{{-400, -400, 0}, {400, 400, 12}}, {{-400, -400, 0}, {-390, 400, 80}}, {{390, -400, 0}, {400, 400, 80}}, {{-400, -400, 0}, {400, -390, 80}}, {{-400, 390, 0}, {400, 400, 80}}})) : name == "test/leaf" ? makeShape(boxes({{{0, -4, 0}, {60, 4, 120}}})) : name == "test/ladder" ? makeShape(boxes({{{-3, -20, -100}, {3, 20, 100}, kContentsPlayerClip, kSurfaceLadder}})) : name == "test/deck" ? makeShape(boxes({{{-150, -150, -20}, {150, 150, 0}}})) : name == "test/bar" ? makeShape(boxes({{{-30, -30, 0}, {30, 30, 90}, kContentsPlayerClip}})) : name == "test/crate" ? makeShape(boxes({{{-30, -30, 0}, {30, 30, 90}}})) : nullptr;
        };
        files["entitydef/none"] = "{ edit = { } }";
        files["weapon/weapon/pistol"] =
            "{ edit = { initialAmmoDecl = \"ammo/a\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/a\"; clipSize = 6; } }"
            " firingInterval = 200; maxRange = 4000; ironSightZoom = { zoomedFOV = 60; zoomTime = 100; } } }";
        files["weapon/weapon/rifle"] =
            "{ edit = { initialAmmoDecl = \"ammo/r\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/r\"; clipSize = 30; } }"
            " firingInterval = 100; initialBurstMode = \"BURSTMODE_FULLAUTO\"; } }";
        files["weapon/weapon/club"] = "{ edit = { initialAmmoDecl = \"ammo/c\"; } }";
        files["ammo/ammo/a"] = "{ edit = { projectileDecl = \"a\"; } }";
        files["ammo/ammo/r"] = "{ edit = { projectileDecl = \"r\"; } }";
        files["ammo/ammo/c"] = "{ edit = { projectileDecl = \"c\"; } }";
        files["projectile/a"] = "{ edit = { damageDecl = \"a\"; fireSound = \"bang\"; } }";
        files["projectile/r"] = "{ edit = { damageDecl = \"r\"; } }";
        files["projectile/c"] = "{ edit = { damageDecl = \"c\"; } }";
        files["damage/a"] = "{ edit = { maxDamage = 25; } }";
        files["damage/r"] = "{ edit = { maxDamage = 9; } }";
        files["damage/c"] = "{ edit = { maxDamage = 20; isMelee = true; } }";
    }
    bool start(const std::string& entities, GameOptions o = {}) {
        assets.entities = "Version 3\n" + entity("start", "idPlayerStart", at(0, 0, 10)) + entities;
        game = std::make_unique<Game>(assets);
        o.trace = true;
        const bool ok = game->start(o, error);
        if (!ok) std::printf("%s\n", error.c_str());
        return ok;
    }
    void run(double seconds, GameInput in = {}) {
        for (int n = int(seconds * 60 + 0.5); n > 0; --n) {
            game->step(in);
            in.yaw = in.pitch = 0;
            for (std::string& l : game->takeLog()) log.push_back(std::move(l));
        }
    }
    // Turns to a point and pulls the trigger once.
    void shoot(Vec3 p) {
        const Vec3 d = p - game->playerEye();
        GameInput in;
        in.yaw = std::remainder(std::atan2(d.y, d.x) - game->yaw(), 2 * kPi);
        in.pitch = std::atan2(d.z, std::sqrt(d.x * d.x + d.y * d.y)) - game->pitch();
        run(1 / 60.0, in);
        in = {};
        in.fire = true;
        run(1 / 60.0, in);
        run(0.3);
    }
    int logged(const std::string& part) const {
        int n = 0;
        for (const std::string& l : log) n += l.find(part) != std::string::npos;
        return n;
    }
    Bandit& bandit(const std::string& name) {
        for (const auto& b : game->bandits())
            if (game->world().get(b->entity())->name == name) return *b;
        static std::unique_ptr<Bandit> none;
        CHECK(!"no such bandit");
        std::abort();
    }
};

inline GameInput forward(bool sprint = false) {
    GameInput in;
    in.forward = 1, in.sprint = sprint;
    return in;
}

}  // namespace rig
