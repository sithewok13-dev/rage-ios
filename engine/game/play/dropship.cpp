// The Authority's drop ships.
//
// The level shows one or a spawner makes it. It comes along its first spline, slower the closer it gets, and hovers where
// that ends. There it lets its cargo out: so many of what each of the named spawners has, one after the other, out of
// both sides and the back. They fall, brake with the pack on their backs, throw it off, and are enemies like any others.
// When all are out it leaves along the second spline and is gone. One that starts off hovering waits for the level to set
// it off first. All that is lost on the way are the ships themselves: nothing in the data can bring one down.
#include "engine/game/play/dropship.h"

#include <algorithm>

#include "engine/game/world/entities_spawn.h"

namespace rage::game {
namespace {

constexpr float dt = 1.0f / kTicksPerSecond;
// The table says 0.5 for a ship that is 1000 units away. Taken as units per millisecond the one in the prison needs 11
// seconds for its way; no other unit that is likely gives anything between a jet and a balloon.
constexpr float kTableUnit = 1000;
// Chosen by feel.
constexpr float kMostSpeed = 4500, kLeastSpeed = 12;  // units per second
constexpr float kPush = 1500, kBrake = 2200;          // units per second^2
constexpr float kTurn = 0.8f;                         // radians per second
constexpr float kLinger = 1.5f, kSettle = 0.7f;       // seconds after the last man, and before the first
constexpr float kPatience = 120;                      // seconds that it waits for the ones before to be dead
constexpr float kFanSpeed = 26;                       // radians per second
constexpr float kDustHeight = 1700, kDustSight = 5000;
// Their clip of landing starts with 280 units to go and 517 units per second; the fall before it fits that.
constexpr float kFallSpeed = 517, kFallGain = 1100, kLandSpeed = 90;
constexpr float kDeepest = 6000;                      // that anybody is let fall
constexpr float kPackStays = 25;                      // seconds
constexpr const char* kFallClip = "rifle/combat/drop_cycle";
constexpr const char* kLandClip = "rifle/combat/drop_toground";
constexpr int kPackOff = 33, kJetsOff = 29;           // frames of kLandClip
constexpr const char* kDoors[] = {"drop_left", "drop_right", "drop_back"};
constexpr Vec3 kDoorPlaces[] = {{223, 131, -111}, {223, -131, -101}, {34, 0, -117}};
constexpr const char* kFans[] = {"fan_left", "fan_right", "fan_back"};
constexpr uint64_t kHumKey = 1 << 20;

enum class Stage : uint8_t { Wait, Arrive, Drop, Leave, Down, Gone };
enum class Fall : uint8_t { Free, Clip, Brake };

struct Man {
    std::string name;
    Vec3 at, land;
    float speed = 0, yaw = 0, clipAt = 0;
    Fall how = Fall::Free;
    int waited = 0;
    EntityId id = kNoEntity;
};

struct Ship {
    // What a save holds.
    std::string name;
    Stage stage = Stage::Wait;
    float along = 0, speed = 0, stageFor = 0, wait = 0, yaw = 0;
    uint32_t item = 0, done = 0, out = 0;  // of the cargo, of this item, and in all
    std::vector<Man> men;                  // in the air
    std::vector<std::string> brought;      // those let out, as long as they live
    // The rest comes from the level.
    ShipOrders orders;
    Curve in, leave;
    const CharacterModel* model = nullptr;
    int fans[3] = {-1, -1, -1};
    EntityId id = kNoEntity;
    Vec3 at, before, shift;                // shift: from the curve to where it really was when it set off
    float yawBefore = 0, pitch = 0, roll = 0, power = 0, turned = 0, dustFor = 0, ground = 0, groundFor = 0;
    bool grounded = false, begun = false;
};

struct Pack {
    Mat4 at;
    float fall = 0, floor = 0, age = 0;
};

class DropShipPart : public GamePart {
public:
    const char* name() const override { return "drop ships"; }
    void classes(World& w) override {
        w.registerClass("idDropShip", [] { return std::make_unique<CalledLogic>(); });
    }
    void begin(Game& g) override {
        for (const Entity& e : g.world().entities())
            if (e.active && e.className == "idDropShip") take(g, e);
        started_ = true;
        saved_.clear();  // of what is no longer there
    }
    void event(Game& g, const Event& e) override {
        if (!started_ || e.type != Event::Type::Spawned) return;
        if (const Entity* self = g.world().get(e.entity); self && self->active && self->className == "idDropShip") take(g, *self);
    }

