// The machinery of Subway Town: the lift of the resistance's garage with its three switches, two doors, the black
// picture on arrival, and guards of the Authority who do not want to be bothered.
#include <cmath>

#include "engine/game/world/entities.h"
#include "engine/game/world/entities_common2.h"

namespace rage::game {
namespace {

using Type = Event::Type;

const char* const kTown = "subway_town";
const char* const kGuest = "jobs/wasteland2/subwaytown/hidden/elevator";
constexpr float kRise = 212, kWide = 70;  // the width is a guess: no more than between the posts at its sides
constexpr float kHalfX = 101, kHalfY = 82, kBeside = 20;  // of the frame that comes up around the platform; on from its way out
constexpr float kCageLong = 116, kCageWide = 98;  // from the middle of the shaft to where somebody stands clear of the cage
constexpr float kHall = 600, kCeiling = 130;  // how far the hall reaches around the lift, and how high above its floor one stands on its ceiling
constexpr double kSettle = 1.5 / kTicksPerSecond;  // after which a mover has arrived

Entity* named(World& world, const Entity& self, const char* field) { return world.find(self.fields.text(std::string("scriptObject.") + field)); }
void sound(World& world, const Entity* at, const char* what) {
    if (at) world.emit(Type::DoorSound, at->id, world.player(), std::string("maps/subwaytown/machinery/lift/") + what);
}
void slide(World& world, Entity* e, Vec3 by, float seconds, float accelerate, float decelerate) {
    if (MoverLogic* m = moverOf(e)) m->setTimes(seconds, accelerate, decelerate), m->moveTo(world, *e, e->origin + by);
}

// garage_lift: two plates in the floor above make way, and the platform comes up; or it goes down and they close.
// Signals: "shove towards" of the player: he is to be pushed to where `other` is; see play/ride_part.cpp.
class LiftLogic : public EntityLogic {
public:
    enum Place : int8_t { Down = -1, Moving = 0, Up = 1 };
    void spawn(World& world, Entity& self) override {
        // The platform may not be there yet, so from what the map says about it.
        const std::string name = self.fields.text("scriptObject.elevator");
        const Entity* platform = nullptr;
        for (const Entity& e : world.entities())
            if (!name.empty() && e.name == name) platform = &e;
        if (!platform) return;
        const Vec3 low = platform->fields.vector("spawnPosition"), high = low + Vec3{0, 0, kRise};
        const size_t before = world.passages().size();
        for (const Entity& e : world.entities())
            if (sameName(e.fields.text("scriptObject.type"), "garage_switch") && sameName(e.fields.text("scriptObject.daLift"), self.name)) world.passages().push_back({low, high, kWide, e.id, false, platform->id});
        if (world.passages().size() == before) world.passages().push_back({low, high, kWide});
    }
    Place place() const { return Place(place_); }
    bool ready() const { return ready_; }  // no switch is busy
    // The player stands above the shaft. The cage has a roof: it would take him along, up to the ceiling of the hall.
    static bool above(World& world, const Entity& self) {
        const Entity *lift = named(world, self, "elevator"), *player = world.get(world.player());
        if (!lift || !player) return false;
        const Vec3 d = player->origin - lift->origin;
        return std::fabs(d.x) < kCageLong && std::fabs(d.y) < kCageWide && d.z > kRise / 2;
    }

    // Earlier versions carried him up there, and saved it: onto the ceiling that nobody sees and nobody comes down from.
    void resumed(World& world, Entity& self) override {
        const Entity *lift = named(world, self, "elevator"), *player = world.get(world.player());
        if (!lift || !player) return;
        const Vec3 d = player->origin - (lift->fields.vector("spawnPosition") + Vec3{0, 0, kRise});
        if (std::hypot(d.x, d.y) < kHall && d.z > kCeiling && d.z < kCeiling + 60) world.afterScript(self, 0, kFetch, kNoEntity);
    }

