#include "engine/formats/environment.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <map>

#include "engine/formats/bimage.h"
#include "engine/formats/page_atlas.h"

namespace rage {
namespace {

std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = char(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

// All numbers of a statement and its block, in order.
void numbers(const DeclNode& n, std::vector<float>& out, bool first = true) {
    for (const DeclToken& t : n.tokens) {
        double v;
        if (!(first && &t == &n.tokens[0]) && t.kind != DeclToken::Kind::Symbol && parseDeclNumber(t.text, v) && std::fabs(v) < 1e30) out.push_back(float(v));
    }
    for (const DeclNode& c : n.children) numbers(c, out, false);
}

Vec3 readVec(const DeclNode* n, Vec3 v, const char* names = "xyz") {
    for (int i = 0; i < 3; ++i) {
        double d;
        if (parseDeclNumber(entityValue(n, {names + i, 1}), d) && std::fabs(d) < 1e30) v[i] = float(d);
    }
    return v;
}

// How far a light or an area reaches. Some are mirrored, which leaves a minus in the file.
Vec3 readRadius(const DeclNode* edit) {
    const Vec3 r = readVec(entityField(edit, "lightRadius"), {128, 128, 128});
    return {std::fabs(r.x), std::fabs(r.y), std::fabs(r.z)};
}

}  // namespace

bool parseLook(std::string_view text, Look& look, std::vector<std::string>& parents, std::string& error, std::string* around) {
    Decl decl;
    parents.clear();
    if (!decl.parse(std::string(text), error)) return false;
    if (const DeclNode* inherit = decl.body().child("inherit"))
        for (const DeclNode& c : inherit->children)
            for (const DeclToken& t : c.tokens)
                if (t.kind != DeclToken::Kind::Symbol) parents.emplace_back(t.text);
    const DeclNode* parms = decl.body().child("renderParms");
    if (!parms) return true;
    for (const DeclNode& p : parms->children) {
        const std::string key = lower(p.key());
        if (key == "userenvmap" && around && p.tokens.size() > 1) *around = std::string(p.value());
        std::vector<float> v;
        numbers(p, v);
        if (v.empty()) continue;
        // A single number stands for all three.
        const Vec3 all = v.size() >= 3 ? Vec3{v[0], v[1], v[2]} : Vec3{v[0], v[0], v[0]};
        Grading& g = look.grading;
        if (key == "exposure") look.exposure = clampf(v[0], 0, 8);
        else if (key == "envblendtime") look.blendTime = clampf(v[0], 0, 60);
        else if (key == "fogcolor") look.fogColor = all;
        else if (key == "fogscale") look.fogDensity = std::max(0.0f, v[0]);
        else if (key == "fogstart") look.fogStart = v[0];
        else if (key == "fogend") look.fogEnd = std::max(0.0f, v[0]);
        else if (key == "glarescale") look.glare = clampf(v[0], 0, 8);
        else if (key == "glareprescale") look.glareOfParticles = clampf(v[0], 0, 8);
        else if (key == "skyglareprescale") look.glareOfSky = clampf(v[0], 0, 8);
        else if (key == "depthoffield" && v.size() >= 4) look.depthOfField = {std::max(0.0f, v[0]), std::max(0.0f, v[1]), std::max(0.0f, v[2]), clampf(v[3], 0, 5)};
        else if (key == "depthbasedcolorgrading") look.gradedLess = clampf(v[0], 0, 8);
        else if (key == "cbshadow") g.shadow = all;
        else if (key == "cbmidtone") g.midtone = all;
        else if (key == "cbhighlight") g.highlight = all;
        else if (key == "cbdesaturate") g.desaturate = clampf(v[0], 0, 1);
        else if (key == "cbbrightness") g.brightness = clampf(v[0], 0, 8);
        else if (key == "cbcolordodge") g.dodge = all;
        else if (key == "cbcolorburn") g.burn = all;
        else if (key == "cbcolormultiply") g.multiply = all;
        else if (key == "cbcolorscreen") g.screen = all;
    }
    return true;
}

namespace {
bool loadLook(const GameData& game, const std::string& name, Look& look, std::string* around, int depth) {
    std::vector<uint8_t> bytes;
    std::string error;
    const GameData::Hit hit = depth < 8 ? game.find("env", name) : GameData::Hit();
    if (!hit || !game.read(hit, bytes, error)) return false;
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::vector<std::string> parents;
    Look own;
    if (!parseLook(text, own, parents, error)) return false;
    for (const std::string& p : parents)
        if (lower(p) != lower(name)) loadLook(game, p, look, around, depth + 1);
    return parseLook(text, look, parents, error, around);
}
}  // namespace

bool loadLook(const GameData& game, const std::string& name, Look& look, std::string* around) { return loadLook(game, name, look, around, 0); }

void LevelMood::collect(const LevelEntity& e, const DeclNode* edit) {
    if (e.className == "idWorldspawn") {
        look = std::string(entityValue(edit, "envSettings"));
        return;
    }
    const Vec3 at{e.position[0], e.position[1], e.position[2]};
    auto axis = [&](Vec3 out[3]) {
        for (size_t i = 0; i < 3; ++i) out[i] = normalize({e.axis[i][0], e.axis[i][1], e.axis[i][2]}, {i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f});
    };
    if (e.className == "idEnvArea") {
        Area a;
        a.look = std::string(entityValue(edit, "envEffectsDecl"));
        a.box.center = at, axis(a.box.axis);
        a.box.extent = readRadius(edit);
        a.layers = e.layers;
        if (!a.look.empty()) areas.push_back(std::move(a));
        return;
    }
    if (e.className != "idLight") return;
    const Vec3 color = readVec(entityField(edit, "lightColor"), {1, 1, 1}, "rgb");
    const Vec3 center = readVec(entityField(edit, "lightCenter"), {0, 0, 0});
    LightField::Lamp lamp;
    axis(lamp.axis);
    const Vec3 to = lamp.axis[0] * center.x + lamp.axis[1] * center.y + lamp.axis[2] * center.z;
    if (entityValue(edit, "lightType") == "LIGHT_PARALLEL") {
        if (hasSun || lengthSq(to) < 1e-6f || to.z <= 0) return;
        hasSun = true, toSun = normalize(to), sunColor = color;
        return;
    }
    // Others are for one object alone, or throw a picture on the world.
    const std::string_view kind = entityValue(edit, "lightClass");
    if (kind == "LIGHT_BLENDED_ONLY" && entityValue(edit, "lightType") != "LIGHT_SPOT") {
        Thrown t;
        t.material = std::string(entityValue(edit, "lightMaterial"));
        t.layers = e.layers, t.off = entityValue(edit, "startOff") == "true";
        t.color = {color.x, color.y, color.z, 1};
        double alpha;
        if (parseDeclNumber(entityValue(entityField(edit, "lightColor"), "a"), alpha) && std::fabs(alpha) < 100) t.color.w = float(alpha);
        t.light.name = e.name, t.light.center = at, t.light.extent = readRadius(edit);
        std::copy(lamp.axis, lamp.axis + 3, t.light.axis);
        if (!t.material.empty() && t.light.extent.x > 0.5f && t.light.extent.y > 0.5f && t.light.extent.z > 0.5f && isFinite(at)) thrown.push_back(std::move(t));
        return;
    }
    const bool portraits = kind == "LIGHT_PRIVATE_DYNAMIC_ONLY" || kind == "LIGHT_PRIVATE_PRIME";
    if (!kind.empty() && kind != "LIGHT_DYNAMIC_ONLY" && !portraits) return;
    lamp.center = at, lamp.source = at + to, lamp.color = color;
    lamp.radius = readRadius(edit);
    if (portraits) {
        if (entityValue(edit, "startOff") == "true" || !isFinite(at)) return;
        if (entityValue(edit, "lightType") == "LIGHT_SPOT") {
            // Its axes are those of the lamp.
            const DeclNode* spot = entityField(edit, "spotLight");
            const auto side = [&](const char* key) {
                const Vec3 v = readVec(entityField(spot, key), {0, 0, 0});
                return lamp.axis[0] * v.x + lamp.axis[1] * v.y + lamp.axis[2] * v.z;
            };
            lamp.spot = true, lamp.source = at, lamp.target = side("lightTarget"), lamp.right = side("lightRight"), lamp.up = side("lightUp");
            if (!(lengthSq(lamp.target) > 1 && lengthSq(lamp.right) > 1 && lengthSq(lamp.up) > 1)) return;
        }
        portrait.push_back(lamp), portraitLayers.push_back(e.layers);
        return;
    }
    lamps.push_back(lamp);
    lampLayers.push_back(e.layers);
}

// Four levels of the surroundings are in use, and the finest of a large picture is left out: hardly anything is that smooth.
bool loadSurroundings(const GameData& game, const std::string& name, Surroundings& out) {
    constexpr uint32_t kSize = 64;
    BImage image;
    std::vector<uint8_t> bytes, px;
    std::string error;
    GameData::Hit hit = game.find("image", normalizeImageName(name));
    if (!hit) hit = game.findFile(bimagePath(name));
    if (!hit || !game.read(hit, bytes, error) || !parseBImage(std::move(bytes), image)) return false;
    if (image.type != BImageType::Cube || image.width != image.height || !image.width || (image.width & (image.width - 1)) || image.width > 4096) return false;
    out = Surroundings();
    out.name = name;
    while (image.width >> out.first > kSize && out.first + 1 < image.levelCount) ++out.first;
    out.size = image.width >> out.first;
    if (out.size > kSize) return false;
    for (uint32_t l = out.first; l < std::min(image.levelCount, 4u) && image.width >> l; ++l) {
        for (uint32_t face = 0; face < 6; ++face) {
            const BImageLevel* from = image.find(l, face);
            const size_t wide = image.width >> l;
            if (!from || from->width != wide || from->height != wide || !decodeBImage(image, *from, px) || px.size() != wide * wide * 4) return false;
            out.rgba.insert(out.rgba.end(), px.begin(), px.end());
        }
        ++out.mips;
    }
    return out.mips > 0;
}

namespace {

// Of all that stands still. Each thread has a map of its own, and the highest of them counts.
SunMap sunMap(const Scene& s, Vec3 toSun, const Aabb& area, uint32_t size) {
    constexpr uint32_t kEach = 3 * 4096;
    struct Part {
        const Instance* instance;
        const Submesh* submesh;
        uint32_t from;
    };
    std::vector<Part> parts;
    for (const Instance& i : s.instances)
        for (const Submesh& u : s.meshes[i.mesh].submeshes) {
            const Material& mat = s.materials[u.material];
            if (u.nearDistance > 0 || mat.sky || mat.alphaMode != AlphaMode::Opaque) continue;
            for (uint32_t from = 0; from < u.indexCount; from += kEach) parts.push_back({&i, &u, from});
        }
    SunMap sun(toSun, area, size);
    if (sun.empty()) return sun;
    std::array<SunMap, kMaxWorkers> more;
    parallelFor(parts.size(), [&](size_t n, unsigned worker) {
        SunMap& to = worker ? more[worker] : sun;
        if (to.empty()) to = SunMap(toSun, area, size);
        const auto& [i, u, from] = parts[n];
        const Mesh& m = s.meshes[i->mesh];
        for (uint32_t k = from; k + 2 < u->indexCount && k < from + kEach; k += 3) {
            const uint32_t* t = &m.indices[u->firstIndex + k];
            to.add(transformPoint(i->transform, m.vertices[t[0]].position), transformPoint(i->transform, m.vertices[t[1]].position),
                   transformPoint(i->transform, m.vertices[t[2]].position));
        }
        return true;
    });
    for (const SunMap& other : more)
        if (!other.empty()) sun.add(other);
    return sun;
}

}  // namespace

void applyMood(const GameData& game, const std::string& map, const LevelMood& mood, const EntityFile& entities, const Aabb& playable, Scene& s) {
    Environment& env = s.environment;
    env.around.clear();
    std::map<std::string, uint32_t> known;
    const auto numberOf = [&](const std::string& around) {
        const auto [it, fresh] = known.try_emplace(around, kNone);
        if (Surroundings all; fresh && loadSurroundings(game, around, all)) it->second = uint32_t(env.around.size()), env.around.push_back(std::move(all));
        return it->second;
    };
    const bool reflects = std::any_of(s.materials.begin(), s.materials.end(), [](const Material& m) { return m.reflects || m.mirrors(); });
    auto look = [&](const std::string& name) {
        Look l;
        std::string around;
        if (name.empty() || !loadLook(game, name, l, &around)) loadLook(game, "default", l, &around);
        if (!reflects || around.empty()) return l;
        l.around = numberOf(around);
        return l;
    };
    for (Material& m : s.materials)
        if (m.water > 0 && !m.waterShows.empty()) m.waterAround = numberOf(m.waterShows);
    env.look = look(mood.look);
    env.areas.clear();
    for (const LevelMood::Area& a : mood.areas) {
        env.areas.push_back(a.box);
        env.areas.back().look = look(a.look), env.areas.back().layers = a.layers;
        LevelEntity e;
        e.layers = a.layers;
        env.areas.back().there = entities.initiallyActive(e);
    }

    auto field = std::make_shared<LightField>();
    std::vector<uint8_t> bytes;
    std::string error;
    AmbientGrid grid;
    if (game.readFile(ambientPath(map), bytes, error) && parseAmbient(bytes.data(), bytes.size(), grid, error)) {
        field->nodes = std::move(grid.nodes);
        for (const auto& b : grid.samples) {
            std::array<Vec3, 6> cube;
            Vec3 sides;
            for (size_t c = 0; c < 6; ++c) {
                cube[c] = Vec3{float(b[c * 3]), float(b[c * 3 + 1]), float(b[c * 3 + 2])} * (1 / 255.0f);
                if (c < 4) sides += cube[c] * 0.25f;
            }
            // Nothing is ever stored for light from below. Quite black undersides look wrong without the
            // reflections that the game has there.
            if (lengthSq(cube[5]) == 0) cube[5] = sides * 0.35f;
            field->samples.push_back(cube);
        }
    } else {
        std::array<Vec3, 6> dim;
        dim.fill({0.17f, 0.16f, 0.15f});
        field->samples.push_back(dim);
        std::array<uint16_t, 8> root;
        root.fill(LightField::kLeaf);
        field->nodes.push_back(root);
    }
    for (size_t i = 0; i < mood.lamps.size(); ++i) {
        LevelEntity e;
        e.layers = mood.lampLayers[i];
        if (entities.initiallyActive(e)) field->lamps.push_back(mood.lamps[i]);
    }
    for (size_t i = 0; i < mood.portrait.size(); ++i) {
        LevelEntity e;
        e.layers = mood.portraitLayers[i];
        if (entities.initiallyActive(e)) field->portrait.push_back(mood.portrait[i]);
    }
    // Walls do not quite meet everywhere. Under the ground nothing bright may show through there.
    if (!mood.hasSun) env.skyColor = {0, 0, 0};
    if (mood.hasSun) {
        env.sunDirection = -mood.toSun;
        env.sunColor = vmin(mood.sunColor, {1, 1, 1});
        field->sunColor = env.sunColor;
        const Vec3 size = playable.valid() ? playable.extent() * 2 : Vec3{};
        field->sun = sunMap(s, mood.toSun, playable, std::max(size.x, size.y) > 20000 ? 2048 : 1024);
    }
    bakePlaceLight(s, *field);
    s.light = std::move(field);
}

}  // namespace rage