    void step(Game& g, const GameInput&) override {
        for (const auto& s : ships_) {
            if (s->stage == Stage::Gone && s->men.empty()) continue;
            const Entity* e = g.world().get(s->id);
            if (e && e->active && !e->hidden && s->stage != Stage::Gone) fly(g, *s, *e);
            for (size_t i = 0; i < s->men.size();)
                if (lower(g, s->men[i])) ++i;
                else s->men.erase(s->men.begin() + std::ptrdiff_t(i));
        }
        for (size_t i = 0; i < packs_.size();) {
            Pack& p = packs_[i];
            p.fall += 750 * dt;
            p.at.m[14] = std::max(p.floor, p.at.m[14] - p.fall * dt);
            if ((p.age += dt) > kPackStays) packs_.erase(packs_.begin() + std::ptrdiff_t(i));
            else ++i;
        }
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        for (const auto& s : ships_) {
            const Entity* e = g.world().get(s->id);
            if (e && e->active && !e->hidden && s->begun && s->stage != Stage::Gone) show(g, *s, frame, ahead);
            for (const Man& m : s->men) showPack(g, m, *s, frame);
        }
        for (const Pack& p : packs_)
            if (pack_ != kNone) frame.add(pack_, p.at);
    }

    void state(StateIo& io) override {
        uint8_t layout = 1;
        io.io(layout);
        if (layout != 1) return io.fail();
        // Those that are gone are left out: another of the same name can have come since.
        std::vector<Ship> read;
        std::vector<Ship*> all;
        for (const auto& o : ships_)
            if (o->stage != Stage::Gone) all.push_back(o.get());
        const size_t n = io.count(all.size(), 40);
        if (n > 256) return io.fail();
        if (io.reading()) read.resize(n);
        for (size_t i = 0; i < n && !io.failed(); ++i) one(io, io.reading() ? read[i] : *all[i]);
        if (io.reading() && !io.failed()) saved_ = std::move(read);
    }

private:
    static void one(StateIo& io, Ship& s) {
        io.io(s.name), io.enumeration(s.stage, Stage::Gone);
        io.io(s.along), io.io(s.speed), io.io(s.stageFor), io.io(s.wait), io.io(s.yaw), io.io(s.item), io.io(s.done), io.io(s.out), io.io(s.shift);
        io.io(s.brought);
        const size_t n = io.count(s.men.size(), 38);
        if (n > 64) return io.fail();
        if (io.reading()) s.men.resize(n);
        for (Man& m : s.men) io.io(m.name), io.io(m.at), io.io(m.land), io.io(m.speed), io.io(m.yaw), io.enumeration(m.how, Fall::Brake);
    }

    void take(Game& g, const Entity& e) {
        for (const auto& s : ships_)
            if (s->id == e.id) return;
        const GameAssets& a = g.assets();
        auto s = std::make_unique<Ship>();
        if (const auto it = std::find_if(saved_.begin(), saved_.end(), [&](const Ship& o) { return o.name == e.name; }); it != saved_.end()) *s = std::move(*it), saved_.erase(it);
        s->name = e.name, s->id = e.id;
        s->orders = readShip(*a.decls, e.fields);
        const auto curve = [&](const std::string& name) {
            const Entity* spline = name.empty() ? nullptr : g.world().find(name);
            Curve c = spline ? flightCurve(spline->fields) : Curve();
            if (!name.empty() && c.empty()) g.log("no way " + name + " for " + e.name);
            return c;
        };
        s->in = curve(s->orders.inName), s->leave = curve(s->orders.outName);
        if (s->model = a.model(s->orders.model); s->model)
            for (int i = 0; i < 3; ++i) s->fans[i] = s->model->model.skeleton.find(kFans[i]);
        else missing_.model(g, s->orders.model);
        for (const ShipOrders::Engine& x : s->orders.engines) missing_.sound(g, x.sound);
        if (const auto it = a.props.find(s->orders.pack); it != a.props.end()) pack_ = it->second;
        if (s->stage == Stage::Wait && s->stageFor == 0) s->yaw = yawOf(e.axis);
        s->at = s->before = e.origin, s->yawBefore = s->yaw;
        s->power = s->stage == Stage::Wait && s->stageFor == 0 ? 0.0f : 1.0f;
        s->along = clampf(s->along, 0, 1e7f), s->speed = clampf(s->speed, 0, kMostSpeed);
        if (!isFinite(s->shift) || lengthSq(s->shift) > 1e10f) s->shift = {};
        // Their clips start anew, so the rest of the way down goes without one.
        for (Man& m : s->men) {
            if (m.how == Fall::Clip) m.how = Fall::Brake;
            const Entity* who = g.world().find(m.name);
            m.id = who && who->actor ? who->id : kNoEntity;
            m.speed = clampf(m.speed, 0, kFallSpeed);
        }
        ships_.push_back(std::move(s));
    }