    void take(bool ready) { ready_ = ready; }
    void go(World& world, Entity& self) {
        if (place_ == Moving) return;
        if (Entity* c = named(world, self, "pClip")) world.setHidden(c->id, false);
        if (place_ == Down) {
            stepAside(world, self);
            begin(world, self, kDrop);
        } else {
            sound(world, named(world, self, "elevator"), "4s_lift_01");
            slide(world, named(world, self, "elevator"), {0, 0, -kRise}, 4, 2, 2);
            world.afterScript(self, 4 + kSettle, kClose, kNoEntity);
        }
        place_ = Moving;
    }

private:
    // The platform brings a tall frame along. Whoever stands above it would be taken up onto its roof, and stay there.
    // So to where one gets off: beside it he may be shut in between frame and wall.
    static void stepAside(World& world, const Entity& self) {
        const Entity *lift = named(world, self, "elevator"), *off = world.find("lift_trigger_upper");
        const Entity* p = world.get(world.player());
        if (!lift || !off || !p) return;
        const Vec3 d = p->origin - lift->origin, to{off->origin.x - lift->origin.x, off->origin.y - lift->origin.y, 0};
        if (length(to) < 1 || std::fabs(d.x) > kHalfX || std::fabs(d.y) > kHalfY || d.z < kRise / 2 || d.z > kRise + 100) return;
        const Vec3 at = lift->origin + to * ((length(to) + kBeside) / length(to));
        world.setTransform(p->id, {at.x, at.y, p->origin.z}, p->axis);
        world.emit(Type::Teleported, p->id, self.id);
    }

    enum Step { kDrop, kPart, kLift, kArrived, kClose, kFill, kClosed, kFetch };

