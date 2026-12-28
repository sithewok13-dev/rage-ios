// What the machinery of a level shows of itself: laser gates, lightning, the health of somebody who matters, and the
// end of a mission that failed. The machinery is in world/entities_regime.* and world/entities_common2.*.
#include "engine/game/play/part.h"
#include "engine/game/world/entities_common2.h"
#include "engine/game/world/entities_regime.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kSeen = 6000;      // farther beams are not drawn
constexpr float kThinFrom = 250;     // units: nearer bolts look no wider than at this distance
constexpr double kCalmStays = 0.7;   // seconds that a bolt keeps its way at least, with less flashing
constexpr float kFailSeconds = 5;  // for reading what happened
constexpr float kAtLeast = 0.5f;   // of his health, for somebody to look after when a save goes on. Our guess: the data has no word on it
constexpr float kLostSeconds = 20;  // so long after a job failed the level may still start over

// A strip from a to b; the mesh reaches from 0 to 1 along x.
Mat4 strip(Vec3 a, Vec3 b, float width) {
    const Vec3 d = b - a, x = normalize(d, {1, 0, 0});
    const Vec3 y = normalize(cross(std::fabs(x.z) < 0.99f ? Vec3{0, 0, 1} : Vec3{1, 0, 0}, x)), z = cross(x, y);
    const Vec3 axes[3] = {x * length(d), y * width, z * width};
    Mat4 m;
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) m.at(r, c) = axes[c][r];
    for (int r = 0; r < 3; ++r) m.at(r, 3) = a[r];
    return m;
}

class LevelPart : public GamePart {
    const char* name() const override { return "machinery"; }

    void begin(Game& game) override {
        game.holdPlayer(false);
        for (const Entity& e : game.world().entities()) {
            if (e.className == "idLaserGate") gates_.push_back(e.id);
            if (e.className == "idElectricBoltEmitter") bolts_.push_back(e.id);
            if (e.className == "idTarget_ShowTargetHealth") tells_.push_back(e.id);
            if (e.className == "idTarget_RestartMapForMissionFailure") restarts_ = true;
        }
        feet_ = game.playerFeet();
        goesOn_ = game.world().resuming();
    }

    void step(Game& game, const GameInput&) override {
        World& w = game.world();
        if (failing_) failedFor_ += kStep;
        lostFor_ = std::max(0.f, lostFor_ - kStep);
        shade_ = shade_ < black_ ? std::min(black_, shade_ + fadeStep_) : std::max(black_, shade_ - fadeStep_);
        health_.clear();
        const bool goesOn = std::exchange(goesOn_, false);
        for (const EntityId id : tells_) {
            Entity* e = w.get(id);
            const auto* t = e && e->active ? dynamic_cast<const TargetHealthLogic*>(e->logic.get()) : nullptr;
            if (!t) continue;
            for (const EntityId who : t->tracked(w, *e)) {
                Actor& a = *w.get(who)->actor;
                // Saved with next to nothing left he would be lost again and again. Not so whoever is to be beaten.
                if (goesOn && a.health < kAtLeast * a.maxHealth && !game.hostile(who, w.player())) {
                    game.log("somebody to look after had only " + std::to_string(int(a.health)) + " health left: " + w.get(who)->name);
                    a.health = kAtLeast * a.maxHealth;
                }
                const int percent = int(std::ceil(100 * clampf(a.health / std::max(1.f, a.maxHealth), 0, 1)));
                health_ += (health_.empty() ? "" : "\n") + std::string("Health of the target: ") + std::to_string(percent) + " %";
            }
        }
        const Vec3 before = std::exchange(feet_, game.playerFeet());
        if (lengthSq(feet_ - before) > 0 && length(feet_ - before) < 60)
            for (const EntityId id : gates_) {
                const Entity& e = *w.get(id);
                const LaserGateLogic* g = e.present() ? laserGateOf(w.get(id)) : nullptr;
                if (g && g->powered() && g->crossed(e, before, feet_)) game.sound(g->passSound(), feet_ + Vec3{0, 0, 50});
            }
    }

    void event(Game& game, const Event& e) override {
        if (e.type == Event::Type::Signal && e.text == "hold player") game.holdPlayer(e.value > 0);
        if (e.type == Event::Type::Signal && e.text == "fade") {  // to black or back, by scripts
            black_ = clampf(e.value, 0, 1);
            const float seconds = float(std::atof(e.text2.c_str()));
            fadeStep_ = seconds > kStep ? kStep / std::min(seconds, 10.0f) : 1;
        }
        // A job fails first, and the level starts over some seconds later. What is saved in between would be lost for good.
        if (e.type == Event::Type::JobChanged && restarts_ && e.text2 == jobStateName(JobState::Failed)) lostFor_ = kLostSeconds;
        if (e.type != Event::Type::Signal || e.text != "mission failed" || failing_) return;
        failing_ = true, failedFor_ = 0;
        game.log("mission failed");
    }

