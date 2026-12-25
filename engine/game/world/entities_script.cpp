// Script objects written by hand: what the scripts of the levels do that matters for the story. An entity asks for one
// with scriptObject.type, or for a function of the script with call; see World::registerScript. The names of entities
// in here are those that the scripts name themselves.
#include <cmath>

#include "engine/game/world/entities.h"
#include "engine/game/world/entities_spawn.h"

namespace rage::game {
namespace {

using Type = Event::Type;

const char* const kNeverMind = nullptr;
constexpr double kSettle = 1.5 / kTicksPerSecond;  // after which a mover has arrived

// One thing that a script does, some time after it was called.
struct Act {
    enum What : uint8_t { Show, Hide, Remove, Fire, Targets, Sound, Open, Turn, Give };
    float at = 0;
    What what = Fire;
    std::string on = {};    // an entity; ".x": the one that scriptObject.x names; empty: the one with the script
    std::string text = {};  // the sound; for Give the item is `on`
    float seconds = 0;   // for Turn, as are the rest: degrees
    float pitch = 0, yaw = 0, roll = 0;
    float accelerate = 0;
};
using Acts = std::vector<Act>;

void perform(World& world, Entity& self, const Act& a) {
    if (a.what == Act::Give) return world.emit(Type::ItemGiven, self.id, world.player(), a.on, {}, 1);
    Entity* e = a.on.empty() ? &self : world.find(a.on[0] == '.' ? self.fields.text("scriptObject" + a.on) : a.on);
    if (!e) return;
    switch (a.what) {
        case Act::Show: world.setHidden(e->id, false); break;
        case Act::Hide: world.setHidden(e->id, true); break;
        case Act::Remove: world.remove(e->id); break;
        case Act::Fire: world.activate(e->id, world.player()); break;
        case Act::Targets: world.activateTargets(*e, world.player()); break;
        case Act::Sound: world.emit(Type::DoorSound, e->id, world.player(), a.text); break;
        case Act::Open:
            if (DoorLogic* d = doorOf(e)) d->setLocked(world, *e, false), d->open(world, *e, world.player());
            break;
        case Act::Turn:
            if (MoverLogic* m = moverOf(e)) m->setTimes(a.seconds, a.accelerate, 0), m->rotateBy(world, *e, a.pitch, a.yaw, a.roll);
            break;
        case Act::Give: break;
    }
}

// A list of acts, played from its start when the function is called. Timers carry it, so that it goes on after loading.
class SequenceLogic : public EntityLogic {
public:
    SequenceLogic() = default;
    explicit SequenceLogic(Acts acts) : acts_(std::move(acts)) {}
    void called(World& world, Entity& self, EntityId) override { play(world, self); }
    void timer(World& world, Entity& self, int n, EntityId) override {
        if (n >= 0 && size_t(n) < acts_.size()) perform(world, self, acts_[size_t(n)]);
    }

protected:
    void play(World& world, Entity& self) {
        for (size_t i = 0; i < acts_.size() && self.active; ++i) {
            if (acts_[i].at > 0) world.afterScript(self, acts_[i].at, int(i), world.player());
            else perform(world, self, acts_[i]);
        }
    }
    Acts acts_;
};

// The bridge that is let down later must not be seen before.
class BridgeLogic : public SequenceLogic {
public:
    using SequenceLogic::SequenceLogic;
    void start(World& world, Entity&) override {
        if (const Entity* e = world.find("func_dynamic_osbridge_downposition")) world.setHidden(e->id, true);
    }
};

bool underWay(World& world, const char* job) { return world.jobs().state(job) == JobState::Accepted; }

// Something to use once, while a job is to be done.
class JobSwitchLogic : public SequenceLogic {
public:
    JobSwitchLogic(const char* job, const char* prompt, Acts acts) : SequenceLogic(std::move(acts)), job_(job), prompt_(prompt) {}
    const char* prompt(World& world, const Entity&) override { return !used_ && underWay(world, job_) ? prompt_ : kNeverMind; }
    void use(World& world, Entity& self, EntityId) override {
        if (used_ || !underWay(world, job_)) return;
        used_ = true;
        play(world, self);
    }
    void state(StateIo& io) override { io.io(used_); }

private:
    const char *job_, *prompt_;
    bool used_ = false;
};

// c4: a charge is laid here, ticks and goes off. Its own targets are left to the effects, which take their time.
class ChargeLogic : public SequenceLogic {
public:
    void spawn(World&, Entity& self) override {
        const float ticks = clampf(float(self.fields.number("scriptObject.f_TimerLength", 2)), 1, 60);
        // The lengths of the two sounds it waits for are ours.
        const float laid = 0.7f, bell = laid + ticks + 0.1f, blast = bell + 2;
        acts_ = {{0, Act::Hide, ""}, {0, Act::Hide, "func_mover_1"}, {0, Act::Hide, "func_dynamic_134"}, {0, Act::Show, ".e_SolidC4"}, {0, Act::Show, "func_dynamic_133"},
                 {0, Act::Sound, "", "weapon/grenades/pin"}, {laid, Act::Fire, "speaker_wind_up"}, {laid + 1, Act::Fire, "speaker_ticking"},
                 {bell, Act::Sound, "", "weapon/dropbomb/bell"}, {blast, Act::Fire, "speaker_ticking"}, {blast, Act::Hide, ".e_SolidC4"}, {blast, Act::Hide, "func_dynamic_133"},
                 {blast, Act::Fire, "fx_barricade_explosion_relay"}};
    }
    const char* prompt(World&, const Entity&) override { return laid_ ? kNeverMind : "Place the charge"; }
    void use(World& world, Entity& self, EntityId) override {
        if (laid_) return;
        laid_ = true;
        play(world, self);
    }
    void state(StateIo& io) override { io.io(laid_); }

private:
    bool laid_ = false;
};

// Moves the entity that has it, one step after the other. The directions are its own.
class SlideLogic : public EntityLogic {
protected:
    struct Step {
        float seconds, accelerate;
        Vec3 by;
        float wait = 0;  // afterwards
    };
    // Begins with steps()[first] and goes on to `end`.
    void go(World& world, Entity& self, int first, int end) {
        at_ = first, end_ = end;
        next(world, self);
    }
    bool sliding() const { return at_ < end_; }
    virtual const std::vector<Step>& steps() const = 0;
    virtual void begins(World&, Entity&, int /*step*/) {}

