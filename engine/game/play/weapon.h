// What the weapon, ammunition, projectile and damage decls say about a gun, and the state of the one the
// player holds.
#pragma once
#include <random>
#include <functional>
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
    float handsFov = 0.75f;       // of the angle the world is seen under from the hip; see kHeld in weapon.cpp
    float handsLow = 0;           // units that they are held lower, except to aim
    float zoomSeconds = 0.1f, zoomTurn = 1, zoomMove = 1;
    // How characters use it, in seconds.
    float burstMin = 1, burstMax = 2, pauseMin = 0.25f, pauseMax = 0.5f;
    std::string shotSound, lastShotSound;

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
        uint32_t harm = 1;  // HarmKinds
    } blow;
    std::string projectile;       // what flies when it is not a ray; also how a melee weapon is thrown
    bool hitscan = true;
    std::string displayName;      // a string id
    std::string hands;            // the set of the hands' animations: "pistol/", "regimeshotgun/"
    std::string shootPostfix;     // on the names of shooting animations with this ammunition
    // Surfaces of the hands model, in lower case: those that are not there with this ammunition or without an upgrade, and
    // those that are only there while something is loaded. All that any ammunition or upgrade changes are `changingParts`.
    std::vector<std::string> hiddenParts, loadedParts, changingParts;
    int slot = 0;
    std::string casing;           // the static model of what it throws out when it has fired; empty: nothing
    float casingSpread = 0;       // radians
    int shellsPerReload = 0;      // loaded a few at a time; 0: all at once
    struct Load {
        std::string ammo;
        int clipSize = 0;
    };
    std::vector<Load> loads;      // every kind of ammunition it takes

    // Looking through a scope, closer with every level. Empty: down the sights, as above.
    struct Scope {
        float fov = 0;            // horizontal, radians
        float seconds = 0.2f, turn = 1, move = 1, spread = 1;
        float settle = 0;         // seconds until the hand is steady
        bool glass = true;        // seen through it; false: down the sights
    };
    std::vector<Scope> scopes;
    std::vector<Scope> lens;      // what a monocular makes of it for who owns one; see applyUpgrades
    bool scoped = false;          // aiming shows a scope in place of the hands

    bool silenced = false;
    bool boltAction = false;      // one stays aimed while the next round goes in
    bool pierces = false;         // goes through people, up to a wall
    int burstShots = 1;           // that one pull and one round of ammunition fire,
    float burstSeconds = 0;       // which takes this long until the next pull,
    float burstGap = 0;           // and so long from each to the next; 0: spread evenly over it
    int roundsPerPull = 1;        // both barrels
    // How a shot throws up the view, in radians and radians per second.
    struct Kick {
        float pitch = radians(2.0f), pitchVaries = 0, yaw = 0;
        float up = radians(10.0f), back = radians(20.0f), side = radians(10.0f), sideBack = radians(20.0f);
        float hold = 0;           // seconds that it stays up there
        bool oneWay = false;      // to the same side each time
    } kick;
    // What a controller does at each shot: its light, fast motor and its heavy, slow one.
    struct Rumble {
        float fast = 0, fastSeconds = 0, slow = 0, slowSeconds = 0;  // 0..1
    } rumble;
    float assistRange = 1088;     // of the help with aiming
    std::string impactTable;      // what its shots leave, see impacts.h
    bool laser = false;           // an enemy holding it aims with a red beam
    std::string fx;               // what is seen when it fires,
    int ammoKind = 0;             // by the number of the round
    int tracerEvery = 0;          // one of so many shots can be seen on its way; 0: none
    int lowAmmo = 0;              // from this many rounds in the clip on every shot sounds of it
    std::string lowAmmoSound;
    bool throwsWhileReloading = true;
    float zoomCrouch = 1;         // speed of who is crouched and aims, besides
    float chargeSeconds = 0;      // the trigger has to be held for so long
    std::string chargeStopSound;
    std::string reloadPostfix;    // on the names of reloading animations
    // Barrels that turn, in radians per second and per second squared.
    std::string barrel;           // the joint
    float barrelTop = 0, barrelRate = 0, barrelRest = 0;
    // Finding a machine for the missile to follow.
    bool locks = false;
    float lockSeconds = 1, lockAngle = radians(30.0f), unlockAngle = radians(45.0f), lockRange = 8000;
    enum class Shine : uint8_t { Powder, Plasma, None } shine = Shine::Powder;  // what its shots look like
};

