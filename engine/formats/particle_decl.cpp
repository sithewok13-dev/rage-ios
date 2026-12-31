#include "engine/formats/particle_decl.h"

#include "engine/formats/bmodel.h"
#include "engine/formats/decl_lines.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace rage {
namespace {

using decl_lines::lower;
using decl_lines::number;
using decl_lines::readLines;
using decl_lines::Words;

void readParm(const Words& w, size_t at, const ParticleTables& tables, ParticleParm& out) {
    if (at >= w.size()) return;
    const std::string kind = lower(w[at]);
    ParticleParm p;
    if (kind == "constant") {
        p.a = number(w, at + 1), p.b = number(w, at + 2);
    } else if (kind == "minmax") {
        p.kind = ParticleParm::Kind::Range, p.a = number(w, at + 1), p.b = number(w, at + 2, p.a);
    } else if (kind.rfind("parametric", 0) == 0) {
        p.kind = kind.find("minmax") != std::string::npos ? ParticleParm::Kind::Range : ParticleParm::Kind::Ramp;
        p.a = p.b = number(w, at + 1);
        for (size_t i = at + 2; i + 1 < w.size(); ++i) {
            if (w[i] == "to") p.b = number(w, i + 1, p.a);
            if (w[i] == "variance") p.variance = number(w, i + 1);
        }
    } else if (kind.rfind("curve", 0) == 0 && at + 1 < w.size()) {
        p.kind = ParticleParm::Kind::Table;
        if (tables) p.table = tables(w[at + 1]);
        if (kind == "curve_use_variance_mod_constant") p.variance = number(w, at + 2), p.a = number(w, at + 3, 1);
        else p.a = number(w, at + 2, 1), p.b = number(w, at + 3);
    } else {
        return;
    }
    out = p;
}

void readStage(const Words& w, const ParticleTables& tables, const std::vector<ParticleStage>& before, ParticleStage& s) {
    const std::string key = lower(w[0]);
    auto parm = [&](ParticleParm& p) { readParm(w, 1, tables, p); };
    auto axis = [&](const char* name, ParticleParm (&p)[3]) {
        for (int i = 0; i < 3; ++i)
            if (key == std::string(name) + "xyz"[i]) return parm(p[i]), true;
        return false;
    };
    auto positive = [&](size_t i, float most) { return uint32_t(clampf(number(w, i, 1), 1, most)); };
    if (key == "inherit") {
        const std::string name = s.name;
        for (const ParticleStage& b : before)
            if (w.size() > 1 && b.name == w[1]) {
                s = b, s.name = name;
                break;
            }
    } else if (key == "count") s.count = uint32_t(clampf(number(w, 1), 0, 256));
    else if (key == "material" && w.size() > 1) s.material = w[1];
    else if (key == "bunching") s.bunching = clampf(number(w, 1), 0, 1);
    else if (key == "time") parm(s.life);
    else if (key == "cycles") s.cycles = uint32_t(clampf(number(w, 1), 0, 1e6f));
    else if (key == "deadtime") {
        ParticleParm p;
        parm(p), s.dead = clampf(p.at(0, 0.5f), 0, 60);
    }    else if (key == "timeoffset") s.delay = clampf(number(w, 1), 0, 30);
    else if (axis("offset", s.offset) || axis("distribsize", s.spread) || axis("speed", s.speed) || axis("acceleration", s.push) || axis("friction", s.friction)) return;
    else if (key == "worldacceleration") s.pushInWorld = number(w, 1) != 0;
    else if (key == "distributiontype" && w.size() > 1)
        s.shape = w[1].rfind("sphere", 0) == 0 ? ParticleStage::Shape::Sphere : w[1].rfind("cylinder", 0) == 0 ? ParticleStage::Shape::Cylinder : ParticleStage::Shape::Box;
    else if (key == "direction" && w.size() > 1) {
        s.aim = w[1] == "speed" ? ParticleStage::Aim::Speed : w[1] == "outward" ? ParticleStage::Aim::Outward : ParticleStage::Aim::Cone;
        if (s.aim == ParticleStage::Aim::Cone) s.cone = number(w, 2, 90);
        if (s.aim == ParticleStage::Aim::Outward) s.outward = number(w, 2);
    } else if (key == "gravity" && w.size() > 1) {
        s.gravityInWorld = w[1] == "world";
        readParm(w, s.gravityInWorld ? 2 : 1, tables, s.gravity);
    } else if (key == "orientation" && w.size() > 1) {
        using Facing = ParticleStage::Facing;
        s.facing = w[1] == "trail" ? Facing::Trail : w[1] == "aimed" ? Facing::Along : w[1] == "x" ? Facing::AcrossX : w[1] == "y" ? Facing::AcrossY : w[1] == "z" ? Facing::Flat : w[1] == "xyz" ? Facing::Tumbling : Facing::Viewer;
        if (s.facing == Facing::Trail) s.trail = clampf(number(w, 3), 0, 2);
    } else if (key == "sizex") parm(s.size);
    else if (key == "sizey") parm(s.high);
    else if (key == "aspect") parm(s.aspect);
    else if (key == "anglex") parm(s.angle), s.angled = true;
    else if (key == "angley" || key == "anglez") parm(s.tilt[key == "anglez"]), s.angled = true;
    else if (key == "staticmesh" && w.size() > 1) s.model = w[1];
    else if (key == "rotationspeedx") parm(s.turning);
    else if (key == "rotationspeedy") parm(s.rolling[0]);
    else if (key == "rotationspeedz") parm(s.rolling[1]);
    else if (key == "pivoty") s.pivot = clampf(number(w, 1), -4, 4);
    else if (key == "animationframes") s.frames = positive(1, 256);
    else if (key == "animationrows") s.rows = positive(1, 64);
    else if (key == "userndanimrow") s.anyRow = number(w, 1) != 0;
    else if (key == "animationtype" && w.size() > 1) s.play = w[1] == "cycle_rate" ? ParticleStage::Frames::Loop : ParticleStage::Frames::Once;
    else if (key == "animationrate") {
        ParticleParm p;
        parm(p), s.rate = clampf(p.at(0, 0.5f), 0, 1000);
    } else if (key == "animationstartframe") s.firstFrame = int(clampf(number(w, 1), -1, 255));
    else if (key == "rndfliptexs") s.flipS = true;
    else if (key == "rndfliptext") s.flipT = true;
    else if (key == "fadein") s.fadeIn = clampf(number(w, 1), 0, 1);
    else if (key == "softparticlealphascale") s.soft = clampf(number(w, 1), 0, 1000);
    else if (key == "minshadowval") s.inShade = clampf(number(w, 1), 0, 1);
    else if (key == "useglobalshadows") s.shaded = number(w, 1) != 0;
    else if (key == "fadeout") s.fadeOut = clampf(number(w, 1), 0, 1);
    else if (key == "fadecolor") s.hasFadeColor = true, s.fadeColor = {number(w, 1), number(w, 2), number(w, 3), number(w, 4)};
    else if (key == "colorr") parm(s.color[0]);
    else if (key == "colorg") parm(s.color[1]);
    else if (key == "colorb") parm(s.color[2]);
    else if (key == "colora") parm(s.color[3]);
    else if (key == "brightness") parm(s.brightness);
}

}  // namespace

