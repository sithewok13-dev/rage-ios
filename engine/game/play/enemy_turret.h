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

#include "engine/game/world/world.h"

namespace rage::game {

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
