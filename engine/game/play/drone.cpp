// Drones that go round on waypoints.
//
// The level shows one, or it is there from the start. It flies from waypoint to waypoint along the splines they lie on,
// and on the way looks at what the level put there for it: it stops, turns to the thing for some time, sets off what is
// named for that, and goes on, elsewhere or faster if it is told to. The player can be such a thing. How often the level
// has set it off decides which of these places still count, and one that waits for it looks no longer then. A place can
// also only change its speed, or be where it goes out of sight. None in the levels has a weapon. It can be shot down,
// for which the level may want to know.
#include "engine/game/play/drone.h"

#include <algorithm>

namespace rage::game {
namespace {

constexpr float dt = 1.0f / kTicksPerSecond;
// The data only has factors on speeds that it does not name. By feel: one that searches is as fast as somebody who
// walks quickly, one on its way back leaves a runner behind.
constexpr float kSearch = 230, kRetreat = 480;  // units per second
constexpr float kGain = 500, kBrake = 700;      // units per second^2
constexpr float kTurn = 2.6f;                   // radians per second
constexpr float kMeet = 150;                    // splines that come this close to each other join
constexpr float kMostFall = 3;                  // seconds
constexpr float kSmokeSight = 5000;
constexpr const char* kBeam = "models/fx/drone_scan.lwo";  // what fx/regime/drone shows at its eye
constexpr Vec3 kEye{37, 0, 0};
constexpr uint64_t kHumKey = 1 << 21;

struct Drone : Target {
    // What a save holds.
    std::string name, spline, goal;    // goal: the waypoint it is on its way to
    DroneState state = DroneState::Searching;
    float factor = 1, health = 100, speed = 0, yaw = 0, left = 0;
    int32_t looks = -1;                // at which of its points
    uint32_t seen = 0;                 // of the calls of the level
    std::vector<uint32_t> scans;       // of each point
    std::vector<uint8_t> inside;       // whether it has been near that since it came there
    // The rest comes from the level.
    DroneOrders orders;
    std::vector<EntityId> things;
    std::vector<float> stops, off;     // how far along its way each is, and how far beside it
    Curve way;
    float along = 0;
    const CharacterModel* model = nullptr;
    EntityId id = kNoEntity;
    Vec3 at, before, velocity;
    float yawBefore = 0, pitch = 0, roll = 0, falls = 0, smoke = 0, reach = 48;
    bool dying = false, gone = false, begun = false;