    void timer(World& world, Entity& self, int, EntityId) override {
        ++at_;
        next(world, self);
    }
    void state(StateIo& io) override {
        io.io(at_), io.io(end_);
        if (io.reading() && (at_ < 0 || end_ < 0 || at_ > end_ || size_t(end_) > steps().size())) io.fail();
    }

private:
    void next(World& world, Entity& self) {
        if (!sliding()) return;
        const Step& s = steps()[size_t(at_)];
        begins(world, self, at_);
        if (MoverLogic* m = moverOf(&self)) m->setTimes(s.seconds, s.accelerate, 0), m->moveTo(world, self, self.origin + self.axis.toWorld(s.by));
        world.afterScript(self, s.seconds + s.wait + kSettle, 0, kNoEntity);
    }
    int at_ = 0, end_ = 0;
};

// damdoor: half of a gate that goes up or down for good.
class DamDoorLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        MoverLogic* m = moverOf(&self);
        if (open_ || !m) return;
        open_ = true;
        m->setTimes(1, 0.5f, 0);
        m->moveTo(world, self, self.origin + Vec3{0, 0, clampf(float(self.fields.number("scriptObject.distance")), -1000, 1000)});
    }
    void state(StateIo& io) override { io.io(open_); }
    bool open_ = false;
};

// wolf_secret_door: back into the wall and then aside; activated again it closes.
class SecretDoorLogic : public SlideLogic {
    const std::vector<Step>& steps() const override {
        static const std::vector<Step> all = {{0.5f, 0.5f, {8, 0, 0}}, {1, 1, {0, 136, 0}}, {1.5f, 1.5f, {0, -136, 0}}, {1, 1, {-8, 0, 0}}};
        return all;
    }
    void begins(World& world, Entity&, int step) override {
        if (step % 2 == 0) world.activateByName("speaker_wolf_secret_door", world.player());
    }
    void activate(World& world, Entity& self, EntityId) override {
        if (sliding()) return;
        open_ = !open_;
        go(world, self, open_ ? 0 : 2, open_ ? 2 : 4);
    }
    void state(StateIo& io) override { SlideLogic::state(io), io.io(open_); }
    bool open_ = false;
};

