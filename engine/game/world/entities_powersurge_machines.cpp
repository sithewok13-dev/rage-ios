// The machines of the power plant: its lift, levers, electric boxes, pistons, cutters, the gate and the great switch, and
// the functions of its script that belong to them. Every name is registered for that level only. The names of entities
// in here are those that the script of the level names itself; distances and times are its too, unless a comment says
// that they are a guess.
//
// Its people are not here: what they are told to do comes as a signal. Signals from here, besides those of the others:
//   "light on", "light off"     an idLight changes within `value` seconds; until then and after, hidden says which it is
//   "volume"                    a sound that plays fades; text2 = "decibels seconds"
//   "throw"                     an idProp_Moveable flies off; text2 = its speed as "x y z"
//   "animation"                 somebody plays text2
//   "let go"                    somebody who hung on a rail is free, and wants the player
//   "hold player"               value 1: he cannot move; 0: he can again
//   "spare player"              value 1: nothing hurts him; 0: as always
//   "fade out", "fade in"       the picture goes black, or comes back, within `value` seconds
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "engine/game/world/entities.h"
#include "engine/game/world/entities_common2.h"
#include "engine/game/world/entities_spawn.h"

namespace rage::game {
namespace {

using Type = Event::Type;

constexpr const char* kMap = "power_surge";
constexpr float kSettle = 2.0f / kTicksPerSecond;  // after which a mover has arrived, however things are rounded
constexpr float kSoon = 1.0f / kTicksPerSecond;    // for what is done as the level begins, but not again after loading

// ---- What the scripts do with things.

float toDegrees(float rad) { return rad * 180 / kPi; }

struct Angles {
    float pitch, yaw, roll;
};
Angles anglesOf(const Axis& a) {
    const float pitch = toDegrees(std::asin(clampf(-a.x.z, -1, 1)));
    if (std::fabs(a.x.z) > 0.9999f) return {pitch, toDegrees(std::atan2(-a.y.x, a.y.y)), 0};
    return {pitch, toDegrees(std::atan2(a.x.y, a.x.x)), toDegrees(std::atan2(a.y.z, a.z.z))};
}

struct Times {
    float move = -1, accelerate = 0, decelerate = 0;  // move < 0: as the fields of the mover say
};

MoverLogic* timed(Entity* e, const Times& t) {
    MoverLogic* m = moverOf(e);
    if (!m) return nullptr;
    const Field& f = e->fields;
    if (t.move >= 0) m->setTimes(t.move, t.accelerate, t.decelerate);
    else m->setTimes(float(f.number("move_time", 1)), float(f.number("acceltime")), float(f.number("deceltime")));
    return m;
}
float ownTime(const Entity* e) { return e ? clampf(float(e->fields.number("move_time", 1)), 0, 600) : 0; }

bool boundTurning(World& world, const Entity& e) { return e.bindTurns && world.get(e.bindParent); }

// Turns by adding to the angles, as the scripts mean it: roll is about its own x axis, yaw about that of what it hangs on.
// A mover turns about the axes of the latter. When none of them fits, the way there is not quite the straight one.
void turn(World& world, Entity& e, float pitch, float yaw, float roll, const Times& times) {
    MoverLogic* m = timed(&e, times);
    if (!m) return;
    const Axis from = boundTurning(world, e) ? e.bindAxis : e.axis;
    const Angles a = anglesOf(from);
    if (pitch == 0 && roll == 0) return m->rotateBy(world, e, 0, yaw, 0);
    if (yaw == 0 && (pitch == 0 || roll == 0)) {
        const Vec3 about = roll != 0 ? from.x : Vec3{-std::sin(radians(a.yaw)), std::cos(radians(a.yaw)), 0};
        const float by = roll != 0 ? roll : pitch;
        if (std::fabs(about.x) > 0.999f) return m->rotateBy(world, e, 0, 0, about.x > 0 ? by : -by);
        if (std::fabs(about.y) > 0.999f) return m->rotateBy(world, e, about.y > 0 ? by : -by, 0, 0);
        if (std::fabs(about.z) > 0.999f) return m->rotateBy(world, e, 0, about.z > 0 ? by : -by, 0);
    }
    const Axis back{{from.x.x, from.y.x, from.z.x}, {from.x.y, from.y.y, from.z.y}, {from.x.z, from.y.z, from.z.z}};
    const Angles d = anglesOf(Axis::fromAngles(a.pitch + pitch, a.yaw + yaw, a.roll + roll) * back);
    m->rotateBy(world, e, d.pitch, d.yaw, d.roll);
}

// Directions that movers are sent in; those of something bound are meant within what it hangs on.
enum class Way : uint8_t { Up, Forward, Left, OwnLeft };

void moveAlong(World& world, Entity& e, Way way, float distance, const Times& times) {
    MoverLogic* m = timed(&e, times);
    if (!m || !std::isfinite(distance)) return;
    const Entity* p = world.get(e.bindParent);
    const Axis& own = p ? e.bindAxis : e.axis;
    const float yaw = radians(anglesOf(own).yaw);
    Vec3 to{0, 0, 1};
    if (way == Way::Forward) to = {std::cos(yaw), std::sin(yaw), 0};
    if (way == Way::Left) to = {-std::sin(yaw), std::cos(yaw), 0};
    if (way == Way::OwnLeft) to = own.y;
    m->moveTo(world, e, e.origin + (p ? p->axis.toWorld(to) : to) * distance);
}

void switchLight(World& world, Entity* e, bool on, float seconds) {
    if (!e) return;
    world.setHidden(e->id, !on);
    world.emit(Type::Signal, e->id, kNoEntity, on ? "light on" : "light off", {}, seconds);
}

// A trigger that waits for its first activation is not enabled until then, which is what enabling it comes to.
void enable(World& world, const Entity* e) {
    if (!e) return;
    world.setHidden(e->id, false);
    if (e->logic && e->logic->idle()) world.activate(e->id, world.player());
}
void disable(World& world, const Entity* e) {
    if (e) world.setHidden(e->id, true);
}

// Ends a sound that may still be heard. The scripts fade them, or start them again to that end.
void quiet(World& world, const Entity* e) {
    if (!e) return;
    if (e->fields.text("parms.soundShaderFlags").find("SSF_LOOPING") != std::string::npos) world.activate(e->id, world.player());
    else world.emit(Type::SoundStop, e->id);
}

// `turns`: also with the turns of the other.
void hang(World& world, Entity* e, const Entity* on, bool turns) {
    if (!e || !on) return;
    e->bindTurns = turns;
    world.bind(e->id, on->id);
}

bool aliveAi(const Entity* e) { return e && e->active && e->actor && e->actor->kind == ActorKind::Ai && !e->actor->dead; }

// The entity that a name of a script stands for: ".x" is the one in scriptObject.x, empty the one with the script.
Entity* resolve(World& world, Entity& self, const std::string& name) {
    if (name.empty()) return &self;
    return world.find(name[0] == '.' ? self.fields.text("scriptObject" + name) : name);
}

struct Act {
    enum What : uint8_t {
        Show, Hide, Remove, Fire, Quiet, Targets, Sound, LightOn, LightOff, MoveTo, Move, Turn, Enable, Disable, Allow, Forbid, Open, Lock, Close, Unbind, Say, Signal, Step, Play,
    };
    float at = 0;
    What what = Fire;
    std::string on = {}, text = {};
    float x = 0, y = 0, z = 0;  // Move: x; Turn: pitch, yaw, roll; lights and signals: x
    Times times = {};
    int n = 0;  // Move: the way; Step, Play: which
};

// What a script does one after the other, with the pauses between.
class Program {
public:
    Program& wait(float s) { return now_ += s, *this; }
    Program& arrive(float s) { return wait(s + kSettle); }
    Program& show(std::string on) { return add(Act::Show, std::move(on)); }
    Program& hide(std::string on) { return add(Act::Hide, std::move(on)); }
    Program& remove(std::string on) { return add(Act::Remove, std::move(on)); }
    Program& fire(std::string on) { return add(Act::Fire, std::move(on)); }
    Program& quiet(std::string on) { return add(Act::Quiet, std::move(on)); }
    Program& targets(std::string of) { return add(Act::Targets, std::move(of)); }
    Program& sound(std::string on, std::string what) { return add(Act::Sound, std::move(on), std::move(what)); }
    Program& light(std::string on, bool lit, float seconds) { return add(lit ? Act::LightOn : Act::LightOff, std::move(on), {}, seconds); }
    Program& moveTo(std::string on, std::string place, Times t = {}) { return add(Act::MoveTo, std::move(on), std::move(place), 0, 0, 0, t); }
    Program& move(std::string on, Way way, float distance, Times t = {}) { return add(Act::Move, std::move(on), {}, distance, 0, 0, t, int(way)); }
    Program& turn(std::string on, float pitch, float yaw, float roll, Times t = {}) { return add(Act::Turn, std::move(on), {}, pitch, yaw, roll, t); }
    Program& enable(std::string on) { return add(Act::Enable, std::move(on)); }
    Program& disable(std::string on) { return add(Act::Disable, std::move(on)); }
    Program& activatable(std::string on, bool yes) { return add(yes ? Act::Allow : Act::Forbid, std::move(on)); }
    Program& open(std::string door, std::string by = "player1") { return add(Act::Open, std::move(door), std::move(by)); }
    Program& lock(std::string door) { return add(Act::Lock, std::move(door)); }
    Program& close(std::string door) { return add(Act::Close, std::move(door)); }
    Program& unbind(std::string on) { return add(Act::Unbind, std::move(on)); }
    Program& say(std::string who, std::string line) { return add(Act::Say, std::move(who), std::move(line)); }
    Program& signal(std::string on, std::string what, float value) { return add(Act::Signal, std::move(on), std::move(what), value); }
    Program& step(int n) { return add(Act::Step, {}, {}, 0, 0, 0, {}, n); }
    Program& play(int program) { return add(Act::Play, {}, {}, 0, 0, 0, {}, program); }  // at the same time
    const std::vector<Act>& acts() const { return acts_; }

private:
    Program& add(Act::What what, std::string on, std::string text = {}, float x = 0, float y = 0, float z = 0, Times t = {}, int n = 0) {
        acts_.push_back({now_, what, std::move(on), std::move(text), x, y, z, t, n});
        return *this;
    }
    float now_ = 0;
    std::vector<Act> acts_;
};

// Plays programs. Timers carry them, so that they go on after loading: a program must come out the same every time.
class ProgramLogic : public EntityLogic {
    static constexpr int kActs = 14, kDirect = 1 << 24;

protected:
    // Fills in programs_ if they depend on the fields.
    virtual void build(World&, Entity&) {}
    virtual void step(World&, Entity&, int) {}
    // Once in the life of the level, just after it has begun; also in one that was saved when this was not here yet.
    virtual bool begins() const { return false; }
    virtual void begin(World&, Entity&) {}

    void spawn(World& world, Entity& self) override { build(world, self); }
    void start(World& world, Entity& self) override {
        // So that hidden says of every light that is switched whether it is on.
        for (const Program& p : programs_)
            for (const Act& a : p.acts())
                if (a.what == Act::LightOn || a.what == Act::LightOff) lightBegins(resolve(world, self, a.on));
        if (begins()) later(world, self, kSoon, kBegin);
    }
    static void lightBegins(Entity* e) {
        if (e && e->className == "idLight" && e->fields.boolean("startOff")) e->hidden = true;
    }
    void resumed(World& world, Entity& self) override {
        if (begins() && !begun_) later(world, self, kSoon, kBegin);
    }
    void timer(World& world, Entity& self, int token, EntityId) override {
        if (token & kDirect) {
            token &= ~kDirect;
            if (token != kBegin) return step(world, self, token);
            if (!begun_) begun_ = true, begin(world, self);
            return;
        }
        const size_t p = size_t(token) >> kActs, i = size_t(token) & ((1u << kActs) - 1);
        if (token >= 0 && p < programs_.size() && i < programs_[p].acts().size()) perform(world, self, programs_[p].acts()[i]);
    }
    void later(World& world, Entity& self, float seconds, int step) { world.afterScript(self, double(seconds), step | kDirect, kNoEntity); }
    void play(World& world, Entity& self, int program) {
        if (program < 0 || size_t(program) >= programs_.size()) return;
        const std::vector<Act>& acts = programs_[size_t(program)].acts();
        for (size_t i = 0; i < std::min(acts.size(), size_t(1) << kActs) && self.active; ++i) {
            if (acts[i].at > 0) world.afterScript(self, double(acts[i].at), program << kActs | int(i), kNoEntity);
            else perform(world, self, acts[i]);
        }
    }

