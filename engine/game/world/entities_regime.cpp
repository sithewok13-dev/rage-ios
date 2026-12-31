// Signals from here, see entities_effects.cpp:
//   "power on", "power off"     a tile, core, turret or volume gets or loses its power
//   "lasers on", "lasers off"   a gate
//   "screen"                    a screen shows something else; value = ScreenLogic::State
//   "screen set off"            what it shows may start something
#include "engine/game/world/entities_regime.h"

#include <algorithm>

#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

using Type = Event::Type;

enum Token : int { kPassOff, kPassOn, kBack, kDark };

double millis(const Field& f, const char* key, double fallback) { return double(clampf(float(f.number(key, fallback)), 0, 600000)) / 1000; }

// idVolume_RegimeRegenerate: those who fight there recover while it has power. How fast is a guess.
class RegenerateLogic : public PoweredLogic {
    static constexpr float kPerSecond = 25;
    void spawn(World& world, Entity& self) override {
        PoweredLogic::spawn(world, self);
        world.useClip(self);
    }
    void switched(World& world, Entity& self, EntityId activator) override {
        world.activateByName(self.fields.text("baseEntity"), activator);  // the effect that shows it
    }
    void touch(World& world, Entity&, EntityId who) override {
        Entity& e = *world.get(who);
        if (!powered() || !e.actor || e.actor->kind != ActorKind::Ai || e.actor->dead) return;
        e.actor->health = std::min(e.actor->maxHealth, e.actor->health + kPerSecond / kTicksPerSecond);
    }
};

// powerSpinner: the cap of a core. It turns for as long as the core has power, and slows down after that. The scripts
// start all of them as the level begins.
class SpinnerLogic : public EntityLogic {
    static constexpr float kFull = 360, kChange = 360 / 2.0f;  // degrees per second, and per second squared
    void activate(World&, Entity&, EntityId) override { on_ = !on_; }
    void tick(World& world, Entity& self) override {
        const float dt = 1.0f / kTicksPerSecond;
        speed_ = on_ ? std::min(kFull, speed_ + kChange * dt) : std::max(0.f, speed_ - kChange * dt);
        if (speed_ <= 0 || !self.present()) return;
        Axis a = Axis::fromAngles(0, speed_ * dt, 0) * self.axis;
        a.x = normalize(a.x), a.y = normalize(a.y - a.x * dot(a.x, a.y)), a.z = cross(a.x, a.y);
        world.setTransform(self.id, self.origin, a);
    }
    void state(StateIo& io) override { io.io(on_), io.io(speed_); }
    bool on_ = true;
    float speed_ = kFull;
};

// A function of a script that sets a screen when it is called.
class ScreenOffLogic : public EntityLogic {
public:
    explicit ScreenOffLogic(const char* screen) : screen_(screen) {}

private:
    void called(World& world, Entity&, EntityId) override {
        Entity* e = world.find(screen_);
        if (ScreenLogic* s = screenOf(e)) s->enableInteract(world, *e, false);
    }
    const char* screen_;
};

template <class T, class... Args>
World::Factory make(Args... args) {
    return [=] { return std::make_unique<T>(args...); };
}

template <class T>
T* logicOf(Entity* e) {
    return e && e->active ? dynamic_cast<T*>(e->logic.get()) : nullptr;
}

}  // namespace

bool isEmp(World& world, const std::string& damage) {
    const Field* d = damage.empty() ? nullptr : world.decls().find("damage", damage);
    return d && d->text("edit.damageTypes").find("DAMAGETYPE_EMP") != std::string::npos;
}

RegimeTileLogic* tileOf(Entity* e) { return logicOf<RegimeTileLogic>(e); }
LaserGateLogic* laserGateOf(Entity* e) { return logicOf<LaserGateLogic>(e); }
PoweredLogic* poweredOf(Entity* e) { return logicOf<PoweredLogic>(e); }
ScreenLogic* screenOf(Entity* e) { return logicOf<ScreenLogic>(e); }

// ---- Tiles.

void RegimeTileLogic::spawn(World& world, Entity& self) {
    const Field& f = self.fields;
    on_ = !f.boolean("startOff");
    if (!on_) self.hidden = true;
    health_ = float(f.number("maxHealth", 70));
    if (f.boolean("damageable")) world.useStrikes(self, {{-32, -32, 0}, {32, 32, 128}});
}