    EntityId entity() const override { return id; }
    Vec3 middle() const override { return at; }
    float radius() const override { return reach; }
    bool hitBy(Vec3 a, Vec3 b, float& fraction, Vec3& normal) const override;
    void struck(Game& g, const Harm& harm, Vec3 where, Vec3 direction, EntityId by) override;
    bool electric() const override { return true; }
};

struct Ball {
    Vec3 middle;
    float radius;
};
bool meets(const Ball& s, Vec3 a, Vec3 b, float& fraction) {
    const Vec3 d = b - a, o = a - s.middle;
    const float aa = lengthSq(d), half = dot(o, d), c = lengthSq(o) - s.radius * s.radius;
    if (c <= 0) return fraction = 0, true;
    const float root = half * half - aa * c;
    if (aa <= 0 || root < 0) return false;
    const float t = (-half - std::sqrt(root)) / aa;
    if (t < 0 || t > 1) return false;
    return fraction = t, true;
}

// It is made of the balls that its model has for this.
bool Drone::hitBy(Vec3 a, Vec3 b, float& fraction, Vec3& normal) const {
    const float c = std::cos(yaw), s = std::sin(yaw);
    bool hit = false, any = false;
    const auto look = [&](Ball ball) {
        ball.middle = at + Vec3{ball.middle.x * c - ball.middle.y * s, ball.middle.x * s + ball.middle.y * c, ball.middle.z};
        float f = 1;
        if (meets(ball, a, b, f) && (!hit || f < fraction)) hit = true, fraction = f, normal = normalize(lerp(a, b, f) - ball.middle, {0, 0, 1});
    };
    if (model)
        for (const JointGroup& g : model->model.def.groups)
            if (g.kind == "hitTestGroup")
                for (const JointGroup::Member& m : g.members)
                    if (m.radius > 0 && m.radius < 200) any = true, look({m.offset, m.radius});
    if (!any) look({{}, 36});
    return hit;
}

void setOff(Game& g, const Drone& d, const std::string& name) {
    if (!name.empty()) g.world().activateByName(name, d.id);
}

void Drone::struck(Game& g, const Harm& harm, Vec3 where, Vec3 direction, EntityId) {
    if (dying || gone) return;
    // Guess: what is made against machines leaves nothing of one this small.
    const float damage = harm.is(kHarmEmp) ? orders.health : harm.is(kHarmHealth) || harm.is(kHarmVehicle) ? harm.damage : 0;
    if (!(damage > 0)) return;
    health -= damage;
    g.glow(where, 16, {1, 0.8f, 0.5f, 1}, 0.12f);
    for (const DroneOrders::Wound& w : orders.wounds) {
        if (seen < w.least || seen > w.most || health > w.health * orders.health) continue;
        setOff(g, *this, w.trigger);
        if (looks >= 0 && w.seconds >= 0) left = std::min(left, w.seconds);
        if (w.speed > 0) factor = w.speed;
        break;
    }
    if (health > 0) return;
    dying = true, falls = 0, looks = -1;
    velocity = Vec3{std::cos(yaw), std::sin(yaw), 0} * speed + direction * 120 + Vec3{0, 0, 60};
    setOff(g, *this, orders.deathTrigger);
    g.log("drone " + name + " is shot down");
}

class DronePart : public GamePart {
public:
    const char* name() const override { return "drones"; }
    void classes(World& w) override {
        w.registerClass("idDrone", [] { return std::make_unique<CalledLogic>(); });
    }
    void begin(Game& g) override {
        for (const Entity& e : g.world().entities())
            if (e.active && e.className == "idDrone") take(g, e);
        started_ = true;
        saved_.clear();  // of what is no longer there
    }
    void event(Game& g, const Event& e) override {
        if (!started_ || e.type != Event::Type::Spawned) return;
        if (const Entity* self = g.world().get(e.entity); self && self->active && self->className == "idDrone") take(g, *self);
    }

    void step(Game& g, const GameInput&) override {
        for (const auto& d : drones_) {
            const Entity* e = d->gone ? nullptr : g.world().get(d->id);
            if (!e || !e->present()) continue;
            if (d->dying) fall(g, *d);
            else fly(g, *d, *e);
        }
    }
    void targets(Game& g, std::vector<Target*>& out) override {
        for (const auto& d : drones_)
            if (const Entity* e = d->gone || d->dying || !d->begun ? nullptr : g.world().get(d->id); e && e->present()) out.push_back(d.get());
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        for (const auto& d : drones_) {
            const Entity* e = d->gone || !d->begun ? nullptr : g.world().get(d->id);
            if (e && e->present()) show(g, *d, frame, ahead);
        }
    }

    void state(StateIo& io) override {
        uint8_t layout = 1;
        io.io(layout);
        if (layout != 1) return io.fail();
        // Those that are gone are left out: another of the same name can have come since.
        std::vector<Drone> read;
        std::vector<Drone*> all;
        for (const auto& o : drones_)
            if (!o->gone) all.push_back(o.get());
        const size_t n = io.count(all.size(), 50);
        if (n > 256) return io.fail();
        if (io.reading()) read.resize(n);
        for (size_t i = 0; i < n && !io.failed(); ++i) one(io, io.reading() ? read[i] : *all[i]);
        if (io.reading() && !io.failed()) saved_ = std::move(read);
    }

private:
    static void one(StateIo& io, Drone& d) {
        io.io(d.name), io.io(d.spline), io.io(d.goal), io.enumeration(d.state, DroneState::Same);
        io.io(d.factor), io.io(d.health), io.io(d.speed), io.io(d.yaw), io.io(d.left), io.io(d.looks), io.io(d.seen);
        const size_t n = io.count(d.scans.size(), 5);
        if (n > 64) return io.fail();
        d.scans.resize(n), d.inside.resize(n);
        for (size_t i = 0; i < n; ++i) io.io(d.scans[i]), io.io(d.inside[i]);
    }