    // What a subclass keeps. An entity that was saved when it had no script has only its last flag left, one byte; ours
    // always write more than that.
    void state(StateIo& io) final {
        if (io.reading() && io.left() <= 1) return;
        io.io(begun_), io.io(kept_);
        keep(io);
    }
    virtual void keep(StateIo&) {}

    std::vector<Program> programs_;

private:
    static constexpr int kBegin = kDirect - 1;

    void perform(World& world, Entity& self, const Act& a) {
        if (a.what == Act::Step) return step(world, self, a.n);
        if (a.what == Act::Play) return play(world, self, a.n);
        Entity* e = resolve(world, self, a.on);
        if (!e) return;
        switch (a.what) {
            case Act::Show: world.setHidden(e->id, false); break;
            case Act::Hide: world.setHidden(e->id, true); break;
            case Act::Remove: world.remove(e->id); break;
            case Act::Fire: world.activate(e->id, world.player()); break;
            case Act::Quiet: quiet(world, e); break;
            case Act::Targets: world.activateTargets(*e, world.player()); break;
            case Act::Sound: world.emit(Type::DoorSound, e->id, world.player(), a.text); break;
            case Act::LightOn: switchLight(world, e, true, a.x); break;
            case Act::LightOff: switchLight(world, e, false, a.x); break;
            case Act::MoveTo:
                if (const Entity* to = resolve(world, self, a.text))
                    if (MoverLogic* m = timed(e, a.times)) m->moveTo(world, *e, to->origin);
                break;
            case Act::Move: moveAlong(world, *e, Way(a.n), a.x, a.times); break;
            case Act::Turn: turn(world, *e, a.x, a.y, a.z, a.times); break;
            case Act::Enable: enable(world, e); break;
            case Act::Disable: disable(world, e); break;
            case Act::Allow: e->activatable = true; break;
            case Act::Forbid: e->activatable = false; break;
            case Act::Open:
                if (DoorLogic* d = doorOf(e)) {
                    const Entity* by = world.find(a.text);
                    const EntityId made = by ? lastSpawned(world, by->id) : kNoEntity;
                    d->setLocked(world, *e, false);
                    d->open(world, *e, made != kNoEntity ? made : by ? by->id : kNoEntity);
                }
                break;
            case Act::Lock:
                if (DoorLogic* d = doorOf(e)) d->setLocked(world, *e, true);
                break;
            case Act::Close:
                if (DoorLogic* d = doorOf(e)) d->close(world, *e);
                break;
            case Act::Unbind: world.unbind(e->id); break;
            case Act::Say: world.emit(Type::Signal, e->id, kNoEntity, "voice", a.text); break;
            case Act::Signal: world.emit(Type::Signal, e->id, kNoEntity, a.text, {}, a.x); break;
            case Act::Step: case Act::Play: break;
        }
    }
    bool begun_ = false;
    bool kept_ = true;  // only makes the state longer than one byte
};

// A function of the script that is one program.
class FunctionLogic : public ProgramLogic {
public:
    explicit FunctionLogic(Program p) { programs_.push_back(std::move(p)); }
    void called(World& world, Entity& self, EntityId) override { play(world, self, 0); }
};

float param(const Entity& self, const char* key, float lo, float hi, float fallback = 0) {
    return clampf(float(self.fields.number(std::string("scriptObject.") + key, double(fallback))), lo, hi);
}
bool flag(const Entity& self, const char* key) { return self.fields.boolean(std::string("scriptObject.") + key); }

template <class T>
T* scriptOf(Entity* e) {
    return e && e->active ? dynamic_cast<T*>(e->script.get()) : nullptr;
}
template <class T, class F>
void eachScript(World& world, F&& f) {
    for (size_t i = 0; i < world.entities().size(); ++i)  // may grow meanwhile
        if (Entity* own = world.get(EntityId(i)); T* s = scriptOf<T>(own)) f(*s, *own);
}

// ---- Levers.

// lever: a handle, mostly for one use, with a green and a red lamp. An enemy who is where the machine reaches makes the red
// one blink.
class LeverLogic : public ProgramLogic {
public:
    bool disabled() const { return disabled_; }
    void setDisabled(bool d) { disabled_ = d; }

private:
    enum { kOpen, kClose };
    enum Step { kOpened, kClosed, kBlink, kDark };

    void build(World&, Entity& self) override {
        disabled_ = flag(self, "bDisabled"), open_ = flag(self, "bOpen"), once_ = flag(self, "bToggleMode");
        const bool lift = flag(self, "bElevatorLever"), control = flag(self, "bControlLever");
        const float pitch = control && !lift ? 75.5f : 0, roll = lift ? 53.f : control ? 0 : -38.f;
        const Times t{0.5f, 0.5f, 0};
        programs_.resize(2);
        Program& open = programs_[kOpen].turn("", pitch, 0, roll, t);
        if (lift) open.sound("", "maps/bash_tv/slot_lever_pull");
        open.arrive(0.5f).show(".e_Green_Light").sound(".e_Green_Light", "object_event/switches/switch_05").hide(".e_Red_Light").targets("").step(kOpened);
        if (flag(self, "bReTriggerOnClose")) programs_[kClose].targets("");
        programs_[kClose].turn("", -pitch, 0, -roll, t).arrive(0.5f).hide(".e_Green_Light").sound(".e_Green_Light", "object_event/switches/switch_04").step(kClosed);
    }
    const char* prompt(World&, const Entity&) override { return disabled_ ? nullptr : "Pull the lever"; }
    void use(World& world, Entity& self, EntityId) override {
        if (disabled_) return;
        disabled_ = true;
        pull(world, self);
    }
    void activate(World& world, Entity& self, EntityId by) override {
        if (by != kNoEntity && by == world.player()) return pull(world, self);
        if (blinking_ || open_ || disabled_ || !aliveAi(world.get(by))) return;
        blinking_ = true, who_ = by;
        step(world, self, kBlink);
    }
    void pull(World& world, Entity& self) {
        if (turning_) return;
        turning_ = true;
        const bool open = open_;
        if (!open) open_ = true;
        play(world, self, open ? kClose : kOpen);
    }
    void step(World& world, Entity& self, int n) override {
        Entity* red = resolve(world, self, ".e_Red_Light");
        switch (n) {
            case kOpened:
                turning_ = false;
                if (!once_) disabled_ = false;
                break;
            case kClosed: turning_ = open_ = disabled_ = false; break;
            case kBlink: {
                if (open_) return later(world, self, 0.5f, kBlink);
                const Entity* zone = resolve(world, self, ".e_IndicatorTrigger");
                bool inside = false;
                if (zone && aliveAi(world.get(who_)))
                    for (const EntityId id : actorsIn(world, *zone)) inside |= id == who_;
                if (!inside) return void(blinking_ = false);
                if (disabled_) return later(world, self, 1, kBlink);
                lamp(world, red, true);
                later(world, self, 1, kDark);
                break;
            }
            case kDark:
                if (!red || red->hidden) return step(world, self, kBlink);
                lamp(world, red, false);
                later(world, self, 1, kBlink);
                break;
        }
    }
    static void lamp(World& world, const Entity* e, bool on) {
        if (!e) return;
        world.setHidden(e->id, !on);
        world.emit(Type::DoorSound, e->id, world.player(), on ? "object_event/switches/switch_05" : "object_event/switches/switch_04");
    }
    void keep(StateIo& io) override { io.io(disabled_), io.io(open_), io.io(turning_), io.io(blinking_), io.io(who_); }

    bool disabled_ = false, open_ = false, once_ = false, turning_ = false, blinking_ = false;
    EntityId who_ = kNoEntity;
};

// lever_flame: starts a machine that hurts those in up to five places, one place after the other. With a delay the machine
// ends by itself and the lever comes back; without, the lever ends it.
class FlameLeverLogic : public ProgramLogic {
public:
    void setDisabled(bool d) { disabled_ = d; }
    void breakDown() { broken_ = true; }  // stays down when the machine ends

private:
    enum Step { kDown, kBurn, kLit, kBack, kShut, kEnd, kRest, kBlink, kDark, kHurt };
    static constexpr int kPlaces = 5;

    void build(World&, Entity& self) override {
        open_ = flag(self, "bOpen"), disabled_ = flag(self, "bDisabled"), broken_ = flag(self, "bSpecialDisable");
        control_ = flag(self, "bControlLever"), delay_ = param(self, "fHurtDelayTime", 0, 60);
    }
    void start(World& world, Entity& self) override {
        ProgramLogic::start(world, self);
        for (const char* n : {".e_FlameLight", ".e_FlameLight2", ".e_SubLight", ".e_SubLight_2"}) lightBegins(resolve(world, self, n));
    }
    bool begins() const override { return true; }
    void begin(World& world, Entity& self) override {
        if (!open_) fire(world, self, ".e_SteamOffRelay");
    }
    const char* prompt(World&, const Entity&) override { return disabled_ ? nullptr : "Pull the lever"; }
    void use(World& world, Entity& self, EntityId) override {
        if (!disabled_) pull(world, self);
    }
    void activate(World& world, Entity& self, EntityId by) override {
        if (!disabled_) {
            if (by != kNoEntity && by == world.player()) pull(world, self);
        } else if (!blinking_ && aliveAi(world.get(by))) {
            blinking_ = true, who_ = by;
            step(world, self, kBlink);
        }
    }
    void pull(World& world, Entity& self) {
        disabled_ = true;
        if (open_) return end(world, self);
        open_ = true;
        swing(world, self, 1);
        later(world, self, 0.5f + kSettle, kDown);
    }
    void swing(World& world, Entity& self, float way) { turn(world, self, control_ ? 75.5f * way : 0, 0, control_ ? 0 : -38 * way, {0.5f, 0.5f, 0}); }
    static void fire(World& world, Entity& self, const std::string& name) {
        if (const Entity* e = resolve(world, self, name)) world.activate(e->id, world.player());
    }
    static std::string numbered(const char* name, int i) { return i ? name + ("_" + std::to_string(i + 1)) : name; }
    void light(World& world, Entity& self, const char* name, bool on, float seconds) { switchLight(world, resolve(world, self, name), on, seconds); }
    static void lamp(World& world, Entity& self, const char* name, bool on) {
        const Entity* e = resolve(world, self, name);
        if (!e) return;
        world.setHidden(e->id, !on);
        world.emit(Type::DoorSound, e->id, world.player(), on ? "object_event/switches/switch_05" : "object_event/switches/switch_04");
    }
    // The next place that there is, from `i` on.
    void hurt(World& world, Entity& self, int i) {
        for (; i < kPlaces; ++i) {
            const Entity* e = resolve(world, self, numbered(".e_HurtTrigger", i));
            if (!e) continue;
            fire(world, self, numbered(".e_S_Flame_Start", i));
            enable(world, e);
            return later(world, self, delay_ > 0 ? 0.75f + delay_ : 1, kHurt + i);
        }
        later(world, self, 0.1f, kLit);
    }
    void end(World& world, Entity& self) {
        for (int i = 0; i < kPlaces; ++i) disable(world, resolve(world, self, numbered(".e_HurtTrigger", i)));
        quiet(world, resolve(world, self, ".e_S_Flame_Loop"));
        fire(world, self, ".e_S_Flame_Stop");
        lamp(world, self, ".e_GLight", false);
        const float fade = delay_ > 0 ? 0.5f : 1.75f;
        light(world, self, ".e_FlameLight", false, fade), light(world, self, ".e_FlameLight2", false, fade);
        if (delay_ <= 0) light(world, self, ".e_SubLight", true, fade), light(world, self, ".e_SubLight_2", true, fade);
        world.activateTargets(self, world.player());
        later(world, self, delay_, kBack);
    }
    void step(World& world, Entity& self, int n) override {
        switch (n) {
            case kDown:
                if (Entity* red = resolve(world, self, ".e_RLight")) world.setHidden(red->id, true);
                lamp(world, self, ".e_GLight", true);
                if (delay_ <= 0) light(world, self, ".e_SubLight", false, 0.2f), light(world, self, ".e_FlameLight", true, 0.2f);
                world.activateTargets(self, world.player());
                fire(world, self, ".e_S_Flame_Loop");
                later(world, self, delay_, kBurn);
                break;
            case kBurn:
                if (delay_ > 0) light(world, self, ".e_FlameLight", true, 0.2f), light(world, self, ".e_FlameLight2", true, 0.2f);
                hurt(world, self, 0);
                break;
            case kLit:
                if (delay_ > 0) end(world, self);
                else later(world, self, 3, kRest);
                break;
            case kBack:
                if (broken_) return later(world, self, 1, kEnd);
                swing(world, self, -1);
                later(world, self, 0.5f + kSettle, kShut);
                break;
            case kShut: later(world, self, 1, kEnd); break;
            case kEnd:
                open_ = false;
                later(world, self, 3, kRest);
                break;
            case kRest:
                if (!broken_) disabled_ = false;
                break;
            case kBlink: {
                if (open_) return later(world, self, 1, kBlink);
                const Entity* zone = resolve(world, self, ".e_IndicatorTrigger");
                bool inside = false;
                if (zone && aliveAi(world.get(who_)))
                    for (const EntityId id : actorsIn(world, *zone)) inside |= id == who_;
                if (!inside) return void(blinking_ = false);
                lamp(world, self, ".e_RLight", true);
                later(world, self, 1, kDark);
                break;
            }
            case kDark:
                if (const Entity* red = resolve(world, self, ".e_RLight"); red && !red->hidden) lamp(world, self, ".e_RLight", false);
                later(world, self, 1, kBlink);
                break;
            default:
                if (n < kHurt || n >= kHurt + kPlaces) return;
                quiet(world, resolve(world, self, numbered(".e_S_Flame_Start", n - kHurt)));
                hurt(world, self, n - kHurt + 1);
        }
    }
    void keep(StateIo& io) override { io.io(disabled_), io.io(open_), io.io(broken_), io.io(blinking_), io.io(who_); }

