// Things that fly: wingsticks, grenades, bolts, rockets and plasma, and the sticks and daggers that bandits and mutants
// throw.
#pragma once
#include <string>

#include "engine/game/play/flight_trail.h"
#include "engine/game/play/target.h"

namespace rage {
struct DynamicFrame;
}

namespace rage::game {

class Bandit;
class Game;
struct GameAssets;

struct ProjectileDef {
    enum class Kind : uint8_t {
        Dart,       // flies on until it hits something
        Wingstick,  // turns after its target, and comes back when it has missed or did not break
        Grenade,    // falls, bounces, goes off after a while
    };
    std::string name;
    Kind kind = Kind::Dart;
    float speed = 1000, gravity = 0;   // units per second, and per second squared
    float range = 2048;
    float damage = 0;                  // to what it touches
    std::string damageDecl, blastDecl;
    std::string fxDecl;                // what is seen of it
    float blast = 0, blastRadius = 0;  // to everyone around when it goes off
    float blastOnPlayer = 1;           // factor on it
    float onVehicles = 1;              // factor on `damage` for one that it hits
    uint32_t harm = 1, blastHarm = 1;  // HarmKinds of each; see target.h
    bool sparesFriends = false;        // bandits' own do not hurt bandits
    float fuse = 3, bounce = 0.3f;
    float fuseLeast = 3, speedLeast = 1000;  // parts of another do not all go off, or fly, alike
    std::string impactTable;           // what it leaves on a wall, see impacts.h
    std::string model;                 // a static model of the game
    std::string flySound, breakSound, bounceSound, catchSound, fleshSound;
    std::string item;                  // what one gets for catching it
    Vec3 turn;                         // the model against its flight: pitch, yaw and roll in degrees

    bool straight = false;             // keeps its point ahead; others turn over as they fly
    bool sticks = false;               // stays in what it hits. With `delayed` it goes off there after `fuse`
    bool delayed = false;
    float breaks = 0;                  // the chance that a bolt cannot be pulled out again
    bool controls = false;             // whoever it hits does what the player wants; see GamePart::control
    Harm shock{0, 0};                  // to all who stand in the water that it falls into
    // After a machine.
    float turnRate = 0;                // radians per second
    float proximity = 0;               // goes off this close to it
    float thrustAfter = 0;             // flies straight for so long
    float finds = 0;                   // a grenade that is drawn to machines this close
    std::string findSound, stickSound;
    int victims = 1;                   // a wingstick that goes on to others
    std::string child;                 // what it falls apart into, a projectile decl
    int children = 0;
    enum class Trail : uint8_t { None, Smoke, Fuse, Spark, Plasma } trail = Trail::None;
    float scale = 1;
    Vec4 light{};                      // a glow at its tip, of this size
    float lightSize = 0;
};
// `name` is a projectile decl. False if there is none or it is a ray.
bool readProjectile(DeclLibrary& decls, const std::string& name, ProjectileDef& out);
// What a throwable decl throws. An empty string if there is no such thing.
// `engineer`: the better one of who wears the clothes for it, where there is one.
std::string projectileOf(DeclLibrary& decls, const std::string& throwable, bool engineer = false);

// The velocity with which something thrown at `from` comes down at `to` after `seconds`.
Vec3 lobVelocity(Vec3 from, Vec3 to, float gravity, float seconds);
// The direction in which a wingstick leaves the hand of whoever looks that way: in a curve to the left, or if something
// is in the way of that, to the right, straight on or straight at its goal.
Vec3 wingstickWay(Game& game, const ProjectileDef& def, Vec3 from, Vec3 look, Vec3 goal);

class Projectile {
public:
    // `thrower` is not hit on the way out. `target` and `atHead` matter to wingsticks only.
    Projectile(const ProjectileDef& def, EntityId thrower, Vec3 from, Vec3 velocity, EntityId target = kNoEntity, bool atHead = false);

    // One step. False once it is gone.
    bool step(Game& game, float dt);
    void draw(DynamicFrame& frame, const GameAssets& assets, float ahead) const;
    void drawTrail(const FlightTrail& trails, DynamicFrame& frame, float ahead) const { trails.draw(def_.fxDecl, way_, drawnAt(ahead), velocity_, ahead / 60, frame); }
    bool smokes() const { return def_.trail == ProjectileDef::Trail::Smoke; }

    const ProjectileDef& def() const { return def_; }
    Vec3 position() const { return at_; }
    Vec3 velocity() const { return velocity_; }
    EntityId thrower() const { return thrower_; }
    void counts() { counts_ = true; }  // as a shot that may hit, see Game::aim
    bool returning() const { return returning_; }
    bool stuck() const { return stuck_; }  // in a wall or in somebody
    bool harmless() const { return stuck_ && !def_.delayed && def_.kind != ProjectileDef::Kind::Grenade; }  // it only waits to be pulled out
    Vec3 drawnAt(float ahead) const { return lerp(before_, at_, ahead); }
    uint64_t soundOwner() const { return sound_; }

private:
    bool fly(Game& game, float dt);
    bool stepWingstick(Game& game, float dt);
    void turnBack(Game& game, Vec3 home, Vec3& dir, bool off);
    bool stepGrenade(Game& game, float dt);
    bool stepDart(Game& game, float dt);
    bool stepStuck(Game& game, float dt);
    void stick(Game& game, Vec3 at, EntityId in);
    void trail(Game& game);
    bool follow(Game& game, float dt);  // the machine that it is after. True: close enough to go off
    bool gone(Game& game);  // breaks here

    ProjectileDef def_;
    EntityId thrower_, target_, struck_ = kNoEntity;
    Vec3 at_, before_, velocity_;
    float flown_ = 0, age_ = 0, spin_ = 0;
    bool atHead_ = false;  // of the first one; whom it goes on to it just hits
    float side_ = 0;  // on which a wingstick turns back
    bool counts_ = false;  // until it has hit
    bool returning_ = false, humming_ = false, resting_ = false, stuck_ = false;
    EntityId in_ = kNoEntity;  // what it sticks in; it moves along
    Vec3 inAt_, inWay_;        // in the space of that
    float closest_ = 1e9f;
    int steps_ = 0;
    FlightTrail::Way way_;
    std::vector<EntityId> victims_;
    uint64_t sound_ = 0;
};

}  // namespace rage::game