// wolf_door: goes aside for a moment.
class WolfDoorLogic : public SlideLogic {
    const std::vector<Step>& steps() const override {
        static const std::vector<Step> all = {{1.5f, 1.5f, {0, 136, 0}, 4}, {1.5f, 1.5f, {0, -136, 0}}};
        return all;
    }
    void begins(World& world, Entity&, int) override { world.activateByName("speaker_wolf_door", world.player()); }
    void activate(World& world, Entity& self, EntityId) override {
        if (!sliding()) go(world, self, 0, 2);
    }
    const char* prompt(World&, const Entity&) override { return sliding() ? kNeverMind : "Open"; }
    void use(World& world, Entity& self, EntityId user) override { activate(world, self, user); }
};

// tankonspline: brings a gas bottle and carries it along the rail to the far end, where it goes away again.
class TankLogic : public EntityLogic {
public:
    bool moving() const { return leg_ != 0; }

private:
    struct Leg {
        const char* to;  // the place, or what it turns with
        float seconds;
        bool turn;
    };
    static const std::vector<Leg>& legs() {
        static const std::vector<Leg> all = {{"tank_point1", 15, false}, {"rotate_tank1", 1.25f, true}, {"tank_point2", 4, false}, {"rotate_tank2", 1.25f, true}, {"tank_point_end", 2.5f, false}};
        return all;
    }
    static constexpr int kWaiting = -1;

    void activate(World& world, Entity& self, EntityId) override {
        if (moving()) return;
        world.activateByName(self.fields.text("scriptObject.anchor_spawner"), world.player());
        world.activateByName(self.fields.text("scriptObject.tank_spawner"), world.player());
        anchorBefore_ = made(world, self, "scriptObject.anchor_spawner"), tankBefore_ = made(world, self, "scriptObject.tank_spawner");
        leg_ = kWaiting, looks_ = 0;
        world.afterScript(self, 0.25, 0, kNoEntity);
    }
    static EntityId made(World& world, const Entity& self, const char* spawner) {
        const Entity* e = world.find(self.fields.text(spawner));
        return e ? lastSpawned(world, e->id) : kNoEntity;
    }
    void timer(World& world, Entity& self, int, EntityId) override {
        if (leg_ == kWaiting) {
            const EntityId anchor = made(world, self, "scriptObject.anchor_spawner"), tank = made(world, self, "scriptObject.tank_spawner");
            if (anchor == kNoEntity || anchor == anchorBefore_ || tank == kNoEntity || tank == tankBefore_) {
                // Somebody is in the way there.
                if (++looks_ < 60) world.afterScript(self, 0.25, 0, kNoEntity);
                else leg_ = 0;
                return;
            }
            anchor_ = anchor;
            world.setTransform(anchor, world.get(anchor)->origin, Axis());
            world.bind(tank, anchor);
            world.emit(Type::DoorSound, anchor, kNoEntity, "machinery/motors_and_servos/damfac_conveyor_loop");
            leg_ = 1;
        } else {
            ++leg_;
        }
        Entity* anchor = world.get(anchor_);
        if (!anchor || !anchor->active || size_t(leg_) > legs().size()) {
            // What hangs on it goes along; that is all it was for.
            if (anchor && anchor->active) {
                for (const EntityId child : std::vector<EntityId>(anchor->children)) world.remove(child);
                world.remove(anchor_);
            }
            leg_ = 0;
            return;
        }
        const Leg& leg = legs()[size_t(leg_) - 1];
        if (Entity* to = world.find(leg.to)) {
            Entity* moves = leg.turn ? to : anchor;
            if (leg.turn) world.bind(anchor_, to->id);
            else if (const EntityId parent = anchor->bindParent; parent != kNoEntity) world.unbind(anchor_);
            if (MoverLogic* m = moverOf(moves)) {
                m->setTimes(leg.seconds, 0, 0);
                if (leg.turn) m->rotateBy(world, *moves, 0, 90, 0);
                else m->moveTo(world, *moves, to->origin);
            }
        }
        world.afterScript(self, leg.seconds + kSettle, 0, kNoEntity);
    }
    void state(StateIo& io) override {
        io.io(leg_), io.io(looks_), io.io(anchor_), io.io(anchorBefore_), io.io(tankBefore_);
        if (io.reading() && (leg_ < kWaiting || leg_ > int(legs().size()))) io.fail();
    }
    int leg_ = 0, looks_ = 0;  // 1 and on: legs()[leg_ - 1]
    EntityId anchor_ = kNoEntity, anchorBefore_ = kNoEntity, tankBefore_ = kNoEntity;
};