    bool disabled_ = false, open_ = false, broken_ = false, control_ = false, blinking_ = false;
    float delay_ = 0;
    EntityId who_ = kNoEntity;
};

// use_extend, use_extend_flame: the box around a lever, which is easier to hit; using it is using the lever.
class ExtendLogic : public EntityLogic {
    static Entity* lever(World& world, const Entity& self) {
        Entity* e = world.find(self.fields.text("scriptObject.lever_ref"));
        return e && e->script && !scriptOf<ExtendLogic>(e) ? e : nullptr;
    }
    const char* prompt(World& world, const Entity& self) override {
        const Entity* e = lever(world, self);
        return e ? e->script->prompt(world, *e) : nullptr;
    }
    void use(World& world, Entity& self, EntityId user) override {
        if (Entity* e = lever(world, self)) e->script->use(world, *e, user);
    }
};

// tempDisable: takes a lever out of use once nobody is at it, and gives it back.
class LeverLockLogic : public ProgramLogic {
    void activate(World& world, Entity& self, EntityId) override {
        LeverLogic* l = lever(world, self);
        if (!l || waiting_) return;
        if (locked_) {
            locked_ = false;
            l->setDisabled(false);
            lamp(world, self, "e_Red_Light", false, "object_event/switches/switch_04");
        } else {
            step(world, self, 0);
        }
    }
    void step(World& world, Entity& self, int) override {
        LeverLogic* l = lever(world, self);
        waiting_ = l && l->disabled();
        if (waiting_) return later(world, self, 0.1f, 0);
        if (!l) return;
        locked_ = true;
        l->setDisabled(true);
        lamp(world, self, "e_Green_Light", false, "");
        lamp(world, self, "e_Red_Light", true, "object_event/switches/switch_05");
    }
    static LeverLogic* lever(World& world, const Entity& self) { return scriptOf<LeverLogic>(world.find(self.fields.text("scriptObject.fm_lever"))); }
    static void lamp(World& world, const Entity& self, const char* which, bool on, const char* sound) {
        const Entity* l = world.find(self.fields.text("scriptObject.fm_lever"));
        const Entity* e = l ? world.find(l->fields.text(std::string("scriptObject.") + which)) : nullptr;
        if (!e) return;
        world.setHidden(e->id, !on);
        if (*sound) world.emit(Type::DoorSound, e->id, world.player(), sound);
    }
    void keep(StateIo& io) override { io.io(locked_), io.io(waiting_); }
    bool locked_ = false, waiting_ = false;
};

// disableElectricMachine: the box of the machine is shot; the lever stays where it is and is of no use any more.
class BreakMachineLogic : public ProgramLogic {
    static FlameLeverLogic* lever(World& world, const Entity& self) { return scriptOf<FlameLeverLogic>(world.find(self.fields.text("scriptObject.fm_lever"))); }
    void activate(World& world, Entity& self, EntityId) override {
        if (FlameLeverLogic* l = lever(world, self)) l->breakDown();
        later(world, self, 1, 0);
    }
    void step(World& world, Entity& self, int) override {
        if (FlameLeverLogic* l = lever(world, self)) l->setDisabled(true);
    }
};

// ---- Electricity.

// electric_box: when it is hit by something electric its door flies off, lightning comes out for a moment and kills who is
// near, and what hangs on the door is set off. The ones without a door only do the killing, for the one that has them.
class ElectricBoxLogic : public ProgramLogic {
    enum Step { kThrow, kDone };
    static constexpr size_t kMost = 3;  // that lightning reaches at once

    void build(World&, Entity& self) override {
        self.hidden = true;  // not enabled
        programs_ = {Program().light(".light_bolt", true, 0.15f).wait(0.15f).hide(".fd_pre_door").show(".pmg_post_door").step(kThrow).targets(".pmg_post_door")
                         .wait(1.2f).fire(".fx_electric").light(".light_bolt", false, 0.15f).remove(".trigger_hurt_ai").step(kDone)};
    }
    void activate(World& world, Entity& self, EntityId) override {
        world.setHidden(self.id, false);
        if (busy_ || self.fields.text("scriptObject.trigger_hurt_ai").empty() || !resolve(world, self, ".trigger_hurt_ai")) return;
        busy_ = true;
        if (!self.fields.text("scriptObject.trigger_take_damage").empty()) disable(world, resolve(world, self, ".trigger_take_damage"));
        play(world, self, 0);
    }
    void step(World& world, Entity& self, int n) override {
        if (n == kThrow) {
            const Entity* door = world.find(self.fields.text("scriptObject.fd_pre_door"));
            const Entity* flies = world.find(self.fields.text("scriptObject.pmg_post_door"));
            if (!door || !flies || thrown_) return;
            thrown_ = true;
            const float yaw = radians(anglesOf(door->axis).yaw), x = world.random(200, 264) * std::sin(yaw), y = -world.random(200, 264) * std::cos(yaw);
            char speed[64];
            std::snprintf(speed, sizeof(speed), "%.1f %.1f 0", double(x), double(y));
            world.emit(Type::Signal, flies->id, self.id, "throw", speed);
        } else {
            busy_ = false;
            world.setHidden(self.id, true);
        }
    }
    // Lightning goes over to those who touch it. Only for the eye, so it is not saved.
    void touch(World& world, Entity& self, EntityId who) override {
        const Entity* e = world.get(who);
        Entity* bolt = world.find(self.fields.text("scriptObject.fx_electric"));
        if (!bolt || !e || !e->actor || e->actor->kind != ActorKind::Ai || reached_ >= kMost || std::find(bolt->targets.begin(), bolt->targets.end(), e->name) != bolt->targets.end()) return;
        bolt->targets.push_back(e->name);
        ++reached_;
    }
    void keep(StateIo& io) override { io.io(busy_), io.io(thrown_); }
    bool busy_ = false, thrown_ = false;
    size_t reached_ = 0;
};

// node: a contact that goes in or out, with lightning, a glow and a hum while it is out. Its targets follow each time.
class NodeLogic : public ProgramLogic {
    enum { kIn, kOut };
    void build(World&, Entity& self) override {
        out_ = flag(self, "bOpen");
        const char* const steam = "object_event/steamchuffs/steamblast2";
        programs_.resize(2);
        Program& in = programs_[kIn].moveTo("", ".e_StartPosition", {4.6f, 0.1f, 1}).sound("", steam);
        in.light(".light_subtract", true, 3.5f).light(".light_glow", false, 3.5f).light(".light_spark", false, 0.2f);
        if (flag(self, "bManageBolt")) in.fire(".emitter_bolt");
        in.hide(".fd_boltglow").fire(".emitter_vent").targets("").fire(".s_Loop").fire(".s_Stop");
        programs_[kOut].moveTo("", ".e_MovePosition", {0.6f, 0.1f, 0.1f}).sound("", steam).fire(".emitter_vent")
            .wait(0.2f).light(".light_subtract", false, 0.4f).light(".light_glow", true, 0.4f)
            .wait(0.4f).light(".light_spark", true, 0.2f).fire(".emitter_bolt").show(".fd_boltglow").fire(".s_Loop").targets("")
            .wait(0.1f).fire(".emitter_bolt2").fire(".emitter_bolt3");
    }
    void activate(World& world, Entity& self, EntityId) override {
        out_ = !out_;
        play(world, self, out_ ? kOut : kIn);
    }
    void keep(StateIo& io) override { io.io(out_); }
    bool out_ = false;
};

// blocker_toggle: lightning across the way, and what it does to those who touch it.
class BlockerToggleLogic : public ProgramLogic {
    void build(World&, Entity& self) override { off_ = flag(self, "bOff"); }
    void activate(World& world, Entity& self, EntityId) override {
        off_ = !off_;
        world.setHidden(self.id, off_);  // its class has switched it already, one way or the other
        if (Entity* e = resolve(world, self, ".trigger_hurt")) e->activatable = !off_;
        if (Entity* e = resolve(world, self, ".trigger_voice")) e->activatable = off_;
    }
    void keep(StateIo& io) override { io.io(off_); }
    bool off_ = false;
};

// ---- Small things.

// ambient_piston: up to three pistons of three parts each that draw back slowly and burst out again, for as long as it is on.
class PistonLogic : public ProgramLogic {
    enum { kBack, kOut };
    enum Step { kGo, kStrained, kReleased };
    void build(World&, Entity& self) override {
        const std::string base[] = {"", ".fm_base_2", ".fm_base_3"}, mid[] = {".fm_mid", ".fm_mid_2", ".fm_mid_3"}, top[] = {".fm_top", ".fm_top_2", ".fm_top_3"};
        const float a = param(self, "fBaseMoveDistance", -2000, 2000), b = param(self, "fMidMoveDistance", -2000, 2000), c = param(self, "fTopMoveDistance", -2000, 2000);
        const std::string servo = "machinery/motors_and_servos/servo_loop_";
        programs_.resize(2);
        Program& p = programs_[kBack].sound("", servo + "start_01");
        for (const std::string& n : base) p.move(n, Way::OwnLeft, -a, {3, 0.1f, 2});
        p.wait(0.2f).sound(".fm_mid", servo + "start_01_pu6");
        for (const std::string& n : mid) p.move(n, Way::OwnLeft, -b, {3.2f, 0.1f, 2});
        p.wait(0.3f).sound(".fm_top", servo + "start_02");
        for (const std::string& n : top) p.move(n, Way::OwnLeft, -c, {3.5f, 0.1f, 2});
        p.wait(3.4f).sound("", servo + "stop_01").wait(0.07f).sound(".fm_mid", servo + "stop_01_pu6").wait(0.07f).sound(".fm_top", servo + "stop_02");
        p.wait(0.1f).fire(".spk_stress").step(kStrained);
        Program& q = programs_[kOut].targets("").sound("", "object_event/steamchuffs/steamblast2");
        for (const std::string& n : base) q.move(n, Way::OwnLeft, a, {0.4f, 0.1f, 0});
        for (const std::string& n : mid) q.move(n, Way::OwnLeft, b, {0.45f, 0.1f, 0});
        for (const std::string& n : top) q.move(n, Way::OwnLeft, c, {0.5f, 0.1f, 0});
        q.arrive(0.5f).step(kReleased);
    }
    void activate(World& world, Entity& self, EntityId) override {
        on_ = !on_;
        if (on_ && !busy_) step(world, self, kGo);
    }
    void step(World& world, Entity& self, int n) override {
        if (n == kStrained) return later(world, self, world.random(4, 5), kOutStep);
        if (n == kOutStep) return play(world, self, kOut);
        if (n == kReleased) return later(world, self, world.random(7, 9), kGo);
        busy_ = on_;
        if (on_) play(world, self, kBack);
    }
    static constexpr int kOutStep = kReleased + 1;
    void keep(StateIo& io) override { io.io(on_), io.io(busy_); }
    bool on_ = false, busy_ = false;
};

// shakebox, which in this level trembles only after it was activated.
class ShakeLogic : public ProgramLogic {
    static constexpr int kHalf = 5;  // ticks for one way
    void activate(World& world, Entity& self, EntityId) override {
        if (on_) world.setTransform(self.id, self.origin, rest_);
        else rest_ = self.axis;
        on_ = !on_;
    }
    void tick(World& world, Entity& self) override {
        if (!on_ || !self.present()) return;
        const int t = int(world.tick() % uint64_t(2 * kHalf));
        const float part = float(t <= kHalf ? t : 2 * kHalf - t) / float(kHalf);
        world.setTransform(self.id, self.origin, Axis::fromAngles(0.4f * part, 0.2f * part, 0.2f * part) * rest_);
    }
    void keep(StateIo& io) override { io.io(on_), io.io(rest_.x), io.io(rest_.y), io.io(rest_.z); }
    bool on_ = false;
    Axis rest_;
};

// camera: turns towards the player's way once he is seen, and then looks to and fro.
class WatchLogic : public ProgramLogic {
    static constexpr int kRounds = 64;
    void activate(World& world, Entity& self, EntityId) override {
        on_ = !on_;
        round_ = (round_ + 1) % kRounds;  // who was still waiting from before does not go on
        if (!on_) return;
        for (const char* name : {".e_Light", ".e_Light2"}) switchLight(world, resolve(world, self, name), false, 0.5f);
        world.emit(Type::DoorSound, self.id, kNoEntity, "object_event/switches/switch_05");
        look(world, self, param(self, "fYaw", -360, 360), param(self, "fPitch", -360, 360));
        next(world, self, 0);
    }
    void step(World& world, Entity& self, int n) override {
        if (!on_ || n / 2 != round_) return;
        const float idle = param(self, "fYawIdle", -360, 360);
        look(world, self, n % 2 ? -idle : idle, 0);
        next(world, self, 1 - n % 2);
    }
    void next(World& world, Entity& self, int side) { later(world, self, 0.75f + kSettle + world.random(4, 9), round_ * 2 + side); }
    static void look(World& world, Entity& self, float yaw, float roll) {
        const int n = 1 + std::min(4, int(world.random(0, 5)));
        world.emit(Type::DoorSound, self.id, kNoEntity, "maps/bash_tv/pchair/0p50s_0" + std::to_string(n));
        turn(world, self, 0, yaw, roll, {0.75f, 0.3f, 0.4f});
    }
    void keep(StateIo& io) override {
        io.io(on_), io.io(round_);
        if (round_ < 0 || round_ >= kRounds) io.fail();
    }
    bool on_ = false;
    int round_ = 0;
};

// crossbow_pickup
class PickupLogic : public EntityLogic {
    const char* prompt(World&, const Entity&) override { return "Take"; }
    void use(World& world, Entity& self, EntityId user) override {
        world.activateTargets(self, world.player());
        if (const std::string item = self.fields.text("scriptObject.s_InventoryItem"); !item.empty()) world.emit(Type::ItemGiven, self.id, world.player(), item, {}, 1);
        world.emit(Type::DoorSound, self.id, user, "weapon/crossbow/crossbow_cart_remove_01");
        world.remove(self.id);
    }
};

// no_use: a door that only rattles.
class RattleLogic : public ProgramLogic {
    void use(World& world, Entity& self, EntityId user) override {
        if (busy_) return;
        busy_ = true;
        world.emit(Type::DoorSound, self.id, user, "doors/metal/locked_01");
        later(world, self, 1, 0);  // guess: the length of the sound
    }
    void step(World&, Entity&, int) override { busy_ = false; }
    void keep(StateIo& io) override { io.io(busy_); }
    bool busy_ = false;
};

// activatorRelay: sets its target off for somebody else, and then not again for a while.
class ActivatorRelayLogic : public ProgramLogic {
    enum Step { kNow, kReady };
    void activate(World& world, Entity& self, EntityId by) override {
        if (busy_) return;
        busy_ = true;
        const Entity* target = world.find(self.fields.text("scriptObject.eTarget"));
        const Entity* as = world.find(self.fields.text("scriptObject.eActivator"));
        float wait = param(self, "fWaitInterval", 0, 3600);
        if (as) {
            if (target) world.activate(target->id, as->id);
        } else if (by == world.player()) {
            step(world, self, kNow);
        } else {
            later(world, self, 1, kNow);
            wait += 1;
        }
        later(world, self, wait, kReady);
    }
    void step(World& world, Entity& self, int n) override {
        if (n == kNow) world.activateByName(self.fields.text("scriptObject.eTarget"), world.player());
        else busy_ = false;
    }
    void keep(StateIo& io) override { io.io(busy_); }
    bool busy_ = false;
};

// target_relay_random_delay
class RandomDelayLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId by) override {
        const float lo = param(self, "fMin", 0, 3600), hi = std::max(lo, param(self, "fMax", 0, 3600));
        world.afterScript(self, double(world.random(lo, hi)), 0, by);
    }
    void timer(World& world, Entity& self, int, EntityId by) override { world.activateByName(self.fields.text("scriptObject.e_Target"), by); }
};