bool parseParticle(std::string_view text, const ParticleTables& tables, ParticleDef& out, std::string& error) {
    out.stages.clear();
    int depth = 0;
    for (const Words& w : readLines(text)) {
        if (w.empty()) continue;
        const int opened = int(std::count(w.begin(), w.end(), "{")), closed = int(std::count(w.begin(), w.end(), "}"));
        if (depth == 1 && opened == 1 && closed == 0) {
            if (out.stages.size() >= 64) break;
            out.stages.emplace_back();
            if (w[0] != "{") out.stages.back().name = w[0];
        } else if (depth == 2 && !opened && !closed && !out.stages.empty()) {
            ParticleStage s = std::move(out.stages.back());
            out.stages.pop_back();
            readStage(w, tables, out.stages, s);
            out.stages.push_back(std::move(s));
        }
        depth += opened - closed;
        if (depth < 0) break;
    }
    if (depth != 0) {
        error = "brackets do not match";
        return false;
    }
    if (out.stages.empty()) error = "no stages";
    return !out.stages.empty();
}

ParticleTable parseParticleTable(std::string_view text) {
    // Either "time:value" pairs or just values. Words outside of the inner brackets are settings.
    const size_t open = text.rfind('{');
    if (open == std::string_view::npos) return nullptr;
    const std::string_view inner = text.substr(open + 1, text.find('}', open) - open - 1);
    auto points = std::make_shared<std::vector<Vec2>>();
    bool pairs = false;
    for (size_t i = 0; i < inner.size() && points->size() < 4096;) {
        const size_t to = std::min(inner.find(',', i), inner.size());
        const std::string word(inner.substr(i, to - i));
        const size_t colon = word.find(':');
        char* end = nullptr;
        Vec2 p;
        if (colon != std::string::npos) pairs = true, p.x = std::strtof(word.c_str(), nullptr), p.y = std::strtof(word.c_str() + colon + 1, &end);
        else p.x = float(points->size()), p.y = std::strtof(word.c_str(), &end);
        if (std::isfinite(p.x) && std::isfinite(p.y) && end != word.c_str()) points->push_back(p);
        i = to + 1;
    }
    if (points->empty()) return nullptr;
    if (!pairs)
        for (Vec2& p : *points) p.x /= float(std::max<size_t>(1, points->size() - 1));
    std::stable_sort(points->begin(), points->end(), [](Vec2 a, Vec2 b) { return a.x < b.x; });
    return points;
}

