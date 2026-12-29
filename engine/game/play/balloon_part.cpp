#include "engine/game/play/balloon_part.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "engine/game/play/part.h"
#include "engine/game/play/script_flights.h"

namespace rage::game {

namespace {

constexpr bool kBombs = true;  // false: those that harm the player are left alone

bool harmless(const Entity& e) {
    const std::string harm = lowerName(e.fields.text("damageDecl"));
    return harm.empty() || harm == "null";
}

// Guesses: that a moveSpeed is so far in a sixtieth of a second, for in seconds it would hardly move, and what it is
// without one; that it comes to the start of its path in a straight line; and how it sways.
constexpr float kPerStep = 60, kUsual = 1, kSway = 5;
constexpr const char* kBursts = "balloon bursts";
// Of those that harm. Guesses: that the path goes on taking one along while it is drawn to the player as well, that it
// has to see him for that, that its max...SplineDistance is how far off the path he can draw it, and that
// preExplosionTime is how long it warns before it goes off, whatever he does by then.
constexpr float kWarns = 1500;     // of the few that do not say; what all the others do
// Nor does the data say this, and it is no guess at what the game does but there to be fair: only one warns at a time, so
// long after the one before; until then the others come no nearer, and one that goes off takes none of them along.
constexpr float kTurns = 3;
constexpr float kHangs = 20;       // that far below his eyes is where it wants to go
constexpr float kLooksEvery = 0.2f;
constexpr float kLasts = 90;       // seconds; without a path it would stay for good

// Shots and blasts find it as they find all that breaks.
class BalloonLogic : public EntityLogic {
    void start(World& world, Entity& self) override {
        if (!drifts(self) || !harmless(self)) return;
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

// One that harms, for whoever shoots at it: the bomb, and the balloon above it.
class Bomb : public Target {
public:
    EntityId id = kNoEntity, by = kNoEntity;
    Vec3 at, above{0, 0, 60};  // the middle of the balloon over the bomb
    float left = 15, wide = 30;
    const bool* blasts = nullptr;  // while another goes off, which takes none along: all of them at once nobody lives through

    EntityId entity() const override { return id; }
    Vec3 middle() const override { return at + above * 0.5f; }
    float radius() const override { return wide; }
    bool hitBy(Vec3 a, Vec3 b, float& fraction, Vec3& normal) const override {
        bool any = false;
        fraction = 1;
        for (const auto& [c, size] : {std::pair<Vec3, float>{at, 22}, {at + above, wide}}) {
            const Vec3 way = b - a, from = a - c;
            const float aa = dot(way, way), ab = dot(way, from), in = ab * ab - aa * (dot(from, from) - size * size);
            if (aa < 1e-6f || in < 0) continue;
            const float f = (-ab - std::sqrt(in)) / aa;
            if (f < 0 || f > fraction) continue;
            fraction = f, normal = normalize(from + way * f, {0, 0, 1}), any = true;
        }
        return any;
    }
    void struck(Game&, const Harm& harm, Vec3, Vec3, EntityId who) override {
        if (left <= 0 || *blasts || !harm.is(kHarmHealth | kHarmTower)) return;
        if ((left -= harm.damage) <= 0) by = who;  // it goes off in the next step
    }
};

class BalloonPart : public GamePart {
    struct Balloon {
        EntityId id = kNoEntity;
        Curve way;
        Axis axis;
        Vec3 from;
        float speed = 0, within = 0, done = 0;
        bool ends = false, armed = false, back = false;  // back: from a saved game
        float drawn = 0, sight = 0;       // units a second towards the player, from this near
        Vec3 most{1e6f, 1e6f, 1e6f}, off;  // how far off the path it may go, and is
        float warns = 0, warning = -1, age = 0, look = 0;
        bool sees = false;
        std::string warnSound;
        std::shared_ptr<Bomb> bomb;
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
            if (b.id == e.entity) return bursts(g, b, self->origin, e.other);
    }

    void add(Game& g, const Entity& e) {
        if (!drifts(e) || std::any_of(balloons_.begin(), balloons_.end(), [&](const Balloon& b) { return b.id == e.id; })) return;
        Balloon b;
        b.id = e.id, b.axis = e.axis, b.from = e.origin;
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
        if (!harmless(e)) arm(g, e, b, number);
        b.shows.name = e.name, b.shows.fxDecl = e.fields.text("fxDecl"), b.shows.breakSound = e.fields.text("explosionSound");
        for (const auto& [id, done] : saved_)
            if (id == e.id) b.done = done, b.back = b.armed;
        // The size that it states is that of the bomb. Whoever shoots at the balloon above it has hit it too.
        const CharacterModel* const m = g.assets().model(e.fields.text("renderModelInfo.model"));
        if (Entity* const self = g.world().get(e.id); self && self->target && m && m->model.bindBounds.valid()) {
            auto all = std::make_shared<ClipVolume>();
            all->pieces.push_back({m->model.bindBounds, {}});
            self->target = std::move(all);
        }
        balloons_.push_back(std::move(b));
    }

    template <class Number>
    void arm(Game& g, const Entity& e, Balloon& b, const Number& number) {
        b.armed = true;
        b.drawn = clampf(number("drawnToPlayerSpeed", 0), 0, 600), b.sight = clampf(number("drawnToPlayerDistance", 0), 0, 1e4f);
        b.warns = clampf(number("preExplosionTime", kWarns) / 1000, 0, 10), b.warnSound = e.fields.text("preExplosionSound");
        if (const float side = number("maxHorizontalSplineDistance", 0); side > 0) b.most.x = b.most.y = side;
        if (const float up = number("maxVerticalSplineDistance", 0); up > 0) b.most.z = up;
        b.bomb = std::make_shared<Bomb>();
        b.bomb->blasts = &blasts_, b.bomb->id = e.id, b.bomb->at = e.origin, b.bomb->left = clampf(number("health", 15), 1, 1000);
        if (const CharacterModel* const m = g.assets().model(e.fields.text("renderModelInfo.model")); m && m->model.bindBounds.valid()) {
            const Vec3 size = m->model.bindBounds.max - m->model.bindBounds.min;
            b.bomb->wide = clampf(0.5f * std::min(size.x, size.y), 20, 120);
            b.bomb->above = Vec3{0, 0, clampf(m->model.bindBounds.max.z - b.bomb->wide, 0, 400)};
        }
        const std::string harm = e.fields.text("damageDecl");
        const Field* const d = g.assets().decls->find("damage", harm);
        if (!d) return g.log("no " + harm + " for " + e.name);
        const auto of = [&](const char* key, double otherwise, float least, float most) {
            const float v = float(d->number(std::string("edit.") + key, otherwise));
            return std::isfinite(v) ? clampf(v, least, most) : least;
        };
        b.shows.blastDecl = harm, b.shows.blast = of("maxDamage", 0, 0, 5000), b.shows.blastRadius = of("radius", 0, 0, 2000);
        b.shows.blastOnPlayer = of("playerDamageScale", 1, 0, 10), b.shows.blastHarm = readHarm(*g.assets().decls, harm).kinds | kHarmExplosion;
    }

    // Where the player draws it, besides where the path takes it.
    void drift(Game& g, Balloon& b, Vec3 at) {
        const Vec3 to = g.playerEye() - Vec3{0, 0, kHangs} - at;
        const float far = length(to);
        if ((b.look -= 1.0f / kTicksPerSecond) <= 0) b.look = kLooksEvery, b.sees = g.playerAlive() && far < std::max(b.sight, b.within) && g.solids().sees(at, g.playerEye());
        if (!b.sees || far > b.sight || far < b.within) return;
        const Vec3 by = to * (b.drawn / kTicksPerSecond / far);
        TraceHit hit;
        if (g.solids().trace(at, at + by + normalize(to) * 40.0f, kContentsSolid, hit)) return;
        const Vec3 off = b.off + by;
        const float side = std::hypot(off.x, off.y), less = side > b.most.x ? b.most.x / side : 1;
        b.off = {off.x * less, off.y * less, clampf(off.z, -b.most.z, b.most.z)};
    }

    void step(Game& g, const GameInput&) override {
        turn_ = std::max(0.0f, turn_ - 1.0f / kTicksPerSecond);
        for (size_t i = 0; i < balloons_.size(); ++i) {
            Balloon& b = balloons_[i];
            const Entity* const e = g.world().get(b.id);
            if (!e || !e->present()) continue;
            const bool near = length(e->origin - g.playerEye()) < b.within, over = b.ends && b.done >= b.way.length();
            if (b.armed) {
                // How far off its path it was is seen from where it hangs.
                if (std::exchange(b.back, false) && !b.way.empty()) b.off = e->origin - b.way.point(std::min(b.done, b.way.length()));
                b.age += 1.0f / kTicksPerSecond, b.bomb->at = e->origin;
                if (b.bomb->left <= 0) {
                    g.log(b.shows.name + " is shot"), bursts(g, b, e->origin, b.bomb->by);
                    continue;
                }
                if (b.warning < 0) drift(g, b, e->origin);
                // It is heard for a while before it goes off.
                if (b.warning < 0 && near && b.sees && turn_ <= 0) turn_ = kTurns, b.warning = b.warns, g.sound(b.warnSound, e->origin), g.log(b.shows.name + " warns");
                if (b.warning >= 0) b.warning -= 1.0f / kTicksPerSecond;
            }
            if (b.armed ? (b.warning <= 0 && b.warning > -1) || over || b.age > kLasts : near || over) {
                bursts(g, b, e->origin);
                continue;
            }
            if (b.armed && b.warning >= 0) continue;  // it stays where it is by then
            if (b.way.empty()) {
                if (b.armed) g.world().setTransform(b.id, b.from + b.off, b.axis);
                continue;
            }
            b.done = std::min(b.done + b.speed / kTicksPerSecond, b.way.length());
            const float t = b.done / std::max(b.speed, 1.0f);
            g.world().setTransform(b.id, b.way.point(b.done) + b.off + Vec3{0, 0, kSway * std::sin(1.7f * t)}, b.axis);
        }
    }

    void targets(Game& g, std::vector<Target*>& out) override {
        for (const Balloon& b : balloons_)
            if (const Entity* const e = b.bomb && b.bomb->left > 0 ? g.world().get(b.id) : nullptr; e && e->present()) out.push_back(b.bomb.get());
    }

    void bursts(Game& g, Balloon b, Vec3 at, EntityId by = kNoEntity) {
        g.world().remove(b.id);
        if (b.armed && b.shows.blast > 0) {
            g.log(b.shows.name + " goes off, " + std::to_string(int(length(at - g.playerEye()))) + " away");
            blasts_ = true, g.explode(b.shows, at, by), blasts_ = false;
            return;
        }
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
    bool blasts_ = false;
    float turn_ = 0;  // until the next one may warn
    std::vector<std::pair<EntityId, float>> saved_;
};

}  // namespace

bool drifts(const Entity& e) { return e.className == "idSplineFollower" && (kBombs || harmless(e)); }

std::unique_ptr<GamePart> makeBalloonPart() { return std::make_unique<BalloonPart>(); }

}  // namespace rage::game
