// What disturbs water: shots, blasts, those who wade through it, and what the level itself lets fall into it. Every
// disturbance is a ring that runs outwards; the renderers bend the surface where the rings are.
#include "engine/game/play/water_part.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "engine/formats/bmodel.h"
#include "engine/game/play/part.h"

namespace rage::game {

WaterSheet waterSheet(const WaterModel& m) {
    WaterSheet s;
    if (m.model.surfaces.empty() || !(m.spacing > 0.5f)) return s;
    const ModelSurface& from = m.model.surfaces[0];
    s.spacing = m.spacing, s.min = {1e9f, 1e9f, 0};
    Vec3 max{-1e9f, -1e9f, 0};
    std::vector<bool> used(from.vertices.size());
    for (uint16_t i : from.indices) used[i] = true;
    for (size_t i = 0; i < used.size(); ++i) {
        const float* p = from.vertices[i].position;
        if (used[i]) s.min = {std::min(s.min.x, p[0]), std::min(s.min.y, p[1]), p[2]}, max = {std::max(max.x, p[0]), std::max(max.y, p[1]), 0};
    }
    const float wide = (max.x - s.min.x) / s.spacing, high = (max.y - s.min.y) / s.spacing;
    if (!(wide >= 0 && high >= 0 && wide * high < 1e6f && wide < 4096 && high < 4096)) return WaterSheet();
    s.columns = int(wide + 0.5f) + 1, s.rows = int(high + 0.5f) + 1;
    s.cover.assign(size_t(s.columns) * size_t(s.rows), 0);
    for (size_t i = 0; i < used.size(); ++i) {
        if (!used[i]) continue;
        const ModelVertex& v = from.vertices[i];
        const int c = int((v.position[0] - s.min.x) / s.spacing + 0.5f), r = int((v.position[1] - s.min.y) / s.spacing + 0.5f);
        if (c >= 0 && r >= 0 && c < s.columns && r < s.rows) s.cover[size_t(r) * size_t(s.columns) + size_t(c)] = v.color[3];
    }
    return s;
}

namespace {

constexpr const char* kSplash = "weapons/impacts/water_impact_base";
constexpr float kNear = 1600;       // units from the eye; farther away nobody sees a ring
constexpr size_t kMost = 24;
constexpr float kStride = 0.38f;    // seconds between two rings of somebody who wades

struct Ring {
    Vec3 at;
    float speed, life, strength, age = 0;
};

class WaterPart : public GamePart {
    const char* name() const override { return "water"; }

    void begin(Game& g) override {
        for (const Entity& e : g.world().entities()) {
            const bool dynamic = e.className == "idDynamicWaterEntity";
            if (dynamic || e.className == "idStaticWaterEntity") {
                Pool p;
                p.id = e.id;
                if (const auto it = g.assets().waters.find(lowerName(e.fields.text("renderModelInfo.model"))); it != g.assets().waters.end()) p.sheet = &it->second;
                ClipVolume v;
                if (!p.sheet && g.assets().volumes && g.assets().volumes(lowerName(e.fields.text("clipModelInfo.clipModelName")), v)) p.box = v.bounds({}, {});
                if (p.sheet || p.box.valid()) pools_.push_back(std::move(p));
            } else if (e.className == "idWaterRippleEmitter") {
                Source s;
                s.id = e.id;
                const std::string kind = e.fields.text("rippleType");
                const float height = std::fabs(float(e.fields.number("rippleAmplitude", 1)));
                s.speed = clampf(float(e.fields.number("rippleSpeed", 42)), 5, 200);
                s.life = clampf(float(e.fields.number("rippleFade1", 2)), 0.3f, 6);
                // How high a wave is says little about how steep it is. These and how often one comes are guesses.
                s.strength = clampf(0.3f + 0.03f * height, 0.3f, 0.8f);
                s.every = kind == "RIPPLETYPE_RIPPLE_DISTURBANCE" ? 0.35f : kind == "RIPPLETYPE_RIPPLE_DECAY" ? 2.5f : 1.2f;
                s.wait = g.looks(0, s.every);
                sources_.push_back(s);
            }
        }
    }