    void take(Game& g, const Entity& e) {
        for (const auto& d : drones_)
            if (d->id == e.id) return;
        if (!roads_) roads_ = std::make_unique<DroneRoads>(), roads_->build(g.world());
        const GameAssets& a = g.assets();
        auto d = std::make_unique<Drone>();
        const auto it = std::find_if(saved_.begin(), saved_.end(), [&](const Drone& o) { return o.name == e.name; });
        const bool again = it != saved_.end();
        if (again) *d = std::move(*it), saved_.erase(it);
        d->name = e.name, d->id = e.id;
        d->orders = readDrone(e.fields);
        const size_t n = d->orders.points.size();
        d->scans.resize(n), d->inside.resize(n);
        if (d->looks >= int32_t(n)) d->looks = -1;
        d->factor = clampf(d->factor, 0.05f, 10), d->speed = clampf(d->speed, 0, 5000);
        if (!again) d->state = d->orders.state, d->health = d->orders.health, d->yaw = yawOf(e.axis), d->spline = d->orders.path, d->goal = d->orders.waypoint;
        if (d->health <= 0) d->gone = true, g.world().remove(d->id);  // it was falling
        d->at = d->before = e.origin, d->yawBefore = d->yaw;
        for (const DroneOrders::Point& p : d->orders.points) {
            const Entity* thing = g.world().find(p.thing);
            // Where the player starts stands for the player.
            d->things.push_back(!thing ? kNoEntity : thing->className == "idPlayerStart" ? g.world().player() : thing->id);
        }
        if (d->model = a.model(d->orders.model); !d->model) missing_.model(g, d->orders.model);
        for (const DroneOrders::Engine& x : d->orders.engines) missing_.sound(g, x.sound);
        for (const std::string* s : {&d->orders.scanSound, &d->orders.scanPlayerSound, &d->orders.explosionSound}) missing_.sound(g, *s);
        if (const auto p = a.props.find(kBeam); p != a.props.end()) beam_ = p->second;
        if (!d->gone) head(g, *d, d->goal);
        drones_.push_back(std::move(d));
    }

    // Sets out for a waypoint.
    void head(Game& g, Drone& d, const std::string& waypoint) const {
        const int to = roads_->find(waypoint);
        d.way = Curve(), d.along = 0;
        if (to < 0) {
            if (!waypoint.empty()) g.log("no waypoint " + waypoint + " for " + d.name);
            return;
        }
        d.goal = roads_->waypoint(to).name;
        d.way = roads_->way(d.at, roads_->splineOf(d.spline), to);
        if (const int s = roads_->waypoint(to).spline; s >= 0) d.spline = roads_->splineName(s);
        d.stops.assign(d.things.size(), 1e9f), d.off.assign(d.things.size(), 1e9f);
        for (size_t i = 0; i < d.things.size(); ++i)
            if (const Entity* e = g.world().get(d.things[i]); e && d.orders.points[i].holds()) d.stops[i] = nearestOn(d.way, e->origin, &d.off[i]);
    }
    void arrive(Game& g, Drone& d) const {
        const int here = roads_->find(d.goal);
        if (here < 0) return;
        const DroneRoads::Waypoint& w = roads_->waypoint(here);
        if (w.next.empty()) return;  // the end: it hovers
        size_t pick = 0;
        if (w.next.size() > 1) {
            float all = 0;
            for (const float each : w.weights) all += each;
            float draw = g.random(0, all > 0 ? all : float(w.next.size()));
            for (pick = 0; pick + 1 < w.next.size(); ++pick)
                if ((draw -= all > 0 ? w.weights[pick] : 1) < 0) break;
        }
        head(g, d, w.next[pick]);
    }

    bool counts(const Drone& d, size_t i) const {
        const DroneOrders::Point& p = d.orders.points[i];
        return d.seen >= p.least && d.seen <= p.most && d.scans[i] < p.scans && d.things[i] != kNoEntity;
    }

