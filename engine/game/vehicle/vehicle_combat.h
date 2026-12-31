// What makes a vehicle fight: its weapons as the decls have them, how much it stands and the armour bolted to it, shots
// that hit it, and two of them running into each other. No drawing, sound or input in here.
#pragma once
#include <string>
#include <vector>

#include "engine/anim/md6_def.h"
#include "engine/game/vehicle/vehicle.h"

namespace rage::game {

// ---- Weapons.

struct VehicleWeaponDef {
    std::string name;               // "weapon/vehicle/class2/buggy_left_turret_std"
    std::string ammo, projectile;
    int slot = 1;                   // weapons with the same number fire together
    bool missile = false;           // what it fires flies and turns after its target; otherwise it hits at once
    int clipSize = 0;               // shots until it has to reload; 0: it never has to
    float interval = 0.1f, reload = 2;  // seconds
    float range = 65535;
    float spread = 0;               // half angle, radians
    float damage = 0, damageLeast = 0;  // to what it hits; anything between the two
    float blast = 0, blastRadius = 0;   // to everything around
    float speed = 2200;             // of a missile
    float lockSeconds = 0, unlockYaw = radians(45);  // until it follows a target; how far to the side it still does
    float swing = 0;                // how far to each side of ahead someone other than the player can aim it, radians
    float minPitch = -radians(15), maxPitch = radians(15);
    // How long others wait and fire, seconds.
    float waitMin = 0.5f, waitMax = 2, fireMin = 1, fireMax = 2.5f;
    std::string model;              // md6 def or static model; the vehicle has a tag for it. May be empty
    std::string pitchJoint, spinJoint;
    std::string displayName;        // a string id; of the ammunition, for most weapons have none
    // Sounds. Some go on for as long as it fires.
    std::string fireLoop, fireEnd, fireSound, drySound, acquiring, locked, explodeSound, flySound;
    std::string missileModel, missileFx;  // what is seen of it on its way and where it ends
};
// False if there is no such weapon or it is not one that shoots.
bool readVehicleWeapon(DeclLibrary& decls, const std::string& name, VehicleWeaponDef& out);
// Those a vehicle comes with, by the name of its entityDef.
std::vector<std::string> startingWeapons(DeclLibrary& decls, const std::string& entityDef);
// What an upgrade is for and the weapons it brings. `key` is the last part of the key's name: the upgrades of
// "inventory/keys/dunebuster" are "inventory/vehicleupgrades/class2/dunebuster/...".
bool isUpgradeFor(const std::string& upgrade, const std::string& key);
std::vector<std::string> weaponsOfUpgrade(DeclLibrary& decls, const std::string& upgrade);

// One trigger for all weapons of a slot. They take turns: a pair does not fire faster than one.
class VehicleTrigger {
public:
    struct Result {
        int weapon = -1;  // this one of the slot has fired; one at most in a step
        bool began = false, ended = false, dry = false, reloading = false;
    };
    void reset(const std::vector<const VehicleWeaponDef*>& weapons);
    // `rounds`: how many there are; the caller takes one for every shot. Negative: any number.
    Result step(float dt, bool pull, int rounds);
    // The time goes by while another slot is chosen, for reloading too. Nobody pulls it.
    void rest(float dt);
    bool firing() const { return firing_; }
    float reloadLeft() const { return reload_; }  // seconds

private:
    std::vector<const VehicleWeaponDef*> weapons_;
    float wait_ = 0, reload_ = 0;
    int next_ = 0, fired_ = 0;
    bool firing_ = false, held_ = false;
};

// ---- What it stands.

// The body and the pieces of armour on it. A piece takes what hits near it until it is used up and falls off.
class VehicleHull {
public:
    struct Piece {
        std::string item, model;  // the decl and the static model
        std::string joint;
        int part = -1;            // the joint of the body that has it, too
        RigidTransform offset;    // from that joint
        Vec3 at;                  // in the space of the vehicle, at rest
        float left = 0;           // what it still stands
        float scale = 1;          // of the damage it does by ramming, for rams
        bool last = false;        // only takes what no other piece near by does
        bool spike = false;       // it slashes whoever is beside it
    };
    float health = 0, maxHealth = 0;
    std::vector<Piece> pieces;  // that are still on it
    std::vector<Piece> whole;   // that were at first
    std::vector<int> gone;      // Piece::part of the others

    void repair();  // all of it, with the pieces
    void strip(std::vector<Piece>* lost = nullptr);
    float armour() const;      // what the pieces still stand together
    float fullArmour() const;  // and stood at first
    bool damaged() const { return health < maxHealth || pieces.size() < whole.size() || armour() < fullArmour(); }
    bool wrecked() const { return health <= 0; }
    // `at` in the space of the vehicle. Pieces that come off go to `lost`, if that is not null.
    void hit(Vec3 at, float damage, std::vector<Piece>* lost = nullptr);
    void blast(float damage, std::vector<Piece>* lost = nullptr);  // on all of it

private:
    void wear(size_t piece, float damage, std::vector<Piece>* lost);
};
// Reads `health` of a vehicle's entityDef and the armour it wears. `model` has the tags for the pieces;
// those without one are left out.
VehicleHull readHull(DeclLibrary& decls, const VehicleSpec& spec, const Md6Def& model, const Skeleton& skeleton);
// The static models of all that armour, for whoever loads them.
std::vector<std::string> armourModels(DeclLibrary& decls, const VehicleSpec& spec);

// Something for killing it, if the job is under way: `playerRewardsForKilling`.
struct KillReward {
    std::string item, job;  // job may be empty
    int count = 1;
};
std::vector<KillReward> killRewards(DeclLibrary& decls, const std::string& entityDef);

// ---- Contact.

// Where the segment a..b first meets the vehicle, wheels included; `along` is the fraction of it.
bool segmentHits(const Vehicle& v, Vec3 a, Vec3 b, float& along, float margin = 0);
// How far a point is from the body.
float distanceTo(const Vehicle& v, Vec3 p);
Vec3 toLocal(const Vehicle& v, Vec3 p);

struct Collision {
    float speed = 0;  // at which they met
    Vec3 at, normal;  // from b to a
};
// Pushes them apart if they touch and lets them bounce off a little. Call after both have moved.
bool collide(Vehicle& a, Vehicle& b, float massA, float massB, Collision& out);

}  // namespace rage::game