// random_remove: one of two times somebody is not there, and neither is whom he talks to.
class RandomRemoveLogic : public ProgramLogic {
    bool begins() const override { return true; }
    void begin(World& world, Entity& self) override {
        if (world.random(0, 1) < 0.5f) return;
        if (const Entity* e = world.find(self.fields.text("scriptObject.e_AI_Buddy")); e && e != &self) world.remove(e->id);
        world.remove(self.id);
    }
};

// ---- Things on rails.

// Somebody's way along an idSplinePath.
class Rail {
public:
    // `back`: from its beginning; else from where the thing is, which joins it within a second.
    void go(World& world, const std::string& what, const std::string& path, const Times& times, bool back) {
        const Entity* e = world.find(what);
        points_.clear(), what_ = what, path_ = path, times_ = times;
        going_ = e && load(world);
        if (!going_) return;
        if (!hasAxis_ || !back) axis_ = e->axis, hasAxis_ = true;
        off_ = back ? Vec3{} : e->origin - points_[0];
        start_ = world.tick();
        place(world, 0);
    }
    bool going() const { return going_; }
    // Takes over how another's thing was turned before it first went.
    void turnedAs(const Rail& r) {
        if (r.hasAxis_) hasAxis_ = true, axis_ = r.axis_;
    }
    // Each tick. True when it has just arrived.
    bool run(World& world) {
        if (!going_) return false;
        if (points_.empty() && !load(world)) return going_ = false, true;
        const float t = float(world.tick() - std::min(world.tick(), start_)) / kTicksPerSecond;
        place(world, t);
        if (t < times_.move) return false;
        return going_ = false, true;
    }
    void state(StateIo& io) {
        io.io(going_), io.io(hasAxis_), io.io(what_), io.io(path_), io.io(start_), io.io(off_), io.io(axis_.x), io.io(axis_.y), io.io(axis_.z);
        io.io(times_.move), io.io(times_.accelerate), io.io(times_.decelerate);
    }

private:
    bool load(World& world) {
        const Entity* path = world.find(path_);
        if (!path) return false;
        for (const Field* p : path->fields.list("controlPoints"))
            if (const Vec3 v{float(p->number("x")), float(p->number("y")), float(p->number("z"))}; isFinite(v)) points_.push_back(v);
        length_ = 0;
        for (size_t i = 1; i < points_.size(); ++i) length_ += length(points_[i] - points_[i - 1]);
        return points_.size() > 1 && length_ > 0;
    }
    // Straight from point to point: they lie close together where it bends.
    Vec3 at(float d) const {
        for (size_t i = 1; i < points_.size(); ++i) {
            const float l = length(points_[i] - points_[i - 1]);
            if (d <= l && l > 0) return lerp(points_[i - 1], points_[i], std::max(d, 0.f) / l);
            d -= l;
        }
        return points_.back();
    }
    float heading(float d) const {
        const Vec3 way = at(std::min(d + 16, length_)) - at(std::max(d - 16, 0.f));
        return way.x == 0 && way.y == 0 ? 0 : toDegrees(std::atan2(way.y, way.x));
    }
    void place(World& world, float t) {
        const Entity* e = world.find(what_);
        if (!e) return;
        const float T = std::max(times_.move, 0.01f), sum = std::max(times_.accelerate + times_.decelerate, T), a = times_.accelerate / sum * T, b = times_.decelerate / sum * T;
        const float top = 1 / (T - (a + b) / 2), left = T - t;
        const float part = t >= T ? 1 : t < a ? top * t * t / (2 * a) : left < b ? 1 - top * left * left / (2 * b) : top * (t - a / 2);
        const float d = part * length_;
        world.setTransform(e->id, at(d) + off_ * std::max(0.f, 1 - t), Axis::fromAngles(0, heading(d) - heading(0), 0) * axis_);
    }

    bool going_ = false, hasAxis_ = false;
    std::string what_, path_;
    uint64_t start_ = 0;
    Vec3 off_;
    Axis axis_;
    Times times_{1, 0, 0};
    std::vector<Vec3> points_;
    float length_ = 0;
};

Times ownTimes(const Entity* e) {
    if (!e) return {1, 0, 0};
    const auto of = [&](const char* key) { return clampf(float(e->fields.number(key)), 0, 600); };
    return {ownTime(e), of("acceltime"), of("deceltime")};
}

// spiderDrop: a machine hangs on a hook that runs along a rail; at its end it drops and fights.
class SpiderDropLogic : public ProgramLogic {
    enum Step { kLoose, kTight, kFree };
    void activate(World& world, Entity& self, EntityId) override {
        if (done_) return;
        done_ = true;
        const Entity* runs = resolve(world, self, ".fm_hook_h");
        if (const Entity* spider = resolve(world, self, ".ai_Spider")) world.setHidden(spider->id, false);
        if (runs) from_ = runs->origin, axis_ = runs->axis;
        rail_.go(world, name(self, "fm_hook_h"), name(self, "eSplineStart"), ownTimes(runs), false);
        if (rail_.going()) track(world, self, "0 0.7");
        if (const float wait = param(self, "fBindPositionTime", 0, 600); wait > 0) {
            later(world, self, wait, kLoose);
            later(world, self, wait + param(self, "fReBindDelay", 0, 600), kTight);
        }
        if (!rail_.going()) arrived(world, self);
    }
    static std::string name(const Entity& self, const char* key) { return self.fields.text(std::string("scriptObject.") + key); }
    void tick(World& world, Entity& self) override {
        if (rail_.run(world)) arrived(world, self);
    }
    static void track(World& world, Entity& self, const char* volume) {
        if (const Entity* e = world.find(name(self, "spk_track"))) world.emit(Type::Signal, e->id, kNoEntity, "volume", volume);
    }
    void arrived(World& world, Entity& self) {
        track(world, self, "-60 0.3");
        if (leaving_) {
            for (const char* n : {".fm_hook_h", ".fm_hook"})
                if (const Entity* e = resolve(world, self, n)) world.setTransform(e->id, from_, axis_);
            return;
        }
        if (const Entity* spider = resolve(world, self, ".ai_Spider")) {
            world.unbind(spider->id);
            world.emit(Type::Signal, spider->id, kNoEntity, "animation", "ai/sentrybot/body/hands_override/trackdrop240");
        }
        later(world, self, 1.25f, kFree);
    }
    void step(World& world, Entity& self, int n) override {
        if (n != kFree) return hang(world, resolve(world, self, ".fm_hook"), resolve(world, self, ".fm_hook_h"), n == kTight);
        if (const Entity* spider = resolve(world, self, ".ai_Spider"); aliveAi(spider)) world.emit(Type::Signal, spider->id, world.player(), "let go");
        if (!world.find(name(self, "eSplineEnd"))) return;
        leaving_ = true;
        rail_.go(world, name(self, "fm_hook_h"), name(self, "eSplineEnd"), {param(self, "fFinishTime", 0, 600), 0, 0}, false);
    }
    void keep(StateIo& io) override { io.io(done_), io.io(leaving_), io.io(from_), io.io(axis_.x), io.io(axis_.y), io.io(axis_.z), rail_.state(io); }
    bool done_ = false, leaving_ = false;
    Vec3 from_;
    Axis axis_;
    Rail rail_;
};

// spiderLoop and restartSpiderLoop: machines hang past high up, one always and one now and then, until endSpiderLoop.
class SpiderLoopLogic : public ProgramLogic {
public:
    explicit SpiderLoopLogic(bool again) : again_(again) {}
    void stop() { on_ = false; }

private:
    enum Step { kLoose, kNext };
    static constexpr const char *kHooks[2] = {"game_func_mover_hook_5", "game_func_mover_hook_2"},
                                *kRunners[2] = {"game_func_mover_hidden_hook_5", "game_func_mover_hidden_hook_2"}, *kPaths[2] = {"game_spline_path_5", "game_spline_path_3"};