    void fly(Game& g, Drone& d, const Entity& e) {
        World& w = g.world();
        d.before = d.at, d.yawBefore = d.yaw;
        d.begun = true;
        if (const uint32_t calls = callsOf(e); calls != d.seen) {
            d.seen = calls;
            if (d.looks >= 0) d.left = std::min(d.left, d.orders.hurry >= 0 ? d.orders.hurry : d.left > 1e5f ? 0.0f : d.left);
        }
        float goal = (d.state == DroneState::Retreating ? kRetreat : kSearch) * d.factor;
        for (size_t i = 0; i < d.things.size(); ++i) {
            if (!counts(d, i) || d.looks >= 0) continue;
            const Entity* thing = w.get(d.things[i]);
            if (!thing || !thing->active) continue;
            const DroneOrders::Point& p = d.orders.points[i];
            const bool player = d.things[i] == w.player();
            const Vec3 to = (player ? g.playerFeet() + Vec3{0, 0, 60} : thing->origin) - d.at;
            const float away = length(to);
            if (p.holds()) {
                const float rest = d.stops[i] - d.along;
                if (d.off[i] < std::max(200.0f, p.slowDistance) && rest > -1) goal = std::min(goal, rest < p.slowDistance ? std::max(rest * 1.1f, rest > 3 ? 12.0f : 0.0f) : goal);
                continue;
            }
            if (p.slowDistance > p.distance) goal *= clampf((away - p.distance) / (p.slowDistance - p.distance), 0.2f, 1);
            if (away > p.distance * 1.15f) d.inside[i] = 0;
            if (away > p.distance || d.inside[i]) continue;
            if (player && (!g.playerAlive() || (p.distance < 5000 && !g.solids().sees(d.at, d.at + to)))) continue;
            d.inside[i] = 1;
            if (p.chance >= 1 || g.random(0, 1) <= p.chance) begin(g, d, i);
            if (d.gone) return;
        }
        if (d.looks >= 0) goal = 0;
        d.speed = goal > d.speed ? std::min(goal, d.speed + kGain * dt) : std::max(goal, d.speed - kBrake * dt);
        Vec3 heading{};
        if (!d.way.empty()) {
            d.along += d.speed * dt;
            if (d.along >= d.way.length()) d.at = d.way.point(d.way.length()), arrive(g, d);
            const bool ends = d.along >= d.way.length();
            if (ends) d.along = d.way.length(), d.speed = 0;
            d.at = d.way.point(d.along);
            heading = d.way.direction(d.along);
        }

        // It looks where it goes, or at the thing.
        float yaw = d.yaw, pitch = 0;
        if (d.looks >= 0) {
            const Entity* thing = w.get(d.things[size_t(d.looks)]);
            if (thing) {
                const Vec3 to = (thing->id == w.player() ? g.playerFeet() + Vec3{0, 0, 60} : thing->origin) - d.at;
                const float level = std::sqrt(to.x * to.x + to.y * to.y);
                if (level > 5) yaw = std::atan2(to.y, to.x);
                pitch = clampf(std::atan2(to.z, std::max(1.0f, level)), -1.1f, 1.1f);
            }
            if ((d.left -= dt) <= 0 || !thing) done(g, d);
        } else if (const float level = std::sqrt(heading.x * heading.x + heading.y * heading.y); level > 0.2f) {
            yaw = std::atan2(heading.y, heading.x);
            pitch = std::atan2(heading.z, level) * 0.6f - 0.12f * std::min(1.5f, d.speed / kRetreat);
        }
        const float turn = clampf(std::remainder(yaw - d.yaw, 2 * kPi) * 4 * dt, -kTurn * dt, kTurn * dt);
        d.yaw = std::remainder(d.yaw + turn, 2 * kPi);
        d.pitch += (pitch - d.pitch) * 4 * dt;
        d.roll += (clampf(-turn / dt * d.speed / 1200, -0.6f, 0.6f) - d.roll) * 4 * dt;
        w.setTransform(d.id, d.at, Axis::fromAngles(0, d.yaw * 180 / kPi, 0));
        hum(g, d);
        if (d.health < d.orders.health * 0.5f && (d.smoke -= dt) <= 0 && lengthSq(g.playerFeet() - d.at) < kSmokeSight * kSmokeSight) {
            d.smoke = 0.12f;
            g.puff(d.at, {g.looks(-10, 10), g.looks(-10, 10), 45}, 34, {0.08f, 0.08f, 0.08f, 0.5f}, 1.1f);
        }
    }
    void begin(Game& g, Drone& d, size_t i) {
        const DroneOrders::Point& p = d.orders.points[i];
        ++d.scans[i];
        setOff(g, d, p.before);
        if (p.then == DroneState::SetSpeed || p.then == DroneState::Hidden) {
            setOff(g, d, p.after);
            if (p.speed > 0) d.factor = p.speed;
            if (p.then == DroneState::Hidden) {
                g.log("drone " + d.name + " is out of sight");
                g.world().setHidden(d.id, true);
            }
            return;
        }
        g.log("drone " + d.name + " looks at " + p.thing);
        d.looks = int32_t(i), d.left = p.seconds;
        if (d.things[i] == g.world().player()) g.sound(d.orders.scanPlayerSound, d.at, uint64_t(d.id));
    }
    void done(Game& g, Drone& d) {
        const DroneOrders::Point& p = d.orders.points[size_t(d.looks)];
        d.looks = -1;
        setOff(g, d, p.after);
        if (p.then == DroneState::Searching || p.then == DroneState::Retreating) d.state = p.then;
        if (p.speed > 0) d.factor = p.speed;
        if (!p.waypoint.empty()) head(g, d, p.waypoint);
        g.log("drone " + d.name + " goes on");
    }