    // ---- The ship.

    void fly(Game& g, Ship& s, const Entity& e) {
        const uint32_t calls = callsOf(e);
        s.before = s.at, s.yawBefore = s.yaw;
        s.stageFor += dt;
        if (!s.begun) {
            s.begun = true;
            if (s.stage == Stage::Wait && !s.orders.waits && !s.in.empty()) s.at = s.in.point(0);
        }
        // Whatever it is that the level did, once is enough.
        if (s.stage == Stage::Wait && (!s.orders.waits || calls > 0)) setOff(g, s);
        const float before = s.speed;
        Vec3 heading;
        if (s.stage == Stage::Arrive) heading = follow(s, s.in, s.in.length() - s.along, s.orders.inSpeed);
        else if (s.stage == Stage::Leave) heading = follow(s, s.leave, s.orders.powerDown > 0 ? s.leave.length() - s.along : s.along, s.orders.outSpeed);
        if (s.stage == Stage::Arrive && s.along >= s.in.length() - 0.5f) {
            s.shift = s.at - s.in.point(s.in.length());
            enter(s, Stage::Drop);
            g.log("drop ship " + s.name + " has arrived");
        } else if (s.stage == Stage::Leave && s.along >= s.leave.length() - 0.5f) {
            enter(s, s.orders.powerDown > 0 ? Stage::Down : Stage::Gone);
            g.log("drop ship " + s.name + (s.stage == Stage::Down ? " has landed" : " is gone"));
        }
        if (s.stage == Stage::Drop) drop(g, s);
        if (s.stage == Stage::Gone) {
            for (const Man& m : s.men) s.at = m.at;
            return g.world().remove(s.id);
        }

        // It turns to where it goes, leans into that, and forward when it is in a hurry.
        const bool moves = s.stage == Stage::Arrive || s.stage == Stage::Leave;
        float turn = 0;
        if (const float level = std::sqrt(heading.x * heading.x + heading.y * heading.y); moves && level > 0.3f) {
            const float most = kTurn * (1 + s.speed / 1500) * dt;
            turn = clampf(std::remainder(std::atan2(heading.y, heading.x) - s.yaw, 2 * kPi) * 1.6f * dt, -most, most);
            s.yaw = std::remainder(s.yaw + turn, 2 * kPi);
        }
        const float k = 1.4f * dt;
        s.pitch += (clampf(-(s.speed - before) / dt / 6000 - s.speed / 30000, -0.22f, 0.2f) - s.pitch) * k;
        s.roll += (clampf(-turn / dt * 0.5f, -0.4f, 0.4f) - s.roll) * k;
        s.power = s.stage == Stage::Down ? approach(s.power, 0, dt / s.orders.powerDown) : approach(s.power, 1, dt / s.orders.soundFade);
        g.world().setTransform(s.id, s.at, Axis::fromAngles(0, s.yaw * 180 / kPi, 0));
        s.turned = std::remainder(s.turned + kFanSpeed * dt * (s.stage == Stage::Down ? s.power : 1), 2 * kPi);
        hum(g, s);
        blow(g, s);
    }
    static void enter(Ship& s, Stage stage) { s.stage = stage, s.stageFor = 0; }
    void setOff(Game& g, Ship& s) {
        s.along = 0;
        const bool comes = !s.in.empty();
        s.shift = s.orders.waits && comes ? s.at - s.in.point(0) : Vec3{};
        enter(s, comes ? Stage::Arrive : Stage::Drop);
        s.wait = 0;
        g.log("drop ship " + s.name + " sets off");
    }
    // One step on a way. Gives where it leads.
    static Vec3 follow(Ship& s, const Curve& way, float distance, float factor) {
        const float left = way.length() - s.along;
        float goal = std::min(s.orders.speedAt(std::max(0.0f, distance)) * factor, kMostSpeed);
        // What is heavy does not stop like a fly.
        if (s.stage == Stage::Arrive || s.orders.powerDown > 0) goal = std::min(goal, std::sqrt(2 * kBrake * std::max(0.0f, left)));
        s.speed = std::max(kLeastSpeed, goal > s.speed ? std::min(goal, s.speed + kPush * dt) : goal);
        s.along = std::min(way.length(), s.along + s.speed * dt);
        // It may have hovered beside the start of its way.
        const float close = std::max(200.0f, std::min(way.length(), 2 * length(s.shift)));
        const float t = clampf(1 - s.along / close, 0, 1);
        s.at = way.point(s.along) + s.shift * (t * t * (3 - 2 * t));
        return way.direction(s.along);
    }