    void begin(World& world, Entity& self, Step s) { timer(world, self, s, kNoEntity); }
    void timer(World& world, Entity& self, int step, EntityId) override {
        Entity *a = named(world, self, "floorPlate_1"), *b = named(world, self, "floorPlate_2"), *lift = named(world, self, "elevator");
        const auto then = [&](double seconds, Step next) { world.afterScript(self, seconds + kSettle, next, kNoEntity); };
        const auto aside = [&](const Entity* e, float by) { return e ? e->axis.toWorld({by, 0, 0}) : Vec3{}; };
        switch (step) {
        case kDrop:
            sound(world, b, "updown_0p25_01");
            for (Entity* e : {a, b}) slide(world, e, {0, 0, -4}, 0.25f, 0.25f, 0);
            then(0.25, kPart);
            break;
        case kPart:
            sound(world, a, "inout_0p75_01");
            slide(world, a, aside(a, 96), 0.75f, 0.5f, 0.25f), slide(world, b, aside(b, -96), 0.75f, 0.5f, 0.25f);
            if (place_ != Up) then(0.75, kLift);
            break;
        case kLift:
            if (above(world, self)) {
                // Out by the open side, or down onto the platform.
                if (Entity* c = named(world, self, "pClip")) world.setHidden(c->id, true);
                const Entity* const gate = named(world, self, "pTrigger");
                if (const Entity* to = gate && shoves_++ % 4 < 2 ? gate : lift) world.emit(Type::Signal, world.player(), to->id, "shove towards");
                return world.afterScript(self, 0.5, kLift, kNoEntity);
            }
            if (Entity* c = named(world, self, "pClip")) world.setHidden(c->id, false);
            sound(world, lift, "5s_lift_01");
            slide(world, lift, {0, 0, kRise}, 5, 2, 2);
            then(5, kArrived);
            break;
        case kArrived:
            free(world, self);
            place_ = Up;
            break;
        case kClose:
            sound(world, a, "inout_0p75_01");
            slide(world, a, aside(a, -96), 0.75f, 0.5f, 0.25f), slide(world, b, aside(b, 96), 0.75f, 0.5f, 0.25f);
            then(0.75, kFill);
            break;
        case kFill:
            sound(world, b, "updown_0p25_01");
            for (Entity* e : {a, b}) slide(world, e, {0, 0, 4}, 0.25f, 0.15f, 0.1f);
            then(0.25, kClosed);
            break;
        case kClosed:
            free(world, self);
            if (Entity* t = named(world, self, "pTrigger")) t->activatable = true;
            place_ = Down;
            break;
        case kFetch: {
            const Entity* start = nullptr;  // where one gets out of the vehicle
            for (const Entity& e : world.entities())
                if (lift && e.className == "idPlayerStart" && (!start || length(e.origin - lift->origin) < length(start->origin - lift->origin))) start = &e;
            if (!start || world.player() == kNoEntity) break;
            const EntityId from = start->id;
            world.setTransform(world.player(), start->origin, start->axis);
            world.emit(Type::Teleported, world.player(), from);
            break;
        }
        default: break;
        }
    }
    void free(World& world, const Entity& self) {
        if (Entity* c = named(world, self, "pClip")) world.setHidden(c->id, true);
    }
    // For whoever arrives in his vehicle: it is up already.
    void activate(World& world, Entity& self, EntityId) override {
        if (place_ != Down) return;
        place_ = Up;
        if (Entity* lift = named(world, self, "elevator")) world.setTransform(lift->id, lift->origin + Vec3{0, 0, kRise}, lift->axis);
        begin(world, self, kDrop);
    }
    void state(StateIo& io) override {
        io.io(place_), io.io(ready_);
        if (io.reading() && (place_ < Down || place_ > Up)) io.fail();
    }
    int place_ = Down;
    int shoves_ = 0;
    bool ready_ = true;
};

LiftLogic* liftOf(Entity* e) { return e && e->active ? dynamic_cast<LiftLogic*>(e->script.get()) : nullptr; }

// Whether somebody stands on the lift, as far as its triggers know. The switches ask.
struct Aboard {
    static bool is(World& world) {
        const Entity* e = world.find("on_lift_trigger");
        return e && !e->activatable;
    }
};

// onLiftTrigger, liftTrigger_lower, liftTrigger_upper: one gets on, off below, and off above, which sends it down again.
class LiftTriggerLogic : public EntityLogic {
public:
    enum Where { On, Below, Above };
    explicit LiftTriggerLogic(Where where) : where_(where) {}

private:
    void called(World& world, Entity&, EntityId) override {
        const auto arm = [&](const char* name, bool on) {
            if (Entity* e = world.find(name)) e->activatable = on;
        };
        arm("on_lift_trigger", where_ != On);
        if (where_ == On) arm("lift_trigger_lower", true), arm("lift_trigger_upper", true);
        else arm(where_ == Below ? "lift_trigger_lower" : "lift_trigger_upper", false);
        if (where_ == Above) world.activateByName("garage_switch_up", world.player());
    }
    Where where_;
};

// garage_switch: turns, sends the lift on its way and turns back when it is there.
class LiftSwitchLogic : public EntityLogic {
    const char* prompt(World& world, const Entity& self) override {
        const LiftLogic* lift = liftOf(named(world, self, "daLift"));
        if (busy_ || !lift || !lift->ready() || lift->place() == LiftLogic::Moving || world.jobs().state(kGuest) != JobState::Completed) return nullptr;
        const int only = int(self.fields.number("scriptObject.myUpDownState"));
        return only == 0 || only == -int(lift->place()) ? "Use the elevator" : nullptr;
    }
    void use(World& world, Entity& self, EntityId by) override {
        if (prompt(world, self)) activate(world, self, by);
    }
    void activate(World& world, Entity& self, EntityId) override {
        LiftLogic* lift = liftOf(named(world, self, "daLift"));
        if (busy_ || !lift || !lift->ready() || lift->place() == LiftLogic::Moving) return;
        busy_ = true;
        lift->take(false);
        if (lift->place() == LiftLogic::Down)
            if (Entity* c = named(world, self, "liftUpperClip")) world.setHidden(c->id, false);
        // Nobody on it: then nobody gets off it above either.
        if (!Aboard::is(world))
            if (Entity* t = named(world, self, "liftUpperTrig")) t->activatable = false;
        sound(world, &self, "switch_01");
        turn(world, self, 1);
        world.afterScript(self, 0.25 + kSettle, kPulled, kNoEntity);
    }
    enum Step { kPulled, kWait, kBack };
    void timer(World& world, Entity& self, int step, EntityId) override {
        Entity* e = named(world, self, "daLift");
        LiftLogic* lift = liftOf(e);
        if (step == kPulled && lift) lift->go(world, *e);
        if (step != kBack && lift && lift->place() == LiftLogic::Moving) return world.afterScript(self, 0.1, kWait, kNoEntity);
        if (step != kBack) {
            turn(world, self, -1);
            return world.afterScript(self, 0.25 + kSettle, kBack, kNoEntity);
        }
        busy_ = false;
        if (lift) lift->take(true);
    }
    static void turn(World& world, Entity& self, float way) {
        MoverLogic* m = moverOf(&self);
        if (!m) return;
        m->setTimes(0.25f, 0.25f, 0);
        if (lowerName(self.name) == "garage_switch_main") m->rotateBy(world, self, 90 * way, 0, 0);
        else m->rotateBy(world, self, 0, 0, 180 * way);
    }
    void state(StateIo& io) override { io.io(busy_); }
    bool busy_ = false;
};

void swing(World& world, const char* hinge, float yaw) {
    Entity* e = world.find(hinge);
    if (MoverLogic* m = moverOf(e)) m->setTimes(0.25f, 0.25f, 0), m->rotateBy(world, *e, 0, yaw, 0);
}

// whisperDoor: they do not want to be overheard. It shuts by itself after a while, or when somebody tries it.
class WhisperDoorLogic : public EntityLogic {
    const char* prompt(World&, const Entity&) override { return shut_ ? nullptr : "Open"; }
    void use(World& world, Entity& self, EntityId by) override {
        if (shut_) return;
        world.activateByName("speaker_hallway_whispers", world.player());
        activate(world, self, by);
    }
    void activate(World& world, Entity&, EntityId) override {
        if (shut_) return;
        shut_ = true;
        swing(world, "whisper_door_anchor", -30);
        world.activateByName("speaker_hallway_whispers_door_shut", world.player());
    }
    void state(StateIo& io) override { io.io(shut_); }
    bool shut_ = false;
};

class KickLogic : public EntityLogic {
    void called(World& world, Entity&, EntityId) override { swing(world, "whisper_door_kick_anchor", -100); }
};

// resistanceOpen: the armoured door, which is a model with its own animation.
class HideoutDoorLogic : public EntityLogic {
    void called(World& world, Entity&, EntityId) override {
        Entity* e = world.find("door_resistancedoor_1");
        if (DoorLogic* d = doorOf(e)) d->setLocked(world, *e, false), d->open(world, *e, world.player());
        else if (e) world.activate(e->id, world.player());
    }
};

// fadePlayerIntro
class IntroFadeLogic : public EntityLogic {
    void called(World& world, Entity& self, EntityId) override {
        world.afterScript(self, 0.25, 1, kNoEntity);
        world.afterScript(self, 1.25, 0, kNoEntity);
    }
    void timer(World& world, Entity& self, int black, EntityId) override { world.emit(Type::Signal, self.id, kNoEntity, "fade", black ? "0" : "1", float(black)); }
};

// enforcerObject: a guard who warns whoever comes near, and more so whoever comes nearer. That he turns to him is done
// for all settlers. A push has no effect but the line.
class GuardLogic : public EntityLogic {
    static constexpr float kPush = 50, kWarn = 250, kNotice = 500, kForget = 700;