    void fall(Game& g, Drone& d) {
        d.before = d.at, d.yawBefore = d.yaw;
        d.falls += dt;
        d.velocity.z -= 620 * dt;
        d.yaw = std::remainder(d.yaw + 7 * dt, 2 * kPi), d.roll += 3 * dt, d.pitch -= 0.6f * dt;
        const Vec3 to = d.at + d.velocity * dt;
        TraceHit hit;
        const bool ends = g.solids().trace(d.at, to, kShotContents | kContentsPlayerClip | kContentsMoveableClip, hit) || d.falls > kMostFall;
        d.at = ends && d.falls <= kMostFall ? hit.position + hit.normal * 6 : to;
        if (!ends) {
            if ((d.smoke -= dt) <= 0) d.smoke = 0.05f, g.puff(d.at, {0, 0, 20}, 46, {0.06f, 0.06f, 0.06f, 0.7f}, 1), g.glow(d.at, 40, {1, 0.45f, 0.1f, 0.8f}, 0.25f);
            g.world().setTransform(d.id, d.at, Axis::fromAngles(0, d.yaw * 180 / kPi, 0));
            return;
        }
        g.sound(d.orders.explosionSound, d.at);
        g.flash(d.at, 280);
        g.glow(d.at, 320, {1, 0.5f, 0.15f, 0.9f}, 0.45f);
        for (int i = 0; i < 9; ++i) {
            const Vec3 way{g.looks(-1, 1), g.looks(-1, 1), g.looks(0.1f, 1)};
            g.puff(d.at + way * 15, way * (i < 4 ? 160.0f : 70.0f), i < 4 ? 50 : 110, {0.1f, 0.09f, 0.08f, 0.75f}, g.looks(0.7f, 1.6f));
        }
        g.noise(d.at, 1500, nullptr);
        d.gone = true;
        g.log("drone " + d.name + " is wrecked");
        g.world().remove(d.id);
    }

    void hum(Game& g, const Drone& d) const {
        const float fast = clampf(d.speed / kRetreat, 0, 1.5f);
        for (size_t i = 0; i < d.orders.engines.size(); ++i) {
            const DroneOrders::Engine& x = d.orders.engines[i];
            g.hum(kHumKey + uint64_t(d.id) * 8 + i, x.sound, d.at, x.quiet * (1 - std::min(1.0f, fast)), x.minPitch + (x.maxPitch - x.minPitch) * fast);
        }
        if (d.looks >= 0 && !d.orders.scanSound.empty()) g.hum(kHumKey + uint64_t(d.id) * 8 + 7, d.orders.scanSound, d.at, 0, 0);
    }