    void drop(Game& g, Ship& s) {
        s.speed = 0;
        const std::vector<ShipOrders::Cargo>& cargo = s.orders.cargo;
        s.wait -= dt;
        if (s.item < cargo.size()) {
            if (s.stageFor < kSettle || s.wait > 0) return;
            const ShipOrders::Cargo& c = cargo[s.item];
            if (c.whenClear && s.done == 0 && s.wait > -kPatience && anyLeft(g, s)) return;
            if (s.done < uint32_t(c.count)) {
                s.wait = s.orders.between;
                if (letOut(g, s, c)) ++s.done, ++s.out;
                else s.done = uint32_t(c.count);
            }
            if (s.done >= uint32_t(c.count)) ++s.item, s.done = 0;
            if (s.item >= cargo.size()) s.wait = kLinger;
            return;
        }
        if (s.wait > 0 && !cargo.empty()) return;
        if (s.leave.empty()) return;  // it stays
        s.along = 0;
        s.shift = s.at - s.leave.point(0);
        enter(s, Stage::Leave);
        g.log("drop ship " + s.name + " leaves");
    }
    static bool anyLeft(Game& g, Ship& s) {
        const auto over = [&](const std::string& name) {
            const Entity* e = g.world().find(name);
            return !e || !e->actor || e->actor->dead;
        };
        s.brought.erase(std::remove_if(s.brought.begin(), s.brought.end(), over), s.brought.end());
        return !s.brought.empty();
    }

    bool letOut(Game& g, Ship& s, const ShipOrders::Cargo& c) {
        World& w = g.world();
        const Entity* spawner = w.find(c.spawner);
        if (!spawner) return g.log("no spawner " + c.spawner + " for " + s.name), false;
        const size_t door = s.out % 3;
        const JointTag* t = s.model ? s.model->model.def.tag("_info", kDoors[door]) : nullptr;
        Man m;
        m.at = transformPoint(attitude(s.at, s.yaw, 0, 0), t ? t->offset.translation : kDoorPlaces[door]);
        m.land = landing(g, m.at, *spawner);
        const Vec3 to = g.playerFeet() - m.land;
        m.yaw = std::atan2(to.y, to.x);
        m.id = spawnFrom(w, spawner->id, m.at, Axis::fromAngles(0, m.yaw * 180 / kPi, 0));
        Entity* e = w.get(m.id);
        if (!e) return g.log("nobody comes out of " + s.name), false;
        m.name = e->name;
        if (m.land.z > m.at.z) m.at = m.land;
        s.brought.push_back(m.name);
        s.men.push_back(std::move(m));
        return true;
    }
    // The floor below, where nobody else is about to come down.
    static Vec3 landing(Game& g, Vec3 from, const Entity& spawner) {
        constexpr float kStep = 70;
        static constexpr float kAside[][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}, {1, -1}, {-1, 1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}};
        const NavMesh& nav = g.assets().nav;
        Vec3 fallback;
        bool found = false;
        for (const auto& a : kAside) {
            Vec3 top = from + Vec3{a[0] * kStep, a[1] * kStep, 0};
            TraceHit hit;
            if (!g.solids().trace(top, top - Vec3{0, 0, kDeepest}, kShotContents, hit)) continue;
            Vec3 at = hit.position + Vec3{0, 0, 1};
            if (!nav.empty()) {
                const NavHit near = nav.nearest(at, 200);
                if (!near) continue;
                if (const Vec3 d = near.position - at; d.x * d.x + d.y * d.y > 1) at = near.position + Vec3{0, 0, 4};
            }
            if (!found) found = true, fallback = at;
            const auto close = [&](Vec3 p) { return lengthSq(p - at) < 55 * 55; };
            bool taken = g.playerAlive() && close(g.playerFeet());
            for (const auto& b : g.bandits())
                if (const Entity* e = g.world().get(b->entity()); e && e->present() && !b->dead()) taken |= close(b->feet());
            if (!taken) return at;
        }
        // Nothing to stand on below it: where the spawner itself would have put him.
        return found ? fallback : Bandit::standing(g, spawner.origin);
    }

