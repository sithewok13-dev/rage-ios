// The flares of lamps and of the sun: pictures on the lens, on the line from the light through the middle of the view.
#include <algorithm>
#include <cmath>

#include "engine/game/play/part.h"
#include "engine/render/look.h"

namespace rage::game {
namespace {

constexpr size_t kMost = 5;            // at once, those closest to the middle
constexpr float kMostCovered = 0.7f;   // of the picture by all of them; what is left out is said nowhere (guess, for phones)
constexpr float kLargest = 0.45f;      // of the picture by one of its parts
constexpr float kFarthest = 10000;     // where nothing else is said; also what most things of the levels have
constexpr float kWakes = 0.12f;        // seconds until one is there once it is in sight
constexpr float kSunAway = 12000;      // nothing farther hides it: the sky begins somewhere there
constexpr int kSightsPerStep = 3;
constexpr uint8_t kSightEvery = 4;    // steps between two looks at the same one; it takes twice as long to come or go
constexpr uint32_t kHides = kSightContents | kContentsShotClip;  // some rocks are marked as nothing but what stops bullets
constexpr float kFlesh = 7, kTrunk = 0.7f;  // units around each joint; share of the radius of somebody without
// Guess: the lamp of a projector sits in a housing whose solid is shut all around. From the side where the rest of the effect is
// it shows all the same; so far around it, in its sizes, nothing hides it then.
constexpr float kHoused = 2.5f;
constexpr float kSeenAs = 1280.0f / 720;  // the parts are given for a picture of this shape

struct Lamp {
    EntityId id = kNoEntity;
    const FlareDef* def = nullptr;
    ParticleTable flicker;
    float pace = 1, clear = 8, fadeFrom = 0, fadeTo = 0, range = kFarthest;
    Vec4 color{1, 1, 1, 1};
    bool sun = false;  // in a direction, not at a place
    bool seen = false;
    uint8_t since = kSightEvery;  // steps since it was looked for
    float shown = 0;  // 0..1
    const FxPart* effect = nullptr;  // of what it is a part, and then
    Vec3 at{0, 0, 0};                // where, and how much of it is there
    float share = 1;
};

class FlarePart : public GamePart {
    const char* name() const override { return "flares"; }

    void begin(Game& g) override {
        Vec3 toSun{0, 0, 0};
        for (const Entity& e : g.world().entities())
            if (e.className == "idLight" && e.fields.text("lightType") == "LIGHT_PARALLEL" && !(toSun.z > 0)) toSun = e.axis.toWorld(e.fields.vector("lightCenter"));
        if (toSun.z > 0) toSun_ = normalize(toSun);
        for (const Entity& e : g.world().entities()) {
            if (e.className != "idLensFlare") continue;
            Lamp l;
            l.id = e.id, l.def = g.assets().effectDecls.flare(lowerName(e.fields.text("declFlare")));
            if (!l.def) continue;
            if (const std::string t = lowerName(e.fields.text("colorModulateTbl")); !t.empty()) l.flicker = g.assets().effectDecls.table(t);
            l.pace = clampf(float(e.fields.number("modulateTimeScale", 1)), 0.01f, 100);
            // What stands around the light itself does not hide it.
            l.clear = clampf(float(e.fields.number("quadSize", 8)), 8, 64);
            l.fadeFrom = float(e.fields.number("fadeStart")), l.fadeTo = float(e.fields.number("fadeEnd"));
            if (const float r = float(e.fields.number("maxVisibleRange")); r > 0) l.range = r;
            if (const Field* c = e.fields.find("renderModelInfo.color")) l.color = {clampf(float(c->number("r", 1)), 0, 4), clampf(float(c->number("g", 1)), 0, 4), clampf(float(c->number("b", 1)), 0, 4), clampf(float(c->number("a", 1)), 0, 1)};
            // The sun outside was left where it came from, in all levels at the same place. Where it is indeed, its light says.
            const Vec3 at = e.origin - Vec3{-80, -400, e.origin.z};
            l.sun = toSun_.z > 0 && l.def->sun && lengthSq(at) < 1 && !e.fields.find("spawnOrientation");
            lamps_.push_back(std::move(l));
        }
    }

