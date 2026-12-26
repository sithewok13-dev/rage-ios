// Script objects and functions of Dead City, as in entities_script.cpp: the names of entities are those that the
// scripts of its two levels name themselves. What the giant does is in play/huge_mutant.cpp.
#include <iterator>
#include <utility>

#include "engine/game/world/entities.h"
#include "engine/game/world/entities_spawn.h"
#include "engine/game/world/script_acts.h"

namespace rage::game {
namespace {

using Type = Event::Type;

constexpr double kSettle = 1.5 / kTicksPerSecond;  // after which a mover has arrived
constexpr const char* kPunch = "object_event/impacts/body_wood/punch_01";
constexpr const char* kLever = "object_event/switches/switch_03";
constexpr const char* kSlide2 = "doors/sliding/slide_2s_02";

Entity* named(World& world, const Entity& self, const std::string& member) { return world.find(self.fields.text("scriptObject." + member)); }
void show(World& world, const Entity& self, const std::string& member, bool on) {
    if (const Entity* e = named(world, self, member)) world.setHidden(e->id, !on);
}
void turnLever(World& world, const Entity& self, const char* member, float seconds, float pitch) {
    Entity* e = named(world, self, member);
    if (!e) return;
    if (MoverLogic* m = moverOf(e)) m->setTimes(seconds, seconds, 0), m->rotateBy(world, *e, pitch, 0, 0);
    world.emit(Type::DoorSound, e->id, world.player(), kLever);
}

// Boards and gates that somebody kicks down: a list of acts, once.
class KickedLogic : public SequenceLogic {
public:
    using SequenceLogic::SequenceLogic;
    void activate(World& world, Entity& self, EntityId) override {
        if (!std::exchange(done_, true)) play(world, self);
    }
    void state(StateIo& io) override { io.io(done_); }

private:
    bool done_ = false;
};

// window_boards: they jump under each blow.
class BoardsLogic : public EntityLogic {
    void spawn(World&, Entity& self) override { rest_ = self.origin; }
    void activate(World& world, Entity& self, EntityId) override {
        MoverLogic* m = moverOf(&self);
        if (busy_ || !m) return;
        busy_ = true;
        world.emit(Type::DoorSound, self.id, world.player(), kPunch);
        m->setTimes(0.05f, 0.05f, 0);
        m->moveTo(world, self, rest_ + self.axis.x);
        world.afterScript(self, 0.05 + kSettle, 0, kNoEntity);
    }
    void timer(World& world, Entity& self, int back, EntityId) override {
        if (back) return busy_ = false, void();
        if (MoverLogic* m = moverOf(&self)) m->moveTo(world, self, rest_);
        world.afterScript(self, 0.05 + kSettle, 1, kNoEntity);
    }
    void state(StateIo& io) override { io.io(busy_); }
    Vec3 rest_;
    bool busy_ = false;
};

// Twelve lamps that go from red to green, one every two seconds, while something starts up again.
class BreakerLogic : public EntityLogic {
public:
    // `lever`, `next`: members of the script object. `next` may also be the name of an entity.
    BreakerLogic(const char* lever, const char* begins, const char* next) : lever_(lever), begins_(begins), next_(next) {}
    void spawn(World&, Entity& self) override { ready_ = self.fields.boolean("scriptObject.enabled"); }
    const char* prompt(World&, const Entity&) override { return ready_ ? "Switch on the power" : nullptr; }
    void use(World& world, Entity& self, EntityId) override {
        if (!ready_) return;
        ready_ = false;
        turnLever(world, self, lever_, 0.25f, -90);
        world.afterScript(self, 0.25 + kSettle, 0, kNoEntity);
    }
    void state(StateIo& io) override { io.io(ready_); }

protected:
    static constexpr int kLamps = 6, kReady = 100;
    void timer(World& world, Entity& self, int n, EntityId) override {
        if (n == kReady) return ready_ = true, void();
        if (n == 0) {
            world.activateByName(begins_, world.player());
            if (const Entity* e = named(world, self, lever_)) world.emit(Type::DoorSound, e->id, world.player(), "weapon/grenades/emp_powerup");
        }
        if (n < kLamps) show(world, self, "green_light" + std::to_string(n + 1), true);
        else show(world, self, "red_light" + std::to_string(n - kLamps + 1), false);
        if (n + 1 < 2 * kLamps) return world.afterScript(self, 2, n + 1, kNoEntity);
        const std::string member = self.fields.text(std::string("scriptObject.") + next_);
        world.activateByName(member.empty() ? next_ : member, world.player());
    }
    const char *lever_, *begins_, *next_;
    bool ready_ = false;
};

// convenience_store_electrical_switch: dead until the generator breaks down.
class GeneratorLogic : public BreakerLogic {
public:
    GeneratorLogic() : BreakerLogic("electrical_switch", "market_mutants_enable_relay_1", "gate_switch") {}
    void activate(World& world, Entity& self, EntityId) override {
        turnLever(world, self, lever_, 0.1f, 90);
        for (int i = 1; i <= kLamps; ++i) show(world, self, "green_light" + std::to_string(i), false), show(world, self, "red_light" + std::to_string(i), true);
        world.afterScript(self, 0.1 + kSettle, kReady, kNoEntity);
    }
};

// convenience_store_gate_switch: the first time the gate gives way a little, and the power goes. Once that is back the
// switch opens it. `gate_swtich` is how the script spells it.
class StoreGateLogic : public EntityLogic {
    enum : int { kPulled, kPower, kBlink, kLit };
    enum class State : uint8_t { Open, Closed, Broken };
    void spawn(World&, Entity& self) override {
        first_ = self.fields.boolean("scriptObject.first_use", true);
        state_ = State(uint8_t(clampf(float(self.fields.number("scriptObject.switch_state", 1)), 0, 2)));
    }
    const char* prompt(World&, const Entity&) override { return state_ == State::Closed && !busy_ ? "Open the gate" : nullptr; }
    void use(World& world, Entity& self, EntityId) override {
        if (state_ != State::Closed || busy_) return;
        busy_ = true;
        turnLever(world, self, "gate_swtich", 0.25f, 90);
        world.afterScript(self, 0.25 + kSettle, kPulled, kNoEntity);
    }
    void activate(World& world, Entity& self, EntityId) override {
        state_ = State::Closed, first_ = false;
        show(world, self, "red_light", true);
    }
    void slide(World& world, const Entity& self, float seconds, float by, const char* sound) {
        Entity* e = named(world, self, "door");
        if (!e) return;
        if (MoverLogic* m = moverOf(e)) m->setTimes(seconds, 1, 0), m->moveTo(world, *e, e->origin + e->axis.x * by);
        world.emit(Type::DoorSound, e->id, world.player(), sound);
    }
    void timer(World& world, Entity& self, int what, EntityId) override {
        switch (what) {
        case kPulled:
            show(world, self, "green_light", true), show(world, self, "red_light", false);
            busy_ = false;
            if (!first_) {
                state_ = State::Open;
                return slide(world, self, 3, 80, "doors/sliding/slide_3s_02");
            }
            state_ = State::Broken;
            slide(world, self, 2, 16, "doors/securitygate/2p0s_01");
            return world.afterScript(self, 2 + kSettle, kPower, kNoEntity);
        case kPower:
            if (state_ != State::Broken) return;
            if (const Entity* e = named(world, self, "generator")) world.activate(e->id, world.player());
            world.emit(Type::DoorSound, self.id, world.player(), "weapon/grenades/emp_shutdown");
            show(world, self, "green_light", false);
            turnLever(world, self, "gate_swtich", 0.125f, -90);
            [[fallthrough]];
        case kBlink:
            if (state_ != State::Broken) return;
            show(world, self, "red_light", false);
            if (const Entity* e = named(world, self, "red_light")) world.emit(Type::DoorSound, e->id, world.player(), "weapon/grenades/tick");
            return world.afterScript(self, 0.5, kLit, kNoEntity);
        case kLit:
            show(world, self, "red_light", true);
            if (state_ == State::Broken) world.afterScript(self, 0.5, kBlink, kNoEntity);
            return;
        default: return;
        }
    }
    void state(StateIo& io) override {
        io.io(first_), io.io(busy_);
        uint8_t s = uint8_t(state_);
        io.io(s);
        if (s > 2) return io.fail();
        state_ = State(s);
    }
    State state_ = State::Closed;
    bool first_ = true, busy_ = false;
};

// mall_gate_switch: blinks until there is power, then lets the great gate go.
class MallGateLogic : public EntityLogic {
    enum : int { kLit, kDark, kPulled, kGate };
    void spawn(World&, Entity& self) override { ready_ = self.fields.boolean("scriptObject.enabled"); }
    void start(World& world, Entity& self) override { world.afterScript(self, 0.5, kDark, kNoEntity); }
    void activate(World& world, Entity& self, EntityId) override {
        if (used_) return;
        ready_ = true;
        show(world, self, "red_light1", true);
    }
    const char* prompt(World&, const Entity&) override { return ready_ ? "Open the gate" : nullptr; }
    void use(World& world, Entity& self, EntityId) override {
        if (!ready_) return;
        ready_ = false, used_ = true;
        world.activateByName("mall_gate_switch_activated", world.player());
        turnLever(world, self, "switch", 0.25f, 90);
        world.afterScript(self, 0.25 + kSettle, kPulled, kNoEntity);
    }
    void timer(World& world, Entity& self, int what, EntityId) override {
        if (what == kPulled) {
            show(world, self, "red_light1", false), show(world, self, "green_light1", true);
            return world.afterScript(self, 2, kGate, kNoEntity);
        }
        if (what == kGate) return world.activateByName("accordian_gate", world.player());
        if (ready_ || used_) return;
        show(world, self, "red_light1", what == kLit);
        world.afterScript(self, 0.5, what == kLit ? kDark : kLit, kNoEntity);
    }
    void state(StateIo& io) override { io.io(ready_), io.io(used_); }
    bool ready_ = false, used_ = false;
};

// accordian_gate: two gates of fifteen slats each. Every slat goes to where its double lies folded up, and leans over.
class FoldingGateLogic : public EntityLogic {
    struct Slat {
        int mover, place, lean;
    };
    static constexpr float kSeconds = 30;
    static constexpr Slat kSlats[] = {{90, 365, -1}, {89, 370, -1}, {88, 369, -1}, {94, 375, -1}, {95, 377, -1}, {82, 374, -1}, {87, 378, -1}, {91, 366, 1}, {92, 373, 1}, {86, 372, 1},
                                      {83, 376, 1},  {85, 371, 1},  {93, 367, 1},  {84, 368, 1},  {96, 379, 0},  {48, 100, -1}, {50, 89, -1},  {51, 88, -1},  {49, 95, -1},  {47, 97, -1},
                                      {46, 93, -1},  {53, 94, -1},  {45, 85, 1},   {44, 92, 1},   {43, 91, 1},   {42, 96, 1},   {41, 90, 1},   {40, 86, 1},   {39, 87, 1},   {52, 98, 0}};
    void called(World& world, Entity& self, EntityId) override {
        for (const Slat& s : kSlats) {
            Entity* e = world.find("func_mover_" + std::to_string(s.mover));
            MoverLogic* m = moverOf(e);
            if (!m) continue;
            m->setTimes(kSeconds, 0, 0);
            // Its double may be in a layer that is off, but it stands there all the same.
            const std::string place = "func_dynamic_" + std::to_string(s.place);
            for (const Entity& to : world.entities())
                if (sameName(to.name, place)) m->moveTo(world, *e, to.origin);
            if (s.lean) m->rotateBy(world, *e, 30.f * float(s.lean), 0, 0);  // they stand up
        }
        tell(world, "doors/securitygate/wellgate_start");
        world.afterScript(self, kSeconds + kSettle, 0, kNoEntity);
    }
    void timer(World& world, Entity&, int, EntityId) override { tell(world, "doors/securitygate/wellgate_stop"); }
    static void tell(World& world, const char* sound) {
        for (const char* n : {"func_mover_38", "func_mover_52"})
            if (const Entity* e = world.find(n)) world.emit(Type::DoorSound, e->id, world.player(), sound);
    }
};

// mri_door_1: a heavy door that goes to and fro, but always finishes the way it is on.
class MriDoorLogic : public EntityLogic {
    void spawn(World&, Entity& self) override { open_ = wanted_ = self.fields.boolean("scriptObject.current_state"); }
    void activate(World& world, Entity& self, EntityId) override {
        wanted_ = !wanted_;
        show(world, self, "red_light", !wanted_), show(world, self, "green_light", wanted_);
        go(world, self);
    }
    void timer(World& world, Entity& self, int, EntityId) override { busy_ = false, go(world, self); }
    void go(World& world, Entity& self) {
        MoverLogic* m = moverOf(&self);
        if (busy_ || open_ == wanted_ || !m) return;
        busy_ = true, open_ = wanted_;
        m->setTimes(2, 0, 0);
        m->moveTo(world, self, {-2656, open_ ? 631.38f : 702.63f, 3208});
        world.emit(Type::DoorSound, self.id, world.player(), kSlide2);
        world.afterScript(self, 2 + kSettle, 0, kNoEntity);
    }
    void state(StateIo& io) override { io.io(open_), io.io(wanted_), io.io(busy_); }
    bool open_ = false, wanted_ = false, busy_ = false;
};

// hospital_exterior_door: a leaf that slides its own width aside and back.
class SlidingLeafLogic : public EntityLogic {
    void spawn(World&, Entity& self) override { closed_ = self.fields.boolean("scriptObject.state"), rest_ = self.origin; }
    void activate(World& world, Entity& self, EntityId) override {
        MoverLogic* m = moverOf(&self);
        if (!m) return;
        const bool away = closed_ == self.fields.boolean("scriptObject.state");
        const Vec3 aside = self.axis.y * (closed_ ? -64.f : 64.f);
        closed_ = !closed_;
        m->setTimes(1, 0.05f, 0);
        m->moveTo(world, self, away ? rest_ + aside : rest_);
        world.emit(Type::DoorSound, self.id, world.player(), kSlide2);
    }
    void state(StateIo& io) override { io.io(closed_); }
    Vec3 rest_;
    bool closed_ = true;
};

// toggle_trigger: two triggers that take turns, one on either side of a door.
class TurnsLogic : public EntityLogic {
    void start(World&, Entity& self) override {
        if (!self.fields.boolean("scriptObject.enabled")) self.activatable = false;
    }
    void touch(World& world, Entity& self, EntityId who) override {
        if (who == world.player()) activate(world, self, who);
    }
    void activate(World& world, Entity& self, EntityId) override {
        self.activatable = false;
        if (Entity* other = named(world, self, "target")) other->activatable = true;
    }
};

// trigger_last_spawned: whatever it brings in is set off the next time, to fall apart.
class SetOffLastLogic : public EntityLogic {
    void spawn(World&, Entity& self) override { again_ = self.fields.number("scriptObject.counter") > 0; }
    void activate(World& world, Entity& self, EntityId activator) override {
        if (const EntityId last = lastSpawned(world, self.id); again_ && last != kNoEntity) world.activate(last, activator);
        again_ = true;
    }
    void state(StateIo& io) override { io.io(again_); }
    bool again_ = false;
};

// hospital_room_light_flicker: four rounds of sparks, then dark.
class FlickerLogic : public EntityLogic {
    static constexpr float kFor[] = {0.1f, 0.2f, 0.05f, 0.1f, 0.12f, 0.07f, 0.1f, 0.1f};  // dark, lit, dark ...
    static constexpr int kSteps = int(std::size(kFor));
    void activate(World& world, Entity& self, EntityId) override {
        world.setHidden(self.id, true);
        world.afterScript(self, 1, 0, kNoEntity);
    }
    void timer(World& world, Entity& self, int n, EntityId) override {
        const bool lit = n % 2 == 1 && n < 4 * kSteps;
        world.setHidden(self.id, !lit);
        if (lit) world.emit(Type::DoorSound, self.id, world.player(), "object_event/electrical/sparks/s1");
        if (n < 4 * kSteps) world.afterScript(self, kFor[n % kSteps], n + 1, kNoEntity);
    }
};

// rocket_dispenser: the machine in the hotel. Who takes the launcher off it gets rockets with it, and as long as the
// fight lasts it makes more whenever he has none left.
class DispenserLogic : public EntityLogic {
    enum : int { kClosed, kLow, kWhirr, kMade = kWhirr + 7, kReady };
    static constexpr const char* kRockets = "ammo/regimerocketlauncher/standard";
    void start(World& world, Entity& self) override {
        if (!underWay(world, "jobs/wasteland1/wellspring/upgradedefib") && !world.layerOn("lay/job/dc/upgrade_defib")) return;
        cover(world, self, true);
        world.setHidden(self.id, true);
        ready_ = true;
    }
    const char* prompt(World&, const Entity&) override { return ready_ ? "Take the rockets" : nullptr; }
    void use(World& world, Entity& self, EntityId) override {
        if (!ready_) return;
        give(world, self);
        if (on_) cover(world, self, false), world.afterScript(self, 2 + kSettle, kLow, kNoEntity);
    }
    void activate(World& world, Entity& self, EntityId) override {
        if (first_) {
            first_ = false, on_ = true;
            world.setHidden(self.id, false);
            world.activateTargets(self, world.player());
            give(world, self);
            cover(world, self, false);
            world.afterScript(self, 2 + kSettle, kWhirr, kNoEntity);
            return;
        }
        on_ = ready_ = false;
        for (const char* lamp : {"cover1_light", "cover2_light", "lights"}) show(world, self, lamp, false);
        show(world, self, "gui", false);
    }
    void give(World& world, Entity& self) {
        ready_ = false;
        show(world, self, "rocket", false);
        world.emit(Type::DoorSound, self.id, world.player(), "items/pickups/rockets");
        world.emit(Type::ItemGiven, self.id, world.player(), kRockets, {}, 4);
    }
    void timer(World& world, Entity& self, int n, EntityId) override {
        if (!on_) return;
        if (n == kLow) return world.afterScript(self, world.playerQuery().itemCount(kRockets) > 0 ? 2 : 0.1, world.playerQuery().itemCount(kRockets) > 0 ? kLow : kWhirr, kNoEntity);
        if (n >= kWhirr && n < kMade) {
            static constexpr const char* kNoises[] = {"machinery/movement/1s/mech_06", "machinery/movement/1s/mech_06a", "machinery/movement/1s/mech_07a"};
            if (n < kWhirr + 6) world.emit(Type::DoorSound, self.id, world.player(), kNoises[(n - kWhirr) % 3]);
            return world.afterScript(self, n < kWhirr + 6 ? 1 : 2, n + 1, kNoEntity);
        }
        if (n == kMade) {
            show(world, self, "rocket", true);
            cover(world, self, true);
            return world.afterScript(self, 2 + kSettle, kReady, kNoEntity);
        }
        if (n != kReady) return;
        ready_ = true;
        world.emit(Type::DoorSound, self.id, world.player(), "object_event/alarms/prison_buzzer_01");
    }
    static void cover(World& world, const Entity& self, bool open) {
        if (Entity* e = named(world, self, "cover1"))
            if (MoverLogic* m = moverOf(e)) m->setTimes(2, 0.5f, 0), m->rotateBy(world, *e, 0, 0, open ? -30.f : 30.f);
        if (Entity* e = named(world, self, "cover2"))
            if (MoverLogic* m = moverOf(e)) m->setTimes(2, 0.5f, 0), m->moveTo(world, *e, e->origin + Vec3{0, 0, open ? -8.f : 8.f});
        world.emit(Type::DoorSound, self.id, world.player(), "doors/sliding/slide_2s_01");
    }
    void state(StateIo& io) override { io.io(first_), io.io(on_), io.io(ready_); }
    bool first_ = true, on_ = false, ready_ = false;
};

// removeEntity, killZ: whoever came in goes away. Never the player: what lies below the level kills him anyway.
class SendAwayLogic : public EntityLogic {
    void called(World& world, Entity&, EntityId who) override {
        const Entity* e = world.get(who);
        if (e && e->actor && e->actor->kind == ActorKind::Ai) world.remove(who);
    }
};

// spawnFleeingMutants: eleven of them, one after the other, from three places in turn.
class FleeingLogic : public EntityLogic {
    static constexpr int kMany = 11;
    void called(World& world, Entity& self, EntityId) override { wait(world, self, 0); }
    void timer(World& world, Entity& self, int n, EntityId) override {
        static constexpr const char* kPlaces[] = {"target_spawn_23", "target_spawn_24", "target_spawn_26"};
        world.activateByName(kPlaces[n % 3], world.player());
        if (n + 1 < kMany) wait(world, self, n + 1);
    }
    static void wait(World& world, const Entity& self, int n) { world.afterScript(self, 1 + int(world.random(0, 2.999f)), n, kNoEntity); }
};

// spawnSewerMutant: not while the player looks down there.
class SewerLogic : public EntityLogic {
    void called(World& world, Entity&, EntityId activator) override {
        const Entity *near = world.find("triggers_trigger_21"), *player = world.get(world.player());
        if (!player) return;
        const Aabb box = player->actor ? Aabb{player->origin + player->actor->box.min, player->origin + player->actor->box.max} : Aabb{player->origin, player->origin};
        if (near && near->clip && near->clip->touches(near->origin, near->axis, box)) return;
        world.activateByName("target_spawn_49", activator);
    }
};

// idTarget_AIEvent: everybody around notices something. The host makes the noise.
class NoiseLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        world.emit(Type::Signal, self.id, world.player(), "noise", {}, clampf(float(self.fields.number("eventRadius", 1024)), 0, 1e5f));
    }
};

