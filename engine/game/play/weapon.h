// What the weapon, ammunition, projectile and damage decls say about a gun, and the state of the one the
// player holds.
#pragma once
#include <random>
#include <string>
#include <vector>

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
    bool timed = false;           // the decl says so; otherwise it is up to the animation
    float range = 8192;
    float recoilPitch = 0;        // radians that a shot lifts the view
    float damage = 10;
    std::string damageDecl;
    // Half angles in radians, and factors on them.
    float spread = 0, spreadPerShot = 0, spreadMax = 0;
    float zoomSpread = 1, crouchSpread = 1, moveSpread = 0;
    // Aiming.
    float zoomFov = 0;            // horizontal, radians; 0 when the weapon cannot zoom
    float zoomSeconds = 0.1f, zoomTurn = 1, zoomMove = 1;
    bool scope = false;           // one looks through a glass then, and sees neither hands nor weapon
    // How characters use it, in seconds.
    float burstMin = 1, burstMax = 2, pauseMin = 0.25f, pauseMax = 0.5f;
    std::string shotSound, lastShotSound, meleeHitSound;

    // Shots of several pellets, each with the damage above.
    int pellets = 1;
    uint32_t harm = 1;            // HarmKinds of its damage; see target.h
    float optimalRange = 0;       // full damage up to here; 0: everywhere
    float farDamage = 1;          // the share of it left at `range`
    // Where characters like to use it from.
    float optimalMin = 0, optimalMax = 0, minRange = 0;
    bool burst = false;           // characters fire a few shots in a row, one pull each
    float reloadInterval = 0;     // seconds a character takes to reload; 0: as long as its animation
    // A melee blow with a gun, or with the fists themselves.
    struct Blow {
        float damage = 0, reach = 0;  // no damage: cannot
        std::string hitSound;
        std::string damageDecl;
    } blow;
    std::string projectile;       // what flies when it is not a ray; also how a melee weapon is thrown
    bool hitscan = true;
    std::string displayName;      // a string id
    std::string hands;            // the set of the hands' animations: "pistol/", "regimeshotgun/"
    std::string shootPostfix;     // on the names of shooting animations with this ammunition
    std::vector<std::string> hiddenParts;  // of the hands model: upgrades and other ammunition
    int slot = 0;
    int shellsPerReload = 0;      // loaded a few at a time; 0: all at once
    struct Load {
        std::string ammo;
        int clipSize = 0;
    };
    std::vector<Load> loads;      // every kind of ammunition it takes
};

// The share of the damage that is left after this distance.
float damageAt(const WeaponDef& w, float distance);

// False if there is no such weapon. Everything the decls do not say keeps its default.
// `ammo` chooses among the kinds it takes; otherwise it is the one the weapon comes with.
bool readWeapon(DeclLibrary& decls, const std::string& name, WeaponDef& out, const std::string& ammo = {});

// Seconds that the parts of a reload take. `shells` weapons load at the end of `load` and of every `again`,
// and are ready `after` that; others once, at the end of `load`.
struct ReloadTimes {
    float load = 1, again = 0.7f, after = 0;
};

// The player's gun: trigger, clip, reload and spread. Each step() is one tick; it says what happened.
class Gun {
public:
    struct Result {
        bool fired = false, dry = false, reloadStarted = false, reloadDone = false;
        bool reloadAgain = false;  // the next shells are on their way
    };
    void equip(const WeaponDef& def, int clip, int reserve, float reloadSeconds) { equip(def, clip, reserve, ReloadTimes{reloadSeconds, 0.7f, 0}); }
    void equip(const WeaponDef& def, int clip, int reserve, const ReloadTimes& times);
    // `trigger` is held; the gun fires once per pull, or on and on if it is automatic. An empty clip reloads by
    // itself. Shells are loaded a few at a time, which a pull interrupts.
    Result step(float dt, bool trigger, bool reload, bool aim);

    // Half angle of the cone the next shot goes into.
    float spread(bool crouching, float moving) const;
    int clip() const { return clip_; }
    int reserve() const { return reserve_; }
    void addAmmo(int n) { reserve_ += std::max(0, n); }
    void setReserve(int n) { reserve_ = std::max(0, n); }
    void busy(float seconds) { wait_ = std::max(wait_, seconds), queued_ = false; }  // nothing happens for so long
    void stopReload() { reload_ = 0, loaded_ = false; }
    bool reloading() const { return reload_ > 0; }
    float zoom() const { return zoom_; }  // 0 from the hip to 1 aimed
    const WeaponDef& def() const { return def_; }

private:
    WeaponDef def_;
    int clip_ = 0, reserve_ = 0;
    float wait_ = 0, reload_ = 0, zoom_ = 0, heat_ = 0;
    ReloadTimes times_;
    bool held_ = false, queued_ = false, loaded_ = false;  // loaded_: only closing the gun is left
};

// A direction within `halfAngle` of `forward`, denser towards the middle.
Vec3 spreadDirection(Vec3 forward, float halfAngle, std::mt19937& rng);

}  // namespace rage::game
