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
std::set<std::string> vehicleGear(DeclLibrary& decls, const GameAssets& assets, const std::set<std::string>& upgrades, const std::vector<std::string>& weapons = {}, std::set<std::string>* effects = nullptr);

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
    virtual void send(const std::string& foe, Vec3 to) = 0;  // one that has nothing else to do goes there, see VehicleOrders::Mode::Errand
    // For what the vehicle can carry besides its weapons; see car_gadgets.cpp. All of it is the player's doing.
    virtual void fire(Game& game, const VehicleWeaponDef& gun, Vec3 from, Vec3 way) = 0;       // one round
    // Throws the others up and away. `by`: whose doing it is, if not the player's; then he is thrown as well, but not hurt.
    virtual void fling(Game& game, Vec3 at, float radius, float speed, float damage, EntityId by = kNoEntity) = 0;
    // A race with weapons: only those who take part in it shoot and are shot at, all with the same weapons and with so
    // many rounds; what the player owns does not count. A wreck does not die, it waits until whole() is called.
    struct Racer {
        EntityId entity = kNoEntity;  // stands for them among the targets
        std::string name;
        Game::Car* car = nullptr;
    };
    struct RaceArms {
        std::vector<std::string> weapons, rivalWeapons;
        std::string ammo;
        int rounds = 0, rivalRounds = 0, repairs = 0;
        float skill = 1;
    };
    virtual void race(Game& game, const RaceArms& arms, const std::vector<Racer>& rivals) = 0;  // 0 is the player from then on, 1 the first of these
    virtual void hold(bool fire) = 0;  // nobody shoots, as before the start
    virtual std::vector<Racer> racers() const = 0;  // the others, 1 the first of them
    virtual float health(size_t racer) const = 0;   // 0 to 1
    virtual void guard(size_t racer, float seconds) = 0;  // nothing hurts or throws this one for so long; for the player see GamePart::shield as well
    virtual bool wrecked(size_t racer) const = 0;
    virtual void whole(size_t racer) = 0;
    virtual void reload(size_t racer, const std::string& ammo, int rounds) = 0;  // of a kind that nobody has here: nothing
    struct Wrecked {
        size_t who = 0;
        int by = -1;  // a racer; -1: nobody
    };
    virtual std::vector<Wrecked> takeWrecked() = 0;
    virtual void renew() = 0;  // the player's vehicle is whole again, and nobody is after him
};

}  // namespace rage::game
