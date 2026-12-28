#include "engine/game/play/balloon_part.h"

#include <algorithm>
#include <cmath>

#include "engine/game/play/part.h"
#include "engine/game/play/script_flights.h"

namespace rage::game {

bool driftsHarmless(const Entity& e) {
    if (e.className != "idSplineFollower") return false;
    const std::string harm = lowerName(e.fields.text("damageDecl"));
    return harm.empty() || harm == "null";
}

namespace {

// Guesses: that a moveSpeed is so far in a sixtieth of a second, for in seconds it would hardly move, and what it is
// without one; that it comes to the start of its path in a straight line; and how it sways.
constexpr float kPerStep = 60, kUsual = 1, kSway = 5;
constexpr const char* kBursts = "balloon bursts";

// Shots and blasts find it as they find all that breaks.
class BalloonLogic : public EntityLogic {
    void start(World& world, Entity& self) override {
        if (!driftsHarmless(self)) return;
        world.useStrikes(self, {{-22, -22, -22}, {22, 22, 22}});
        left_ = clampf(float(self.fields.number("health", 1)), 1, 1000);
    }
    bool struck(World& world, Entity& self, const Strike& strike) override {
        if (left_ <= 0 || !(strike.amount > 0)) return false;
        left_ -= strike.amount;
        if (left_ <= 0) world.emit(Event::Type::Signal, self.id, strike.by, kBursts);
        return true;
    }
    float left_ = 0;
};

class BalloonPart : public GamePart {
    struct Balloon {
        EntityId id = kNoEntity;
        Curve way;
        Axis axis;
        float speed = 0, within = 0, done = 0;
        bool ends = false;
        ProjectileDef shows;  // of which only what is seen and heard
    };

    const char* name() const override { return "balloons"; }

    void classes(World& w) override {
        w.registerClass("idSplineFollower", [] { return std::make_unique<BalloonLogic>(); });
    }
    void begin(Game& g) override {
        for (const Entity& e : g.world().entities()) add(g, e);
    }
    void event(Game& g, const Event& e) override {
        const Entity* const self = g.world().get(e.entity);
        if (!self) return;
        if (e.type == Event::Type::Spawned) add(g, *self);
        if (e.type != Event::Type::Signal || e.text != kBursts || !self->present()) return;
        for (const Balloon& b : balloons_)
            if (b.id == e.entity) return bursts(g, b, self->origin);
    }

    void add(Game& g, const Entity& e) {
        if (!driftsHarmless(e) || std::any_of(balloons_.begin(), balloons_.end(), [&](const Balloon& b) { return b.id == e.id; })) return;
        Balloon b;
        b.id = e.id, b.axis = e.axis;
        std::vector<Vec3> points = {e.fields.vector("spawnPosition", e.origin)};
        for (const std::string& t : e.targets)
            if (const Entity* const path = g.world().find(t); path && points.size() == 1)
                for (const Field* p : path->fields.list("controlPoints"))
                    if (const Vec3 v{float(p->number("x")), float(p->number("y")), float(p->number("z"))}; isFinite(v)) points.push_back(v);
        if (points.size() > 1) b.way = Curve(points);
        const auto number = [&](const char* key, float otherwise) {
            const float v = float(e.fields.number(key, otherwise));
            return std::isfinite(v) ? v : otherwise;
        };
        b.speed = clampf(number("moveSpeed", kUsual), 0, 20) * kPerStep;
        b.within = clampf(number("detonationPlayerDistance", 0), 0, 4000);
        b.ends = e.fields.boolean("explodeAtEndOfSplineFlag");
        b.shows.name = e.name, b.shows.fxDecl = e.fields.text("fxDecl"), b.shows.breakSound = e.fields.text("explosionSound");
        for (const auto& [id, done] : saved_)
            if (id == e.id) b.done = done;
        // The size that it states is that of the bomb. Whoever shoots at the balloon above it has hit it too.
        const CharacterModel* const m = g.assets().model(e.fields.text("renderModelInfo.model"));
        if (Entity* const self = g.world().get(e.id); self && self->target && m && m->model.bindBounds.valid()) {
            auto all = std::make_shared<ClipVolume>();
            all->pieces.push_back({m->model.bindBounds, {}});
            self->target = std::move(all);
        }
        balloons_.push_back(std::move(b));
    }

    void step(Game& g, const GameInput&) override {
        for (size_t i = 0; i < balloons_.size(); ++i) {
            Balloon& b = balloons_[i];
            const Entity* const e = g.world().get(b.id);
            if (!e || !e->present()) continue;
            if (length(e->origin - g.playerEye()) < b.within || (b.ends && b.done >= b.way.length())) {
                bursts(g, b, e->origin);
                continue;
            }
            if (b.way.empty()) continue;
            b.done = std::min(b.done + b.speed / kTicksPerSecond, b.way.length());
            const float t = b.done / std::max(b.speed, 1.0f);
            g.world().setTransform(b.id, b.way.point(b.done) + Vec3{0, 0, kSway * std::sin(1.7f * t)}, b.axis);
        }
    }

    void bursts(Game& g, const Balloon& b, Vec3 at) {
        g.world().remove(b.id);
        g.burst(b.shows, at);
        if (!b.shows.breakSound.empty()) g.sound(b.shows.breakSound, at);
        g.log(b.shows.name + " bursts");
    }

    void state(StateIo& io) override {
        std::vector<std::pair<EntityId, float>> all;
        if (!io.reading())
            for (const Balloon& b : balloons_) all.emplace_back(b.id, b.done);
        all.resize(io.count(all.size(), sizeof(EntityId) + sizeof(float)));
        for (auto& [id, done] : all) io.io(id), io.io(done);
        if (!io.reading()) return;
        saved_.clear();
        for (const auto& [id, done] : all)
            if (!io.failed() && std::isfinite(done) && done >= 0) saved_.emplace_back(id, done);
    }

    std::vector<Balloon> balloons_;
    std::vector<std::pair<EntityId, float>> saved_;
};

}  // namespace

std::unique_ptr<GamePart> makeBalloonPart() { return std::make_unique<BalloonPart>(); }

}  // namespace rage::game