    // Those of effects come and go. Their numbers mean the same as those of the lamps.
    void follow(Game& g) {
        for (Lamp& l : lamps_)
            if (l.effect) l.share = 0;
        for (const Game::EffectFlare& f : g.effectFlares) {
            auto l = std::find_if(lamps_.begin(), lamps_.end(), [&](const Lamp& o) { return o.id == f.id && o.effect == f.part; });
            if (l == lamps_.end()) {
                Lamp n;
                n.id = f.id, n.effect = f.part, n.def = g.assets().effectDecls.flare(f.part->flare);
                if (!n.def) continue;
                n.clear = clampf(f.part->size, 8, 64), n.fadeFrom = f.part->flareFrom, n.fadeTo = f.part->flareTo;
                const Vec4 c = f.part->color;
                n.color = {clampf(c.x, 0, 4), clampf(c.y, 0, 4), clampf(c.z, 0, 4), clampf(c.w, 0, 1)};
                l = lamps_.insert(lamps_.end(), std::move(n));
            }
            l->at = f.at, l->share = f.share;
        }
        lamps_.erase(std::remove_if(lamps_.begin(), lamps_.end(), [](const Lamp& l) { return l.effect && !(l.share > 0); }), lamps_.end());
    }

    void step(Game& g, const GameInput&) override {
        follow(g);
        if (lamps_.empty()) return;
        constexpr float dt = 1.0f / kTicksPerSecond;
        const GameView v = g.view();
        const Vec3 eye = v.eye;  // in a film that is not where the player stands
        const Vec3 ahead = forwardFromAngles(v.yaw, v.pitch);
        // Each of them once: where there is only one, it was looked for three times along the same line.
        const int all = int(std::min<size_t>(lamps_.size(), 48));
        for (int tried = 0, i = 0; tried < kSightsPerStep && i < all; ++i) {
            Lamp& l = lamps_[next_ = (next_ + 1) % lamps_.size()];
            if (l.since < kSightEvery) continue;
            const Entity* e = g.world().get(l.id);
            l.seen = false;
            if (!e || !e->present()) continue;
            const Vec3 d = to(l, *e, eye);
            const float away = length(d);
            if ((!l.sun && away > reach(l)) || away < 1 || dot(d, ahead) < 0.3f * away) continue;
            TraceHit hit;
            const float clear = l.clear * (l.effect && dot(e->origin - l.at, d) < -0.1f * length(e->origin - l.at) * away ? kHoused : 1);
            l.seen = away < clear * 1.5f || !g.solids().trace(eye, eye + d * (1 - clear / away), kHides, hit);
            l.seen = l.seen && !somebodyBefore(g, eye, d);
            ++tried, l.since = 0;
        }
        for (Lamp& l : lamps_) l.since = uint8_t(std::min<int>(l.since + 1, kSightEvery)), l.shown = clampf(l.shown + (l.seen ? dt : -dt) / kWakes, 0, 1);
        time_ += double(dt);
    }

    // Whoever stands between: a lamp does not shine through the one who is talking. The body of a settler is where his joints
    // are, which may be far from where he counts as standing.
    static bool somebodyBefore(Game& g, Vec3 eye, Vec3 d) {
        const float whole = std::max(1.0f, lengthSq(d)), flat = d.x * d.x + d.y * d.y;
        for (const LevelSolids::Body& b : g.solids().bodies) {
            if (b.entity == kNoEntity || b.entity == g.world().player()) continue;
            Person* const p = g.people() ? g.people()->find(b.entity) : nullptr;
            const std::vector<JointMatrix>* const joints = p && p->palette() ? &p->joints() : nullptr;
            if (joints && !joints->empty()) {
                const Vec3 local = rotate(axisAngle({0, 0, 1}, -p->yaw()), d), from = rotate(axisAngle({0, 0, 1}, -p->yaw()), eye - p->feet());
                for (const JointMatrix& m : *joints) {
                    const Vec3 at = Vec3{m.m[3], m.m[7], m.m[11]} - from;
                    const float along = dot(at, local) / whole;
                    if (along > 0 && along < 1 && lengthSq(at - local * along) < kFlesh * kFlesh) return true;
                }
                continue;
            }
            const Vec3 o = b.feet - eye;
            const float along = flat > 1 ? (o.x * d.x + o.y * d.y) / flat : 0, z = d.z * along - o.z, wide = kTrunk * b.radius;
            const float x = o.x - d.x * along, y = o.y - d.y * along;
            if (along > 0 && along < 1 && x * x + y * y < wide * wide && z > 0 && z < b.height) return true;
        }
        return false;
    }

    Vec3 to(const Lamp& l, const Entity& e, Vec3 eye) const { return l.sun ? toSun_ * kSunAway : (l.effect ? l.at : e.origin) - eye; }
    static float reach(const Lamp& l) { return l.fadeTo > l.fadeFrom ? l.fadeTo : l.range; }