    // ---- Those on their way down. False once he is on his own.

    bool lower(Game& g, Man& m) {
        World& w = g.world();
        const Entity* e = w.get(m.id);
        if (!e || !e->active || !e->actor) return false;
        Bandit* who = g.banditAt(m.id);
        if (!who) {  // he has only just come, or is no enemy after all
            if (!e->actor->dead && ++m.waited < 60) return true;
            w.setTransform(m.id, m.land, e->axis);
            return false;
        }
        if (who->dead()) {
            g.silence(uint64_t(m.id));
            who->sit(g, m.at, m.yaw), who->stand(g);
            return false;
        }
        const CharacterModel* model = who->model();
        const std::shared_ptr<const AnimClip> clip = model && g.assets().anims ? g.assets().anims(model->model.def, kLandClip, 0) : nullptr;
        const float height = clip ? -clip->endRoot().translation.z : 0;  // that the clip itself comes down
        const float above = m.at.z - m.land.z;
        bool down = false;
        if (m.how == Fall::Free && (height < 50 || height > 1000)) m.how = Fall::Brake;
        if (m.how == Fall::Free && above <= height) {
            m.how = Fall::Clip, m.clipAt = 0;
            // From low doors there is only time for the end of it.
            while (m.clipAt < clip->seconds() && clip->root(m.clipAt * float(clip->framesPerSecond())).translation.z + height > above + 4) m.clipAt += dt;
            who->perform(g, kLandClip, false, 0.15f);
        }
        if (m.how == Fall::Clip) {
            const float frame = std::min(m.clipAt * float(clip->framesPerSecond()), float(clip->lastFrame()));
            const Vec3 left = clip->root(frame).translation - clip->endRoot().translation;
            const bool on = m.clipAt * float(clip->framesPerSecond()) < kPackOff;
            m.clipAt += dt;
            m.at.z = m.land.z + std::max(0.0f, left.z);
            const Vec3 aside{std::cos(m.yaw) * left.x - std::sin(m.yaw) * left.y, std::sin(m.yaw) * left.x + std::cos(m.yaw) * left.y, 0};
            glide(m, m.land + aside, 0.1f);
            if (on && m.clipAt * float(clip->framesPerSecond()) >= kPackOff) throwOff(g, m, *who);
            down = m.clipAt >= clip->seconds();
        } else {
            m.speed = std::min(kFallSpeed, m.speed + kFallGain * dt);
            if (m.how == Fall::Brake) m.speed = std::min(m.speed, std::sqrt(kLandSpeed * kLandSpeed + 2 * 700 * std::max(0.0f, above)));
            m.at.z = std::max(m.land.z, m.at.z - m.speed * dt);
            glide(m, m.land, 0.02f);
            who->perform(g, kFallClip, true, 0.1f);
            down = m.at.z <= m.land.z;
        }
        who->sit(g, m.at, m.yaw);
        if (!down) return true;
        g.silence(uint64_t(m.id));
        who->stand(g);
        if (g.playerAlive() && length(g.playerFeet() - m.at) < 3500) who->hear(g, g.playerFeet());
        g.log(m.name + " has landed");
        return false;
    }
    static void glide(Man& m, Vec3 to, float share) {
        const Vec3 d = to - m.at;
        m.at.x += d.x * share, m.at.y += d.y * share;
        if (m.at.z - m.land.z < 5) m.at.x = to.x, m.at.y = to.y;
    }