    void tick(World& world, Entity& self) override {
        const Entity* p = world.get(world.player());
        if (!p || !self.present() || (self.actor && self.actor->dead) || (world.tick() + uint64_t(self.id)) % 6 != 0) return;
        const float d = length(p->origin - self.origin);
        const Entity* can = self.targets.size() == 2 ? world.find(self.targets[1]) : nullptr;
        if (asked_ == 1 && !can) asked_ = 2, say(world, self, "ai/authority/good_boy_01");
        if (d > kForget) {
            state_ = 0;
            if (asked_ == 1) asked_ = 0;
        } else if (state_ == 0) {
            if (d < kNotice) state_ = 1;
        } else if (state_ == 1) {
            if (d >= kWarn) return;
            state_ = 2;
            if (can && asked_ == 0) asked_ = 1, say(world, self, "ai/authority/pickup_can_01");
            else if (world.seconds() >= quiet_) say(world, self, "wasteland2/subwaytown/enforcer_01/approach_04");
        } else if (state_ == 2) {
            if (d < kPush) state_ = 3, say(world, self, "wasteland2/subwaytown/enforcer_01/dialog_03");
            else if (d > kNotice) state_ = 1;
        } else if (d > kPush + 20) {
            state_ = 2;
        }
    }
    // Guess: at least a few seconds between two lines.
    void say(World& world, const Entity& self, const char* line) {
        quiet_ = world.seconds() + 4;
        world.emit(Type::Signal, self.id, self.id, "voice", line);
    }
    void state(StateIo& io) override {
        io.io(state_), io.io(asked_);
        if (io.reading() && (state_ < 0 || state_ > 3 || asked_ < 0 || asked_ > 2)) io.fail();
    }
    int state_ = 0, asked_ = 0;  // for the can: 1 he wants it picked up, 2 done
    double quiet_ = 0;
};

template <class T, class... Args>
World::Factory make(Args... args) {
    return [=] { return std::make_unique<T>(args...); };
}

}  // namespace

void registerSubwayTownClasses(World& w) {
    w.registerScript("garage_lift", make<LiftLogic>(), kTown);
    w.registerScript("garage_switch", make<LiftSwitchLogic>(), kTown);
    w.registerScript("onLiftTrigger", make<LiftTriggerLogic>(LiftTriggerLogic::On), kTown);
    w.registerScript("liftTrigger_lower", make<LiftTriggerLogic>(LiftTriggerLogic::Below), kTown);
    w.registerScript("liftTrigger_upper", make<LiftTriggerLogic>(LiftTriggerLogic::Above), kTown);
    w.registerScript("whisperDoor", make<WhisperDoorLogic>(), kTown);
    w.registerScript("whisperDoor_kick", make<KickLogic>(), kTown);
    w.registerScript("resistanceOpen", make<HideoutDoorLogic>(), kTown);
    w.registerScript("fadePlayerIntro", make<IntroFadeLogic>(), kTown);
    w.registerScript("enforcerObject", make<GuardLogic>(), kTown);
}

}  // namespace rage::game