    static float at(const ParticleTable& table, float u) {
        const std::vector<Vec2>& p = *table;
        if (p.size() < 2) return p.empty() ? 1 : p[0].y;
        // Tables without times count from 0 and are spread over one second.
        const float x = p.front().x + (u - std::floor(u)) * (p.back().x - p.front().x);
        size_t i = 1;
        while (i + 1 < p.size() && p[i].x < x) ++i;
        const float wide = p[i].x - p[i - 1].x;
        return p[i - 1].y + (p[i].y - p[i - 1].y) * (wide > 0 ? clampf((x - p[i - 1].x) / wide, 0, 1) : 1);
    }

    float flickerNow(const Lamp& l, bool calm) const {
        const auto when = [&](double t) { return clampf(at(l.flicker, float(std::fmod(t / double(l.pace), 1))), 0, 2); };
        if (!calm) return when(time_);
        float mean = 0;
        for (int k = 0; k < kCalmLooks; ++k) mean += when(double(calmLook(float(std::fmod(time_, 3600.0)) + 1, k))) / kCalmLooks;
        return mean + (when(time_) - mean) * kChosenSwing;
    }

    void draw(Game& g, DynamicFrame& frame, float) override {
        const GameView v = g.picture();
        const Vec3 ahead = forwardFromAngles(v.yaw, v.pitch), side = rightFromYaw(v.yaw), up = cross(side, ahead);
        const float high = std::tan(v.fovY * 0.5f);
        struct Shown {
            const Lamp* lamp;
            float x, y, off, strength;  // -1..1 up and down; off: from the middle, 1 at the edge
        };
        std::vector<Shown> shown;
        for (const Lamp& l : lamps_) {
            const Entity* e = l.shown > 0 ? g.world().get(l.id) : nullptr;
            if (!e || !e->present()) continue;
            const Vec3 d = to(l, *e, v.eye);
            const float depth = dot(d, ahead), away = length(d);
            if (depth < 1) continue;
            Shown s{&l, dot(d, side) / (depth * high), dot(d, up) / (depth * high), 0, l.shown * l.share * l.def->brightness * l.color.w};
            s.off = std::max(std::fabs(s.x) / kSeenAs, std::fabs(s.y));
            if (s.off > 1.25f) continue;
            s.strength *= clampf((1.25f - s.off) * 4, 0, 1);
            if (l.fadeTo > l.fadeFrom) s.strength *= clampf((l.fadeTo - away) / (l.fadeTo - l.fadeFrom), 0, 1);
            else if (!l.sun) s.strength *= clampf((1 - away / l.range) * 5, 0, 1);
            if (l.def->facingTo > l.def->facingFrom) s.strength *= clampf((-dot(e->axis.x, d) / std::max(1.0f, away) - l.def->facingFrom) / (l.def->facingTo - l.def->facingFrom), 0, 1);
            if (l.flicker) s.strength *= flickerNow(l, g.lessFlashing());
            if (s.strength > 0.02f) shown.push_back(s);
        }
        std::sort(shown.begin(), shown.end(), [](const Shown& a, const Shown& b) { return a.off < b.off; });
        if (shown.size() > kMost) shown.resize(kMost);
        // On a plane before the eyes, behind which nothing of it is lost; far enough not to be cut off.
        const float far = 0.08f * g.assets().unitsPerMeter;
        float covered = 0;
        for (const Shown& s : shown)
            for (const FlareDef::Part& p : s.lamp->def->parts) {
                const uint32_t material = g.assets().particles.mark(p.material);
                if (material == kNone) continue;
                const float w = p.width * std::max(p.leastX, 1 - p.viewX * s.off), h = p.height * std::max(p.leastY, 1 - p.viewY * s.off), covers = w * h;
                if (!(w > 0.001f) || !(h > 0.001f) || covers > kLargest || covered + covers > kMostCovered) continue;
                covered += covers;
                Sprite o;
                const float x = s.x * (1 - p.along), y = s.y * (1 - p.along);
                o.position = v.eye + (ahead + side * (x * high) + up * (y * high)) * far;
                o.size = w * 2 * kSeenAs * high * far, o.aspect = h / (w * kSeenAs);
                o.color = {p.color.x * s.lamp->color.x, p.color.y * s.lamp->color.y, p.color.z * s.lamp->color.z, std::min(1.0f, s.strength)};
                o.encoded = o.onLens = true, o.glow = 1, o.material = material;
                frame.sprites.push_back(o);
            }
    }

    std::vector<Lamp> lamps_;
    Vec3 toSun_{0, 0, 0};
    size_t next_ = 0;
    double time_ = 0;
};

}  // namespace

std::unique_ptr<GamePart> makeFlarePart() { return std::make_unique<FlarePart>(); }

}  // namespace rage::game