// tankspline_switch: a lever that sends the bottle on its way and comes back when that has arrived.
class TankSwitchLogic : public EntityLogic {
    const char* prompt(World& world, const Entity& self) override { return down_ || busy(world, self) ? kNeverMind : "Pull the lever"; }
    void use(World& world, Entity& self, EntityId) override {
        if (down_ || busy(world, self)) return;
        down_ = true;
        lamps(world, self, false);
        world.activateTargets(self, world.player());
        pull(world, self, 115);
        world.afterScript(self, 0.5, 0, kNoEntity);
    }
    void timer(World& world, Entity& self, int back, EntityId) override {
        if (back) return down_ = false, lamps(world, self, true);
        if (busy(world, self)) return world.afterScript(self, 0.1, 0, kNoEntity);
        pull(world, self, -115);
        world.afterScript(self, 0.5, 1, kNoEntity);
    }
    static bool busy(World& world, const Entity& self) {
        for (const std::string& t : self.targets)
            if (const Entity* e = world.find(t))
                if (const auto* tank = dynamic_cast<const TankLogic*>(e->script.get()); tank && tank->moving()) return true;
        return false;
    }
    static void pull(World& world, const Entity& self, float roll) {
        const std::string lever = self.fields.text("scriptObject.lever");
        Entity* e = world.find(lever);
        if (!e) return;
        world.emit(Type::DoorSound, e->id, world.player(), "object_event/switches/throwswitch_01");
        if (MoverLogic* m = moverOf(e)) m->setTimes(0.5f, 0.5f, 0), m->rotateBy(world, *e, 0, 0, roll);
    }
    static void lamps(World& world, const Entity& self, bool green) {
        if (const Entity* e = world.find(self.fields.text("scriptObject.cagelight_green"))) world.setHidden(e->id, !green);
        if (const Entity* e = world.find(self.fields.text("scriptObject.cagelight_red"))) world.setHidden(e->id, green);
    }
    void state(StateIo& io) override { io.io(down_); }
    bool down_ = false;
};

// switch_single_use: works once; activating it makes it work again, or takes that away.
class SingleSwitchLogic : public EntityLogic {
    const char* prompt(World&, const Entity&) override { return ready_ ? "Use" : kNeverMind; }
    void use(World& world, Entity& self, EntityId) override {
        if (!ready_) return;
        ready_ = false;
        world.activateTargets(self, world.player());
    }
    void activate(World&, Entity&, EntityId) override { ready_ = !ready_; }
    void state(StateIo& io) override { io.io(ready_); }
    bool ready_ = true;
};

// rotatingSwitch: the wheel of a tap. How far it turns is ours.
class TapLogic : public EntityLogic {
    const char* prompt(World&, const Entity&) override { return turning_ ? kNeverMind : open_ ? "Close" : "Open"; }
    void use(World& world, Entity& self, EntityId by) override { activate(world, self, by); }
    void activate(World& world, Entity& self, EntityId) override {
        MoverLogic* m = moverOf(&self);
        if (turning_ || !m) return;
        turning_ = true;
        m->setTimes(0.5f, 0.5f, 0);
        m->rotateBy(world, self, open_ ? -180.f : 180.f, 0, 0);
        world.afterScript(self, 0.5, 0, kNoEntity);
    }
    void timer(World& world, Entity& self, int, EntityId) override {
        turning_ = false, open_ = !open_;
        world.activateTargets(self, world.player());
        const std::string on = self.fields.text("scriptObject.waterSoundOn"), off = self.fields.text("scriptObject.waterSoundOff");
        world.activateByName(open_ ? on : off, world.player());
    }
    void state(StateIo& io) override { io.io(open_), io.io(turning_); }
    bool open_ = false, turning_ = false;
};

