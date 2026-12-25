// One armed character: what it knows, what it decides, and how it moves and looks.
//
//   Idle     stands, goes through its routine or walks its patrol
//   Notice   has seen or heard something and turns to it
//   Chase    runs to where it last knew the player to be
//   Shoot    in sight and in range: fires in bursts, reloads, steps aside
//   Strike   next to the player with something to hit with
//   Search   lost the player; looks around, then goes back
//   Dead
#pragma once
#include "engine/anim/character.h"
#include "engine/core/character_motion.h"
#include "engine/game/play/assets.h"

namespace rage::game {

class Game;

class Bandit {
public:
    enum class State : uint8_t { Idle, Enter, Notice, Chase, Shoot, Strike, Search, Dead };

    Bandit(Game& game, const Entity& entity);

    void step(Game& game, float dt);  // only while the entity is present
    void show(Game& game);            // the mission brought it in
    // A shot from `from` hit it. The damage is counted by the World, which then calls die().
    void hurt(Game& game, const HitBox* where, Vec3 from);
    void die(Game& game, Vec3 from);
    void hear(Game& game, Vec3 where);  // a shot, or a companion's shout
    void calm(Game& game);              // back to its post, as at the start: after the player died

    // A segment in world space against the body as it is posed now.
    bool hitBy(Vec3 a, Vec3 b, BodyHit& hit);
    float damageScale(const HitBox* where) const;
    void draw(DynamicFrame& frame, float ahead);

    EntityId entity() const { return entity_; }
    State state() const { return state_; }
    bool dead() const { return state_ == State::Dead; }
    bool fighting() const { return state_ != State::Idle && state_ != State::Search && state_ != State::Dead; }
    bool threatens() const { return fighting() && sinceSeen_ < 3; }  // knows where the player is
    Vec3 feet() const { return motion_.feet; }
    Vec3 eye() const { return motion_.feet + Vec3{0, 0, eyeHeight_}; }
    Vec3 chest() const { return motion_.feet + Vec3{0, 0, eyeHeight_ * 0.7f}; }
    const Capsule& capsule() const { return tuning_.capsule; }
    const WeaponDef& weapon() const { return weapon_; }
    bool searched = false;  // the player took what the body had

private:
    void enter(Game& game, State s);
    void perceive(Game& game, float dt);
    void think(Game& game, float dt);
    void follow(Game& game, float dt, Vec3 goal, float speed);
    void turnTo(float yaw, float dt);
    void shoot(Game& game, float dt);
    void strike(Game& game, float dt);
    void fire(Game& game);
    void checkFloor(Game& game);
    void squeeze(Game& game, float dt);
    void animate(Game& game, float dt);
    void play(Game& game, const std::string& alias, bool loop, float fade = 0.2f);
    std::shared_ptr<const AnimClip> clip(const Game& game, const std::string& alias, size_t variation = 0) const;
    void events(Game& game);
    void pose();
    Mat4 placement(float ahead) const;
    Vec3 muzzle();
    void say(Game& game, const char* what, float chance = 1);

    EntityId entity_;
    const CharacterModel* model_ = nullptr;
    const CharacterModel* gun_ = nullptr;
    const JointTag* hand_ = nullptr;
    WeaponDef weapon_;
    std::map<std::string, float> damageScales_;
    std::string routine_;   // clip to loop while idle
    std::string entrance_;  // clip that brings it into the level
    bool turret_ = false;   // stays where it is
    std::vector<EntityId> patrol_;
    std::string group_;
    bool alertAtOnce_ = false, returns_ = true;
    float eyeHeight_ = 90;
    float maxSpeed_ = 260, turnRate_ = 6;

    State state_ = State::Idle;
    float inState_ = 0;
    CharacterMotion motion_;
    MotionTuning tuning_;
    int floorWait_ = 0;           // steps until the next look at the floor
    Vec3 before_;                 // feet one step ago, for drawing in between
    float yaw_ = 0, yawBefore_ = 0, homeYaw_ = 0;
    Vec3 home_, wish_;
    float health_ = 100;

    // What it knows of the player.
    bool sees_ = false;
    float notice_ = 0, sinceSeen_ = 1e9f, senseWait_ = 0;
    Vec3 lastKnown_;

    // Path.
    NavPath path_;
    size_t next_ = 0;
    float repath_ = 0, stuck_ = 0;
    float actual_ = 0;     // speed over the ground in the last step
    float squeeze_ = 0;    // seconds left of being thin
    Capsule whole_;        // the capsule when not
    Vec3 pathGoal_;
    size_t patrolAt_ = 0;
    float patrolWait_ = 0;

    // Weapon.
    int clip_ = 1;
    float burst_ = 0, pause_ = 0, reload_ = 0, aimTime_ = 0, strafe_ = 0, strafeWait_ = 1, kick_ = 0;
    bool struck_ = false;
    float strikeFor_ = 0;

    // Looks.
    ClipPlayer player_;
    std::string alias_;
    std::shared_ptr<const AnimClip> pain_;
    float painFrame_ = 0, aimPitch_ = 0, voiceWait_ = 0;
    bool posed_ = false;
    Pose pose_;
    std::vector<JointMatrix> joints_, palette_, gunPalette_;
};

const char* stateName(Bandit::State s);

}  // namespace rage::game