    void called(World& world, Entity& self, EntityId) override {
        bool elsewhere = false;
        eachScript<SpiderLoopLogic>(world, [&](SpiderLoopLogic& s, Entity&) {
            if (&s != this && s.busy_) elsewhere = s.on_ = true;  // the other of the two goes on with it
            for (int i : {0, 1}) rails_[i].turnedAs(s.rails_[i]);
        });
        on_ = !elsewhere;
        if (again_)
            for (const char* n : {"game_func_animweb_5", "game_func_animweb_2"})
                if (const Entity* e = world.find(n)) world.setHidden(e->id, false);
        if (busy_ || elsewhere) return;
        busy_ = true;
        if (again_) return next(world, self);
        for (int i : {0, 1}) go(world, i, false);
        later(world, self, 2.5f, kLoose);
    }
    void go(World& world, int i, bool back) {
        rails_[i].go(world, kRunners[i], kPaths[i], ownTimes(world.find(kRunners[i])), back);
        hang(world, world.find(kHooks[i]), world.find(kRunners[i]), true);
    }
    void next(World& world, Entity& self) { later(world, self, world.random(1, 4), kNext); }
    void tick(World& world, Entity& self) override {
        rails_[0].run(world);
        if (!rails_[1].run(world)) return;
        for (int i : {0, 1}) hang(world, world.find(kHooks[i]), world.find(kRunners[i]), true);
        next(world, self);
    }
    void step(World& world, Entity& self, int n) override {
        if (n == kLoose) {  // from here on they do not turn with the bends of the rail
            for (int i : {0, 1}) hang(world, world.find(kHooks[i]), world.find(kRunners[i]), false);
        } else if (!on_) {
            busy_ = false;
            for (const char* name : {"game_func_animweb_5", "game_func_animweb_4"})
                if (const Entity* e = world.find(name)) world.setHidden(e->id, true);
        } else {
            if (world.random(0, 1) > 0.5f) go(world, 0, true);
            go(world, 1, true);
            if (!rails_[1].going()) return void(busy_ = false);
            later(world, self, 2.5f, kLoose);
        }
    }
    void keep(StateIo& io) override { io.io(on_), io.io(busy_), rails_[0].state(io), rails_[1].state(io); }
    bool again_, on_ = false, busy_ = false;
    Rail rails_[2];
};

class EndSpiderLoopLogic : public EntityLogic {
    void called(World& world, Entity&, EntityId) override {
        eachScript<SpiderLoopLogic>(world, [](SpiderLoopLogic& s, Entity&) { s.stop(); });
    }
};

// ---- The cutter.

// decapitator: arms fold out, blades spin, and it runs to and fro on its wheels until it is activated again.
class CutterLogic : public ProgramLogic {
    enum { kOpen, kForth, kBack, kClose };
    enum Step { kBound, kSpin, kCut, kTurn, kReturned, kSlow, kClosed, kHeight };
    static constexpr float kSpeed = -1500;  // degrees per second

    void build(World&, Entity& self) override {
        const Vec3 tilt = flag(self, "bTiltReverse") ? Vec3{-97, 0, 0} : flag(self, "bFullTilt") ? Vec3{90, 90, 0} : Vec3{83, 0, 0};
        const float reach = flag(self, "bShortExtend") ? 9.f : 23.f, far = param(self, "fMoveDistance", -5000, 5000);
        const bool mirrored = flag(self, "bReverseWheels");
        const float there = ownTime(&self);
        const auto blades = [](Program& p, float roll, float seconds) {
            for (const char* n : {".fm_blade_1", ".fm_blade_2", ".fm_blade_3", ".fm_blade_4", ".fm_blade_5", ".fm_blade_6"}) p.turn(n, 0, 0, roll, {seconds, 0, 0.2f});
        };
        const auto shoulders = [&](Program& p, float way, float seconds) {
            p.turn(".fm_shoulder", 0, 0, tilt.x * way, {seconds, 0.5f, 0.1f});
            if (tilt.y != 0) p.turn(".fm_shoulder_2", 0, 0, tilt.y * way, {seconds, 0.5f, 0.1f});
        };
        const auto wheels = [&](Program& p, float way) {
            const float turns = 4305.8f * way;
            p.turn(".fm_wheel_1", 0, mirrored ? turns : -turns, 0).turn(".fm_wheel_2", 0, mirrored ? turns : -turns, 0);
            p.turn(".fm_wheel_3", 0, -turns, 0).turn(".fm_wheel_4", 0, -turns, 0);
        };
        programs_.resize(4);
        Program& o = programs_[kOpen];
        o.sound(".fm_shoulder", "maps/bash_tv/mach/movement_0p5s_01"), shoulders(o, 1, 0.6f);
        for (const char* n : {".fm_upperarm", ".fm_upperarm_2"}) o.move(n, Way::Up, -reach, {0.6f, 0, 0});
        o.sound(".fm_upperarm", "machinery/movement/1s/mech_08a").arrive(0.6f).activatable(".e_duck_1", true);
        blades(o, 90, 1);
        o.step(kSpin).fire(".e_Speaker_spin").wait(0.5f).enable(".e_player_trigger").fire(".e_aas").step(kCut);

        programs_[kForth].move("", Way::Forward, far).fire(".e_Speaker_move");
        wheels(programs_[kForth], 1);
        programs_[kForth].arrive(there).wait(1).move(".fm_hint_shifter", Way::OwnLeft, -266).wait(1).step(kTurn);
        programs_[kBack].move("", Way::Forward, -far).fire(".e_Speaker_move");
        wheels(programs_[kBack], -1);
        programs_[kBack].arrive(there).wait(1).move(".fm_hint_shifter", Way::OwnLeft, 266).wait(1).step(kReturned);

        Program& c = programs_[kClose];
        c.activatable(".e_duck_1", false).fire(".e_Speaker_spin").fire(".e_Speaker_spindown").step(kSlow);
        c.wait(2).fire(".e_aas").disable(".e_trigger").disable(".e_player_trigger").targets("").wait(1);
        blades(c, -90, 1.5f);
        for (const char* n : {".fm_upperarm", ".fm_upperarm_2"}) c.move(n, Way::Up, reach, {1.5f, 0, 0.1f});
        c.sound(".fm_upperarm", "maps/bash_tv/mach/movement_1p25s_01").arrive(1.5f).sound(".fm_shoulder", "maps/bash_tv/mach/movement_1p5s_02");
        shoulders(c, -1, 1.5f);
        c.arrive(1.5f).step(kClosed);
    }
    bool begins() const override { return true; }
    // The wheels are brought into place and mounted.
    void begin(World& world, Entity& self) override {
        for (int i = 1; i <= 4; ++i)
            if (Entity* e = resolve(world, self, wheelMount(i))) turn(world, *e, i <= 2 ? 103.12f : 75.1f, 0, 0, {0.2f, 0, 0});
        later(world, self, 0.2f + kSettle, kBound);
    }
    static std::string wheelMount(int i) { return ".fm_initialize_" + std::to_string(i); }
    void start(World& world, Entity& self) override {
        ProgramLogic::start(world, self);
        if (Entity* e = resolve(world, self, ".e_trigger")) e->hidden = true;
    }
    void activate(World& world, Entity& self, EntityId) override {
        on_ = !on_;  // it finishes what it is about before it minds
        if (on_ && !busy_) busy_ = true, play(world, self, kOpen);
    }
    void step(World& world, Entity& self, int n) override {
        switch (n) {
            case kBound:
                for (int i = 1; i <= 4; ++i) hang(world, resolve(world, self, wheelMount(i)), &self, true);
                break;
            case kSpin: goal_ = kSpeed, change_ = -kSpeed; break;
            case kSlow: goal_ = 0, change_ = -kSpeed / 3; break;
            case kCut:
                cutting_ = true;
                if (resolve(world, self, ".e_trigger")) later(world, self, 0.2f, kHeight);
                step(world, self, kReturned);
                break;
            case kTurn: play(world, self, kBack); break;
            case kReturned:
                if (on_) return play(world, self, kForth);
                cutting_ = false;
                play(world, self, kClose);
                break;
            case kClosed:
                busy_ = on_;
                if (on_) play(world, self, kOpen);
                break;
            case kHeight: {
                // Somebody ducks under it. Where his neck is comes from his size, which is a guess.
                if (!cutting_) return;
                const Entity* e = world.find("game_ai_bandits_gearhead_gearhead_heavy_jet_1");
                const float neck = aliveAi(e) ? e->origin.z + e->actor->box.max.z * 0.9f : 0;
                Entity* t = resolve(world, self, ".e_trigger");
                if (neck >= -684) enable(world, t);
                else disable(world, t);
                later(world, self, 0.25f, kHeight);
                break;
            }
        }
    }
    void tick(World& world, Entity& self) override {
        if (speed_ == 0 && goal_ == 0) return;
        const float dt = 1.0f / kTicksPerSecond;
        speed_ = goal_ < speed_ ? std::max(goal_, speed_ - change_ * dt) : std::min(goal_, speed_ + change_ * dt);
        for (const char* n : {".fm_forearm", ".fm_forearm_2"}) {
            const Entity* e = resolve(world, self, n);
            if (!e) continue;
            const bool bound = boundTurning(world, *e);
            Axis a = Axis::fromAngles(0, speed_ * dt, 0) * (bound ? e->bindAxis : e->axis);
            a.x = normalize(a.x, {1, 0, 0}), a.y = normalize(a.y - a.x * dot(a.x, a.y), {0, 1, 0}), a.z = cross(a.x, a.y);
            world.setTransform(e->id, e->origin, bound ? world.get(e->bindParent)->axis * a : a);
        }
    }
    void keep(StateIo& io) override { io.io(on_), io.io(busy_), io.io(cutting_), io.io(speed_), io.io(goal_), io.io(change_); }
    bool on_ = false, busy_ = false, cutting_ = false;
    float speed_ = 0, goal_ = 0, change_ = 500;
};

// ---- The lift.

// elev_progress: lamps by the lift that say where it is, each blinking for a while. One of them calls the lift at last.
class LiftLampsLogic : public ProgramLogic {
    void build(World&, Entity& self) override {
        const float blink = std::max(0.1f, param(self, "fBlinkTime", 0, 10));
        const bool up = flag(self, "bGoUp");
        const float each = up ? 3.f : param(self, "fTime", 0, 600) / 4;
        const std::vector<std::string> lamps = up ? std::vector<std::string>{"", ".e_F4", ".e_F5", ".e_F6", ".e_F7", ".e_F3"} : std::vector<std::string>{"", ".e_F7", ".e_F6", ".e_F5", ".e_F4", ".e_F3"};
        programs_.resize(up ? 1 : 2);
        Program& p = programs_[0];
        for (size_t i = 0; i + 1 < lamps.size(); ++i) {
            const float whole = i == 0 && !up ? blink * 6 : each;
            float t = 0;
            for (int k = 0; t < whole - 0.001f; ++k) {
                if (k % 2) p.show(lamps[i]).sound(lamps[i], "object_event/switches/switch_05");
                else p.hide(lamps[i]).sound(lamps[i], "object_event/switches/switch_04");
                const float w = std::min(blink, whole - t);
                p.wait(w), t += w;
            }
            p.hide(lamps[i]).show(lamps[i + 1]).sound(lamps[i + 1], "object_event/switches/switch_05");
        }
        if (up) p.targets("");
        else programs_[1].wait(std::max(0.f, param(self, "fTime", 0, 600) - 7.5f)).fire("func_mover_elev_panel");
    }
    void activate(World& world, Entity& self, EntityId) override {
        for (size_t i = 0; i < programs_.size(); ++i) play(world, self, int(i));
    }
};

// elevator: the panel in the lift, and all that happens to the lift. It comes down and brings somebody, goes up again,
// comes for the player, takes him up, and falls with him into the cellar.
class LiftLogic : public ProgramLogic {
    enum { kArrive, kLeave, kFetch, kRide, kFall, kErrors, kCrash, kJam, kWarn, kGateOpen, kGateShut, kGateOpenSlowly, kGateShutSlowly };
    enum Step { kAway, kReady, kLand, kLoose, kStick, kCall, kSlip };
    static constexpr float kUp = 20, kDrop = 8;  // seconds
    static constexpr float kLine = 4;  // guess: how long somebody speaks

