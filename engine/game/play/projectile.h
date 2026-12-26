// Things that fly: wingsticks, grenades, and the sticks and daggers that bandits and mutants throw.
#pragma once
#include <string>

#include "engine/game/world/world.h"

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
    bool emp = false;  // its blast takes shields down
    float speed = 1000, gravity = 0;   // units per second, and per second squared
    float range = 2048;
    float damage = 0;                  // to what it touches
    std::string damageDecl, blastDecl;
    float blast = 0, blastRadius = 0;  // to everyone around when it goes off
    float blastOnPlayer = 1;           // factor on it
    uint32_t harm = 1, blastHarm = 1;  // HarmKinds of each; see target.h
    bool sparesFriends = false;        // bandits' own do not hurt bandits
    float fuse = 3, bounce = 0.3f;
    std::string model;                 // a static model of the game
    std::string flySound, breakSound, bounceSound, catchSound, fleshSound;
    std::string item;                  // what one gets for catching it
    Vec3 turn;                         // the model against its flight: pitch, yaw and roll in degrees
};
// `name` is a projectile decl. False if there is none or it is a ray.
bool readProjectile(DeclLibrary& decls, const std::string& name, ProjectileDef& out);
// What a throwable decl throws. An empty string if there is no such thing.
std::string projectileOf(DeclLibrary& decls, const std::string& throwable);

// The velocity with which something thrown at `from` comes down at `to` after `seconds`.
Vec3 lobVelocity(Vec3 from, Vec3 to, float gravity, float seconds);

class Projectile {
public:
    // `thrower` is not hit on the way out. `target` matters to wingsticks only.
    Projectile(const ProjectileDef& def, EntityId thrower, Vec3 from, Vec3 velocity, EntityId target = kNoEntity);

    // One step. False once it is gone.
    bool step(Game& game, float dt);
    void draw(DynamicFrame& frame, const GameAssets& assets, float ahead) const;

    const ProjectileDef& def() const { return def_; }
    Vec3 position() const { return at_; }
    Vec3 velocity() const { return velocity_; }
    EntityId thrower() const { return thrower_; }
    bool returning() const { return returning_; }
    uint64_t soundOwner() const { return sound_; }

private:
    bool stepWingstick(Game& game, float dt);
    bool stepGrenade(Game& game, float dt);
    bool stepDart(Game& game, float dt);
    bool gone(Game& game);  // breaks here

    ProjectileDef def_;
    EntityId thrower_, target_, struck_ = kNoEntity;
    Vec3 at_, before_, velocity_;
    float flown_ = 0, age_ = 0, spin_ = 0;
    bool returning_ = false, humming_ = false, resting_ = false;
    uint64_t sound_ = 0;
};

}  // namespace rage::game
