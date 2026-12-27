// Reads "particle" declarations into engine/render/particles.h.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "engine/formats/resources.h"
#include "engine/render/particles.h"
#include "engine/scene/level_provider.h"

namespace rage {

using ParticleTable = std::shared_ptr<const std::vector<Vec2>>;
// Finds a table by name; may give null.
using ParticleTables = std::function<ParticleTable(const std::string&)>;

bool parseParticle(std::string_view text, const ParticleTables& tables, ParticleDef& out, std::string& error);
ParticleTable parseParticleTable(std::string_view text);  // null if it has no points

std::shared_ptr<ParticleDef> loadParticle(const GameData& game, const std::string& name);  // null if there is none

// Particles and marks that a level needs, and their way into its scene.
class ParticleLibrary {
public:
    void add(const GameData& game, const std::string& name);  // nothing happens if there is no such effect
    void put(const std::string& name, ParticleDef def) { defs_[name] = std::make_shared<ParticleDef>(std::move(def)); }
    void addMark(const std::string& material) { marks_[material] = kNone; }
    void addTo(LoadOptions& options) const;  // the materials, as small meshes
    void bind(const Scene& scene);           // after the level is loaded: finds them again
    std::shared_ptr<const ParticleDef> find(const std::string& name) const;  // null, also when nothing of it can be drawn
    uint32_t mark(const std::string& material) const;
    bool empty() const { return defs_.empty() && marks_.empty(); }

private:
    std::map<std::string, std::shared_ptr<ParticleDef>> defs_;
    std::map<std::string, uint32_t> marks_;
};
// How the names of those meshes begin. Their materials are made for sprites: see Material::filter.
constexpr const char* kSpriteMeshes = "sprite material ";

}  // namespace rage
