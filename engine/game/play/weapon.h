// What the weapon, ammunition, projectile and damage decls say about a gun, and the state of the one the
// player holds.
#pragma once
#include <random>
#include <string>

#include "engine/game/world/decl_library.h"

namespace rage::game {

struct WeaponDef {
    std::string name;
    std::string handsModel, worldModel;  // md6 defs: held in first person, and by others
    std::string animPrefix;              // "pistol", "rifle", "pipe"
    std::string ammo;
    bool melee = false;
    bool automatic = false;              // characters keep the trigger down for a whole burst
    int clipSize = 1;
    float interval = 0.25f;       // seconds between shots
    float range = 8192;
    float recoilPitch = 0;        // radians that a shot lifts the view
    float damage = 10;
    // Half angles in radians, and factors on them.
    float spread = 0, spreadPerShot = 0, spreadMax = 0;
    float zoomSpread = 1, crouchSpread = 1, moveSpread = 0;
    // Aiming.
    float zoomFov = 0;            // horizontal, radians; 0 when the weapon cannot zoom
    float zoomSeconds = 0.1f, zoomTurn = 1, zoomMove = 1;
    // How characters use it, in seconds.
    float burstMin = 1, burstMax = 2, pauseMin = 0.25f, pauseMax = 0.5f;
    std::string shotSound, lastShotSound, meleeHitSound;
};

// False if there is no such weapon. Everything the decls do not say keeps its default.
bool readWeapon(DeclLibrary& decls, const std::string& name, WeaponDef& out);

// The player's gun: trigger, clip, reload and spread. Each step() is one tick; it says what happened.
class Gun {
public:
    struct Result {
        bool fired = false, dry = false, reloadStarted = false, reloadDone = false;
    };
    void equip(const WeaponDef& def, int clip, int reserve, float reloadSeconds);
    // `trigger` is held; the gun fires once per pull. An empty clip reloads by itself.
    Result step(float dt, bool trigger, bool reload, bool aim);

    // Half angle of the cone the next shot goes into.
    float spread(bool crouching, float moving) const;
    int clip() const { return clip_; }
    int reserve() const { return reserve_; }
    void addAmmo(int n) { reserve_ += std::max(0, n); }
    bool reloading() const { return reload_ > 0; }
    float zoom() const { return zoom_; }  // 0 from the hip to 1 aimed
    const WeaponDef& def() const { return def_; }

private:
    WeaponDef def_;
    int clip_ = 0, reserve_ = 0;
    float wait_ = 0, reload_ = 0, reloadSeconds_ = 1, zoom_ = 0, heat_ = 0;
    bool held_ = false, queued_ = false;
};

// A direction within `halfAngle` of `forward`, denser towards the middle.
Vec3 spreadDirection(Vec3 forward, float halfAngle, std::mt19937& rng);

}  // namespace rage::game
