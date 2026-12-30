// Fires that are lit while one plays, such as gates of burning gas, where the game's particles for them could not be
// loaded (see level_effects.h): a fire that bars the way and hurts must be seen.
#include <algorithm>
#include <random>
#include <set>

#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kFar = 3000;      // no flames are made beyond
constexpr size_t kMostBurn = 12;  // at once, the nearest
constexpr float kPerSecond = 34;  // puffs of each

class FirePart : public GamePart {
    const char* name() const override { return "fires"; }

    void event(Game&, const Event& e) override {
        if (e.type != Event::Type::Signal || lowerName(e.text2).rfind("fire/", 0) != 0) return;
        if (e.text == "effect on") burn_.insert(e.entity);
        else if (e.text == "effect off") burn_.erase(e.entity);
    }

    void step(Game& game, const GameInput&) override {
        if (burn_.empty()) return;
        const Vec3 eye = game.view().eye;
        std::vector<std::pair<float, const Entity*>> near;
        // Which ones burn is known either way: it is in what is saved, and that must not depend on what could be loaded.
        for (EntityId id : burn_)
            if (const Entity* e = game.world().get(id); e && e->present())
                if (const float d = lengthSq(e->origin - eye); d < kFar * kFar && !game.assets().particles.find(lowerName(e->fields.text("particleSystem")))) near.push_back({d, e});
        if (near.size() > kMostBurn) std::nth_element(near.begin(), near.begin() + kMostBurn, near.end()), near.resize(kMostBurn);
        for (const auto& [d, e] : near) {
            if (random(0, 1) > kPerSecond / kTicksPerSecond) continue;
            const std::string what = lowerName(e->fields.text("particleSystem"));
            // A vent blows about 200 units along its own z axis; the rest burn upwards.
            const bool vent = what.find("vent") != std::string::npos;
            const float size = what.find("tiny") != std::string::npos ? 0.25f : 1, life = random(0.45f, 0.8f);
            const Vec3 way = (vent ? e->axis.z : Vec3{0, 0, 1}) * (vent ? 260.f : 90.f) + Vec3{random(-1, 1), random(-1, 1), random(-1, 1)} * (vent ? 55.f : 20.f);
            game.puff(e->origin, way * size, random(38, 70) * size, {1, random(0.1f, 0.3f), 0.015f, 0.6f}, life);
            if (random(0, 1) < 0.35f) game.glow(e->origin + way * (0.3f * size), random(70, 120) * size, {1, 0.25f, 0.04f, 0.3f}, 0.2f);
        }
    }

    void state(StateIo& io) override {
        std::vector<EntityId> all(burn_.begin(), burn_.end());
        all.resize(io.count(all.size(), sizeof(EntityId)));
        for (EntityId& id : all) io.io(id);
        if (io.reading()) burn_ = io.failed() ? std::set<EntityId>() : std::set<EntityId>(all.begin(), all.end());
    }

    // Its own, so that looks change nothing about how a game goes.
    float random(float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng_); }

    std::set<EntityId> burn_;
    std::mt19937 rng_{5};
};

}  // namespace

std::unique_ptr<GamePart> makeFirePart() { return std::make_unique<FirePart>(); }

}  // namespace rage::game
