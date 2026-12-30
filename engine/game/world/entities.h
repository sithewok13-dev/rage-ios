// The classes whose state other code needs to reach. The rest are only in entities.cpp.
//
// Defaults: the maps' editor left out every field that had its default value, so a value that is
// written out somewhere is not the default. Defaults that are only guessed say so.
#pragma once
#include "engine/game/world/world.h"

namespace rage::game {

// Activates the targets and calls the script function, as triggers and relays do.
void fire(World& world, const Entity& self, EntityId activator);

// idTrigger. Fires when an actor touches it or when it is activated.
class TriggerLogic : public EntityLogic {
public:
    void spawn(World& world, Entity& self) override;
    // The first activation of a triggerFirst trigger only makes it respond to touch.
    void activate(World& world, Entity& self, EntityId activator) override;
    void touch(World& world, Entity& self, EntityId actor) override;
    void timer(World& world, Entity& self, int, EntityId activator) override { go(world, self, activator), askAgain(world, self); }
    void state(StateIo& io) override { io.io(armed_), io.io(spent_), io.io(next_); }
    void resumed(World& world, Entity& self) override { askAgain(world, self); }  // also for what was saved before that was so
    bool idle() const override { return !armed_ || spent_; }
    bool asleep() const { return !armed_ && !spent_; }  // nothing has woken it yet
    bool awake() const { return armed_ && !spent_; }
    bool passed() const { return spent_ && byPlayer_ && !byAi_; }  // only the player sets it off, and he has
    // Doctor Kvasir has one trigger for each of his visitor's errands, and their scenes are in layers. That it works
    // again only then is a guess.
    // And one that only asks how far the story is may have been crossed too early in the visit before.
    void cameBack(World& world, Entity& self, bool newTargets) override {
        if (newTargets || onlyAsks(world, self)) spent_ = false;
    }

protected:
    // Asked before the trigger counts as used.
    virtual bool allowed(World&, Entity&) { return true; }
    virtual void go(World& world, Entity& self, EntityId activator);
    void tryFire(World& world, Entity& self, EntityId activator);

private:
    // One that only asks how far the story is, and hears no, has done nothing yet: the captain has one for each of his
    // talks right behind the other, and whoever comes for the first goes through both.
    void askAgain(World& world, const Entity& self);
    bool accepts(const World& world, const Entity& who) const;
    static bool onlyAsks(World& world, const Entity& self);

    bool armed_ = true, once_ = true, spent_ = false;
    bool byPlayer_ = true, byAi_ = false, byAnyVehicle_ = false, byPlayerVehicle_ = false;
    std::string byName_;
    double wait_ = 0, delay_ = 0;
    uint64_t next_ = 0;
};

// idMover: moves and turns when told to, by a script or the host. Its own fields hold no path.
class MoverLogic : public EntityLogic {
public:
    void spawn(World& world, Entity& self) override;
    void tick(World& world, Entity& self) override;
    void state(StateIo& io) override;

    // Seconds for the next moves, and the parts of them spent speeding up and slowing down.
    void setTimes(float move, float accelerate, float decelerate);
    void moveTo(World& world, Entity& self, Vec3 position);
    // Degrees about the world's axes: pitch y, yaw z, roll x.
    void rotateBy(World& world, Entity& self, float pitch, float yaw, float roll);
    void stop(World& world, Entity& self);  // stays where it is; no MoveDone
    bool moving() const { return moveTicks_ > 0 || turnTicks_ > 0; }
    enum class Phase : uint8_t { Still, SpeedingUp, Steady, SlowingDown };
    Phase phase(const World& world) const;

private:
    float fraction(uint64_t ticks, uint64_t total) const;
    // While bound to something, positions are relative to it.
    void place(World& world, Entity& self, Vec3 origin, const Axis& axis);

    float time_ = 1, accelerate_ = 0, decelerate_ = 0, speed_ = 0;
    Vec3 from_, to_;
    Axis turnFrom_;
    Vec3 turn_;  // pitch, yaw, roll
    uint64_t moveStart_ = 0, moveTicks_ = 0, turnStart_ = 0, turnTicks_ = 0;  // 0 ticks: not moving
};

// idDoor_Parametric: a leaf that swings about the entity's z axis.
class DoorLogic : public EntityLogic {
public:
    enum class State : uint8_t { Closed, Opening, Open, Closing };
    void spawn(World& world, Entity& self) override;
    void activate(World& world, Entity& self, EntityId activator) override;
    void use(World& world, Entity& self, EntityId user) override;
    void timer(World& world, Entity& self, int token, EntityId activator) override;
    void tick(World& world, Entity& self) override;
    void state(StateIo& io) override;

    void open(World& world, Entity& self, EntityId by);  // away from `by`; does nothing while locked
    void kickOpen(World& world, Entity& self, EntityId by);  // the same, whether it is locked or not
    void close(World& world, Entity& self);
    void setLocked(World& world, Entity& self, bool locked);
    bool locked() const { return locked_; }
    void setUsable(bool on) { usable_ = on; }  // by the player's hand; at first what the field playerUsable says
    bool usable() const { return usable_; }
    bool hasKey(const World& world, const Entity& self) const;  // the player, of one that needs it
    State state() const { return state_; }
    float angle() const { return angle_; }

protected:
    virtual void swing(World& world, Entity& self, EntityId by);  // sets goal_ and step_ for opening
    virtual void place(World& world, Entity& self);               // puts it where angle_ says
    float angle_ = 0, goal_ = 0, step_ = 0;

private:
    void scheduleClose(World& world, Entity& self);
    bool someoneNear(World& world, const Entity& self) const;

    State state_ = State::Closed;
    bool locked_ = false, usable_ = true, usableFirst_ = true;
    Axis closed_;
};

// These return null if the entity has another class or is not active.
MoverLogic* moverOf(Entity* e);
DoorLogic* doorOf(Entity* e);
std::string doorLeaf(const Entity& e);  // model of what swings: "door", not what stands around it
// Where charges are to be laid, whatever comes next: more of them to take, a place for one, or the plunger. Null if this
// level has none.
const Entity* nextForCharges(World& world, Vec3 from);
// Whether an idSound goes on by itself.
bool soundPlays(const Entity& e);

// Whether an idVolume_ShowGui_Leveltransition can be used now, as far as jobs decide.
bool transitionAvailable(World& world, const Entity& e);

}  // namespace rage::game