// shakebox and its like: trembles until it is activated.
class ShakeLogic : public EntityLogic {
public:
    explicit ShakeLogic(Vec3 degrees) : degrees_(degrees) {}

private:
    static constexpr int kHalf = 5;  // ticks for one way
    void activate(World& world, Entity& self, EntityId) override {
        shift(world, self, 0);
        on_ = !on_;
    }
    void tick(World& world, Entity& self) override {
        if (!on_ || !self.present()) return;
        const int t = int(world.tick() % uint64_t(2 * kHalf));
        shift(world, self, float(t <= kHalf ? t : 2 * kHalf - t) / float(kHalf));
    }
    void shift(World& world, Entity& self, float to) {
        const Vec3 d = degrees_ * (to - at_);
        at_ = to;
        world.setTransform(self.id, self.origin, Axis::fromAngles(d.x, d.y, d.z) * self.axis);
    }
    void state(StateIo& io) override { io.io(on_), io.io(at_); }
    Vec3 degrees_;  // pitch, yaw, roll
    bool on_ = true;
    float at_ = 0;
};

// durar_repeat_get_radio: he asks for the radio, and again and again, until it is there.
class AskForRadioLogic : public EntityLogic {
    void called(World& world, Entity& self, EntityId) override {
        const char* const job = "jobs/wasteland1/hagar/hidden/pickup_towtruckradio";
        if (world.jobs().state(job) == JobState::None) world.applyJob(job, JobState::Accepted);
        world.afterScript(self, 10, 0, kNoEntity);
    }
    void timer(World& world, Entity& self, int, EntityId) override {
        if (world.playerQuery().gameStateInt("gamestateint/wasteland1/firstvehicle/waitforradiopickup") >= 1) return;
        world.activateByName("target_actionscript_repeat_durar_pickupradio", world.player());
        world.afterScript(self, 10, 0, kNoEntity);
    }
};

// removeContentsBB: those who stood at the gate before the attack go away.
class ClearGateLogic : public EntityLogic {
    void called(World& world, Entity&, EntityId) override {
        for (const char* name : {"bb_target_spawn_pre_1", "bb_target_spawn_pre_2"})
            if (const Entity* e = world.find(name)) world.remove(lastSpawned(world, e->id));
    }
};

template <class T, class... Args>
World::Factory make(Args... args) {
    return [=] { return std::make_unique<T>(args...); };
}

}  // namespace

