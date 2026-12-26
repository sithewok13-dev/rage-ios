// Fighting on wheels: the weapons, health and repair of the player's vehicle, and the others that come after him. The
// rules that need no Game are in engine/game/vehicle: vehicle_combat.h and vehicle_ai.h.
//
// The player's vehicle is armed by what he owns: an upgrade "inventory/vehicleupgrades/<class>/<key>/..." that brings
// weapons is enough, wherever he got it. GameInput while driving: `fire`, `nextWeapon`, `heal` to repair.
#pragma once
#include <set>
#include <string>
#include <vector>

#include "engine/game/play/part.h"
#include "engine/game/vehicle/vehicle_ai.h"
#include "engine/game/vehicle/vehicle_combat.h"

namespace rage::game {

// The models that the vehicles of a level need besides their own: armour, weapons and what those fire. Lower case names
// of static models and md6 defs. `upgrades`: more of them than the usual ones.
std::set<std::string> vehicleGear(DeclLibrary& decls, const GameAssets& assets, const std::set<std::string>& upgrades);

class CarCombat : public GamePart {
public:
    static CarCombat* of(Game& game) { return dynamic_cast<CarCombat*>(game.part("vehicles")); }

    // Another vehicle, for tools and tests.
    struct Foe {
        std::string name;
        enum class State : uint8_t { Waiting, Driving, Wreck, Gone } state = State::Waiting;
        VehicleBrain::State mind = VehicleBrain::State::Idle;
        std::string attack;
        float health = 0;
        Vec3 at;
    };
    virtual std::vector<Foe> foes() const = 0;
    virtual const VehicleHull& hull() const = 0;  // of the player's vehicle
    virtual bool start(Game& game, const std::string& foe) = 0;  // now, wherever it is; false if there is no such vehicle
    // For what the vehicle can carry besides its weapons; see car_gadgets.cpp. All of it is the player's doing.
    virtual void fire(Game& game, const VehicleWeaponDef& gun, Vec3 from, Vec3 way) = 0;       // one round
    virtual void fling(Game& game, Vec3 at, float radius, float speed, float damage) = 0;  // throws the others up and away
    virtual void renew() = 0;  // the player's vehicle is whole again, and nobody is after him
};

}  // namespace rage::game