// idProp_Breakable: a gas bottle or a barrel. To use() it is to break it; the host does that when it has been hit
// enough, and makes the bang.
class BreakableLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId by) override {
        if (self.fields.boolean("breakFromTrigger")) use(world, self, by);
    }
    void use(World& world, Entity& self, EntityId by) override {
        if (std::exchange(broken_, true)) return;
        world.emit(Type::Signal, self.id, by, "broken", self.fields.boolean("explodes") ? self.fields.text("explodeDamage") : "");
        world.activateTargets(self, by);
        world.setHidden(self.id, true);
        world.after(self, 0.1, 0, by);
    }
    void timer(World& world, Entity& self, int, EntityId) override { world.remove(self.id); }
    void state(StateIo& io) override { io.io(broken_); }
    bool broken_ = false;
};

class NothingLogic : public EntityLogic {};

template <class T, class... Args>
World::Factory make(Args... args) {
    return [=] { return std::make_unique<T>(args...); };
}

// Four floors that lie where they fell; they are lifted and come down one after the other.
Acts collapse() {
    Acts acts;
    for (const char* n : {"func_mover_4", "func_mover_5", "func_mover_6", "func_mover_7"}) {
        acts.push_back({0, Act::Move, n, "", 0.1f, 0, 0, 0, 0, 0, {0, 0, 148}});
        acts.push_back({0.14f, Act::Show, n});
    }
    const auto fall = [&](float at, const char* n, float seconds) { acts.push_back({at, Act::Move, n, "", seconds, 0, 0, 0, 0, 0, {0, 0, -148}}); };
    fall(0.15f, "func_mover_5", 0.3f), fall(0.3f, "func_mover_7", 0.25f), fall(0.4f, "func_mover_6", 0.3f), fall(0.55f, "func_mover_4", 0.25f);
    return acts;
}