    void throwOff(Game& g, const Man& m, Bandit& who) {
        Pack p;
        for (const auto& s : ships_)
            if (!s->orders.pack.empty() && who.tag(s->orders.pack, "torso", p.at)) {
                p.floor = m.land.z + 8;
                if (packs_.size() >= 12) packs_.erase(packs_.begin());
                packs_.push_back(p);
                g.puff(m.land + Vec3{0, 0, 10}, {0, 0, 20}, 90, {0.4f, 0.36f, 0.3f, 0.35f}, 1);
                return;
            }
    }

    // ---- How it sounds and looks.

    void hum(Game& g, const Ship& s) const {
        const float fast = clampf(s.speed / 3000, 0, 1), left = s.stage == Stage::Leave && s.orders.powerDown <= 0 ? (s.leave.length() - s.along) / std::max(1.0f, s.speed) : 1e9f;
        const float loud = std::min(s.power, clampf(left / s.orders.soundFade, 0, 1));
        if (loud < 0.004f) return;
        const float db = 20 * std::log10(loud);
        for (size_t i = 0; i < s.orders.engines.size(); ++i) {
            const ShipOrders::Engine& x = s.orders.engines[i];
            g.hum(kHumKey + uint64_t(s.id) * 8 + i, x.sound, s.at, db + x.minVolume + (x.maxVolume - x.minVolume) * fast, x.minPitch + (x.maxPitch - x.minPitch) * fast);
        }
    }
    void blow(Game& g, Ship& s) const {
        if (s.orders.dust <= 0 || s.speed > 700 || s.stage == Stage::Down || (s.dustFor -= dt) > 0) return;
        s.dustFor = std::max(0.12f, s.orders.dust);
        if (lengthSq(g.playerFeet() - s.at) > kDustSight * kDustSight) return;
        if ((s.groundFor -= s.dustFor) <= 0) {
            TraceHit hit;
            s.groundFor = 0.6f;
            if ((s.grounded = g.solids().trace(s.at, s.at - Vec3{0, 0, kDustHeight}, kShotContents, hit))) s.ground = hit.position.z;
        }
        if (!s.grounded) return;
        const float way = g.random(0, 2 * kPi), out = g.random(150, 550), much = 1 - (s.at.z - s.ground) / kDustHeight;
        const Vec3 d{std::cos(way), std::sin(way), 0};
        g.puff(Vec3{s.at.x, s.at.y, s.ground + 25} + d * out, d * 260 + Vec3{0, 0, 25}, 190, {0.42f, 0.37f, 0.3f, 0.32f * much}, 1.5f);
    }

    Mat4 placed(const Ship& s, float ahead) const {
        const float t = float(s.stageFor + ahead * dt), still = clampf(1 - s.speed / 600, 0, 1) * s.power;
        const Vec3 bob{0, 0, std::sin(t * 1.1f) * 7 * still};
        return attitude(lerp(s.before, s.at, ahead) + bob, s.yawBefore + std::remainder(s.yaw - s.yawBefore, 2 * kPi) * ahead, s.pitch + std::sin(t * 0.8f) * 0.012f * still,
                        s.roll + std::sin(t * 0.63f) * 0.018f * still);
    }
    void show(Game&, const Ship& s, DynamicFrame& frame, float ahead) {
        if (!s.model || s.model->mesh == kNone) return;
        const Skeleton& skeleton = s.model->model.skeleton;
        pose_ = skeleton.bind;
        for (const int fan : s.fans)
            if (fan >= 0) share_.assign(1, {fan, 1}), turnJoints(skeleton, pose_, share_, axisAngle({0, 0, 1}, s.turned));
        modelMatrices(skeleton, pose_, joints_);
        skinningPalette(skeleton, joints_, palette_);
        frame.pose(frame.add(s.model->mesh, placed(s, ahead)), palette_.data(), palette_.size());
    }
    void showPack(Game& g, const Man& m, const Ship& s, DynamicFrame& frame) const {
        Bandit* who = g.banditAt(m.id);
        if (!who || who->dead()) return;
        const float rate = 30, frameNow = m.how == Fall::Clip ? m.clipAt * rate : 0;
        Mat4 at;
        if (frameNow < kPackOff && pack_ != kNone && who->tag(s.orders.pack, "torso", at)) frame.add(pack_, at);
        // The jets, which only burn to brake.
        const uint32_t light = g.assets().effects.glow;
        if (light == kNone || m.how == Fall::Free || frameNow > kJetsOff) return;
        const Vec3 eye = g.view().eye;
        for (const char* side : {"fx_jetpack_left", "fx_jetpack_right"}) {
            if (!who->tag("_info", side, at)) continue;
            const Vec3 from = transformPoint(at, {}), to = eye - from;
            const float yaw = std::atan2(to.y, to.x), up = std::atan2(to.z, std::sqrt(to.x * to.x + to.y * to.y));
            for (int i = 0; i < 3; ++i) {
                const float size = 26 - float(i) * 6;
                frame.add(light, attitude(from - Vec3{0, 0, 8 + 13.0f * float(i)}, yaw, up, 0) * Mat4::scale({1, size, size})).tint = {0.6f, 0.75f, 1, 0.8f - 0.2f * float(i)};
            }
        }
    }