    void build(World&, Entity&) override {
        const char *const body = ".e_Body", *const top = ".e_F3_TDoor", *const low = ".e_F3_BDoor", *const ding = "maps/powersurge/elevator_ding";
        const char *const opens = "maps/bash_tv/bigdoor_open_4s", *const shuts = "maps/bash_tv/bigdoor_close_4s", *const click = "object_event/switches/switch_01";
        const Times travel{9, 3, 3};
        // The two halves of the hall's door, and of the gate of the lift behind it.
        const auto doors = [&](Program& p, float way, float seconds) {
            p.move(top, Way::Up, 69 * way, {seconds, 0, 1}).move(low, Way::Up, -67 * way, {seconds, 0, 1}).sound(top, way > 0 ? opens : shuts);
        };
        const auto gate = [](Program& p, const char* where, Times t) {
            p.moveTo(".e_Cage_B", std::string("game_info_null_right_door_front_") + where, t).moveTo(".e_Cage_B2", std::string("game_info_null_left_door_front_") + where, t);
        };
        const Times brief{0.2f, 0, 0};
        programs_.resize(kGateShutSlowly + 1);
        gate(programs_[kGateOpen], "1", brief), gate(programs_[kGateOpen].arrive(0.2f), "2", {1, 0, 1});
        gate(programs_[kGateOpenSlowly], "1", brief), gate(programs_[kGateOpenSlowly].arrive(0.2f), "2", {3, 0, 1});
        gate(programs_[kGateShut].sound(".e_Cage_B", "maps/bash_tv/a1lift_3s_slats"), "1", {1, 0, 1}), gate(programs_[kGateShut].arrive(1), "3", brief);
        gate(programs_[kGateShutSlowly].sound(".e_Cage_B", "maps/bash_tv/a1lift_3s_slats"), "1", {3, 0, 0}), gate(programs_[kGateShutSlowly].arrive(3), "3", brief);

        for (int i = 0; i < 10; ++i) {
            programs_[kWarn].light("game_light_point_3", true, 0).show("game_func_dynamic_55").show("game_func_flare_1").wait(0.5f);
            programs_[kWarn].light("game_light_point_3", false, 0).hide("game_func_dynamic_55").hide("game_func_flare_1").wait(0.5f);
        }

        Program& a = programs_[kArrive].play(kWarn).wait(0.5f).moveTo(body, ".e_F3_Pos", travel).sound(body, "maps/powersurge/elevator_6s");
        a.wait(2).light(".e_F3_BL", true, 2).arrive(7).unbind("game_ai_bandits_gearhead_gearhead_heavy_minigun_1").sound(top, ding);
        doors(a, 1, 1);
        a.play(kGateOpen);

        Program& l = programs_[kLeave].play(kGateShut);
        doors(l, -1, 1);
        l.arrive(1).wait(2).light(".e_F3_BL", false, 2).play(kWarn).move(body, Way::Up, 1232, travel).sound(body, "maps/bash_tv/elevator_6s");
        l.wait(3).hide(".e_F5_L").hide(".e_F3_L").arrive(6).step(kAway);

        Program& f = programs_[kFetch].play(kWarn).moveTo(body, ".e_F3_Pos", travel).sound(body, "maps/powersurge/elevator_6s").wait(2).light(".e_F3_BL", true, 2);
        f.arrive(7).show(".e_F3_L").wait(1.5f).sound(top, ding).wait(1).hide("func_dynamic_elev_blocker").hide("func_dynamic_elev_blocker_2");
        doors(f, 1, 4);
        f.wait(1.5f).sound(".e_Cage_B", "maps/bash_tv/a1lift_3s_slats").play(kGateOpenSlowly).arrive(0.2f).arrive(3).step(kReady);

        const auto floor = [&](Program& p, const char* from, const char* to) { p.hide(from).show(to).sound(to, click); };
        Program& r = programs_[kRide].show(".e_F8_L").sound(".e_F8_L", "object_event/switches/switch_06").show("func_dynamic_elev_blocker");
        r.wait(0.1f).play(kGateShutSlowly).wait(1.5f);
        doors(r, -1, 4);
        r.arrive(4).wait(2).moveTo(body, ".e_F8_Pos", {kUp, 3, 3}).sound(body, "machinery/elevators/e01_start");
        r.wait(2).sound(body, "machinery/elevators/e01_loop");  // guess: how long the start is
        r.wait(2).fire("game_target_relay_music_level_0_1"), floor(r, ".e_F3_L", ".e_F4_L");
        r.wait(4), floor(r, ".e_F4_L", ".e_F5_L");
        r.wait(4), floor(r, ".e_F5_L", ".e_F6_L");
        r.wait(2).fire("game_triggers_trigger_remove_ai_pitroom").fire("target_show_1").wait(2), floor(r, ".e_F6_L", ".e_F7_L");
        r.wait(2).remove("game_triggers_trigger_remove_ai_pitroom").hide(".e_F7_L").play(kFall).wait(3).quiet(body).sound(body, "machinery/elevators/e01_stop");
        r.wait(1).sound(".e_F8_L", ding);

        const char *const boss = "ai_elev_mechanic", *const helper = "ai_elev_assist";
        const auto jolt = [&](Program& p, float seconds) { p.step(kSlip + 2 * int(seconds * 100)).arrive(seconds).step(kSlip + 1 + 2 * int(seconds * 100)).arrive(seconds); };
        Program& d = programs_[kFall];
        d.step(kCall).wait(1.55f).fire("speaker_lever_tear_metal").fire("speaker_lever_tear").wait(0.2f).sound(body, "machinery/elevators/e01_stop");
        d.wait(3.71f).say(boss, "vo/ai/gearheads/ps_discussion_05").wait(6.5f).say(boss, "vo/ai/gearheads/ps_discussion_06");
        d.sound("player1", "music/cinematics/power_surge/elevator_tension").wait(3.042f).say(boss, "wasteland2/power_surge/gearhead_boss/ps_boss_pa_06_b");
        d.wait(0.5f).move(body, Way::Up, -3, brief).fire("speaker_heavy_metal_impact").fire("speaker_heavy_drop_on_metal1").fire("fx_func/emitter_101");
        d.wait(0.7f).move(body, Way::Up, 2, {0.6f, 0, 0}).wait(0.5f).remove(helper).wait(0.5f);
        for (int i = 0; i < 3; ++i) d.fire("target_relay_random_3"), jolt(d, 0.3f), d.wait(0.2f);
        d.say(boss, "wasteland2/power_surge/gearhead_boss/ps_boss_pa_07").fire("speaker_ratchet1").wait(0.5f).fire("speaker_ratchet1").wait(0.5f).fire("speaker_impact");
        jolt(d, 0.2f), d.wait(0.35f).fire("target_relay_random_3"), jolt(d, 0.25f);
        d.fire("speaker_impact2").sound(".e_Cage", "maps/rcbombbase/rails_down_0p5s"), jolt(d, 0.17f);
        d.wait(0.16f).fire("speaker_metal_stress").wait(1).fire("speaker_falsedrop").move(body, Way::Up, -10, {0.3f, 0, 0.2f});
        d.wait(1).fire("speaker_metal_false_drop1").say(boss, "vo/ai/gearheads/ps_discussion_07").wait(2);
        d.step(kLoose).moveTo(body, ".e_F1_Pos", {kDrop, kDrop * 0.4f, kDrop * 0.1f}).sound("player1", "music/cinematics/power_surge/elevator_crash");
        d.fire("speaker_firstfall").play(kErrors).light("game_light_falling", true, 0.5f).light("game_light_falling_darken", true, 0.5f).light("light_flicker_elevator_1", false, 0.5f);
        for (int i = 102; i <= 105; ++i) d.fire("fx_func/emitter_" + std::to_string(i));
        for (int i = 1; i <= 4; ++i) d.light("fx_light_point_" + std::to_string(i), true, 0);
        d.wait(1).sound(".e_F8_L", "vehicles/breaking/squeal_loop_01").wait(4).fire("speaker_finalcrash").wait(2.5f);
        d.remove(boss).remove("ai_elev_assist1").play(kCrash).wait(2.5f).quiet(".e_F8_L");

        // The lamps of the panel go round while it falls.
        const char* const lamps[] = {".e_F8_L", ".e_F7_L", ".e_F6_L", ".e_F5_L", ".e_F4_L", ".e_F3_L", ".e_F2_L", ".e_F1_L"};
        for (int i = 0; i < int(kDrop * 4); ++i) programs_[kErrors].wait(0.25f), floor(programs_[kErrors], lamps[i % 8], lamps[(i + 1) % 8]);
        programs_[kErrors].hide(lamps[int(kDrop * 4) % 8]);

        Program& c = programs_[kCrash];
        for (int i = 102; i <= 105; ++i) c.remove("fx_func/emitter_" + std::to_string(i));
        c.step(kLand).remove(".e_Cage").remove(".e_Cage2").wait(4.5f);
        const char *const voice = "game_prop_sellable_bottle03_2", *const other = "game_target_group_set_cs_bm_lowlevel_stage2";
        c.say(voice, "vo/ai/gearheads/ps_discussion_08").wait(kLine + 1).say(voice, "vo/ai/gearheads/ps_discussion_10").wait(kLine + 1);
        c.say(other, "vo/ai/gearheads/ps_discussion_09").wait(kLine + 1).fire("game_target_relay_music_level_2_3").remove("game_light_falling").step(kStick);
        c.wait(0.1f).sound("player1", "ui/defib/fire").fire("speaker_elev_lights");
        for (int i = 1; i <= 4; ++i) c.fire("fx_func_emitter_elev_" + std::to_string(i));
        c.fire("target_relay_random_spark").wait(1).sound(".e_F8_L", ding).wait(3.5f);
        c.move(".e_F1_TDoor", Way::Up, 12, {1.5f, 1.5f, 0}).move(".e_F1_BDoor", Way::Up, -68).sound(".e_F1_BDoor", opens).arrive(1.5f).step(kJamStep);

        // The upper half does not come any further, and tries for ever.
        programs_[kJam].move(".e_F1_TDoor", Way::Up, -4, {0.3f, 0.3f, 0}).wait(4).fire("speaker_elev_fail_3").move(".e_F1_TDoor", Way::Up, 4, {1, 0, 0.7f}).arrive(1);
        programs_[kJam].wait(0.5f).quiet("speaker_elev_fail_3").step(kJamStep);
    }
    static constexpr int kJamStep = 10000;

    void start(World& world, Entity& self) override {
        ProgramLogic::start(world, self);
        for (const char* n : {"func_dynamic_elev_blocker", "func_dynamic_elev_blocker_2", ".e_F3_L", ".e_F5_L"})
            if (Entity* e = resolve(world, self, n)) e->hidden = false;
        for (const char* n : {"game_light_point_3", "game_func_dynamic_55", "game_func_flare_1"})
            if (Entity* e = resolve(world, self, n)) e->hidden = true;
    }
    void resumed(World& world, Entity& self) override {
        if (spared_) tell(world, self, "spare player", 1);
        if (held_) tell(world, self, "hold player", 1), tell(world, self, "fade out", 0);
    }
    const char* prompt(World&, const Entity&) override { return ready_ ? "Use the lift" : nullptr; }
    void activate(World& world, Entity& self, EntityId) override {
        if (!came_) return came_ = true, busy_ = true, play(world, self, kArrive);
        if (!left_) return left_ = true, play(world, self, kLeave);
        fetch(world, self);
    }
    void fetch(World& world, Entity& self) {
        if (busy_) return later(world, self, 1, kFetchStep);
        play(world, self, kFetch);
    }
    static constexpr int kFetchStep = 10001;
    void use(World& world, Entity& self, EntityId) override {
        if (!ready_) return;
        ready_ = false;
        play(world, self, kRide);
    }
    static void tell(World& world, const Entity& self, const char* what, float value) { world.emit(Type::Signal, self.id, world.player(), what, {}, value); }
    void step(World& world, Entity& self, int n) override {
        switch (n) {
            case kAway: busy_ = false; break;
            case kReady: ready_ = true; break;
            case kFetchStep: fetch(world, self); break;
            case kCall:
                if (const Entity* e = world.find("ai_elev_mechanic")) world.emit(Type::Signal, e->id, world.player(), "animation", "ai/bandits/body/pipe_actionScript/ps_boss");
                if (const Entity* e = world.find("ai_elev_assist")) world.emit(Type::Signal, e->id, world.player(), "animation", "ai/bandits/body/rifle_actionScript/liftclimb");
                break;
            case kLoose:
                spared_ = true;
                tell(world, self, "spare player", 1);
                if (const Entity* e = world.find("game_envarea_1")) world.setTransform(e->id, {-5602, 1459, 1356}, e->axis);
                break;
            case kLand: {
                held_ = true;
                tell(world, self, "fade out", 0.1f), tell(world, self, "hold player", 1);
                const Entity* to = world.find("info_null_player_teleport_pos");
                if (!to || world.player() == kNoEntity) break;
                world.setTransform(world.player(), to->origin, to->axis);
                world.emit(Type::Teleported, world.player(), to->id);
                break;
            }
            case kStick:
                held_ = spared_ = false;
                tell(world, self, "hold player", 0), tell(world, self, "spare player", 0), tell(world, self, "fade in", 0.5f);
                break;
            case kJamStep:
                world.activateByName(world.random(0, 1) > 0.5f ? "speaker_elev_fail_1" : "speaker_elev_fail_2", world.player());
                play(world, self, kJam);
                break;
            default: {  // the body slips a little, or comes back up
                const int way = n - kSlip;
                if (way < 0 || way >= 200) return;
                const float seconds = float(way / 2) / 100;
                if (way % 2 == 0) slip_ = world.random(1, 2.3f);
                if (Entity* e = resolve(world, self, ".e_Body")) moveAlong(world, *e, Way::Up, way % 2 ? slip_ : -slip_, {seconds, 0, seconds});
            }
        }
    }
    void keep(StateIo& io) override { io.io(came_), io.io(left_), io.io(busy_), io.io(ready_), io.io(spared_), io.io(held_), io.io(slip_); }
    bool came_ = false, left_ = false, busy_ = false, ready_ = false, spared_ = false, held_ = false;
    float slip_ = 1;
};