void registerScriptObjects(World& w) {
    // ---- The wasteland.
    w.registerScript("c4", make<ChargeLogic>());
    w.registerScript("removeContentsBB", make<ClearGateLogic>());
    w.registerScript("dish_switch", [] {
        return std::make_unique<JobSwitchLogic>("jobs/wasteland1/outrigger/repair_radio_tower", "Turn the dish",
                                                Acts{{0, Act::Sound, ".switch_handle", "maps/subwaytown/machinery/lift/switch_01"},
                                                     {0, Act::Turn, ".switch_handle", "", 1, 0, 0, 180},
                                                     {0.25f, Act::Targets, ""},
                                                     {0.25f, Act::Fire, "fx_radio_tower_relay"}});
    });
    w.registerScript("fireworks_cluster", [] {
        return std::make_unique<JobSwitchLogic>("jobs/wasteland1/outrigger/signaling_the_guard_tower", "Light the fireworks",
                                                Acts{{0, Act::Fire, "target_relay_fireworks"},
                                                     {2, Act::Fire, "target_show_fireworks_mutant_1"},
                                                     {4, Act::Fire, "target_show_fireworks_mutant_2"},
                                                     {8, Act::Fire, "target_show_fireworks_mutant_3"},
                                                     {8, Act::Fire, "target_job_signalling"}});
    });
    w.registerScript("switch_single_use", make<SingleSwitchLogic>());
    const auto sequence = [&](const char* name, Acts acts) { w.registerScript(name, make<SequenceLogic>(std::move(acts))); };
    sequence("radio_dish_rotate", {{0, Act::Sound, "radio_tower_dish", "machinery/motors_and_servos/8s_commtower_rotation"}, {0, Act::Turn, "radio_tower_dish", "", 8, 0, 110, 0}});
    sequence("garage_open_durar", {{0, Act::Show, "func_dynamic_dr_door_open_hiden_1"}, {0, Act::Show, "func_dynamic_dr_door_open_hiden_2"},
                                   {0, Act::Hide, "func_dynamic_dr_door_closed_1"}, {0, Act::Hide, "func_dynamic_dr_door_closed_2"},
                                   {0, Act::Sound, "func_dynamic_dr_door_open_hiden_2", "doors/garage_doors/door_close_3s_01"}});
    sequence("garage_open_dan", {{0, Act::Hide, "garage_door_dan_closed_hidden"}, {0, Act::Show, "garage_door_open_dan"}, {0, Act::Sound, "garage_door_open_dan", "doors/garage_doors/door_open_3s_01"}});
    sequence("garage_close_dan", {{0, Act::Show, "garage_door_dan_closed_hidden"}, {0, Act::Hide, "garage_door_open_dan"}, {0, Act::Sound, "garage_door_dan_closed_hidden", "doors/garage_doors/door_close_3s_01"}});
    w.registerScript("lower_outrigger_bridge", make<BridgeLogic>(Acts{{0, Act::Remove, "func_dynamic_osbridge_upposition"},
                                                                      {0, Act::Remove, "func_dynamic_osbridge_barricade1"},
                                                                      {0, Act::Remove, "func_dynamic_osbridge_barricade2"},
                                                                      {0, Act::Remove, "func_dynamic_osbridge_barricade3"},
                                                                      {0, Act::Remove, "func_dynamic_135"},
                                                                      {0, Act::Show, "func_dynamic_osbridge_downposition"}}));
    // The buggy. What durar_start_cinematic does, a black picture, comes with the cinematic.
    w.registerScript("durar_repeat_get_radio", make<AskForRadioLogic>());
    sequence("durar_enable_vehicle_cinematic", {{0, Act::Give, "inventory/keys/dunebuster"}, {0, Act::Fire, "target_assign_vehicle_buggy"}, {0, Act::Fire, "target_relay_opendurargaragedoors"},
                                                {0, Act::Fire, "target_show_clipboard_dan"}, {0, Act::Fire, "target_remove_monocle_dan"}, {0, Act::Fire, "target_teleport_claudius_neargate"}});

    // ---- The dam.
    w.registerScript("damdoor", make<DamDoorLogic>());
    w.registerScript("tankonspline", make<TankLogic>());
    w.registerScript("tankspline_switch", make<TankSwitchLogic>());
    w.registerScript("rotatingSwitch", make<TapLogic>());
    w.registerScript("shakebox", make<ShakeLogic>(Vec3{0.6f, 0.4f, 0.4f}));
    w.registerScript("fourth_floor_engine_shake", make<ShakeLogic>(Vec3{0.2f, 0.1f, 0.1f}));
    sequence("kickdooropen", {{0, Act::Open, "door_industrial_44"}});
    sequence("swingDoor_open", {{0, Act::Turn, "swing_door_anchor", "", 0.25f, 0, -100, 0, 0.25f}});
    sequence("fire_spray_hose_sequence", {{0, Act::Fire, "speaker_firespray_engine"}, {0, Act::Fire, "speaker_firespray_sequence"}, {5, Act::Fire, "speaker_distributor_flames"}});

    // ---- The hideout and the town.
    w.registerScript("wolf_secret_door", make<SecretDoorLogic>());
    w.registerScript("wolf_door", make<WolfDoorLogic>());
    sequence("first_look_at_wellspring", {{0, Act::Fire, "func_camera_cinematic_intro"}, {0.16f, Act::Fire, "speaker_banjo"}});
}

}  // namespace rage::game