    void show(Game& g, const Drone& d, DynamicFrame& frame, float ahead) const {
        if (!d.model || d.model->mesh == kNone) return;
        const float time = g.waveSeconds() + ahead * dt + float(d.id % 7);
        const Vec3 bob = d.dying ? Vec3{} : Vec3{0, 0, std::sin(time * 1.9f) * 3};
        const Mat4 at = attitude(lerp(d.before, d.at, ahead) + bob, d.yawBefore + std::remainder(d.yaw - d.yawBefore, 2 * kPi) * ahead, d.pitch, d.roll);
        frame.add(d.model->mesh, at);  // it does not move in itself
        const uint32_t light = g.assets().effects.glow;
        if (light == kNone || d.dying) return;
        const Vec3 eye = g.view().eye;
        const auto spark = [&](Vec3 place, float size, Vec4 tint) {
            const Vec3 from = transformPoint(at, place), to = eye - from;
            frame.add(light, attitude(from, std::atan2(to.y, to.x), std::atan2(to.z, std::sqrt(to.x * to.x + to.y * to.y)), 0) * Mat4::scale({1, size, size})).tint = tint;
        };
        const float push = clampf(d.speed / kRetreat, 0.25f, 1) * (0.9f + 0.1f * std::sin(time * 40));
        for (const char* tag : {"thrust_forward", "thrust_down_back", "thrust_down_front"})
            if (const JointTag* t = d.model->model.def.tag("_info", tag)) spark(t->offset.translation, 9 + 9 * push, {0.55f, 0.8f, 1, 0.55f * push + 0.2f});
        if (d.looks < 0) return;
        spark(kEye, 22, {1, 0.15f, 0.1f, 0.9f});
        // A fan of light goes up and down over what it looks at.
        if (beam_ != kNone) frame.add(beam_, at * attitude(kEye, 0, std::sin(time * 3) * 0.45f, 0) * Mat4::scale({1.5f, 1.5f, 1.5f}));
    }