// ---- The end.

// final_piston: two great pistons that go up and down against each other, with their gears, for as long as the machine has
// power. Switched off they stop where they are; sparks fly, the work is done, and then they go on the other way.
class GreatPistonLogic : public ProgramLogic {
public:
    bool idle() const override { return !on_ && !halting_; }

private:
    enum { kRise, kFall, kHalt };
    enum Step { kArrived, kNext, kSteam, kAgain, kPuff };
    static constexpr float kWay = 378;

    void build(World&, Entity&) override {
        const Times t{6, 2, 2};
        programs_.resize(3);
        for (const int way : {kRise, kFall}) {
            const float turns = way == kRise ? 348.f : -348.f;
            programs_[size_t(way)].turn(".fm_left_gear", turns, 0, 0, t).turn(".fm_right_gear", turns, 0, 0, t).arrive(6).step(kArrived);
        }
        const auto bolt = [](int n) { return "game_func_eboltemitter_piston_electric_" + std::to_string(n); };
        const char* const spark = "projectile/impacts/electrobolt/liquid";
        programs_[kHalt].fire("game_speaker_switch_engine").fire("game_speaker_switch_engine_electric_hum")
            .wait(1).sound("", spark).fire(bolt(1)).wait(0.5f).sound(".fm_right_piston", spark).fire(bolt(2))
            .wait(1).fire(bolt(1)).wait(0.5f).fire(bolt(2)).wait(1).sound("", spark).fire(bolt(3)).wait(1.5f).fire(bolt(3))
            .wait(0.5f).fire("game_target_relay_ready_attacker_delay").wait(1.7f).fire("game_target_relay_complete_job_delay").fire("game_speaker_piston_restart").step(kAgain)
            .wait(1.3f).quiet("game_speaker_piston_creek");
    }
    void activate(World& world, Entity& self, EntityId) override {
        if (halting_) return;
        if (!on_) return run(world, self);
        on_ = false, halting_ = true;
        for (const char* n : {"", ".fm_right_piston", ".fm_left_gear", ".fm_right_gear"})
            if (Entity* e = resolve(world, self, n))
                if (MoverLogic* m = moverOf(e)) m->stop(world, *e);
        hum(world, false);
        const auto height = [&](const char* name, float otherwise) {
            const Entity* e = world.find(name);
            return e ? e->origin.z : otherwise;
        };
        const float bottom = self.fields.vector("spawnPosition").z;
        up_ = std::fabs(self.origin.z - height("game_info_null_compare_top", bottom + kWay)) < std::fabs(self.origin.z - height("game_info_null_compare_bot", bottom));
        play(world, self, kHalt);
    }
    void run(World& world, Entity& self) {
        on_ = true;
        world.activateByName("game_speaker_switch_engine", world.player());
        world.activateByName("game_speaker_switch_engine_electric_hum", world.player());
        if (const Entity* g = resolve(world, self, ".fm_left_gear")) tooth_ = g->axis.z;
        step(world, self, kSteam);
        step(world, self, kNext);
    }
    void hum(World& world, bool on) {
        if (humming_ == on) return;
        humming_ = on;
        world.activateByName("game_speaker_moving_piston", world.player());
    }
    void step(World& world, Entity& self, int n) override {
        if (n == kAgain) return halting_ = false, run(world, self);
        if (n >= kPuff) {
            if (size_t(n - kPuff) >= self.targets.size()) return;
            const Entity* e = world.find(self.targets[size_t(n - kPuff)]);
            if (!e) return;
            world.activate(e->id, world.player());
            return world.emit(Type::DoorSound, e->id, world.player(), "object_event/steamchuffs/steamblast2");
        }
        if (!on_) return;
        if (n == kSteam) return steam(world, self);
        if (n == kArrived) {
            hum(world, false);
            world.activateByName("game_speaker_stop_piston", world.player());
            return later(world, self, 0.8f, kNext);
        }
        up_ = !up_;
        hum(world, true);
        const Times t{6, 2, 2};
        const auto send = [&](Entity* e, float by) {
            if (!e) return;
            Vec3 to = e->fields.vector("spawnPosition");
            to.z += up_ ? by : 0;
            if (MoverLogic* m = timed(e, t)) m->moveTo(world, *e, to);
        };
        send(&self, kWay), send(resolve(world, self, ".fm_right_piston"), -kWay);
        play(world, self, up_ ? kRise : kFall);
    }
    // Now and then up to three of its targets let off steam.
    void steam(World& world, Entity& self) {
        float at = 0;
        std::vector<int> left;
        for (size_t i = 0; i < std::min<size_t>(self.targets.size(), 5); ++i) left.push_back(int(i));
        if (world.random(0, 1) >= 0.5f) {
            const int n = 1 + std::min(2, int(world.random(0, 3)));
            for (int i = 0; i < n && !left.empty(); ++i) {
                const size_t k = std::min(left.size() - 1, size_t(world.random(0, float(left.size()))));
                if (i) at += world.random(0, 0.5f);
                later(world, self, at, kPuff + left[k]);
                left.erase(left.begin() + std::ptrdiff_t(k));
            }
        }
        later(world, self, at + world.random(3, 6), kSteam);
    }
    void tick(World& world, Entity& self) override {
        if (!on_) return;
        const Entity* g = resolve(world, self, ".fm_left_gear");
        if (!g || dot(g->axis.z, tooth_) > std::cos(radians(27))) return;
        tooth_ = g->axis.z;
        world.emit(Type::DoorSound, g->id, kNoEntity, "zq/prison_coop/spike_gear_tick_near");
    }
    void keep(StateIo& io) override { io.io(on_), io.io(up_), io.io(halting_), io.io(humming_), io.io(tooth_); }
    bool on_ = false, up_ = false, halting_ = false, humming_ = false;  // up_: the way of the last move
    Vec3 tooth_{0, 0, 1};
};

// finallever: the great switch, once.
class GreatSwitchLogic : public ProgramLogic {
    void build(World&, Entity&) override {
        programs_ = {Program().targets(".fm_lever").turn(".fm_lever", 0, 0, -44.8f, {0.7f, 0.7f, 0}).arrive(0.7f).show("game_func_dynamic_13").light("game_light_3", true, 0.1f)};
    }
    const char* prompt(World&, const Entity&) override { return used_ ? nullptr : "Cut the power"; }
    void use(World& world, Entity& self, EntityId) override {
        if (!used_) activate(world, self, world.player());
    }
    void activate(World& world, Entity& self, EntityId) override {
        used_ = true;
        // Guess, so that nobody gets stuck: the gate behind the player starts the pistons as it falls. If it never did, the
        // switch would start them instead of stopping them, and nothing would come of it.
        eachScript<GreatPistonLogic>(world, [&](GreatPistonLogic& p, Entity& e) {
            if (p.idle()) world.activate(e.id, world.player());
        });
        play(world, self, 0);
    }
    void keep(StateIo& io) override { io.io(used_); }
    bool used_ = false;
};

// finalDoor: a gate of two halves that begins to close, jams, and falls shut when it is activated again. It is always there,
// so what the script does as the level begins, and what its functions share, is kept here as well.
class GateLogic : public ProgramLogic {
public:
    // A trap is running for so long: a way round it opens, and with `retreat` those who fight there draw back.
    void trap(World& world, Entity& self, float seconds, bool retreat) {
        if (!blocked_) blocked_ = true, world.activateByName("game_aas_obstacle_37", world.player());
        if (retreat)
            for (const char* n : {"game_target_group_set_cs_gh_frc_p1i_retreat", "game_target_group_set_cs_gh_frc_p1e_defend"}) world.activateByName(n, world.player());
        if (traps_ < 3) ++traps_, later(world, self, seconds, kClear);
    }

private:
    enum { kMain, kSlide, kNudge, kAgain, kShut };
    enum Step { kStuck, kTry, kClear, kMusic };
    void build(World&, Entity&) override {
        const std::string left = "", right = ".fm_right";
        programs_.resize(5);
        const auto both = [&](Program& p, float by, Times t) { p.move(left, Way::Left, by, t).move(right, Way::Left, -by, t); };
        programs_[kMain].wait(0.5f).open("game_door_well_door1_5").turn("game_func_mover_close_behind", 0, 93.75f, 0);
        both(programs_[kMain], -53.5f, {0.2f, 0, 0.2f});
        programs_[kMain].wait(4.5f).step(kMusic);
        both(programs_[kSlide], 17, {8, 0.1f, 0}), programs_[kSlide].fire("speaker_elev_fail_6").arrive(8).step(kStuck);
        both(programs_[kNudge].fire("speaker_elev_fail_6"), -4, {0.3f, 0.3f, 0}), programs_[kNudge].wait(3.5f).step(kTry);
        both(programs_[kAgain].fire("speaker_elev_fail_6"), 4, {1, 0, 0.7f}), programs_[kAgain].arrive(1).step(kStuck);
        const Times fall{0.2f, 0, 0};
        programs_[kShut].quiet("speaker_elev_fail_6").show("game_func_dynamic_12").fire("game_aas_obstacle_41");
        programs_[kShut].moveTo(left, "game_info_null_fdoor_left_end", fall).moveTo(right, "game_info_null_fdoor_right_end", fall).sound(left, "maps/bash_tv/halfdoors_open");
        programs_[kShut].arrive(0.2f).fire("fx_func_emitter_1").sound(left, "maps/rcbombbase/broken_lift/break_03");
    }
    bool begins() const override { return true; }
    void begin(World& world, Entity& self) override { play(world, self, kMain); }
    void activate(World& world, Entity& self, EntityId) override {
        closing_ = !closing_;
        play(world, self, closing_ ? kSlide : kShut);
    }
    void step(World& world, Entity& self, int n) override {
        switch (n) {
            case kStuck:
                if (!closing_) return;
                world.activateByName(world.random(0, 1) > 0.5f ? "speaker_elev_fail_4" : "speaker_elev_fail_5", world.player());
                play(world, self, kNudge);
                break;
            case kTry:
                if (closing_) play(world, self, kAgain);
                break;
            case kClear:
                if (traps_ == 0 || --traps_ > 0) return;
                for (const char* name : {"game_target_group_set_cs_gh_frc_p1i_impaleeme", "game_target_group_set_cs_gh_frc_p1e_fry"}) world.activateByName(name, world.player());
                if (blocked_) blocked_ = false, world.activateByName("game_aas_obstacle_37", world.player());
                break;
            // Whoever plays the music goes by the calls of the functions music_level_0 to 3.
            case kMusic: world.emit(Type::ScriptCall, self.id, world.player(), "music_level_1"); break;
        }
    }
    void keep(StateIo& io) override { io.io(closing_), io.io(blocked_), io.io(traps_); }
    bool closing_ = false, blocked_ = false;
    uint8_t traps_ = 0;
};