void RegimeTileLogic::state(StateIo& io) { io.io(on_), io.io(cut_), io.io(health_); }

bool RegimeTileLogic::struck(World& world, Entity& self, const Strike& s) {
    if (!on_) return false;
    // An EMP is made for it: one is enough, however much it holds. The strongest of them does less harm than a power supply takes.
    // That one is enough is what players remember, two of them; the data only tell it apart from other harm.
    const bool emp = isEmp(world, s.damage);
    const float scale = emp ? 1 : float(self.fields.number("nonEMPDamageScale", 1));
    if (!(scale > 0) || !(s.amount > 0)) return false;
    health_ = emp ? 0 : health_ - s.amount * scale;
    if (health_ <= 0) setPower(world, self, false, s.by);
    return true;
}

// Relays switch it, tiles do not come this way.
void RegimeTileLogic::activate(World& world, Entity& self, EntityId activator) { setPower(world, self, !on_, activator); }

void RegimeTileLogic::setPower(World& world, Entity& self, bool on, EntityId activator, bool byNet) {
    if (byNet) cut_ = !on;
    if (on_ == on) return;
    on_ = on;
    const Field& f = self.fields;
    world.emit(Type::Signal, self.id, activator, on ? "power on" : "power off");
    if (const std::string s = f.text(on ? "sndReactivate" : "sndPowerDown"); !s.empty()) world.emit(Type::DoorSound, self.id, activator, s);
    world.after(self, millis(f, "propogationDelay", 150), on ? kPassOn : kPassOff, activator);
    if (on) {
        health_ = float(f.number("maxHealth", 70));
        world.setHidden(self.id, false);
        return;
    }
    // What is drawn of most is the glow alone.
    if (f.boolean("shouldFadeOnActivate", true)) world.after(self, millis(f, "fadeTime", 0), kDark, activator);
    if (const double back = f.number("powerDownTime", 5000); back >= 0 && !cut_) world.after(self, back / 1000, kBack, activator);
}

void RegimeTileLogic::timer(World& world, Entity& self, int token, EntityId activator) {
    switch (token) {
    case kPassOff:
    case kPassOn:
        for (const std::string& t : self.targets) {
            Entity* e = world.find(t);
            if (!e) continue;
            if (RegimeTileLogic* tile = tileOf(e)) tile->setPower(world, *e, token == kPassOn, activator, true);
            else if (PoweredLogic* load = poweredOf(e)) load->supply(world, *e, token == kPassOn, activator);
            else world.activate(e->id, activator);
        }
        break;
    case kBack:
        if (!cut_) setPower(world, self, true, activator);
        break;
    case kDark:
        if (!on_) world.setHidden(self.id, true);
        break;
    default: break;
    }
}

// ---- Gates.

void LaserGateLogic::spawn(World& world, Entity& self) {
    const Field& f = self.fields;
    on_ = f.boolean("startsOn", true);
    for (const Field* b : f.list("laserEndPoints"))
        if (const Beam beam{b->vector("point1"), b->vector("point2")}; beams_.size() < 64 && isFinite(beam.a) && isFinite(beam.b)) beams_.push_back(beam);
    if (const Field* d = world.decls().find("lasergate", f.text("laserGateInfo"))) {
        each_ = float(millis(*d, "edit.timeBetweenPoweringUpBeams", 100)), rise_ = float(millis(*d, "edit.beamPowerUpTime", 100));
        onSound_ = d->text("edit.activationSound"), offSound_ = d->text("edit.deactivationSound"), passSound_ = d->text("edit.gatePassThroughSound");
    }
}

void LaserGateLogic::state(StateIo& io) { io.io(on_), io.io(since_); }

void LaserGateLogic::activate(World& world, Entity& self, EntityId) { setPower(world, self, !on_); }

void LaserGateLogic::setPower(World& world, Entity& self, bool on) {
    if (on_ == on) return;
    on_ = on;
    since_ = world.tick();
    world.emit(Type::Signal, self.id, kNoEntity, on ? "lasers on" : "lasers off");
    if (const std::string& s = on ? onSound_ : offSound_; !s.empty()) world.emit(Type::DoorSound, self.id, kNoEntity, s);
}