// Something hammers against the wall of the room next door until it gives way.
Acts wallBreaks() {
    Acts acts = {{0, Act::Fire, "speaker_131"}};
    const auto blow = [&](float at, const char* now, const char* before, const char* noise) {
        acts.push_back({at, Act::Show, now}), acts.push_back({at, Act::Hide, before});
        for (const char* n : {"target_playerwhiplash_1", noise, "func_emitter_952"}) acts.push_back({at, Act::Fire, n});
    };
    blow(3, "mri_wall_stage1", "mri_wall_clean", "speaker_124");
    blow(6, "mri_wall_stage2", "mri_wall_stage1", "speaker_125");
    blow(11, "mri_wall_broken", "mri_wall_stage2", "speaker_126");
    acts.push_back({11, Act::Hide, "mri_wall_clip"}), acts.push_back({11, Act::Fire, "mri_mutant_spawn"});
    return acts;
}

}  // namespace

void registerDeadCityScripts(World& w) {
    w.registerClass("idTarget_AIEvent", make<NoiseLogic>());
    w.registerClass("idProp_Breakable", make<BreakableLogic>());
    // Known, and nothing comes of them: how the picture shakes, who else is an enemy, and looks.
    for (const char* name : {"idTarget_PlayerWhiplash", "idTarget_ShowTargetHealth", "idTarget_FakeEnemy", "idTarget_SetWorldSpawnAIUsesCoverFalse", "idInfo_Trigger_Facing_Target", "idGuiEntity", "idRegimeTile"})
        w.registerClass(name, make<NothingLogic>());

    // ---- The streets.
    w.registerScript("window_boards", make<BoardsLogic>());
    w.registerScript("streets_gate_1", make<KickedLogic>(Acts{{0, Act::Sound, "", kPunch}, {0, Act::Turn, "", "", 0.6f, 0, 0, -95, 0.25f}}));
    w.registerScript("apartment_gate_1", make<KickedLogic>(Acts{{0, Act::Sound, "", "ambient_events/woodcreak/shortcreak_01"}, {0, Act::Turn, "", "", 1, 0, 0, -70, 0.5f, 0.05f}, {1.03f, Act::Sound, "", kPunch}}));
    w.registerScript("parking_lot_gate_1", make<KickedLogic>(Acts{{0, Act::Sound, "", kPunch}, {0, Act::Turn, "", "", 0.75f, 8, -32.25f, 95, 0.5f, 0.05f}}));
    w.registerScript("convenience_store_electrical_switch", make<GeneratorLogic>());
    w.registerScript("convenience_store_gate_switch", make<StoreGateLogic>());
    w.registerScript("apartment_collapse", make<SequenceLogic>(collapse()));
    w.registerScript("spawnFleeingMutants", make<FleeingLogic>());
    w.registerScript("spawnSewerMutant", make<SewerLogic>());
    w.registerScript("rangedMutantSpawned", make<SequenceLogic>(Acts{{0, Act::Fire, "speaker_flames_1"}, {0, Act::Fire, "speaker_flames_2"}, {0, Act::Fire, "speaker_flames_3"}}));
    for (const char* name : {"removeEntity", "killZ"}) w.registerScript(name, make<SendAwayLogic>());

    // ---- The mall, the highway and the hospital.
    w.registerScript("mall_breaker_switch", make<BreakerLogic>("switch", "mall_power_start", "mall_power_finish"));
    w.registerScript("mall_gate_switch", make<MallGateLogic>());
    w.registerScript("accordian_gate", make<FoldingGateLogic>());
    w.registerScript("mallGate", make<SequenceLogic>(Acts{{0, Act::Hide, "mall_gate_exit"},
                                                          {0, Act::Move, "mall_gate_exit", "", 1, 0, 0, 0, 0, 0, {0, 0, 128}},
                                                          {1.05f, Act::Show, "mall_gate_exit"},
                                                          {1.15f, Act::Hide, "func_dynamic_380"},
                                                          {1.15f, Act::Move, "mall_gate_exit", "", 1, 0, 0, 0, 0.5f, 0.05f, {0, 0, -128}}}));
    w.registerScript("highway_door_kick", make<KickedLogic>(Acts{{0, Act::Sound, "", kPunch}, {0, Act::Turn, "", "", 0.25f, 0, 100, 0, 0.25f}}));
    w.registerScript("rocket_dispenser", make<DispenserLogic>());
    w.registerScript("trigger_last_spawned", make<SetOffLastLogic>());
    w.registerScript("toggle_trigger", make<TurnsLogic>());
    w.registerScript("hospital_exterior_door", make<SlidingLeafLogic>());
    w.registerScript("hospital_room_light_flicker", make<FlickerLogic>());
    w.registerScript("mri_door_1", make<MriDoorLogic>());
    w.registerScript("mri_mutant_seq", make<SequenceLogic>(wallBreaks()));
}

}  // namespace rage::game