// ---- Functions of the script that keep something.

// setBlocked6, setBlocked8, decapActive
class TrapLogic : public EntityLogic {
public:
    TrapLogic(float seconds, bool retreat) : seconds_(seconds), retreat_(retreat) {}

private:
    void called(World& world, Entity&, EntityId) override {
        eachScript<GateLogic>(world, [&](GateLogic& g, Entity& e) { g.trap(world, e, seconds_, retreat_); });
    }
    float seconds_;
    bool retreat_;
};

// machineWork: somebody hammers at a machine, until it is called again.
class HammerLogic : public ProgramLogic {
    static constexpr const char* kWho = "game_ai_bandits_gearhead_gearhead_soldier_assaultrifle_59";
    void build(World&, Entity&) override {
        const std::string blow = "object_event/movement/hammering/garage_metal_hammering_distant", wrench = "object_event/movement/manual_wrench/manual_wrench_distant";
        programs_ = {Program().wait(0.49f).sound(kWho, blow).wait(0.13f).sound(kWho, wrench).wait(1.02f).sound(kWho, wrench).wait(2.55f).sound(kWho, blow)
                         .wait(0.45f).sound(kWho, blow).wait(0.15f).sound(kWho, wrench).wait(1.06f).sound(kWho, wrench).wait(2.48f).step(1)};
    }
    void called(World& world, Entity& self, EntityId) override {
        on_ = !on_;
        if (on_ && !busy_) busy_ = true, later(world, self, 0.5f, 0);
    }
    void step(World& world, Entity& self, int again) override {
        const Entity* e = world.find(kWho);
        busy_ = on_ && aliveAi(e);
        if (!busy_) return;
        if (again) world.emit(Type::DoorSound, e->id, kNoEntity, "object_event/movement/hammering/garage_metal_hammering_distant");
        play(world, self, 0);
    }
    void keep(StateIo& io) override { io.io(on_), io.io(busy_); }
    bool on_ = false, busy_ = false;
};

// searchLoop: somebody looks for the player behind the gate, until endSearchLoop; then he sends for the others.
class SearchLogic : public ProgramLogic {
public:
    void finish(World& world, Entity& self) {
        if (ended_) return;
        ended_ = true;
        if (on_) play(world, self, 0);
    }

private:
    static constexpr const char* kWho = "game_ai_bandits_gearhead_gearhead_soldier_assaultrifle_43";
    enum Step { kLook, kIdle };
    void build(World&, Entity&) override {
        const char* const second = "game_ai_bandits_gearhead_gearhead_soldier_assaultrifle_44";
        programs_ = {Program().sound(kWho, "vo/ai/gearheads/ps_discussion_29").wait(2).sound(second, "vo/ai/gearheads/ps_discussion_30").wait(1)
                         .fire("game_target_actionscript_move_closer_2").fire("game_target_actionscript_move_closer_1").show("game_ai_bandits_gearhead_gearhead_soldier_pipe_1")
                         .fire("game_target_actionscript_run_with_leader")
                         .wait(4).remove(kWho)  // guess: by then he has run out of sight
                         .wait(1).remove("game_ai_bandits_gearhead_gearhead_soldier_pistol_22").show("ai_gearhead_blowtorcher")};
    }
    void called(World& world, Entity& self, EntityId) override {
        if (on_) return;
        on_ = true;
        if (ended_) play(world, self, 0);
        else step(world, self, kLook);
    }
    void step(World& world, Entity& self, int n) override {
        const Entity* e = world.find(kWho);
        if (ended_ || !aliveAi(e)) return;
        static const char* const looks[] = {"look_left", "look_right", "look_around", "look_under", "look_up"};
        const std::string all = "ai/bandits/body/rifle_search/";
        const bool idle = n == kIdle;
        world.emit(Type::Signal, e->id, kNoEntity, "animation", all + (idle ? "idle" : looks[std::min(4, int(world.random(0, 5)))]));
        // Guess: 3 s for a look.
        later(world, self, idle ? world.random(2, 7) : 3, idle ? kLook : kIdle);
    }
    void keep(StateIo& io) override { io.io(on_), io.io(ended_); }
    bool on_ = false, ended_ = false;
};
class EndSearchLogic : public EntityLogic {
    void called(World& world, Entity&, EntityId) override {
        eachScript<SearchLogic>(world, [&](SearchLogic& s, Entity& e) { s.finish(world, e); });
    }
};

// blowTorchLoop: somebody works at a door with a torch, for as long as he lives.
class TorchLogic : public ProgramLogic {
    enum Step { kLight, kRest };
    static constexpr const char* kWho = "ai_gearhead_blowtorcher";
    void called(World& world, Entity& self, EntityId) override {
        if (on_) return;
        on_ = true;
        step(world, self, kLight);
    }
    void step(World& world, Entity& self, int n) override {
        const Entity* e = world.find(kWho);
        const Entity* flame = world.find("game_speaker_blowtorch_loop");
        if (n == kLight) {
            on_ = aliveAi(e);
            if (!on_) return;
            world.emit(Type::Signal, e->id, kNoEntity, "animation", "ai/settlers/body/hands_relaxed/idle_sit33");
            if (flame) world.activate(flame->id, world.player());
            later(world, self, world.random(5, 10), kRest);
        } else {
            world.activateByName("game_speaker_blowtorch_stop", world.player());
            quiet(world, flame);
            if (aliveAi(e)) world.emit(Type::Signal, e->id, kNoEntity, "animation", "ai/settlers/body/hands_accent/accent_sit33_blowtorch");
            later(world, self, 3, kLight);  // guess
        }
    }
    void keep(StateIo& io) override { io.io(on_); }
    bool on_ = false;
};

// removeAI: whoever comes into the trigger goes. The lift and the lock-down clear rooms this way that are left behind.
class ClearLogic : public EntityLogic {
    void called(World& world, Entity&, EntityId by) override {
        if (const Entity* e = world.get(by); e && e->actor && e->actor->kind == ActorKind::Ai) world.remove(by);
    }
};

template <class T, class... Args>
World::Factory make(Args... args) {
    return [=] { return std::make_unique<T>(args...); };
}

}  // namespace

void registerPowersurgeMachineClasses(World& w) {
    const auto script = [&](const char* name, World::Factory f) { w.registerScript(name, std::move(f), kMap); };
    script("elevator", make<LiftLogic>());
    script("elev_progress", make<LiftLampsLogic>());
    script("decapitator", make<CutterLogic>());
    script("final_piston", make<GreatPistonLogic>());
    script("finallever", make<GreatSwitchLogic>());
    script("finalDoor", make<GateLogic>());
    script("lever", make<LeverLogic>());
    script("lever_flame", make<FlameLeverLogic>());
    script("use_extend", make<ExtendLogic>());
    script("use_extend_flame", make<ExtendLogic>());
    script("tempDisable", make<LeverLockLogic>());
    script("disableElectricMachine", make<BreakMachineLogic>());
    script("electric_box", make<ElectricBoxLogic>());
    script("node", make<NodeLogic>());
    script("blocker_toggle", make<BlockerToggleLogic>());
    script("ambient_piston", make<PistonLogic>());
    script("shakebox", make<ShakeLogic>());
    script("camera", make<WatchLogic>());
    script("crossbow_pickup", make<PickupLogic>());
    script("no_use", make<RattleLogic>());
    script("activatorRelay", make<ActivatorRelayLogic>());
    script("target_relay_random_delay", make<RandomDelayLogic>());
    script("random_remove", make<RandomRemoveLogic>());
    script("spiderDrop", make<SpiderDropLogic>());

    script("spiderLoop", make<SpiderLoopLogic>(false));
    script("restartSpiderLoop", make<SpiderLoopLogic>(true));
    script("endSpiderLoop", make<EndSpiderLoopLogic>());
    script("setBlocked6", make<TrapLogic>(6.f, true));
    script("setBlocked8", make<TrapLogic>(4.f, true));  // whatever its name says
    script("decapActive", make<TrapLogic>(13.f, false));
    script("machineWork", make<HammerLogic>());
    script("searchLoop", make<SearchLogic>());
    script("endSearchLoop", make<EndSearchLogic>());
    script("blowTorchLoop", make<TorchLogic>());
    script("removeAI", make<ClearLogic>());

    const auto function = [&](const char* name, Program p) { script(name, make<FunctionLogic>(std::move(p))); };
    const auto tube = [](float yaw) {
        const std::string left = "game_func_mover_tubedoor_left", right = "game_func_mover_tubedoor_right", sound = "maps/bash_tv/elevator_door_close_2s";
        return Program().sound(left, sound).sound(right, sound).turn(left, 0, yaw, 0).turn(right, 0, -yaw, 0);
    };
    function("closeTubeDoors", tube(45));
    function("mechanicSequence", tube(-45).fire("game_aas_obstacle_33"));
    const std::string behind = "game_func_mover_close_behind", control = "game_func_mover_control_door";
    function("close_subway_guy_door", Program().sound(behind, "doors/metal/open").turn(behind, 0, -105, 0, {0.7f, 0.3f, 0}).arrive(0.7f).sound(behind, "doors/metal/close"));
    function("unlockFinal", Program().remove("game_door_trace_volume_16").sound(control, "doors/metal/unlocked_01").wait(0.5f).turn(control, 0, -90, 0)
                                .sound(control, "doors/metal/open").fire("game_aas_obstacle_27"));
    function("kickDoor", Program().sound("game_door_well_door1_2", "object_event/impacts/body_flesh/heavy_01")
                             .open("game_door_well_door1_2", "game_ai_bandits_gearhead_gearhead_soldier_assaultrifle_5").wait(0.5f).fire("game_aas_obstacle_3"));
    function("aiShutDoor", Program().open("game_door_hospital2_25", "game_target_spawn_96").lock("game_door_hospital2_25"));
    function("openMindDartDoor", Program().open("game_door_hospital2_1", "game_ai_bandits_gearhead_gearhead_soldier_pistol_9").fire("game_speaker_dooropen_minddart")
                                     .wait(1).lock("game_door_hospital2_1"));
    function("openSpiderTable", Program().turn("func_mover_spider_table", 0, 0, 90, {1, 0.2f, 0.3f}).sound("func_mover_spider_table", "machinery/movement/1s/mech_02a"));
    function("stopWhistle", Program().quiet("game_speaker_whistle"));

    Program fewer;
    for (const char* n : {"6", "7", "8", "30", "31", "32", "41", "42"}) fewer.hide(std::string("geo_func_flare_") + n);  // all lit until then
    for (const char* n : {"30", "23", "84", "31", "29", "40", "73", "25", "24", "82", "83"}) fewer.fire(std::string("fx_func/emitter_") + n).wait(1);
    function("reduceParticles", std::move(fewer));

    // Walls of flame: a light, a relay for the fire, and sounds that begin, go on and end.
    const auto flame = [](const std::string& sounds, const std::string& light, const std::string& relay) {
        return Program().light("game_light_flame_light_exp_seq" + light, true, 0.2f).fire(relay).fire("speaker_flamestart_" + sounds).fire("speaker_flameloop_" + sounds);
    };
    const auto ends = [](const std::string& sounds, const std::string& light, const std::string& relay) {
        return Program().fire(relay).light("game_light_flame_light_exp_seq" + light, false, 1.5f).quiet("speaker_flameloop_" + sounds).fire("speaker_flamestop_" + sounds);
    };
    function("start_flame_wall_3", flame("3", "2", "target_relay_flame_4").wait(3).quiet("speaker_flamestart_3").fire("game_target_relay_start_last_flame"));
    function("start_flame_wall_4", flame("4", "3", "target_relay_flame_5").wait(3).quiet("speaker_flamestart_4"));
    function("propane_destroyed_3", ends("4", "3", "target_relay_flame_5").wait(0.7f).fire("target_remove_flame_wall4"));
    function("disableFlame", ends("5", "4", "game_target_relay_flame_gate_stairs_on").light("game_light_flame_light_exp_seq5", false, 1));
    Program lockDown = flame("2", "1", "target_relay_flame_3");
    for (const char* n : {"300", "726", "733", "734"}) lockDown.light(std::string("game_light_") + n, true, 0.3f);
    lockDown.close("game_door_hospital2_1").lock("game_door_hospital2_1").wait(2).fire("game_trigger_ai_remove_1").wait(1).remove("game_trigger_ai_remove_1").quiet("speaker_flamestart_2");
    function("lockDown", std::move(lockDown));
}

}  // namespace rage::game