float LaserGateLogic::strength(const World& world, size_t beam) const {
    if (!on_ || beam >= beams_.size()) return 0;
    if (since_ == 0) return 1;  // as the level began
    const float t = float(world.tick() - std::min(world.tick(), since_)) / kTicksPerSecond - each_ * float(beam);
    return clampf(t / std::max(rise_, 0.001f), 0, 1);
}

bool LaserGateLogic::crossed(const Entity& self, Vec3 from, Vec3 to) const {
    if (beams_.empty()) return false;
    Aabb all;
    for (const Beam& b : beams_) all.add(b.a), all.add(b.b);
    const Vec3 a = self.axis.toLocal(from - self.origin), b = self.axis.toLocal(to - self.origin), size = all.max - all.min;
    // Which way it faces shows in where the beams end.
    const int thin = size.x < size.y ? 0 : 1, wide = 1 - thin;
    const float middle = (all.min[thin] + all.max[thin]) / 2, u = a[thin] - middle, v = b[thin] - middle;
    if ((u > 0) == (v > 0)) return false;
    const Vec3 at = lerp(a, b, u / (u - v));
    return at[wide] >= all.min[wide] && at[wide] <= all.max[wide] && at.z >= all.min.z - 90 && at.z <= all.max.z;
}

// ---- Power for others.

void PoweredLogic::spawn(World&, Entity& self) { on_ = !self.fields.boolean("startOff"); }

void PoweredLogic::activate(World& world, Entity& self, EntityId activator) { set(world, self, on_, !on_, activator); }

void PoweredLogic::supply(World& world, Entity& self, bool on, EntityId activator) { set(world, self, supplied_, on, activator); }

void PoweredLogic::set(World& world, Entity& self, bool& what, bool to, EntityId activator) {
    const bool before = powered();
    what = to;
    if (powered() == before) return;
    world.emit(Type::Signal, self.id, activator, before ? "power off" : "power on");
    switched(world, self, activator);
}

// ---- Screens.

void ScreenLogic::spawn(World&, Entity& self) {
    const std::string s = self.fields.text("initialState");
    state_ = s == "INIT_STATE_READY" ? State::Ready : s == "INIT_STATE_STANDBY" ? State::Standby : s == "INIT_STATE_OFFLINE" ? State::Offline : State::Online;
    usable_ = self.fields.boolean("usable");
}

void ScreenLogic::state(StateIo& io) { io.enumeration(state_, State::Offline), io.io(usable_); }

void ScreenLogic::moveToState(World& world, Entity& self, State s) {
    if (state_ == s) return;
    state_ = s;
    world.emit(Type::Signal, self.id, kNoEntity, "screen", {}, float(s));
}

void ScreenLogic::enableInteract(World& world, Entity& self, bool on) {
    usable_ = on;
    moveToState(world, self, on ? State::Ready : State::Offline);
}

// Wakes it up. One that is in use, or done, has nothing to wait for.
void ScreenLogic::activate(World& world, Entity& self, EntityId by) {
    world.emit(Type::Signal, self.id, by, "screen set off");
    if (state_ == State::Standby || state_ == State::Offline) moveToState(world, self, State::Ready);
}

const char* ScreenLogic::prompt(World&, const Entity&) { return usable() ? "Use" : nullptr; }

// Once: scripts make it ready again where it is for using more often.
void ScreenLogic::use(World& world, Entity& self, EntityId user) {
    if (!usable()) return;
    moveToState(world, self, State::Online);
    if (const std::string s = self.fields.text("triggeredSound"); !s.empty()) world.emit(Type::DoorSound, self.id, user, s);
    world.activateByName(self.fields.text("target"), user);
}

void registerRegimeClasses(World& w) {
    w.registerClass("idRegimeTile", make<RegimeTileLogic>());
    w.registerClass("idLaserGate", make<LaserGateLogic>());
    w.registerClass("idVolume_RegimeRegenerate", make<RegenerateLogic>());
    w.registerClass("idTurret", make<PoweredLogic>());
    w.registerClass("idGuiEntity", make<ScreenLogic>());
    w.registerScript("powerSpinner", make<SpinnerLogic>());
    w.registerScript("changeCellGui_offline", make<ScreenOffLogic>("func_gui_14"), "prison");
    w.registerScript("changeMarshallCellGui_offline", make<ScreenOffLogic>("func_gui_12"), "prison");
    w.registerScript("changeGateGui_offline", make<ScreenOffLogic>("func_gui_13"), "prison");
}

}  // namespace rage::game