// The share of the damage that is left after this distance.
float damageAt(const WeaponDef& w, float distance);

// False if there is no such weapon. Everything the decls do not say keeps its default.
// `ammo` chooses among the kinds it takes; otherwise it is the one the weapon comes with. `skill`: see GameOptions; it
// changes how enemies use it.
bool readWeapon(DeclLibrary& decls, const std::string& name, WeaponDef& out, const std::string& ammo = {}, int skill = 1);
// How many rounds there are for it, of all the kinds it takes.
int roundsFor(const WeaponDef& gun, const std::function<int(const std::string& ammo)>& count);

// Seconds that the parts of a reload take. `shells` weapons load at the end of `load` and of every `again`,
// and are ready `after` that; others once, at the end of `load`.
struct ReloadTimes {
    float load = 1, again = 0.7f, after = 0;
    float early = 0;  // the rounds count so long before `load` and `again` are over
};

// The player's gun: trigger, clip, reload and spread. Each step() is one tick; it says what happened.
class Gun {
public:
    struct Result {
        bool fired = false, dry = false, reloadStarted = false, reloadDone = false;
        bool reloadAgain = false;  // the next shells are on their way
        bool chargeStarted = false, chargeStopped = false;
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
    void busy(float seconds) { wait_ = std::max(wait_, seconds), queued_ = asked_ = false; }  // nothing happens for so long
    void ready() { wait_ = 0; }
    bool bursting() const { return left_ > 0; }
    bool firstShot() const { return first_; }  // of a pull
    void stopReload() { reload_ = 0, loaded_ = counted_ = false; }
    bool reloading() const { return reload_ > 0; }
    float zoom() const { return zoom_; }  // 0 from the hip to 1 aimed
    bool raised() const { return raised_; }  // on its way there, or there; not while it comes down again
    float charge() const { return def_.chargeSeconds > 0 ? clampf(charge_ / def_.chargeSeconds, 0, 1) : 0; }
    // The scope. Another level, going round.
    void nextScope() { if (def_.scopes.size() > 1 && zoom_ > 0.5f) scope_ = (scope_ + 1) % def_.scopes.size(), steady_ = 0; }
    size_t scope() const { return scope_; }
    bool scoped() const { return def_.scoped && (def_.scopes.empty() || def_.scopes[scope_].glass); }  // aims through one now
    // Aimed all the way: horizontal, radians. 0 if it cannot zoom.
    float zoomFov() const { return def_.scopes.empty() ? def_.zoomFov : fov_; }
    float zoomTurn() const { return def_.scopes.empty() ? def_.zoomTurn : def_.scopes[scope_].turn; }
    float zoomMove() const { return def_.scopes.empty() ? def_.zoomMove : def_.scopes[scope_].move; }
    float unsteady() const;  // 1 just aimed .. 0 settled; for a scope that has to settle
    const WeaponDef& def() const { return def_; }

private:
    WeaponDef def_;
    int clip_ = 0, reserve_ = 0;
    float wait_ = 0, reload_ = 0, zoom_ = 0, heat_ = 0;
    float charge_ = 0, more_ = 0, gap_ = 0, fov_ = 0, steady_ = 0;
    int left_ = 0;  // of a burst
    size_t scope_ = 0;
    ReloadTimes times_;
    bool held_ = false, queued_ = false, loaded_ = false, waits_ = false, raised_ = false;  // loaded_: only closing the gun is left
    bool asked_ = false;                   // for a reload, in the pause after a shot
    bool counted_ = false, first_ = true;  // what the reload puts in is in; the shot is the first of its pull
};

// A direction within `halfAngle` of `forward`, denser towards the middle.
Vec3 spreadDirection(Vec3 forward, float halfAngle, std::mt19937& rng);

}  // namespace rage::game
