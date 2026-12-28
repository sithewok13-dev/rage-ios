// What is seen of a rocket on its way, as the parts of its "fx" declaration for FX_PROJECTILE_TRAIL say: fire that goes
// with it, smoke that it leaves behind, and its light. Only for the eye: nothing here draws from the game's numbers.
#pragma once
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "engine/game/play/level_effects.h"

namespace rage::game {

// Has what such an effect needs loaded with the level.
void addFlightEffect(const GameData& game, DeclLibrary& decls, const std::string& fx, EffectLibrary& effects, ParticleLibrary& particles);

class FlightTrail {
public:
    // Of one that flies. It keeps nothing but how far it has come.
    struct Way {
        float left = 0;   // units until the next smoke
        float age = 0;
        uint32_t seed = 1;
    };
    // True if there is anything to see of `fx`; otherwise the caller has to make something up.
    bool knows(const EffectLibrary& effects, const ParticleLibrary& particles, const std::string& fx);
    bool has(const std::string& fx) const { const Kind* k = kind(fx); return k && !k->fires.empty(); }  // after `knows`
    // It went from `from` to `to`. `chance` in 0..1 is for the look alone.
    void moved(const std::string& fx, Way& way, Vec3 from, Vec3 to, float dt, float chance);
    void step(float dt);
    void draw(const std::string& fx, const Way& way, Vec3 at, Vec3 forward, float late, DynamicFrame& frame, const SunMap* sun = nullptr) const;
    void drawSmoke(Vec3 eye, float late, DynamicFrame& frame, const SunMap* sun = nullptr) const;
    void clear() { smoke_.clear(); }
    size_t smoke() const { return smoke_.size(); }
    static constexpr size_t kMostSmoke = 260;  // guess, for a phone

private:
    struct Fire {
        std::shared_ptr<const ParticleDef> def;
        Vec3 offset;
        Vec4 color;
        float spacing = 0;  // above 0: smoke, one every so many units
        float seconds = 0;
    };
    struct Kind {
        std::string name;
        std::vector<Fire> fires;
        uint32_t light = kNone;
        float lightSize = 0;
        Vec3 lightAt, lightColor;
    };
    struct Smoke {
        std::shared_ptr<const ParticleDef> def;
        Vec3 at, axis[3];
        Vec4 color;
        float age = 0, seconds = 1;
        uint32_t seed = 1;
    };
    const Kind* kind(const std::string& fx) const;

    std::deque<Kind> kinds_;
    std::deque<Smoke> smoke_;
};

}  // namespace rage::game