    std::vector<std::unique_ptr<Drone>> drones_;  // none is ever taken out: its sounds are named by reference
    std::vector<Drone> saved_;
    std::unique_ptr<DroneRoads> roads_;
    uint32_t beam_ = kNone;
    bool started_ = false;
    Missing missing_;
};

DroneState stateOf(const std::string& name, DroneState otherwise) {
    return name == "DS_SEARCHING" ? DroneState::Searching : name == "DS_RETREATING" ? DroneState::Retreating : name == "DS_HIDE" ? DroneState::Hidden : name == "DS_SET_SPEED" ? DroneState::SetSpeed : otherwise;
}

}  // namespace

DroneOrders readDrone(const Field& f) {
    DroneOrders o;
    o.model = f.text("renderModelInfo.model"), o.path = f.text("initialPath"), o.waypoint = f.text("initialWaypoint");
    o.deathTrigger = f.text("deathTrigger"), o.scanSound = f.text("scannerSound"), o.scanPlayerSound = f.text("scanPlayerSound"), o.explosionSound = f.text("explosionSound");
    o.state = stateOf(f.text("initialState"), DroneState::Searching) == DroneState::Retreating ? DroneState::Retreating : DroneState::Searching;
    const auto times = [](const Field& p, uint32_t& least, uint32_t& most) {
        least = uint32_t(sane(p, "minTriggerCount", 0, 0, 1e6f));
        most = p.child("maxTriggerCount") ? uint32_t(sane(p, "maxTriggerCount", 1e6f, 0, 1e6f)) : ~0u;
    };
    for (const Field* p : f.list("behaviorPoints")) {
        if (p->text("entityToScan").empty() || o.points.size() >= 64) continue;
        DroneOrders::Point& q = o.points.emplace_back();
        q.thing = p->text("entityToScan");
        times(*p, q.least, q.most);
        q.distance = sane(*p, "distanceToScan", q.distance, 0, 1e9f), q.slowDistance = sane(*p, "slowDistance", 0, 0, 1e6f);
        q.seconds = sane(*p, "forcedCuriosity", q.seconds, 0, 1e30f), q.chance = sane(*p, "scanChance", 1, 0, 1);
        if (p->child("maxNumScans")) q.scans = uint32_t(sane(*p, "maxNumScans", 1e6f, 0, 1e6f));
        q.before = p->text("startScanTrigger"), q.after = p->text("endScanTrigger");
        q.then = stateOf(p->text("exitScanState"), DroneState::Same);
        q.waypoint = p->text("endScanWaypoint"), q.speed = sane(*p, "endScanDesiredSpeedMultiplier", 0, 0, 10);
    }
    for (const Field* p : f.list("damageBehaviors")) {
        if (o.wounds.size() >= 16) break;
        DroneOrders::Wound& q = o.wounds.emplace_back();
        times(*p, q.least, q.most);
        q.health = sane(*p, "healthPercent", 1, 0, 1), q.trigger = p->text("trigger");
        q.seconds = sane(*p, "forcedCuriosity", -1, 0, 1e30f), q.speed = sane(*p, "desiredSpeedMultiplier", 0, 0, 10);
    }
    for (const char* list : {"smallEngineSounds", "largeEngineSounds"})
        for (const Field* s : f.list(list))
            if (!s->text("sound").empty() && o.engines.size() < 7) {
                const float low = sane(*s, "minSpeedPitch", 0, -48, 48);
                o.engines.push_back({s->text("sound"), low, sane(*s, "maxSpeedPitch", std::max(0.0f, low), -48, 48), sane(*s, "minThrustVolume", 0, -60, 0)});
            }
    o.hurry = sane(f, "activateCuriosityOverride", -1, 0, 1e6f);
    o.health = sane(f, "health", 100, 1, 1e6f);
    return o;
}

// ---- The ways.

void DroneRoads::build(const World& world) {
    std::set<std::string> named;
    for (const Entity& e : world.entities())
        if (e.active && e.className == "idDroneSplineWaypoint")
            for (const std::string& t : e.fields.names("targets")) named.insert(lowerName(t));
        else if (e.active && e.className == "idDrone")
            named.insert(lowerName(e.fields.text("initialPath")));
    for (const Entity& e : world.entities())
        if (e.active && (e.className == "idAISplinePath" || e.className == "idSplinePath") && named.count(lowerName(e.name)) && splines_.size() < 256)
            if (Curve c = flightCurve(e.fields); !c.empty()) splines_.push_back({e.name, std::move(c)});
    join();
    for (const Entity& e : world.entities()) {
        if (!e.active || e.className != "idDroneSplineWaypoint") continue;
        Waypoint& w = waypoints_.emplace_back();
        w.entity = e.id, w.name = e.name, w.at = e.origin;
        const std::vector<const Field*> weights = e.fields.list("targetWeights");
        const std::vector<const Field*> targets = e.fields.list("targets");
        for (size_t i = 0; i < targets.size(); ++i) {
            const std::string& name = targets[i]->value;
            if (const int s = splineOf(name); s >= 0) {
                w.spline = s;
            } else if (!name.empty()) {
                w.next.push_back(name);
                w.weights.push_back(i < weights.size() ? clampf(std::strtof(weights[i]->value.c_str(), nullptr), 0, 1e6f) : 0);
            }
        }
    }
    for (Waypoint& w : waypoints_) {
        w.next.erase(std::remove_if(w.next.begin(), w.next.end(), [&](const std::string& n) { return find(n) < 0; }), w.next.end());
        w.weights.resize(w.next.size());
        if (w.spline < 0) w.spline = nearest(w.at);
        if (w.spline >= 0) w.along = nearestOn(splines_[size_t(w.spline)].curve, w.at);
    }
}

void DroneRoads::join() {
    std::vector<Aabb> boxes;
    for (const Spline& s : splines_) {
        Aabb& box = boxes.emplace_back();
        for (int i = 0; i <= 64; ++i) box.add(s.curve.point(s.curve.length() * float(i) / 64));
    }
    for (size_t a = 0; a < splines_.size(); ++a)
        for (size_t b = 0; b < splines_.size(); ++b) {
            const Aabb &x = boxes[a], &y = boxes[b];
            constexpr float kNear = kMeet * 2;
            if (a == b || x.min.x > y.max.x + kNear || y.min.x > x.max.x + kNear || x.min.y > y.max.y + kNear || y.min.y > x.max.y + kNear || x.min.z > y.max.z + kNear || y.min.z > x.max.z + kNear) continue;
            const Curve &here = splines_[a].curve, &there = splines_[b].curve;
            const size_t before = joins_.size();
            const auto offer = [&](float out, float in, float gap) {
                if (gap < kMeet) joins_.push_back({int(a), int(b), out, in, gap});
            };
            for (const float out : {0.0f, here.length()})
                for (const float in : {0.0f, there.length()}) offer(out, in, length(here.point(out) - there.point(in)));
            // One may also join in the middle of the other. Looked for only where no ends meet.
            if (joins_.size() > before) continue;
            float away;
            for (const float out : {0.0f, here.length()}) {
                const float in = nearestOn(there, here.point(out), &away);
                offer(out, in, away);
            }
            for (const float in : {0.0f, there.length()}) {
                const float out = nearestOn(here, there.point(in), &away);
                offer(out, in, away);
            }
        }
}

int DroneRoads::find(const std::string& name) const {
    for (size_t i = 0; i < waypoints_.size(); ++i)
        if (sameName(waypoints_[i].name, name)) return int(i);
    return -1;
}
int DroneRoads::splineOf(const std::string& name) const {
    for (size_t i = 0; i < splines_.size(); ++i)
        if (sameName(splines_[i].name, name)) return int(i);
    return -1;
}
int DroneRoads::nearest(Vec3 at) const {
    int found = -1;
    float best = 1e30f;
    for (size_t i = 0; i < splines_.size(); ++i) {
        float away;
        nearestOn(splines_[i].curve, at, &away);
        if (away < best) best = away, found = int(i);
    }
    return found;
}

Curve DroneRoads::way(Vec3 from, int spline, int to) const {
    if (to < 0 || size_t(to) >= waypoints_.size()) return Curve();
    const Waypoint& goal = waypoints_[size_t(to)];
    std::vector<Vec3> points = {from};
    if (goal.spline < 0) return Curve({from, goal.at});
    float away = 0;
    const auto start = [&](int s) { return nearestOn(splines_[size_t(s)].curve, from, &away); };
    if (spline < 0 || size_t(spline) >= splines_.size()) spline = nearest(from);
    float along = start(spline);
    if (away > 400) {
        // The data can name one that is elsewhere.
        const int other = nearest(from);
        const float before = away, there = start(other);
        if (away < before) spline = other, along = there;
    }
    // The shortest way over the splines, each entered in one place. There are a few dozen at most.
    struct Step {
        float cost = 1e30f, in = 0, out = 0;  // out: where the one before was left
        int by = -1;
        bool done = false;
    };
    std::vector<Step> steps(splines_.size());
    steps[size_t(spline)].cost = 0, steps[size_t(spline)].in = along;
    for (;;) {
        int at = -1;
        for (size_t i = 0; i < steps.size(); ++i)
            if (!steps[i].done && steps[i].cost < 1e30f && (at < 0 || steps[i].cost < steps[size_t(at)].cost)) at = int(i);
        if (at < 0 || at == goal.spline) break;
        steps[size_t(at)].done = true;
        const auto after = [](const Join& j, int from) { return j.from < from; };
        for (auto j = std::lower_bound(joins_.begin(), joins_.end(), at, after); j != joins_.end() && j->from == at; ++j) {
            Step& next = steps[size_t(j->to)];
            const float cost = steps[size_t(at)].cost + std::fabs(j->out - steps[size_t(at)].in) + j->gap;
            if (!next.done && cost < next.cost) next.cost = cost, next.in = j->in, next.out = j->out, next.by = at;
        }
    }
    if (steps[size_t(goal.spline)].cost >= 1e30f) return Curve({from, splines_[size_t(goal.spline)].curve.point(goal.along)});
    std::vector<std::pair<int, float>> legs;  // from the last to the first: which, and where it is left
    float out = goal.along;
    for (int s = goal.spline; s >= 0; s = steps[size_t(s)].by) legs.emplace_back(s, out), out = steps[size_t(s)].out;
    for (auto l = legs.rbegin(); l != legs.rend(); ++l) {
        const Curve& c = splines_[size_t(l->first)].curve;
        const float a = steps[size_t(l->first)].in, b = l->second;
        const int pieces = std::clamp(int(std::fabs(b - a) / 80), 1, 400);
        for (int i = 0; i <= pieces; ++i) {
            const Vec3 p = c.point(a + (b - a) * float(i) / float(pieces));
            if (lengthSq(p - points.back()) > 9) points.push_back(p);
        }
    }
    if (points.size() < 2) points.push_back(from + Vec3{0, 0, 1});  // it is there already
    return Curve(points);
}

void wishDrone(const std::string& className, const Field& fields, DeclLibrary&, AssetWishes& out) {
    if (className != "idDrone") return;
    if (const std::string model = fields.text("renderModelInfo.model"); !model.empty()) out.models.insert(lowerName(model));
    out.props.insert(kBeam);
}

std::unique_ptr<GamePart> makeDronePart() { return std::make_unique<DronePart>(); }

}  // namespace rage::game
