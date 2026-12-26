// Mounted guns: idProp_WeaponStatic, for the player and for his enemies. See weapon_mounted.cpp.
#pragma once
#include <string>
#include <vector>

#include "engine/game/world/decl_library.h"

namespace rage::game {

// How hot a gun gets. Without `most` it never does.
struct GunHeat {
    float perSecond = 0, cooling = 0, most = 0, ready = 0;  // ready: cool enough to go on after overheating
    float heat = 0;
    bool over = false;

    // One step. `fires`: the trigger is down. True when it has just overheated.
    bool step(float dt, bool fires);
    float share() const { return most > 0 ? heat / most : 0; }
};

// What the fields of one say. Angles in radians, each to one side; distances in units.
struct MountedGunSpec {
    std::string model, weapon;
    std::string turning, firing, stopped, overheated, used;  // sounds
    std::string wreck;                                       // a static model
    float yaw = 0, pitch = 0, yawOfMen = 0;                  // how far it turns; a yaw of pi: all round
    float minRange = 0, maxRange = 0, reserve = 0;           // of men: how far the player, and how far away they notice it
    float hurry = 0.5f;                                      // they need to be closer to it than the player by this share
    float turnOfMen = 1;                                     // radians per second
    float health = 0;                                        // 0: cannot be broken
    bool forPlayer = true;
    GunHeat heat, heatOfMen;
    struct Shield {
        std::string model;
        float health = 0;
    };
    std::vector<Shield> shields;
};
MountedGunSpec readMountedWeapon(DeclLibrary& decls, const Field& fields);

}  // namespace rage::game
