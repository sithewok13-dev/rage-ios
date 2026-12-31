// What a script throws: the lid of a fuse box, a barrel that is kicked over. It flies, turns, bounces and stays where it
// comes to rest. The scripts say how fast; how it lands is ours.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "engine/game/play/part.h"
#include "engine/game/play/tumble.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kFalls = 1066;     // as for people
constexpr float kFastest = 2000, kMostSpin = 12;
constexpr float kDegrees = 30;     // from here on a script does not mean radians per second
constexpr float kAtMost = 12;      // seconds; whatever has not come to rest by then stays where it is
constexpr size_t kMost = 32;       // on their way at once; the oldest stays where it is for a new one. Scripts throw what the level has, they make nothing
constexpr float kSettles = 0.6f;   // so long it takes to fall over onto its side at the end

struct Thrown : Tumbling {
    EntityId id = kNoEntity;
    Vec3 middle;  // of the thing, in its own space
    float age = 0, still = 0;
};

Vec3 numbers(const std::string& s) {
    Vec3 v;
    return std::sscanf(s.c_str(), "%f %f %f", &v.x, &v.y, &v.z) == 3 && isFinite(v) ? v : Vec3{};
}

Vec3 atMost(Vec3 v, float most) {
    const float n = length(v);
    return n > most ? v * (most / n) : v;
}

class ThrownPart : public GamePart {
    const char* name() const override { return "thrown"; }

    void event(Game& g, const Event& e) override {
        if (e.type != Event::Type::Signal) return;
        const bool flies = e.text == "throw";
        if (!flies && e.text != "script spin") return;
        const Entity* const self = g.world().get(e.entity);
        // What hangs on something else does not leave it.
        if (!self || !self->present() || self->actor || (self->className != "idProp_Moveable" && self->className != "idProp_Breakable") || self->bindParent != kNoEntity) return;
        auto it = std::find_if(all_.begin(), all_.end(), [&](const Thrown& t) { return t.id == e.entity; });
        if (it == all_.end()) {
            if (!flies) return;
            Thrown t;
            t.id = e.entity, t.axis = self->axis, t.gravity = kFalls, t.radius = 3;
            measure(g, *self, t);
            t.at = t.before = self->origin + self->axis.toWorld(t.middle);
            if (all_.size() >= kMost) all_.erase(all_.begin());
            it = all_.insert(all_.end(), t);
        }
        if (flies) {
            it->speed = atMost(numbers(e.text2), kFastest), it->rests = false, it->age = it->still = 0;
        } else {
            const Vec3 spin = numbers(e.text2);
            it->spin = atMost(length(spin) > kDegrees ? spin * (kPi / 180) : spin, kMostSpin);
        }
    }

    void step(Game& g, const GameInput&) override {
        World& w = g.world();
        for (Thrown& t : all_) {
            const Entity* const e = w.get(t.id);
            if (!e || !e->present() || e->bindParent != kNoEntity) {
                t.age = kAtMost;
                continue;
            }
            TraceHit hit;
            t.Tumbling::step(g.solids(), kStep, hit);
            t.age += kStep;
            if (t.rests) t.still += kStep;
            w.setTransform(t.id, t.at - t.axis.toWorld(t.middle), t.axis);
        }
        all_.erase(std::remove_if(all_.begin(), all_.end(), [](const Thrown& t) { return t.age >= kAtMost || t.still >= kSettles; }), all_.end());
    }

    static void measure(Game& g, const Entity& e, Thrown& t) {
        std::string model = e.fields.text("clipModelInfo.clipModelName");
        if (model.empty()) model = e.fields.text("renderModelInfo.model");
        const auto shape = model.empty() || !g.assets().shapes ? nullptr : g.assets().shapes(model);
        if (!shape || shape->mesh.empty()) return;
        const Aabb b = shape->mesh.bounds();
        const Vec3 scale = e.fields.vector("renderModelInfo.scale", {1, 1, 1});
        const Vec3 half = (b.max - b.min) * 0.5f, middle = b.center();
        t.middle = {middle.x * scale.x, middle.y * scale.y, middle.z * scale.z};
        t.half = {std::fabs(half.x * scale.x), std::fabs(half.y * scale.y), std::fabs(half.z * scale.z)};
    }

    // Where the thing is the level saves itself. Without this it would stop in the air.
    void state(StateIo& io) override {
        uint8_t layout = 1;
        io.io(layout);
        if (layout != 1) return io.fail();
        const size_t n = io.count(all_.size(), 24);
        if (n > kMost) return io.fail();
        all_.resize(n);
        for (Thrown& t : all_) {
            io.io(t.id), io.io(t.at), io.io(t.speed), io.io(t.spin), io.io(t.half), io.io(t.middle), io.io(t.radius), io.io(t.age);
            io.io(t.axis.x), io.io(t.axis.y), io.io(t.axis.z);
            if (!io.reading()) continue;
            t.before = t.at, t.gravity = kFalls;
            const bool good = isFinite(t.at) && isFinite(t.speed) && isFinite(t.spin) && isFinite(t.half) && isFinite(t.middle) && isFinite(t.axis.x) && isFinite(t.axis.y) && isFinite(t.axis.z) &&
                              std::isfinite(t.radius) && std::isfinite(t.age);
            if (!good) return all_.clear(), io.fail();
        }
    }

    std::vector<Thrown> all_;
};

}  // namespace

std::unique_ptr<GamePart> makeThrownPart() { return std::make_unique<ThrownPart>(); }

}  // namespace rage::game