    bool busy() override { return failing_; }
    bool failing() const override { return failing_ || lostFor_ > 0; }
    bool failed() const override { return failing_ && failedFor_ > kFailSeconds; }

    void hud(const Game&, HudState& h) override {
        h.fade = std::max(h.fade, shade_);
        if (failing_) {
            h.title = "Mission failed", h.text = "Back to where it was saved last.";
            h.fade = std::max(h.fade, clampf((failedFor_ - 2) / 2.5f, 0, 0.85f));
            return;
        }
        if (!health_.empty()) h.objective += (h.objective.empty() ? "" : "\n") + health_;
    }

    void draw(Game& game, DynamicFrame& frame, float) override {
        const EffectMeshes& m = game.assets().effects;
        if (m.streak == kNone) return;
        World& w = game.world();
        const Vec3 eye = game.view().eye;
        for (const EntityId id : gates_) {
            const Entity& e = *w.get(id);
            const LaserGateLogic* g = e.present() ? laserGateOf(w.get(id)) : nullptr;
            if (!g || !g->powered() || length(e.origin - eye) > kSeen) continue;
            // The later gates of the Authority shine blue.
            const bool blue = e.fields.text("laserGateInfo").find("blue") != std::string::npos;
            for (size_t i = 0; i < g->beams().size(); ++i) {
                const float s = g->strength(w, i);
                if (s <= 0) continue;
                const Vec3 a = e.origin + e.axis.toWorld(g->beams()[i].a), b = e.origin + e.axis.toWorld(g->beams()[i].b);
                frame.add(m.streak, strip(a, b, 7)).tint = blue ? Vec4{0.1f, 0.35f, 1, 0.75f * s} : Vec4{1, 0.06f, 0.03f, 0.75f * s};
                frame.add(m.streak, strip(a, b, 2)).tint = blue ? Vec4{0.7f, 0.85f, 1, s} : Vec4{1, 0.7f, 0.6f, s};
            }
        }
        for (const EntityId id : bolts_) {
            const Entity& e = *w.get(id);
            const BoltLogic* b = e.present() ? boltOf(w.get(id)) : nullptr;
            if (!b || !b->powered() || length(e.origin - eye) > kSeen) continue;
            // Another way every few moments, but not at even ones; the same one for all the pictures in between.
            Flash& now = flashes_[id];
            if (w.tick() >= now.until || w.tick() < now.since) {
                const double most = clampf(float(e.fields.number("maxResetTime", 250)), 1, 60000), least = clampf(float(e.fields.number("minResetTime", most / 2)), 1, float(most));
                now.seed = uint32_t(chance_()), now.since = w.tick();
                const double stays = (least + (most - least) * double(now.seed % 1001) / 1000) / 1000;
                now.until = now.since + std::max<uint64_t>(1, ticksFor(game.lessFlashing() ? std::max(stays, kCalmStays) : stays));
            }
            for (size_t i = 0; i < e.targets.size() && i < 12; ++i)
                if (const Entity* t = w.find(e.targets[i])) bolt(frame, m.streak, e.origin, t->origin, now.seed + uint32_t(i) * 31, eye);
        }
    }

    // Right before the eye a bolt would be a white bar across the picture, and flash as it jumps.
    static void bolt(DynamicFrame& frame, uint32_t mesh, Vec3 a, Vec3 b, uint32_t seed, Vec3 eye) {
        std::minstd_rand rng(seed + 1);
        const float wide = length(b - a) * 0.07f;
        const auto off = [&] { return (float(rng() % 2001) / 1000 - 1) * wide; };
        Vec3 from = a;
        constexpr int kParts = 7;
        for (int i = 1; i <= kParts; ++i) {
            const Vec3 to = i == kParts ? b : lerp(a, b, float(i) / kParts) + Vec3{off(), off(), off()};
            const Vec3 way = to - from;
            const float at = clampf(dot(eye - from, way) / std::max(dot(way, way), 1e-6f), 0, 1);
            const float thin = std::min(1.0f, length(from + way * at - eye) / kThinFrom);
            frame.add(mesh, strip(from, to, 5 * thin)).tint = {0.35f, 0.55f, 1, 0.8f};
            frame.add(mesh, strip(from, to, 1.5f * thin)).tint = {0.9f, 0.95f, 1, 1};
            from = to;
        }
    }

    struct Flash {
        uint64_t since = 0, until = 0;
        uint32_t seed = 0;
    };
    std::vector<EntityId> gates_, bolts_, tells_;
    std::map<EntityId, Flash> flashes_;
    std::minstd_rand chance_;  // for the picture only
    Vec3 feet_;
    std::string health_;
    bool failing_ = false, restarts_ = false, goesOn_ = false;
    float failedFor_ = 0, lostFor_ = 0;
    float shade_ = 0, black_ = 0, fadeStep_ = 1;
};

}  // namespace

std::unique_ptr<GamePart> makeLevelPart() { return std::make_unique<LevelPart>(); }

}  // namespace rage::game