    void step(Game& g, const GameInput&) override {
        constexpr float dt = 1.0f / kTicksPerSecond;
        if (pools_.empty()) return;
        for (Ring& r : rings_) r.age += dt;
        rings_.erase(std::remove_if(rings_.begin(), rings_.end(), [](const Ring& r) { return r.age >= r.life; }), rings_.end());
        const Vec3 eye = g.playerEye();
        for (Source& s : sources_) {
            if ((s.wait -= dt) > 0) continue;
            s.wait = s.every;
            const Entity* e = g.world().get(s.id);
            if (e && e->present() && lengthSq(e->origin - eye) < kNear * kNear) ring({e->origin, s.speed, s.life, s.strength});
        }
        if ((stride_ -= dt) > 0) return;
        stride_ = kStride;
        const auto wades = [&](Vec3 feet, Vec3 velocity, bool loud) {
            Vec3 at;
            if (length(Vec3{velocity.x, velocity.y, 0}) < 40 || !surface(g, feet + Vec3{0, 0, 60}, feet - Vec3{0, 0, 2}, at)) return;
            ring({at, 55, 1.8f, 0.6f});
            g.sound("footsteps/boots/water_01", at, loud ? uint64_t(g.world().player()) : 0);
        };
        if (g.playerAlive()) wades(g.playerFeet(), g.playerVelocity(), true);
        for (const std::unique_ptr<Bandit>& b : g.bandits())
            if (!b->dead() && lengthSq(b->feet() - eye) < kNear * kNear) {
                const auto was = before_.find(b->entity());
                if (was != before_.end()) wades(b->feet(), (b->feet() - was->second) * (1 / kStride), false);
                before_[b->entity()] = b->feet();
            }
    }

    void shot(Game& g, Vec3 from, Vec3 to) override {
        Vec3 at;
        if (!surface(g, from, to, at) || lengthSq(at - g.playerEye()) > kNear * kNear) return;
        // Of a load of shot only some are seen.
        if (!rings_.empty() && rings_.back().age == 0 && g.looks(0, 1) < 0.6f) return;
        ring({at, 70, 1.8f, 1.1f});
        g.sound("projectile/impacts/bullet/liquid_01", at);
        g.splash(kSplash, at + Vec3{0, 0, 1});
    }

    void blast(Game& g, const ProjectileDef&, Vec3 at, EntityId) override {
        Vec3 on;
        if (surface(g, at + Vec3{0, 0, 120}, at - Vec3{0, 0, 120}, on) && lengthSq(on - g.playerEye()) < kNear * kNear)
            for (float speed : {160.0f, 110.0f}) ring({on, speed, 2.4f, 1.6f});
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const Vec3 eye = g.picture().eye;
        for (const Ring& r : rings_) {
            const float age = r.age + ahead / kTicksPerSecond, left = 1 - age / r.life;
            if (left > 0 && lengthSq(r.at - eye) < kNear * kNear) frame.rings.push_back({r.at.x, r.at.y, 3 + r.speed * age, r.strength * left});
        }
        // The newest are the strongest.
        if (frame.rings.size() > kMostRings) frame.rings.erase(frame.rings.begin(), frame.rings.end() - kMostRings);
    }

    // Where the way from a down to b goes through a surface.
    bool surface(Game& g, Vec3 a, Vec3 b, Vec3& at) const {
        for (const Pool& p : pools_) {
            const Entity* e = g.world().get(p.id);
            if (!e || !e->present()) continue;
            const float z = e->origin.z + (p.sheet ? p.sheet->min.z : p.box.max.z);
            if (a.z <= z || b.z > z) continue;
            at = lerp(a, b, (a.z - z) / (a.z - b.z));
            const Vec3 in = at - e->origin;
            if (p.sheet ? p.sheet->covers(in.x, in.y) : in.x > p.box.min.x && in.x < p.box.max.x && in.y > p.box.min.y && in.y < p.box.max.y) return true;
        }
        return false;
    }

    void ring(const Ring& r) {
        if (rings_.size() >= kMost) rings_.erase(rings_.begin());
        rings_.push_back(r);
    }

    struct Pool {
        EntityId id = kNoEntity;
        const WaterSheet* sheet = nullptr;
        Aabb box;
    };
    struct Source {
        EntityId id = kNoEntity;
        float speed, life, strength, every, wait;
    };
    std::vector<Pool> pools_;
    std::vector<Source> sources_;
    std::vector<Ring> rings_;
    std::map<EntityId, Vec3> before_;
    float stride_ = 0;
};

}  // namespace

std::unique_ptr<GamePart> makeWaterPart() { return std::make_unique<WaterPart>(); }

}  // namespace rage::game