    std::vector<std::unique_ptr<Ship>> ships_;  // none is ever taken out: its sounds are named by reference
    std::vector<Ship> saved_;
    std::vector<Pack> packs_;
    uint32_t pack_ = kNone;
    bool started_ = false;
    Missing missing_;
    Pose pose_;
    std::vector<JointShare> share_;
    std::vector<JointMatrix> joints_, palette_;
};

}  // namespace

float ShipOrders::speedAt(float distance) const {
    if (speeds.empty()) return 0.5f * kTableUnit;
    for (size_t i = 1; i < speeds.size(); ++i) {
        const auto& [a, slow] = speeds[i - 1];
        const auto& [b, fast] = speeds[i];
        if (distance < b) return (slow + (fast - slow) * clampf((distance - a) / std::max(1.0f, b - a), 0, 1)) * kTableUnit;
    }
    return speeds.back().second * kTableUnit;
}

ShipOrders readShip(DeclLibrary& decls, const Field& f) {
    ShipOrders o;
    o.model = f.text("renderModelInfo.model");
    for (const Field* s : f.list("splines")) {
        const bool in = s->text("type") == "DPST_STARTSPLINE";
        (in ? o.inName : o.outName) = s->text("spline");
        (in ? o.inSpeed : o.outSpeed) = sane(*s, "speed", 1, 0.01f, 50);
    }
    for (const Field* s : f.list("speedTable")) {
        const float at = sane(*s, "distance", -1, 0, 1e6f), speed = sane(*s, "speed", -1, 0, 100);
        if (at >= 0 && speed >= 0 && o.speeds.size() < 32 && (o.speeds.empty() || at > o.speeds.back().first)) o.speeds.emplace_back(at, speed);
    }
    for (const Field* c : f.list("cargo"))
        if (!c->text("targetSpawn").empty() && o.cargo.size() < 32) o.cargo.push_back({c->text("targetSpawn"), int(sane(*c, "count", 1, 1, 12)), c->boolean("waitTillClear")});
    for (const Field* s : f.list("dropShipSound"))
        if (!s->text("sound").empty() && o.engines.size() < 8)
            o.engines.push_back({s->text("sound"), sane(*s, "minPitch", 0, -48, 48), sane(*s, "maxPitch", 0, -48, 48), sane(*s, "minVolume", 0, -60, 12), sane(*s, "maxVolume", 0, -60, 12)});
    if (const Field* pack = decls.find("inventoryitem", f.text("jetPack.inventoryDecl"))) o.pack = lowerName(pack->text("edit.thirdPersonStatic"));
    o.between = sane(f, "timeBetweenDrops", 1, 0.1f, 60);
    if (const Field* fx = f.child("groundFX"); fx && fx->block) o.dust = sane(*fx, "secBetweenAdd", 0.1f, 0.02f, 60);
    o.soundFade = std::max(0.3f, sane(f, "soundFadeTime", 1, 0, 60));
    if (f.boolean("powerDownAtEndOfSpline")) o.powerDown = std::max(0.5f, sane(f, "timeToPowerDown", 5, 0, 120));
    o.waits = f.boolean("startOffHovering");
    return o;
}

void wishDropShip(const std::string& className, const Field& fields, DeclLibrary& decls, AssetWishes& out) {
    if (className != "idDropShip") return;
    const ShipOrders o = readShip(decls, fields);
    if (!o.model.empty()) out.models.insert(lowerName(o.model));
    if (!o.pack.empty()) out.props.insert(o.pack);
}

std::unique_ptr<GamePart> makeDropShipPart() { return std::make_unique<DropShipPart>(); }

}  // namespace rage::game
