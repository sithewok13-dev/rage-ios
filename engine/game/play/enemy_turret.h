// Guns that watch, turn and fire by themselves: idTurret, on floors and hanging from ceilings. See enemy_turret.cpp.
//
// Whether one works depends on two things that know nothing of each other: what the level orders, by `startOff` and by
// setting it off, and whether it has power. Whatever feeds it, such as the power tiles of the prison, only calls
//
//   setTurretPower(world, turret, false);   // goes dead at once, keeps its damage
//   setTurretPower(world, turret, true);    // goes on if the level has it on
//
// at any time once the level is loaded. The answer is false if that is no turret. Both are saved with the game.
#pragma once
#include <string>

#include "engine/game/world/entities_regime.h"
#include "engine/game/world/world.h"

namespace rage::game {

// What every idTurret of a level is.
class TurretLogic : public PoweredLogic {
public:
    void spawn(World&, Entity& self) override {
        startsOff = self.fields.boolean("startOff");
        on = !startsOff;
        health = clampf(float(self.fields.number("health", 100)), 1, 10000);
    }
    // One that waits is woken, by a trigger that may go off again and again; the others change between on and off.
    void activate(World&, Entity&, EntityId) override { on = startsOff || !on; }
    void supply(World&, Entity&, bool to, EntityId) override { power = to; }  // from the net of the panels
    bool powered() const override { return on && power; }
    const char* prompt(World&, const Entity&) override { return ours ? "Take the turret" : nullptr; }
    void use(World& w, Entity& self, EntityId user) override {
        if (ours) w.emit(Event::Type::Signal, self.id, user, "take turret");
    }
    // The rest is saved by the part that runs it.
    void state(StateIo& io) override {
        // Before there was more to a turret than its power, a save held only that.
        if (io.reading() && io.left() < 5) return io.io(on), io.io(power);
        io.io(health), io.io(ours);
    }

    bool on = true, power = true, broken = false, startsOff = false;
    float health = 100;  // of one that the player put up
    bool ours = false;   // put there by the player, in a save of an earlier version; see gadget_part.cpp
};

bool setTurretPower(World& world, EntityId turret, bool on);
bool turretHasPower(World& world, EntityId turret);
bool turretWorks(World& world, EntityId turret);      // on, with power, and not destroyed
bool turretDestroyed(World& world, EntityId turret);

// What the fields of one say. Angles in radians, each to one side; times in seconds.
struct TurretSpec {
    std::string model, weapon;
    std::string readySound, dyingSound, seenSound, turningSound, haywireSound;
    std::string raise, lower, broken;  // animations; without `raise` it always stands ready
    std::string turnJoint, tiltJoint;
    float health = 100;
    float view = radians(45), arc = kPi;         // how wide it looks, and how far it turns from where it faces
    float fireYaw = radians(5), firePitch = radians(5);  // fires when it points this close
    float turnSpeed = 1, tiltSpeed = 1, searchSpeed = 0.5f, searchArc = kPi;
    float range = 2048, fireRange = 1536;
    float suppress = 2.5f, searchTime = 6, windup = 0.03f, start = 0;
    bool startsOff = false, vulnerable = true, laser = false;
    Vec3 size{40, 40, 64};
};
TurretSpec readTurret(DeclLibrary& decls, const Field& fields);

}  // namespace rage::game
