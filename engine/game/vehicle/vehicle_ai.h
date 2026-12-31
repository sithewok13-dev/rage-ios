// Who drives the other vehicles: idVehicleAI entities. One reads its orders from the map, follows its round or waits in
// ambush, and goes after its enemy with the attacks it was given: chasing, bumping, ramming, shooting from a distance.
// It drives with the same DriveInput as the player and by the same rules.
//
//   VehicleBrain brain(orders, roads, seed);
//   each step:  brain.step(sees, wish);  vehicle.step(wish.drive);  if (wish.fire) ... aim at wish.aim
#pragma once
#include <random>
#include <string>
#include <vector>

#include "engine/game/vehicle/roads.h"
#include "engine/game/vehicle/vehicle.h"
#include "engine/game/world/world.h"

namespace rage::game {

// One way to attack, from a `vehicleAttack` decl.
struct VehicleAttack {
    enum class Kind : uint8_t {
        RangeShoot,  // slows down, faces its enemy and fires
        ChaseShoot,  // stays near a moving one and fires
        SideBump, RearBump,
        Ram,         // straight at it, as fast as it goes
        Strafe,      // past it to one side, firing
        Follow,      // keeps about, now here, now there
        Bomb,        // drives up to it and blows up
    };
    std::string name;
    Kind kind = Kind::RangeShoot;
    float range = 3000, seconds = 20;
    int attempts = 2;
    // It suits an enemy that is this fast, miles per hour. The data does not say whose speed it is; the numbers only
    // make sense this way.
    float minSpeed = -20, maxSpeed = 500;
};
// `params` of the map override those of the decl where they are not negative; null: none. False for what is not known.
bool readVehicleAttack(DeclLibrary& decls, const std::string& name, const Field* params, VehicleAttack& out);

struct VehicleOrders {
    std::string vehicleDef;
    enum class Mode : uint8_t { Patrol, Ambush, Bomb, Errand } mode = Mode::Ambush;
    std::string waypoint, initialPath;  // entities
    bool random = false;                // goes round in any order
    float dormancy = 14000;             // farther from the player than this it stands still
    std::vector<std::string> group;     // that wake with it
    struct Guard {
        std::string entity;
        float engage = 8000, disengage = 12000;
    };
    std::vector<Guard> guards;          // it attacks near these; without any, near itself
    std::vector<VehicleAttack> attacks;
    float damageScale = 0.15f, damageTakenScale = 1;
    bool takesDamage = true;
    int rating = 0;                     // how dangerous it is, 1 to 4, for the player to see; 0: not said
    float speedLimit = 0;               // on its round; 0: none. Inches per second. Taken so: a bomb that kept to it would catch nobody
    int respawns = 0;                   // how often it comes back; negative: always
    float backFrom = 3000;               // no nearer to him than this
    float respawnMin = 30, respawnMax = 60, startMin = 0, startMax = 0;  // seconds
    bool startActive = true;
    std::string next;                   // who comes, so many seconds later, once it does not come back any more
    float nextAfter = 0;
    std::string alertSound;
};
// From the fields of an idVehicleAI. False if it has no vehicle of its own or only plays a part in a scene.
bool readVehicleOrders(DeclLibrary& decls, const Field& fields, VehicleOrders& out);

// The rounds: idAISplinePath as roads, together with those of the route finder.
// The middle of mass that VehicleSpec takes for granted is above the roof of one the size of a toy, and its tyres barely
// hold: ours are gentler, or it would tumble along instead of driving. Leaves all others alone.
void steadyToy(VehicleSpec& spec);

std::vector<RoadNetwork::Road> pathsForVehicles(const World& level);
// The points of a round from this waypoint on, as long as each has a target, and whether it closes.
struct VehicleRound {
    std::vector<Vec3> points;
    size_t back = 0;  // after the last comes this one
};
VehicleRound roundFrom(World& level, const std::string& waypoint);

class VehicleBrain {
public:
    struct Sees {
        const Vehicle* self = nullptr;
        bool prey = false;       // there is somebody alive to go after
        Vec3 at, velocity;       // of the prey
        bool clear = false;      // nothing solid between them
        bool guarded = false;    // the prey is where it must not be, see VehicleOrders::guards
        bool lost = false;       // it is far away from there
        bool onFoot = false;     // the prey walks: nobody can get away from guns that stay on him, so it only makes passes
        float reach = 3000;      // of its weapons
    };
    struct Wish {
        DriveInput drive;
        bool fire = false;
        bool blow = false;  // the bomb goes off
    };
    enum class State : uint8_t { Idle, Round, Attack };

    // `roads` must outlive it.
    VehicleBrain(VehicleOrders orders, const RoadNetwork& roads, VehicleRound round, uint32_t seed);
    void step(const Sees& s, Wish& out);
    void touched();  // it ran into its prey
    void calm();     // forgets it
    void send(Vec3 to);  // goes there first, unless somebody shoots at it; only for Mode::Errand
    void provoke() { provoked_ = 12; }  // somebody shot at it

    State state() const { return state_; }
    const VehicleAttack* attack() const { return state_ == State::Attack && attack_ < orders_.attacks.size() ? &orders_.attacks[attack_] : nullptr; }
    const VehicleOrders& orders() const { return orders_; }
    bool hopeless() const { return hopeless_ > 10; }  // has been stuck for long: somebody should put it elsewhere
    void moved() { hopeless_ = 0, way_.clear(), due_ = 0, still_ = back_ = 0; }

private:
    void choose(const Sees& s, float speed, float distance);
    // Steers to a point, or by the roads if it is far or something is in the way.
    void head(const Vehicle& v, Vec3 to, float speed, bool direct, DriveInput& in);
    void steer(const Vehicle& v, Vec3 to, float speed, DriveInput& in);
    void pass(const Sees& s, float distance, Wish& out);

    VehicleOrders orders_;
    const RoadNetwork& roads_;
    VehicleRound round_;
    std::minstd_rand random_;
    State state_ = State::Idle;
    size_t attack_ = 0, next_ = 0;  // next_: point of the round
    float left_ = 0, unfit_ = 0, provoked_ = 0, sinceTouch_ = 1e9f;
    int tries_ = 0;
    float side_ = 1, wander_ = 0, backOff_ = 0;
    bool past_ = false;
    float fired_ = 0, rest_ = 0;  // seconds, in a pass at somebody on foot; until the next one
    std::vector<RoadPoint> way_;
    size_t at_ = 0;
    Vec3 wayTo_;
    float due_ = 0;
    // Against something.
    Vec3 last_;
    float still_ = 0, back_ = 0, hopeless_ = 0, backTurn_ = 0;
    int backed_ = 0;
    float feel_ = 0, toLeft_ = 1, toRight_ = 1, ahead_ = 1;
};

}  // namespace rage::game
