// The effects that belong to a level: smoke, steam, dust, fires and drips where the map puts them, and "fx" declarations
// that something sets off. What of it needs materials is found and loaded with the level.
#pragma once
#include <map>
#include <memory>
#include <set>
#include <string>

#include "engine/formats/fx_decl.h"
#include "engine/formats/particle_decl.h"
#include "engine/game/world/decl_library.h"
#include "engine/scene/scene.h"

namespace rage::game {

struct SenseAssets;

// What a light does to the lens. Sizes are shares of the width and height of the picture.
struct FlareDef {
    struct Part {
        std::string material;
        float width = 0, height = 0;
        float along = 0;                    // 0 at the light, 1 in the middle of the picture (guess), more: beyond
        float leastX = 1, leastY = 1, viewX = 1, viewY = 1;  // guess: how much smaller away from the middle, and the least
        Vec3 color{0, 0, 0};
    };
    std::vector<Part> parts;
    float brightness = 1;
    bool sun = false;
    float facingFrom = 0, facingTo = 0;     // for those seen from ahead only: cosines (guess)
};
bool readFlare(const Field& decl, FlareDef& out);

// Reads them when they are asked for, and keeps them. Only for one thread at a time.
class EffectLibrary {
public:
    void open(std::shared_ptr<const GameData> game) { game_ = std::move(game); }
    void add(const std::string& name, FxDef def) { fx_[name] = std::make_shared<FxDef>(std::move(def)); }
    std::shared_ptr<const FxDef> fx(const std::string& name) const;  // null if there is none
    const Look* look(const std::string& name) const;                 // of an "env" declaration, or null
    ParticleTable table(const std::string& name) const;              // or null
    const FlareDef* flare(const std::string& name) const { const auto it = flares_.find(name); return it != flares_.end() ? &it->second : nullptr; }
    // Models of theirs that are wanted, by lower case name.
    std::set<std::string> models;
    void addFlare(const std::string& name, FlareDef def) { flares_[name] = std::move(def); }

private:
    std::shared_ptr<const GameData> game_;
    mutable std::map<std::string, std::shared_ptr<const FxDef>> fx_;
    mutable std::map<std::string, std::unique_ptr<Look>> looks_;
    std::map<std::string, FlareDef> flares_;
};

// `entities`: the text of the level's file; `script`: all its scripts, for what they set off by name.
void findLevelEffects(const GameData& game, DeclLibrary& decls, const std::string& entities, const std::string& script, EffectLibrary& effects, ParticleLibrary& particles, SenseAssets& senses);
// What of a projectile's fx is seen where it goes off, on this kind of surface ("STONE").
bool explodesWith(const FxDef& fx, const FxPart& part, const std::string& surface);
// What one fx needs that begins as a whole, and what one of a projectile needs where that goes off.
void addExplosion(const GameData& game, const std::string& fx, EffectLibrary& effects, ParticleLibrary& particles);
void addBlast(const GameData& game, const std::string& fx, EffectLibrary& effects, ParticleLibrary& particles, SenseAssets& senses);

// What an effect does to the picture as such: it shakes, streaks, or takes other colours for a moment. `away`: how far.
class Game;
void feelEffect(Game& game, const FxPart& part, Vec3 at);

}  // namespace rage::game
