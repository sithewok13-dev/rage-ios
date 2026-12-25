// Guns mounted on something and those who fire them. See turret.cpp.
#pragma once
#include <string>
#include <vector>

#include "engine/game/play/weapon.h"

namespace rage::game {

struct MountedGun {
    std::string model, gunner, gunnerModel;  // gunner: an entityDef; empty: nobody uses it
    std::string shield, shieldTag;           // a static model in front of him
    std::string yawJoint, pitchJoint;
    std::string weapon;                      // a weapon decl
};
// `name` is an entityDef of an idVehicleMountedTurret; all empty if it is not.
MountedGun readMountedGun(DeclLibrary& decls, const std::string& name);
// The entityDefs that something starts with attached.
std::vector<std::string> mountedGuns(const Field& fields);

// How the men around a gun behave: idTurretSpawnerControlGroup. Seconds.
struct GunnerOrders {
    float health = 0;  // of the gunner; 0: these orders are not for one
    float fireMin = 3, fireMax = 4, everyMin = 8, everyMax = 12;  // how long, and from one burst to the next
    int companions = 0;  // that are kept coming
    std::string startSound, endSound, deathTrigger;
};
GunnerOrders readOrders(const Field& fields);

}  // namespace rage::game
