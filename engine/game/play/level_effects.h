// The effects that belong to a level: smoke, steam, dust, fires and drips where the map puts them, and "fx" declarations
// that something sets off. What of it needs materials is found and loaded with the level.
#pragma once
#include <map>
#include <memory>
#include <string>

#include "engine/formats/fx_decl.h"
#include "engine/formats/particle_decl.h"
#include "engine/game/world/decl_library.h"
#include "engine/scene/scene.h"

namespace rage::game {

struct SenseAssets;

// Reads them when they are asked for, and keeps them. Only for one thread at a time.
class EffectLibrary {
public:
    void open(std::shared_ptr<const GameData> game) { game_ = std::move(game); }
    void add(const std::string& name, FxDef def) { fx_[name] = std::make_shared<FxDef>(std::move(def)); }
    std::shared_ptr<const FxDef> fx(const std::string& name) const;  // null if there is none
    const Look* look(const std::string& name) const;                 // of an "env" declaration, or null

private:
    std::shared_ptr<const GameData> game_;
    mutable std::map<std::string, std::shared_ptr<const FxDef>> fx_;
    mutable std::map<std::string, std::unique_ptr<Look>> looks_;
};

// `entities`: the text of the level's file; `script`: all its scripts, for what they set off by name.
void findLevelEffects(const GameData& game, DeclLibrary& decls, const std::string& entities, const std::string& script, const EffectLibrary& effects, ParticleLibrary& particles, SenseAssets& senses);

// What an effect does to the picture as such: it shakes, streaks, or takes other colours for a moment. `away`: how far.
class Game;
void feelEffect(Game& game, const FxPart& part, Vec3 at);

}  // namespace rage::game