// Half the sides of a model that is nothing but a rectangle around its middle, across z.
void flatSides(const Model& m, float (&out)[2]) {
    if (m.surfaces.size() != 1 || m.surfaces[0].vertices.size() != 4) return;
    float most[2] = {0, 0};
    for (const ModelVertex& v : m.surfaces[0].vertices)
        for (int k = 0; k < 2; ++k) most[k] = std::max(most[k], std::fabs(v.position[k]));
    for (const ModelVertex& v : m.surfaces[0].vertices)
        if (!(std::fabs(v.position[2]) < 0.01f) || !(std::fabs(v.position[0]) > most[0] - 0.01f) || !(std::fabs(v.position[1]) > most[1] - 0.01f)) return;
    if (most[0] > 0 && most[1] > 0 && most[0] < 4096 && most[1] < 4096) out[0] = most[0], out[1] = most[1];
}

std::shared_ptr<ParticleDef> loadParticle(const GameData& game, const std::string& name) {
    std::vector<uint8_t> bytes;
    std::string error;
    auto read = [&](const char* type, const std::string& wanted) {
        const GameData::Hit hit = game.find(type, wanted);
        return hit && game.read(hit, bytes, error);
    };
    if (!read("particle", name)) return nullptr;
    const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    auto def = std::make_shared<ParticleDef>();
    def->name = name;
    auto tables = [&](const std::string& table) {
        return read("table", table) ? parseParticleTable({reinterpret_cast<const char*>(bytes.data()), bytes.size()}) : nullptr;
    };
    if (!parseParticle(text, tables, *def, error)) return nullptr;
    for (ParticleStage& s : def->stages)
        if (Model m; !s.model.empty() && read("model", s.model) && parseBModel(bytes.data(), bytes.size(), m)) flatSides(m, s.plate);
    return def;
}

void ParticleLibrary::add(const GameData& game, const std::string& name) {
    if (defs_.count(name)) return;
    if (auto def = loadParticle(game, name)) defs_[name] = std::move(def);
}

void ParticleLibrary::addTo(LoadOptions& options) const {
    std::map<std::string, bool> names;
    for (const auto& [name, def] : defs_)
        for (const ParticleStage& s : def->stages)
            if (!s.material.empty() && s.count) names[s.material] = true;
    for (const auto& [name, index] : marks_) names[name] = true;
    for (const auto& [name, used] : names) {
        LoadOptions::ExtraMesh x;
        x.mesh.name = kSpriteMeshes + name;
        for (int i = 0; i < 4; ++i) {
            Vertex v;
            v.position = {float(i & 1), float(i >> 1), 0}, v.normal = {0, 0, 1};
            v.uv = {float(i & 1), float(i >> 1)};
            x.mesh.vertices.push_back(v);
        }
        x.mesh.indices = {0, 1, 2, 2, 1, 3};
        Submesh u;
        u.indexCount = 6;
        x.mesh.submeshes.push_back(u);
        x.materials.push_back(name);
        options.extraMeshes.push_back(std::move(x));
    }
}

void ParticleLibrary::bind(const Scene& scene) {
    std::map<std::string, uint32_t> found;
    const std::string prefix = kSpriteMeshes;
    for (const Mesh& m : scene.meshes)
        if (m.name.rfind(prefix, 0) == 0 && !m.submeshes.empty()) {
            const uint32_t material = m.submeshes[0].material;
            if (scene.materials[material].albedoTexture != kNone && scene.materials[material].alphaMode == AlphaMode::Blend) found[m.name.substr(prefix.size())] = material;
        }
    auto at = [&](const std::string& name) {
        const auto it = found.find(name);
        return it == found.end() ? kNone : it->second;
    };
    for (auto& [name, def] : defs_)
        for (ParticleStage& s : def->stages) {
            s.sceneMaterial = at(s.material);
            s.additive = s.sceneMaterial != kNone && scene.materials[s.sceneMaterial].glow > 0.5f;
            s.bends = s.sceneMaterial != kNone ? scene.materials[s.sceneMaterial].bends : 0;
            const auto motion = s.sceneMaterial != kNone ? scene.materials[s.sceneMaterial].motion : nullptr;
            s.blinks = motion && motion->colored ? motion : nullptr;
            s.bendTexture = s.bends > 0 ? scene.materials[s.sceneMaterial].albedoTexture : kNone;
        }
    for (auto& [name, index] : marks_) index = at(name);
}

std::shared_ptr<const ParticleDef> ParticleLibrary::find(const std::string& name) const {
    const auto it = defs_.find(name);
    if (it == defs_.end()) return nullptr;
    const auto& stages = it->second->stages;
    return std::any_of(stages.begin(), stages.end(), [](const ParticleStage& s) { return s.sceneMaterial != kNone; }) ? it->second : nullptr;
}

uint32_t ParticleLibrary::mark(const std::string& material) const {
    const auto it = marks_.find(material);
    return it == marks_.end() ? kNone : it->second;
}

}  // namespace rage
